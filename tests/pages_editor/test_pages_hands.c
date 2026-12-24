// What hands do to the index besides the usual: they drag while it wants to fold, lose the window, change the
// arrangement, and type on. An entry is its thing, wherever in the index it stands.
#include "pages.h"

#include <stdio.h>

static void middle(spfx_rect r, desk *d) {
  desk_move(d, r.x + r.w / 2, r.y + r.h / 2);
}

// Presses an entry and moves a little, which takes it.
static bool take(desk *d, const char *name) {
  spfx_rect r;
  if (!pages_entry(d, name, &r)) return false;
  middle(r, d);
  desk_down(d);
  desk_move(d, r.x + r.w / 2 + 12, r.y + r.h / 2);
  desk_frames(d, 4);
  return true;
}

static void carry_to(desk *d, const char *name) {
  spfx_rect r;
  if (pages_entry(d, name, &r)) middle(r, d);
  desk_frames(d, 4);
}

static void let_go(desk *d) {
  desk_up(d);
  desk_frames(d, 4);
}

static void key(desk *d, uint8_t mods, uint32_t which) {
  desk_key(d, mods, which);
  desk_frames(d, 4);
}

// What Enter chooses is what the keyboard of the index was on.
static const char *keyboard_on(desk *d) {
  key(d, 0, SPFX_UI_KEY_ENTER);
  return desk_chosen(d);
}

TEST(a_drag_past_a_piece_of_a_folded_group_moves_nothing_until_it_is_let_go) {
  desk d;
  if (!desk_open(&d, "piece-dragged", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  desk_select(&d, "Grass 2"); // As a click on the ground in the scene does. The group is unfolded.
  spfx_rect before, now;
  if (pages_entry(&d, "Low ledge", &before) && take(&d, "Low ledge")) {
    CHECK(ses_undo_label(d.ses) == NULL);
    CHECK_STR(desk_parent(&d, "Low ledge"), "Level");
    CHECK(desk_has(&d, "carried") && desk_has(&d, "index/Grass 2"));
    if (pages_entry(&d, "Low ledge", &now)) CHECK_NEAR(now.y, before.y, 0.5);
    carry_to(&d, "Coins");
    CHECK(ses_undo_label(d.ses) == NULL);
    let_go(&d);
    CHECK_STR(desk_parent(&d, "Low ledge"), "Coins");
    desk_do(&d, LOOK_DO_UNDO);
    CHECK(ses_undo_label(d.ses) == NULL);
  }
  desk_close(&d);
}

TEST(a_right_click_past_a_piece_of_a_folded_group_opens_the_menu) {
  desk d;
  if (!desk_open(&d, "piece-menu", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  desk_select(&d, "Grass 2");
  spfx_rect before, now;
  if (pages_entry(&d, "Low ledge", &before)) {
    desk_right_click(&d, before.x + before.w / 2, before.y + before.h / 2);
    CHECK_STR(desk_chosen(&d), "Low ledge");
    CHECK(desk_has(&d, "Menu/Rename"));
    if (pages_entry(&d, "Low ledge", &now)) CHECK_NEAR(now.y, before.y, 0.5); // Nothing moves under a menu.
  }
  desk_close(&d);
}

TEST(a_drag_is_given_up_when_the_window_loses_the_keyboard_in_the_index) {
  desk d;
  if (!desk_open(&d, "focus-lost", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  if (take(&d, "Well")) {
    carry_to(&d, "Coins");
    spfx_input_send(d.app, &(spfx_event){.kind = SPFX_EVENT_FOCUS_LOST});
    desk_frames(&d, 4);
    CHECK(!desk_has(&d, "carried"));
    CHECK_STR(desk_parent(&d, "Well"), "Level");
    CHECK(ses_undo_label(d.ses) == NULL);
    let_go(&d);
    CHECK(ses_undo_label(d.ses) == NULL);
  }
  desk_close(&d);
}

TEST(a_drag_is_given_up_when_the_arrangement_changes) {
  desk d;
  if (!desk_open(&d, "way-changed", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  if (take(&d, "Well")) {
    carry_to(&d, "Coins");
    key(&d, SPFX_UI_MOD_PRIMARY, '1');
    CHECK_INT(look_get_way(d.look), LOOK_CANVAS);
    let_go(&d);
    key(&d, SPFX_UI_MOD_PRIMARY, '3');
    desk_frames(&d, 20);
    CHECK(!desk_has(&d, "carried"));
    CHECK_STR(desk_parent(&d, "Well"), "Level");
    CHECK(ses_undo_label(d.ses) == NULL);
  }
  desk_close(&d);
}

// The move and the release can come in one update, before the screen was built about where the pointer is
// now.
TEST(it_lands_where_it_is_let_go_and_not_where_it_was_a_moment_before) {
  desk d;
  if (!desk_open(&d, "let-go", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  if (take(&d, "Well")) {
    carry_to(&d, "Coins");
    spfx_vec2 away = {d.pointer.x, 20};
    spfx_input_send(
        d.app,
        &(spfx_event){.kind = SPFX_EVENT_POINTER_MOVE, .position = away, .delta = {0, away.y - d.pointer.y}});
    spfx_input_send(
        d.app, &(spfx_event){.kind = SPFX_EVENT_BUTTON_UP, .button = SPFX_BUTTON_LEFT, .position = away});
    desk_frames(&d, 4);
    CHECK_STR(desk_parent(&d, "Well"), "Level");
    CHECK(ses_undo_label(d.ses) == NULL);
  }
  desk_close(&d);
}

TEST(letting_go_of_what_was_dragged_back_onto_itself_chooses_nothing_else) {
  desk d;
  if (!desk_open(&d, "back", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  pages_choose_two(&d, "Low ledge", "Well");
  if (take(&d, "Well")) {
    carry_to(&d, "Coins");
    carry_to(&d, "Well");
    let_go(&d);
    CHECK(pages_chosen(&d, "Low ledge") && pages_chosen(&d, "Well"));
    CHECK(ses_undo_label(d.ses) == NULL);
  }
  desk_close(&d);
}

// Some hundred things, so that the index is far longer than its place.
static void fill(desk *d) {
  for (int i = 0; i < 2; i++) {
    desk_select(d, "Level");
    CHECK(ses_duplicate_selection(d->ses));
    desk_frames(d, 4);
  }
}

TEST(f2_renames_the_chosen_thing_however_far_its_entry_is_out_of_view) {
  desk d;
  if (!desk_open(&d, "f2-away", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  CHECK(ses_rename(d.ses, desk_item(&d, "Hills"), "Mound")); // The copies will have their own "Hills".
  desk_frames(&d, 4);
  fill(&d);
  pages_choose_nothing(&d);
  pages_click(&d, "Mound", 0);
  CHECK_STR(desk_chosen(&d), "Mound");
  // The arrows only walk, and the chosen entry is left behind.
  for (int i = 0; i < 200 && desk_has(&d, "index/Mound"); i++) desk_key(&d, 0, SPFX_UI_KEY_DOWN);
  desk_frames(&d, 4);
  CHECK(!desk_has(&d, "index/Mound"));
  size_t things = desk_things(&d);
  key(&d, 0, SPFX_UI_KEY_F2);
  CHECK(desk_has(&d, "index/Mound/rename"));
  key(&d, 0, SPFX_UI_KEY_BACKSPACE);
  CHECK_INT(desk_things(&d), things);
  desk_type(&d, "Far hills");
  key(&d, 0, SPFX_UI_KEY_ENTER);
  CHECK_STR(desk_chosen(&d), "Far hills");
  CHECK_INT(desk_things(&d), things);
  desk_close(&d);
}

// In every arrangement: the chosen thing isn't in a list that is filtered to something else.
TEST(f2_renames_the_chosen_thing_that_a_filter_hides) {
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!desk_open(&d, "f2-hidden", (look_way)way, LOOK_LIGHT, 1)) return;
    desk_select(&d, "Well");
    desk_do(&d, LOOK_DO_FIND);
    desk_type(&d, "coin");
    desk_frames(&d, 4);
    for (int i = 0; i < 4 && !d.look->listed; i++) key(&d, 0, SPFX_UI_KEY_TAB); // Out of the field.
    CHECK(d.look->listed);
    size_t things = desk_things(&d);
    key(&d, 0, SPFX_UI_KEY_F2);
    desk_frames(&d, 10);
    key(&d, 0, SPFX_UI_KEY_BACKSPACE);
    if (desk_things(&d) != things) test_fail(__FILE__, __LINE__, "way %d deleted the thing", way);
    desk_type(&d, "Spring");
    key(&d, 0, SPFX_UI_KEY_ENTER);
    if (strcmp(desk_chosen(&d), "Spring")) test_fail(__FILE__, __LINE__, "way %d didn't rename", way);
    CHECK(d.look->listed); // The keyboard is back in the list, although the name may have stood elsewhere.
    desk_close(&d);
  }
}

// Cmd and an arrow walks a tree without choosing, and the wheel then takes the chosen row out of the tree.
TEST(f2_in_a_tree_renames_the_chosen_thing_after_the_keyboard_walked_away) {
  for (int way = LOOK_CANVAS; way <= LOOK_BENCH; way++) {
    desk d;
    if (!desk_open(&d, "f2-walked", (look_way)way, LOOK_LIGHT, 1)) return;
    desk_select(&d, "Well"); // Sixty of them, beside each other.
    for (int i = 0; i < 60; i++) CHECK(ses_duplicate_selection(d.ses));
    pages_choose_nothing(&d);
    if (way == LOOK_CANVAS) desk_do(&d, LOOK_DO_LIST); // Its outline floats and is closed.
    desk_frames(&d, 10);
    CHECK(desk_press(&d, "Outline/Camera"));
    desk_frames(&d, 4);
    key(&d, SPFX_UI_MOD_PRIMARY, SPFX_UI_KEY_DOWN);
    spfx_rect r;
    if (desk_find(&d, "Outline/Sky", &r)) desk_move(&d, r.x + r.w / 2, r.y + r.h / 2);
    for (int i = 0; i < 20; i++) desk_wheel(&d, 0, -3);
    desk_frames(&d, 30);
    CHECK_STR(desk_chosen(&d), "Camera");
    CHECK(!desk_has(&d, "Outline/Camera"));
    size_t things = desk_things(&d);
    key(&d, 0, SPFX_UI_KEY_F2);
    desk_frames(&d, 10);
    key(&d, 0, SPFX_UI_KEY_BACKSPACE);
    if (desk_things(&d) != things) test_fail(__FILE__, __LINE__, "way %d deleted the thing", way);
    desk_type(&d, "Eye");
    key(&d, 0, SPFX_UI_KEY_ENTER);
    if (strcmp(desk_chosen(&d), "Eye")) test_fail(__FILE__, __LINE__, "way %d didn't rename", way);
    desk_close(&d);
  }
}

static bool whole_index(desk *d) {
  return desk_has(d, "index/Well") && desk_has(d, "index/Camera");
}

TEST(a_filtered_index_always_has_its_field) {
  desk d;
  if (!desk_open(&d, "filtered", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  spfx_rect tall, now;
  CHECK(desk_find(&d, "Everything in the scene", &tall));
  desk_do(&d, LOOK_DO_FIND);
  desk_type(&d, "coin");
  desk_frames(&d, 4);
  desk_play(&d); // The field goes, and what was looked for with it.
  CHECK(!desk_has(&d, "find/Filter") && whole_index(&d));
  desk_stop(&d);
  CHECK(!desk_has(&d, "find/Filter") && whole_index(&d));

  key(&d, SPFX_UI_MOD_PRIMARY, '2');
  desk_do(&d, LOOK_DO_FIND);
  desk_type(&d, "fox");
  desk_frames(&d, 4);
  key(&d, SPFX_UI_MOD_PRIMARY, '3');
  desk_frames(&d, 20);
  CHECK(desk_has(&d, "find/Filter") && !desk_has(&d, "index/Well"));
  // As high as for the whole index, of which the field takes its room.
  if (desk_find(&d, "Everything in the scene", &now)) CHECK(now.h > tall.h - 50);
  desk_close(&d);
}

// The same for the floating outline of Canvas, which playing closes.
TEST(playing_in_canvas_leaves_no_filter_behind_a_closed_outline) {
  desk d;
  if (!desk_open(&d, "filtered-canvas", LOOK_CANVAS, LOOK_LIGHT, 1)) return;
  desk_do(&d, LOOK_DO_FIND);
  desk_type(&d, "coin");
  desk_frames(&d, 4);
  desk_play(&d);
  desk_stop(&d);
  CHECK_STR(d.look->filter, "");
  key(&d, SPFX_UI_MOD_PRIMARY, '2'); // And another arrangement's filter opens the outline that shows it.
  desk_do(&d, LOOK_DO_FIND);
  desk_type(&d, "fox");
  desk_frames(&d, 4);
  key(&d, SPFX_UI_MOD_PRIMARY, '1');
  desk_frames(&d, 10);
  CHECK_STR(d.look->filter, "fox");
  CHECK(desk_has(&d, "Outline"));
  desk_close(&d);
}

// While a game runs, neither Canvas nor Pages has the field, and Canvas has no way to close its outline.
TEST(a_filter_of_the_workbench_opens_nothing_over_a_running_game) {
  desk d;
  if (!desk_open(&d, "filtered-play", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  desk_do(&d, LOOK_DO_FIND);
  desk_type(&d, "coin");
  desk_frames(&d, 4);
  desk_play(&d);
  CHECK_STR(d.look->filter, "coin"); // Its list stays as it was.
  look_set_way(d.look, LOOK_CANVAS);
  desk_frames(&d, 10);
  CHECK(!desk_has(&d, "Outline"));
  look_set_way(d.look, LOOK_PAGES);
  desk_frames(&d, 10);
  CHECK(!desk_has(&d, "find/Filter") && whole_index(&d));
  desk_stop(&d);
  desk_close(&d);
}

static void right_click(desk *d, const char *name) {
  spfx_rect r;
  if (!pages_entry(d, name, &r)) return;
  desk_right_click(d, r.x + r.w / 2, r.y + r.h / 2);
  desk_frames(d, 5);
  CHECK(desk_has(d, "Menu"));
  key(d, 0, SPFX_UI_KEY_ESCAPE);
  CHECK(!desk_has(d, "Menu"));
}

TEST(after_a_menu_in_the_index_the_keyboard_goes_on_from_its_entry) {
  desk d;
  if (!desk_open(&d, "after-menu", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  pages_click(&d, "Camera", 0);
  key(&d, 0, SPFX_UI_KEY_DOWN);
  CHECK_STR(keyboard_on(&d), "Sky");
  pages_click(&d, "Camera", 0);
  right_click(&d, "Hills");
  CHECK_STR(desk_chosen(&d), "Hills");
  key(&d, 0, SPFX_UI_KEY_DOWN);
  CHECK_STR(keyboard_on(&d), "Night");
  // Also where it was chosen already, and the arrows had walked away.
  pages_click(&d, "Hills", 0);
  for (int i = 0; i < 5; i++) key(&d, 0, SPFX_UI_KEY_DOWN);
  right_click(&d, "Hills");
  key(&d, 0, SPFX_UI_KEY_DOWN);
  CHECK_STR(keyboard_on(&d), "Night");
  desk_close(&d);
}

TEST(shift_and_the_arrows_choose_in_the_index_and_move_nothing) {
  desk d;
  if (!desk_open(&d, "shift-arrows", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  pages_click(&d, "Low ledge", 0);
  key(&d, SPFX_UI_MOD_SHIFT, SPFX_UI_KEY_DOWN);
  CHECK(ses_undo_label(d.ses) == NULL);
  CHECK(pages_chosen(&d, "Low ledge") && pages_chosen(&d, "High ledge"));
  CHECK_INT(d.look->chosen_count, 2);
  key(&d, SPFX_UI_MOD_SHIFT, SPFX_UI_KEY_UP); // Back again, and then past the start.
  CHECK_STR(desk_chosen(&d), "Low ledge");
  key(&d, SPFX_UI_MOD_SHIFT, SPFX_UI_KEY_UP);
  CHECK_INT(d.look->chosen_count, 2);
  CHECK(pages_chosen(&d, "Low ledge"));
  key(&d, SPFX_UI_MOD_SHIFT, SPFX_UI_KEY_END);
  CHECK(pages_chosen(&d, "Low ledge") && pages_chosen(&d, "West edge") && !pages_chosen(&d, "Camera"));
  key(&d, SPFX_UI_MOD_SHIFT, SPFX_UI_KEY_HOME);
  CHECK(pages_chosen(&d, "Low ledge") && pages_chosen(&d, "Camera") && !pages_chosen(&d, "West edge"));
  CHECK(ses_undo_label(d.ses) == NULL);
  desk_close(&d);
}

TEST(shift_and_a_click_can_make_the_range_smaller) {
  desk d;
  if (!desk_open(&d, "shift-smaller", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  pages_click(&d, "Well", 0);
  pages_click(&d, "Bent tree", SPFX_UI_MOD_SHIFT);
  CHECK_INT(d.look->chosen_count, 3);
  pages_click(&d, "Old tree", SPFX_UI_MOD_SHIFT);
  CHECK_INT(d.look->chosen_count, 2);
  CHECK(pages_chosen(&d, "Well") && pages_chosen(&d, "Old tree"));
  pages_click(&d, "Low ledge", SPFX_UI_MOD_SHIFT); // To the other side of where it started.
  CHECK(pages_chosen(&d, "Low ledge") && pages_chosen(&d, "Well") && !pages_chosen(&d, "Old tree"));
  pages_click(&d, "Bent tree", SPFX_UI_MOD_SHIFT | SPFX_UI_MOD_PRIMARY); // With Cmd it is added.
  CHECK(pages_chosen(&d, "Low ledge") && pages_chosen(&d, "Well") && pages_chosen(&d, "Bent tree"));
  desk_close(&d);
}

TEST(home_end_and_the_page_keys_walk_the_index) {
  desk d;
  if (!desk_open(&d, "pages-keys", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  pages_click(&d, "Night", 0);
  key(&d, 0, SPFX_UI_KEY_END);
  CHECK_STR(keyboard_on(&d), "Far coin");
  key(&d, 0, SPFX_UI_KEY_HOME);
  CHECK_STR(keyboard_on(&d), "Camera");
  // A page is the rows that show, so two columns of one page are passed by one and a half presses.
  key(&d, 0, SPFX_UI_KEY_PAGE_DOWN);
  char further[96];
  snprintf(further, sizeof(further), "%s", keyboard_on(&d));
  CHECK(strcmp(further, "Camera") != 0 && strcmp(further, "Sky") != 0 && strcmp(further, "Far coin") != 0);
  key(&d, 0, SPFX_UI_KEY_PAGE_UP);
  CHECK_STR(keyboard_on(&d), "Camera");
  desk_close(&d);
}

TEST(a_click_that_folds_a_group_again_leaves_the_keyboard_on_what_was_clicked) {
  desk d;
  if (!desk_open(&d, "fold-click", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  desk_select(&d, "Grass 15"); // As its link on the page of the ground does.
  pages_click(&d, "Well", 0);
  CHECK_STR(keyboard_on(&d), "Well");
  key(&d, 0, SPFX_UI_KEY_DOWN);
  CHECK_STR(keyboard_on(&d), "Old tree");
  // Scrolled to the end, the clicked entry stands further down than the folded list is long.
  desk_select(&d, "Grass 15");
  spfx_rect r;
  if (pages_entry(&d, "Well", &r)) middle(r, &d);
  for (int i = 0; i < 10; i++) desk_wheel(&d, 0, -3);
  desk_frames(&d, 40);
  pages_click(&d, "Far coin", 0);
  CHECK_STR(keyboard_on(&d), "Far coin");
  desk_close(&d);
}

TEST(the_keyboard_stays_with_a_thing_that_is_moved) {
  desk d;
  if (!desk_open(&d, "reordered", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  pages_click(&d, "Well", 0);
  for (int i = 0; i < 3; i++) {
    desk_do(&d, LOOK_DO_DOWN);
    CHECK_STR(keyboard_on(&d), "Well");
  }
  desk_do(&d, LOOK_DO_UNDO);
  CHECK_STR(keyboard_on(&d), "Well");
  desk_do(&d, LOOK_DO_DELETE); // Then it is on what stands in its place.
  char next[96];
  snprintf(next, sizeof(next), "%s", keyboard_on(&d));
  CHECK(next[0]);
  key(&d, 0, SPFX_UI_KEY_DOWN);
  CHECK(keyboard_on(&d)[0] && strcmp(desk_chosen(&d), next) != 0);
  desk_close(&d);
}

TEST(taking_one_out_with_the_command_key_leaves_the_keyboard_on_it) {
  desk d;
  if (!desk_open(&d, "taken-out", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  pages_click(&d, "Well", 0);
  pages_click(&d, "High coin", SPFX_UI_MOD_PRIMARY);
  pages_click(&d, "High coin", SPFX_UI_MOD_PRIMARY);
  CHECK_STR(desk_chosen(&d), "Well");
  CHECK_STR(keyboard_on(&d), "High coin");
  desk_close(&d);
}

TEST(an_empty_index_does_not_take_the_keyboard_from_the_field_later) {
  desk d;
  if (!desk_open(&d, "empty-find", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  desk_select(&d, "Fox");
  size_t things = desk_things(&d);
  desk_do(&d, LOOK_DO_FIND);
  desk_type(&d, "zz");
  desk_frames(&d, 4);
  key(&d, 0, SPFX_UI_KEY_TAB); // To the list, which has nothing.
  key(&d, SPFX_UI_MOD_SHIFT, SPFX_UI_KEY_TAB);
  static const char *const letters[] = {"c", "h", "e", "s", "t"};
  for (int i = 0; i < 5;
       i++) { // One after the other, as they are typed: after the first, things match again.
    desk_type(&d, letters[i]);
    desk_frames(&d, 4);
  }
  CHECK_INT(desk_things(&d), things);
  CHECK(!desk_row(&d, "Fox").off);
  CHECK(ses_undo_label(d.ses) == NULL);
  CHECK_STR(d.look->filter, "chest");
  desk_close(&d);
}

static void hover(desk *d, const char *path) {
  desk_move(d, 1000, 500);
  desk_frames(d, 60);
  spfx_rect r;
  if (desk_find(d, path, &r)) desk_move(d, r.x + 10, r.y + r.h / 2);
  desk_frames(d, 90);
}

TEST(a_cut_name_has_all_of_it_in_its_tooltip_however_short_it_is) {
  desk d;
  if (!desk_open_sized(&d, "cut-name", LOOK_PAGES, 1280, 720)) return;
  CHECK(ses_rename(d.ses, desk_item(&d, "Bars"), "WWWWWWWWWWWWWWWW")); // 16 letters.
  desk_frames(&d, 10);
  hover(&d, "index/WWWWWWWWWWWWWWWW/names/name");
  CHECK(desk_has(&d, "tip"));
  hover(&d, "index/Well/names/name");
  CHECK(!desk_has(&d, "tip"));
  desk_close(&d);
}

// The name of a thing at the head says how to change it, also where it is a long one.
TEST(a_long_name_says_that_it_can_be_changed) {
  for (int way = 0; way < LOOK_WAYS; way++) {
    static const char *const head[] = {"card/head/name", "Properties/head/title/name", "page/name"};
    desk d;
    if (!desk_open(&d, "long-name", (look_way)way, LOOK_LIGHT, 1)) return;
    CHECK(ses_rename(d.ses, desk_item(&d, "Well"), "Old mill with a broken wheel"));
    desk_select(&d, "Well");
    desk_frames(&d, 20);
    hover(&d, head[way]);
    CHECK(desk_has(&d, "tip"));
    desk_close(&d);
  }
}

// How many letters have room depends on the letters and on what stands beside them.
TEST(a_short_name_that_is_cut_at_the_head_has_all_of_it_in_its_tooltip) {
  static const char wide[] = "WWWWWWWWWWWWWWWWWWWWWWWW", narrow[] = "iiiiiiiiiiiiiiiiiiiiiiii";
  static const char *const head[] = {"card/head/name", "Properties/head/title/name"};
  for (int way = LOOK_CANVAS; way <= LOOK_BENCH; way++) {
    desk d;
    if (!desk_open_sized(&d, "short-name", (look_way)way, 900, 700)) return;
    ses_item well = desk_item(&d, "Well");
    desk_select(&d, "Well");
    for (int cut = 0; cut < 2; cut++) {
      CHECK(ses_rename(d.ses, well, cut ? wide : narrow));
      spfx_ui_invalidate(d.look->ui, d.look->screen);
      hover(&d, head[way]);
      char tip[80];
      snprintf(tip, sizeof(tip), "%s%sRename  %s", cut ? wide : "", cut ? "\n" : "",
               look_chord(d.look, LOOK_DO_RENAME));
      if (!desk_shows(&d, tip)) test_fail(__FILE__, __LINE__, "%s: no \"%s\"", desk_way_names[way], tip);
    }
    desk_close(&d);
  }
}

// It has three lines for its name, so that the page under it stays in view. A name that has room there isn't
// said twice. A screen at 125 % or 150 % makes each line a little higher, as it has only whole pixels.
TEST(a_name_that_leads_a_page_is_cut_after_three_lines) {
  static const struct {
    const char *name;
    int lines;
    bool cut;
  } names[] = {
      {"Well", 1, false},
      {"The old well at the edge of the hollow, where nobody goes", 3, false},
      {"The very old and rather crooked signpost at the end of the long path to the well in the hollow", 3,
       true},
  };
  static const float scales[] = {1, 1.25f, 1.5f};
  for (size_t k = 0; k < LOOK_COUNT(scales); k++) {
    desk d;
    if (!desk_open_scaled(&d, "page-lines", LOOK_PAGES, 900, 700, scales[k])) return;
    ses_item well = desk_item(&d, "Well");
    desk_select(&d, "Well");
    float line = LOOK_PAGE_LINE * spfx_ui_points(d.look->ui, SPFX_UI_N_TEXT_XL);
    for (size_t i = k ? 1 : 0; i < LOOK_COUNT(names); i++) { // The short one once.
      CHECK(ses_rename(d.ses, well, names[i].name));
      for (int build = 0; build < 2; build++) { // The second knows how high the first one became.
        spfx_ui_invalidate(d.look->ui, d.look->screen);
        desk_frames(&d, 2);
      }
      spfx_rect r;
      // A name that is cut has two more points, by which the page knows that it is.
      float high = names[i].cut ? 3 * line + 2 : ceilf(line * scales[k]) / scales[k] * (float)names[i].lines;
      if (desk_find(&d, "page/title/name", &r))
        CHECK_NEAR(r.h, ceilf(high * scales[k] - 0.01f) / scales[k], 0.02);
      if (d.look->name_cut != names[i].cut)
        test_fail(__FILE__, __LINE__, "%s, at %g: cut is %d", names[i].name, (double)scales[k],
                  d.look->name_cut);
      if (k) continue;
      hover(&d, "page/title/name");
      char tip[160];
      snprintf(tip, sizeof(tip), "%s%sRename  %s", names[i].cut ? names[i].name : "",
               names[i].cut ? "\n" : "", look_chord(d.look, LOOK_DO_RENAME));
      if (!desk_shows(&d, tip)) test_fail(__FILE__, __LINE__, "%s: no \"%s\"", names[i].name, tip);
    }
    desk_close(&d);
  }
}

TEST(a_cut_name_in_a_tree_has_a_tooltip_too) {
  desk d;
  if (!desk_open(&d, "cut-tree", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  CHECK(ses_rename(d.ses, desk_item(&d, "Well"), "WWWWWWWWWWWWWWWWWWWWWWW")); // 23 letters.
  desk_frames(&d, 10);
  spfx_ui_id row = spfx_ui_find(d.look->ui, d.look->screen, "Outline/WWWWWWWWWWWWWWWWWWWWWWW");
  spfx_rect r = spfx_ui_rect_of(d.look->ui, row);
  CHECK(r.w > 0);
  desk_move(&d, r.x + r.w / 2, r.y + r.h / 2);
  desk_frames(&d, 90);
  CHECK(desk_has(&d, "tip"));
  desk_close(&d);
}

static size_t builds_in(desk *d, int updates) {
  size_t before = d->look->builds;
  desk_frames(d, updates);
  return d->look->builds - before;
}

// At 125 % and 175 % a row can't always be brought to stand on a whole pixel.
TEST(the_index_comes_to_rest_at_any_scale_of_the_display) {
  static const struct {
    float scale;
    int width, height;
  } screens[] = {{1.25f, 1440, 900}, {1.75f, 1440, 900}, {1.25f, 1280, 720}};
  for (int i = 0; i < 3; i++) {
    desk d;
    if (!desk_open(&d, "scaled", LOOK_PAGES, LOOK_LIGHT, 1)) return;
    d.scale = screens[i].scale;
    d.width = screens[i].width;
    d.height = screens[i].height;
    if (!desk_open_again(&d)) return;
    desk_select(&d, "Grass 3");
    desk_frames(&d, 100);
    CHECK_INT(builds_in(&d, 60), 0);
    desk_close(&d);
  }
}

TEST(a_frame_builds_the_screen_once_while_something_is_carried_or_comes_to_rest) {
  desk d;
  if (!desk_open(&d, "once", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  if (take(&d, "Well")) {
    desk_frames(&d, 10);
    CHECK(builds_in(&d, 30) <= 30);
    desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
    desk_frames(&d, 10);
    CHECK_INT(builds_in(&d, 30), 0); // Given up: nothing goes on, though the button is still down.
    let_go(&d);
  }
  desk_select(&d, "Grass 3"); // Unfolds, so that there is something to scroll.
  spfx_rect r;
  if (desk_find(&d, "Everything in the scene", &r)) middle(r, &d);
  desk_wheel(&d, 0, -1);
  CHECK(builds_in(&d, 40) <= 50); // Waiting to come to rest, and coming to rest.
  desk_close(&d);
}
