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
