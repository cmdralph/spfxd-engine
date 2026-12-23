// What each arrangement shows of the scene, and what becomes of it when the arrangement changes.
#include "look/parts.h"

#include <math.h>
#include <string.h>

static look_view view_now(const look *l) {
  return (look_view){.pose = ses_view_pose(l->ses),
                     .mode = ses_view_get_mode(l->ses),
                     .width = l->scene.w,
                     .height = l->scene.h,
                     .way = l->way,
                     .scene = ses_scene(l->ses),
                     .chosen = look_chosen_key(l)};
}

// To the last bit: whoever moves the view changes at least one of them.
static bool same_pose(const look_view *a, const look_view *b) {
  return a->mode == b->mode && a->scene.value == b->scene.value &&
         memcmp(&a->pose, &b->pose, sizeof(a->pose)) == 0;
}

void look_came_close(look *l) {
  l->close = view_now(l);
  l->fitted = (look_view){0}; // Somebody wants to see this, even if it was there already.
}

// F brought something close, and nobody has moved the view since.
static bool still_close(const look *l) {
  return l->close.width > 0 && same_pose(&l->home, &l->close);
}

// And that is what is chosen.
static bool is_close(const look *l) {
  return still_close(l) && look_chosen_key(l) == l->close.chosen;
}

// Only the panels or the window have another size, so what was close still is.
static void same_home_as(look *l, const look_view *view) {
  uint64_t thing = l->close.chosen;
  if (still_close(l)) l->close = *view;
  l->close.chosen = thing;
  l->home = *view;
}

// How far something from `low` to `high` has to move so that it lies between 0 and `room`.
static float way_into(float low, float high, float room) {
  if (high - low > room) return 0; // It never fits.
  return low < 0 ? -low : high > room ? room - high : 0;
}

#define SUBJECT_ROOM 48.0f // Points around the thing in question: enough to see what it stands on.

// The same stretch of a flat scene as at home, in a scene of another size. What the work is about stays in
// the part that nothing covers, if it was in view, and gets smaller if all of it was and no longer fits.
static void show_stretch(look *l) {
  const look_view *home = &l->home;
  ses_pose to = home->pose;
  if (home->mode == SES_VIEW_2D) to.zoom *= l->scene.w / home->width;
  ses_view_set_pose(l->ses, to);
  if (home->mode != SES_VIEW_2D || (l->way == home->way && l->scene.w == home->width)) return;
  float k = look_pixels_per_point(l), high = home->height * l->scene.w / home->width;
  spfx_rect r, scene = l->scene, free = look_free_pixels(l);
  free = (spfx_rect){free.x / k, free.y / k, free.w / k, free.h / k};
  spfx_vec2 middle = {scene.x + scene.w / 2, scene.y + scene.h / 2}, most = {scene.w, high}, zero, one;
  if (!look_subject_rect(l, most, &r)) return;
  float x = fabsf(r.x + r.w / 2 - middle.x), y = fabsf(r.y + r.h / 2 - middle.y);
  if (x > scene.w / 2 || y > high / 2) return; // It wasn't.
  const float room = SUBJECT_ROOM;
  float fits = free.h - 2 * room;
  if (free.h < high && y + r.h / 2 <= high / 2 && r.h > fits && fits > 0) {
    to.zoom *= fits / r.h;
    ses_view_set_pose(l->ses, to);
    if (!look_subject_rect(l, most, &r)) return;
  }
  if (!ses_view_to_pixel(l->ses, (spfx_vec3){0, 0, 0}, &zero) ||
      !ses_view_to_pixel(l->ses, (spfx_vec3){1, 0, 0}, &one) || !(one.x > zero.x))
    return;
  float metre = (one.x - zero.x) / k;
  to = ses_view_pose(l->ses);
  to.center.x -= way_into(r.x - room - free.x, r.x + r.w + room - free.x, free.w) / metre;
  to.center.y += way_into(r.y - room - free.y, r.y + r.h + room - free.y, free.h) / metre;
  ses_view_set_pose(l->ses, to);
}

// Nobody moves the view by that, so what F brought close still is.
void look_show_above_sheet(look *l) {
  const look_view before = view_now(l);
  bool close = l->close.width > 0 && look_chosen_key(l) == l->close.chosen &&
               (same_pose(&before, &l->close) || (still_close(l) && same_pose(&before, &l->fitted)));
  look_show_chosen(l);
  const look_view after = view_now(l);
  if (close && !same_pose(&before, &after)) l->close = after;
}

// What is chosen comes out from under the sheet, or into view, without a way that anybody sees.
static void show_chosen_at_once(look *l) {
  l->sheet_shows = l->sides.sheet && l->way == LOOK_CANVAS;
  look_show_chosen(l);
  l->sheet_shows = false;
  ses_view_set_pose(l->ses, ses_view_pose(l->ses));
}

// What was chosen since `before` comes into view, and what was in view in the other arrangement stays there.
// If that takes a movement, it is the view from now on: else a panel at the side would bring back the one
// without it. If not, what F brought close still is.
static void show_chosen_since(look *l, const look_view *before) {
  uint64_t chosen = look_chosen_key(l);
  if (!chosen || (chosen == before->chosen && !l->saw_chosen)) return;
  const look_view was = view_now(l);
  show_chosen_at_once(l);
  const look_view now = view_now(l);
  if (!same_pose(&was, &now)) l->home = now;
}

// Every arrangement has its own view of what somebody last chose to see: a thing that F brought close is
// brought close there too, and anything else is the same stretch of the scene. It keeps that view until the
// view is moved in one of them, so going back changes nothing.
static void show_in_other(look *l) {
  look_card *card = &l->card;
  const look_view own = l->views[l->way];
  uint64_t chosen = look_chosen_key(l);
  bool canvas = l->way == LOOK_CANVAS, wide = own.width > 0 && own.width == l->scene.w;
  bool same_size = wide && own.height == l->scene.h;
  if (canvas) {
    // It gets its place by the view that comes now, unless it had found one for the same view.
    if ((!same_size || card->looks_again) && !card->moved) card->placed = false;
    card->waits = 0;
    card->slides = card->looks_again = false;
  }
  if (is_close(l) && !same_size) {
    ses_view_frame(l->ses, look_close_pixels(l), true, 0);
  } else {
    if (wide) // Another height alone leaves the stretch as it was.
      ses_view_set_pose(l->ses, own.pose);
    else
      show_stretch(l);
    if (same_size && (own.chosen == chosen || !chosen)) return;
    show_chosen_since(l, wide ? &own : &l->home);
    spfx_rect r, s = l->scene;
    bool there =
        look_chosen_rect(l, &r) && r.x < s.x + s.w && s.x < r.x + r.w && r.y < s.y + s.h && s.y < r.y + r.h;
    if (canvas && l->sides.sheet && there) show_chosen_at_once(l);
  }
  if (!canvas) return;
  l->sheet_for = chosen;
  l->sheet_for_open = l->sheet_open;
}

// Also while a panel comes or goes at the side: then the same stretch stays in view.
static void fit_view(look *l) {
  if (ses_play_state(l->ses) != SES_EDITING || l->scene.w <= 0) return;
  if (l->refit) {
    if (l->built_way != l->way) return;
    l->refit = false;
    const look_view was = l->shown;
    if (was.width > 0) {
      bool moved = !same_pose(&was, &l->fitted);
      if (moved)
        l->home = was;
      else if (was.width != l->fitted.width)
        same_home_as(l, &was);
      if (moved) { // By somebody.
        memset(l->views, 0, sizeof(l->views));
        l->views[was.way] = was;
      }
      if (was.way != l->way) {
        show_in_other(l);
      } else {
        // The panel takes its room from what this arrangement showed, whatever it was in the one before.
        if (l->home.way != l->way) same_home_as(l, &was);
        show_stretch(l);
        if (was.width != l->scene.w)
          l->card.looks_again = true; // Not if it only went and came during a game.
      }
      l->fitted = view_now(l);
      spfx_ui_invalidate(l->ui, l->screen);
    }
  }
  l->views[l->way] = l->shown = view_now(l);
}

static bool same_rect(spfx_rect a, spfx_rect b) {
  return fabsf(a.x - b.x) + fabsf(a.y - b.y) + fabsf(a.w - b.w) + fabsf(a.h - b.h) < 0.01f;
}

bool look_show_scene(look *l) {
  spfx_rect scene = spfx_ui_rect_of(l->ui, l->scene_box);
  bool moved = !same_rect(scene, l->scene);
  l->scene = scene;
  if (l->built_way == l->way) l->settling = 0;
  if (scene.w <= 0 || scene.h <= 0) return moved;
  ses_view_set_rect(l->ses, look_scene_pixels(l));
  fit_view(l);
  // A flat scene has its grid over the pictures, which would hide the one behind them (scene.c).
  bool deep = ses_view_get_mode(l->ses) == SES_VIEW_3D;
  ses_view_set_grid(l->ses, (l->grid || look_steps_show(l)) && deep, (spfx_color){1, 1, 1, 0.10f});
  ses_view_draw(l->ses);
  return moved;
}
