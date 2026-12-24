// Declaring boxes: identity, the nodes that live from build to build, and what happens to those that a build
// leaves out.
#include "ui/internal.h"

#define SEED_KEY   0x9ae16a3b2f90404full // Keep a key, a widget kind and a popup apart from the same bytes
#define SEED_KIND  0xc949c7dec4a0a1b3ull // used as a name.
#define SEED_POPUP 0xb492b66fbe98f273ull
#define SEED_ROOT  0x9ddfea08eb382d69ull
#define SEED_CELL  0x8f14e45fceea167aull // A cell's key is none of the row numbers.

// ---- Nodes ----

ui_node *ui_node_by_id(const ui_surface *surface, uint64_t id) {
  uint64_t index;
  return bas_map_get(&surface->by_id, id, &index) ? ui_at(surface, (uint32_t)index) : NULL;
}

static ui_node *node_new(spfx_ui *ui, ui_surface *s, uint64_t id) {
  uint32_t index;
  if (s->free_nodes.count) {
    index = s->free_nodes.items[--s->free_nodes.count];
  } else {
    if (!s->node_count) s->node_count = 1; // 0 means none.
    index = s->node_count++;
    ui_node **block = &s->blocks[index / UI_NODE_BLOCK];
    if (!*block) *block = BAS_NEW_ARRAY(ui->allocator, ui_node, UI_NODE_BLOCK);
  }
  ui_node *n = ui_at(s, index);
  *n = (ui_node){.id = id, .index = index, .born = ui->pass, .shown_t = 1};
  bas_map_set(&s->by_id, id, index);
  return n;
}

static void node_drop(spfx_ui *ui, ui_surface *s, ui_node *n) {
  if (n->scroll[UI_X] != 0 || n->scroll[UI_Y] != 0) {
    s->forgotten[s->forgotten_next] = (ui_scroll_memory){n->id, {n->scroll[UI_X], n->scroll[UI_Y]}};
    s->forgotten_next = (s->forgotten_next + 1) % UI_SCROLL_MEMORY;
  }
  bas_free(ui->allocator, n->state, n->state_size);
  for (ui_animation *a = n->animations, *next; a; a = next) {
    next = a->next;
    BAS_DELETE(ui->allocator, a);
  }
  bas_map_remove(&s->by_id, n->id);
  BAS_PUSH(ui->allocator, &s->free_nodes, n->index);
  if (n->widget_free) n->widget_free(ui, n->widget);
  n->id = 0;
  n->state = n->widget = NULL;
  n->widget_free = NULL;
  n->animations = NULL;
}

static void recall_scroll(ui_surface *s, ui_node *n) {
  for (int i = 0; i < UI_SCROLL_MEMORY; i++) {
    if (s->forgotten[i].id != n->id) continue;
    memcpy(n->scroll, s->forgotten[i].scroll, sizeof(n->scroll));
    memcpy(n->scroll_seen, n->scroll, sizeof(n->scroll));
    s->forgotten[i].id = 0;
    return;
  }
}

void ui_nodes_free(spfx_ui *ui, ui_surface *surface) {
  for (uint32_t i = 1; i < surface->node_count; i++)
    if (ui_at(surface, i)->id) node_drop(ui, surface, ui_at(surface, i));
  for (int i = 0; i < BAS_COUNT(surface->blocks); i++) {
    BAS_FREE_ARRAY(ui->allocator, surface->blocks[i], UI_NODE_BLOCK);
    surface->blocks[i] = NULL;
  }
  surface->node_count = 0;
}

// ---- Identity ----

static uint64_t child_id(uint64_t parent, uint64_t name, uint64_t occurrence) {
  uint64_t parts[] = {parent, name, occurrence};
  uint64_t id = bas_hash(parts, sizeof(parts), 0);
  return id ? id : 1;
}

static uint64_t name_hash(const spfx_ui_box *box, ui_widget widget, const char *name) {
  if (box->key) return bas_hash(&box->key, sizeof(box->key), SEED_KEY);
  if (box->id && box->id[0]) return bas_hash_str(bas_str(box->id));
  if (name && name[0]) return bas_hash_str(bas_str(name));
  if ((box->flags & (SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE)) && box->text && box->text[0])
    return bas_hash_str(bas_str(box->text));
  uint64_t kind = (uint64_t)widget;
  return bas_hash(&kind, sizeof(kind), SEED_KIND);
}

uint64_t ui_popup_id(const spfx_ui *ui, const char *name) {
  if (!ui->building || ui->ignored) return 0;
  uint64_t hash = bas_hash(name ? name : "", name ? strlen(name) : 0, SEED_POPUP);
  return child_id(ui_at(ui->building, ui->stack[ui->depth])->id, hash, 0);
}

// The node for the next sibling called `name`, new or from the last build.
static ui_node *claim_node(spfx_ui *ui, ui_surface *s, uint64_t parent_id, uint64_t name) {
  uint64_t id = child_id(parent_id, name, 0);
  ui_node *n = ui_node_by_id(s, id);
  if (n && n->pass == ui->pass) {
    id = child_id(parent_id, name, ++n->repeats);
    while ((n = ui_node_by_id(s, id)) != NULL && n->pass == ui->pass) {
      if (!ui->said_duplicate) {
        ui->said_duplicate = true;
        bas_report(ui->diag,
                   (spfx_diag){.severity = SPFX_WARNING,
                               .code = "ui.duplicate-id",
                               .hint = "Give one of them another `id` or `key`. This is reported only once."},
                   "Two UI boxes ended up with the same identity, so the second one may forget its state.");
      }
      id = child_id(id, name, 1);
    }
  }
  return n ? n : node_new(ui, s, id);
}

// The list around the open row if its cells are known by their keys alone, or NULL. A row itself, whose
// parent is the list, is not one of them, and neither is what a list, a tree or a menu within a cell holds.
static const ui_node *cells_of(const spfx_ui *ui, const ui_surface *s) {
  for (int d = ui->depth; d > 0; d--) {
    const ui_node *n = ui_at(s, ui->stack[d]);
    uint8_t widget = n->decl.widget;
    if (widget == UI_W_LIST) return d < ui->depth && n->decl.keyed_cells ? n : NULL;
    if (widget == UI_W_TREE || widget == UI_W_POPUP || widget == UI_W_MENU) break;
  }
  return NULL;
}

// ---- Declaring ----

static const char *keep(spfx_ui *ui, const char *text) {
  if (!text) return NULL;
  // A little more than is ever shown, so that the text stack sees that something was left out.
  return bas_arena_strdup(ui->arena, (spfx_str){text, strnlen(text, TXT_PARAGRAPH_MAX_BYTES + 64)});
}

static float clean(float v) { // Also turns NaN into zero.
  return v > 0 ? BAS_MIN(v, 1e7f) : 0;
}
static float clean_signed(float v) {
  return v < 0 ? -clean(-v) : clean(v);
}
static void clean_size(spfx_ui_size *size) {
  if (size->kind > SPFX_UI_SIZE_TOKEN) size->kind = SPFX_UI_SIZE_FIT;
  if (size->token >= SPFX_UI_N_COUNT) size->token = SPFX_UI_N_NONE;
  size->value = clean(size->value);
  size->min = clean(size->min);
  size->max = clean(size->max);
}

static uint8_t default_keys(ui_widget widget, uint32_t flags) {
  switch (widget) {
  case UI_W_FIELD:
  case UI_W_NUMBER: return UI_KEYS_TEXT;
  case UI_W_SLIDER:
  case UI_W_SPLITTER:
  case UI_W_TABS: return UI_KEYS_X;
  case UI_W_LIST: return UI_KEYS_Y | UI_KEYS_PAGES | UI_KEYS_ACTIVATE;
  case UI_W_TREE: return UI_KEYS_X | UI_KEYS_Y | UI_KEYS_PAGES | UI_KEYS_ACTIVATE | UI_KEYS_FIND;
  default: return flags & SPFX_UI_CLICKABLE ? UI_KEYS_ACTIVATE : 0;
  }
}

static uint8_t cursor_of(const spfx_ui_box *box, ui_widget widget) {
  if (box->cursor > SPFX_UI_CURSOR_DEFAULT && box->cursor <= SPFX_UI_CURSOR_NO) return box->cursor;
  return widget == UI_W_FIELD                               ? SPFX_UI_CURSOR_TEXT
         : widget == UI_W_SPLITTER || widget == UI_W_NUMBER ? SPFX_UI_CURSOR_RESIZE_X
                                                            : SPFX_UI_CURSOR_ARROW;
}

static void declare(spfx_ui *ui, ui_node *n, const spfx_ui_box *box, ui_widget widget, const char *name) {
  n->pass = ui->pass;
  n->first_child = n->last_child = n->next = n->child_count = n->repeats = 0;
  n->text = NULL;
  n->decl = (ui_decl){
      .box = *box,
      .widget = (uint8_t)widget,
      .keys = default_keys(widget, box->flags),
      .cursor = cursor_of(box, widget),
      .drags = widget == UI_W_SLIDER || widget == UI_W_SPLITTER || widget == UI_W_NUMBER,
  };
  spfx_ui_box *b = &n->decl.box;
  b->id = keep(ui, box->id);
  b->text = keep(ui, box->text);
  b->label = keep(ui, box->label ? box->label : name);
  b->tip = keep(ui, box->tip);
  clean_size(&b->width);
  clean_size(&b->height);
  clean_size(&b->gap);
  clean_size(&b->pad_x);
  clean_size(&b->pad_y);
  b->offset = (spfx_vec2){clean_signed(b->offset.x), clean_signed(b->offset.y)};
  b->text_size = clean(b->text_size);
  b->fade = BAS_MIN(clean(b->fade), 1.0f);
  if (b->layout > SPFX_UI_STACK) b->layout = SPFX_UI_COLUMN;
  if (b->anchor > SPFX_UI_BOTTOM_RIGHT) b->anchor = SPFX_UI_TOP_LEFT;
}

static void link_child(ui_surface *s, ui_node *parent, ui_node *child) {
  child->parent = parent->index;
  child->ordinal = parent->child_count++;
  if (parent->last_child)
    ui_at(s, parent->last_child)->next = child->index;
  else
    parent->first_child = child->index;
  parent->last_child = child->index;
}

// The layer above everything else. It joins the root when the build ends, so that it's drawn last.
static ui_node *overlay(spfx_ui *ui, ui_surface *s) {
  if (!s->overlay) {
    ui_node *n = claim_node(ui, s, SEED_ROOT, s->handle.id);
    declare(ui, n, &(spfx_ui_box){.layout = SPFX_UI_STACK, .flags = SPFX_UI_SAFE_AREA}, UI_W_OVERLAY, NULL);
    s->overlay = n->index;
  }
  return ui_at(s, s->overlay);
}

static void say_limit(spfx_ui *ui, bool depth) {
  bool *said = depth ? &ui->said_depth : &ui->said_boxes;
  if (*said) return;
  *said = true;
  bas_report(ui->diag,
             (spfx_diag){.severity = SPFX_WARNING,
                         .code = depth ? "ui.too-deep" : "ui.too-many-boxes",
                         .hint = depth ? "Nest boxes less deeply." : "Use a virtual list for long data."},
             depth ? "UI boxes are nested more than 64 deep, so the innermost ones are left out."
                   : "A UI surface has more than 65,536 boxes, so the rest are left out.");
}

ui_node *ui_open(spfx_ui *ui, const spfx_ui_box *box, ui_widget widget, const char *name) {
  static const spfx_ui_box defaults = {0};
  if (!box) box = &defaults;
  ui_surface *s = ui->building;
  BAS_ASSERT(s, "UI boxes can only be added inside a build function.");
  bool deep = ui->depth >= UI_MAX_DEPTH;
  if (!s || ui->ignored || deep || s->box_count >= UI_MAX_BOXES) {
    if (s && !ui->ignored) say_limit(ui, deep);
    ui->ignored++;
    ui->last = 0;
    ui->spare = (ui_node){.decl = {.box = {.flags = SPFX_UI_DISABLED}}};
    return &ui->spare;
  }
  bool floats = widget == UI_W_POPUP || widget == UI_W_MENU || widget == UI_W_TOOLTIP;
  ui_node *above = ui_at(s, ui->stack[ui->depth]), *n;
  if (floats) {
    uint64_t hash = bas_hash(name ? name : "", name ? strlen(name) : 0, SEED_POPUP);
    n = claim_node(ui, s, above->id, hash);
    above = overlay(ui, s);
  } else {
    const ui_node *cells = box->key ? cells_of(ui, s) : NULL;
    n = cells ? claim_node(ui, s, cells->id, bas_hash(&box->key, sizeof(box->key), SEED_CELL))
              : claim_node(ui, s, above->id, name_hash(box, widget, name));
  }
  if (n->born == ui->pass && floats) n->shown_t = 0;
  if (n->born == ui->pass && (box->flags & (SPFX_UI_SCROLL_X | SPFX_UI_SCROLL_Y))) recall_scroll(s, n);
  declare(ui, n, box, widget, name);
  link_child(s, above, n);
  s->box_count++;
  ui->stack[++ui->depth] = n->index;
  ui->last = n->id;
  return n;
}

void ui_close(spfx_ui *ui) {
  if (ui->ignored) {
    ui->ignored--;
    ui->last = 0;
    return;
  }
  BAS_ASSERT(ui->building && ui->depth > 0, "spfx_ui_end was called more often than spfx_ui_begin.");
  if (!ui->building || ui->depth <= 0) return;
  ui->last = ui_at(ui->building, ui->stack[ui->depth--])->id;
}

void spfx_ui_begin(spfx_ui *ui, const spfx_ui_box *box) {
  ui_open(ui, box, UI_W_BOX, NULL);
}

void spfx_ui_end(spfx_ui *ui) {
  ui_close(ui);
}

void spfx_ui_leaf(spfx_ui *ui, const spfx_ui_box *box) {
  ui_open(ui, box, UI_W_BOX, NULL);
  ui_close(ui);
}

// ---- Asking about boxes ----

spfx_ui_id spfx_ui_last_id(const spfx_ui *ui) {
  return (spfx_ui_id){ui->last};
}

spfx_ui_signal spfx_ui_get_signal(spfx_ui *ui, spfx_ui_id id) {
  ui_surface *surface;
  const ui_node *node = ui_find_node(ui, id.id, &surface);
  return node ? ui_signal_of(surface, node) : (spfx_ui_signal){0};
}

spfx_rect spfx_ui_rect_of(const spfx_ui *ui, spfx_ui_id id) {
  const ui_node *node = ui_find_node(ui, id.id, NULL);
  return node ? node->rect : (spfx_rect){0};
}

void *spfx_ui_state(spfx_ui *ui, spfx_ui_id id, size_t size) {
  ui_node *node = ui_find_node(ui, id.id, NULL);
  if (!node || !size) return NULL;
  if (!node->state) {
    node->state = bas_alloc_zero(ui->allocator, size);
    node->state_size = size;
  }
  return node->state_size == size ? node->state : NULL;
}

// ---- One build ----

void ui_build_begin(spfx_ui *ui, ui_surface *surface) {
  ui->pass++;
  ui->building = surface;
  ui->depth = ui->ignored = 0;
  ui->last = 0;
  surface->build_arena ^= 1;
  ui->arena = &surface->build_arenas[surface->build_arena];
  bas_arena_reset(ui->arena);
  surface->box_count = 0;
  surface->overlay = 0;
  surface->shortcuts.count = 0;
  surface->carrying = 0;
  surface->drag_cursor = 0;
  ui_node *root = claim_node(ui, surface, 0, bas_hash(&surface->handle.id, sizeof(uint64_t), SEED_ROOT));
  declare(ui, root, &(spfx_ui_box){.layout = SPFX_UI_STACK, .role = SPFX_UI_ROLE_GROUP}, UI_W_BOX, NULL);
  root->parent = 0;
  surface->root = ui->stack[0] = root->index;
}

// Where identity moves when a box is gone and a new one of its kind took its place, such as a button whose
// text changed. Zero if there is no such box.
static uint64_t successor(const spfx_ui *ui, ui_surface *s, uint64_t id, bool keyed_too) {
  ui_node *old = ui_node_by_id(s, id);
  if (!old || old->pass == ui->pass) return old ? id : 0;
  const ui_node *parent = ui_at(s, old->parent);
  if (parent->pass != ui->pass) return 0;
  for (uint32_t i = parent->first_child; i; i = ui_at(s, i)->next) {
    ui_node *n = ui_at(s, i);
    if (n->ordinal != old->ordinal) continue;
    if (n->born != ui->pass || n->decl.widget != old->decl.widget) return 0;
    // Rows with keys stand for data: a press on one must not reach another.
    if (!keyed_too && (n->decl.box.key || old->decl.box.key)) return 0;
    n->hover_t = old->hover_t;
    n->press_t = old->press_t;
    return n->id;
  }
  return 0;
}

static void heal(spfx_ui *ui, ui_surface *s) {
  if (s->focus) {
    uint64_t next = successor(ui, s, s->focus, true);
    if (next && next != s->focus) {
      s->focus = next;
      s->dirty = true;
    }
  }
  if (s->hot) s->hot = successor(ui, s, s->hot, true);
  if (s->under) s->under = successor(ui, s, s->under, true);
  if (s->active) {
    s->active = successor(ui, s, s->active, false);
    if (!s->active) ui_release_pointer(ui, s);
  }
  // Nobody was told what happened, because the box got a new name in the same build. Tell its successor in
  // the next one, but don't chase a name that changes in every build.
  bool again = s->redeliver;
  s->redeliver = false;
  if (s->signal_id && !again) {
    uint64_t next = successor(ui, s, s->signal_id, false);
    if (next && next != s->signal_id) {
      if (s->released == s->signal_id) s->released = next;
      s->signal_id = next;
      s->redeliver = s->dirty = true;
    }
  }
}

static void settle_edit(spfx_ui *ui, ui_surface *s) {
  const ui_node *node = ui_node_by_id(s, s->editing);
  if (s->editing && (!node || node->pass != ui->pass || s->commit_edit)) {
    s->editing = 0;
    s->dirty = true;
  }
  s->was_editing = s->editing != 0;
}

static void find_order(spfx_ui *ui, ui_surface *s) {
  BAS_RESERVE(ui->allocator, &s->order, (int)s->box_count + 2);
  s->order.count = 0;
  uint32_t i = s->root;
  while (i) {
    ui_node *n = ui_at(s, i);
    n->order = (uint32_t)s->order.count;
    s->order.items[s->order.count++] = i;
    if (n->first_child) {
      i = n->first_child;
      continue;
    }
    for (;;) { // Back up to the next branch.
      n = ui_at(s, i);
      n->end = (uint32_t)s->order.count;
      if (n->next || !n->parent) break;
      i = n->parent;
    }
    i = n->next;
  }
}

void ui_build_end(spfx_ui *ui, ui_surface *surface) {
  BAS_ASSERT(ui->depth == 0 && ui->ignored == 0, "A UI box was begun but not ended.");
  if (surface->overlay) link_child(surface, ui_at(surface, surface->root), ui_at(surface, surface->overlay));
  find_order(ui, surface);
  heal(ui, surface);
  settle_edit(ui, surface);
  ui_focus_settle(surface, ui->pass);
  if (surface->by_id.count != (uint32_t)surface->order.count) {
    for (uint32_t i = 1; i < surface->node_count; i++) {
      ui_node *n = ui_at(surface, i);
      if (n->id && n->pass != ui->pass) node_drop(ui, surface, n);
    }
  }
  ui->building = NULL;
  ui->arena = NULL;
  ui->depth = ui->ignored = 0;
}
