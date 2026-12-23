// The controls without an edit: buttons, check boxes, bars, spacers, drop down choices, tabs and splitters.
#include "helpers.h"

static const char *const modes[] = {"One", "Two", "Three"};
static const char *const pages[] = {"Scene", "Code"};

typedef struct page {
  bool grid, disabled, mixed;
  float fraction, size;
  int mode, tab;
  int clicks, checks, mode_changes, tab_changes, right;
  spfx_ui_align side;
} page;

static void build(spfx_ui *ui, void *user) {
  page *a = user;
  spfx_ui_begin(ui, UI_BOX(.width = SPFX_UI_GROW, .flags = a->disabled ? SPFX_UI_DISABLED : 0u));
  a->clicks += spfx_ui_button(ui, "Go", NULL);
  a->checks += spfx_ui_checkbox(ui, "Grid", &a->grid, UI_BOX(.flags = a->mixed ? SPFX_UI_MIXED : 0u));
  spfx_ui_progress(ui, "Loading", a->fraction, NULL);
  a->mode_changes +=
      spfx_ui_combo(ui, "Mode", &a->mode, modes, 3, UI_BOX(.flags = a->mixed ? SPFX_UI_MIXED : 0u));
  a->tab_changes += spfx_ui_tabs(ui, "Pages", &a->tab, pages, 2, NULL);
  spfx_ui_begin(ui, UI_BOX(.layout = SPFX_UI_ROW, .width = SPFX_UI_GROW, .height = SPFX_UI_PT(60)));
  spfx_ui_leaf(ui, UI_BOX(.id = "panel", .width = SPFX_UI_PT(a->size), .height = SPFX_UI_GROW));
  spfx_ui_splitter(ui, "Divider", a->side, &a->size, 50, 200);
  a->right += spfx_ui_button(ui, "Beside", UI_BOX(.width = SPFX_UI_GROW, .height = SPFX_UI_GROW));
  spfx_ui_end(ui);
  spfx_ui_begin(ui, UI_BOX(.layout = SPFX_UI_ROW, .width = SPFX_UI_GROW, .id = "ends"));
  spfx_ui_button(ui, "Left end", NULL);
  spfx_ui_spacer(ui);
  spfx_ui_button(ui, "Right end", NULL);
  spfx_ui_end(ui);
  spfx_ui_separator(ui);
  spfx_ui_label(ui, "After the line", NULL);
  spfx_ui_image(ui, "Logo", (spfx_texture){0}, (spfx_rect){0},
                UI_BOX(.width = SPFX_UI_PT(16), .height = SPFX_UI_PT(16)));
  spfx_ui_end(ui);
}

static void open_page(ui_fixture *f, page *a) {
  ui_fixture_open(f, 400, 340, build, a);
  settle(f);
}

TEST(a_button_answers_pointer_keys_and_actions_once) {
  page a = {.size = 100};
  ui_fixture f;
  open_page(&f, &a);
  SEES(&f, "button \"Go\"");
  click(&f, "Go");
  CHECK_INT(a.clicks, 1);
  CHECK(act(&f, "Go", SPFX_UI_ACT_FOCUS, NULL));
  press(&f, SPFX_UI_KEY_ENTER, 0);
  press(&f, ' ', 0);
  nav(&f, SPFX_UI_NAV_ACCEPT);
  CHECK_INT(a.clicks, 4);
  CHECK(act(&f, "Go", SPFX_UI_ACT_ACTIVATE, NULL));
  CHECK_INT(a.clicks, 5);
  a.disabled = true;
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  click(&f, "Go");
  CHECK(!act(&f, "Go", SPFX_UI_ACT_ACTIVATE, NULL));
  CHECK_INT(a.clicks, 5);
  SEES(&f, "button \"Go\" disabled");
  ui_fixture_close(&f);
}

TEST(a_check_box_toggles_and_a_mixed_one_turns_on) {
  page a = {.size = 100};
  ui_fixture f;
  open_page(&f, &a);
  click(&f, "Grid");
  CHECK(a.grid);
  SEES(&f, "checkbox \"Grid\" checked");
  click(&f, "Grid");
  CHECK(!a.grid);
  a.grid = true;
  a.mixed = true;
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  SEES(&f, "mixed");
  click(&f, "Grid");
  CHECK(a.grid);
  CHECK_INT(a.checks, 3);
  ui_fixture_close(&f);
}

TEST(progress_stays_between_nothing_and_all) {
  page a = {.size = 100, .fraction = 0.5f};
  ui_fixture f;
  open_page(&f, &a);
  SEES(&f, "progress \"Loading\" value=\"50%\"");
  a.fraction = 7;
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  SEES(&f, "value=\"100%\"");
  a.fraction = NAN;
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  SEES(&f, "value=\"0%\"");
  CHECK_NEAR(ui_rect_at(&f, "Loading").h, 6, 0.01);
  ui_fixture_close(&f);
}

TEST(a_spacer_and_a_separator_take_their_room) {
  page a = {.size = 100};
  ui_fixture f;
  open_page(&f, &a);
  spfx_rect left = ui_rect_at(&f, "Left end"), right = ui_rect_at(&f, "Right end");
  CHECK_NEAR(left.x, 0, 0.01);
  CHECK_NEAR(right.x + right.w, 400, 0.01);
  CHECK_NEAR(ui_rect_at(&f, "After the line").y, right.y + right.h + 1, 0.01);
  LACKS(&f, "separator");
  SEES(&f, "image \"Logo\"");
  ui_fixture_close(&f);
}

TEST(a_choice_is_picked_from_its_list) {
  page a = {.size = 100};
  ui_fixture f;
  open_page(&f, &a);
  SEES(&f, "combo \"Mode\" value=\"One\" collapsed");
  click(&f, "Mode");
  SEES(&f, "expanded");
  SEES(&f, "listitem \"Three\"");
  SEES(&f, "listitem \"One\" pos=1/3");
  click(&f, "Three");
  CHECK_INT(a.mode, 2);
  CHECK_INT(a.mode_changes, 1);
  LACKS(&f, "listitem");
  SEES(&f, "value=\"Three\"");
  SEES(&f, "collapsed");
  ui_fixture_close(&f);
}

TEST(a_choice_works_by_keys_and_gives_the_focus_back) {
  page a = {.size = 100, .mode = 1};
  ui_fixture f;
  open_page(&f, &a);
  CHECK(act(&f, "Mode", SPFX_UI_ACT_FOCUS, NULL));
  press(&f, SPFX_UI_KEY_ENTER, 0);
  settle(&f);
  SEES(&f, "listitem \"Two\" pos=2/3 focused checked");
  press(&f, SPFX_UI_KEY_DOWN, 0);
  press(&f, SPFX_UI_KEY_ENTER, 0);
  settle(&f);
  CHECK_INT(a.mode, 2);
  SEES(&f, "combo \"Mode\" value=\"Three\" focused");
  press(&f, SPFX_UI_KEY_ENTER, 0);
  settle(&f);
  SEES(&f, "listitem");
  press(&f, SPFX_UI_KEY_ESCAPE, 0);
  settle(&f);
  CHECK_INT(a.mode, 2);
  LACKS(&f, "listitem");
  SEES(&f, "combo \"Mode\" value=\"Three\" focused");
  ui_fixture_close(&f);
}

TEST(keys_choose_from_the_list_while_the_pointer_rests_on_an_option) {
  page a = {.size = 100};
  ui_fixture f;
  open_page(&f, &a);
  CHECK(act(&f, "Mode", SPFX_UI_ACT_FOCUS, NULL));
  press(&f, SPFX_UI_KEY_ENTER, 0);
  settle(&f);
  spfx_vec2 p = middle_of(&f, "Three");
  pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, p.x, p.y);
  settle(&f);
  press(&f, SPFX_UI_KEY_DOWN, 0);
  wait_ms(&f, 600);
  press(&f, SPFX_UI_KEY_ENTER, 0);
  settle(&f);
  CHECK_INT(a.mode, 1);
  ui_fixture_close(&f);
}

TEST(a_choice_takes_actions_and_refuses_unknown_values) {
  page a = {.size = 100};
  ui_fixture f;
  open_page(&f, &a);
  CHECK(act(&f, "Mode", SPFX_UI_ACT_SET_VALUE, "Two"));
  CHECK_INT(a.mode, 1);
  CHECK(act(&f, "Mode", SPFX_UI_ACT_INCREMENT, NULL));
  CHECK(act(&f, "Mode", SPFX_UI_ACT_INCREMENT, NULL));
  CHECK_INT(a.mode, 2);
  CHECK(act(&f, "Mode", SPFX_UI_ACT_DECREMENT, NULL));
  CHECK_INT(a.mode, 1);
  CHECK(act(&f, "Mode", SPFX_UI_ACT_SET_VALUE, "Nine"));
  CHECK(act(&f, "Mode", SPFX_UI_ACT_SET_VALUE, "3"));
  CHECK_INT(a.mode, 1);
  CHECK(act(&f, "Mode", SPFX_UI_ACT_SET_VALUE, "0"));
  CHECK_INT(a.mode, 0);
  a.disabled = true;
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  CHECK(!act(&f, "Mode", SPFX_UI_ACT_INCREMENT, NULL));
  click(&f, "Mode");
  LACKS(&f, "listitem");
  ui_fixture_close(&f);
}

TEST(a_mixed_choice_shows_no_item_until_one_is_picked) {
  page a = {.size = 100, .mixed = true};
  ui_fixture f;
  open_page(&f, &a);
  SEES(&f, "combo \"Mode\" value=\"\"");
  click(&f, "Mode");
  LACKS(&f, "pos=1/3 focused checked");
  click(&f, "Two");
  CHECK_INT(a.mode, 1);
  CHECK_INT(a.mode_changes, 1);
  click(&f, "Mode"); // The one it is given is new for the others.
  click(&f, "Two");
  CHECK_INT(a.mode, 1);
  CHECK_INT(a.mode_changes, 2);
  click(&f, "Mode");
  press(&f, SPFX_UI_KEY_ESCAPE, 0);
  CHECK_INT(a.mode_changes, 2);
  ui_fixture_close(&f);
}

static void sizes_build(spfx_ui *ui, void *user) {
  int *index = user;
  spfx_ui_style large = {.text_size = SPFX_UI_PT(30)};
  spfx_ui_begin(ui, NULL);
  spfx_ui_combo(ui, "Plain", index, modes, 3, NULL);
  spfx_ui_combo(ui, "Large", index, modes, 3, UI_BOX(.style = spfx_ui_style_set(ui, "large", &large)));
  spfx_ui_combo(ui, "Own", index, modes, 3, UI_BOX(.text_size = 20));
  spfx_ui_end(ui);
}

TEST(a_choice_writes_its_words_in_the_size_of_its_style) {
  int index = 1;
  ui_fixture f;
  ui_fixture_open(&f, 400, 200, sizes_build, &index);
  settle(&f);
  ui_surface *s = ui_inner(&f);
  static const struct {
    const char *name;
    float size;
  } wanted[] = {{"Plain", 0}, {"Large", 30}, {"Own", 20}};
  for (int i = 0; i < 3; i++) {
    const ui_node *combo = ui_node_by_id(s, ui_id_at(&f, wanted[i].name).id), *words = NULL;
    for (uint32_t at = combo->first_child; at; at = ui_at(s, at)->next)
      if (ui_at(s, at)->decl.box.text) words = ui_at(s, at);
    CHECK(words != NULL);
    if (!words) continue;
    CHECK_STR(words->decl.box.text, "Two");
    float size = wanted[i].size > 0 ? wanted[i].size : spfx_ui_points(f.ui, SPFX_UI_N_TEXT_M);
    CHECK_NEAR(ui_text_points(f.ui, words), size, 0.001);
  }
  ui_fixture_close(&f);
}

TEST(tabs_switch_by_click_arrows_and_actions) {
  page a = {.size = 100};
  ui_fixture f;
  open_page(&f, &a);
  SEES(&f, "tab \"Scene\" pos=1/2 selected");
  click(&f, "Code");
  CHECK_INT(a.tab, 1);
  SEES(&f, "value=\"Code\"");
  SEES(&f, "tab \"Code\" pos=2/2 selected");
  CHECK(act(&f, "Pages", SPFX_UI_ACT_FOCUS, NULL));
  press(&f, SPFX_UI_KEY_LEFT, 0);
  CHECK_INT(a.tab, 0);
  press(&f, SPFX_UI_KEY_LEFT, 0);
  CHECK_INT(a.tab, 0);
  nav(&f, SPFX_UI_NAV_RIGHT);
  CHECK_INT(a.tab, 1);
  CHECK(act(&f, "Pages", SPFX_UI_ACT_SET_VALUE, "Scene"));
  CHECK_INT(a.tab, 0);
  CHECK_INT(a.tab_changes, 4);
  ui_fixture_close(&f);
}

static void drag(ui_fixture *f, float x, float y, float by) {
  pointer(f, SPFX_UI_EVENT_POINTER_MOVE, x, y);
  pointer(f, SPFX_UI_EVENT_POINTER_DOWN, x, y);
  pointer(f, SPFX_UI_EVENT_POINTER_MOVE, x + by, y);
}

TEST(a_splitter_drags_a_size_within_its_limits) {
  page a = {.size = 100};
  ui_fixture f;
  open_page(&f, &a);
  spfx_rect r = ui_rect_at(&f, "Divider");
  CHECK_NEAR(r.w, 1, 0.01);
  CHECK_NEAR(r.h, 60, 0.01);
  drag(&f, r.x + 3, r.y + 30, 20); // Beside the line, within its reach.
  CHECK_NEAR(a.size, 120, 0.01);
  pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, r.x + 900, r.y + 30);
  CHECK_NEAR(a.size, 200, 0.01);
  pointer(&f, SPFX_UI_EVENT_POINTER_UP, r.x + 900, r.y + 30);
  settle(&f);
  CHECK(!spfx_ui_is_editing(f.ui));
  CHECK_INT(a.right, 0);
  ui_fixture_close(&f);
}

TEST(escape_cancels_a_splitter_drag) {
  page a = {.size = 100, .side = SPFX_UI_END};
  ui_fixture f;
  open_page(&f, &a);
  spfx_rect r = ui_rect_at(&f, "Divider");
  drag(&f, r.x, r.y + 30, 20);
  CHECK_NEAR(a.size, 80, 0.01); // The panel after the line shrinks as it moves towards it.
  press(&f, SPFX_UI_KEY_ESCAPE, 0);
  pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, r.x + 50, r.y + 30);
  pointer(&f, SPFX_UI_EVENT_POINTER_UP, r.x + 50, r.y + 30);
  CHECK_NEAR(a.size, 100, 0.01);
  ui_fixture_close(&f);
}

TEST(a_splitter_moves_by_keys_and_actions) {
  page a = {.size = 100};
  ui_fixture f;
  open_page(&f, &a);
  CHECK(act(&f, "Divider", SPFX_UI_ACT_FOCUS, NULL));
  press(&f, SPFX_UI_KEY_RIGHT, 0);
  CHECK_NEAR(a.size, 112, 0.01);
  press(&f, SPFX_UI_KEY_LEFT, SPFX_UI_MOD_SHIFT);
  CHECK_NEAR(a.size, 111, 0.01);
  nav(&f, SPFX_UI_NAV_LEFT);
  CHECK_NEAR(a.size, 99, 0.01);
  CHECK(act(&f, "Divider", SPFX_UI_ACT_SET_VALUE, "20"));
  CHECK_NEAR(a.size, 50, 0.01);
  CHECK(act(&f, "Divider", SPFX_UI_ACT_INCREMENT, NULL));
  CHECK_NEAR(a.size, 62, 0.01);
  SEES(&f, "splitter \"Divider\" value=\"62\"");
  ui_fixture_close(&f);
}

typedef struct squeeze {
  double value;
  float width;
} squeeze;

static void squeeze_build(spfx_ui *ui, void *user) {
  squeeze *a = user;
  spfx_ui_begin(ui, UI_BOX(.layout = SPFX_UI_ROW, .width = SPFX_UI_PT(a->width)));
  spfx_ui_button(ui, "Discard the change", NULL);
  spfx_ui_number(ui, "Width", &a->value,
                 &(spfx_ui_number_desc){.box = {.width = SPFX_UI_GROW}, .prefix = "X", .unit = "m"});
  spfx_ui_end(ui);
}

TEST(a_button_keeps_its_word_and_a_number_its_digits) {
  squeeze roomy = {.value = 1234.5, .width = 600}, tight = {.value = 1234.5, .width = 60};
  ui_fixture f;
  ui_fixture_open(&f, 700, 100, squeeze_build, &roomy);
  settle(&f);
  float word = ui_rect_at(&f, "Discard the change").w;
  ui_fixture_close(&f);
  ui_fixture_open(&f, 700, 100, squeeze_build, &tight);
  settle(&f);
  CHECK_NEAR(ui_rect_at(&f, "Discard the change").w, word, 0.01);
  CHECK(ui_rect_at(&f, "Width").w > 40); // Its six characters and padding, whatever the row has left.
  SEES(&f, "value=\"1234.5 m\"");
  ui_fixture_close(&f);
}
