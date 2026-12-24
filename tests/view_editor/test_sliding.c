// A panel takes a moment to come to its place. Whatever is done meanwhile ends as if it had been there
// already.
#include "view_editor/rules.h"
#include "view_editor/switch.h"
#include "view_editor/things.h"

#include <math.h>
#include <string.h>

static void ask(desk *d, look_do what, int frames) {
  look_ask(d->look, what, 0);
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_frames(d, frames);
}

// `side`: whether it has to be at the same place too.
static void check_same_pose(desk *d, const ses_pose *should, bool side, const char *what, int wait) {
  const ses_pose is = ses_view_pose(d->ses);
  const bool deep = is_deep(d);
  const float size = deep ? is.distance / should->distance : is.zoom / should->zoom;
  const spfx_vec3 way = spfx_vec3_sub(is.focus, should->focus);
  const float off = deep ? spfx_vec3_length(way) / should->distance
                         : hypotf(is.center.x - should->center.x, is.center.y - should->center.y) / 10;
  if (fabsf(size - 1) > 0.01f || (side && off > 0.01f))
    test_fail(__FILE__, __LINE__, "%s after %d frames: %.3f times the size, %.3f off", what, wait,
              (double)size, (double)off);
}

static const look_do panels[] = {LOOK_DO_PIN_CARD, LOOK_DO_PIN_OUTLINE};

// `wait`: frames between the panel and what follows. 60: it stands.
static bool open_sliding(desk *d, int i, int wait) {
  if (!open_with(d, "sliding", i & 1, i & 2 ? "Well" : "Fox")) return false;
  const look_do panel = panels[i >> 2 & 1];
  if (i & 8) ask(d, panel, 60); // It is there already, and goes.
  ask(d, panel, wait);
  return true;
}

// `which`: the panel and whether it goes, as in open_sliding.
static void check_ends_alike(look_do key, int which) {
  for (int i = 0; i < 4; i++) {
    ses_pose should = {0};
    static const int waits[] = {60, 1, 3, 6};
    for (int w = 0; w < 4; w++) {
      desk d;
      if (!open_sliding(&d, which + i, waits[w])) return;
      ask(&d, key, 60);
      // F takes the left or the right side of a card that floats, and a new one has yet to find its place.
      const bool side = key == LOOK_DO_MODE || !(which & 8);
      if (w)
        check_same_pose(&d, &should, side, key == LOOK_DO_MODE ? "D" : "F", waits[w]);
      else
        should = ses_view_pose(d.ses);
      desk_close(&d);
    }
  }
}

// One test for each, because opening so many editors takes a slow machine half a minute.
TEST(f_ends_where_it_would_once_the_card_stands) {
  check_ends_alike(LOOK_DO_FRAME, 0);
}

TEST(f_ends_where_it_would_once_the_outline_stands) {
  check_ends_alike(LOOK_DO_FRAME, 4);
}

TEST(f_ends_where_it_would_once_the_card_is_gone) {
  check_ends_alike(LOOK_DO_FRAME, 8);
}

TEST(f_ends_where_it_would_once_the_outline_is_gone) {
  check_ends_alike(LOOK_DO_FRAME, 12);
}

TEST(depth_ends_where_it_would_once_the_card_stands) {
  check_ends_alike(LOOK_DO_MODE, 0);
}

TEST(depth_ends_where_it_would_once_the_outline_stands) {
  check_ends_alike(LOOK_DO_MODE, 4);
}

TEST(depth_ends_where_it_would_once_the_card_is_gone) {
  check_ends_alike(LOOK_DO_MODE, 8);
}

TEST(depth_ends_where_it_would_once_the_outline_is_gone) {
  check_ends_alike(LOOK_DO_MODE, 12);
}

// Nobody chose what was seen on the way, so it isn't what one finds there later.
TEST(coming_back_finds_the_place_to_which_the_panel_led) {
  for (int i = 0; i < 4; i++) {
    ses_pose should = {0};
    static const int waits[] = {60, 2, 5};
    for (int w = 0; w < 3; w++) {
      desk d;
      if (!open_sliding(&d, 4 + (i & 1) + 8 * (i >> 1), waits[w])) return;
      switch_to(&d, LOOK_BENCH);
      switch_to(&d, LOOK_CANVAS);
      CHECK(share_of(&d, "Fox") > 0.99f); // An outline that was let go stays open, perhaps over a part of it.
      if (w)
        check_same_pose(&d, &should, true, "Canvas again", waits[w]);
      else
        should = ses_view_pose(d.ses);
      desk_close(&d);
    }
  }
}

static void check_leads(look_way to) {
  static const char *const names[] = {"Gate", "High coin", "Signpost", "Old tree"};
  for (int i = 0; i < 4; i++) {
    ses_pose should = {0};
    static const int waits[] = {60, 2, 5};
    for (int w = 0; w < 3; w++) {
      desk d;
      if (!open_with(&d, "leads", true, "Fox")) return;
      choose_in_list(&d, names[i]);
      ask(&d, LOOK_DO_PIN_OUTLINE, 60);
      const spfx_rect s = d.look->scene, r = see(&d, NULL).bounds;
      const spfx_vec2 by = {s.x + 4 - r.x, s.y + s.h / 2 - r.y - r.h / 2}; // Beside the outline.
      ses_view_set_pose(d.ses, ses_view_shifted(d.ses, NULL, ses_view_pose(d.ses), by));
      desk_frames(&d, 4);
      ask(&d, LOOK_DO_PIN_OUTLINE, waits[w]);
      switch_to(&d, to);
      check_whole(&d, names[i], "beside a panel on its way");
      if (w)
        check_same_pose(&d, &should, true, "another arrangement", waits[w]);
      else
        should = ses_view_pose(d.ses);
      desk_close(&d);
    }
  }
}

TEST(the_workbench_goes_by_where_the_panel_leads) {
  check_leads(LOOK_BENCH);
}

TEST(pages_go_by_where_the_panel_leads) {
  check_leads(LOOK_PAGES);
}

// ---- The window changes too ----

static void check_zoom(desk *d, float should, const char *what) {
  const float is = ses_view_zoom(d->ses);
  if (fabsf(is / should - 1) > 0.002f)
    test_fail(__FILE__, __LINE__, "%s: the zoom is %.4f and should be %.4f", what, (double)is,
              (double)should);
}

// The view was last moved in the Workbench or in Pages, and a small window takes the panel away.
TEST(the_window_changes_no_zoom_after_the_view_was_moved_elsewhere) {
  for (int i = 0; i < 8; i++) {
    const int from = i & 4 ? 860 : 1440, to = i & 4 ? 1440 : 860;
    desk d;
    if (!open_with(&d, "elsewhere", false, "Fox")) return;
    ask(&d, panels[i >> 1 & 1], 60);
    desk_resize(&d, from, 900);
    desk_frames(&d, 60);
    switch_to(&d, i & 1 ? LOOK_BENCH : LOOK_PAGES);
    const spfx_rect s = d.look->scene;
    desk_right_drag(&d, s.x + s.w / 2, s.y + 60, s.x + s.w / 2 + 12, s.y + 66);
    switch_to(&d, LOOK_CANVAS);
    const float zoom = ses_view_zoom(d.ses);
    desk_resize(&d, to, 900);
    desk_frames(&d, 60);
    check_zoom(&d, zoom, "the first size");
    desk_resize(&d, from, 900);
    desk_frames(&d, 60);
    check_zoom(&d, zoom, "back again");
    desk_close(&d);
  }
}

// The window's part of the change is its own, and the hand's too, also if they come in one.
static void check_at_once(look_do panel, int to) {
  for (int i = 0; i < 6; i++) {
    const bool goes = i & 1;
    const int how = i / 2;
    float should = 0;
    for (int at_once = 0; at_once < 2; at_once++) {
      desk d;
      if (!open_with(&d, "at-once", false, "Fox")) return;
      if (goes) ask(&d, panel, 60);
      if (!at_once) { // During a game nobody can tell which was first.
        const bool panel_first = goes || how < 2;
        if (panel_first) ask(&d, panel, 60);
        desk_resize(&d, to, 900);
        desk_frames(&d, 60);
        if (!panel_first) ask(&d, panel, 60);
        should = ses_view_zoom(d.ses);
      } else if (how == 2) { // Everything that happened during a game comes in one frame.
        ask(&d, LOOK_DO_PLAY, 10);
        ask(&d, panel, 10);
        desk_resize(&d, to, 900);
        desk_frames(&d, 10);
        ask(&d, LOOK_DO_PLAY, 60);
      } else {
        ask(&d, panel, how ? 6 : 1);
        desk_resize(&d, to, 900);
        desk_frames(&d, 60);
      }
      if (at_once) check_zoom(&d, should, how == 2 ? "during a game" : "while it slides");
      desk_close(&d);
    }
  }
}

TEST(the_card_and_a_smaller_window_at_once_do_what_they_do_one_after_the_other) {
  check_at_once(LOOK_DO_PIN_CARD, 1100);
}

TEST(the_card_and_a_larger_window_at_once_do_what_they_do_one_after_the_other) {
  check_at_once(LOOK_DO_PIN_CARD, 1700);
}

TEST(the_outline_and_a_smaller_window_at_once_do_what_they_do_one_after_the_other) {
  check_at_once(LOOK_DO_PIN_OUTLINE, 1100);
}

TEST(the_outline_and_a_larger_window_at_once_do_what_they_do_one_after_the_other) {
  check_at_once(LOOK_DO_PIN_OUTLINE, 1700);
}
