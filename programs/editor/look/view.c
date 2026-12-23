// What each arrangement shows of the scene, and what becomes of it when the arrangement changes.
#include "look/parts.h"

#include <math.h>
#include <string.h>

static look_view view_now(const look *l) {
  return (look_view){.pose = ses_view_pose(l->ses),
                     .mode = ses_view_get_mode(l->ses),
                     .width = l->scene.w,
                     .height = l->scene.h,
                     .scene_at = look_scene_pixels(l),
                     .free = look_free_pixels(l),
                     .way = l->way,
                     .scene = ses_scene(l->ses),
                     .chosen = look_chosen_key(l)};
}

// To the last bit: whoever moves the view changes at least one of them.
static bool same_pose(const look_view *a, const look_view *b) {
  return a->mode == b->mode && a->scene.value == b->scene.value &&
         memcmp(&a->pose, &b->pose, sizeof(a->pose)) == 0;
}

static bool same_rect(spfx_rect a, spfx_rect b) {
  return fabsf(a.x - b.x) + fabsf(a.y - b.y) + fabsf(a.w - b.w) + fabsf(a.h - b.h) < 0.01f;
}

// How much of two stretches is the same.
static float shared(float a, float a_size, float b, float b_size) {
  return fmaxf(fminf(a + a_size, b + b_size) - fmaxf(a, b), 0);
}

// Whether what is chosen can be seen in a view, from now or from before: half of it, or as much as fills an
// eighth of the free part. A sky or the ground never fits, and moving to its middle would only lose what
// somebody was looking at. From under the sheet a thing comes out altogether, if there is room for it.
static bool sees_chosen(const look *l, const look_view *view) {
  spfx_rect r, free = view->free;
  if (!ses_view_measure(l->ses, &view->pose, view->scene_at, &r))
    return look_nowhere(l); // The light of those shows where the view is now.
  float w = fmaxf(r.w, 1), h = fmaxf(r.h, 1);
  if (l->sheet_shows && w <= free.w && h <= free.h) return false;
  float seen = shared(r.x, w, free.x, free.w) * shared(r.y, h, free.y, free.h);
  return seen >= w * h / 2 || seen >= free.w * free.h / 8;
}

bool look_sees_chosen(look *l) {
  const look_view now = view_now(l);
  return sees_chosen(l, &now);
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

// Only the panels or the window have another size, so what was close still is, and what was chosen since is
// still to be shown in the other arrangements.
static void same_home_as(look *l, const look_view *view) {
  uint64_t thing = l->close.chosen, chosen = l->home.chosen;
  if (still_close(l)) l->close = *view;
  l->close.chosen = thing;
  l->home = *view;
  l->home.chosen = chosen;
}

// How far something from `low` to `high` has to move so that it lies between 0 and `room`.
static float way_into(float low, float high, float room) {
  if (high - low > room) return 0; // It never fits.
  return low < 0 ? -low : high > room ? room - high : 0;
}

#define SUBJECT_ROOM 48.0f // Points around the thing in question: enough to see what it stands on.

// Moves the view so that something, in points, lies in the part that nothing covers.
static void move_into(look *l, spfx_rect thing) {
  float k = look_pixels_per_point(l);
  const spfx_rect free = look_free_pixels(l);
  const float room = SUBJECT_ROOM;
  spfx_vec2 by = {way_into(thing.x - room - free.x / k, thing.x + thing.w + room - free.x / k, free.w / k),
                  way_into(thing.y - room - free.y / k, thing.y + thing.h + room - free.y / k, free.h / k)};
  if (by.x == 0 && by.y == 0) return;
  ses_view_set_pose(l->ses, ses_view_shifted(l->ses, ses_view_pose(l->ses), (spfx_vec2){by.x * k, by.y * k}));
}

// With depth the scene keeps its size in another window, and what lies at the side would be cut off.
static void keep_chosen(look *l) {
  if (!l->chosen_count || !sees_chosen(l, &l->home)) return;
  float k = look_pixels_per_point(l);
  ses_pose pose = ses_view_pose(l->ses);
  spfx_rect r;
  if (!ses_view_measure(l->ses, &pose, look_scene_pixels(l), &r)) return;
  move_into(l, (spfx_rect){r.x / k, r.y / k, r.w / k, r.h / k});
}

// The same stretch of the scene as at home, in a scene of another size. What the work is about stays in the
// part that nothing covers, if it was in view. In a flat scene it gets smaller if all of it was and no longer
// fits.
static void show_stretch(look *l) {
  const look_view *home = &l->home;
  bool flat = home->mode == SES_VIEW_2D;
  ses_pose to = home->pose;
  if (flat) to.zoom *= l->scene.w / home->width;
  ses_view_set_pose(l->ses, to);
  if (l->way == home->way && l->scene.w == home->width) return;
  if (!flat) {
    keep_chosen(l);
    return;
  }
  float k = look_pixels_per_point(l), high = home->height * l->scene.w / home->width;
  spfx_rect r, scene = l->scene, free = look_free_pixels(l);
  free = (spfx_rect){free.x / k, free.y / k, free.w / k, free.h / k};
  spfx_vec2 middle = {scene.x + scene.w / 2, scene.y + scene.h / 2}, most = {scene.w, high};
  if (!look_subject_rect(l, most, &r)) return;
  float x = fabsf(r.x + r.w / 2 - middle.x), y = fabsf(r.y + r.h / 2 - middle.y);
  if (x > scene.w / 2 || y > high / 2) return; // It wasn't.
  float fits = free.h - 2 * SUBJECT_ROOM;
  if (free.h < high && y + r.h / 2 <= high / 2 && r.h > fits && fits > 0) {
    to.zoom *= fits / r.h;
    ses_view_set_pose(l->ses, to);
    if (!look_subject_rect(l, most, &r)) return;
  }
  move_into(l, r);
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

// What was chosen since `before` comes into view, and what was in view in the arrangement that somebody
// `left` stays there. If that takes a movement, it is the view from now on: else a panel at the side would
// bring back the one without it. If not, what F brought close still is.
static void show_chosen_since(look *l, const look_view *before, const look_view *left) {
  uint64_t chosen = look_chosen_key(l);
  if (!chosen || (chosen == before->chosen && !sees_chosen(l, left))) return;
  const look_view was = view_now(l);
  show_chosen_at_once(l);
  const look_view now = view_now(l);
  if (!same_pose(&was, &now)) l->home = now;
}

// Where all of what is chosen would be in a view. It is somewhere else once somebody has moved it.
static spfx_rect where_chosen(const look *l, const look_view *view) {
  spfx_rect r;
  return ses_view_measure(l->ses, &view->pose, view->scene_at, &r) ? r : (spfx_rect){0};
}

// Every arrangement has its own view of what somebody last chose to see: a thing that F brought close is
// brought close there too, and anything else is the same stretch of the scene. It keeps that view until the
// view is moved in one of them, so going back changes nothing.
static void show_in_other(look *l, const look_view *left) {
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
    l->home = l->close = view_now(l); // A panel at the side leaves what is shown now.
  } else {
    if (wide) // Another height alone leaves the stretch as it was.
      ses_view_set_pose(l->ses, own.pose);
    else
      show_stretch(l);
    if (same_size && (!chosen || (own.chosen == chosen && same_rect(own.thing, where_chosen(l, &own)))))
      return;
    show_chosen_since(l, wide ? &own : &l->home, left);
    spfx_rect r, s = l->scene;
    bool there =
        look_chosen_rect(l, &r) && r.x < s.x + s.w && s.x < r.x + r.w && r.y < s.y + s.h && s.y < r.y + r.h;
    if (canvas && l->sides.sheet && there) show_chosen_at_once(l);
  }
  if (!canvas) return;
  l->sheet_for = chosen;
  l->sheet_for_open = l->sheet_open;
}

// Also while a panel comes or goes at the side: then the same stretch stays in view. `pose` is where the
// camera was about to be before the scene got its new place, which somebody may have asked for since the last
// frame.
static void fit_view(look *l, const ses_pose *pose) {
  if (ses_play_state(l->ses) != SES_EDITING || l->scene.w <= 0) return;
  if (l->refit) {
    if (l->built_way != l->way) return;
    l->refit = false;
    look_view was = l->shown;
    if (was.scene.value == ses_scene(l->ses).value && was.mode == ses_view_get_mode(l->ses)) was.pose = *pose;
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
        l->views[was.way].thing = where_chosen(l, &was);
        show_in_other(l, &was);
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

bool look_show_scene(look *l) {
  spfx_rect scene = spfx_ui_rect_of(l->ui, l->scene_box);
  bool moved = !same_rect(scene, l->scene);
  l->scene = scene;
  if (l->built_way == l->way) l->settling = 0;
  if (scene.w <= 0 || scene.h <= 0) return moved;
  const ses_pose pose = ses_view_pose(l->ses);
  ses_view_set_rect(l->ses, look_scene_pixels(l));
  fit_view(l, &pose);
  // A flat scene has its grid over the pictures, which would hide the one behind them (scene.c).
  bool deep = ses_view_get_mode(l->ses) == SES_VIEW_3D;
  ses_view_set_grid(l->ses, (l->grid || look_steps_show(l)) && deep, (spfx_color){1, 1, 1, 0.10f});
  ses_view_draw(l->ses);
  return moved;
}
