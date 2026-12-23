// Back to the default without the pointer: by a key on the value that has the keyboard, and from the value's
// menu. In all three arrangements, for several things, and in a running game.
#include "editor/support.h"

#include <stdio.h>

#define REACH         "script.coin.reach"
#define DEFAULT_JUMP  2.5
#define DEFAULT_REACH 0.9

// The control of a value, wherever this arrangement has it.
static const char *control(look_way way, const char *key, const char *label) {
  static char path[96];
  static const char *const in[LOOK_WAYS] = {"/value", "/now", ""};
  snprintf(path, sizeof(path), "%s%s/%s", key, in[way], label);
  return path;
}

// As Tab does it: the value has the keyboard, and nothing is being typed.
static spfx_ui_id focus(desk *d, const char *path) {
  spfx_ui_id id = spfx_ui_find(d->look->ui, d->look->screen, path);
  if (!id.id) test_fail(__FILE__, __LINE__, "%s isn't there", path);
  spfx_ui_focus(d->look->ui, id);
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_frames(d, 4);
  return id;
}

static bool has_keyboard(desk *d, spfx_ui_id id) {
  return spfx_ui_get_signal(d->look->ui, id).focused;
}

static size_t steps(desk *d) { // How many there are to take back.
  size_t count = 0;
  while (ses_undo(d->ses)) count++;
  for (size_t i = 0; i < count; i++) ses_redo(d->ses);
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_frames(d, 3);
  return count;
}

static void choose_both(desk *d, const char *first, const char *shown) {
  desk_select(d, first);
  ses_select_item(d->ses, desk_item(d, shown), SES_SELECT_ADD);
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_frames(d, 20);
}

static double reach_of(desk *d, const char *name) {
  desk_select(d, name);
  return desk_number(d, REACH);
}

static void by_key(desk *d, look_way way) {
  desk_choose_fox(d);
  desk_type_number(d, desk_jump(way), "3.4");
  CHECK_NEAR(desk_number(d, JUMP), 3.4, 1e-6);
  spfx_ui_id jump = focus(d, desk_jump(way));
  desk_do(d, LOOK_DO_RESET);
  CHECK_NEAR(desk_number(d, JUMP), DEFAULT_JUMP, 1e-6);
  CHECK_STR(ses_undo_label(d->ses), "Reset Jump height");
  CHECK(has_keyboard(d, jump)); // So that Tab goes on from there.
  CHECK(!desk_has(d, "scene/notice"));

  // Once more there is nothing to do, and it says so instead of making a step.
  size_t before = steps(d);
  focus(d, desk_jump(way));
  desk_do(d, LOOK_DO_RESET);
  CHECK(desk_has(d, "scene/notice"));
  CHECK_STR(d->look->notice.text, LOOK_IS_DEFAULT);
  CHECK_INT(steps(d), before);

  // What was being typed counts first, so it isn't lost.
  focus(d, desk_jump(way));
  desk_type(d, "7");
  desk_do(d, LOOK_DO_RESET);
  CHECK_NEAR(desk_number(d, JUMP), DEFAULT_JUMP, 1e-6);
  CHECK(!spfx_ui_is_editing(d->look->ui));
  CHECK(ses_undo(d->ses));
  CHECK_NEAR(desk_number(d, JUMP), 7, 1e-6);
  CHECK(ses_undo(d->ses));
  CHECK_NEAR(desk_number(d, JUMP), DEFAULT_JUMP, 1e-6);
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_frames(d, 3);
}

// The one whose value shows may well have its default. What counts is that one of them hasn't.
static void for_several(desk *d, look_way way) {
  const char *reach = control(way, REACH, "Reach");
  desk_select(d, "Path coin");
  desk_type_number(d, reach, "2");
  choose_both(d, "Path coin", "Far coin");
  CHECK_INT(d->look->chosen_count, 2);
  CHECK_NEAR(desk_number(d, REACH), DEFAULT_REACH, 1e-6);
  focus(d, reach);
  desk_do(d, LOOK_DO_RESET);
  CHECK_STR(ses_undo_label(d->ses), "Reset Reach");
  CHECK_NEAR(reach_of(d, "Path coin"), DEFAULT_REACH, 1e-6);
  CHECK_NEAR(reach_of(d, "Far coin"), DEFAULT_REACH, 1e-6);
}

static void by_menu(desk *d, look_way way) {
  desk_choose_fox(d);
  spfx_rect line;
  CHECK(desk_find(d, JUMP, &line));
  desk_right_click(d, line.x + 24, line.y + 12); // On its name, not on the number.
  desk_frames(d, 4);
  CHECK(desk_has(d, "Menu/Reset Jump height"));
  CHECK(!desk_has(d, "Menu/Rename"));             // It is about the value and not about the fox.
  CHECK(desk_press(d, "Menu/Reset Jump height")); // Dimmed, because there is nothing to go back from.
  desk_frames(d, 4);
  CHECK(desk_has(d, "Menu/Reset Jump height"));
  desk_key(d, 0, SPFX_UI_KEY_ESCAPE);
  desk_frames(d, 4);
  CHECK(!desk_has(d, "Menu"));

  desk_type_number(d, desk_jump(way), "3.4");
  focus(d, desk_jump(way));
  desk_key(d, SPFX_UI_MOD_SHIFT, SPFX_UI_KEY_F10); // By the keyboard alone. A field has Enter to itself.
  desk_frames(d, 4);
  CHECK(desk_has(d, "Menu/Reset Jump height"));
  desk_key(d, 0, SPFX_UI_KEY_ENTER);
  desk_frames(d, 4);
  CHECK_NEAR(desk_number(d, JUMP), DEFAULT_JUMP, 1e-6);
  CHECK_STR(ses_undo_label(d->ses), "Reset Jump height");
}

// Tried like any other change: it is listed, and "Discard" takes it back.
static void while_playing(desk *d, look_way way) {
  desk_choose_fox(d);
  desk_type_number(d, desk_jump(way), "3.4");
  size_t before = steps(d);
  desk_play(d);
  focus(d, desk_jump(way));
  desk_do(d, LOOK_DO_RESET);
  CHECK_INT(d->look->play, SES_PLAYING);
  CHECK_NEAR(desk_number(d, JUMP), DEFAULT_JUMP, 1e-6);
  CHECK_INT(d->look->tried_count, 1);
  focus(d, desk_jump(way));
  desk_do(d, LOOK_DO_RESET); // Nothing changes, and it says why.
  CHECK_INT(d->look->tried_count, 1);
  CHECK_STR(d->look->notice.text, LOOK_IS_DEFAULT);
  desk_stop(d);
  CHECK_NEAR(desk_number(d, JUMP), 3.4, 1e-6);
  CHECK_INT(d->look->tried_count, 1);
  ses_tune_discard(d->ses, SPFX_TUNED_ALL);
  CHECK_INT(steps(d), before); // The scene knows nothing of it.
}

// The lines of Pages are being rebuilt and get their call there, and their place in this loop with it.
static void everywhere(const char *name, void (*what)(desk *d, look_way way)) {
  for (int way = 0; way < LOOK_PAGES; way++) {
    desk d;
    if (!desk_open(&d, name, (look_way)way, LOOK_DARK, 1)) return;
    what(&d, (look_way)way);
    desk_close(&d);
  }
}

TEST(a_key_resets_the_value_that_has_the_keyboard) {
  everywhere("reset", by_key);
}

TEST(the_key_resets_it_in_everything_chosen) {
  everywhere("reset_all", for_several);
}

TEST(the_menu_of_a_value_resets_it) {
  everywhere("reset_menu", by_menu);
}

TEST(a_reset_in_a_running_game_is_only_tried) {
  everywhere("reset_play", while_playing);
}

// Anywhere else the key is nobody's: a name that is being typed goes on being typed, and nothing changes.
TEST(the_key_means_nothing_where_no_value_has_the_keyboard) {
  desk d;
  if (!desk_open(&d, "reset_not", LOOK_CANVAS, LOOK_DARK, 1)) return;
  desk_choose_fox(&d);
  desk_type_number(&d, desk_jump(LOOK_CANVAS), "3.4");
  spfx_ui_focus(d.look->ui, (spfx_ui_id){0});
  desk_frames(&d, 3);
  desk_do(&d, LOOK_DO_RESET);
  CHECK_NEAR(desk_number(&d, JUMP), 3.4, 1e-6);

  desk_do(&d, LOOK_DO_RENAME);
  desk_type(&d, "Vix");
  desk_do(&d, LOOK_DO_RESET);
  CHECK(d.look->renaming.node != 0);
  desk_type(&d, "en");
  desk_key(&d, 0, SPFX_UI_KEY_ENTER);
  desk_frames(&d, 3);
  CHECK_STR(desk_chosen(&d), "Vixen");
  CHECK_NEAR(desk_number(&d, JUMP), 3.4, 1e-6);
  desk_close(&d);
}
