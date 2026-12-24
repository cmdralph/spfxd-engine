// Dragging rows of the tree to another place: what goes along, the place under the pointer, rows that open
// when rested on, scrolling near the edges and everything that ends it. The tree only asks and tells; the
// program moves its own nodes.
#include "ui/tree.h"

#define SPRING_NS      600000000ull // How long a drag rests on a closed row before it opens.
#define SCROLL_ROWS    20.0         // Rows a second at the very edge.
#define SCROLL_STEP_NS 50000000ull  // The longest a step of scrolling covers, after a pause.

void ui_tree_drag_init(spfx_ui *ui, ui_tree_view *v) {
  bas_map_init(&v->drag.among, ui->allocator);
}

void ui_tree_drag_free(spfx_ui *ui, ui_tree_view *v) {
  bas_map_free(&v->drag.among);
  BAS_ARRAY_FREE(ui->allocator, &v->drag.carried);
  BAS_ARRAY_FREE(ui->allocator, &v->drag.nodes);
  BAS_ARRAY_FREE(ui->allocator, &v->drag.sprung);
}

bool ui_tree_draggable(const ui_tree_view *v) {
  return v->model.can_move && v->model.move;
}

void ui_tree_drag_press(ui_tree_view *v, uint64_t row_id, uint64_t node, int64_t at, uint8_t mods,
                        bool defers) {
  tree_drag *d = &v->drag;
  if (d->on) return;
  d->row = row_id;
  d->node = node;
  d->at = at;
  d->mods = mods;
  d->defers = defers;
}

// ---- What goes along ----

static bool goes(const tree_drag *d, uint64_t node) {
  return bas_map_get(&d->among, node, NULL);
}

// Where `node` is in `parent`, looking at `hint` first; -1 if it isn't there.
static int64_t index_in(const spfx_ui_tree_model *m, uint64_t parent, uint64_t node, int64_t hint) {
  int64_t count = BAS_MIN(m->child_count(m->user, parent), TREE_MAX_ROWS);
  if (hint >= 0 && hint < count && m->child(m->user, parent, hint) == node) return hint;
  for (int64_t i = 0; i < count; i++)
    if (m->child(m->user, parent, i) == node) return i;
  return -1;
}

typedef struct walk_level {
  uint64_t node;
  int64_t next, count;
} walk_level;

// Goes through the whole hierarchy in order, also what is closed: once when a drag starts, and again if a
// dragged node has left its parent. With `collect`, gathers the selected nodes and passes over what is inside
// them; without, notes where the carried ones are now and returns how many it found.
static int walk(spfx_ui *ui, ui_tree_view *v, bool collect) {
  const spfx_ui_tree_model *m = &v->model;
  tree_drag *d = &v->drag;
  bas_map seen; // A model with a loop in it is gone through once.
  bas_map_init(&seen, ui->allocator);
  BAS_ARRAY(walk_level) stack = {0};
  int64_t top = BAS_MIN(m->child_count(m->user, 0), TREE_MAX_ROWS);
  BAS_PUSH(ui->allocator, &stack, (walk_level){0, 0, top});
  int found = 0;
  while (stack.count) {
    walk_level *level = &stack.items[stack.count - 1];
    if (level->next >= level->count) {
      stack.count--;
      continue;
    }
    uint64_t parent = level->node;
    int64_t index = level->next++;
    uint64_t node = m->child(m->user, parent, index);
    if (!node || bas_map_get(&seen, node, NULL)) continue;
    bas_map_set(&seen, node, 1);
    if (collect && m->selected(m->user, node)) {
      BAS_PUSH(ui->allocator, &d->carried, (tree_carried){node, parent, index});
      continue;
    }
    if (!collect && goes(d, node)) {
      for (int i = 0; i < d->carried.count; i++)
        if (d->carried.items[i].node == node) d->carried.items[i] = (tree_carried){node, parent, index};
      found++;
    }
    int64_t count = BAS_MIN(m->child_count(m->user, node), TREE_MAX_ROWS);
    if (count > 0 && stack.count < TREE_MAX_DEPTH)
      BAS_PUSH(ui->allocator, &stack, (walk_level){node, 0, count});
  }
  BAS_ARRAY_FREE(ui->allocator, &stack);
  bas_map_free(&seen);
  return found;
}

static void start(spfx_ui *ui, ui_tree_view *v, int64_t row) {
  tree_drag *d = &v->drag;
  d->carried.count = d->nodes.count = d->sprung.count = 0;
  bas_map_free(&d->among);
  bas_map_init(&d->among, ui->allocator);
  if (v->model.selected(v->model.user, d->node)) walk(ui, v, true);
  if (!d->carried.count) {
    const tree_entry *e = &v->tree->rows.items[row];
    uint64_t parent = e->up >= 0 ? v->tree->rows.items[e->up].node : 0;
    BAS_PUSH(ui->allocator, &d->carried, (tree_carried){d->node, parent, e->position});
  }
  for (int i = 0; i < d->carried.count; i++) {
    BAS_PUSH(ui->allocator, &d->nodes, d->carried.items[i].node);
    bas_map_set(&d->among, d->carried.items[i].node, 1);
  }
  d->on = true;
  d->version = v->model.version;
  d->rest = d->scrolled_ns = 0;
  d->place = (tree_place){0};
}

// False once a carried node has gone. A model that names a version is asked only when that changes.
static bool all_there(spfx_ui *ui, ui_tree_view *v) {
  const spfx_ui_tree_model *m = &v->model;
  tree_drag *d = &v->drag;
  if (m->version && m->version == d->version) return true;
  d->version = m->version;
  bool moved = false;
  for (int i = 0; i < d->carried.count; i++) {
    tree_carried *c = &d->carried.items[i];
    int64_t index = index_in(m, c->parent, c->node, c->index);
    if (index >= 0)
      c->index = index;
    else
      moved = true;
  }
  return !moved || walk(ui, v, false) == d->carried.count;
}

// ---- The place under the pointer ----

// The part of the tree that shows.
static spfx_rect view_of(const ui_node *n) {
  float x0 = BAS_MAX(n->rect.x, n->clip.x), y0 = BAS_MAX(n->rect.y, n->clip.y);
  float x1 = BAS_MIN(n->rect.x + n->rect.w, n->clip.x + n->clip.w);
  float y1 = BAS_MIN(n->rect.y + n->rect.h, n->clip.y + n->clip.h);
  return (spfx_rect){x0, y0, BAS_MAX(x1 - x0, 0.0f), BAS_MAX(y1 - y0, 0.0f)};
}

// Where the chevron of a row at this level starts.
static float level_x(const spfx_ui *ui, const ui_node *n, int32_t level) {
  float x = n->rect.x + (float)n->pad[UI_X][0] + spfx_ui_points(ui, UI_XS);
  if (level) x += (float)level * spfx_ui_points(ui, SPFX_UI_N_INDENT) + spfx_ui_points(ui, UI_XS);
  return x;
}

// Fills in the parent and the sibling above for a line over row `p->line` at `p->level`.
static void place_line(const ui_tree_view *v, tree_place *p) {
  const tree_entry *rows = v->tree->rows.items;
  int64_t above = p->line - 1;
  if (above < 0) return;
  if (p->level > rows[above].depth) { // The first child of the open row above.
    p->holder = above;
    p->parent = rows[above].node;
    return;
  }
  int64_t sibling = above;
  while (rows[sibling].depth > p->level && rows[sibling].up >= 0) sibling = rows[sibling].up;
  p->holder = rows[sibling].up;
  p->parent = p->holder >= 0 ? rows[p->holder].node : 0;
  while (sibling >= 0 && goes(&v->drag, rows[sibling].node)) sibling = rows[sibling].previous;
  p->after = sibling >= 0 ? rows[sibling].node : 0;
}

// Fills in a drop onto row `p->line`: after what it holds already.
static void place_into(const ui_tree_view *v, tree_place *p) {
  const spfx_ui_tree_model *m = &v->model;
  p->into = true;
  p->holder = p->line;
  p->parent = v->tree->rows.items[p->line].node;
  for (int64_t i = BAS_MIN(m->child_count(m->user, p->parent), TREE_MAX_ROWS) - 1; i >= 0; i--) {
    uint64_t child = m->child(m->user, p->parent, i);
    if (child && !goes(&v->drag, child)) {
      p->after = child;
      return;
    }
  }
}

// The place under the pointer. `*over` is the node whose row the pointer is on, or 0.
static tree_place place_at(const spfx_ui *ui, const ui_surface *s, const ui_node *n, const ui_tree_view *v,
                           uint64_t *over) {
  const tree_entry *rows = v->tree->rows.items;
  int64_t count = v->tree->rows.count;
  double height = v->rows.height;
  tree_place p = {.holder = -1};
  *over = 0;
  // A finger that is lifted is no longer inside, but where it was lifted is where it drops.
  bool there = s->pointer_inside || (s->touch && s->released == v->drag.row);
  if (!there || !(height > 0) || !ui_contains(view_of(n), s->pointer)) return p;
  double y = (double)(s->pointer.y - n->rect.y) - n->pad[UI_Y][0] + n->scroll[UI_Y];
  y = BAS_MAX(y, 0.0) / height;
  int64_t row = y < (double)count ? (int64_t)y : count;
  double part = row < count ? y - (double)row : 1;
  if (row < count) *over = rows[row].node;
  if (part >= 0.25 && part < 0.75) {
    p.line = row;
    p.level = rows[row].depth;
    place_into(v, &p);
  } else if (part < 0.25) { // Before this row, wherever the pointer is across.
    p.line = row;
    p.level = rows[row].depth;
    place_line(v, &p);
  } else { // After it. At the end of a branch the pointer chooses how far out.
    p.line = row < count ? row + 1 : count;
    int32_t least = p.line < count ? rows[p.line].depth : 0;
    int32_t most = p.line ? rows[p.line - 1].depth : 0;
    p.level = BAS_MAX(least, most);
    while (p.level > least && s->pointer.x < level_x(ui, n, p.level)) p.level--;
    place_line(v, &p);
  }
  for (int64_t i = p.holder; i >= 0; i = rows[i].up)
    if (goes(&v->drag, rows[i].node)) return p; // Inside itself.
  const tree_drag *d = &v->drag;
  p.offered = v->model.can_move(v->model.user, d->nodes.items, d->nodes.count, p.parent, p.after);
  return p;
}

// ---- The end ----

// Closes what the drag opened, except the rows that lead to where the nodes were dropped.
static void end_drag(ui_tree_view *v, const tree_place *dropped) {
  tree_drag *d = &v->drag;
  for (int i = 0; i < d->sprung.count; i++) {
    uint64_t node = d->sprung.items[i];
    bool keep = false;
    for (int64_t row = dropped ? dropped->holder : -1; row >= 0 && !keep; row = v->tree->rows.items[row].up)
      keep = v->tree->rows.items[row].node == node;
    if (keep) d->sprung.items[i] = 0;
  }
  // After the loop above, which reads the rows as they are.
  for (int i = 0; i < d->sprung.count; i++)
    if (d->sprung.items[i]) spfx_ui_tree_set_open(v->tree, d->sprung.items[i], false);
  d->on = false;
  d->row = 0;
  d->sprung.count = 0;
}

// A row let go without having been dragged: the press means what it always did.
static void settle_press(const ui_tree_view *v) {
  const tree_drag *d = &v->drag;
  spfx_ui_select_mode mode = SPFX_UI_SELECT_SET;
  if (d->mods & SPFX_UI_MOD_PRIMARY)
    mode = v->model.selected(v->model.user, d->node) ? SPFX_UI_SELECT_REMOVE : SPFX_UI_SELECT_ADD;
  v->model.select(v->model.user, &d->node, 1, mode);
  v->tree->anchor = d->node;
}

static void spring(spfx_ui *ui, const ui_surface *s, const ui_node *n, ui_tree_view *v) {
  tree_drag *d = &v->drag;
  uint64_t over;
  place_at(ui, s, n, v, &over);
  if (!over || over != d->rest || ui->now_ns - d->rest_ns < SPRING_NS || goes(d, over)) return;
  int64_t row = ui_tree_row_of(v->tree, over, -1);
  if (row < 0 || !v->tree->rows.items[row].has_children || v->tree->rows.items[row].open) return;
  spfx_ui_tree_set_open(v->tree, over, true);
  BAS_PUSH(ui->allocator, &d->sprung, over);
}

void ui_tree_drag_update(spfx_ui *ui, ui_surface *s, const ui_node *n, ui_tree_view *v) {
  tree_drag *d = &v->drag;
  d->dropping = false;
  if (d->row) {
    bool held = s->active == d->row, let_go = s->released == d->row;
    bool usable = ui_tree_draggable(v) && !ui_inert(n);
    if (usable && (held || let_go) && !d->on && s->dragging) {
      int64_t row = ui_tree_row_of(v->tree, d->node, d->at);
      if (row >= 0) start(ui, v, row);
    }
    if (d->on) {
      if (!usable || (!held && !let_go)) {
        end_drag(v, NULL);
      } else if (!all_there(ui, v)) {
        ui_release_pointer(ui, s);
        end_drag(v, NULL);
      } else {
        ui_tree_flatten(v->tree, &v->model);
        if (let_go) {
          uint64_t over;
          d->place = place_at(ui, s, n, v, &over);
          d->dropping = d->place.offered;
          end_drag(v, d->dropping ? &d->place : NULL);
        } else {
          spring(ui, s, n, v);
        }
      }
    } else if (let_go) {
      if (usable && d->defers && !s->dragging) settle_press(v);
      d->row = 0;
    } else if (!held) {
      d->row = 0; // The press was taken back: a finger that scrolls, or the window that lost its focus.
    }
  }
  ui_tree_flatten(v->tree, &v->model);
}

// ---- While it goes on ----

void ui_tree_drag_scroll(spfx_ui *ui, ui_node *n, ui_tree_view *v, double height) {
  const ui_surface *s = ui->building;
  tree_drag *d = &v->drag;
  if (!d->on) return;
  spfx_rect r = view_of(n);
  // A row's height from each edge, and a little beyond it; further away is somewhere else.
  double zone = BAS_MIN(height, (double)r.h / 3), y = (double)s->pointer.y;
  double up = (double)r.y + zone - y, down = y - ((double)r.y + (double)r.h - zone);
  double in = BAS_MAX(up, down);
  bool beside = !s->pointer_inside || s->pointer.x < r.x || s->pointer.x >= r.x + r.w;
  double most = ui_scroll_max(n, UI_Y), before = n->scroll[UI_Y];
  bool stuck = up > down ? before <= 0 : before >= most;
  if (beside || !(zone > 0) || in <= 0 || in > 2 * zone || stuck) {
    d->scrolled_ns = 0;
    return;
  }
  uint64_t gone = d->scrolled_ns ? BAS_MIN(ui->now_ns - d->scrolled_ns, SCROLL_STEP_NS) : 0;
  d->scrolled_ns = ui->now_ns;
  double speed = (up > down ? -1 : 1) * BAS_MIN(in / zone, 1.0) * SCROLL_ROWS * height;
  n->scroll[UI_Y] = BAS_MAX(BAS_MIN(before + speed * (double)gone / 1e9, most), 0.0);
  ui_wake_at(ui, ui->now_ns);
}

// Over the rows, and clipped to the tree: the line between two of them, or the edge around one.
static void drag_over(spfx_ui_draw *draw, const ui_node *n) {
  const ui_tree_view *v = n->widget;
  const tree_drag *d = &v->drag;
  if (!d->on || !d->place.offered) return;
  spfx_ui *ui = draw->ui;
  float left = n->rect.x + (float)n->pad[UI_X][0], right = n->rect.x + n->rect.w - (float)n->pad[UI_X][1];
  float top = n->rect.y + (float)(n->pad[UI_Y][0] - n->scroll[UI_Y] + (double)d->place.line * v->rows.height);
  spfx_color accent = ui_color(ui, SPFX_UI_C_ACCENT);
  ui_clip(draw, n->rect);
  if (d->place.into) {
    spfx_ui_draw_rect(draw, (spfx_rect){left, top, right - left, (float)v->rows.height}, (spfx_color){0},
                      spfx_ui_points(ui, SPFX_UI_N_RADIUS_S), UI_ACCENT_LINE, accent);
    return;
  }
  // Half above and half below the boundary, but all of it inside at the tree's edges.
  float y = BAS_MAX(BAS_MIN(top - UI_ACCENT_LINE / 2, n->rect.y + n->rect.h - UI_ACCENT_LINE), n->rect.y);
  float x = level_x(ui, n, d->place.level);
  spfx_rect line = {x, y, right - spfx_ui_points(ui, UI_XS) - x, UI_ACCENT_LINE};
  spfx_ui_draw_rect(draw, line, accent, UI_ACCENT_LINE / 2, 0, accent);
}

void ui_tree_drag_show(spfx_ui *ui, ui_surface *s, ui_node *n, ui_tree_view *v) {
  tree_drag *d = &v->drag;
  if (d->row) {
    d->at = ui_tree_row_of(v->tree, d->node, d->at);
    ui_rows_keep(&v->rows, d->at); // However far it scrolls away, it holds the pointer.
  }
  if (!d->on) return;
  uint64_t over;
  d->place = place_at(ui, s, n, v, &over);
  if (over != d->rest) {
    d->rest = over;
    d->rest_ns = ui->now_ns;
  }
  if (over && ui->now_ns - d->rest_ns < SPRING_NS) ui_wake_at(ui, d->rest_ns + SPRING_NS);
  s->carrying = d->row;
  s->drag_cursor = d->place.offered ? SPFX_UI_CURSOR_ARROW : SPFX_UI_CURSOR_NO;
  n->decl.over = drag_over;
}

void ui_tree_drag_label(spfx_ui *ui, ui_tree_view *v) {
  const tree_drag *d = &v->drag;
  if (!d->on) return;
  ui_surface *s = ui->building;
  const char *text;
  if (d->nodes.count == 1) {
    const char *name = v->model.name(v->model.user, d->nodes.items[0]);
    text = bas_arena_strdup(ui->arena, bas_str(name ? name : ""));
  } else {
    text = bas_arena_printf(ui->arena, "%d things", d->nodes.count);
  }
  spfx_ui_box box = {
      .id = "drag",
      .text = text,
      .label = text,
      .text_size = spfx_ui_points(ui, SPFX_UI_N_TEXT_S),
      .flags = SPFX_UI_PASSTHROUGH,
      .width = {.kind = SPFX_UI_SIZE_FIT, .max = UI_TIP_W},
      .pad_x = UI_TOKEN_SIZE(UI_S),
      .pad_y = UI_TOKEN_SIZE(UI_XS),
  };
  ui_node *label = ui_open(ui, &box, UI_W_TOOLTIP, text);
  if (label->id) {
    ui_node *layer = ui_at(s, label->parent);
    layer->decl.box.pad_x = layer->decl.box.pad_y = UI_TOKEN_SIZE(UI_XS);
    float away = spfx_ui_points(ui, SPFX_UI_N_SPACE_M);
    label->decl.place = UI_PLACE_BESIDE; // Right of the pointer and below it, else left of it.
    label->decl.anchor = (spfx_rect){s->pointer.x - away, s->pointer.y + away, 2 * away, 0};
  }
  ui_close(ui);
}
