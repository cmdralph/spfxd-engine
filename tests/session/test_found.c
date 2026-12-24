// The selection remembers where its things were found. They have to be right again after everything that
// gives them another place, in the edited scene as well as in a running game.
#include "support.h"

static void check_found(rig *r, const char *when, size_t wanted) {
  ses_item items[4] = {0};
  size_t count = ses_selection(r->ses, items, 4);
  if (count != wanted)
    test_fail(__FILE__, __LINE__, "%s: %zu things are chosen instead of %zu", when, count, wanted);
  const spfx_world *world = ses_world(r->ses);
  for (size_t i = 0; i < count && i < 4; i++) {
    spfx_id stable = spfx_id_derive(ses_scene(r->ses), items[i].id);
    if (!spfx_alive(world, items[i].entity) || spfx_stable_id(world, items[i].entity).value != stable.value)
      test_fail(__FILE__, __LINE__, "%s: \"%s\" is another thing", when, name_of(r, items[i]));
    if (!ses_selected(r->ses, items[i]))
      test_fail(__FILE__, __LINE__, "%s: \"%s\" says it isn't chosen", when, name_of(r, items[i]));
  }
}

TEST(what_is_chosen_is_found_after_undo_and_redo) {
  rig r;
  rig_start(&r, "found-undo");
  select_only(&r, FOX);
  select_also(&r, OAK);
  check_found(&r, "chosen", 2);
  CHECK(ses_delete_selection(r.ses));
  rig_frames(&r, 2);
  check_found(&r, "deleted", 0);
  CHECK(ses_undo(r.ses)); // They are other entities now, perhaps where the old ones were.
  rig_frames(&r, 2);
  check_found(&r, "undone", 2);
  CHECK(ses_redo(r.ses));
  CHECK(ses_undo(r.ses));
  check_found(&r, "undone again, before the next update", 2);
  rig_end(&r);
}

TEST(what_is_chosen_is_found_in_every_game_and_after_it) {
  rig r;
  rig_start(&r, "found-game");
  rig_play(&r);
  select_only(&r, OAK);
  select_also(&r, FOX);
  for (int i = 0; i < 3; i++) { // Each game has a world of its own, perhaps where the last one was.
    check_found(&r, "before", 2);
    CHECK(ses_play_start(r.ses));
    rig_playing(&r);
    check_found(&r, "in the game", 2);
    ses_play_stop(r.ses);
    rig_frames(&r, 2);
    check_found(&r, "after it", 2);
  }
  rig_end(&r);
}

// The second scene has a thing with the same ID, which is another one.
TEST(what_is_chosen_is_found_in_the_scene_that_is_open) {
  rig r;
  rig_start(&r, "found-scene");
  for (int i = 0; i < 2; i++) {
    select_only(&r, FOX);
    check_found(&r, "in the first scene", 1);
    CHECK_STR(only_selected(&r), "Fox");
    CHECK(ses_open_scene(r.ses, id_of(SECOND)));
    check_found(&r, "in the second scene", 0);
    select_only(&r, FOX);
    check_found(&r, "chosen in the second scene", 1);
    CHECK_STR(only_selected(&r), "Knight");
    CHECK(ses_open_scene(r.ses, id_of(SCENE)));
  }
  rig_end(&r);
}

// Whoever chooses what is chosen already wants to see it, so that has to be told apart from doing nothing.
TEST(every_choice_is_counted_also_of_the_same_thing) {
  rig r;
  rig_start(&r, "found-times");
  select_only(&r, FOX);
  const uint32_t first = ses_selected_times(r.ses);
  rig_frames(&r, 2);
  CHECK_INT(ses_selected_times(r.ses), first);
  select_only(&r, FOX);
  const uint32_t again = ses_selected_times(r.ses);
  CHECK(again != first);
  ses_select_none(r.ses);
  CHECK(ses_selected_times(r.ses) != again);
  rig_end(&r);
}

// A box is one choice, however far it is drawn, and none if somebody thinks better of it.
TEST(a_box_is_counted_once_when_it_is_let_go) {
  rig r;
  rig_start(&r, "found-box");
  rig_frames(&r, 2);
  const uint32_t first = ses_selected_times(r.ses);
  press(&r, 2, 2);
  for (int i = 1; i <= 8; i++) move(&r, (float)i * 99, (float)i * 74);
  CHECK(ses_view_box(r.ses, NULL));
  CHECK(ses_selection(r.ses, NULL, 0) > 0);
  CHECK_INT(ses_selected_times(r.ses), first);
  CHECK(ses_view_cancel(r.ses));
  CHECK_INT(ses_selection(r.ses, NULL, 0), 0);
  CHECK_INT(ses_selected_times(r.ses), first);
  drag(&r, 2, 2, 798, 598);
  CHECK(ses_selection(r.ses, NULL, 0) > 0);
  CHECK_INT(ses_selected_times(r.ses), first + 1);
  drag(&r, 2, 2, 12, 12); // Around nothing, which chooses nothing.
  CHECK_INT(ses_selection(r.ses, NULL, 0), 0);
  CHECK_INT(ses_selected_times(r.ses), first + 2);
  ses_pointer p = {.position = {2, 2}, .button = SPFX_BUTTON_LEFT, .shift = true}; // It adds nothing.
  ses_view_press(r.ses, &p);
  p.position = (spfx_vec2){12, 12};
  ses_view_move(r.ses, &p);
  ses_view_release(r.ses, &p);
  CHECK_INT(ses_selected_times(r.ses), first + 2);
  p.position = (spfx_vec2){2, 2};
  ses_view_press(r.ses, &p);
  p.position = (spfx_vec2){798, 598};
  ses_view_move(r.ses, &p);
  ses_view_release(r.ses, &p);
  CHECK(ses_selection(r.ses, NULL, 0) > 0);
  CHECK_INT(ses_selected_times(r.ses), first + 3);
  rig_end(&r);
}

typedef enum ender { BY_A_GAME, BY_DEPTH, BY_UNDO, ENDERS } ender;

static void end_by(rig *r, ender what) {
  if (what == BY_A_GAME) CHECK(ses_play_start(r->ses));
  if (what == BY_DEPTH) ses_view_set_mode(r->ses, SES_VIEW_3D);
  if (what == BY_UNDO) ses_undo(r->ses);
}

// Something else begins while it is drawn. What it had caught stays chosen, so somebody has chosen it.
TEST(a_box_counts_also_if_something_else_ends_it) {
  for (int i = 0; i < 2 * ENDERS; i++) {
    rig r;
    rig_start(&r, "found-box-ended");
    rig_play(&r);
    rig_frames(&r, 2);
    const uint32_t first = ses_selected_times(r.ses);
    ses_view_feel(r.ses)->box_live = i < ENDERS; // Else nothing is caught before the end.
    press(&r, 2, 2);
    for (int k = 1; k <= 8; k++) move(&r, (float)k * 99, (float)k * 74);
    CHECK(ses_view_box(r.ses, NULL));
    end_by(&r, (ender)(i % ENDERS));
    CHECK(!ses_view_box(r.ses, NULL));
    CHECK(ses_selection(r.ses, NULL, 0) > 0);
    CHECK_INT(ses_selected_times(r.ses), first + 1);
    ses_pointer p = {.position = {798, 598}, .button = SPFX_BUTTON_LEFT}; // The hand lets go later.
    ses_view_release(r.ses, &p);
    CHECK_INT(ses_selected_times(r.ses), first + 1);
    rig_end(&r);
  }
}

// It was only pressed so far, so what was chosen stays that.
TEST(a_press_that_something_else_ends_chooses_nothing) {
  for (int i = 0; i < ENDERS; i++) {
    rig r;
    rig_start(&r, "found-press-ended");
    rig_play(&r);
    rig_frames(&r, 2);
    select_only(&r, FOX);
    const uint32_t first = ses_selected_times(r.ses);
    press(&r, 2, 2);
    end_by(&r, (ender)i);
    CHECK_INT(ses_selected_times(r.ses), first);
    CHECK_INT(ses_selection(r.ses, NULL, 0), 1);
    rig_end(&r);
  }
}
