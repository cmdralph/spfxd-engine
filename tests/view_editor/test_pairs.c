// With depth, pictures in layers and models are seen each in their own way, and what stands near the camera
// grows faster than what is far from it. So several things that are chosen together need more care than one.
#include "view_editor/rules.h"
#include "view_editor/switch.h"
#include "view_editor/things.h"

#include <math.h>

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
    for (int i = 0; i < 2; i++) // Up to a hundredth that nobody misses, for which nothing jumps (rules.c).
      if (!whole(see_named(&d, pair[i]))) check_whole(&d, pair[i], "D");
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

static void turn_to(desk *d, float yaw, float pitch) {
  ses_pose pose = ses_view_pose(d->ses);
  pose.yaw = yaw;
  pose.pitch = pitch;
  ses_view_set_pose(d->ses, pose);
  desk_frames(d, 4);
}

// Leaning to the side they need more height than the scene has. They get that and the usual margin, and not
// all of F's distance.
TEST(scattered_things_step_back_no_further_than_they_need) {
  static const int sizes[][2] = {{1440, 600}, {1440, 640}, {800, 700}, {800, 760}};
  for (int i = 0; i < 4; i++) {
    desk d;
    if (!desk_open_sized(&d, "coins-lean", LOOK_PAGES, sizes[i][0], sizes[i][1])) return;
    press(&d, LOOK_DO_MODE);
    turn_to(&d, 50, -50);
    press(&d, LOOK_DO_MODE);
    choose_in_list(&d, "Well");
    press(&d, LOOK_DO_FRAME);
    choose_in_list(&d, "Coins"); // None of them was in view, so the view steps back until all are.
    CHECK(whole(see(&d, NULL)));
    press(&d, LOOK_DO_MODE);
    const sight deep = see(&d, NULL);
    CHECK(whole(deep));
    CHECK_NEAR(deep.free.h - deep.bounds.h, 2 * 48, 8);
    desk_close(&d);
  }
}

// Only the Well was in view, and the Gate far outside. Depth brings it behind the camera, where it is as
// much out of view as before.
TEST(what_was_out_of_view_may_be_behind_the_camera) {
  for (int way = 0; way < LOOK_WAYS; way++) {
    static const char *const both[] = {"Well", "Gate"};
    desk d;
    if (!desk_open_sized(&d, "gate-behind", (look_way)way, 1280, 720)) return;
    press(&d, LOOK_DO_MODE);
    turn_to(&d, 60, -10);
    press(&d, LOOK_DO_MODE);
    desk_select(&d, "Well");
    press(&d, LOOK_DO_FRAME);
    const spfx_rect was = on_screen(&d, "Well");
    choose_both(&d, both, 2);
    press(&d, LOOK_DO_MODE);
    const spfx_rect is = on_screen(&d, "Well");
    if (is.h < 0.5f * was.h)
      test_fail(__FILE__, __LINE__, "%s: the Well was %.0f high and is %.0f", desk_way_names[way],
                (double)was.h, (double)is.h);
    desk_close(&d);
  }
}

// The distance is measured to the middle of the view. If that lies far behind the things, F may stand at the
// same distance and show far more of them.
TEST(things_in_front_of_the_focus_are_shown_in_the_next_arrangement) {
  static const char *const both[] = {"Well", "Gate"};
  static const spfx_vec3 gates[] = {{12, 1.5f, 0}, {10, 5, -5}};
  for (int i = 0; i < 2; i++) {
    desk d;
    if (!desk_open_sized(&d, "front", LOOK_CANVAS, 1440, 900)) return;
    put_thing(&d, "Gate", gates[i].x, gates[i].y, gates[i].z);
    press(&d, LOOK_DO_MODE);
    ses_pose pose = ses_view_pose(d.ses); // At 30 and -25 degrees.
    pose.focus = (spfx_vec3){-9.5f, -14.6f, 0};
    pose.distance = 29.3f;
    ses_view_set_pose(d.ses, pose);
    desk_frames(&d, 4);
    choose_both(&d, both, 2);
    CHECK(measured(see(&d, NULL)) < 0.02f);
    switch_to(&d, LOOK_BENCH);
    const sight s = see(&d, NULL);
    if (measured(s) < 1)
      test_fail(__FILE__, __LINE__, "%d: %.0f %% of enough of them is in view", i,
                (double)(100 * measured(s)));
    desk_close(&d);
  }
}

static void check_clear_card(desk *d, const char *const names[], int count, const char *when) {
  spfx_rect card = {0};
  if (!desk_find(d, "card", &card)) return test_fail(__FILE__, __LINE__, "%s: there is no card", when);
  for (int i = 0; i < count; i++) {
    const spfx_rect r = on_screen(d, names[i]);
    if (card.x < r.x + r.w && r.x < card.x + card.w && card.y < r.y + r.h && r.y < card.y + card.h)
      test_fail(__FILE__, __LINE__, "%s: the card lies over the %s", when, names[i]);
  }
}

// Things that lie beside each other in one depth may lie elsewhere in the other, just where the card is.
TEST(the_card_goes_to_a_free_corner_when_depth_moves_things_under_it) {
  static const char *const three[] = {"Fox", "Well", "High coin"};
  static const int sizes[][2] = {{1440, 900}, {1000, 700}};
  for (int i = 0; i < 2; i++) {
    desk d;
    if (!desk_open_sized(&d, "card-turn", i ? LOOK_PAGES : LOOK_CANVAS, sizes[i][0], sizes[i][1])) return;
    const int count = i ? 2 : 3;
    choose_both(&d, three, count);
    press(&d, LOOK_DO_FRAME);
    switch_to(&d, LOOK_CANVAS);
    press(&d, LOOK_DO_MODE);
    check_clear_card(&d, three, count, "with depth");
    press(&d, LOOK_DO_MODE);
    check_clear_card(&d, three, count, "flat again");
    desk_close(&d);
  }
}

// Depth leaves a few pixels of the Low ledge outside, which nobody sees. It is whole, and stays so.
TEST(what_misses_a_few_pixels_is_whole_in_the_next_arrangement) {
  static const char *const pairs[][2] = {{"Low ledge", "High ledge"}, {"Low ledge", "Signpost"}};
  static const int sizes[][2] = {{1920, 1080}, {2200, 1200}, {1600, 1000}};
  for (int i = 0; i < 6; i++) {
    desk d;
    if (!desk_open_sized(&d, "ledges", LOOK_CANVAS, sizes[i / 2][0], sizes[i / 2][1])) return;
    choose_both(&d, pairs[i % 2], 2);
    press(&d, LOOK_DO_FRAME);
    press(&d, LOOK_DO_MODE);
    check_both(&d, pairs[i % 2], 2, "D");
    switch_to(&d, LOOK_BENCH);
    check_both(&d, pairs[i % 2], 2, "in the Workbench");
    desk_close(&d);
  }
}

// The same of one thing that depth makes as large as the window.
TEST(what_fills_the_window_but_for_a_pixel_stays_whole_in_the_workbench) {
  static const int sizes[][2] = {{900, 650}, {990, 800}, {990, 750}, {900, 640}};
  for (int i = 0; i < 4; i++) {
    desk d;
    if (!desk_open_sized(&d, "a-pixel", LOOK_CANVAS, sizes[i][0], sizes[i][1])) return;
    choose_in_list(&d, "Well");
    press(&d, LOOK_DO_FRAME);
    press(&d, LOOK_DO_MODE);
    check_whole(&d, "Well", "D");
    switch_to(&d, LOOK_BENCH);
    check_whole(&d, "Well", "in the Workbench");
    desk_close(&d);
  }
}

// Half a pixel of it is missing above and below, which says nothing about the side.
TEST(a_panel_keeps_whole_what_misses_half_a_pixel) {
  static const float more[] = {-2, 0.5f, 2, 4}; // Than the height of the free part.
  for (int i = 0; i < 4; i++) {
    desk d;
    if (!open_with(&d, "half-pixel", true, "Old tree")) return;
    press(&d, LOOK_DO_FRAME);
    for (int k = 0; k < 40; k++) {
      const sight s = see(&d, NULL);
      ses_pose pose = ses_view_pose(d.ses);
      pose.distance *= s.bounds.h / (s.free.h + more[i]);
      const spfx_vec2 by = {s.free.x + s.free.w - 20 - s.bounds.x - s.bounds.w,
                            s.free.y + s.free.h / 2 - s.bounds.y - s.bounds.h / 2};
      ses_view_set_pose(d.ses, ses_view_shifted(d.ses, NULL, pose, by));
    }
    desk_frames(&d, 4);
    CHECK_NEAR(see(&d, NULL).bounds.h, see(&d, NULL).free.h + more[i], 0.3f);
    check_whole(&d, "Old tree", "before");
    press(&d, LOOK_DO_PIN_CARD);
    check_whole(&d, "Old tree", "beside the card");
    desk_close(&d);
  }
}

// The Arch stands far behind the Fox, so with depth a narrow window may have room for both only from so far
// away that nobody could tell what they are. Canvas has more room once the card lies over a corner.
TEST(f_makes_no_dots_of_a_picture_and_a_model) {
  static const char *const pairs[][2] = {{"Fox", "Arch"}, {"Fox", "Well"}};
  static const struct {
    look_way way;
    int width;
    bool both;
    float least; // The height of the Arch, in points.
  } cases[] = {{LOOK_BENCH, 800, false, 190}, {LOOK_CANVAS, 900, true, 70}, {LOOK_CANVAS, 1440, true, 90}};
  for (int i = 0; i < 3; i++) {
    desk d;
    if (!desk_open_sized(&d, "dots", cases[i].way, cases[i].width, 700)) return;
    choose_both(&d, pairs[0], 2);
    press(&d, LOOK_DO_MODE);
    press(&d, LOOK_DO_FRAME);
    const spfx_rect arch = on_screen(&d, "Arch");
    check_whole(&d, "Arch", "F");
    if (arch.h < cases[i].least)
      test_fail(__FILE__, __LINE__, "%d wide: the Arch is %.0f high", cases[i].width, (double)arch.h);
    if (cases[i].both) check_whole(&d, "Fox", "F");
    desk_do(&d, LOOK_DO_NOTHING);
    choose_both(&d, pairs[1], 2); // These have room together.
    press(&d, LOOK_DO_FRAME);
    check_both(&d, pairs[1], 2, "F");
    desk_close(&d);
  }
}

// Seen from the side they only have room together from close to the model.
TEST(f_goes_close_to_a_model_that_has_no_room_beside_a_picture_otherwise) {
  static const char *const pair[] = {"Fox", "Arch"};
  static const float pitch[] = {-20, 0, 15};
  desk d;
  if (!desk_open_sized(&d, "close-by", LOOK_BENCH, 800, 700)) return;
  press(&d, LOOK_DO_MODE);
  choose_both(&d, pair, 2);
  for (int i = 0; i < 3; i++) {
    ses_pose pose = ses_view_pose(d.ses);
    pose.yaw = -40;
    pose.pitch = pitch[i];
    ses_view_set_pose(d.ses, pose);
    desk_frames(&d, 4);
    press(&d, LOOK_DO_FRAME);
    check_both(&d, pair, 2, "F");
  }
  desk_close(&d);
}

typedef struct from_afar { // Two things, seen in a window of 800 by 700 with depth.
  const char *pair[2];
  spfx_vec3 at[2];
  look_way from;
  spfx_vec3 focus;
  float distance, yaw, pitch;
} from_afar;

static bool open_from_afar(desk *d, const from_afar *c) {
  if (!desk_open_sized(d, "afar", c->from, 800, 700)) return false;
  press(d, LOOK_DO_MODE);
  for (int i = 0; i < 2; i++) put_thing(d, c->pair[i], c->at[i].x, c->at[i].y, c->at[i].z);
  choose_both(d, c->pair, 2);
  ses_pose pose = ses_view_pose(d->ses);
  pose.focus = c->focus;
  pose.distance = c->distance;
  pose.yaw = c->yaw;
  pose.pitch = c->pitch;
  ses_view_set_pose(d->ses, pose);
  desk_frames(d, 4);
  return true;
}

// At their old place they would be too wide for the Workbench, and in its middle they aren't.
TEST(what_has_room_in_the_middle_comes_there_and_no_smaller) {
  static const from_afar cases[] = {{{"Well", "Gate"},
                                     {{-8, 0, -0.6f}, {12, 1.5f, 0}},
                                     LOOK_PAGES,
                                     {-5.8863f, -10.6563f, 3.8177f},
                                     41.3188f,
                                     33.3f,
                                     -43.9f},
                                    {{"Well", "Gate"},
                                     {{-7.5313f, 0, -0.6f}, {12, 1.5f, 0}},
                                     LOOK_CANVAS,
                                     {-6.5771f, -13.8516f, -6.7048f},
                                     40.5563f,
                                     54.6f,
                                     -38.8f}};
  for (size_t i = 0; i < LOOK_COUNT(cases); i++) {
    desk d;
    if (!open_from_afar(&d, &cases[i])) return;
    switch_to(&d, LOOK_BENCH);
    check_both(&d, cases[i].pair, 2, "in the Workbench");
    CHECK_NEAR(ses_view_pose(d.ses).distance, cases[i].distance, 0.01f * cases[i].distance);
    desk_close(&d);
  }
}

// They have no room there together. Close to them even less would be in view than from where one was.
TEST(of_what_has_no_room_as_much_as_possible_stays_in_view) {
  static const from_afar cases[] = {{{"Fox", "Well"},
                                     {{-7.713f, 0, 0}, {-7.4531f, 0, -0.6f}},
                                     LOOK_CANVAS,
                                     {-13.3692f, -8.4490f, 4.1422f},
                                     26.6171f,
                                     49.2f,
                                     -46.6f},
                                    {{"Fox", "Well"},
                                     {{-8.657f, -2.836f, 0}, {-7.7656f, 0, -0.6f}},
                                     LOOK_CANVAS,
                                     {-27.0798f, -20.9499f, 2.6884f},
                                     56.9001f,
                                     59.7f,
                                     -38.8f}};
  for (size_t i = 0; i < LOOK_COUNT(cases); i++) {
    desk d;
    if (!open_from_afar(&d, &cases[i])) return;
    switch_to(&d, LOOK_BENCH);
    const sight is = see(&d, NULL);
    const ses_pose close = ses_view_framed(d.ses, NULL, ses_view_pose(d.ses), look_free_pixels(d.look), true);
    const sight would = see_at(&d, NULL, &close);
    CHECK(is.inside / is.area < 0.98f);
    if (is.inside / is.area < would.inside / would.area + 0.05f)
      test_fail(__FILE__, __LINE__, "%d: %.2f of them is in view, and %.2f from close by", (int)i,
                (double)(is.inside / is.area), (double)(would.inside / would.area));
    desk_close(&d);
  }
}

// F would show more of them here, but from closer, and nobody asked for that. Of the views from as far away
// the last one that is tried shows only a third of them.
TEST(what_has_no_room_loses_no_more_than_it_has_to) {
  static const from_afar trees = {{"Old tree", "Gate"},
                                  {{-2.4827f, 0.2131f, 0}, {-4.797f, -0.6815f, 0.0335f}},
                                  LOOK_PAGES,
                                  {-18.1658f, 2.8683f, -3.9585f},
                                  46.9295f,
                                  44.4707f,
                                  -24.3364f};
  desk d;
  if (!open_from_afar(&d, &trees)) return;
  switch_to(&d, LOOK_BENCH);
  const sight is = see(&d, NULL);
  CHECK(is.inside >= 0.4f * is.area);
  CHECK(ses_view_pose(d.ses).distance >= trees.distance * 0.99f);
  desk_close(&d);
}

// Going there in small steps may lead closer to the camera, where it looks too large on the way.
TEST(what_has_room_from_the_same_distance_comes_no_further_away) {
  for (int i = 0; i < 6; i++) {
    desk d;
    if (!desk_open_sized(&d, "straight", LOOK_PAGES, 1440, 600)) return;
    desk_do(&d, LOOK_DO_MODE);
    desk_frames(&d, 40);
    choose_both(&d, (const char *const[]){"Gate", "Path coin"}, 2);
    ses_pose pose = ses_view_pose(d.ses);
    pose.focus = (spfx_vec3){2.9f + 0.2f * (float)i, -3.6f, -7.8f};
    pose.distance = 16.7f;
    ses_view_set_pose(d.ses, pose);
    desk_frames(&d, 4);
    const float from = ses_view_pose(d.ses).distance;
    switch_to(&d, LOOK_BENCH);
    const ses_pose is = ses_view_pose(d.ses);
    const ses_pose there = ses_view_framed(d.ses, NULL, pose, look_free_pixels(d.look), false);
    CHECK(whole(see(&d, NULL)));
    if (whole(see_at(&d, NULL, &there)) && is.distance > from * 1.001f)
      test_fail(__FILE__, __LINE__, "%d: from %.1f away instead of %.1f", i, (double)is.distance,
                (double)from);
    desk_close(&d);
  }
}

// From far aside they look larger than they are in front of the camera, and lie apart.
TEST(what_lies_far_aside_comes_into_view_from_no_closer) {
  static const struct {
    look_way from, to;
    int w, h;
    spfx_vec3 focus;
    float distance;
  } cases[] = {{LOOK_BENCH, LOOK_CANVAS, 800, 700, {-15.6f, -18.9f, -26.3f}, 51.1f},
               {LOOK_CANVAS, LOOK_BENCH, 1440, 900, {-11.7f, -13.6f, 0}, 30.8f},
               {LOOK_PAGES, LOOK_BENCH, 1440, 900, {-11.7f, -13.6f, 0}, 30.8f},
               {LOOK_PAGES, LOOK_CANVAS, 800, 700, {-15.6f, -26, -26.3f}, 51.1f}};
  for (size_t i = 0; i < LOOK_COUNT(cases); i++) {
    desk d;
    if (!desk_open_sized(&d, "aside", cases[i].from, cases[i].w, cases[i].h)) return;
    desk_do(&d, LOOK_DO_MODE);
    desk_frames(&d, 40);
    choose_both(&d, (const char *const[]){"Well", "Gate"}, 2);
    ses_pose pose = ses_view_pose(d.ses);
    pose.focus = cases[i].focus;
    pose.distance = cases[i].distance;
    ses_view_set_pose(d.ses, pose);
    desk_frames(&d, 4);
    choose_both(&d, (const char *const[]){"Well", "Gate"}, 2);
    const float in_view =
        measured(see(&d, NULL)); // Of what is partly there, the view wouldn't leave the Fox.
    if (in_view > 0.02f) test_fail(__FILE__, __LINE__, "%zu: %.2f in view before", i, (double)in_view);
    switch_to(&d, cases[i].to);
    const float is = ses_view_pose(d.ses).distance;
    if (!whole(see(&d, NULL)) || is < cases[i].distance * 0.999f)
      test_fail(__FILE__, __LINE__, "%zu: from %.1f away instead of %.1f, %.0f %% in view", i, (double)is,
                (double)cases[i].distance, (double)(50 * measured(see(&d, NULL))));
    desk_close(&d);
  }
}

// A few millimetres to the side the Gate reached as far behind the camera, so it looks the same afterwards.
TEST(what_reached_behind_the_camera_is_as_large_from_next_to_there) {
  static const spfx_vec3 aside[] = {{0, 0, 0},       {0.004f, 0, 0}, {0, 0.004f, 0},
                                    {0, 0, -0.004f}, {0.1f, 0, 0},   {0, 0.1f, 0}};
  float nearest = 1e9f, furthest = 0;
  desk d;
  if (!desk_open_sized(&d, "behind", LOOK_BENCH, 800, 700)) return;
  desk_do(&d, LOOK_DO_MODE);
  desk_frames(&d, 40);
  for (size_t i = 0; i < LOOK_COUNT(aside); i++) {
    ses_pose pose = ses_view_pose(d.ses);
    pose.focus = spfx_vec3_add((spfx_vec3){-8.17f, -0.33f, -0.6f}, aside[i]);
    pose.distance = 8.5f;
    ses_view_set_pose(d.ses, pose);
    desk_frames(&d, 4);
    choose_both(&d, (const char *const[]){"Well", "Gate"}, 2);
    CHECK(see(&d, NULL).behind);
    switch_to(&d, LOOK_PAGES);
    CHECK(whole(see(&d, NULL)));
    nearest = fminf(nearest, ses_view_pose(d.ses).distance);
    furthest = fmaxf(furthest, ses_view_pose(d.ses).distance);
    switch_to(&d, LOOK_BENCH);
  }
  CHECK_NEAR(nearest, furthest, furthest * 0.03f);
  desk_close(&d);
}

// With depth, the nearest place that shows both is sometimes a little further away. From there the old
// distance does as well, so nothing gets smaller.
TEST(two_things_with_depth_come_into_view_without_a_step_back) {
  static const float starts[][5] = {{-22.391f, 5.588f, 5.457f, 20.19f, 10.863f},
                                    {-25.866f, -11.984f, -8.794f, 34.026f, 12.205f},
                                    {0.594f, 10.726f, -8.739f, 39.661f, 15.441f},
                                    {-17.778f, -5.437f, -3.345f, 38.674f, 13.18f}};
  desk d;
  if (!desk_open_sized(&d, "no-step", LOOK_BENCH, 800, 700)) return;
  press(&d, LOOK_DO_MODE);
  for (size_t i = 0; i < LOOK_COUNT(starts); i++) {
    if (d.look->way != LOOK_BENCH) switch_to(&d, LOOK_BENCH);
    ses_select_none(d.ses);
    ses_pose pose = ses_view_pose(d.ses);
    pose.focus = (spfx_vec3){starts[i][0], starts[i][1], starts[i][2]};
    pose.yaw = starts[i][3];
    pose.distance = starts[i][4];
    ses_view_set_pose(d.ses, pose);
    desk_frames(&d, 3);
    choose_both(&d, (const char *const[]){"Well", "Gate"}, 2);
    CHECK(!see(&d, NULL).inside);
    switch_to(&d, LOOK_PAGES);
    CHECK(whole(see(&d, NULL)));
    CHECK_NEAR(ses_view_pose(d.ses).distance, pose.distance, 0.01f);
  }
  desk_close(&d);
}

// Both reach out of any view that is as near, also out of the one before the first D. That one shows no less
// than the others.
TEST(d_again_shows_the_old_view_if_no_view_shows_all) {
  desk d;
  if (!desk_open_sized(&d, "d-again", LOOK_BENCH, 1440, 600)) return;
  press(&d, LOOK_DO_MODE);
  ses_pose old = ses_view_pose(d.ses);
  old.focus = (spfx_vec3){3.16f, -1.59f, 13.63f};
  old.distance = 26.78f;
  old.yaw = 50.1f;
  old.pitch = -32.8f;
  ses_view_set_pose(d.ses, old);
  desk_frames(&d, 3);
  press(&d, LOOK_DO_MODE);
  switch_to(&d, LOOK_CANVAS);
  press(&d, LOOK_DO_PIN_OUTLINE);
  press(&d, LOOK_DO_PIN_OUTLINE); // It stays open, and lies over the scene.
  desk_resize(&d, 1000, 700);
  desk_frames(&d, 40);
  switch_to(&d, LOOK_PAGES);
  desk_select(&d, "Grass 4");
  switch_to(&d, LOOK_CANVAS);
  choose_both(&d, (const char *const[]){"Gate", "Path coin"}, 2);
  press(&d, LOOK_DO_MODE);
  CHECK_NEAR(ses_view_pose(d.ses).distance, old.distance, 0.01f);
  desk_close(&d);
}

// They have another width without depth, so the first D may step back for them. Then both are in view, too.
TEST(what_d_makes_smaller_is_not_cut_off_either) {
  for (int back = 0; back < 2; back++) {
    desk d;
    if (!desk_open_sized(&d, "d-smaller", LOOK_BENCH, 1440, 900)) return;
    ses_pose old = ses_view_pose(d.ses);
    old.center = (spfx_vec2){-2, 2.6f};
    old.zoom = 0.526f;
    ses_view_set_pose(d.ses, old);
    desk_frames(&d, 4);
    put_thing(&d, "Fox", 3.07f, 2.11f, 0);
    ses_select_none(d.ses);
    desk_frames(&d, 4);
    press(&d, LOOK_DO_MODE);
    const ses_pose there = ses_view_pose(d.ses);
    choose_both(&d, (const char *const[]){"Fox", "Well"}, 2);
    if (!back) { // Moved by a hair, so that D leads to no old view.
      ses_pose pose = there;
      pose.focus.x += 0.001f;
      ses_view_set_pose(d.ses, pose);
      desk_frames(&d, 4);
    }
    CHECK(!whole(see(&d, NULL)));
    press(&d, LOOK_DO_MODE);
    if (back) { // The old view cuts off no more of them.
      CHECK_NEAR(ses_view_pose(d.ses).zoom, old.zoom, 1e-4f);
    } else {
      CHECK(ses_view_pose(d.ses).zoom < old.zoom * 0.9f);
      CHECK(whole(see(&d, NULL)));
    }
    desk_close(&d);
  }
}
