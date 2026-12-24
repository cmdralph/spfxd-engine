// What random walks through the editor found (test_wander.c), each by itself: a window that gets smaller, a
// choice under a sheet, and something behind the camera.
#include "view_editor/rules.h"
#include "view_editor/switch.h"
#include "view_editor/things.h"

static void choose_two(desk *d, const char *one, const char *other) { // As the outline adds to the choice.
  ses_select_item(d->ses, desk_item(d, one), SES_SELECT_ONLY);
  ses_select_item(d->ses, desk_item(d, other), SES_SELECT_ADD);
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_frames(d, 20);
}

// As somebody drags the view until the middle of a thing is there.
static void bring_middle(desk *d, const char *name, float x, float y) {
  const ses_item item = desk_item(d, name);
  for (int i = 0; i < 4; i++) {
    const spfx_vec2 is = centre_of(see(d, &item));
    const ses_pose pose = ses_view_pose(d->ses);
    ses_view_set_pose(d->ses, ses_view_shifted(d->ses, &item, pose, (spfx_vec2){x - is.x, y - is.y}));
  }
  desk_frames(d, 4);
}

// The sheet comes with the smaller window, and what is chosen has to stand above it there.
TEST(what_is_chosen_out_of_view_comes_into_a_window_that_gets_smaller) {
  for (int deep = 0; deep < 2; deep++) {
    desk d;
    if (!open_with(&d, "smaller", deep != 0, "Fox")) return;
    choose_two(&d, "Gate", "Path coin");
    CHECK(measured(see(&d, NULL)) < 0.9f);
    desk_resize(&d, 800, 700);
    desk_frames(&d, 60);
    CHECK(d.look->sides.sheet);
    const sight s = see(&d, NULL);
    if (against_free(s) > 1 ? measured(s) < 1 : !contained(s, 1)) // The distance stays.
      test_fail(__FILE__, __LINE__, "%s: %.0f, %.0f, %.0f x %.0f in %.0f, %.0f, %.0f x %.0f",
                deep ? "3D" : "2D", (double)s.bounds.x, (double)s.bounds.y, (double)s.bounds.w,
                (double)s.bounds.h, (double)s.free.x, (double)s.free.y, (double)s.free.w, (double)s.free.h);
    desk_close(&d);
  }
}

// The list moves the view, and in the same frame the sheet gets higher, so that the view moves on for that.
TEST(the_way_back_ends_when_the_list_moves_the_view_in_a_narrow_window) {
  for (int deep = 0; deep < 2; deep++) {
    desk d;
    if (!open_with(&d, "narrow", deep != 0, "Fox")) return;
    desk_resize(&d, 800, 700);
    choose_two(&d, "Fox", "Well");
    const ses_item tree = desk_item(&d, "Old tree");
    bring_middle(&d, "Old tree", 900, 400);
    press(&d, LOOK_DO_MODE);
    CHECK(measured(see(&d, &tree)) < 0.9f);
    choose_in_list(&d, "Old tree");
    CHECK(contained(see(&d, &tree), 1));
    ses_select_none(d.ses); // Else D would keep it in view for that alone.
    desk_frames(&d, 20);
    press(&d, LOOK_DO_MODE);
    CHECK(measured(see(&d, &tree)) >= 1);
    desk_close(&d);
  }
}

// It looks long there, where it stands beside the camera, and is not.
TEST(with_depth_a_model_chosen_during_a_game_is_shown_in_the_next_arrangement) {
  static const char *const models[] = {"Gate", "Arch"};
  for (int i = 0; i < 4; i++) {
    desk d;
    if (!open_with(&d, "during-deep", true, "Fox")) return;
    desk_play(&d);
    choose_in_list(&d, models[i % 2]);
    desk_stop(&d);
    switch_to(&d, i / 2 ? LOOK_PAGES : LOOK_BENCH);
    check_in_view(&d, 0.95f, "changed after the stop");
    desk_close(&d);
  }
}

// A thing that is taken out of a group or put into another stays where it is, to the last bits of its
// numbers.
TEST(another_group_is_no_movement) {
  static const char *const things[] = {"Well", "Arch", "Old tree", "Coins"};
  for (int i = 0; i < 4; i++) {
    desk d;
    if (!open_with(&d, "out", false, things[i])) return;
    ses_pose pose = ses_view_pose(d.ses);
    pose.center.x += 200;
    ses_view_set_pose(d.ses, pose);
    desk_frames(&d, 4);
    if (i < 2)
      press(&d, LOOK_DO_OUT);
    else if (i == 2)
      CHECK(ses_move_item(d.ses, desk_item(&d, "Old tree"), desk_item(&d, "Well"), (ses_item){0}));
    else // Within the group, to another place in the list.
      CHECK(ses_move_item(d.ses, desk_item(&d, "High coin"), desk_item(&d, "Coins"), (ses_item){0}));
    desk_frames(&d, 4);
    switch_to(&d, LOOK_BENCH);
    CHECK_NEAR(ses_view_pose(d.ses).center.x, pose.center.x, 0.01f);
    desk_close(&d);
  }
}

TEST(what_the_list_brings_into_a_lower_window_is_clear_of_the_bar) {
  desk d;
  if (!open_with(&d, "lower", false, "Fox")) return;
  try_jump(&d, 4); // Its bar comes once something else is chosen.
  desk_frames(&d, 40);
  bring_middle(&d, "Signpost", 700, 1000);
  d.look->wanted = desk_item(&d, "Signpost");
  look_ask(d.look, LOOK_DO_CHOOSE, 0);
  desk_resize(&d, 1440, 600); // Before the next frame.
  desk_frames(&d, 60);
  CHECK(desk_has(&d, "changes"));
  CHECK(contained(see(&d, NULL), 1));
  desk_close(&d);
}

// The Gate is behind the camera, so of the two only the Well is on the screen, and that has to be so
// altogether.
TEST(what_was_whole_comes_into_a_narrower_scene_beside_something_behind_the_camera) {
  desk d;
  if (!open_with(&d, "beside", true, "Well")) return;
  look_straight(&d);
  ses_view_frame(d.ses, look_close_pixels(d.look), true, 0);
  desk_frames(&d, 4);
  const ses_item well = desk_item(&d, "Well");
  const spfx_rect free = look_free_pixels(d.look);
  sight s = see(&d, &well);
  bring_middle(&d, "Well", free.x + free.w - s.bounds.w / 2 - 12, free.y + free.h / 2);
  choose_two(&d, "Well", "Gate");
  const ses_item gate = desk_item(&d, "Gate");
  CHECK(spfx_doc_set(d.ses->store, ses_at(d.ses, gate.id), "transform.position", "[12.0, 1.5, 30.0]"));
  desk_frames(&d, 4);
  CHECK(!see(&d, &gate).placed);
  CHECK(contained(see(&d, &well), 0));
  press(&d, LOOK_DO_PIN_CARD);
  s = see(&d, &well);
  CHECK(contained(s, 2));
  switch_to(&d, LOOK_PAGES);
  CHECK(contained(see(&d, &well), 2) || against_free(see(&d, &well)) > 1);
  desk_close(&d);
}

// A hair of it stands at the edge, which nobody notices.
TEST(a_trace_of_something_chosen_since_comes_into_view_in_the_next_arrangement) {
  for (int i = 0; i < 4; i++) {
    desk d;
    if (!open_with(&d, "trace", i & 1, "Signpost")) return;
    spfx_rect r = {0};
    CHECK(whole_rect(&d, &r));
    put_at_the_right(&d, -0.99f * r.w);
    desk_select(&d, "Fox");
    ses_pose pose = ses_view_pose(d.ses);
    pose.center.x += 0.001f; // Somebody moves the view.
    pose.focus.x += 0.0001f;
    ses_view_set_pose(d.ses, pose);
    desk_frames(&d, 4);
    desk_select(&d, "Signpost");
    desk_frames(&d, 4);
    CHECK(share_of(&d, "Signpost") > 0 && share_of(&d, "Signpost") < 0.02f);
    switch_to(&d, i / 2 ? LOOK_PAGES : LOOK_BENCH);
    check_in_view(&d, 0.99f, "chosen since");
    desk_close(&d);
  }
}

TEST(a_model_behind_the_camera_that_was_chosen_since_comes_into_view) {
  for (int i = 0; i < 2; i++) {
    desk d;
    if (!open_with(&d, "behind-since", true, "Fox")) return;
    put_thing(&d, "Well", -6, 0, 60);
    ses_pose pose = ses_view_pose(d.ses);
    pose.focus.x += 0.0001f;
    ses_view_set_pose(d.ses, pose);
    desk_frames(&d, 4);
    desk_select(&d, "Well");
    desk_frames(&d, 4);
    CHECK(see(&d, NULL).behind);
    switch_to(&d, i ? LOOK_PAGES : LOOK_BENCH);
    check_in_view(&d, 0.99f, "from behind the camera");
    desk_close(&d);
  }
}
