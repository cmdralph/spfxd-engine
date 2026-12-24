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

TEST(f_and_depth_end_where_they_would_once_the_panel_stands) {
  static const look_do keys[] = {LOOK_DO_FRAME, LOOK_DO_MODE};
  for (int k = 0; k < 2; k++)
    for (int i = 0; i < 16; i++) {
      ses_pose should = {0};
      static const int waits[] = {60, 1, 3, 6};
      for (int w = 0; w < 4; w++) {
        desk d;
        if (!open_sliding(&d, i, waits[w])) return;
        ask(&d, keys[k], 60);
        if (w)
          // F takes the left or the right side of a card that floats, and a new one has yet to find its
          // place.
          check_same_pose(&d, &should, k || !(i & 8), k ? "D" : "F", waits[w]);
        else
          should = ses_view_pose(d.ses);
        desk_close(&d);
      }
    }
}

TEST(another_arrangement_goes_by_where_the_panel_leads) {
  static const char *const names[] = {"Gate", "High coin", "Signpost", "Old tree"};
  for (int i = 0; i < 8; i++) {
    ses_pose should = {0};
    static const int waits[] = {60, 2, 5};
    for (int w = 0; w < 3; w++) {
      desk d;
      if (!open_with(&d, "leads", true, "Fox")) return;
      choose_in_list(&d, names[i % 4]);
      ask(&d, LOOK_DO_PIN_OUTLINE, 60);
      const spfx_rect s = d.look->scene, r = see(&d, NULL).bounds;
      const spfx_vec2 by = {s.x + 4 - r.x, s.y + s.h / 2 - r.y - r.h / 2}; // Beside the outline.
      ses_view_set_pose(d.ses, ses_view_shifted(d.ses, NULL, ses_view_pose(d.ses), by));
      desk_frames(&d, 4);
      ask(&d, LOOK_DO_PIN_OUTLINE, waits[w]);
      switch_to(&d, i < 4 ? LOOK_BENCH : LOOK_PAGES);
      check_whole(&d, names[i % 4], "beside a panel on its way");
      if (w)
        check_same_pose(&d, &should, true, "another arrangement", waits[w]);
      else
        should = ses_view_pose(d.ses);
      desk_close(&d);
    }
  }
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
TEST(a_panel_and_the_window_at_once_do_what_they_do_one_after_the_other) {
  for (int i = 0; i < 24; i++) {
    const look_do panel = panels[i & 1];
    const bool goes = i & 2;
    const int how = i / 4 % 3, to = i < 12 ? 1100 : 1700;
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
