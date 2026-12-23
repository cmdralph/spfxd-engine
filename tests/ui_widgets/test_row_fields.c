// Fields built inside rows of a tree or a list: whose keys are whose, where the focus goes, and what happens
// to an edit whose row is scrolled away.
#include "helpers.h"

#define ROWS 60

typedef struct sheet {
  spfx_ui_tree *tree;
  int with_field; // The node or row that has a field; 0: none.
  char text[32];
  char names[ROWS + 1][16];
  story told;
  bool selected[ROWS + 1];
  int selects, pressed, escapes;
  double number;
  story number_told;
  bool with_number;
} sheet;

// Nodes 1..ROWS at the top; node 2 has one child, the last node.
static int64_t child_count(void *user, uint64_t node) {
  (void)user;
  return !node ? ROWS - 1 : node == 2 ? 1 : 0;
}

static uint64_t child(void *user, uint64_t node, int64_t index) {
  (void)user;
  return !node ? (uint64_t)index + 1 : ROWS;
}

static uint64_t parent_of(void *user, uint64_t node) {
  (void)user;
  return node == ROWS ? 2 : 0;
}

static const char *name_of(void *user, uint64_t node) {
  return ((sheet *)user)->names[node];
}

static bool is_selected(void *user, uint64_t node) {
  return ((sheet *)user)->selected[node];
}

static void select_nodes(void *user, const uint64_t *nodes, int64_t count, spfx_ui_select_mode mode) {
  sheet *a = user;
  a->selects++;
  if (mode == SPFX_UI_SELECT_SET) memset(a->selected, 0, sizeof(a->selected));
  for (int64_t i = 0; i < count; i++) a->selected[nodes[i]] = mode != SPFX_UI_SELECT_REMOVE;
}

static void content(spfx_ui *ui, sheet *a, int which) {
  if (which == a->with_field) {
    note(&a->told, spfx_ui_field(ui, "Rename", a->text, sizeof(a->text),
                                 &(spfx_ui_field_desc){.box = {.width = SPFX_UI_PT(140)}}));
    if (a->with_number)
      note(&a->number_told, spfx_ui_number(ui, "Amount", &a->number,
                                           &(spfx_ui_number_desc){.box = {.width = SPFX_UI_PT(60)}}));
    a->pressed += spfx_ui_button(ui, "Eye", NULL);
  } else {
    spfx_ui_label(ui, a->names[which], NULL);
  }
}

static void build_tree(spfx_ui *ui, void *user) {
  sheet *a = user;
  a->escapes += spfx_ui_shortcut(ui, 0, SPFX_UI_KEY_ESCAPE);
  spfx_ui_tree_model model = {.user = a,
                              .version = 1,
                              .child_count = child_count,
                              .child = child,
                              .parent = parent_of,
                              .name = name_of,
                              .selected = is_selected,
                              .select = select_nodes};
  spfx_ui_tree_begin(ui, "Scene", a->tree, &model, NULL);
  spfx_ui_tree_row row;
  while (spfx_ui_tree_next(ui, &row)) content(ui, a, (int)row.node);
  spfx_ui_tree_end(ui);
}

static void build_list(spfx_ui *ui, void *user) {
  sheet *a = user;
  a->escapes += spfx_ui_shortcut(ui, 0, SPFX_UI_KEY_ESCAPE);
  spfx_ui_list_begin(ui, "Items", &(spfx_ui_list_desc){.count = ROWS});
  int64_t row;
  while (spfx_ui_list_next(ui, &row)) content(ui, a, (int)row + 1);
  spfx_ui_list_end(ui);
}

static sheet *open_sheet(ui_fixture *f, spfx_ui_build_fn build, int with_field) {
  static sheet a;
  a = (sheet){.with_field = with_field};
  for (int i = 1; i <= ROWS; i++) snprintf(a.names[i], sizeof(a.names[i]), "node %d", i);
  a.tree = spfx_ui_tree_create((spfx_allocator){0});
  ui_fixture_open(f, 320, 260, build, &a);
  settle(f);
  return &a;
}

static void close_sheet(ui_fixture *f, sheet *a) {
  ui_fixture_close(f);
  spfx_ui_tree_destroy(a->tree);
}

static bool focus_on(ui_fixture *f, const char *path) {
  return ui_inner(f)->focus == ui_id_at(f, path).id;
}

static void key(ui_fixture *f, uint32_t k) {
  press(f, k, 0);
  settle(f);
}

static void wheel(ui_fixture *f, float notches) {
  spfx_ui_feed(f->ui, f->surface,
               &(spfx_ui_event){.type = SPFX_UI_EVENT_SCROLL, .x = 160, .y = 130, .dy = notches});
  settle(f);
  wait_ms(f, 500);
}

static const uint32_t the_keys[] = {SPFX_UI_KEY_UP,
                                    SPFX_UI_KEY_DOWN,
                                    SPFX_UI_KEY_LEFT,
                                    SPFX_UI_KEY_RIGHT,
                                    SPFX_UI_KEY_HOME,
                                    SPFX_UI_KEY_END,
                                    SPFX_UI_KEY_PAGE_UP,
                                    SPFX_UI_KEY_PAGE_DOWN,
                                    SPFX_UI_KEY_DELETE,
                                    SPFX_UI_KEY_BACKSPACE,
                                    ' '};

TEST(the_keys_of_a_field_in_a_row_are_the_fields) {
  for (int list = 0; list < 2; list++) {
    ui_fixture f;
    sheet *a = open_sheet(&f, list ? build_list : build_tree, 2);
    click(&f, "Rename");
    CHECK(focus_on(&f, "Rename"));
    int selects = a->selects;
    write_text(&f, "node 4"); // Letters that would find a row by name.
    for (int i = 0; i < BAS_COUNT(the_keys); i++) {
      key(&f, the_keys[i]);
      CHECK(focus_on(&f, "Rename"));
    }
    CHECK_INT(a->selects, selects);
    CHECK(!spfx_ui_tree_is_open(a->tree, 2));
    CHECK_INT(ui_inner(&f)->editing, ui_id_at(&f, "Rename").id);
    close_sheet(&f, a);
  }
}

TEST(enter_and_escape_give_the_focus_back_to_the_row) {
  for (int list = 0; list < 2; list++) {
    ui_fixture f;
    sheet *a = open_sheet(&f, list ? build_list : build_tree, 3);
    spfx_ui_id row;
    click(&f, "Rename");
    row.id = ui_node_by_id(ui_inner(&f), ui_id_at(&f, "Rename").id)->id;
    write_text(&f, "one");
    key(&f, SPFX_UI_KEY_ENTER);
    CHECK_STR(a->told.text, "BC KE");
    CHECK_STR(a->text, "one");
    CHECK(ui_inner(&f)->focus && ui_inner(&f)->focus != row.id);
    CHECK(!list ? focus_on(&f, "node 3") : ui_inner(&f)->focus != 0);
    uint64_t of_row = ui_inner(&f)->focus;
    key(&f, SPFX_UI_KEY_DOWN); // The row's keys again.
    CHECK(ui_inner(&f)->focus != of_row);
    CHECK_INT(a->escapes, 0);

    a->told = (story){0};
    click(&f, "Rename");
    write_text(&f, "two");
    key(&f, SPFX_UI_KEY_ESCAPE);
    CHECK_STR(a->text, "one");
    CHECK_STR(a->told.text, "BC CX");
    CHECK_INT(ui_inner(&f)->focus, of_row);
    CHECK_INT(a->escapes, 0); // Escape was the field's.

    a->told = (story){0};
    click(&f, "Rename");
    key(&f, SPFX_UI_KEY_ESCAPE); // Also with nothing to take back.
    CHECK_STR(a->told.text, "");
    CHECK_INT(ui_inner(&f)->focus, of_row);
    CHECK_INT(a->escapes, 0);
    key(&f, SPFX_UI_KEY_ESCAPE);
    CHECK_INT(a->escapes, 1); // And the next one the program's.

    click(&f, "Rename");
    nav(&f, SPFX_UI_NAV_CANCEL);
    settle(&f);
    CHECK_INT(ui_inner(&f)->focus, of_row);
    close_sheet(&f, a);
  }
}

TEST(a_field_or_button_in_a_row_with_children_does_not_open_it) {
  ui_fixture f;
  sheet *a = open_sheet(&f, build_tree, 2);
  click(&f, "Rename");
  CHECK(!spfx_ui_tree_is_open(a->tree, 2));
  click(&f, "Eye");
  CHECK_INT(a->pressed, 1);
  CHECK(!spfx_ui_tree_is_open(a->tree, 2));
  close_sheet(&f, a);
}

TEST(an_edit_whose_row_is_scrolled_away_is_finished) {
  for (int list = 0; list < 2; list++) {
    ui_fixture f;
    sheet *a = open_sheet(&f, list ? build_list : build_tree, 2);
    click(&f, "Rename");
    write_text(&f, "kept");
    wheel(&f, 0.5f); // Still partly in view.
    CHECK(focus_on(&f, "Rename"));
    CHECK_STR(a->told.text, "BC");
    wheel(&f, 8);
    CHECK_STR(a->told.text, "BC K");
    CHECK_STR(a->text, "kept");
    CHECK(!spfx_ui_is_editing(f.ui));
    CHECK(ui_inner(&f)->focus != 0); // The row has it, which stays built.
    CHECK(ui_node_by_id(ui_inner(&f), ui_inner(&f)->focus)->widget_free == NULL);
    double at = ui_node_by_id(ui_inner(&f), ui_id_at(&f, list ? "Items" : "Scene").id)->scroll[UI_Y];
    CHECK(at > 300); // Losing the field didn't pull the view back.

    // With nothing typed there is nothing to finish, and the focus still leaves.
    a->told = (story){0};
    wheel(&f, -20);
    click(&f, "Rename");
    wheel(&f, 8);
    CHECK_STR(a->told.text, "");
    key(&f, SPFX_UI_KEY_DOWN);
    CHECK_STR(a->text, "kept");
    close_sheet(&f, a);
  }
}

TEST(a_number_in_a_row_gives_the_focus_back_too) {
  ui_fixture f;
  sheet *a = open_sheet(&f, build_tree, 3);
  a->with_number = true;
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  click(&f, "Amount");
  write_text(&f, "7");
  key(&f, SPFX_UI_KEY_ENTER);
  CHECK_NEAR(a->number, 7, 0);
  CHECK(focus_on(&f, "node 3"));
  CHECK_STR(a->number_told.text, "BC K"); // Numbers don't tell of Enter.
  click(&f, "Amount");
  write_text(&f, "9");
  key(&f, SPFX_UI_KEY_ESCAPE);
  CHECK_NEAR(a->number, 7, 0);
  CHECK(focus_on(&f, "node 3"));
  close_sheet(&f, a);
}
