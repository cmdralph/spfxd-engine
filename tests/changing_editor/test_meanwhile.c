// What a click means when something changed since the pointer last moved, and what ends when its reason goes.
#include "editor/support.h"

#include "session/internal.h"

#include <SDL3/SDL.h>
#include <spfx/input.h>

static spfx_vec2 at_fox(desk *d) {
  return desk_place(d, -6, 0.8f);
}

static spfx_vec3 place_of(desk *d, const char *name) {
  return spfx_transform_get(ses_world(d->ses), desk_item(d, name).entity)->position;
}

static bool same(spfx_vec3 a, spfx_vec3 b) {
  return spfx_vec3_length(spfx_vec3_sub(a, b)) < 0.001f;
}

TEST(a_right_click_is_about_what_is_under_it_now) {
  desk d;
  if (!desk_open(&d, "now", LOOK_CANVAS, LOOK_DARK, 1)) return;
  spfx_vec2 fox = at_fox(&d);
  desk_move(&d, fox.x, fox.y);
  desk_frames(&d, 2);
  desk_wheel(&d, 0, 0.5f); // Two fingers move the view, and the pointer rests.
  desk_wheel(&d, 0, 9.5f);
  desk_settle(&d);
  spfx_vec2 now = at_fox(&d);
  CHECK(fabsf(now.y - fox.y) > 60); // Else there is nothing to see here.
  desk_right_click_here(&d);
  CHECK(desk_has(&d, "Menu/Add something…"));
  CHECK(!desk_has(&d, "Menu/Rename"));
  CHECK_INT(ses_selection(d.ses, NULL, 0), 0);
  desk_close(&d);
}

TEST(a_press_in_the_scene_takes_a_typed_name_and_still_drags) {
  desk d;
  if (!desk_open(&d, "take_name", LOOK_CANVAS, LOOK_DARK, 1)) return;
  desk_select(&d, "Well");
  desk_do(&d, LOOK_DO_RENAME);
  desk_type(&d, "Fountain");
  spfx_vec3 before = place_of(&d, "Fox");
  spfx_vec2 fox = at_fox(&d);
  desk_move(&d, fox.x, fox.y);
  desk_down(&d);
  desk_frames(&d, 2); // The screen is built again before the hand moves on.
  for (int i = 1; i <= 6; i++) desk_move(&d, fox.x + 15 * (float)i, fox.y);
  desk_up(&d);
  desk_frames(&d, 3);
  CHECK_STR(desk_row(&d, "Fountain").name, "Fountain");
  CHECK_STR(desk_chosen(&d), "Fox");
  CHECK(!same(place_of(&d, "Fox"), before));
  desk_close(&d);
}

TEST(a_press_in_the_scene_takes_a_typed_number_and_still_drags) {
  desk d;
  if (!desk_open(&d, "take_number", LOOK_CANVAS, LOOK_DARK, 1)) return;
  desk_choose_fox(&d);
  CHECK(desk_press(&d, desk_jump(LOOK_CANVAS)));
  desk_type(&d, "7");
  spfx_vec3 before = place_of(&d, "Fox");
  spfx_vec2 fox = at_fox(&d);
  desk_move(&d, fox.x, fox.y);
  desk_down(&d);
  desk_frames(&d, 2);
  for (int i = 1; i <= 6; i++) desk_move(&d, fox.x + 15 * (float)i, fox.y);
  desk_up(&d);
  desk_frames(&d, 3);
  CHECK_NEAR(desk_number(&d, JUMP), 7, 0.001);
  CHECK(!same(place_of(&d, "Fox"), before));
  CHECK_STR(ses_undo_label(d.ses), "Move Fox");
  CHECK(ses_undo(d.ses));
  CHECK(same(place_of(&d, "Fox"), before));
  CHECK(ses_undo(d.ses));
  CHECK(ses_undo_label(d.ses) == NULL); // Two things were done, so there were two steps.
  desk_close(&d);
}

static void hand(desk *d, spfx_event_kind kind, float x, float y) {
  float k = spfx_get_window(d->app).scale;
  app_input_take(d->app,
                 &(app_event){.event = {.kind = kind, .button = SPFX_BUTTON_LEFT, .position = {x * k, y * k}},
                              .clicks = 1});
}

// The press and the first move can both come before the screen is built again.
TEST(a_quick_hand_drags_as_far_after_typing_as_without) {
  for (look_way way = 0; way < LOOK_WAYS; way++) {
    spfx_vec3 ends[2];
    for (int typed = 0; typed < 2; typed++) {
      desk d;
      if (!desk_open(&d, "quick", way, LOOK_DARK, 1)) return;
      desk_choose_fox(&d);
      if (typed) {
        CHECK(desk_press(&d, desk_jump(way)));
        desk_type(&d, "7");
      }
      spfx_vec2 fox = at_fox(&d);
      hand(&d, SPFX_EVENT_POINTER_MOVE, fox.x, fox.y);
      hand(&d, SPFX_EVENT_BUTTON_DOWN, fox.x, fox.y);
      hand(&d, SPFX_EVENT_POINTER_MOVE, fox.x + 15, fox.y);
      desk_frames(&d, 1);
      for (int i = 2; i <= 6; i++) {
        hand(&d, SPFX_EVENT_POINTER_MOVE, fox.x + 15 * (float)i, fox.y);
        desk_frames(&d, 1);
      }
      hand(&d, SPFX_EVENT_BUTTON_UP, fox.x + 90, fox.y);
      desk_frames(&d, 3);
      ends[typed] = place_of(&d, "Fox");
      if (typed) CHECK_NEAR(desk_number(&d, JUMP), 7, 0.001);
      desk_close(&d);
    }
    CHECK(ends[0].x > -5.5f);
    CHECK_NEAR(ends[1].x, ends[0].x, 0.001);
  }
}

TEST(a_number_typed_for_one_thing_stays_with_it) {
  static const char *const field[] = {"Position/value/Position X", "Position/now/Position X", "Position X"};
  static const char *const way_back[] = {"Position/was/Discard", "Position/other/back", "Position/Discard"};
  for (int round = 0; round < 2 * LOOK_WAYS; round++) {
    look_way way = (look_way)(round / 2);
    bool click = round % 2;
    desk d;
    if (!desk_open(&d, "stays", way, LOOK_DARK, 1)) return;
    // The fox has a tried value of the same name.
    desk_choose_fox(&d);
    desk_play(&d);
    desk_do(&d, LOOK_DO_PAUSE);
    desk_type_number(&d, field[way], "-5");
    desk_stop(&d);
    desk_frames(&d, 4);
    CHECK(desk_has(&d, way_back[way]));
    float before = place_of(&d, "Fox").x;

    desk_select(&d, "Well");
    CHECK(desk_press(&d, field[way]));
    desk_type(&d, "3");
    if (click)
      desk_choose_fox(&d);
    else
      desk_select(&d, "Fox"); // As "Next problem" does, without the pointer.
    desk_frames(&d, 4);
    CHECK_NEAR(place_of(&d, "Well").x, 3, 1e-5);
    CHECK_NEAR(place_of(&d, "Fox").x, before, 1e-5);
    CHECK_STR(ses_undo_label(d.ses), "Change Position");
    CHECK(desk_has(&d, way_back[way])); // Nobody is typing in it, so its line is there.
    CHECK(ses_undo(d.ses));
    CHECK(ses_undo_label(d.ses) == NULL);
    desk_close(&d);
  }
}

// Nothing was changed before, so there is no finished step yet.
TEST(the_first_change_of_all_can_be_taken_back_in_the_middle_of_it) {
  desk d;
  if (!desk_open(&d, "first", LOOK_CANVAS, LOOK_DARK, 1)) return;
  desk_choose_fox(&d);
  double saved = desk_number(&d, "transform.position");
  CHECK(!ses_can_undo(d.ses));
  desk_move(&d, desk_place(&d, -6, 0.8f).x, desk_place(&d, -6, 0.8f).y);
  desk_down(&d);
  for (int i = 1; i <= 10; i++) desk_move(&d, d.pointer.x + 8, d.pointer.y);
  CHECK(fabs(desk_number(&d, "transform.position") - saved) > 0.1);
  CHECK(ses_can_undo(d.ses));
  desk_key(&d, SPFX_UI_MOD_PRIMARY, 'z');
  CHECK_NEAR(desk_number(&d, "transform.position"), saved, 1e-9);
  desk_up(&d);
  desk_frames(&d, 4);
  CHECK_NEAR(desk_number(&d, "transform.position"), saved, 1e-9);
  CHECK(!ses_can_undo(d.ses));
  CHECK(!ses_unsaved(d.ses));
  desk_close(&d);
}

TEST(a_drag_is_given_up_when_the_window_loses_the_keyboard) {
  desk d;
  if (!desk_open(&d, "lost", LOOK_CANVAS, LOOK_DARK, 1)) return;
  spfx_vec3 before = place_of(&d, "Fox");
  spfx_vec2 fox = at_fox(&d);
  desk_move(&d, fox.x, fox.y);
  desk_down(&d);
  for (int i = 1; i <= 6; i++) desk_move(&d, fox.x + 15 * (float)i, fox.y);
  desk_frames(&d, 2);
  spfx_input_send(d.app, &(spfx_event){.kind = SPFX_EVENT_FOCUS_LOST});
  desk_frames(&d, 3);
  CHECK(same(place_of(&d, "Fox"), before));
  CHECK(ses_undo_label(d.ses) == NULL);
  desk_close(&d);
}

// The left button is still down, so the hand holds the Fox until that one is let go.
TEST(another_button_in_the_middle_of_a_drag_does_not_let_go) {
  desk d;
  if (!desk_open(&d, "other_button", LOOK_BENCH, LOOK_DARK, 1)) return;
  const spfx_vec3 before = place_of(&d, "Fox");
  const spfx_vec2 fox = at_fox(&d);
  desk_move(&d, fox.x, fox.y);
  desk_down(&d);
  for (int i = 1; i <= 4; i++) desk_move(&d, fox.x + (float)i * 10, fox.y);
  desk_frames(&d, 2);
  desk_right_click_here(&d);
  CHECK(!desk_has(&d, "Menu/Rename"));
  CHECK(d.look->scene_held);
  desk_move(&d, fox.x + 80, fox.y);
  desk_frames(&d, 2);
  const spfx_vec3 held = place_of(&d, "Fox");
  CHECK(held.x > before.x + 0.1f);
  desk_up(&d);
  desk_frames(&d, 4);
  desk_move(&d, fox.x + 220, fox.y);
  desk_frames(&d, 4);
  CHECK(same(place_of(&d, "Fox"), held));
  CHECK(!d.look->scene_held);
  desk_do(&d, LOOK_DO_UNDO); // All of it was one step.
  desk_frames(&d, 4);
  CHECK(same(place_of(&d, "Fox"), before));
  desk_close(&d);
}

TEST(a_name_of_spaces_changes_nothing) {
  desk d;
  if (!desk_open(&d, "spaces", LOOK_CANVAS, LOOK_DARK, 1)) return;
  desk_select(&d, "Well");
  desk_do(&d, LOOK_DO_RENAME);
  desk_type(&d, "  ");
  desk_key(&d, 0, SPFX_UI_KEY_ENTER);
  desk_frames(&d, 3);
  CHECK_STR(desk_chosen(&d), "Well");
  CHECK(!desk_has(&d, "scene/notice"));
  CHECK(ses_undo_label(d.ses) == NULL);
  desk_close(&d);
}

TEST(a_thing_and_what_holds_it_are_switched_on_without_a_warning) {
  desk d;
  if (!desk_open(&d, "both_on", LOOK_CANVAS, LOOK_DARK, 1)) return;
  ses_item both[] = {desk_item(&d, "Coins"), desk_item(&d, "Path coin")};
  CHECK(ses_set_active(d.ses, both, 2, false));
  ses_select_item(d.ses, both[0], SES_SELECT_ONLY);
  ses_select_item(d.ses, both[1], SES_SELECT_ADD);
  spfx_ui_invalidate(d.look->ui, d.look->screen);
  desk_frames(&d, 3);
  desk_do(&d, LOOK_DO_SWITCH);
  desk_frames(&d, 3);
  CHECK(!desk_row(&d, "Coins").off && !desk_row(&d, "Path coin").off);
  CHECK(!desk_has(&d, "scene/notice"));
  desk_close(&d);
}

TEST(what_waits_for_its_place_ends_with_the_thing_it_was_for) {
  desk d;
  if (!desk_open(&d, "waits", LOOK_CANVAS, LOOK_DARK, 1)) return;
  desk_select(&d, "Coins");
  ses_new stone[32];
  size_t count = ses_creatable(d.ses, stone, 32), i = 0;
  while (i < count && i < 32 && strcmp(stone[i].name, "sprite") != 0) i++;
  CHECK(i < count);
  d.look->add_to = desk_item(&d, "Coins");
  look_place_start(d.look, &stone[i], false);
  desk_frames(&d, 2);
  CHECK_STR(d.look->placing.name, "sprite");
  desk_do(&d, LOOK_DO_DELETE);
  desk_frames(&d, 3);
  CHECK_STR(d.look->placing.name, "");
  desk_close(&d);
}

TEST(a_typed_number_belongs_to_what_was_chosen_then) {
  desk d;
  if (!desk_open(&d, "whose_number", LOOK_CANVAS, LOOK_DARK, 1)) return;
  desk_select(&d, "Well");
  spfx_vec3 fox = place_of(&d, "Fox"), well = place_of(&d, "Well");
  CHECK(desk_press(&d, "Position X"));
  desk_type(&d, "3");
  spfx_vec2 p = at_fox(&d);
  desk_click(&d, p.x, p.y);
  desk_frames(&d, 4);
  CHECK_STR(desk_chosen(&d), "Fox");
  CHECK_NEAR(place_of(&d, "Well").x, 3, 0.001);
  CHECK_NEAR(place_of(&d, "Well").y, well.y, 0.001);
  CHECK(same(place_of(&d, "Fox"), fox));
  desk_close(&d);
}

// The sample with a second scene, which holds only a lamp.
static bool open_with_cave(desk *d, const char *name) {
  if (!desk_open(d, name, LOOK_CANVAS, LOOK_DARK, 1)) return false;
  static const char text[] =
      "spfx = \"scene 1\"\nid = \"5d0s5p8q3t1b\"\n\n[entity.1a2s3d4f5g6h]\nname = \"Lamp\"\n";
  char file[1000];
  snprintf(file, sizeof(file), "%s/scenes/cave.scene.toml", d->root);
  CHECK(SDL_SaveFile(file, text, sizeof(text) - 1));
  return desk_open_again(d);
}

static size_t problem_of(desk *d, const char *thing) {
  ses_problem all[32];
  size_t count = SDL_min(ses_problems(d->ses, all, 32), 32);
  for (size_t i = 0; i < count; i++)
    if (all[i].goes && strstr(all[i].what, thing)) return i;
  test_fail(__FILE__, __LINE__, "there is no problem about %s that can be gone to", thing);
  return 0;
}

static void begin_placing(desk *d) {
  ses_new all[32];
  CHECK(ses_creatable(d->ses, all, 32) > 0);
  d->look->add_to = (ses_item){0};
  look_place_start(d->look, &all[0], false);
  desk_frames(d, 2);
  CHECK(d->look->placing.name[0]);
}

TEST(another_scene_ends_what_waits_for_its_place) {
  desk d;
  if (!open_with_cave(&d, "leads")) return;
  size_t things = desk_things(&d);
  begin_placing(&d);
  d.look->wanted_scene = spfx_id_parse("5d0s5p8q3t1b");
  look_ask(d.look, LOOK_DO_OPEN_SCENE, 0);
  desk_settle(&d);
  CHECK_STR(ses_scene_name(d.ses), "cave");
  CHECK_INT(desk_things(&d), 1);
  CHECK_STR(d.look->placing.name, "");

  begin_placing(&d); // The signpost of the sample has a mistake, on purpose.
  look_ask(d.look, LOOK_DO_GO, problem_of(&d, "Signpost"));
  desk_settle(&d);
  CHECK_STR(ses_scene_name(d.ses), "dusk");
  CHECK_STR(desk_chosen(&d), "Signpost");
  CHECK_INT(desk_things(&d), things);
  CHECK_STR(d.look->placing.name, "");
  CHECK(!ses_unsaved(d.ses));
  desk_close(&d);
}
