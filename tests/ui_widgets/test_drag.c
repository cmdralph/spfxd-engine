// Rows of a tree dragged to another place: what is offered where, what goes along, what ends it without a
// move, and what a drag over thousands of rows asks of the model.
#include "helpers.h"

#include <stdlib.h>

#define NODES  5200
#define NAMED  7
#define ROW_AT 24.0f // The row height at comfortable density is checked before it is relied on.

typedef struct node {
  uint64_t parent;
  int count;
  uint64_t children[NAMED + 1];
  char name[16];
  bool gone, selected;
} node;

typedef struct garden {
  node nodes[NODES + 1];
  uint64_t *roots;
  int64_t root_count;
  uint64_t version;
  spfx_ui_tree *tree;
  // What the tree asked and did.
  uint64_t moved[8], to, after, activated;
  int64_t moved_count;
  int moves, asked;
  int64_t calls; // Of every callback, to see that a frame asks little.
  // What the program says.
  bool refuse, no_callbacks, nonsense;
  uint64_t refuse_parent;
  bool shown[NODES + 1]; // A filter; all true without one.
  float width, height;
} garden;

static uint64_t *list_of(garden *g, uint64_t parent, int64_t *count) {
  if (!parent) {
    *count = g->root_count;
    return g->roots;
  }
  *count = g->nodes[parent].count;
  return g->nodes[parent].children;
}

static bool listed(const garden *g, uint64_t id) {
  return id && id <= NODES && !g->nodes[id].gone && g->shown[id];
}

static int64_t child_count(void *user, uint64_t id) {
  garden *g = user;
  g->calls++;
  if (id > NODES) return 0;
  int64_t count, n = 0;
  const uint64_t *list = list_of(g, id, &count);
  if (!id && g->root_count > 100) return count; // Too many to filter here.
  for (int64_t i = 0; i < count; i++) n += listed(g, list[i]);
  return n;
}

static uint64_t child(void *user, uint64_t id, int64_t index) {
  garden *g = user;
  g->calls++;
  if (id > NODES || index < 0) return 0;
  int64_t count;
  const uint64_t *list = list_of(g, id, &count);
  if (!id && g->root_count > 100) return index < count ? list[index] : 0;
  for (int64_t i = 0; i < count; i++)
    if (listed(g, list[i]) && !index--) return list[i];
  return 0;
}

static uint64_t parent_of(void *user, uint64_t id) {
  garden *g = user;
  g->calls++;
  if (g->nonsense) return id; // Itself: a loop for whoever follows it.
  return id <= NODES ? g->nodes[id].parent : 0;
}

static const char *name_of(void *user, uint64_t id) {
  garden *g = user;
  g->calls++;
  if (g->nonsense && id == 2) return NULL;
  return id <= NODES && !g->nodes[id].gone ? g->nodes[id].name : NULL;
}

static bool is_selected(void *user, uint64_t id) {
  garden *g = user;
  g->calls++;
  return id <= NODES && g->nodes[id].selected;
}

static void select_nodes(void *user, const uint64_t *nodes, int64_t count, spfx_ui_select_mode mode) {
  garden *g = user;
  if (mode == SPFX_UI_SELECT_SET)
    for (int i = 0; i <= NODES; i++) g->nodes[i].selected = false;
  for (int64_t i = 0; i < count; i++)
    if (nodes[i] <= NODES) g->nodes[nodes[i]].selected = mode != SPFX_UI_SELECT_REMOVE;
}

static bool can_move(void *user, const uint64_t *nodes, int64_t count, uint64_t parent, uint64_t after) {
  garden *g = user;
  (void)nodes;
  (void)count;
  (void)after;
  g->asked++;
  return !g->refuse && !(g->refuse_parent && parent == g->refuse_parent);
}

static void move(void *user, const uint64_t *nodes, int64_t count, uint64_t parent, uint64_t after) {
  garden *g = user;
  g->moves++;
  g->moved_count = count;
  for (int64_t i = 0; i < count && i < BAS_COUNT(g->moved); i++) g->moved[i] = nodes[i];
  g->to = parent;
  g->after = after;
}

static void build(spfx_ui *ui, void *user) {
  garden *g = user;
  spfx_ui_tree_model model = {.user = g,
                              .version = g->version,
                              .child_count = child_count,
                              .child = child,
                              .parent = parent_of,
                              .name = name_of,
                              .selected = is_selected,
                              .select = select_nodes};
  if (!g->no_callbacks) {
    model.can_move = can_move;
    model.move = move;
  }
  spfx_ui_tree_begin(ui, "Scene", g->tree, &model, NULL);
  spfx_ui_tree_row row;
  while (spfx_ui_tree_next(ui, &row)) {
    const char *name = g->nodes[row.node].name;
    spfx_ui_label(ui, name, NULL);
  }
  spfx_ui_tree_result result = spfx_ui_tree_end(ui);
  if (result.activated) g->activated = result.activated;
}

static void add(garden *g, uint64_t id, uint64_t parent, const char *name) {
  node *n = &g->nodes[id];
  n->parent = parent;
  snprintf(n->name, sizeof(n->name), "%s", name);
  if (parent)
    g->nodes[parent].children[g->nodes[parent].count++] = id;
  else
    g->roots[g->root_count++] = id;
}

// Alpha (apple, avocado (pip)), Beta, Cherry (kirsch); Alpha and avocado are open, Cherry is closed.
static garden *open_garden(ui_fixture *f, float scale) {
  garden *g = calloc(1, sizeof(*g));
  g->roots = calloc(NODES, sizeof(*g->roots));
  for (int i = 0; i <= NODES; i++) g->shown[i] = true;
  add(g, 1, 0, "Alpha");
  add(g, 2, 0, "Beta");
  add(g, 3, 0, "Cherry");
  add(g, 4, 1, "apple");
  add(g, 5, 1, "avocado");
  add(g, 6, 5, "pip");
  add(g, 7, 3, "kirsch");
  g->version = 1;
  g->tree = spfx_ui_tree_create((spfx_allocator){0});
  spfx_ui_tree_set_open(g->tree, 1, true);
  spfx_ui_tree_set_open(g->tree, 5, true);
  ui_fixture_open_with(
      f, &(spfx_ui_desc){0},
      &(spfx_ui_surface_desc){
          .width = 300 * scale, .height = 300 * scale, .scale = scale, .build = build, .user = g});
  g->width = 300;
  g->height = 300;
  settle(f);
  return g;
}

static void close_garden(ui_fixture *f, garden *g) {
  ui_fixture_close(f);
  spfx_ui_tree_destroy(g->tree);
  free(g->roots);
  free(g);
}

// Pointer events are in pixels, rectangles in points.
static void at(ui_fixture *f, spfx_ui_event_type type, float x, float y) {
  float scale = ui_inner(f)->scale;
  pointer(f, type, x * scale, y * scale);
}

// A point in the row, `share` of its height down and `level` indents in.
static spfx_vec2 spot(ui_fixture *f, const char *name, float share, float x) {
  spfx_rect r = ui_rect_at(f, name);
  return (spfx_vec2){x, r.y + r.h * share};
}

static void press_row(ui_fixture *f, const char *name) {
  spfx_vec2 p = spot(f, name, 0.5f, 200);
  at(f, SPFX_UI_EVENT_POINTER_MOVE, p.x, p.y);
  at(f, SPFX_UI_EVENT_POINTER_DOWN, p.x, p.y);
}

static void drag_to(ui_fixture *f, spfx_vec2 p) {
  at(f, SPFX_UI_EVENT_POINTER_MOVE, p.x, p.y);
  settle(f);
}

static void release(ui_fixture *f, spfx_vec2 p) {
  at(f, SPFX_UI_EVENT_POINTER_UP, p.x, p.y);
  settle(f);
}

// Drags the row `from` and lets it go on `name`.
static void drop_on(ui_fixture *f, const char *from, const char *name, float share, float x) {
  press_row(f, from);
  spfx_vec2 p = spot(f, name, share, x);
  drag_to(f, p);
  release(f, p);
}

#define CHECK_MOVE(g, parent_, after_)                                                                       \
  do {                                                                                                       \
    CHECK_INT((g)->moves, 1);                                                                                \
    CHECK_INT((g)->to, parent_);                                                                             \
    CHECK_INT((g)->after, after_);                                                                           \
    (g)->moves = 0;                                                                                          \
  } while (0)

// ---- Every kind of drop ----

TEST(the_quarters_of_a_row_mean_before_into_and_after) {
  for (int i = 0; i < 2; i++) {
    ui_fixture f;
    garden *g = open_garden(&f, i ? 2.0f : 1.0f);
    drop_on(&f, "Beta", "apple", 0.1f, 200);
    CHECK_MOVE(g, 1, 0);
    CHECK_INT(g->moved_count, 1);
    CHECK_INT(g->moved[0], 2);
    drop_on(&f, "Beta", "apple", 0.9f, 200);
    CHECK_MOVE(g, 1, 4);
    drop_on(&f, "Beta", "apple", 0.5f, 200);
    CHECK_MOVE(g, 4, 0);
    drop_on(&f, "Beta", "Cherry", 0.5f, 200); // Into: after what it holds already.
    CHECK_MOVE(g, 3, 7);
    drop_on(&f, "Beta", "Alpha", 0.9f, 200);
    CHECK_MOVE(g, 1, 0); // Below an open row: its first child.
    drop_on(&f, "Cherry", "Alpha", 0.1f, 200);
    CHECK_MOVE(g, 0, 0);
    CHECK_INT(g->moved[0], 3);
    close_garden(&f, g);
  }
}

TEST(the_pointer_chooses_the_level_at_the_end_of_a_deep_branch) {
  ui_fixture f;
  garden *g = open_garden(&f, 1);
  drop_on(&f, "Cherry", "pip", 0.9f, 250);
  CHECK_MOVE(g, 5, 6); // Far right: after pip itself.
  float indent = spfx_ui_points(f.ui, SPFX_UI_N_INDENT);
  drop_on(&f, "Cherry", "pip", 0.9f, ui_rect_at(&f, "pip").x + indent * 1.5f);
  CHECK_MOVE(g, 1, 5);
  drop_on(&f, "Cherry", "pip", 0.9f, 2);
  CHECK_MOVE(g, 0, 1);
  drop_on(&f, "Cherry", "pip", 0.1f, 2); // Before a row is before it, wherever the pointer is.
  CHECK_MOVE(g, 5, 0);
  // Below the last row there is only the level to choose.
  press_row(&f, "Beta");
  spfx_vec2 below = {250, ui_rect_at(&f, "Cherry").y + 3 * ui_rect_at(&f, "Cherry").h};
  drag_to(&f, below);
  release(&f, below);
  CHECK_MOVE(g, 0, 3);
  close_garden(&f, g);
}

TEST(a_drag_starts_after_the_slop_and_a_short_one_is_a_press) {
  ui_fixture f;
  garden *g = open_garden(&f, 1);
  press_row(&f, "Beta");
  spfx_vec2 p = spot(&f, "Beta", 0.5f, 203);
  drag_to(&f, p);
  LACKS(&f, "tooltip");
  CHECK(g->nodes[2].selected);
  release(&f, p);
  CHECK(g->nodes[2].selected);
  CHECK_INT(g->moves, 0);
  press_row(&f, "Alpha");
  drag_to(&f, spot(&f, "Alpha", 0.5f, 206));
  SEES(&f, "tooltip \"Alpha\"");
  release(&f, spot(&f, "Alpha", 0.5f, 206));
  CHECK(g->nodes[1].selected && !g->nodes[2].selected); // The press chose it, and the drag took it.
  close_garden(&f, g);
}

// ---- Several nodes ----

static void click_with(ui_fixture *f, const char *name, uint8_t mods) {
  spfx_vec2 p = spot(f, name, 0.5f, 200);
  spfx_ui_event e = {.type = SPFX_UI_EVENT_POINTER_DOWN, .x = p.x, .y = p.y, .mods = mods};
  spfx_ui_feed(f->ui, f->surface, &e);
  e.type = SPFX_UI_EVENT_POINTER_UP;
  spfx_ui_feed(f->ui, f->surface, &e);
  settle(f);
}

TEST(a_selected_row_takes_the_selection_in_the_order_of_the_tree) {
  ui_fixture f;
  garden *g = open_garden(&f, 1);
  click_with(&f, "Beta", 0);
  click_with(&f, "apple", SPFX_UI_MOD_PRIMARY);
  click_with(&f, "pip", SPFX_UI_MOD_PRIMARY);
  CHECK(g->nodes[2].selected && g->nodes[4].selected && g->nodes[6].selected);
  press_row(&f, "pip"); // One of several: they all stay selected until it is let go.
  CHECK(g->nodes[2].selected && g->nodes[4].selected && g->nodes[6].selected);
  spfx_vec2 p = spot(&f, "Cherry", 0.9f, 2);
  drag_to(&f, p);
  SEES(&f, "tooltip \"3 things\"");
  release(&f, p);
  CHECK_INT(g->moved_count, 3);
  CHECK_INT(g->moved[0], 4);
  CHECK_INT(g->moved[1], 6);
  CHECK_INT(g->moved[2], 2);
  CHECK_MOVE(g, 0, 3);
  CHECK(g->nodes[2].selected && g->nodes[4].selected && g->nodes[6].selected);
  // A press that stays one selects only that row.
  click_with(&f, "apple", 0);
  CHECK(g->nodes[4].selected && !g->nodes[2].selected && !g->nodes[6].selected);
  // Another row goes alone.
  drop_on(&f, "Beta", "Cherry", 0.1f, 200);
  CHECK_INT(g->moved_count, 1);
  CHECK_INT(g->moved[0], 2);
  CHECK(g->nodes[2].selected && !g->nodes[4].selected); // Pressing it chose it.
  g->moves = 0;
  close_garden(&f, g);
}

TEST(what_is_inside_a_dragged_node_goes_with_it_and_hidden_selected_nodes_go_too) {
  ui_fixture f;
  garden *g = open_garden(&f, 1);
  g->nodes[1].selected = g->nodes[6].selected = g->nodes[7].selected = true; // kirsch is in closed Cherry.
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  drop_on(&f, "Alpha", "Beta", 0.9f, 200);
  CHECK_INT(g->moved_count, 2);
  CHECK_INT(g->moved[0], 1);
  CHECK_INT(g->moved[1], 7);
  CHECK_MOVE(g, 0, 2);
  close_garden(&f, g);
}

TEST(after_is_never_one_of_the_nodes_that_move) {
  ui_fixture f;
  garden *g = open_garden(&f, 1);
  drop_on(&f, "Beta", "Cherry", 0.1f, 200); // Right where it is.
  CHECK_MOVE(g, 0, 1);
  drop_on(&f, "avocado", "Alpha", 0.5f, 200); // Into its own parent, where it is the last child.
  CHECK_MOVE(g, 1, 4);
  close_garden(&f, g);
}

TEST(a_filtered_tree_moves_after_the_sibling_that_shows_above) {
  ui_fixture f;
  garden *g = open_garden(&f, 1);
  g->shown[2] = false;
  g->version++;
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  LACKS(&f, "Beta");
  drop_on(&f, "apple", "Cherry", 0.1f, 2);
  CHECK_MOVE(g, 0, 1);
  close_garden(&f, g);
}

// ---- What is refused and what ends it ----

static spfx_ui_cursor cursor_of(ui_fixture *f) {
  return ui_inner(f)->cursor;
}

// The line between two rows, 2 points high, or the edge of 2 points around one, both in the accent colour.
static const ui_quad *drop_mark(ui_fixture *f) {
  const ui_surface *s = ui_inner(f);
  spfx_color c = f->ui->usual.colors[SPFX_UI_C_ACCENT];
  const uint8_t accent[4] = {(uint8_t)(c.r * 255 + 0.5f), (uint8_t)(c.g * 255 + 0.5f),
                             (uint8_t)(c.b * 255 + 0.5f), 255};
  float two = 2 * s->scale;
  for (int i = 0; i < s->quads.count; i++) {
    const ui_quad *q = &s->quads.items[i];
    bool line = memcmp(q->color, accent, 4) == 0 && q->rect[3] - q->rect[1] == two &&
                q->rect[2] - q->rect[0] > 100 * s->scale;
    bool edge = (float)q->border == 4 * two && memcmp(q->border_color, accent, 4) == 0 && q->color[3] == 0 &&
                q->rect[2] - q->rect[0] > 100 * s->scale;
    if (line || edge) return q;
  }
  return NULL;
}

static bool line_shows(ui_fixture *f) {
  return drop_mark(f) != NULL;
}

// The mark is drawn where the move would go: at the indent of its level, or around the row.
TEST(the_mark_is_a_line_at_the_indent_or_an_edge_around_the_row) {
  for (int i = 0; i < 2; i++) {
    float scale = i ? 2.0f : 1.0f;
    ui_fixture f;
    garden *g = open_garden(&f, scale);
    spfx_rect apple = ui_rect_at(&f, "apple");
    press_row(&f, "Beta");
    drag_to(&f, spot(&f, "apple", 0.1f, 200));
    CHECK(drop_mark(&f) != NULL);
    float line_x = drop_mark(&f)->rect[0];
    CHECK_NEAR((drop_mark(&f)->rect[1] + drop_mark(&f)->rect[3]) / 2, apple.y * scale, 0.6);
    drag_to(&f, spot(&f, "pip", 0.9f, 250));
    float indent = spfx_ui_points(f.ui, SPFX_UI_N_INDENT);
    CHECK_NEAR(drop_mark(&f)->rect[0] - line_x, indent * scale, 0.6);
    drag_to(&f, spot(&f, "apple", 0.5f, 200));
    const ui_quad *edge = drop_mark(&f);
    CHECK(edge && edge->border);
    CHECK_NEAR(edge->rect[1], apple.y * scale, 0.6);
    CHECK_NEAR(edge->rect[3], (apple.y + apple.h) * scale, 0.6);
    release(&f, spot(&f, "apple", 0.5f, 200));
    CHECK(!line_shows(&f));
    close_garden(&f, g);
  }
}

TEST(where_the_program_says_no_nothing_is_offered) {
  ui_fixture f;
  garden *g = open_garden(&f, 1);
  press_row(&f, "Beta");
  drag_to(&f, spot(&f, "apple", 0.5f, 200));
  CHECK(line_shows(&f));
  CHECK_INT(cursor_of(&f), SPFX_UI_CURSOR_ARROW);
  g->refuse_parent = 4;
  spfx_vec2 p = spot(&f, "apple", 0.5f, 201);
  drag_to(&f, p);
  CHECK(!line_shows(&f));
  CHECK_INT(cursor_of(&f), SPFX_UI_CURSOR_NO);
  SEES(&f, "tooltip \"Beta\"");
  release(&f, p);
  CHECK_INT(g->moves, 0);
  LACKS(&f, "tooltip");
  CHECK_INT(cursor_of(&f), SPFX_UI_CURSOR_ARROW);
  // A place inside itself isn't even asked about.
  g->refuse_parent = 0;
  press_row(&f, "Alpha");
  int asked = g->asked;
  p = spot(&f, "pip", 0.5f, 200);
  drag_to(&f, p);
  CHECK_INT(g->asked, asked);
  CHECK_INT(cursor_of(&f), SPFX_UI_CURSOR_NO);
  release(&f, p);
  CHECK_INT(g->moves, 0);
  close_garden(&f, g);
}

static void start_over_cherry(ui_fixture *f, garden *g) {
  press_row(f, "Beta");
  drag_to(f, spot(f, "apple", 0.1f, 200));
  SEES(f, "tooltip \"Beta\"");
  CHECK_INT(g->moves, 0);
}

TEST(escape_focus_loss_and_a_node_that_goes_end_it_without_a_move) {
  ui_fixture f;
  garden *g = open_garden(&f, 1);
  spfx_vec2 p = {200, 40};

  start_over_cherry(&f, g);
  CHECK(ui_feed_key(&f, SPFX_UI_KEY_ESCAPE, 0)); // Taken from the game while the drag runs.
  settle(&f);
  LACKS(&f, "tooltip");
  release(&f, p);
  CHECK_INT(g->moves, 0);
  CHECK(g->nodes[2].selected); // Giving up the move leaves the row chosen.
  CHECK_INT(cursor_of(&f), SPFX_UI_CURSOR_ARROW);

  start_over_cherry(&f, g);
  ui_feed_nav(&f, SPFX_UI_NAV_CANCEL);
  settle(&f);
  LACKS(&f, "tooltip");
  release(&f, p);
  CHECK_INT(g->moves, 0);

  start_over_cherry(&f, g);
  spfx_ui_feed(f.ui, f.surface, &(spfx_ui_event){.type = SPFX_UI_EVENT_FOCUS_LOST});
  settle(&f);
  LACKS(&f, "tooltip");
  release(&f, p);
  CHECK_INT(g->moves, 0);

  start_over_cherry(&f, g);
  g->nodes[2].gone = true;
  g->version++;
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  LACKS(&f, "tooltip");
  release(&f, p);
  CHECK_INT(g->moves, 0);
  close_garden(&f, g);
}

TEST(one_of_several_that_goes_ends_it_and_one_that_the_program_moves_does_not) {
  ui_fixture f;
  garden *g = open_garden(&f, 1);
  g->version = 0; // Read again every build.
  g->nodes[2].selected = g->nodes[7].selected = true;
  press_row(&f, "Beta");
  drag_to(&f, spot(&f, "apple", 0.1f, 200));
  SEES(&f, "tooltip \"2 things\"");
  // kirsch moves to avocado by some other hand.
  g->nodes[3].count = 0;
  g->nodes[7].parent = 5;
  g->nodes[5].children[g->nodes[5].count++] = 7;
  settle(&f);
  SEES(&f, "tooltip \"2 things\"");
  g->nodes[7].gone = true;
  settle(&f);
  LACKS(&f, "tooltip");
  release(&f, spot(&f, "apple", 0.1f, 200));
  CHECK_INT(g->moves, 0);
  close_garden(&f, g);
}

static void press_with(ui_fixture *f, const char *name, uint8_t mods, bool touch) {
  spfx_vec2 p = spot(f, name, 0.5f, 200);
  spfx_ui_event e = {.type = SPFX_UI_EVENT_POINTER_DOWN, .x = p.x, .y = p.y, .mods = mods, .touch = touch};
  spfx_ui_feed(f->ui, f->surface, &e);
  ui_step(f); // One frame: a choice made by the press shows in it.
}

static void let_go_with(ui_fixture *f, const char *name, bool touch) {
  spfx_vec2 p = spot(f, name, 0.5f, 200);
  spfx_ui_feed(f->ui, f->surface,
               &(spfx_ui_event){.type = SPFX_UI_EVENT_POINTER_UP, .x = p.x, .y = p.y, .touch = touch});
  settle(f);
}

// Which of Alpha, Beta, Cherry and apple are chosen.
#define CHECK_CHOSEN(g, a, b, c, d)                                                                          \
  do {                                                                                                       \
    CHECK_INT((g)->nodes[1].selected, a);                                                                    \
    CHECK_INT((g)->nodes[2].selected, b);                                                                    \
    CHECK_INT((g)->nodes[3].selected, c);                                                                    \
    CHECK_INT((g)->nodes[4].selected, d);                                                                    \
  } while (0)

TEST(a_press_chooses_a_row_that_is_not_chosen_and_otherwise_waits_to_be_let_go) {
  ui_fixture f;
  garden *g = open_garden(&f, 1);
  press_with(&f, "Beta", 0, false);
  CHECK_CHOSEN(g, 0, 1, 0, 0);
  let_go_with(&f, "Beta", false);
  CHECK_CHOSEN(g, 0, 1, 0, 0);

  press_with(&f, "Cherry", SPFX_UI_MOD_PRIMARY, false); // Cmd waits, also for a row that isn't chosen.
  CHECK_CHOSEN(g, 0, 1, 0, 0);
  let_go_with(&f, "Cherry", false);
  CHECK_CHOSEN(g, 0, 1, 1, 0);

  press_with(&f, "Beta", 0, false); // One of several: it may be the start of dragging all of them.
  CHECK_CHOSEN(g, 0, 1, 1, 0);
  let_go_with(&f, "Beta", false);
  CHECK_CHOSEN(g, 0, 1, 0, 0);

  press_with(&f, "Beta", SPFX_UI_MOD_PRIMARY, false);
  CHECK_CHOSEN(g, 0, 1, 0, 0);
  let_go_with(&f, "Beta", false);
  CHECK_CHOSEN(g, 0, 0, 0, 0);

  press_with(&f, "Alpha", 0, false);
  let_go_with(&f, "Alpha", false);
  press_with(&f, "Beta", SPFX_UI_MOD_SHIFT, false); // A range is chosen at once, as ever.
  CHECK_CHOSEN(g, 1, 1, 0, 1);
  let_go_with(&f, "Beta", false);
  CHECK_CHOSEN(g, 1, 1, 0, 1);
  CHECK_INT(g->moves, 0);
  close_garden(&f, g);
}

// A finger's press may be the start of scrolling, so it chooses nothing until it is let go.
TEST(a_finger_chooses_on_letting_go_and_a_drag_by_one_chooses_nothing) {
  ui_fixture f;
  garden *g = open_garden(&f, 1);
  press_with(&f, "Beta", 0, true);
  CHECK_CHOSEN(g, 0, 0, 0, 0);
  let_go_with(&f, "Beta", true);
  CHECK_CHOSEN(g, 0, 1, 0, 0);

  press_with(&f, "Cherry", 0, true); // The tree has nothing to scroll, so this finger drags.
  spfx_vec2 to = spot(&f, "apple", 0.1f, 200);
  spfx_ui_event e = {.type = SPFX_UI_EVENT_POINTER_MOVE, .x = to.x, .y = to.y, .touch = true};
  spfx_ui_feed(f.ui, f.surface, &e);
  settle(&f);
  SEES(&f, "tooltip \"Cherry\"");
  e.type = SPFX_UI_EVENT_POINTER_UP;
  spfx_ui_feed(f.ui, f.surface, &e);
  settle(&f);
  CHECK_MOVE(g, 1, 0);
  CHECK_CHOSEN(g, 0, 1, 0, 0);
  close_garden(&f, g);
}

TEST(a_tree_without_the_callbacks_selects_on_the_press_and_drags_nothing) {
  ui_fixture f;
  garden *g = open_garden(&f, 1);
  g->no_callbacks = true;
  press_row(&f, "Beta");
  CHECK(g->nodes[2].selected);
  drag_to(&f, spot(&f, "apple", 0.5f, 200));
  LACKS(&f, "tooltip");
  CHECK(!line_shows(&f));
  CHECK(!ui_feed_key(&f, SPFX_UI_KEY_ESCAPE, 0));
  release(&f, spot(&f, "apple", 0.5f, 200));
  close_garden(&f, g);
}

TEST(a_double_click_still_activates_a_draggable_row_and_a_drag_does_not) {
  ui_fixture f;
  garden *g = open_garden(&f, 1);
  spfx_vec2 p = spot(&f, "Beta", 0.5f, 200);
  spfx_ui_event e = {.x = p.x, .y = p.y};
  for (e.clicks = 1; e.clicks <= 2; e.clicks++) {
    CHECK_INT(g->activated, 0);
    e.type = SPFX_UI_EVENT_POINTER_DOWN;
    spfx_ui_feed(f.ui, f.surface, &e);
    e.type = SPFX_UI_EVENT_POINTER_UP;
    spfx_ui_feed(f.ui, f.surface, &e);
    settle(&f);
  }
  CHECK_INT(g->activated, 2);
  g->activated = 0;
  e.type = SPFX_UI_EVENT_POINTER_DOWN;
  spfx_ui_feed(f.ui, f.surface, &e);
  at(&f, SPFX_UI_EVENT_POINTER_MOVE, p.x + 20, p.y);
  e.type = SPFX_UI_EVENT_POINTER_UP;
  e.x += 20;
  spfx_ui_feed(f.ui, f.surface, &e);
  settle(&f);
  CHECK_INT(g->activated, 0);
  close_garden(&f, g);
}

TEST(a_finger_that_scrolls_the_tree_selects_and_drags_nothing) {
  ui_fixture f;
  garden *g = open_garden(&f, 1);
  for (uint64_t i = 10; i < 40; i++) add(g, i, 0, "more");
  g->version++;
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  spfx_vec2 p = spot(&f, "Cherry", 0.5f, 200);
  spfx_ui_event e = {.type = SPFX_UI_EVENT_POINTER_DOWN, .x = p.x, .y = p.y, .touch = true};
  spfx_ui_feed(f.ui, f.surface, &e);
  settle(&f);
  e.type = SPFX_UI_EVENT_POINTER_MOVE;
  e.y -= 60;
  spfx_ui_feed(f.ui, f.surface, &e);
  settle(&f);
  LACKS(&f, "tooltip");
  e.type = SPFX_UI_EVENT_POINTER_UP;
  spfx_ui_feed(f.ui, f.surface, &e);
  settle(&f);
  CHECK(!g->nodes[3].selected);
  CHECK_INT(g->moves, 0);
  close_garden(&f, g);
}

// ---- Closed rows, edges and long trees ----

TEST(a_closed_row_opens_under_a_resting_drag_and_closes_if_the_drop_goes_elsewhere) {
  ui_fixture f;
  garden *g = open_garden(&f, 1);
  press_row(&f, "Beta");
  drag_to(&f, spot(&f, "Cherry", 0.5f, 200));
  wait_ms(&f, 400);
  LACKS(&f, "treeitem \"kirsch\"");
  wait_ms(&f, 300);
  SEES(&f, "treeitem \"kirsch\"");
  spfx_vec2 p = spot(&f, "apple", 0.1f, 200);
  drag_to(&f, p);
  CHECK(spfx_ui_tree_is_open(g->tree, 3)); // Still open while the drag goes on.
  release(&f, p);
  CHECK_MOVE(g, 1, 0);
  CHECK(!spfx_ui_tree_is_open(g->tree, 3));

  press_row(&f, "Beta");
  drag_to(&f, spot(&f, "Cherry", 0.5f, 200));
  wait_ms(&f, 700);
  p = spot(&f, "kirsch", 0.9f, 250);
  drag_to(&f, p);
  release(&f, p);
  CHECK_MOVE(g, 3, 7);
  CHECK(spfx_ui_tree_is_open(g->tree, 3)); // Dropped into it, so it stays.

  spfx_ui_tree_set_open(g->tree, 3, false);
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  press_row(&f, "Beta");
  drag_to(&f, spot(&f, "Cherry", 0.5f, 200));
  wait_ms(&f, 700);
  ui_feed_key(&f, SPFX_UI_KEY_ESCAPE, 0);
  settle(&f);
  CHECK(!spfx_ui_tree_is_open(g->tree, 3));
  release(&f, spot(&f, "Cherry", 0.5f, 200));
  close_garden(&f, g);
}

static void many_roots(ui_fixture *f, garden *g, int count) {
  for (int i = 0; i < count; i++) {
    char name[16];
    snprintf(name, sizeof(name), "n%d", i);
    add(g, (uint64_t)(100 + i), 0, name);
  }
  g->version++;
  spfx_ui_invalidate(f->ui, f->surface);
  settle(f);
}

static double scroll_of(ui_fixture *f) {
  return ui_node_by_id(ui_inner(f), ui_id_at(f, "Scene").id)->scroll[UI_Y];
}

static void frames(ui_fixture *f, int count) {
  for (int i = 0; i < count; i++) ui_step(f);
}

TEST(the_tree_scrolls_near_its_edges_faster_the_nearer) {
  ui_fixture f;
  garden *g = open_garden(&f, 1);
  many_roots(&f, g, 200);
  press_row(&f, "Beta");
  drag_to(&f, (spfx_vec2){200, 150});
  frames(&f, 10);
  CHECK_NEAR(scroll_of(&f), 0, 0.01);
  drag_to(&f, (spfx_vec2){200, 285});
  double before = scroll_of(&f);
  frames(&f, 30);
  double slow = scroll_of(&f) - before;
  CHECK(slow > 1);
  drag_to(&f, (spfx_vec2){200, 298});
  before = scroll_of(&f);
  frames(&f, 30);
  double fast = scroll_of(&f) - before;
  CHECK(fast > slow * 1.5);
  SEES(&f, "tooltip \"Beta\"");
  drag_to(&f, (spfx_vec2){200, 2});
  before = scroll_of(&f);
  frames(&f, 10);
  CHECK(scroll_of(&f) < before);
  // It stops at the start, and then asks for no more frames than anything does.
  frames(&f, 300);
  CHECK_NEAR(scroll_of(&f), 0, 0.01);
  release(&f, (spfx_vec2){200, 2});
  close_garden(&f, g);
}

TEST(a_drag_over_thousands_of_rows_keeps_its_row_and_asks_little) {
  ui_fixture f;
  garden *g = open_garden(&f, 1);
  many_roots(&f, g, 5000);
  press_row(&f, "Beta");
  drag_to(&f, (spfx_vec2){200, 150});
  g->calls = 0;
  drag_to(&f, (spfx_vec2){200, 160});
  CHECK(g->calls < 400);
  drag_to(&f, (spfx_vec2){200, 298});
  g->calls = 0;
  frames(&f, 200);
  CHECK(g->calls < 200 * 200);
  CHECK(scroll_of(&f) > 500);
  SEES(&f, "tooltip \"Beta\""); // The dragged row is long out of view.
  SEES(&f, "treeitem \"Beta\"");
  spfx_vec2 p = {200, 150};
  drag_to(&f, p);
  release(&f, p);
  CHECK_INT(g->moves, 1);
  CHECK_INT(g->moved[0], 2);
  CHECK(g->to >= 100 || g->after >= 100);
  close_garden(&f, g);
}

TEST(a_model_that_says_nonsense_is_survived) {
  ui_fixture f;
  garden *g = open_garden(&f, 1);
  g->nonsense = true; // Every node is its own parent, and Beta has no name.
  g->nodes[2].selected = g->nodes[4].selected = true;
  // Cherry holds itself: a loop inside a closed branch.
  g->nodes[3].children[g->nodes[3].count++] = 3;
  press_row(&f, "apple");
  drag_to(&f, spot(&f, "Cherry", 0.9f, 2));
  SEES(&f, "tooltip \"2 things\"");
  release(&f, spot(&f, "Cherry", 0.9f, 2));
  CHECK_MOVE(g, 0, 3);
  press_row(&f, "Cherry");
  drag_to(&f, spot(&f, "pip", 0.9f, 2));
  release(&f, spot(&f, "pip", 0.9f, 2));
  CHECK_MOVE(g, 0, 1);
  close_garden(&f, g);
}
