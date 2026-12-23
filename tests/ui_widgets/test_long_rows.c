// Lists and trees longer than their window: a finger that drags a row, and the menu of a row out of sight.
#include "helpers.h"

#define ROWS 60

typedef struct app {
  spfx_ui_tree *tree;
  bool as_list;
  int moves, chosen;
} app;

static int64_t child_count(void *user, uint64_t id) {
  (void)user;
  return id ? 0 : ROWS;
}

static uint64_t child(void *user, uint64_t id, int64_t index) {
  (void)user;
  return id || index < 0 || index >= ROWS ? 0 : (uint64_t)index + 1;
}

static uint64_t parent_of(void *user, uint64_t id) {
  (void)user;
  (void)id;
  return 0;
}

static const char *name_of(void *user, uint64_t id) {
  (void)user;
  return id && id <= ROWS ? "row" : NULL;
}

static bool is_selected(void *user, uint64_t id) {
  (void)user;
  (void)id;
  return false;
}

static void select_nodes(void *user, const uint64_t *nodes, int64_t count, spfx_ui_select_mode mode) {
  (void)user;
  (void)nodes;
  (void)count;
  (void)mode;
}

static bool can_move(void *user, const uint64_t *nodes, int64_t count, uint64_t parent, uint64_t after) {
  (void)user;
  (void)nodes;
  (void)count;
  (void)after;
  return !parent;
}

static void move(void *user, const uint64_t *nodes, int64_t count, uint64_t parent, uint64_t after) {
  (void)nodes;
  (void)count;
  (void)parent;
  (void)after;
  ((app *)user)->moves++;
}

static void content(spfx_ui *ui, app *a, spfx_ui_id target, uint64_t number) {
  static const spfx_ui_menu_item items[] = {{.command = 1, .label = "Choose"},
                                            {.command = 2, .label = "Drop"}};
  char name[16];
  snprintf(name, sizeof(name), "n%d", (int)number);
  spfx_ui_label(ui, name, NULL);
  if (!target.id) {
    spfx_ui_button(ui, "Act", NULL);
    target = spfx_ui_last_id(ui);
  }
  if (spfx_ui_context_menu(ui, target, items, 2)) a->chosen = (int)number;
}

static void build(spfx_ui *ui, void *user) {
  app *a = user;
  if (a->as_list) {
    spfx_ui_list_begin(ui, "Rows", &(spfx_ui_list_desc){.count = ROWS});
    int64_t row;
    while (spfx_ui_list_next(ui, &row)) content(ui, a, (spfx_ui_id){0}, (uint64_t)row + 1);
    spfx_ui_list_end(ui);
    return;
  }
  spfx_ui_tree_model model = {.user = a,
                              .version = 1,
                              .child_count = child_count,
                              .child = child,
                              .parent = parent_of,
                              .name = name_of,
                              .selected = is_selected,
                              .select = select_nodes,
                              .can_move = can_move,
                              .move = move};
  spfx_ui_tree_begin(ui, "Rows", a->tree, &model, NULL);
  spfx_ui_tree_row row;
  while (spfx_ui_tree_next(ui, &row)) content(ui, a, row.id, row.node);
  spfx_ui_tree_end(ui);
}

static void open_rows(ui_fixture *f, app *a) {
  a->tree = spfx_ui_tree_create((spfx_allocator){0});
  ui_fixture_open_with(
      f, &(spfx_ui_desc){0},
      &(spfx_ui_surface_desc){
          .width = 300, .height = 300, .scale = 1, .on_demand = true, .build = build, .user = a});
  settle(f);
}

static void close_rows(ui_fixture *f, app *a) {
  ui_fixture_close(f);
  spfx_ui_tree_destroy(a->tree);
}

static void finger(ui_fixture *f, spfx_ui_event_type type, float x, float y) {
  spfx_ui_feed(f->ui, f->surface, &(spfx_ui_event){.type = (uint8_t)type, .x = x, .y = y, .touch = true});
  settle(f);
}

static double scrolled(ui_fixture *f) {
  return ui_node_by_id(ui_inner(f), ui_id_at(f, "Rows").id)->scroll[UI_Y];
}

static void wheel(ui_fixture *f, float dy) {
  spfx_ui_feed(f->ui, f->surface,
               &(spfx_ui_event){.type = SPFX_UI_EVENT_SCROLL, .x = 100, .y = 100, .dy = dy});
  settle(f);
}

TEST(a_finger_that_drags_a_row_keeps_it_when_it_turns_up_or_down) {
  ui_fixture f;
  app a = {0};
  open_rows(&f, &a);
  spfx_vec2 p = middle_of(&f, "n6");
  finger(&f, SPFX_UI_EVENT_POINTER_DOWN, p.x, p.y);
  finger(&f, SPFX_UI_EVENT_POINTER_MOVE, p.x + 20, p.y); // The rows can't go sideways, so the row does.
  SEES(&f, "tooltip");
  double before = scrolled(&f);
  finger(&f, SPFX_UI_EVENT_POINTER_MOVE, p.x + 20, p.y - 60);
  SEES(&f, "tooltip");
  CHECK_NEAR(scrolled(&f), before, 0.001);
  finger(&f, SPFX_UI_EVENT_POINTER_UP, p.x + 20, p.y - 60);
  CHECK_INT(a.moves, 1);
  close_rows(&f, &a);
}

static void a_menu_out_of_sight(bool as_list) {
  ui_fixture f;
  app a = {.as_list = as_list};
  open_rows(&f, &a);
  if (as_list)
    CHECK(act(&f, "Act", SPFX_UI_ACT_FOCUS, NULL));
  else
    click(&f, "n1");
  uint64_t focus = ui_inner(&f)->focus;
  CHECK(focus != 0);
  wheel(&f, 800);
  CHECK(scrolled(&f) > 600);
  press(&f, SPFX_UI_KEY_MENU, 0);
  settle(&f);
  SEES(&f, "menuitem \"Choose\"");
  press(&f, SPFX_UI_KEY_ESCAPE, 0);
  settle(&f);
  LACKS(&f, "menuitem");
  CHECK(ui_inner(&f)->focus == focus);

  press(&f, SPFX_UI_KEY_MENU, 0);
  settle(&f);
  press(&f, SPFX_UI_KEY_ENTER, 0);
  settle(&f);
  CHECK_INT(a.chosen, 1);
  close_rows(&f, &a);
}

TEST(the_menu_key_works_for_a_tree_row_that_was_scrolled_away) {
  a_menu_out_of_sight(false);
}

TEST(the_menu_key_works_for_a_list_row_that_was_scrolled_away) {
  a_menu_out_of_sight(true);
}
