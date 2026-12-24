// Which view shows something: how much of it is in view, what has to hold of the next one, and the nearest of
// which that does.
#include "look/view.h"

#include "look/parts.h"

#include <math.h>

// Where something is in a view, also in one from before. `about` is a thing, or NULL for all that is chosen.
static bool measure(const look *l, const ses_item *about, const look_view *view, ses_measure *out) {
  return ses_view_measure(l->ses, about, &view->pose, view->scene_at, view->free, out);
}

spfx_rect look_where(const look *l, const ses_item *about, const look_view *view) {
  ses_measure m;
  return measure(l, about, view, &m) ? m.bounds : (spfx_rect){0};
}

look_view look_posed(const look *l, const look_view *view, ses_pose pose) {
  const ses_feel *feel = ses_view_feel(l->ses);
  look_view out = *view;
  pose.zoom = fminf(fmaxf(pose.zoom, feel->zoom_min), feel->zoom_max);
  pose.distance = fminf(fmaxf(pose.distance, feel->distance_min), feel->distance_max);
  out.pose = pose;
  return out;
}

// ---- What is in view ----

// How much of two stretches is the same.
static float shared(float a, float a_size, float b, float b_size) {
  return fmaxf(fminf(a + a_size, b + b_size) - fmaxf(a, b), 0);
}

static look_sight sight_from(const ses_measure *m, const look_view *view) {
  const spfx_rect r = m->bounds, free = view->free, s = view->scene_at;
  float w = fmaxf(r.w, 1), h = fmaxf(r.h, 1), most = free.w * free.h;
  float seen = shared(r.x, w, free.x, free.w) * shared(r.y, h, free.y, free.h);
  bool line = m->area < 1;                             // As a picture seen from its edge.
  float inside = line ? seen : fminf(m->inside, seen); // Its parts may lie over each other.
  float share = inside > 0 ? seen / (fminf(w, free.w) * fminf(h, free.h)) : 0; // Not of what is between them.
  bool fits = w <= free.w && h <= free.h;
  bool whole = share >= 0.5f && inside >= seen / 2; // Like a long wall, and not like scattered coins.
  return (look_sight){.somewhere = true,
                      .part = share,
                      .seen = inside >= (line ? w * h : m->area) / 2 || inside >= most / 8 || whole,
                      .some = inside > 0 && (inside >= m->area / 50 || inside >= most / 1000),
                      .near = shared(r.x, w, s.x, s.w) * shared(r.y, h, s.y, s.h) > 0,
                      .fits = fits,
                      .large = !fits && (w > 2 * free.w || h > 2 * free.h || (!line && m->area < w * h / 8)),
                      .middle =
                          shared(r.x + w / 2, 1, free.x, free.w) * shared(r.y + h / 2, 1, free.y, free.h) > 0,
                      .behind = m->behind};
}

look_sight look_sight_of(const look *l, const ses_item *about, const look_view *view) {
  ses_measure m = {0};
  return measure(l, about, view, &m) ? sight_from(&m, view) : (look_sight){.behind = m.behind};
}

static bool is_further(const look_view *view, const ses_pose *than) {
  return view->mode == SES_VIEW_3D ? view->pose.distance > than->distance : view->pose.zoom < than->zoom;
}

ses_pose look_brought(const look *l, const ses_item *about, const look_view *from) {
  const look_view near = look_posed(l, from, ses_view_framed(l->ses, about, from->pose, from->free, false));
  if (look_sight_of(l, about, &near).seen) return near.pose;
  const look_view far = look_posed(l, from, ses_view_framed(l->ses, about, from->pose, from->free, true));
  // What lies far aside or reached behind the camera can't be placed well from there. In front of it, the old
  // distance may do.
  ses_pose nearer = far.pose;
  nearer.zoom = from->pose.zoom;
  nearer.distance = from->pose.distance;
  const look_view again = look_posed(l, from, ses_view_framed(l->ses, about, nearer, from->free, false));
  if (look_sight_of(l, about, &again).seen) return again.pose;
  return is_further(&far, &near.pose) ? far.pose : near.pose;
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
  const spfx_rect free = view->free, r = look_where(l, thing, view);
  const float around = SUBJECT_ROOM * look_pixels_per_point(l);
  spfx_vec2 by = {way_into(r.x - free.x, r.x + r.w - free.x, free.w, around, fminf(fill, 1)),
                  way_into(r.y - free.y, r.y + r.h - free.y, free.h, around, fill)};
  return by.x != 0 || by.y != 0 ? ses_view_shifted(l->ses, thing, view->pose, by) : view->pose;
}

look_view look_moved_a_little(const look *l, const ses_item *thing, const look_view *view) {
  const float most = fminf(look_where(l, thing, view).h / view->free.h, 40);
  float fill = 0.55f, less = 0;
  look_view to = look_posed(l, view, moved_in(l, thing, view, fill));
  while (!look_sight_of(l, thing, &to).seen && fill < most) {
    less = fill;
    fill *= 1.15f;
    to = look_posed(l, view, moved_in(l, thing, view, fill));
  }
  if (less == 0 || !look_sight_of(l, thing, &to).seen) return to;
  for (int i = 0; i < 4; i++) {
    const float half = (less + fill) / 2;
    const look_view closer = look_posed(l, view, moved_in(l, thing, view, half));
    if (look_sight_of(l, thing, &closer).seen)
      fill = half, to = closer;
    else
      less = half;
  }
  return to;
}

// ---- What has to hold ----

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

look_need look_need_as_in(const look *l, const ses_item *about, const look_view *view, bool turns) {
  look_need n = {.about = about, .seen = !turns};
  ses_measure m;
  if (!measure(l, n.about, view, &m)) return n;
  const look_sight was = look_sight_of(l, n.about, view);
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

static float longer_side(const look *l, const ses_item *about, const look_view *view) {
  const spfx_rect r = look_where(l, about, view);
  return fmaxf(r.w, r.h);
}

void look_need_last(const look *l, look_need *n, const look_view *start) {
  const look_view near = look_posed(l, start, look_brought(l, n->last, start));
  n->least = fminf(longer_side(l, n->last, &near) / 2,
                   ses_view_feel(l->ses)->frame_least * look_pixels_per_point(l));
}

static bool shows_last(const look *l, const look_need *n, const look_view *view) {
  if (n->least <= 0 && !n->keeps_last) return true;
  return look_sight_of(l, n->last, view).seen && longer_side(l, n->last, view) >= n->least;
}

static bool has_no_room(const look *l, const look_need *n, const ses_measure *m, spfx_rect free) {
  if (n->before && m->behind) return true;
  const float cut = unseen_cut(l, m->bounds);
  return (n->wide && m->bounds.w > free.w + cut) || (n->high && m->bounds.h > free.h + cut);
}

// Whether it has no room for what has to be in view of it.
static bool is_too_large(const look *l, const look_need *n, const look_view *view) {
  ses_measure m = {0};
  return measure(l, n->about, view, &m) ? has_no_room(l, n, &m, view->free) : n->before && m.behind;
}

// It measures everything chosen once, because there may be thousands and a search asks this very often.
bool look_holds(const look *l, const look_need *n, const look_view *view) {
  ses_measure m = {0};
  const bool any = measure(l, n->about, view, &m);
  const look_sight is = any ? sight_from(&m, view) : (look_sight){.behind = m.behind};
  if (n->seen && !is.seen) return false;
  if (any ? has_no_room(l, n, &m, view->free) : n->before && m.behind) return false;
  if (!shows_last(l, n, view)) return false;
  if (!is.fits && (!n->fits || n->part < ALL)) return true;
  if (n->part < ALL) return is.part >= n->part - 0.01f;
  return any && looks_whole(l, &m, view->free);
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
  look_view to = look_posed(l, view, pose);
  for (int i = 0; i < 12; i++) { // From near, what is asked of the middle of it moves its outline by less.
    const spfx_vec2 is = middle_of(look_where(l, about, &to)), by = {at.x - is.x, at.y - is.y};
    if (fabsf(by.x) + fabsf(by.y) < 0.5f) break;
    to.pose = ses_view_shifted(l->ses, about, to.pose, by);
  }
  return to;
}

// The nearest place, up to so many times as far away, from where it has room in the free part of `view`. Size
// goes with distance only where the camera isn't close, so it is searched for.
static bool has_room_from(const look *l, const look_need *n, const look_view *view, spfx_vec2 at, float far,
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

// Whether it looks no larger than in another view. With depth the distance alone doesn't say so.
static bool is_no_larger(const look *l, const look_need *n, const look_view *view, const look_view *than) {
  if (view->mode == SES_VIEW_2D) return !is_further(than, &view->pose);
  if (look_sight_of(l, n->about, than).behind) return true;
  ses_measure is = {0}, was = {0};
  if (!measure(l, n->about, view, &is) || !measure(l, n->about, than, &was)) return true;
  // Of several things most of that may be what lies between them, and they are nearer to each other.
  return is.bounds.w <= was.bounds.w * 1.01f && is.bounds.h <= was.bounds.h * 1.01f &&
         is.area <= was.area * 1.02f;
}

// Further away, so that it has room again, with its middle where it was, and with some room around it if it
// can have that. F's place shows anything that has room at all.
static ses_pose made_smaller(const look *l, const look_need *n, const look_view *view) {
  const spfx_rect free = view->free, r = look_where(l, n->about, view);
  const float around = 2 * SUBJECT_ROOM * look_pixels_per_point(l);
  const look_view most = look_posed(l, view, ses_view_framed(l->ses, n->about, view->pose, free, true));
  if (view->mode == SES_VIEW_2D && !is_further(&most, &view->pose)) return view->pose;
  look_view roomy = *view;
  roomy.free.w = fmaxf(free.w - around, free.w / 2);
  roomy.free.h = fmaxf(free.h - around, free.h / 2);
  if (view->mode == SES_VIEW_2D) {
    const float w = n->wide ? r.w / roomy.free.w : 1, h = n->high ? r.h / roomy.free.h : 1;
    const look_view to = from_afar(l, n->about, view, middle_of(r), fmaxf(fmaxf(w, h), 1));
    if (n->least <= 0 || longer_side(l, n->last, &to) >= n->least) return to.pose;
    // Rather without that room than with a speck, and then without the others.
    const float wide = n->wide ? r.w / free.w : 1, high = n->high ? r.h / free.h : 1;
    return from_afar(l, n->about, view, middle_of(r), fmaxf(fmaxf(wide, high), 1)).pose;
  }
  // What reaches behind the camera has no middle on the screen, and what stands beside it may have it far
  // outside of the view. Both come into the middle of the free part.
  const look_sight was = look_sight_of(l, n->about, view);
  const spfx_vec2 at = was.middle && !was.behind ? middle_of(r) : middle_of(free);
  // The distance is measured to the middle of the view, which may lie far behind the thing.
  const spfx_rect f = look_where(l, n->about, &most);
  const float far = fmaxf(fmaxf(most.pose.distance / view->pose.distance, 1),
                          fmaxf(r.w / fmaxf(f.w, 1), r.h / fmaxf(f.h, 1)));
  if (was.behind) { // Where it is on the screen says nothing then, so the way back begins in front of it.
    roomy.pose = most.pose;
    roomy.pose.distance = view->pose.distance;
  }
  ses_pose found;
  if (has_room_from(l, n, &roomy, at, far, &found)) return found;
  return is_too_large(l, n, &most) || !is_no_larger(l, n, &most, view) ? view->pose : most.pose;
}

// Its place is lost by that, so it isn't cut off there either, as it may be where it keeps its size.
static ses_pose made_to_fit(const look *l, const look_need *n, const look_view *view) {
  const look_view to = look_posed(l, view, made_smaller(l, n, view));
  const look_sight is = look_sight_of(l, n->about, &to);
  return n->part < ALL && is.fits && is.part < ALL ? moved_in(l, n->about, &to, 1) : to.pose;
}

float look_worth(const look *l, const look_need *n, const look_view *view) {
  ses_measure m = {0};
  if (!measure(l, n->about, view, &m)) return 0;
  const float part = m.inside / fmaxf(m.area, 1);
  return n->before && m.behind ? part / 2 : part;
}

// So much that no other place at the same distance makes room for it.
static bool is_far_too_large(const look *l, const look_need *n, const look_view *view) {
  const spfx_rect r = look_where(l, n->about, view);
  return (n->wide && r.w > 1.3f * view->free.w) || (n->high && r.h > 1.3f * view->free.h);
}

// From so far away, in the middle, or the shortest way from there: pictures and models lie apart on the
// screen, and one of them may reach over an edge. It may have to go further away than it was asked to. True
// if that holds and is nearer than `best`.
static bool holds_from(const look *l, const look_need *n, const look_view *view, ses_pose from,
                       ses_pose *best) {
  look_view to = *view;
  to.pose = ses_view_framed(l->ses, n->about, from, view->free, false);
  if (is_far_too_large(l, n, &to)) return false;
  for (int i = 0; i < 3 && to.pose.distance < best->distance; i++) {
    if (look_holds(l, n, &to) && (!n->last || look_sight_of(l, n->last, &to).seen))
      return *best = to.pose, true;
    if (i == 2) break;
    const spfx_vec3 was = to.pose.focus;
    to.pose = moved_in(l, n->about, &to, 1);
    const spfx_vec3 is = to.pose.focus;
    if (is.x == was.x && is.y == was.y && is.z == was.z) break; // It is there already, and that doesn't do.
  }
  return false;
}

// How far away the one chosen last may be before it is too small, wherever it is. At the side of a view it
// looks a little larger than in the middle.
static float speck_from(const look *l, const look_need *n, const look_view *view) {
  if (n->least <= 0) return INFINITY;
  look_view alone = *view;
  alone.pose = ses_view_framed(l->ses, n->last, view->pose, view->free, false);
  return alone.pose.distance * fmaxf(longer_side(l, n->last, &alone) * 1.25f / n->least, 1);
}

// From the old distance, or from the least one beyond it that does, with some room around it. Pictures and
// models may fit from here, not from further away, and then again, so no distance is left out.
static bool nearer_from(const look *l, const look_need *n, const look_view *start, ses_pose from, float most,
                        ses_pose *best) {
  const spfx_rect free = start->free;
  const float around = SUBJECT_ROOM / 2 * look_pixels_per_point(l);
  const float x = fminf(around, free.w / 4), y = fminf(around, free.h / 4);
  look_view roomy = *start;
  roomy.free = (spfx_rect){free.x + x, free.y + y, free.w - 2 * x, free.h - 2 * y};
  from.distance = start->pose.distance;
  bool any = holds_from(l, n, start, from, best);
  while ((from.distance *= 1.06f) < fminf(best->distance, most)) any |= holds_from(l, n, &roomy, from, best);
  return any;
}

// What has no place in the view that it could keep, with depth: the least step back that shows it, but no
// further away than F. Where the middle of several things is depends on where the camera comes from, so what
// was found is one more place to come from.
static bool least_step_back(const look *l, const look_need *n, const look_view *start, ses_pose *out) {
  const look_view framed =
      look_posed(l, start, ses_view_framed(l->ses, n->about, start->pose, start->free, true));
  const float old = start->pose.distance, far = framed.pose.distance;
  ses_pose best = framed.pose;
  bool any = far >= old && look_holds(l, n, &framed);
  if (!any) best.distance = fminf(8 * fmaxf(far, old), ses_view_feel(l->ses)->distance_max);
  const float most = speck_from(l, n, start);
  any |= nearer_from(l, n, start, start->pose, most, &best);
  any |= nearer_from(l, n, start, framed.pose, most, &best);
  if (any) nearer_from(l, n, start, best, most, &best);
  *out = best;
  return any;
}

// With depth, the way back may have led to a place from which the old distance does as well. Or the middle of
// it stayed where it was, and that isn't worth going much further away than it has to.
static ses_pose no_further(const look *l, const look_need *n, const look_view *view, const look_view *start) {
  if (view->mode == SES_VIEW_2D || !is_further(view, &start->pose)) return view->pose;
  ses_pose pose = view->pose, back;
  pose.distance = start->pose.distance;
  const look_view near = look_posed(l, view, ses_view_framed(l->ses, n->about, pose, start->free, false));
  if (!is_further(&near, &start->pose) && look_holds(l, n, &near)) return near.pose;
  const bool nearer = least_step_back(l, n, start, &back) && back.distance * 1.5f < view->pose.distance;
  return nearer ? back : view->pose;
}

ses_pose look_nearest(const look *l, const look_need *n, const look_view *start) {
  if (look_holds(l, n, start)) return start->pose;
  look_view to = look_moved_a_little(l, n->about, start);
  if (!look_sight_of(l, n->about, start).fits && look_holds(l, n, &to)) return to.pose;
  const look_view there = look_posed(l, start, look_brought(l, n->about, start));
  const bool straight = !is_further(&there, &start->pose) && look_holds(l, n, &there);
  ses_pose back;
  if (n->least > 0 && start->mode == SES_VIEW_3D) {
    if (least_step_back(l, n, start, &back)) return back;
    if (n->wide && n->high) return start->pose; // Nor does any other way lead to all of them.
  }
  look_view best = *start;
  float most = -1;
  to = *start;
  if (is_too_large(l, n, &to)) {
    if (straight) return there.pose;
    to.pose = made_to_fit(l, n, &to);
  }
  if (!look_sight_of(l, n->about, &to).near) to.pose = look_brought(l, n->about, &to);
  for (int i = 0; i < 10; i++) { // With depth one step isn't exact, and in another place it may look larger.
    // With depth, no other way than further back. What was cut off before isn't worth that for a last corner.
    const bool far = start->mode == SES_VIEW_3D && (n->part >= ALL || most < 0.5f);
    if (i == 8 && far && n->least <= 0 && least_step_back(l, n, start, &back)) return back;
    if (i == 8) to = there;
    if (i == 9) to.pose = ses_view_framed(l->ses, n->about, start->pose, start->free, true);
    if (i == 9 && !is_no_larger(l, n, &to, &there)) break;
    if (look_holds(l, n, &to)) return no_further(l, n, &to, start);
    const float is = look_worth(l, n, &to);
    if (is > most + 0.01f) best = to, most = is; // The one that is less of a change, if they are as good.
    // Of small things that just fit, a hair at both ends is a lot, wherever they stand.
    const bool smaller = is_too_large(l, n, &to) || (i == 6 && (n->wide || n->high));
    if (i < 7 && smaller && straight) break;
    if (i < 7) to.pose = smaller ? made_to_fit(l, n, &to) : moved_in(l, n->about, &to, 1);
  }
  if (straight) return there.pose;
  // The middle between things that are far apart may show none of them.
  const bool one = n->last && (!shows_last(l, n, &best) || !look_sight_of(l, n->about, &best).some);
  return one ? look_brought(l, n->last, start) : best.pose;
}
