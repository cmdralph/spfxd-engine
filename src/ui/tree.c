// The virtual tree: the caller's hierarchy flattened into the rows that are open, with arrows, range and
// multiple selection, type-to-find and reveal. Selection belongs to the program; open state to spfx_ui_tree.
#include "ui/tree.h"

// ---- The state the caller owns ----

spfx_ui_tree *spfx_ui_tree_create(spfx_allocator allocator) {
  spfx_allocator a = bas_allocator_or_default(allocator);
  spfx_ui_tree *tree = BAS_NEW(a, spfx_ui_tree);
  tree->allocator = a;
  bas_map_init(&tree->open, a);
  return tree;
}

void spfx_ui_tree_destroy(spfx_ui_tree *tree) {
  if (!tree) return;
  bas_map_free(&tree->open);
  BAS_ARRAY_FREE(tree->allocator, &tree->rows);
  BAS_DELETE(tree->allocator, tree);
}

bool spfx_ui_tree_is_open(const spfx_ui_tree *tree, uint64_t node) {
  return node && bas_map_get(&tree->open, node, NULL);
}

void spfx_ui_tree_set_open(spfx_ui_tree *tree, uint64_t node, bool open) {
  if (!node || spfx_ui_tree_is_open(tree, node) == open) return;
  if (open)
    bas_map_set(&tree->open, node, 1);
  else
    bas_map_remove(&tree->open, node);
  tree->changes++;
}

void spfx_ui_tree_reveal(spfx_ui_tree *tree, uint64_t node) {
  tree->reveal = node;
}

// ---- Flattening ----

typedef struct branch {
  uint64_t node;
  int64_t next, count;
  int32_t row, last; // Its own row, and that of the child added last; -1: none.
} branch;

void ui_tree_flatten(spfx_ui_tree *tree, const spfx_ui_tree_model *model) {
  if (tree->built && model->version && tree->built_version == model->version &&
      tree->built_changes == tree->changes && tree->built_user == model->user)
    return;
  tree->rows.count = 0;
  BAS_ARRAY(branch) stack = {0};
  int64_t top = model->child_count(model->user, 0);
  BAS_PUSH(tree->allocator, &stack, (branch){0, 0, BAS_MIN(top, TREE_MAX_ROWS), -1, -1});
  while (stack.count && tree->rows.count < TREE_MAX_ROWS) {
    branch *b = &stack.items[stack.count - 1];
    if (b->next >= b->count) {
      stack.count--;
      continue;
    }
    int64_t position = b->next++, siblings = b->count;
    uint64_t node = model->child(model->user, b->node, position);
    if (!node) continue;
    int64_t count = model->child_count(model->user, node);
    int32_t row = (int32_t)tree->rows.count;
    tree_entry entry = {
        .node = node,
        .depth = stack.count - 1,
        .position = (int32_t)position,
        .siblings = (int32_t)siblings,
        .up = b->row,
        .previous = b->last,
        .has_children = count > 0,
        .open = count > 0 && spfx_ui_tree_is_open(tree, node),
    };
    b->last = row;
    BAS_PUSH(tree->allocator, &tree->rows, entry);
    if (entry.open && stack.count < TREE_MAX_DEPTH)
      BAS_PUSH(tree->allocator, &stack, (branch){node, 0, BAS_MIN(count, TREE_MAX_ROWS), row, -1});
  }
  BAS_ARRAY_FREE(tree->allocator, &stack);
  tree->built = true;
  tree->built_version = model->version;
  tree->built_changes = tree->changes;
  tree->built_user = model->user;
}

int64_t ui_tree_row_of(const spfx_ui_tree *tree, uint64_t node, int64_t near) {
  if (near >= 0 && near < tree->rows.count && tree->rows.items[near].node == node) return near;
  for (int i = 0; node && i < tree->rows.count; i++)
    if (tree->rows.items[i].node == node) return i;
  return -1;
}

// ---- The widget ----

static void view_drop(spfx_ui *ui, void *state) {
  ui_tree_drag_free(ui, state);
  BAS_DELETE(ui->allocator, (ui_tree_view *)state);
}

static void pick(const ui_tree_view *v, uint64_t node, spfx_ui_select_mode mode) {
  v->model.select(v->model.user, &node, 1, mode);
}

// Selects everything from the anchor to `row`.
static void pick_range(spfx_ui *ui, ui_tree_view *v, int64_t row, spfx_ui_select_mode mode) {
  const spfx_ui_tree *tree = v->tree;
  int64_t from = ui_tree_row_of(tree, tree->anchor, row);
  if (from < 0) {
    v->tree->anchor = tree->rows.items[row].node;
    from = row;
  }
  int64_t low = BAS_MIN(from, row), count = BAS_MAX(from, row) - low + 1;
  uint64_t *nodes = BAS_ARENA_ARRAY(ui->arena, uint64_t, count);
  for (int64_t i = 0; i < count; i++) nodes[i] = tree->rows.items[low + i].node;
  v->model.select(v->model.user, nodes, count, mode);
}

// Keys move the focus and take the selection along.
static void move_to(spfx_ui *ui, ui_tree_view *v, int64_t row, uint8_t mods) {
  if (mods & SPFX_UI_MOD_SHIFT) {
    pick_range(ui, v, row, mods & SPFX_UI_MOD_PRIMARY ? SPFX_UI_SELECT_ADD : SPFX_UI_SELECT_SET);
  } else if (!(mods & SPFX_UI_MOD_PRIMARY)) {
    pick(v, v->tree->rows.items[row].node, SPFX_UI_SELECT_SET);
    v->tree->anchor = v->tree->rows.items[row].node;
  }
  v->target = row + 1;
}

static void find(spfx_ui *ui, ui_tree_view *v, int64_t row, const char *text) {
  spfx_ui_tree *tree = v->tree;
  if (ui->now_ns - tree->find_ns >= UI_BURST_NS) tree->find_length = 0;
  if (!tree->find_length && text[0] == ' ') return; // Space activates.
  size_t length = txt_fit_bytes(bas_str(text), sizeof(tree->find) - tree->find_length);
  // A new search starts below the cursor, so that typing the same letter again goes on.
  int64_t start = tree->find_length ? row : row + 1;
  memcpy(tree->find + tree->find_length, text, length);
  tree->find_length += length;
  tree->find_ns = ui->now_ns;
  for (int64_t k = 0; k < tree->rows.count; k++) {
    int64_t i = (start + k) % tree->rows.count;
    const char *name = v->model.name(v->model.user, tree->rows.items[i].node);
    if (!name || !ui_starts_with(name, (spfx_str){tree->find, tree->find_length})) continue;
    move_to(ui, v, i, 0);
    return;
  }
}

static void row_keys(spfx_ui *ui, ui_surface *s, ui_node *n, ui_tree_view *v, int64_t row) {
  const ui_event *ev = &s->routed;
  const spfx_ui_event *e = &ev->e;
  const tree_entry entry = v->tree->rows.items[row];
  if (ev->action) {
    if (ev->action == SPFX_UI_ACT_EXPAND) spfx_ui_tree_set_open(v->tree, entry.node, true);
    if (ev->action == SPFX_UI_ACT_COLLAPSE) spfx_ui_tree_set_open(v->tree, entry.node, false);
    return;
  }
  if (e->type == SPFX_UI_EVENT_TEXT) {
    find(ui, v, row, e->text);
    return;
  }
  bool key = e->type == SPFX_UI_EVENT_KEY_DOWN, pad = e->type == SPFX_UI_EVENT_NAV;
  uint8_t mods = key ? e->mods : 0;
  if ((key && e->key == SPFX_UI_KEY_LEFT) || (pad && e->nav == SPFX_UI_NAV_LEFT)) {
    if (entry.open) {
      spfx_ui_tree_set_open(v->tree, entry.node, false);
      return;
    }
    int64_t parent = ui_tree_row_of(v->tree, v->model.parent(v->model.user, entry.node), -1);
    if (parent >= 0) move_to(ui, v, parent, mods);
  } else if ((key && e->key == SPFX_UI_KEY_RIGHT) || (pad && e->nav == SPFX_UI_NAV_RIGHT)) {
    if (entry.has_children && !entry.open)
      spfx_ui_tree_set_open(v->tree, entry.node, true);
    else if (entry.open && row + 1 < v->tree->rows.count)
      move_to(ui, v, row + 1, mods);
  } else if (key || pad) {
    ui_rows all = {.count = v->tree->rows.count, .height = v->rows.height};
    int64_t to = ui_rows_step(&all, n, e, row);
    if (to >= 0)
      move_to(ui, v, to, mods);
    else if (pad)
      ui_focus_move(s, (spfx_ui_nav)e->nav);
  }
}

static void row_pointer(spfx_ui *ui, ui_surface *s, const ui_node *row_node, ui_tree_view *v, int64_t row) {
  spfx_ui_signal signal = ui_signal_of(s, row_node);
  uint64_t node = v->tree->rows.items[row].node;
  bool selected = v->model.selected(v->model.user, node);
  if (signal.pressed) {
    bool range = signal.mods & SPFX_UI_MOD_SHIFT, toggle = signal.mods & SPFX_UI_MOD_PRIMARY;
    // Where rows drag, a press waits to be let go when it may be the start of dragging the whole selection,
    // of a finger's scrolling, or of a drag that Cmd would have added to it.
    bool draggable = ui_tree_draggable(v), waits = draggable && !range && (selected || toggle || s->touch);
    if (draggable) ui_tree_drag_press(v, row_node->id, node, row, signal.mods, waits);
    if (range) {
      pick_range(ui, v, row, toggle ? SPFX_UI_SELECT_ADD : SPFX_UI_SELECT_SET);
    } else if (!waits) {
      pick(v, node, !toggle ? SPFX_UI_SELECT_SET : selected ? SPFX_UI_SELECT_REMOVE : SPFX_UI_SELECT_ADD);
      v->tree->anchor = node;
    }
  }
  // A menu acts on the selection, so the row under it joins that first.
  if (signal.context && !selected) {
    pick(v, node, SPFX_UI_SELECT_SET);
    v->tree->anchor = node;
  }
  if (signal.pressed || signal.context) {
    s->focus = row_node->id; // Without scrolling, so that a double click lands on the same row.
    s->dirty = true;
  }
  // Letting go of a dragged row is neither a click nor a double click.
  bool dragged = ui_tree_draggable(v) && s->released == row_node->id && s->dragging;
  if (signal.activated && !dragged) {
    bool by_pointer = s->released == row_node->id;
    if (!by_pointer && !selected) pick(v, node, SPFX_UI_SELECT_SET);
    if (!by_pointer || signal.double_clicked) v->activated = node;
  }
}

// What happened to the rows and their chevrons is dealt with before the rows are built, because it may change
// which of them there are.
static void tree_input(spfx_ui *ui, ui_surface *s, ui_node *n, ui_tree_view *v) {
  const ui_node *told = s->signal_id ? ui_node_by_id(s, s->signal_id) : NULL;
  if (!told || !told->parent) return;
  const ui_node *row_node = told->parent == n->index ? told : ui_at(s, told->parent);
  if (row_node->parent != n->index || row_node->decl.widget != UI_W_TREE_ROW) return;
  int64_t near = v->rows.height > 0 ? llround(row_node->decl.at / v->rows.height) : 0;
  int64_t row = ui_tree_row_of(v->tree, row_node->decl.box.key, near);
  if (row < 0) return;
  if (told != row_node) { // Of what a row holds, only the chevron is the tree's.
    if (told->decl.chevron && ui_signal_of(s, told).activated)
      spfx_ui_tree_set_open(v->tree, v->tree->rows.items[row].node, !v->tree->rows.items[row].open);
    return;
  }
  if (s->routed.e.type || s->routed.action)
    row_keys(ui, s, n, v, row);
  else
    row_pointer(ui, s, row_node, v, row);
}

static void reveal_node(ui_tree_view *v) {
  spfx_ui_tree *tree = v->tree;
  uint64_t node = tree->reveal, up = node;
  tree->reveal = 0;
  for (int depth = 0; depth < TREE_MAX_DEPTH; depth++) {
    up = v->model.parent(v->model.user, up);
    if (!up) break;
    spfx_ui_tree_set_open(tree, up, true);
  }
  ui_tree_flatten(tree, &v->model);
  v->reveal = ui_tree_row_of(tree, node, -1) + 1;
}

static void tree_placed(spfx_ui *ui, ui_surface *s, ui_node *n) {
  (void)ui;
  ui_tree_view *v = n->widget;
  if (!v->reveal || n->size[UI_Y] <= 0) return;
  if (ui_rows_show(n, v->rows.height, v->reveal - 1)) s->dirty = true;
  v->reveal = 0;
}

// Where the focus goes when the focused node no longer shows: its nearest ancestor that does.
static int64_t nearest_row(const ui_tree_view *v, uint64_t node, int64_t near) {
  for (int depth = 0; node && depth < TREE_MAX_DEPTH; depth++) {
    node = v->model.parent(v->model.user, node);
    int64_t row = ui_tree_row_of(v->tree, node, -1);
    if (row >= 0) return row;
  }
  return BAS_MIN(near, v->tree->rows.count - 1);
}

static uint64_t node_at(const spfx_ui_tree *tree, int64_t row) {
  return row >= 0 && row < tree->rows.count ? tree->rows.items[row].node : 0;
}

// Where the row that was at the top is now. One hidden by closing a branch above the view is stood for by the
// branch; one that was taken out or moved away, by what is now in its place.
static int64_t top_row(const ui_tree_view *v) {
  const spfx_ui_tree *tree = v->tree;
  int64_t was = v->anchor.row, place = BAS_MIN(was, tree->rows.count - 1);
  int64_t row = ui_tree_row_of(tree, v->anchor.key, was);
  if (row >= 0)
    return ui_anchor_follows(&v->anchor, row, node_at(tree, row - 1), node_at(tree, row + 1)) ? row : place;
  row = nearest_row(v, v->anchor.key, was);
  return tree->rows.items[row].open || row > was ? place : row;
}

void spfx_ui_tree_begin(spfx_ui *ui, const char *name, spfx_ui_tree *tree, const spfx_ui_tree_model *model,
                        const spfx_ui_box *given) {
  spfx_ui_box box = ui_box_or_empty(given);
  box.flags |= SPFX_UI_SCROLL_Y;
  box.layout = SPFX_UI_COLUMN;
  box.text = NULL;
  ui_default_size(&box.width, SPFX_UI_GROW, 0);
  ui_default_size(&box.height, SPFX_UI_GROW, 0);
  ui_node *n = ui_open(ui, &box, UI_W_TREE, name);
  if (!n->id) return;
  ui_surface *s = ui->building;
  bool fresh = n->widget_free != view_drop;
  ui_tree_view *v = ui_widget_state(ui, n, sizeof(*v), view_drop);
  if (fresh) ui_tree_drag_init(ui, v);
  v->tree = tree;
  v->model = *model;
  v->activated = 0;
  if (model->no_find) n->decl.keys &= (uint8_t)~UI_KEYS_FIND;

  double height = ui_row_height(ui, s, (spfx_ui_size){0});
  if (!(v->rows.height > 0)) v->rows.height = height;
  ui_node *held = ui_rows_holding(s, n, s->focus), *edited = ui_rows_holding(s, n, s->editing);
  if (held) {
    v->cursor_node = held->decl.box.key;
    v->cursor = llround(held->decl.at / v->rows.height);
  }
  uint64_t edited_node = edited ? edited->decl.box.key : 0;
  ui_tree_flatten(tree, model);
  tree_input(ui, s, n, v);
  ui_tree_drag_update(ui, s, n, v);
  if (tree->reveal) reveal_node(v);
  if (!held) n->decl.box.flags |= SPFX_UI_FOCUSABLE; // While a row has it, Tab passes the tree by.

  int64_t count = tree->rows.count, cursor = ui_tree_row_of(tree, v->cursor_node, v->cursor);
  if (cursor < 0 && held) {
    cursor = nearest_row(v, v->cursor_node, v->cursor);
    if (cursor >= 0)
      v->target = cursor + 1;
    else
      ui_focus_set(s, 0);
  }
  v->cursor = BAS_MAX(cursor, 0);
  if (v->anchor.held && count) ui_anchor_hold(&v->anchor, n, top_row(v), height);
  if (held && cursor >= 0) ui_rows_leave(s, n, held, cursor, height);
  if (v->reveal && n->size[UI_Y] > 0) {
    ui_rows_show(n, height, v->reveal - 1);
    v->reveal = 0;
  }
  if (v->target) ui_rows_show(n, height, v->target - 1);
  ui_tree_drag_scroll(ui, n, v, height);
  ui_rows_plan(&v->rows, n, count, height);
  ui_anchor_take(&v->anchor, n, count, height);
  if (v->anchor.held) {
    v->anchor.key = node_at(tree, v->anchor.row);
    v->anchor.before = node_at(tree, v->anchor.row - 1);
    v->anchor.after = node_at(tree, v->anchor.row + 1);
  }

  v->heir = -1;
  v->heir_id = 0;
  if (s->focus == n->id && count) {
    v->heir = cursor >= 0 ? cursor : BAS_MIN((int64_t)(n->scroll[UI_Y] / height), count - 1);
    ui_rows_keep(&v->rows, v->heir);
    if (s->focus_visible) ui_rows_show(n, height, v->heir);
  }
  if (held || ui_rows_await(s, n)) ui_rows_keep(&v->rows, cursor);
  ui_rows_keep(&v->rows, v->target - 1);
  ui_rows_keep(&v->rows, ui_tree_row_of(tree, edited_node, -1));
  ui_tree_drag_show(ui, s, n, v);
  n->decl.placed = tree_placed;
}

// Closes the row that is open and returns the tree's box, or NULL if there is no tree.
static ui_node *back_to_tree(spfx_ui *ui) {
  if (!ui->building || ui->ignored) return NULL;
  int depth = ui->depth;
  while (depth > 0 && ui_at(ui->building, ui->stack[depth])->decl.widget != UI_W_TREE) depth--;
  if (depth <= 0) return NULL;
  BAS_ASSERT(ui->depth <= depth + 1, "A box begun inside a tree row wasn't ended.");
  while (ui->depth > depth) ui_close(ui);
  return ui_at(ui->building, ui->stack[depth]);
}

bool spfx_ui_tree_next(spfx_ui *ui, spfx_ui_tree_row *row) {
  ui_node *n = back_to_tree(ui);
  if (!n) return false;
  ui_surface *s = ui->building;
  ui_tree_view *v = n->widget;
  int64_t at;
  if (!ui_rows_next(&v->rows, &at)) return false;
  const tree_entry entry = v->tree->rows.items[at];
  const char *name = v->model.name(v->model.user, entry.node);
  spfx_ui_box box = {.key = entry.node, .pad_x = UI_TOKEN_SIZE(UI_XS), .gap = UI_TOKEN_SIZE(UI_XS)};
  ui_node *r = ui_rows_open(ui, &v->rows, at, box, UI_W_TREE_ROW, name ? name : "");
  if (!r->id) {
    ui_close(ui);
    return false;
  }
  bool selected = v->model.selected(v->model.user, entry.node);
  r->decl.level = entry.depth + 1;
  r->decl.position = entry.position + 1;
  r->decl.set_size = entry.siblings;
  r->decl.keys = UI_KEYS_X | UI_KEYS_Y | UI_KEYS_PAGES | UI_KEYS_ACTIVATE |
                 (uint8_t)(v->model.no_find ? 0 : UI_KEYS_FIND);
  r->decl.state = (uint8_t)((selected ? UI_IS_SELECTED : 0) |
                            (entry.has_children ? (entry.open ? UI_IS_EXPANDED : UI_IS_COLLAPSED) : 0));
  if (entry.has_children) r->decl.actions |= 1u << SPFX_UI_ACT_EXPAND | 1u << SPFX_UI_ACT_COLLAPSE;
  if (v->target == at + 1) {
    ui_focus_set(s, r->id);
    v->cursor = at;
    v->cursor_node = entry.node;
    v->target = 0;
  }
  if (v->heir == at) v->heir_id = r->id;
  *row = (spfx_ui_tree_row){
      .node = entry.node,
      .id = {r->id},
      .depth = entry.depth,
      .open = entry.open,
      .has_children = entry.has_children,
      .selected = selected,
  };

  if (entry.depth) {
    float indent = (float)entry.depth * spfx_ui_points(ui, SPFX_UI_N_INDENT);
    ui_part(ui, (spfx_ui_box){.width = SPFX_UI_PT(indent)});
  }
  spfx_ui_box chevron = {.id = "chevron", .width = SPFX_UI_TOKEN(MARK), .role = SPFX_UI_ROLE_HIDDEN};
  if (entry.has_children) {
    chevron.height = SPFX_UI_GROW;
    chevron.flags = SPFX_UI_CLICKABLE;
    chevron.style = SPFX_UI_STYLE_MUTED;
    chevron.icon = entry.open ? SPFX_UI_ICON_CHEVRON_DOWN : SPFX_UI_ICON_CHEVRON_RIGHT;
  }
  ui_node *mark = ui_open(ui, &chevron, UI_W_BOX, NULL);
  if (mark->id) mark->decl.chevron = entry.has_children;
  ui_close(ui);
  return true;
}

spfx_ui_tree_result spfx_ui_tree_end(spfx_ui *ui) {
  spfx_ui_tree_result result = {0};
  ui_node *n = back_to_tree(ui);
  ui_tree_view *dropped = NULL;
  if (n) {
    ui_surface *s = ui->building;
    ui_tree_view *v = n->widget;
    if (s->focus == n->id && v->heir_id) {
      if (s->focus_visible) {
        ui_focus_set(s, v->heir_id);
      } else {
        s->focus = v->heir_id;
        s->dirty = true;
      }
      v->cursor = v->heir;
      v->cursor_node = v->tree->rows.items[v->heir].node;
    }
    v->target = 0;
    result.activated = v->activated;
    ui_tree_drag_label(ui, v);
    if (v->drag.dropping) dropped = v;
  }
  ui_close(ui);
  if (dropped) { // Last, so that the model doesn't change while its rows are built.
    tree_drag *d = &dropped->drag;
    d->dropping = false;
    dropped->model.move(dropped->model.user, d->nodes.items, d->nodes.count, d->place.parent, d->place.after);
  }
  return result;
}
