// The three menus: where they open, what is in them, and what they are about.
#include "editor/support.h"

static const char *const thing_lines[] = {"Open fox.luau",
                                          "Add a component…",
                                          "Add inside Fox…",
                                          "Cut",
                                          "Copy",
                                          "Paste",
                                          "Duplicate",
                                          "Rename",
                                          "Switch off",
                                          "Order",
                                          "Bring Fox into view",
                                          "Delete"};
static const char *const scene_lines[] = {"Add something…",
                                          "Paste",
                                          "Choose everything",
                                          "Find a thing",
                                          "Undo",
                                          "Redo",
                                          "Show everything",
                                          "Show what the game sees",
                                          "Grid",
                                          "Snap to steps",
                                          "Size of a step",
                                          "3D view",
                                          "Zoom",
                                          "Another scene…",
                                          "Save",
                                          "Go back to the saved version",
                                          "Arrangement"};

static void check_lines(desk *d, const char *const *lines, size_t count) {
  spfx_rect before = {0}, now;
  for (size_t i = 0; i < count; i++) {
    char path[96];
    snprintf(path, sizeof(path), "Menu/%s", lines[i]);
    if (!desk_find(d, path, &now)) continue;
    if (i && now.y <= before.y) test_fail(__FILE__, __LINE__, "\"%s\" stands in the wrong place", lines[i]);
    before = now;
  }
}

static void close(desk *d) {
  desk_key(d, 0, SPFX_UI_KEY_ESCAPE);
  desk_frames(d, 3);
  CHECK(!desk_has(d, "Menu"));
}

// The names of ways to open the same menu are for the message only.
static void check_thing(desk *d, const char *how) {
  desk_frames(d, 3);
  if (!desk_has(d, "Menu/Rename")) {
    test_fail(__FILE__, __LINE__, "way %d: no menu %s", look_get_way(d->look), how);
    return;
  }
  CHECK_STR(desk_chosen(d), "Fox");
  check_lines(d, thing_lines, LOOK_COUNT(thing_lines));
  close(d);
  CHECK_STR(desk_chosen(d), "Fox"); // Escape closed the menu and nothing else.
}

TEST(the_menu_of_a_thing_opens_everywhere) {
  static const char *const rows[] = {"outline/Outline/Fox", "Outline/Fox", "index/Fox"};
  static const char *const heads[] = {"card/head/more", "right/head/more", "page/title/more"};
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!desk_open(&d, "thing", (look_way)way, LOOK_DARK, 1)) return;
    if (way == LOOK_CANVAS) desk_do(&d, LOOK_DO_LIST);
    spfx_vec2 fox = desk_place(&d, -6, 0.8f);
    desk_right_click(&d, fox.x, fox.y); // It wasn't chosen before.
    check_thing(&d, "in the scene");
    CHECK(desk_press(&d, heads[way]));
    check_thing(&d, "at the name");
    spfx_ui_focus(d.look->ui, (spfx_ui_id){0});
    desk_do(&d, LOOK_DO_MENU);
    check_thing(&d, "with the key");
    spfx_rect row;
    if (desk_find(&d, rows[way], &row)) {
      ses_select_none(d.ses);
      desk_right_click(&d, row.x + row.w / 2, row.y + row.h / 2);
      check_thing(&d, "in the list");
      desk_do(&d, LOOK_DO_MENU); // The row has the keyboard now.
      check_thing(&d, "with the key in the list");
    }
    desk_close(&d);
  }
}

// What can't be done is there and says why, in every list (docs/design/actions.md, section 1).
TEST(the_surroundings_can_t_be_brought_into_view_from_their_menu) {
  static const char *const rows[] = {"outline/Outline/Night", "Outline/Night", "index/Night"};
  desk d;
  if (!desk_open(&d, "nowhere", LOOK_CANVAS, LOOK_DARK, 1)) return;
  desk_do(&d, LOOK_DO_LIST);
  for (int way = 0; way < LOOK_WAYS; way++) {
    look_set_way(d.look, (look_way)way);
    desk_select(&d, "Fox"); // The menu isn't about what was chosen before.
    spfx_rect row, line;
    if (!desk_find(&d, rows[way], &row)) continue;
    desk_right_click(&d, row.x + row.w / 2, row.y + row.h / 2);
    desk_frames(&d, 3);
    if (!desk_find(&d, "Menu/Bring Night into view", &line)) continue;
    const char *why = NULL;
    CHECK(!look_can(d.look, LOOK_DO_FRAME, &why));
    if (why) CHECK_STR(why, "The surroundings are everywhere.");
    desk_click(&d, line.x + line.w / 2, line.y + line.h / 2);
    CHECK(desk_has(&d, "Menu/Bring Night into view")); // It doesn't answer, so the menu stays.
    close(&d);
  }
  desk_close(&d);
}

TEST(the_menu_of_the_scene_opens_everywhere) {
  static const char *const mores[] = {"pill/after/more", "top/more", "controls/more"};
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!desk_open(&d, "scene", (look_way)way, LOOK_DARK, 1)) return;
    spfx_vec2 sky = desk_place(&d, 1, 5);
    desk_right_click(&d, sky.x, sky.y);
    check_lines(&d, scene_lines, LOOK_COUNT(scene_lines));
    close(&d);
    CHECK(desk_press(&d, mores[way]));
    desk_frames(&d, 3);
    check_lines(&d, scene_lines, LOOK_COUNT(scene_lines));
    CHECK(desk_press(&d, "Menu/Zoom")); // What lies behind an arrow opens beside it.
    desk_frames(&d, 3);
    CHECK(desk_has(&d, "Closer") && desk_has(&d, "Full size"));
    desk_key(&d, 0, SPFX_UI_KEY_ESCAPE); // One step back at a time.
    close(&d);
    spfx_ui_focus(d.look->ui, (spfx_ui_id){0});
    desk_do(&d, LOOK_DO_MENU);
    CHECK(desk_has(&d, "Menu/Choose everything"));
    CHECK(desk_press(&d, "Menu/Choose everything"));
    desk_frames(&d, 3);
    CHECK(!desk_has(&d, "Menu"));
    CHECK_INT(ses_selection(d.ses, NULL, 0), d.look->nodes[0].count);
    // What is chosen stays so, and the menu is still about the scene.
    desk_select(&d, "Hills");
    desk_right_click(&d, sky.x, sky.y);
    CHECK(desk_has(&d, "Menu/Choose everything"));
    CHECK_STR(desk_chosen(&d), "Hills");
    CHECK(desk_press(&d, "Menu/Grid"));
    desk_close(&d);
  }
}

// The right button also moves the view. Only where it is let go without having moved it asks for a menu.
TEST(moving_the_view_opens_no_menu) {
  desk d;
  if (!desk_open(&d, "moved", LOOK_CANVAS, LOOK_DARK, 1)) return;
  spfx_vec2 fox = desk_place(&d, -6, 0.8f);
  desk_right_drag(&d, fox.x, fox.y, fox.x + 80, fox.y - 30);
  CHECK(!desk_has(&d, "Menu"));
  CHECK_INT(ses_selection(d.ses, NULL, 0), 0);
  fox = desk_place(&d, -6, 0.8f);
  desk_right_drag(&d, fox.x, fox.y, fox.x + 1, fox.y + 1); // No hand is perfectly still.
  CHECK(desk_has(&d, "Menu/Rename"));
  close(&d);
  desk_play(&d); // A running game has the pointer to itself.
  desk_right_click(&d, fox.x, fox.y);
  CHECK(!desk_has(&d, "Menu"));
  desk_close(&d);
}

#ifdef __APPLE__
TEST(ctrl_and_a_click_is_the_right_button) {
  desk d;
  if (!desk_open(&d, "ctrl", LOOK_CANVAS, LOOK_DARK, 1)) return;
  spfx_vec2 fox = desk_place(&d, -6, 0.8f);
  desk_hold(&d, SPFX_KEY_LEFT_CTRL, true);
  desk_click(&d, fox.x, fox.y);
  desk_hold(&d, SPFX_KEY_LEFT_CTRL, false);
  desk_frames(&d, 3);
  CHECK(desk_has(&d, "Menu/Rename"));
  CHECK_STR(desk_chosen(&d), "Fox");
  close(&d);
  // It stays the right button until it is let go, though Ctrl isn't held that long.
  double x = desk_number(&d, "transform.position");
  spfx_vec2 before = desk_place(&d, 0, 0);
  desk_move(&d, fox.x, fox.y);
  desk_hold(&d, SPFX_KEY_LEFT_CTRL, true);
  desk_down(&d);
  desk_hold(&d, SPFX_KEY_LEFT_CTRL, false);
  desk_move(&d, fox.x + 50, fox.y);
  desk_up(&d);
  CHECK_NEAR(desk_place(&d, 0, 0).x - before.x, 50, 1);
  CHECK_NEAR(desk_number(&d, "transform.position"), x, 1e-6);
  desk_close(&d);
}
#endif

TEST(what_a_menu_cannot_do_says_why) {
  desk d;
  if (!desk_open(&d, "cannot", LOOK_BENCH, LOOK_DARK, 1)) return;
  desk_select(&d, "Hills");
  desk_do(&d, LOOK_DO_MENU);
  spfx_rect r;
  if (desk_find(&d, "Menu/Paste", &r)) {
    desk_move(&d, r.x + 20, r.y + r.h / 2);
    desk_frames(&d, 60);
    CHECK(desk_shows(&d, "Nothing was copied yet."));
    desk_click(&d, r.x + 20, r.y + r.h / 2);
    CHECK(desk_has(&d, "Menu")); // Nothing happened, so it stays.
  }
  close(&d);
  desk_close(&d);
}

// Keys without Ctrl or Cmd are the menu's as long as it is open, not the scene's behind it.
TEST(an_open_menu_has_the_keyboard_to_itself) {
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!desk_open(&d, "keys", (look_way)way, LOOK_DARK, 1)) return;
    desk_select(&d, "Fox");
    size_t things = desk_things(&d);
    double x = desk_number(&d, "transform.position");
    spfx_vec2 origin = desk_place(&d, 0, 0);
    float zoom = ses_view_zoom(d.ses);
    desk_do(&d, LOOK_DO_MENU);
    static const uint32_t keys[] = {SPFX_UI_KEY_DOWN,   SPFX_UI_KEY_DOWN,     SPFX_UI_KEY_UP, 'h', 'f', 'g',
                                    SPFX_UI_KEY_DELETE, SPFX_UI_KEY_BACKSPACE};
    for (size_t i = 0; i < LOOK_COUNT(keys); i++) desk_key(&d, 0, keys[i]);
    desk_key(&d, SPFX_UI_MOD_SHIFT, SPFX_UI_KEY_RIGHT);
    desk_frames(&d, 20);
    CHECK(desk_has(&d, "Menu/Rename"));
    CHECK_NEAR(desk_number(&d, "transform.position"), x, 1e-9);
    CHECK_INT(desk_things(&d), things);
    CHECK(!desk_row(&d, "Fox").off);
    CHECK(!d.look->grid);
    CHECK(ses_undo_label(d.ses) == NULL);
    CHECK_NEAR(desk_place(&d, 0, 0).x, origin.x, 1e-3);
    CHECK_NEAR(desk_place(&d, 0, 0).y, origin.y, 1e-3);
    CHECK_NEAR(ses_view_zoom(d.ses), zoom, 1e-6);
    close(&d);
    desk_close(&d);
  }
}

TEST(the_menu_of_several_is_about_all_of_them) {
  desk d;
  if (!desk_open(&d, "several", LOOK_BENCH, LOOK_DARK, 1)) return;
  ses_select_item(d.ses, desk_item(&d, "Fox"), SES_SELECT_ONLY);
  ses_select_item(d.ses, desk_item(&d, "Well"), SES_SELECT_ADD);
  desk_frames(&d, 3);
  spfx_vec2 fox = desk_place(&d, -6, 0.8f);
  desk_right_click(&d, fox.x, fox.y); // One of them: all stay chosen.
  CHECK_INT(ses_selection(d.ses, NULL, 0), 2);
  CHECK(desk_has(&d, "Menu/Bring them into view"));
  CHECK(desk_press(&d, "Menu/Switch off"));
  desk_frames(&d, 4);
  CHECK(desk_row(&d, "Fox").off && desk_row(&d, "Well").off);
  spfx_vec2 sign = desk_place(&d, -3.5f, 0.9f);
  desk_right_click(&d, sign.x, sign.y); // Another one: the menu is about that.
  CHECK_INT(ses_selection(d.ses, NULL, 0), 1);
  close(&d);
  desk_close(&d);
}

// The order of a thing is behind an arrow, with the names of what it would go into and come out of.
TEST(the_order_says_where_a_thing_goes) {
  desk d;
  if (!desk_open(&d, "order", LOOK_BENCH, LOOK_DARK, 1)) return;
  desk_select(&d, "Well");
  desk_do(&d, LOOK_DO_MENU);
  CHECK(desk_press(&d, "Menu/Order"));
  desk_frames(&d, 3);
  CHECK(desk_has(&d, "Move up") && desk_has(&d, "Move down") && desk_has(&d, "Take out of Level"));
  CHECK(desk_press(&d, "Put into Gate"));
  desk_frames(&d, 4);
  CHECK_STR(desk_parent(&d, "Well"), "Gate");
  CHECK(!desk_has(&d, "Menu"));
  desk_close(&d);
}

static void steps_menu(desk *d) {
  ses_select_none(d->ses);
  desk_do(d, LOOK_DO_MENU);
  CHECK(desk_press(d, "Menu/Size of a step"));
  desk_frames(d, 3);
}

// A size switches steps on. One that was typed has a line of its own among the usual ones, so that the check
// mark always stands somewhere.
TEST(the_size_of_a_step_is_chosen_in_the_menu) {
  static const char *const usual[] = {"0.1 m", "0.25 m", "0.5 m", "1 m", "2 m", "5 m"};
  desk d;
  if (!desk_open(&d, "steps", LOOK_CANVAS, LOOK_LIGHT, 1)) return;
  CHECK_NEAR(ses_view_snap(d.ses), 0, 0);
  steps_menu(&d);
  float above = 0;
  for (size_t i = 0; i < LOOK_COUNT(usual); i++) {
    spfx_rect r;
    if (!desk_find(&d, usual[i], &r)) test_fail(__FILE__, __LINE__, "%s isn't there", usual[i]);
    CHECK(r.y > above);
    above = r.y;
  }
  desk_picture(&d, "canvas-steps");
  CHECK(desk_press(&d, "0.5 m"));
  desk_frames(&d, 4);
  CHECK_NEAR(ses_view_snap(d.ses), 0.5, 1e-6);
  CHECK(!desk_has(&d, "Menu"));

  ses_view_set_snap(d.ses, 0.3f); // As if it was typed.
  spfx_ui_invalidate(d.look->ui, d.look->screen);
  steps_menu(&d);
  spfx_rect before, own, after;
  CHECK(desk_find(&d, "0.25 m", &before) && desk_find(&d, "0.3 m", &own) && desk_find(&d, "0.5 m", &after));
  CHECK(before.y < own.y && own.y < after.y);
  CHECK(desk_press(&d, "0.3 m"));
  desk_frames(&d, 4);
  CHECK_NEAR(ses_view_snap(d.ses), 0.3, 1e-6);

  ses_view_set_snap(d.ses, 12); // Larger than all of them: the last line.
  spfx_ui_invalidate(d.look->ui, d.look->screen);
  steps_menu(&d);
  CHECK(desk_find(&d, "5 m", &before) && desk_find(&d, "12 m", &own) && before.y < own.y);
  desk_close(&d);

  if (!desk_open(&d, "steps_play", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  desk_play(&d);
  CHECK(desk_press(&d, "view/more"));
  desk_frames(&d, 4);
  CHECK(desk_press(&d, "Menu/Size of a step"));
  desk_frames(&d, 3);
  CHECK(desk_press(&d, "0.5 m")); // The game is on, so it is dimmed.
  desk_frames(&d, 4);
  CHECK_NEAR(ses_view_snap(d.ses), 0, 0);
  desk_close(&d);
}
