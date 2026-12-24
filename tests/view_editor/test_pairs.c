// With depth, pictures in layers and models are seen each in their own way, and what stands near the camera
// grows faster than what is far from it. So several things that are chosen together need more care than one.
#include "view_editor/rules.h"
#include "view_editor/switch.h"
#include "view_editor/things.h"

static void check_both(desk *d, const char *const pair[], int count, const char *when) {
  for (int i = 0; i < count; i++) check_whole(d, pair[i], when);
}

// One of them reaches to the camera when the view gets depth. It steps back for that, but no further than F.
TEST(depth_steps_back_no_further_than_f_for_two_models_at_different_depths) {
  static const char *const pair[] = {"Well", "Arch"};
  for (int z = 8; z <= 40; z += 4) {
    desk d;
    if (!open_with(&d, "depths", false, "Well")) return;
    put_thing(&d, "Well", -6, 0, 0);
    put_thing(&d, "Arch", -2, 0, (float)z);
    choose_both(&d, pair, 2);
    press(&d, LOOK_DO_FRAME);
    check_both(&d, pair, 2, "F");
    press(&d, LOOK_DO_MODE);
    check_both(&d, pair, 2, "D");
    const float turned = ses_view_pose(d.ses).distance;
    press(&d, LOOK_DO_FRAME);
    if (turned > 1.5f * ses_view_pose(d.ses).distance)
      test_fail(__FILE__, __LINE__, "z %d: D stands %.1f m away, F %.1f m", z, (double)turned,
                (double)ses_view_pose(d.ses).distance);
    desk_close(&d);
  }
}

TEST(a_group_of_a_picture_and_a_model_that_has_room_is_shown_whole) {
  static const float yaws[] = {-10, 10, 20, 20};
  static const float distances[] = {8, 7, 7, 6.25f};
  for (int i = 0; i < 4; i++) {
    desk d;
    if (!open_with(&d, "margin", true, "Fox")) return;
    CHECK(ses_move_item(d.ses, desk_item(&d, "Old tree"), desk_item(&d, "Gate"), (ses_item){0}));
    ses_pose pose = ses_view_pose(d.ses);
    pose.yaw = yaws[i];
    pose.distance = distances[i];
    pose.focus.x = -30;
    ses_view_set_pose(d.ses, pose);
    desk_frames(&d, 4);
    choose_in_list(&d, "Gate");
    static const char *const both[] = {"Old tree", "Bars"};
    check_both(&d, both, 2, "chosen in the list");
    desk_close(&d);
  }
}

TEST(depth_keeps_a_model_and_a_picture_in_view_in_a_narrow_workbench) {
  static const char *const groups[][3] = {
      {"Well", "Signpost"}, {"Fox", "Well"}, {"Fox", "Well", "High coin"}};
  for (int i = 0; i < 3; i++) {
    desk d;
    if (!desk_open_sized(&d, "narrow-pair", LOOK_BENCH, 800, 700)) return;
    const int count = groups[i][2] ? 3 : 2;
    choose_both(&d, groups[i], count);
    for (int k = 0; k < count; k++) CHECK(free_share(&d, groups[i][k]) > 0.99f);
    press(&d, LOOK_DO_MODE);
    check_both(&d, groups[i], count, "D");
    desk_close(&d);
  }
}

TEST(three_things_stay_in_view_from_canvas_to_a_narrow_workbench_with_depth) {
  static const char *const three[] = {"Fox", "Well", "High coin"};
  desk d;
  if (!desk_open_sized(&d, "narrow-three", LOOK_CANVAS, 800, 700)) return;
  choose_both(&d, three, 3);
  press(&d, LOOK_DO_MODE);
  press(&d, LOOK_DO_FRAME);
  check_both(&d, three, 3, "F");
  switch_to(&d, LOOK_BENCH);
  check_both(&d, three, 3, "in the Workbench");
  desk_close(&d);
}

// The outline takes a side of the window, and the card another. What needs more room than that gets it.
TEST(f_shows_a_picture_and_a_model_beside_the_open_outline) {
  static const char *const three[] = {"Fox", "Well", "High coin"};
  static const int sizes[][2] = {{900, 700}, {1000, 700}, {1100, 720}};
  for (int i = 0; i < 6; i++) {
    desk d;
    if (!desk_open_sized(&d, "outline-pair", LOOK_CANVAS, sizes[i / 2][0], sizes[i / 2][1])) return;
    choose_both(&d, three, 2 + i % 2);
    press(&d, LOOK_DO_LIST);
    press(&d, LOOK_DO_MODE);
    press(&d, LOOK_DO_FRAME);
    check_both(&d, three, 2 + i % 2, "F beside the outline");
    desk_close(&d);
  }
}

TEST(f_loses_nothing_that_depth_showed_whole) {
  static const char *const pairs[][2] = {{"Fox", "Well"}, {"Well", "Signpost"}};
  static const int widths[] = {800, 900};
  for (int i = 0; i < 4; i++) {
    desk d;
    if (!desk_open_sized(&d, "bench-pair", LOOK_BENCH, widths[i / 2], 700)) return;
    choose_both(&d, pairs[i % 2], 2);
    press(&d, LOOK_DO_MODE);
    check_both(&d, pairs[i % 2], 2, "D");
    press(&d, LOOK_DO_FRAME);
    check_both(&d, pairs[i % 2], 2, "D, then F");
    desk_close(&d);
  }
}
