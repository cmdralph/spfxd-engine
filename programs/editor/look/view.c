// What each arrangement shows of the scene, and what becomes of it when the arrangement, the panels at its
// sides or the depth change. The view follows one thing. Where a change ends is worked out once, from the
// view that somebody left: first what has to hold of the new view, then the first of several views of which
// it does. A panel that slides only takes it there.
#include "look/parts.h"

#include <math.h>
#include <string.h>

// Where something is in a view, also in one from before. `about` is a thing, or NULL for all that is chosen.
static bool measure(const look *l, const ses_item *about, const look_view *view, ses_measure *out) {
  return ses_view_measure(l->ses, about, &view->pose, view->scene_at, view->free, out);
}

// Zero: nowhere.
static spfx_rect where(const look *l, const ses_item *about, const look_view *view) {
  ses_measure m;
  return measure(l, about, view, &m) ? m.bounds : (spfx_rect){0};
}

static uint8_t place_of(const look *l) {
  if (l->way != LOOK_CANVAS) return (uint8_t)(l->way + LOOK_PLACES - LOOK_WAYS);
  return (uint8_t)((l->sides.left > 0) + 2 * (l->sides.right > 0));
}

static look_view view_now(const look *l) {
  look_view now = {.pose = ses_view_pose(l->ses),
                   .mode = ses_view_get_mode(l->ses),
                   .width = l->scene.w,
                   .height = l->scene.h,
                   .scene_at = look_scene_pixels(l),
                   .free = look_free_pixels(l),
                   .way = l->way,
                   .place = place_of(l),
                   .scene = ses_scene(l->ses),
                   .chosen = look_chosen_key(l),
                   .choice = l->choice};
  const ses_item player = ses_player(l->ses);
  now.thing = ses_place_of(l->ses, NULL);
  now.player = ses_place_of(l->ses, &player);
  return now;
}

// A view that might come, which the camera has to reach.
static look_view posed(const look *l, const look_view *view, ses_pose pose) {
  const ses_feel *feel = ses_view_feel(l->ses);
  look_view out = *view;
  pose.zoom = fminf(fmaxf(pose.zoom, feel->zoom_min), feel->zoom_max);
  pose.distance = fminf(fmaxf(pose.distance, feel->distance_min), feel->distance_max);
  out.pose = pose;
  return out;
}

static bool same_scene(const look_view *a, const look_view *b) {
  return a->mode == b->mode && a->scene.value == b->scene.value;
}

// To the last bit: whoever moves the view changes at least one of them.
static bool same_pose(const ses_pose *a, const ses_pose *b) {
  return memcmp(a, b, sizeof(*a)) == 0;
}

static bool same_rect(spfx_rect a, spfx_rect b) {
  return fabsf(a.x - b.x) + fabsf(a.y - b.y) + fabsf(a.w - b.w) + fabsf(a.h - b.h) < 0.01f;
}

// All views from before are in the pixels of the screen that the window was on.
static void follow_screen(look *l) {
  float scale = look_pixels_per_point(l), by = l->scale > 0 ? scale / l->scale : 1;
  l->scale = scale;
  if (by == 1) return;
  look_view *others[] = {&l->shown, &l->home, &l->slide.from, &l->slide.to, &l->unturned, &l->lifted.home};
  for (size_t i = 0; i < LOOK_COUNT(others) + LOOK_PLACES; i++) {
    look_view *v = i < LOOK_PLACES ? &l->views[i] : others[i - LOOK_PLACES];
    spfx_rect *all[] = {&v->scene_at, &v->free};
    for (size_t k = 0; k < LOOK_COUNT(all); k++)
      *all[k] = (spfx_rect){all[k]->x * by, all[k]->y * by, all[k]->w * by, all[k]->h * by};
  }
}

// ---- What is in view ----

// How much of two stretches is the same.
static float shared(float a, float a_size, float b, float b_size) {
  return fmaxf(fminf(a + a_size, b + b_size) - fmaxf(a, b), 0);
}

typedef struct sight { // Zeroed: it is nowhere.
  bool somewhere;
  float part; // Of what the free part of the view could show of it at once, 0 to 1.
  bool seen;  // Half of it, or half of what fits of something long, or so much as fills an eighth of the free
              // part.
  bool some;  // More than a trace of it: a fiftieth of it, or so much as fills a thousandth of the free part.
  bool near;  // Some of it is in the scene, perhaps under something.
  bool fits;  // Into the free part.
  bool large; // More than twice as wide or high as that, like the ground, or in parts with much between them.
  bool middle; // Its middle is in the free part.
  bool behind; // Some of it is behind the camera.
} sight;

// A sky or the ground never fits, and moving to its middle would only lose what somebody was looking at.
static sight sight_of(const look *l, const ses_item *about, const look_view *view) {
  ses_measure m = {0};
  if (!measure(l, about, view, &m)) return (sight){.behind = m.behind};
  const spfx_rect r = m.bounds, free = view->free, s = view->scene_at;
  float w = fmaxf(r.w, 1), h = fmaxf(r.h, 1), most = free.w * free.h;
  float seen = shared(r.x, w, free.x, free.w) * shared(r.y, h, free.y, free.h);
  bool line = m.area < 1;                             // As a picture seen from its edge.
  float inside = line ? seen : fminf(m.inside, seen); // Its parts may lie over each other.
  float share = inside > 0 ? seen / (fminf(w, free.w) * fminf(h, free.h)) : 0; // Not of what is between them.
  bool fits = w <= free.w && h <= free.h;
  bool whole = share >= 0.5f && inside >= seen / 2; // Like a long wall, and not like scattered coins.
  return (sight){.somewhere = true,
                 .part = share,
                 .seen = inside >= (line ? w * h : m.area) / 2 || inside >= most / 8 || whole,
                 .some = inside > 0 && (inside >= m.area / 50 || inside >= most / 1000),
                 .near = shared(r.x, w, s.x, s.w) * shared(r.y, h, s.y, s.h) > 0,
                 .fits = fits,
                 .large = !fits && (w > 2 * free.w || h > 2 * free.h || (!line && m.area < w * h / 8)),
                 .middle =
                     shared(r.x + w / 2, 1, free.x, free.w) * shared(r.y + h / 2, 1, free.y, free.h) > 0,
                 .behind = m.behind};
}

bool look_sees_chosen(look *l) {
  const look_view now = view_now(l);
  ses_measure m;
  if (!measure(l, NULL, &now, &m)) return look_nowhere(l); // The light of those shows where the view is now.
  sight is = sight_of(l, NULL, &now);
  return is.seen && !(l->sheet_shows && is.fits); // From under the sheet it comes out altogether.
}

static bool is_further(const look_view *view, const ses_pose *than) {
  return view->mode == SES_VIEW_3D ? view->pose.distance > than->distance : view->pose.zoom < than->zoom;
}

// Brings something into the free part without another zoom. It steps back only if it wouldn't be in view
// then.
static ses_pose brought(const look *l, const ses_item *about, const look_view *from) {
  const look_view near = posed(l, from, ses_view_framed(l->ses, about, from->pose, from->free, false));
  if (sight_of(l, about, &near).seen) return near.pose;
  const look_view far = posed(l, from, ses_view_framed(l->ses, about, from->pose, from->free, true));
  if (!is_further(&far, &near.pose)) return near.pose;
  // What reached behind the camera can't be placed well from there. In front of it, the old distance may do.
  ses_pose nearer = far.pose;
  nearer.zoom = from->pose.zoom;
  nearer.distance = from->pose.distance;
  const look_view again = posed(l, from, ses_view_framed(l->ses, about, nearer, from->free, false));
  return sight_of(l, about, &again).seen ? again.pose : far.pose;
}

// How far something from `low` to `high` has to move so that it lies between 0 and `room`, with some room
// around it if there is any. If it is longer than that, so that it fills as much of it as is asked for.
static float way_into(float low, float high, float room, float around, float fill) {
  float spare = room - (high - low), least = room * fill;
  if (spare < 0) return low > room - least ? room - least - low : high < least ? least - high : 0;
  around = fminf(around, spare / 2);
  return low < around ? around - low : high > room - around ? room - around - high : 0;
}

#define SUBJECT_ROOM 48.0f // Points around the thing in question: enough to see what it stands on.

// By the shortest way into the free part. What is too large for that, as the soil, fills so much of it. More
// than 1: its upper or lower edge goes on past the other side.
static ses_pose moved_in(const look *l, const ses_item *thing, const look_view *view, float fill) {
  const spfx_rect free = view->free, r = where(l, thing, view);
  const float around = SUBJECT_ROOM * look_pixels_per_point(l);
  spfx_vec2 by = {way_into(r.x - free.x, r.x + r.w - free.x, free.w, around, fminf(fill, 1)),
                  way_into(r.y - free.y, r.y + r.h - free.y, free.h, around, fill)};
  return by.x != 0 || by.y != 0 ? ses_view_shifted(l->ses, thing, view->pose, by) : view->pose;
}

// The same for something too large, but no further than until it counts as in view: so that what stands on
// the soil is still there. On a slope or turned to the side only a corner of it may be where its upper edge
// is, and the rest lies further down.
static look_view moved_a_little(const look *l, const ses_item *thing, const look_view *view) {
  const float most = fminf(where(l, thing, view).h / view->free.h, 40);
  float fill = 0.55f, less = 0;
  look_view to = posed(l, view, moved_in(l, thing, view, fill));
  while (!sight_of(l, thing, &to).seen && fill < most) {
    less = fill;
    fill *= 1.15f;
    to = posed(l, view, moved_in(l, thing, view, fill));
  }
  if (less == 0 || !sight_of(l, thing, &to).seen) return to;
  for (int i = 0; i < 4; i++) {
    const float half = (less + fill) / 2;
    const look_view closer = posed(l, view, moved_in(l, thing, view, half));
    if (sight_of(l, thing, &closer).seen)
      fill = half, to = closer;
    else
      less = half;
  }
  return to;
}

// Straight into view. Of something as large as the soil no more comes in than counts as in view, if the
// player would go for the rest and stays for that: what stands on it is still there then.
void look_bring_chosen(look *l, float seconds) {
  const look_view now = view_now(l);
  const sight is = sight_of(l, NULL, &now);
  const ses_item player = ses_player(l->ses);
  look_view to = posed(l, &now, brought(l, NULL, &now));
  if (is.near && !is.fits &&
      (is.large || (sight_of(l, &player, &now).near && !sight_of(l, &player, &to).seen))) {
    const look_view up = moved_a_little(l, NULL, &now);
    if (sight_of(l, NULL, &up).seen && (is.large || sight_of(l, &player, &up).seen)) to = up;
  }
  ses_view_go(l->ses, to.pose, seconds);
}

static void put_box(look *l, spfx_rect box) {
  l->scene = box;
  ses_view_set_rect(l->ses, look_scene_pixels(l));
}

// ---- What somebody chose to see ----

// Whether something else is chosen than in a view from before, or it has been moved since.
static bool is_new_in(const look *l, const look_view *view) {
  const uint64_t chosen = look_chosen_key(l);
  if (!chosen || view->chosen != chosen) return chosen != 0;
  const ses_place now = ses_place_of(l->ses, NULL);
  return !ses_same_place(&view->thing, &now);
}

// Somebody has moved the view, so the other arrangements forget theirs. `close`: see look.close.
static void moved_to(look *l, const look_view *view, uint64_t close) {
  memset(l->views, 0, sizeof(l->views));
  l->home = *view;
  l->close = close;
  l->since = false;
  l->unturned = (look_view){0};
  l->lifted = (look_lifted){0};
}

// The same place in the scene, only by another arrangement or in a window of another size.
static void still_at(look *l, const look_view *view) {
  l->since |= is_new_in(l, &l->home);
  l->home = *view;
}

// A panel on its way goes on, and the view ends as if that had been at its place already.
void look_come_close(look *l, float seconds) {
  const spfx_rect here = l->scene;
  if (l->slide.on) put_box(l, l->slide.rest);
  ses_view_frame(l->ses, look_close_pixels(l), true, seconds);
  const look_view close = view_now(l);
  put_box(l, here);
  moved_to(l, &close, look_chosen_key(l));
  l->shown = view_now(l);
  l->slide.on = false;
}

// Nobody moves the view by that, so what F brought close still is, and D still leads back.
void look_uncover_chosen(look *l) {
  const look_view before = view_now(l), home = l->home;
  const bool since = l->since;
  const look_lifted lifted = l->lifted;
  const bool still = same_pose(&before.pose, &l->shown.pose); // Unless somebody has moved it just now.
  const look_view unturned = still ? l->unturned : (look_view){0};
  const uint64_t close = still ? l->close : 0;
  look_show_chosen(l);
  const look_view after = view_now(l);
  if (same_pose(&before.pose, &after.pose)) return;
  moved_to(l, &after, close);
  l->unturned = unturned;
  l->shown = after;
  if (l->way != LOOK_CANVAS || !l->sides.sheet) return;
  const bool again = still && same_pose(&before.pose, &lifted.to) && !is_new_in(l, &lifted.from);
  l->lifted =
      again ? lifted : (look_lifted){.from = before, .home = home, .width = l->room.width, .since = since};
  l->lifted.to = after.pose;
}

// A wider window has no sheet, so the view goes back, unless somebody has moved it or what is chosen since.
static bool put_back(look *l, const look_view *left) {
  const look_lifted was = l->lifted;
  if (was.width <= 0 || (l->way == LOOK_CANVAS && l->sides.sheet)) return false;
  l->lifted = (look_lifted){0};
  if (l->way != LOOK_CANVAS || left->way != LOOK_CANVAS || !same_pose(&left->pose, &was.to) ||
      is_new_in(l, &was.from))
    return false;
  ses_view_set_pose(l->ses, was.from.pose);
  l->home = was.home;
  l->since = was.since;
  l->home.width *= l->room.width / was.width;
  l->sheet_for = 0; // So the next one moves it again.
  return true;
}

// ---- What the view follows ----

// One thing, and never two: there may be no view that shows both.
typedef struct followed {
  enum { NOBODY, CHOSEN, PLAYER } who;
  ses_item player;
} followed;

static const ses_item *about(const followed *f) {
  return f->who == PLAYER ? &f->player : NULL;
}

// The work is about what is chosen. Beside something as large as the ground, or without anything chosen that
// can be seen, it is about the one who is played. What was chosen or moved since somebody last moved the view
// may be out of view: another arrangement shows it. But of what is partly in view, as the soil at the lower
// edge, somebody has seen where it is, and the view doesn't leave the player for it.
static followed followed_in(const look *l, const look_view *left, bool other) {
  followed f = {.player = ses_player(l->ses)};
  sight chosen = sight_of(l, NULL, left);
  bool since = (chosen.somewhere || chosen.behind) && (l->since || is_new_in(l, &l->home));
  bool found = since && other && !chosen.some;
  // Beside the camera anything looks large, so it's judged in front of it, and in the box that the view had.
  if (found && left->mode == SES_VIEW_3D) {
    ses_view_set_rect(l->ses, left->scene_at);
    const look_view there = posed(l, left, brought(l, NULL, left));
    ses_view_set_rect(l->ses, look_scene_pixels(l));
    chosen.large = sight_of(l, NULL, &there).large;
  }
  if ((chosen.seen || found) && !chosen.large)
    f.who = CHOSEN;
  else if (sight_of(l, &f.player, left).seen)
    f.who = PLAYER;
  else if (chosen.seen || found || (since && chosen.some))
    f.who = CHOSEN;
  return f;
}

// Whether what is followed is still where it was in a view from before, and nobody has pointed at it since.
static bool is_as_in(const look *l, const look_view *view, const followed *f) {
  if (f->who == NOBODY) return true;
  if (f->who == CHOSEN) return view->choice == l->choice && !is_new_in(l, view);
  const ses_place now = ses_place_of(l->ses, &f->player);
  return ses_same_place(&view->player, &now);
}

// ---- What has to hold ----

typedef struct need {
  const ses_item *about; // NULL: what is chosen.
  bool seen;
  float part;      // At least so much of it is in view (sight.part), if it `fits`.
  bool wide, high; // It isn't cut off at the sides, or not at the top and bottom.
  bool fits;
  bool before; // It was in view as a whole, so none of it may be behind the camera.
} need;

#define ALL 0.998f // Of it, by sight.part, that is whole but for rounding.

// Nobody sees that so many pixels of it are missing at a side, and it would jump for them.
static float unseen_cut(const look *l, spfx_rect r) {
  return 2 * look_pixels_per_point(l) + fmaxf(r.w, r.h) / 100;
}

static bool looks_whole(const look *l, const ses_measure *m, spfx_rect free) {
  const spfx_rect r = m->bounds;
  const float cut = fmaxf(fmaxf(free.x - r.x, r.x + r.w - free.x - free.w),
                          fmaxf(free.y - r.y, r.y + r.h - free.y - free.h));
  return !m->behind && cut <= unseen_cut(l, r) && m->inside >= m->area * 0.98f;
}

// As much of it as there was in a view from before. A flat scene shows the same stretch from left to right in
// every arrangement, so there it gets no narrower. With another depth, what was cut off anyway may be so a
// little more: it looks different then, and staying in its place matters more.
static need need_as_in(const look *l, const followed *f, const look_view *view, bool turns) {
  need n = {.about = about(f), .seen = !turns};
  ses_measure m;
  if (!measure(l, n.about, view, &m)) return n;
  const sight was = sight_of(l, n.about, view);
  n.seen |= was.seen; // Another depth fetches nothing that was hardly in view.
  const spfx_rect r = m.bounds, s = view->scene_at;
  const float cut = unseen_cut(l, r);
  const bool all = looks_whole(l, &m, view->free);
  n.part = all ? 1 : turns && was.part < ALL ? 0 : was.part;
  n.fits = was.fits || all;
  n.before = all;
  n.wide = (turns || view->mode == SES_VIEW_3D) && n.fits && r.x >= s.x - cut && r.x + r.w <= s.x + s.w + cut;
  n.high = n.fits && r.y >= s.y - cut && r.y + r.h <= s.y + s.h + cut;
  return n;
}

// Whether it has no room for what has to be in view of it.
static bool is_too_large(const look *l, const need *n, const look_view *view) {
  ses_measure m = {0};
  const bool any = measure(l, n->about, view, &m);
  if (n->before && m.behind) return true;
  const float cut = any ? unseen_cut(l, m.bounds) : 0;
  return any &&
         ((n->wide && m.bounds.w > view->free.w + cut) || (n->high && m.bounds.h > view->free.h + cut));
}

static bool holds(const look *l, const need *n, const look_view *view) {
  const sight is = sight_of(l, n->about, view);
  if ((n->seen && !is.seen) || is_too_large(l, n, view)) return false;
  if (!is.fits && (!n->fits || n->part < ALL)) return true;
  if (n->part < ALL) return is.part >= n->part - 0.01f;
  ses_measure m;
  return measure(l, n->about, view, &m) && looks_whole(l, &m, view->free);
}

// ---- Where a change ends ----

static spfx_vec2 middle_of(spfx_rect r) {
  return (spfx_vec2){r.x + r.w / 2, r.y + r.h / 2};
}

// From another distance, with the middle of something at the same place on the screen.
static look_view from_afar(const look *l, const ses_item *about, const look_view *view, spfx_vec2 at,
                           float times) {
  ses_pose pose = view->pose;
  pose.zoom /= times;
  pose.distance *= times;
  look_view to = posed(l, view, pose);
  for (int i = 0; i < 3; i++) {
    const spfx_vec2 is = middle_of(where(l, about, &to));
    to.pose = ses_view_shifted(l->ses, about, to.pose, (spfx_vec2){at.x - is.x, at.y - is.y});
  }
  return to;
}

// The nearest place, up to so many times as far away, from where it has room in the free part of `view`. Size
// goes with distance only where the camera isn't close, so it is searched for.
static bool has_room_from(const look *l, const need *n, const look_view *view, spfx_vec2 at, float far,
                          ses_pose *out) {
  look_view to = from_afar(l, n->about, view, at, far);
  if (is_too_large(l, n, &to)) return false;
  *out = to.pose;
  float near = 1;
  for (int i = 0; i < 10 && far > near * 1.01f; i++) {
    const float between = sqrtf(near * far);
    to = from_afar(l, n->about, view, at, between);
    if (is_too_large(l, n, &to))
      near = between;
    else
      far = between, *out = to.pose;
  }
  return true;
}

// Further away, so that it has room again, with its middle where it was, and with some room around it if it
// can have that. F's place shows anything that has room at all.
static ses_pose made_smaller(const look *l, const need *n, const look_view *view) {
  const spfx_rect free = view->free, r = where(l, n->about, view);
  const float around = 2 * SUBJECT_ROOM * look_pixels_per_point(l);
  const look_view most = posed(l, view, ses_view_framed(l->ses, n->about, view->pose, free, true));
  if (view->mode == SES_VIEW_2D && !is_further(&most, &view->pose)) return view->pose;
  look_view roomy = *view;
  roomy.free.w = fmaxf(free.w - around, free.w / 2);
  roomy.free.h = fmaxf(free.h - around, free.h / 2);
  if (view->mode == SES_VIEW_2D) {
    const float w = n->wide ? r.w / roomy.free.w : 1, h = n->high ? r.h / roomy.free.h : 1;
    return from_afar(l, n->about, view, middle_of(r), fmaxf(fmaxf(w, h), 1)).pose;
  }
  // What reaches behind the camera has no middle on the screen, and what stands beside it may have it far
  // outside of the view. Both come into the middle of the free part.
  const sight was = sight_of(l, n->about, view);
  const spfx_vec2 at = was.middle && !was.behind ? middle_of(r) : middle_of(free);
  // The distance is measured to the middle of the view, which may lie far behind the thing.
  const spfx_rect f = where(l, n->about, &most);
  const float far =
      fmaxf(most.pose.distance / view->pose.distance, fmaxf(r.w / fmaxf(f.w, 1), r.h / fmaxf(f.h, 1)));
  ses_pose found;
  if (has_room_from(l, n, &roomy, at, far, &found)) return found;
  return is_too_large(l, n, &most) ? view->pose : most.pose;
}

// How much of what has to be seen is, to choose between views of which none shows all of it.
static float worth(const look *l, const need *n, const look_view *view) {
  ses_measure m = {0};
  if (!measure(l, n->about, view, &m)) return 0;
  const float part = m.inside / fmaxf(m.area, 1);
  return n->before && m.behind ? part / 2 : part;
}

// Whether it looks no larger than in another view. With depth the distance alone doesn't say so.
static bool is_no_larger(const look *l, const need *n, const look_view *view, const look_view *than) {
  if (view->mode == SES_VIEW_2D) return !is_further(than, &view->pose);
  if (sight_of(l, n->about, than).behind) return true;
  const spfx_rect is = where(l, n->about, view), was = where(l, n->about, than);
  return is.w <= was.w * 1.01f && is.h <= was.h * 1.01f;
}

// From a view of which something may not hold to the nearest one of which it does: that one itself, or moved
// the shortest way, or straight to the thing, or further away. If it holds of none, to the best of them.
static ses_pose nearest(const look *l, const need *n, const look_view *start) {
  if (holds(l, n, start)) return start->pose;
  look_view to = moved_a_little(l, n->about, start);
  if (!sight_of(l, n->about, start).fits && holds(l, n, &to)) return to.pose;
  const look_view there = posed(l, start, brought(l, n->about, start));
  look_view best = *start;
  float most = -1;
  to = *start;
  if (is_too_large(l, n, &to)) {
    if (!is_further(&there, &start->pose) && holds(l, n, &there)) return there.pose;
    to.pose = made_smaller(l, n, &to);
  }
  if (!sight_of(l, n->about, &to).near) to.pose = brought(l, n->about, &to);
  for (int i = 0; i < 10; i++) { // With depth one step isn't exact, and in another place it may look larger.
    if (i == 8) to = there;
    if (i == 9) to.pose = ses_view_framed(l->ses, n->about, start->pose, start->free, true);
    if (i == 9 && !is_no_larger(l, n, &to, &there)) break;
    if (holds(l, n, &to)) return to.pose;
    const float is = worth(l, n, &to);
    if (is > most + 0.01f) best = to, most = is; // The one that is less of a change, if they are as good.
    if (i < 7) to.pose = is_too_large(l, n, &to) ? made_smaller(l, n, &to) : moved_in(l, n->about, &to, 1);
  }
  return best.pose;
}

// The same stretch of the scene as in a view from before, in a scene of another width.
static ses_pose stretch_of(const look *l, const look_view *view) {
  ses_pose to = view->pose;
  if (view->mode == SES_VIEW_2D) to.zoom *= l->scene.w / view->width;
  return to;
}

// Every arrangement, and Canvas with every set of panels, has its own view of what somebody last chose to
// see. It keeps that until somebody moves the view in one of them, so going back changes nothing, unless what
// is followed was chosen or moved since. One that has none yet shows the same stretch of the scene, or what F
// brought close as F would here. A panel leaves the stretch that F showed.
static void show_place(look *l, const look_view *left, bool other) {
  const look_view own = l->views[place_of(l)], now = view_now(l);
  bool wide = own.width > 0 && own.width == l->scene.w; // Another height alone leaves the stretch as it was.
  if (other && l->close && l->close == look_chosen_key(l) && !(wide && own.height == l->scene.h)) {
    ses_view_frame(l->ses, look_close_pixels(l), true, 0);
    return;
  }
  followed f = followed_in(l, left, other);
  bool as_before = wide && is_as_in(l, &own, &f);
  const look_view start = posed(l, &now, as_before ? own.pose : stretch_of(l, &l->home));
  ses_view_set_pose(l->ses, start.pose);
  // Exactly the old one, unless a sheet lies over a part of it by now. A panel at the side, which is still on
  // its way out here, doesn't count.
  if (as_before && fabsf(own.free.h - now.free.h) < 0.01f) return;
  const sight chosen = sight_of(l, NULL, &start);
  bool sheet = other && l->way == LOOK_CANVAS && l->sides.sheet;
  bool under = sheet && f.who != PLAYER && chosen.near && chosen.fits;
  if (under) f.who = CHOSEN; // What is chosen stands above the sheet.
  if (f.who == NOBODY) return;
  bool at_home = sight_of(l, about(&f), &l->home).seen;
  need n = need_as_in(l, &f, as_before ? &own : left, false);
  if (as_before) n.seen = sight_of(l, about(&f), &own).seen;
  if (under) n.part = 1, n.fits = n.seen = true;
  // What was moved since may be in the view that this one had, too.
  const look_view again = posed(l, &now, own.pose);
  const ses_pose to = wide && !under && holds(l, &n, &again) ? own.pose : nearest(l, &n, &start);
  ses_view_set_pose(l->ses, to);
  if (f.who != CHOSEN || at_home || same_pose(&to, &start.pose)) return;
  // It is the view from now on: else a panel at the side would bring back the one without it.
  const look_view moved = view_now(l);
  still_at(l, &moved);
  l->close = 0;
}

static void show_in_other(look *l, const look_view *left) {
  look_card *card = &l->card;
  const look_view own = l->views[place_of(l)];
  bool canvas = l->way == LOOK_CANVAS;
  bool same_size = own.width > 0 && own.width == l->scene.w && own.height == l->scene.h;
  if (canvas) { // It gets its place by the view that comes now, unless it had found one for the same view.
    if ((!same_size || card->looks_again) && !card->moved) card->placed = false;
    card->waits = 0;
    card->slides = card->looks_again = false;
  }
  show_place(l, left, true);
  if (!canvas) return;
  const look_view now = view_now(l);
  if (!same_pose(&now.pose, &own.pose) || !ses_same_place(&now.thing, &own.thing) ||
      !same_rect(now.scene_at, own.scene_at))
    look_card_check(l);
  l->sheet_for = look_chosen_key(l);
  l->sheet_for_open = l->sheet_open;
}

// ---- Panels at the sides ----

// The scene's box once no panel slides any more.
static spfx_rect box_at_rest(const look *l) {
  const look_sides *s = &l->sides;
  spfx_rect r = l->scene;
  if (l->way != LOOK_CANVAS) return r;
  r.x += s->left - s->left_now;
  r.w += s->left_now - s->left + s->right_now - s->right;
  return r;
}

// The panel takes its room from what this arrangement showed, whatever it was in the one before.
static void begin_slide(look *l, const look_view *left, spfx_rect rest) {
  look_slide *slide = &l->slide;
  if (l->home.way != l->way) still_at(l, left);
  slide->from = l->shown;
  slide->from.pose = ses_view_pose_now(l->ses);
  // All that measures goes by the box, so it stands at its last place for a moment.
  const spfx_rect here = l->scene;
  put_box(l, rest);
  slide->rest = rest;
  show_place(l, left, false);
  slide->to = view_now(l);
  put_box(l, here);
  slide->chosen = look_chosen_key(l);
  slide->on = true;
}

static float between(float a, float b, float part) {
  return a + (b - a) * part;
}

static void go_on_sliding(look *l) {
  look_slide *slide = &l->slide;
  const look_view *from = &slide->from, *to = &slide->to;
  float way = to->width - from->width, part = way != 0 ? (l->scene.w - from->width) / way : 1;
  ses_pose pose = to->pose;
  if (!l->sides.sliding && fabsf(to->width - l->scene.w) < 1) part = 1; // The box lies on whole pixels.
  if (part < 1) {
    part = fmaxf(part, 0);
    const ses_pose *a = &from->pose, *b = &to->pose;
    pose.center =
        (spfx_vec2){between(a->center.x, b->center.x, part), between(a->center.y, b->center.y, part)};
    pose.zoom = l->scene.w / between(from->width / a->zoom, to->width / b->zoom, part);
    pose.focus = (spfx_vec3){between(a->focus.x, b->focus.x, part), between(a->focus.y, b->focus.y, part),
                             between(a->focus.z, b->focus.z, part)};
    pose.distance = between(a->distance, b->distance, part);
  }
  ses_view_set_pose(l->ses, pose);
  slide->on = part < 1;
  l->card.looks_again = true;
}

// The size of the window never makes anything larger or smaller, also where it takes a panel away or brings
// it back. Only a panel that somebody pins, lets go or drags leaves the stretch of the scene as it was.
static void follow_window(look *l, const look_view *left, float width) {
  const look_room was = l->room;
  look_room *is = &l->room;
  *is = (look_room){.way = l->way,
                    .width = width,
                    .wide = l->way == LOOK_CANVAS ? l->sides.wide : width,
                    .side = {l->side[LOOK_CANVAS][0], l->side[LOOK_CANVAS][1]},
                    .pinned = {l->outline_pinned, l->card_pinned},
                    .by_hand = was.by_hand && (l->sides.sliding || width != l->scene.w)};
  for (int i = 0; i < 2; i++) is->by_hand |= was.pinned[i] != is->pinned[i] || was.side[i] != is->side[i];
  if (was.width <= 0 || was.way != l->way) return;
  float by = width / was.width;
  if (was.by_hand || is->by_hand) { // Of both only the window's part, as if the smaller panels stood there.
    const float panels = fmaxf(fminf(was.wide - was.width, is->wide - width), 0);
    by = (is->wide - panels) / (was.wide - panels);
  }
  if (by == 1) return;
  if (l->home.way != l->way) still_at(l, left);
  l->home.width *= by;
}

// ---- Each frame ----

// `asked` is where the camera was about to be before the scene got its new place: somebody may have asked for
// that since the last frame.
static void fit_view(look *l, const ses_pose *asked) {
  if (ses_play_state(l->ses) != SES_EDITING || l->scene.w <= 0) return;
  if (l->refit && l->built_way != l->way) return;
  look_view now = view_now(l);
  look_view left = l->shown;
  if (left.width <= 0 || !same_scene(&left, &now)) { // Nothing is left of what was shown before.
    l->shown = left = now;
    moved_to(l, &now, 0);
    l->slide.on = false;
  } else if (!same_pose(asked, &left.pose)) {
    left.pose = *asked;
    left.chosen = look_chosen_key(l);
    left.choice = l->choice;
    left.thing = now.thing;
    left.player = now.player;
    moved_to(l, &left, 0);
    l->slide.on = false;
  } else if (l->slide.on && left.way != l->way) {
    left = l->slide.to; // Nobody has chosen what is seen on the way.
  }
  const spfx_rect rest = box_at_rest(l);
  follow_window(l, &left, rest.w);
  if (put_back(l, &left)) {
    now = view_now(l);
    left.pose = now.pose;
  }
  bool same_width = left.width == l->scene.w && rest.w == l->scene.w, panels = left.place != now.place;
  if (panels) l->views[left.place] = left;
  if (left.way != l->way) {
    l->slide.on = false;
    show_in_other(l, &left);
    now = view_now(l);
  } else if (l->slide.on || panels || (l->refit && !same_width) || rest.w != l->scene.w) {
    if (!l->slide.on || panels || fabsf(l->slide.to.width - rest.w) > 0.5f ||
        l->slide.chosen != look_chosen_key(l))
      begin_slide(l, &left, rest);
    go_on_sliding(l);
    now = view_now(l);
  } else if (!same_width || left.height != l->scene.h) { // The window has another size.
    still_at(l, &now);
  }
  if (l->refit) spfx_ui_invalidate(l->ui, l->screen);
  l->refit = false;
  l->views[now.place] = l->shown = now;
}

bool look_show_scene(look *l) {
  spfx_rect scene = spfx_ui_rect_of(l->ui, l->scene_box);
  bool moved = !same_rect(scene, l->scene);
  l->scene = scene;
  if (l->built_way == l->way) l->settling = 0;
  if (scene.w <= 0 || scene.h <= 0) return moved;
  ses_pose asked = ses_view_pose(l->ses);
  const ses_pose before = ses_view_pose_now(l->ses);
  ses_view_set_rect(l->ses, look_scene_pixels(l));
  const ses_pose after = ses_view_pose_now(l->ses);
  if (!same_pose(&before, &after)) {
    asked = after; // More of the scene's pictures are there, and it got its first view anew.
    l->shown = (look_view){0};
  }
  follow_screen(l);
  fit_view(l, &asked);
  // A flat scene has its grid over the pictures, which would hide the one behind them (scene.c).
  bool deep = ses_view_get_mode(l->ses) == SES_VIEW_3D;
  ses_view_set_grid(l->ses, (l->grid || look_steps_show(l)) && deep, (spfx_color){1, 1, 1, 0.10f});
  ses_view_draw(l->ses);
  return moved;
}

// ---- Between 2D and 3D ----

// What is followed stays where it is, as large as it is. Without that, or if it is something large of which
// somebody looks at a part, what is in the middle stays there. The way back is the old view, also if the
// arrangement or a panel has changed it a little since: only a movement by somebody ends that. And what was
// chosen or moved since: if the old view doesn't show it, it stays where it is as well.
void look_turn(look *l) {
  if (ses_play_state(l->ses) != SES_EDITING) return;
  // A movement is over at once, and ends where it would have, also that of the view beside a panel that
  // slides.
  const ses_pose asked = ses_view_pose(l->ses);
  const bool still = same_pose(&asked, &l->shown.pose);
  const spfx_rect here = l->scene;
  if (l->slide.on && still) put_box(l, l->slide.rest);
  ses_view_set_pose(l->ses, l->slide.on && still ? stretch_of(l, &l->slide.to) : asked);
  look_view before = view_now(l);
  const look_view old = l->unturned;
  const ses_view_mode mode = before.mode == SES_VIEW_2D ? SES_VIEW_3D : SES_VIEW_2D;
  bool back = still && old.width > 0 && old.mode == mode && old.scene.value == before.scene.value;
  const followed f = followed_in(l, &before, false);
  need n = need_as_in(l, &f, &before, true);
  const sight had = sight_of(l, n.about, &before);
  if (f.who == NOBODY || (had.large && !had.middle))
    ses_view_set_mode(l->ses, mode);
  else
    ses_view_turn(l->ses, mode, n.about);
  look_view after = view_now(l);
  if (back) {
    const look_view again = posed(l, &after, stretch_of(l, &old));
    // Under a sheet that came since, the thing isn't where somebody saw it. Then it stays where it is now.
    const float covers = after.scene_at.h - after.free.h, covered = old.scene_at.h - old.free.h;
    const bool sheet = l->way == LOOK_CANVAS && l->sides.sheet && look_chosen_key(l);
    const bool under = sheet && f.who != NOBODY && covers > covered + 0.01f;
    const bool as_before = is_as_in(l, &old, &f) && !under;
    back = as_before || holds(l, &n, &again);
    if (back) ses_view_set_pose(l->ses, again.pose);
    if (as_before) { // What was cut off there may be so again.
      n = need_as_in(l, &f, &old, false);
      n.seen = sight_of(l, n.about, &old).seen;
    }
    after = view_now(l);
  }
  // Nor may a sheet have come over it since.
  bool same = back && old.width == after.width && fabsf(old.free.h - after.free.h) < 0.01f;
  if (!same && f.who != NOBODY) ses_view_set_pose(l->ses, nearest(l, &n, &after));
  after = view_now(l);
  // The frame that comes shows it by the arrangement that is built by then, from the one of the last.
  before.way = after.way = l->shown.way;
  before.place = after.place = l->shown.place;
  moved_to(l, &after, 0);
  put_box(l, here);
  if (l->shown.width > 0) {
    l->shown = view_now(l);
    l->shown.way = after.way;
    l->shown.place = after.place;
  }
  l->slide.on = false;
  l->unturned = before;
  l->card.looks_again = true; // Several things lie elsewhere beside each other now.
}
