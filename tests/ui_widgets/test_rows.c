// Virtual lists and trees: only what shows is built, a focused row survives, and the hierarchy opens, selects
// and finds.
#include "helpers.h"

// ---- The list ----

typedef struct table {
  int64_t count;
  int64_t added;   // Rows put in at the front; keys keep naming the same things.
  int64_t removed; // The place + 1 of a row taken out; 0: none.
  bool keyed, stick;
  bool reversed; // Sorted the other way round.
} table;

// What the row at this place names.
static int64_t item_at(const table *a, int64_t row) {
  if (a->reversed) row = a->count - 1 - row;
  return (a->removed && row >= a->removed - 1 ? row + 1 : row) - a->added;
}

static uint64_t key_of(void *user, int64_t row) {
  return (uint64_t)(item_at(user, row) + 100000);
}

static void list_build(spfx_ui *ui, void *user) {
  table *a = user;
  spfx_ui_begin(ui, UI_BOX(.width = SPFX_UI_GROW));
  spfx_ui_button(ui, "Before", NULL);
  spfx_ui_list_begin(ui, "Items",
                     &(spfx_ui_list_desc){.box = {.height = SPFX_UI_PT(260)},
                                          .count = a->count,
                                          .key = a->keyed ? key_of : NULL,
                                          .user = a,
                                          .stick_to_end = a->stick});
  int64_t row;
  while (spfx_ui_list_next(ui, &row)) {
    char text[32];
    snprintf(text, sizeof(text), "row %lld", (long long)item_at(a, row));
    spfx_ui_label(ui, text, NULL);
  }
  spfx_ui_list_end(ui);
  spfx_ui_button(ui, "After", NULL);
  spfx_ui_end(ui);
}

static void open_table(ui_fixture *f, table *a) {
  ui_fixture_open(f, 300, 340, list_build, a);
  settle(f);
}

static void wheel(ui_fixture *f, float x, float y, float notches) {
  spfx_ui_feed(f->ui, f->surface,
               &(spfx_ui_event){.type = SPFX_UI_EVENT_SCROLL, .x = x, .y = y, .dy = notches});
  settle(f);
  wait_ms(f, 500);
}

TEST(ten_million_rows_build_only_what_shows) {
  table a = {.count = 10000000};
  ui_fixture f;
  open_table(&f, &a);
  SEES(&f, "label \"row 0\"");
  LACKS(&f, "label \"row 100\"");
  CHECK(count_of(&f, "listitem") <= 18);
  SEES(&f, "pos=1/10000000");
  spfx_ui_list_reveal(f.ui, ui_id_at(&f, "Items"), 9999999);
  settle(&f);
  SEES(&f, "label \"row 9999999\"");
  CHECK(count_of(&f, "listitem") <= 18);
  spfx_rect list = ui_rect_at(&f, "Items"), last = ui_rect_at(&f, "row 9999999");
  CHECK(last.y + last.h <= list.y + list.h + 0.5f && last.y >= list.y);
  ui_fixture_close(&f);
}

TEST(a_focused_row_stays_alive_when_it_scrolls_away) {
  table a = {.count = 100000};
  ui_fixture f;
  open_table(&f, &a);
  click(&f, "row 2");
  SEES(&f, "pos=3/100000 focused");
  wheel(&f, 100, 150, 200);
  LACKS(&f, "label \"row 0\"");
  SEES(&f, "label \"row 2\"");
  SEES(&f, "pos=3/100000 focused");
  ui_fixture_close(&f);
}

TEST(arrows_home_and_end_move_through_the_rows) {
  table a = {.count = 1000};
  ui_fixture f;
  open_table(&f, &a);
  click(&f, "row 0");
  press(&f, SPFX_UI_KEY_DOWN, 0);
  settle(&f);
  SEES(&f, "pos=2/1000 focused");
  press(&f, SPFX_UI_KEY_END, 0);
  settle(&f);
  SEES(&f, "pos=1000/1000 focused");
  press(&f, SPFX_UI_KEY_PAGE_UP, 0);
  settle(&f);
  SEES(&f, "pos=990/1000 focused");
  press(&f, SPFX_UI_KEY_HOME, 0);
  settle(&f);
  SEES(&f, "pos=1/1000 focused");
  nav(&f, SPFX_UI_NAV_DOWN);
  settle(&f);
  SEES(&f, "pos=2/1000 focused");
  nav(&f, SPFX_UI_NAV_UP);
  settle(&f);
  nav(&f, SPFX_UI_NAV_UP); // Past the first row a pad leaves the list.
  settle(&f);
  SEES(&f, "button \"Before\" focused");
  ui_fixture_close(&f);
}

TEST(a_list_is_one_tab_stop) {
  table a = {.count = 100};
  ui_fixture f;
  open_table(&f, &a);
  CHECK(act(&f, "Before", SPFX_UI_ACT_FOCUS, NULL));
  press(&f, SPFX_UI_KEY_TAB, 0);
  settle(&f);
  SEES(&f, "pos=1/100 focused");
  press(&f, SPFX_UI_KEY_DOWN, 0);
  press(&f, SPFX_UI_KEY_TAB, 0);
  settle(&f);
  SEES(&f, "button \"After\" focused");
  press(&f, SPFX_UI_KEY_TAB, SPFX_UI_MOD_SHIFT);
  settle(&f);
  SEES(&f, "pos=2/100 focused"); // Back to where it was.
  press(&f, SPFX_UI_KEY_TAB, SPFX_UI_MOD_SHIFT);
  settle(&f);
  SEES(&f, "button \"Before\" focused");
  ui_fixture_close(&f);
}

TEST(a_keyed_focus_follows_its_row_and_ends_with_it) {
  table a = {.count = 50, .keyed = true};
  ui_fixture f;
  open_table(&f, &a);
  click(&f, "row 4");
  a.added = 3;
  a.count = 53;
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  SEES(&f, "pos=8/53 focused");
  a.added = 0;
  a.count = 2;
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  SEES(&f, "pos=2/2 focused");
  a.count = 0;
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  LACKS(&f, "listitem");
  LACKS(&f, "focused");
  ui_fixture_close(&f);
}

TEST(a_log_follows_its_end_until_the_reader_leaves_it) {
  table a = {.count = 100, .stick = true};
  ui_fixture f;
  open_table(&f, &a);
  SEES(&f, "label \"row 99\"");
  a.count = 120;
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  SEES(&f, "label \"row 119\"");
  wheel(&f, 100, 150, -300);
  SEES(&f, "label \"row 0\"");
  a.count = 130;
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  SEES(&f, "label \"row 0\"");
  LACKS(&f, "label \"row 129\"");
  ui_fixture_close(&f);
}

TEST(deleting_the_focused_row_passes_the_focus_to_its_neighbour) {
  for (int keyed = 0; keyed < 2; keyed++) {
    table a = {.count = 50, .keyed = keyed};
    ui_fixture f;
    open_table(&f, &a);
    click(&f, "row 3");
    a.removed = 4;
    a.count = 49;
    spfx_ui_invalidate(f.ui, f.surface);
    settle(&f);
    SEES(&f, "pos=4/49 focused");
    press(&f, SPFX_UI_KEY_DOWN, 0);
    settle(&f);
    SEES(&f, "pos=5/49 focused");
    press(&f, SPFX_UI_KEY_END, 0);
    settle(&f);
    a.count = 48; // The last row goes while it has the focus.
    spfx_ui_invalidate(f.ui, f.surface);
    settle(&f);
    SEES(&f, "pos=48/48 focused");
    ui_fixture_close(&f);
  }
}

// ---- The row at the top stays ----

// The row across the top edge of the box, or NULL.
static const ui_node *top_node(ui_fixture *f, const char *box) {
  spfx_rect view = ui_rect_at(f, box);
  ui_surface *s = ui_inner(f);
  for (int i = 0; i < s->order.count; i++) {
    const ui_node *n = ui_at(s, s->order.items[i]);
    if (n->decl.widget != UI_W_ROW && n->decl.widget != UI_W_TREE_ROW) continue;
    if (n->rect.y <= view.y + 0.5f && n->rect.y + n->rect.h > view.y + 0.5f) return n;
  }
  return NULL;
}

// Its number (of a list's row), and how far into it the edge is, as a share.
static int64_t top_row(ui_fixture *f, const char *box, double *into) {
  const ui_node *n = top_node(f, box);
  if (n && into) *into = (double)(ui_rect_at(f, box).y - n->rect.y) / (double)n->rect.h;
  return n ? n->decl.position : -1;
}

// What it shows: a row's key names it.
static uint64_t top_key(ui_fixture *f, const char *box) {
  const ui_node *n = top_node(f, box);
  return n ? n->decl.box.key : 0;
}

static void scroll_to_the_middle(ui_fixture *f, const char *box) {
  spfx_rect view = ui_rect_at(f, box);
  wheel(f, view.x + 20, view.y + 20, 137.4f);
}

static void rescale(ui_fixture *f, float text_scale) {
  spfx_ui_set_prefs(f->ui, &(spfx_ui_prefs){.text_scale = text_scale});
  settle(f);
}

TEST(a_long_list_keeps_its_top_row_when_the_text_size_changes) {
  table a = {.count = 1000};
  ui_fixture f;
  open_table(&f, &a);
  scroll_to_the_middle(&f, "Items");
  double before = 0, after = 0;
  int64_t top = top_row(&f, "Items", &before);
  CHECK(top > 100);
  rescale(&f, 1.5f);
  CHECK_INT(top_row(&f, "Items", &after), top);
  CHECK_NEAR(after, before, 0.05);
  rescale(&f, 1);
  CHECK_INT(top_row(&f, "Items", NULL), top);
  ui_fixture_close(&f);
}

TEST(a_long_list_keeps_its_top_row_when_rows_come_and_go_above_it) {
  table a = {.count = 1000, .keyed = true};
  ui_fixture f;
  open_table(&f, &a);
  scroll_to_the_middle(&f, "Items");
  int64_t top = top_row(&f, "Items", NULL);
  a.added = 600; // More than the focus search looks through.
  a.count = 1600;
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  CHECK_INT(top_row(&f, "Items", NULL), top + 600);
  a.removed = 3;
  a.count = 1599;
  rescale(&f, 1.5f);
  CHECK_INT(top_row(&f, "Items", NULL), top + 599);
  a.removed = 0;
  a.added = 0;
  a.count = 1000;
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  CHECK_INT(top_row(&f, "Items", NULL), top);
  ui_fixture_close(&f);
}

// ---- The tree ----

typedef struct thing {
  uint64_t id, parent;
  const char *name;
} thing;

typedef struct world {
  thing things[16];
  int count;
  bool selected[256];
  uint64_t version, activated;
  int64_t many; // Extra children of the root.
  bool no_find;
  int letters; // How often the shortcut on a plain letter fired.
  spfx_ui_tree *tree;
} world;

static int64_t child_count(void *user, uint64_t node) {
  const world *w = user;
  int64_t n = node == 0 ? w->many : 0;
  for (int i = 0; i < w->count; i++) n += w->things[i].parent == node;
  return n;
}

static uint64_t child(void *user, uint64_t node, int64_t index) {
  const world *w = user;
  for (int i = 0; i < w->count; i++)
    if (w->things[i].parent == node && !index--) return w->things[i].id;
  return node == 0 ? (uint64_t)index + 1000 : 0;
}

static uint64_t parent_of(void *user, uint64_t node) {
  const world *w = user;
  for (int i = 0; i < w->count; i++)
    if (w->things[i].id == node) return w->things[i].parent;
  return 0;
}

static const char *name_of(void *user, uint64_t node) {
  const world *w = user;
  for (int i = 0; i < w->count; i++)
    if (w->things[i].id == node) return w->things[i].name;
  return "filler";
}

static bool is_selected(void *user, uint64_t node) {
  const world *w = user;
  return node < 256 && w->selected[node];
}

static void select_nodes(void *user, const uint64_t *nodes, int64_t count, spfx_ui_select_mode mode) {
  world *w = user;
  if (mode == SPFX_UI_SELECT_SET) memset(w->selected, 0, sizeof(w->selected));
  for (int64_t i = 0; i < count; i++)
    if (nodes[i] < 256) w->selected[nodes[i]] = mode != SPFX_UI_SELECT_REMOVE;
}

static void tree_build(spfx_ui *ui, void *user) {
  world *w = user;
  spfx_ui_tree_model model = {.user = w,
                              .version = w->version,
                              .child_count = child_count,
                              .child = child,
                              .parent = parent_of,
                              .name = name_of,
                              .selected = is_selected,
                              .select = select_nodes,
                              .no_find = w->no_find};
  w->letters += spfx_ui_shortcut(ui, 0, 'c');
  spfx_ui_tree_begin(ui, "Scene", w->tree, &model, NULL);
  spfx_ui_tree_row row;
  while (spfx_ui_tree_next(ui, &row)) spfx_ui_label(ui, name_of(w, row.node), NULL);
  spfx_ui_tree_result result = spfx_ui_tree_end(ui);
  if (result.activated) w->activated = result.activated;
}

static void open_world(ui_fixture *f, world *w) {
  const thing things[] = {{1, 0, "Alpha"},    {2, 0, "Beta"},   {3, 0, "Cherry"}, {11, 1, "apple"},
                          {12, 1, "avocado"}, {121, 12, "pip"}, {31, 3, "kirsch"}};
  memcpy(w->things, things, sizeof(things));
  w->count = BAS_COUNT(things);
  w->tree = spfx_ui_tree_create((spfx_allocator){0});
  ui_fixture_open(f, 300, 300, tree_build, w);
  settle(f);
}

static void close_world(ui_fixture *f, world *w) {
  ui_fixture_close(f);
  spfx_ui_tree_destroy(w->tree);
}

static void click_with(ui_fixture *f, const char *path, uint8_t mods, uint8_t clicks) {
  spfx_vec2 p = middle_of(f, path);
  spfx_ui_event e = {.type = SPFX_UI_EVENT_POINTER_DOWN, .x = p.x, .y = p.y, .mods = mods, .clicks = clicks};
  spfx_ui_feed(f->ui, f->surface, &e);
  e.type = SPFX_UI_EVENT_POINTER_UP;
  spfx_ui_feed(f->ui, f->surface, &e);
  settle(f);
}

TEST(arrows_open_close_and_walk_the_tree) {
  world w = {0};
  ui_fixture f;
  open_world(&f, &w);
  SEES(&f, "treeitem \"Alpha\" level=1 pos=1/3 collapsed");
  LACKS(&f, "apple");
  click(&f, "Alpha");
  CHECK(w.selected[1]);
  press(&f, SPFX_UI_KEY_RIGHT, 0);
  settle(&f);
  SEES(&f, "treeitem \"Alpha\" level=1 pos=1/3 focused selected expanded");
  SEES(&f, "treeitem \"apple\" level=2 pos=1/2");
  press(&f, SPFX_UI_KEY_RIGHT, 0);
  settle(&f);
  CHECK(w.selected[11] && !w.selected[1]);
  SEES(&f, "treeitem \"apple\" level=2 pos=1/2 focused selected");
  press(&f, SPFX_UI_KEY_LEFT, 0);
  settle(&f);
  CHECK(w.selected[1] && !w.selected[11]);
  press(&f, SPFX_UI_KEY_LEFT, 0);
  settle(&f);
  LACKS(&f, "apple");
  press(&f, SPFX_UI_KEY_DOWN, 0);
  settle(&f);
  CHECK(w.selected[2] && !w.selected[1]);
  press(&f, SPFX_UI_KEY_END, 0);
  settle(&f);
  CHECK(w.selected[3]);
  press(&f, SPFX_UI_KEY_HOME, SPFX_UI_MOD_SHIFT);
  settle(&f);
  CHECK(w.selected[1] && w.selected[2] && w.selected[3]);
  close_world(&f, &w);
}

TEST(clicks_select_ranges_and_toggle) {
  world w = {0};
  ui_fixture f;
  open_world(&f, &w);
  click(&f, "Alpha");
  click_with(&f, "Cherry", SPFX_UI_MOD_SHIFT, 1);
  CHECK(w.selected[1] && w.selected[2] && w.selected[3]);
  click_with(&f, "Beta", SPFX_UI_MOD_PRIMARY, 1);
  CHECK(w.selected[1] && !w.selected[2] && w.selected[3]);
  click_with(&f, "Beta", SPFX_UI_MOD_PRIMARY, 1);
  CHECK(w.selected[2]);
  click(&f, "Beta");
  CHECK(!w.selected[1] && w.selected[2] && !w.selected[3]);
  spfx_vec2 p = middle_of(&f, "Cherry");
  secondary_click(&f, p.x, p.y);
  CHECK(!w.selected[2] && w.selected[3]); // A menu acts on what is under it.
  CHECK_INT(w.activated, 0);
  close_world(&f, &w);
}

TEST(enter_and_a_double_click_activate) {
  world w = {0};
  ui_fixture f;
  open_world(&f, &w);
  click(&f, "Beta");
  CHECK_INT(w.activated, 0);
  press(&f, SPFX_UI_KEY_ENTER, 0);
  settle(&f);
  CHECK_INT(w.activated, 2);
  click_with(&f, "Cherry", 0, 1);
  CHECK_INT(w.activated, 2);
  click_with(&f, "Cherry", 0, 2);
  CHECK_INT(w.activated, 3);
  close_world(&f, &w);
}

TEST(typing_finds_a_row_by_name) {
  world w = {0};
  ui_fixture f;
  open_world(&f, &w);
  click(&f, "Alpha");
  write_text(&f, "c");
  settle(&f);
  CHECK(w.selected[3]);
  wait_ms(&f, 1500);
  write_text(&f, "BE");
  settle(&f);
  CHECK(w.selected[2]);
  wait_ms(&f, 1500);
  write_text(&f, "zz");
  settle(&f);
  CHECK(w.selected[2]);
  close_world(&f, &w);
}

// A row has the focus and 'c' is pressed, which also types it.
static void press_c(ui_fixture *f) {
  press(f, 'c', 0);
  write_text(f, "c");
  settle(f);
}

TEST(a_tree_that_finds_by_typing_keeps_plain_letters_from_shortcuts) {
  world w = {0};
  ui_fixture f;
  open_world(&f, &w);
  click(&f, "Alpha");
  press_c(&f);
  CHECK(w.selected[3]);
  CHECK_INT(w.letters, 0);
  close_world(&f, &w);
}

TEST(a_tree_that_does_not_find_leaves_letters_to_shortcuts_and_keeps_its_keys) {
  world w = {.no_find = true};
  ui_fixture f;
  open_world(&f, &w);
  CHECK(act(&f, "Scene", SPFX_UI_ACT_FOCUS, NULL)); // The tree itself, before any row has the focus.
  press_c(&f);
  CHECK_INT(w.letters, 1);
  CHECK(!w.selected[3]);
  w.letters = 0;
  click(&f, "Alpha");
  press_c(&f);
  CHECK_INT(w.letters, 1);
  CHECK(w.selected[1] && !w.selected[3]);
  press(&f, SPFX_UI_KEY_DOWN, 0);
  settle(&f);
  CHECK(w.selected[2]);
  press(&f, SPFX_UI_KEY_END, 0);
  settle(&f);
  CHECK(w.selected[3]);
  press(&f, SPFX_UI_KEY_HOME, 0);
  settle(&f);
  CHECK(w.selected[1]);
  press(&f, SPFX_UI_KEY_ENTER, 0);
  settle(&f);
  CHECK_INT(w.activated, 1);
  press_c(&f); // Still a shortcut after the keys moved about.
  CHECK_INT(w.letters, 2);
  close_world(&f, &w);
}

TEST(a_chevron_an_action_and_reveal_open_nodes) {
  world w = {0};
  ui_fixture f;
  open_world(&f, &w);
  spfx_rect r = ui_rect_at(&f, "Scene/Alpha");
  float chevron = r.x + spfx_ui_points(f.ui, SPFX_UI_N_SPACE_XS) + spfx_ui_points(f.ui, SPFX_UI_N_MARK) / 2;
  click_at(&f, chevron, r.y + r.h / 2);
  SEES(&f, "apple");
  CHECK(!w.selected[1]);
  CHECK(act(&f, "Scene/Alpha", SPFX_UI_ACT_COLLAPSE, NULL));
  LACKS(&f, "apple");
  CHECK(act(&f, "Scene/Alpha", SPFX_UI_ACT_EXPAND, NULL));
  SEES(&f, "apple");
  spfx_ui_tree_set_open(w.tree, 1, false);
  spfx_ui_tree_reveal(w.tree, 121);
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  SEES(&f, "treeitem \"pip\" level=3 pos=1/1");
  CHECK(spfx_ui_tree_is_open(w.tree, 1) && spfx_ui_tree_is_open(w.tree, 12));
  close_world(&f, &w);
}

TEST(a_versioned_model_is_read_again_only_when_it_says_so) {
  world w = {.version = 1};
  ui_fixture f;
  open_world(&f, &w);
  w.things[w.count++] = (thing){4, 0, "Damson"};
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  LACKS(&f, "Damson");
  w.version = 2;
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  SEES(&f, "treeitem \"Damson\" level=1 pos=4/4");
  w.version = 0;
  w.things[w.count++] = (thing){5, 0, "Elder"};
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  SEES(&f, "Elder");
  close_world(&f, &w);
}

TEST(focus_moves_up_when_its_row_is_folded_away_and_stays_near_when_it_is_removed) {
  world w = {0};
  ui_fixture f;
  open_world(&f, &w);
  spfx_ui_tree_set_open(w.tree, 1, true);
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  click(&f, "apple");
  spfx_ui_tree_set_open(w.tree, 1, false);
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  SEES(&f, "treeitem \"Alpha\" level=1 pos=1/3 focused collapsed");
  spfx_ui_tree_set_open(w.tree, 1, true);
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  click(&f, "apple");
  w.things[3].parent = 999; // apple is gone.
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  SEES(&f, "treeitem \"avocado\" level=2 pos=1/1 focused");
  close_world(&f, &w);
}

TEST(a_large_tree_builds_only_what_shows) {
  world w = {.many = 100000, .version = 1};
  ui_fixture f;
  open_world(&f, &w);
  CHECK(count_of(&f, "treeitem") <= 22);
  SEES(&f, "pos=1/100003");
  close_world(&f, &w);
}

TEST(sorting_a_list_leaves_the_view_where_it_is) {
  table a = {.count = 300, .keyed = true};
  ui_fixture f;
  open_table(&f, &a);
  scroll_to_the_middle(&f, "Items");
  int64_t top = top_row(&f, "Items", NULL);
  CHECK(top > 160); // So that the row's new place is within reach of the search.
  a.reversed = true;
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  CHECK_INT(top_row(&f, "Items", NULL), top);
  ui_fixture_close(&f);
}

TEST(a_tree_keeps_its_top_node_when_sizes_change_and_rows_open_above_it) {
  world w = {.many = 1000, .version = 1};
  ui_fixture f;
  open_world(&f, &w);
  scroll_to_the_middle(&f, "Scene");
  uint64_t top = top_key(&f, "Scene");
  CHECK(top > 1000);
  rescale(&f, 1.5f);
  CHECK_INT(top_key(&f, "Scene"), top);
  spfx_ui_tree_set_open(w.tree, 1, true); // Its two children go in above.
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  CHECK_INT(top_key(&f, "Scene"), top);
  w.many = 500; // The row at the top goes: what is now in its place shows.
  w.version++;
  wheel(&f, 30, 30, 100000);
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  CHECK(top_node(&f, "Scene") != NULL);
  close_world(&f, &w);
}

TEST(closing_a_branch_above_the_view_leaves_the_branch_at_the_top) {
  world w = {.many = 1000, .version = 1};
  ui_fixture f;
  open_world(&f, &w);
  spfx_ui_tree_set_open(w.tree, 1, true);
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  spfx_rect view = ui_rect_at(&f, "Scene");
  float height = ui_rect_at(&f, "Alpha").h;
  wheel(&f, view.x + 20, view.y + 20,
        height * 1.5f / 48); // Notches: the first child of Alpha is at the edge.
  CHECK(top_key(&f, "Scene") != 1);
  CHECK(top_key(&f, "Scene") < 1000);
  spfx_ui_tree_set_open(w.tree, 1, false);
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  CHECK_INT(top_key(&f, "Scene"), 1);
  close_world(&f, &w);
}

TEST(typing_finds_a_node_in_another_script_in_either_case) {
  world w = {0};
  ui_fixture f;
  open_world(&f, &w);
  w.things[w.count++] = (thing){4, 0, "\xD0\x9C\xD0\xB0\xD1\x81\xD0\xBA\xD0\xB0"};
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  click(&f, "Alpha");
  write_text(&f, "\xD0\xBC");
  settle(&f);
  CHECK(w.selected[4]);
  close_world(&f, &w);
}
