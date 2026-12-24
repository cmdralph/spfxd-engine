// Several things that come into view with depth, where none of them was.
#include "view_editor/rules.h"
#include "view_editor/switch.h"
#include "view_editor/things.h"

#include <SDL3/SDL_iostream.h>
#include <stdlib.h>

#define SIDE 14 // Of a square of things, with one kind beside the other.
#define MANY (SIDE * SIDE)
#define COIN                                                                                                 \
  "sprite.image = \"@2c0n5p8s3w1d art/coin.png\"\nsprite.layer = 11\nsprite.region = [0.0, 0.0, 64.0, 64.0]"
#define WELL "mesh.mesh = \"@4w8s6d9e4h2r:mesh/well models/well.glb\""

typedef struct deep_case {
  look_way from, to;
  int w, h;
  float focus[3], yaw, pitch, distance;
  const char *both[2]; // In the order in which they are chosen.
} deep_case;

typedef struct from_where {
  float focus[3], yaw, pitch, distance;
} from_where;

static void look_from(desk *d, const from_where *at) {
  ses_pose pose = ses_view_pose(d->ses);
  pose.focus = (spfx_vec3){at->focus[0], at->focus[1], at->focus[2]};
  pose.yaw = at->yaw, pose.pitch = at->pitch, pose.distance = at->distance;
  ses_view_set_pose(d->ses, pose);
  desk_frames(d, 3);
}

// The least distance, from the old one on, from which both are whole in the middle of the view, wherever the
// camera comes from. 0: none.
static float least_distance(desk *d, const ses_pose *old, float most) {
  const spfx_rect free = look_free_pixels(d->look);
  const ses_pose from[] = {*old, ses_view_framed(d->ses, NULL, *old, free, true), ses_view_pose(d->ses)};
  float least = 0;
  for (size_t i = 0; i < LOOK_COUNT(from); i++) {
    ses_pose pose = from[i];
    for (pose.distance = old->distance; pose.distance <= most; pose.distance *= 1.01f) {
      const ses_pose to = ses_view_framed(d->ses, NULL, pose, free, false);
      if (!whole(see_at(d, NULL, &to))) continue;
      if (least <= 0 || to.distance < least) least = to.distance;
      break;
    }
  }
  return least;
}

// Left with both out of view, and then in another arrangement. True if that says something.
static bool arrive_at(const deep_case *c, desk *d, ses_pose *old) {
  if (!desk_open_sized(d, "deep", c->from, c->w, c->h)) return false;
  press(d, LOOK_DO_MODE);
  *old = ses_view_pose(d->ses);
  old->focus = (spfx_vec3){c->focus[0], c->focus[1], c->focus[2]};
  old->yaw = c->yaw, old->pitch = c->pitch, old->distance = c->distance;
  ses_view_set_pose(d->ses, *old);
  desk_frames(d, 3);
  *old = ses_view_pose(d->ses);
  choose_both(d, c->both, 2);
  const bool out = !(see(d, NULL).inside > 0);
  switch_to(d, c->to);
  return out;
}

TEST(two_things_with_depth_come_from_the_least_step_back) {
  static const deep_case cases[] = {
      {LOOK_PAGES, LOOK_BENCH, 1000, 700, {-33, 19, 4}, 30, -25, 26, {"Well", "Gate"}},
      {LOOK_BENCH, LOOK_PAGES, 1440, 900, {28.76f, 5.24f, -19.63f}, -23.2f, -49.5f, 10.43f, {"Fox", "Well"}},
      {LOOK_PAGES, LOOK_CANVAS, 1440, 900, {21, -17, -9}, 30, -25, 9, {"Path coin", "Arch"}},
      {LOOK_PAGES, LOOK_BENCH, 1000, 700, {8, -12, -1}, 30, -25, 15, {"Path coin", "Arch"}},
      {LOOK_CANVAS, LOOK_BENCH, 1440, 900, {28.12f, -12.75f, -2.5f}, 56.2f, -43.7f, 37.58f, {"Fox", "Well"}},
      {LOOK_PAGES, LOOK_BENCH, 1000, 700, {-27.9f, -18.47f, -11.37f}, 42.1f, -11.5f, 17.79f, {"Well", "Fox"}},
      {LOOK_BENCH, LOOK_PAGES, 800, 700, {19.56f, -9.03f, -15.96f}, -29.5f, -46.5f, 42.84f, {"Fox", "Well"}},
      {LOOK_PAGES, LOOK_CANVAS, 1200, 640, {11.99f, 1.44f, 0.03f}, 3.3f, -48.1f, 4.891f, {"Fox", "Well"}},
      {LOOK_CANVAS, LOOK_BENCH, 1200, 900, {7.42f, -3.05f, 0}, 18.6f, -60.7f, 5.161f, {"Fox", "Well"}},
  };
  for (size_t i = 0; i < LOOK_COUNT(cases); i++) {
    desk d;
    ses_pose old;
    CHECK(arrive_at(&cases[i], &d, &old));
    // With some room around them it is a little further than the least there is.
    const float least = least_distance(&d, &old, 200), is = ses_view_pose(d.ses).distance;
    CHECK(whole(see(&d, NULL)));
    CHECK(least > 0);
    CHECK(is >= old.distance * 0.99f);
    CHECK(is <= least * 1.3f);
    desk_close(&d);
  }
}

// A part of them is in view, but in the next arrangement no view from the old distance shows as much.
TEST(two_things_partly_in_view_step_back_no_further_than_they_have_to) {
  static const deep_case cases[] = {
      {LOOK_PAGES, LOOK_CANVAS, 800, 700, {-8.8f, 3.2f, -3.7f}, -41, -47, 64.8f, {"Arch", "Path coin"}},
      {LOOK_PAGES, LOOK_CANVAS, 800, 900, {-8.8f, 3.2f, -3.7f}, -41, -47, 64.8f, {"Arch", "Path coin"}},
      {LOOK_BENCH, LOOK_PAGES, 1440, 900, {-7.38f, -1.07f, 0}, 3.3f, -41.2f, 10.723f, {"Well", "Gate"}},
      {LOOK_CANVAS, LOOK_BENCH, 800, 700, {2.81f, -2.98f, 1.19f}, 30, -25, 21.153f, {"Well", "Gate"}},
      {LOOK_BENCH, LOOK_PAGES, 1000, 700, {-8.1f, -5.5f, 6.8f}, 45, -33, 9.6f, {"Signpost", "Gate"}},
  };
  for (size_t i = 0; i < LOOK_COUNT(cases); i++) {
    desk d;
    ses_pose old;
    CHECK(!arrive_at(&cases[i], &d, &old));
    const float least = least_distance(&d, &old, 200), is = ses_view_pose(d.ses).distance;
    CHECK(measured(see(&d, NULL)) >= 1);
    for (int k = 0; k < 2; k++) CHECK(free_share(&d, cases[i].both[k]) > 0.5f);
    CHECK(is >= old.distance * 0.99f);
    CHECK(is <= least * 1.3f);
    desk_close(&d);
  }
}

// Its middle could stay where it was, but only from more than twice as far away.
TEST(what_has_no_room_steps_back_no_further_only_to_keep_its_place) {
  desk d;
  if (!desk_open_sized(&d, "its-place", LOOK_CANVAS, 1200, 900)) return;
  press(&d, LOOK_DO_MODE);
  ses_pose old = ses_view_pose(d.ses);
  old.focus = (spfx_vec3){-32.81f, -29.62f, 13.62f};
  old.yaw = 30, old.pitch = -25, old.distance = 114.269f;
  ses_view_set_pose(d.ses, old);
  desk_frames(&d, 3);
  desk_select(&d, "Level");
  desk_frames(&d, 3);
  CHECK(whole(see(&d, NULL)));
  switch_to(&d, LOOK_BENCH);
  CHECK(whole(see(&d, NULL)));
  CHECK(ses_view_pose(d.ses).distance <= least_distance(&d, &old, 400) * 1.3f);
  desk_close(&d);
}

// The Well is chosen last, but there is nothing of it to see, so it says nothing about how small the Fox may
// get.
TEST(something_scaled_to_nothing_makes_no_speck_of_the_others) {
  static const float places[][3] = {{0, 0, 0}, {5, 1, 0}};
  for (int i = 0; i < 2; i++) {
    desk d;
    if (!open_with(&d, "no-speck", true, "Fox")) return;
    CHECK(spfx_doc_set(d.ses->store, ses_at(d.ses, desk_item(&d, "Well").id), "transform.scale",
                       "[0.0, 0.0, 0.0]"));
    put_thing(&d, "Well", places[i][0], places[i][1], places[i][2]);
    go_far_away(&d);
    choose_both(&d, (const char *const[]){"Fox", "Well"}, 2);
    switch_to(&d, LOOK_BENCH);
    CHECK(check_whole(&d, "Fox", "beside nothing"));
    CHECK(on_screen(&d, "Fox").h >= 40);
    desk_close(&d);
  }
}

// The same where the other one is so near that it has no room.
TEST(something_scaled_to_nothing_moves_no_view_of_something_large) {
  desk d;
  if (!desk_open_sized(&d, "no-speck-near", LOOK_BENCH, 800, 700)) return;
  press(&d, LOOK_DO_MODE);
  CHECK(spfx_doc_set(d.ses->store, ses_at(d.ses, desk_item(&d, "Well").id), "transform.scale",
                     "[0.0, 0.0, 0.0]"));
  look_from(&d, &(from_where){{-1.62f, 0.99f, 2.62f}, -31.4f, -14.8f, 3.36f});
  choose_both(&d, (const char *const[]){"Bent tree", "Well"}, 2);
  switch_to(&d, LOOK_CANVAS);
  CHECK_NEAR(ses_view_pose(d.ses).distance, 3.36f, 0.05f);
  CHECK(on_screen(&d, "Bent tree").h >= 40);
  desk_close(&d);
}

// The larger ones are more than half of what there is to see of them, but the last one was in view, too.
TEST(the_one_chosen_last_stays_in_view_beside_larger_ones) {
  static const struct {
    look_way from, to;
    int w, h;
    from_where at;
    float zoom; // Flat, from in front of the same place. 0: with depth.
    bool chosen_first;
    const char *things[3]; // The last one may be missing.
  } cases[] = {
      {LOOK_PAGES,
       LOOK_CANVAS,
       800,
       700,
       {{3.64f, 1.85f, 0.45f}, -42.3f, -29.1f, 11.38f},
       0,
       false,
       {"Well", "Gate", "Path coin"}},
      {LOOK_PAGES,
       LOOK_BENCH,
       800,
       700,
       {{-7.36f, -1.49f, -2.81f}, 21.2f, -19.1f, 25.28f},
       0,
       true,
       {"Well", "Arch", "Path coin"}},
      {LOOK_BENCH,
       LOOK_CANVAS,
       1440,
       900,
       {{1.01f, 5.52f, 0.77f}, -32.4f, -23.4f, 9.64f},
       0,
       false,
       {"Well", "Gate", "Path coin"}},
      {LOOK_CANVAS,
       LOOK_BENCH,
       800,
       700,
       {{10.55f, 4.67f, 2.85f}, 30.9f, -11.2f, 21.74f},
       0,
       false,
       {"Arch", "Fox", "Well"}},
      {LOOK_PAGES,
       LOOK_BENCH,
       800,
       700,
       {{-0.38f, 2.55f, 0.58f}, 32.9f, -21, 22.94f},
       0,
       false,
       {"Arch", "Fox"}},
      {LOOK_BENCH,
       LOOK_PAGES,
       1000,
       700,
       {{4.58f, 5.24f, 0}, 0, 0, 10},
       0.574f,
       false,
       {"Arch", "High coin"}},
  };
  for (size_t i = 0; i < LOOK_COUNT(cases); i++) {
    desk d;
    if (!desk_open_sized(&d, "last-stays", cases[i].from, cases[i].w, cases[i].h)) return;
    const int count = cases[i].things[2] ? 3 : 2;
    if (!(cases[i].zoom > 0)) press(&d, LOOK_DO_MODE);
    if (cases[i].chosen_first) choose_both(&d, cases[i].things, count);
    look_from(&d, &cases[i].at);
    if (cases[i].zoom > 0) {
      ses_pose pose = ses_view_pose(d.ses);
      pose.center = (spfx_vec2){cases[i].at.focus[0], cases[i].at.focus[1]};
      pose.zoom = cases[i].zoom;
      ses_view_set_pose(d.ses, pose);
      desk_frames(&d, 3);
    }
    if (!cases[i].chosen_first) choose_both(&d, cases[i].things, count);
    switch_to(&d, cases[i].to);
    if (!check_whole(&d, cases[i].things[count - 1], "chosen last"))
      test_fail(__FILE__, __LINE__, "case %d", (int)i);
    desk_close(&d);
  }
}

// Of so many things no view shows the last one large enough. The search for one ends where that is certain.
TEST(a_view_of_many_things_is_found_without_measuring_them_too_often) {
  desk d;
  if (!desk_open_sized(&d, "many", LOOK_PAGES, 1440, 900)) return;
  char path[900];
  snprintf(path, sizeof(path), "%s/scenes/dusk.scene.toml", d.root);
  size_t size = 0, at;
  char *old = SDL_LoadFile(path, &size);
  const size_t room = size + MANY * 256;
  char *text = malloc(room);
  if (!old || !text) abort();
  at = (size_t)snprintf(text, room, "%s", old);
  for (int i = 0; i < MANY; i++)
    at += (size_t)snprintf(text + at, room - at,
                           "\n[entity.1000000%05d]\nname = \"Many %d\"\n"
                           "transform.position = [%d, 0, %d]\n%s\n",
                           i + 1, i, i % SIDE * 2, i / SIDE * 2, i & 1 ? COIN : WELL);
  CHECK(SDL_SaveFile(path, text, at));
  SDL_free(old);
  free(text);
  if (!desk_open_again(&d)) return;
  press(&d, LOOK_DO_MODE);
  look_from(&d, &(from_where){{-SIDE * 5, 0, SIDE * 5}, 30, -25, SIDE * 1.2f});
  ses_select_none(d.ses);
  for (int i = 0; i < MANY; i++) {
    char id[16];
    snprintf(id, sizeof(id), "1000000%05d", i + 1);
    const spfx_id is = spfx_id_parse(id);
    ses_select_item(d.ses, (ses_item){.id = is, .entity = spfx_find_stable(d.ses->edit, is)},
                    SES_SELECT_TOGGLE);
  }
  desk_frames(&d, 5);
  CHECK_INT(ses_selection(d.ses, NULL, 0), MANY);
  CHECK(!(see(&d, NULL).inside > 0));
  const uint64_t before = ses_view_measured(d.ses);
  switch_to(&d, LOOK_BENCH);
  const uint64_t times = (ses_view_measured(d.ses) - before) / MANY;
  if (times > 200) test_fail(__FILE__, __LINE__, "each of them was measured %d times", (int)times);
  desk_close(&d);
}

// With the usual room around both of them, the one chosen last would be a speck.
TEST(two_things_that_just_fit_come_without_the_room_around_them) {
  desk d;
  if (!desk_open_sized(&d, "just-fits", LOOK_PAGES, 800, 700)) return;
  ses_pose pose = ses_view_pose(d.ses);
  pose.center = (spfx_vec2){-52.75f, -27.93f};
  pose.zoom = 0.488f;
  ses_view_set_pose(d.ses, pose);
  desk_frames(&d, 4);
  choose_both(&d, (const char *const[]){"Well", "Gate"}, 2);
  CHECK(!(see(&d, NULL).inside > 0));
  switch_to(&d, LOOK_BENCH);
  check_whole(&d, "Well", "chosen first");
  check_whole(&d, "Gate", "chosen last");
  desk_close(&d);
}
