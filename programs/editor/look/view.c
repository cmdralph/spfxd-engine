// What each arrangement shows of the scene, and what becomes of it when the arrangement or the panels at its
// sides change. Where the view ends is worked out once for every change, from the view that somebody left,
// and a panel that slides only takes it there.
#include "look/parts.h"

#include <math.h>
#include <string.h>

// Where something is in a view, also in one from before. `about` is a thing, or NULL for all that is chosen.
static bool measure(const look *l, const ses_item *about, const look_view *view, ses_measure *out) {
  return ses_view_measure(l->ses, about, &view->pose, view->scene_at, view->free, out);
}

// Zero: nowhere.
static spfx_rect where_chosen(const look *l, const look_view *view) {
  ses_measure m;
  return measure(l, NULL, view, &m) ? m.bounds : (spfx_rect){0};
}

static look_view view_now(const look *l) {
  look_view now = {.pose = ses_view_pose(l->ses),
                   .mode = ses_view_get_mode(l->ses),
                   .width = l->scene.w,
                   .height = l->scene.h,
                   .scene_at = look_scene_pixels(l),
                   .free = look_free_pixels(l),
                   .way = l->way,
                   .scene = ses_scene(l->ses),
                   .chosen = look_chosen_key(l)};
  now.thing = where_chosen(l, &now);
  return now;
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

// ---- What is in view ----

// How much of two stretches is the same.
static float shared(float a, float a_size, float b, float b_size) {
  return fmaxf(fminf(a + a_size, b + b_size) - fmaxf(a, b), 0);
}

typedef struct sight {
  float part; // Of what the free part of the view could show of it at once, 0 to 1.
  bool seen;  // Half of the thing, or as much as fills an eighth of the free part.
  bool near;  // Some of it is in the scene, perhaps under something.
  bool fits;
} sight;

// A sky or the ground never fits, and moving to its middle would only lose what somebody was looking at.
static sight sight_of(const look *l, const ses_item *about, const look_view *view) {
  ses_measure m;
  if (!measure(l, about, view, &m)) return (sight){0};
  const spfx_rect r = m.bounds, free = view->free, s = view->scene_at;
  float w = fmaxf(r.w, 1), h = fmaxf(r.h, 1), most = free.w * free.h;
  float seen = shared(r.x, w, free.x, free.w) * shared(r.y, h, free.y, free.h);
  bool line = m.area < 1;                             // As a picture seen from its edge.
  float inside = line ? seen : fminf(m.inside, seen); // Its parts may lie over each other.
  return (sight){.part = seen / (fminf(w, free.w) * fminf(h, free.h)),
                 .seen = inside >= (line ? w * h : m.area) / 2 || inside >= most / 8,
                 .near = shared(r.x, w, s.x, s.w) * shared(r.y, h, s.y, s.h) > 0,
                 .fits = w <= free.w && h <= free.h};
}

bool look_sees_chosen(look *l) {
  const look_view now = view_now(l);
  ses_measure m;
  if (!measure(l, NULL, &now, &m)) return look_nowhere(l); // The light of those shows where the view is now.
  sight is = sight_of(l, NULL, &now);
  return is.seen && !(l->sheet_shows && is.fits); // From under the sheet it comes out altogether.
}

// ---- What somebody chose to see ----

// Whether something else is chosen than in a view from before, or it has been moved since.
static bool is_new_in(const look *l, const look_view *view) {
  uint64_t chosen = look_chosen_key(l);
  return chosen && (view->chosen != chosen || !same_rect(view->thing, where_chosen(l, view)));
}

// Somebody has moved the view, so the other arrangements forget theirs. `close`: see look.close.
static void moved_to(look *l, const look_view *view, uint64_t close) {
  memset(l->views, 0, sizeof(l->views));
  l->home = *view;
  l->close = close;
  l->since = false;
}

// The same place in the scene, only by another arrangement or in a window of another size.
static void still_at(look *l, const look_view *view) {
  l->since |= is_new_in(l, &l->home);
  l->home = *view;
}

void look_came_close(look *l) {
  const look_view now = view_now(l);
  moved_to(l, &now, look_chosen_key(l));
  l->shown = now;
  l->slide.on = false; // A panel on its way goes on from here.
}

// Nobody moves the view by that, so what F brought close still is.
void look_show_above_sheet(look *l) {
  const look_view before = view_now(l);
  uint64_t close = same_pose(&before.pose, &l->shown.pose) ? l->close : 0;
  look_show_chosen(l);
  const look_view after = view_now(l);
  if (same_pose(&before.pose, &after.pose)) return;
  moved_to(l, &after, close);
  l->shown = after;
}

// ---- Where a change ends ----

// How far something from `low` to `high` has to move so that it lies between 0 and `room`, with some room
// around it if there is any. If it is longer than that, so that it fills it.
static float way_into(float low, float high, float room, float around) {
  float spare = room - (high - low);
  if (spare < 0) return low > 0 ? -low : high < room ? room - high : 0;
  around = fminf(around, spare / 2);
  return low < around ? around - low : high > room - around ? room - around - high : 0;
}

#define SUBJECT_ROOM 48.0f // Points around the thing in question: enough to see what it stands on.

static void move_into(look *l, const ses_item *about) {
  const look_view now = view_now(l);
  const spfx_rect free = now.free;
  ses_measure m;
  if (!measure(l, about, &now, &m)) return;
  const spfx_rect thing = m.bounds;
  const float around = SUBJECT_ROOM * look_pixels_per_point(l);
  spfx_vec2 by = {way_into(thing.x - free.x, thing.x + thing.w - free.x, free.w, around),
                  way_into(thing.y - free.y, thing.y + thing.h - free.y, free.h, around)};
  if (by.x != 0 || by.y != 0) ses_view_set_pose(l->ses, ses_view_shifted(l->ses, about, now.pose, by));
}

// Without another zoom, unless the camera would stand in it.
static void bring_in(look *l, const ses_item *about) {
  look_view now = view_now(l);
  if (about || sight_of(l, about, &now).near) move_into(l, about);
  now = view_now(l);
  if (!about && !sight_of(l, about, &now).seen) ses_view_frame(l->ses, now.free, false, 0);
}

// In a flat scene something gets smaller if all of its height was in view and no longer fits.
static void make_lower(look *l, const ses_item *about) {
  look_view now = view_now(l);
  const spfx_rect before = l->home.scene_at;
  ses_measure was, is;
  float fits = now.free.h - 2 * SUBJECT_ROOM * look_pixels_per_point(l);
  if (now.mode != SES_VIEW_2D || !measure(l, about, &l->home, &was) || !measure(l, about, &now, &is)) return;
  bool whole = was.bounds.y >= before.y && was.bounds.y + was.bounds.h <= before.y + before.h;
  if (!whole || is.bounds.h <= fits || fits <= 0) return;
  now.pose.zoom *= fits / is.bounds.h;
  ses_view_set_pose(l->ses, now.pose);
}

typedef struct change {
  const look_view *left; // What was in view for whoever made it.
  bool other;            // The arrangement is another one, not only its panels.
  bool own;              // And it shows its own view again.
  bool new;              // What is chosen was chosen or moved since that view.
  bool sheet;            // Which has a sheet, and things come out from under it.
} change;

// Brings a thing into view if it was in view before, or if it is new and nobody has seen it since. True if
// that took a movement.
static bool keep_in_view(look *l, const ses_item *about, const change *c) {
  look_view now = view_now(l);
  if (!c->other && now.width == l->home.width) { // The panel has gone again, and the view is what it was,
    now.free.x = now.scene_at.x;                 // also if the outline floats over it now.
    now.free.w = now.scene_at.w;
  }
  sight left = sight_of(l, about, c->left), home = sight_of(l, about, &l->home),
        is = sight_of(l, about, &now);
  bool out = c->sheet && is.fits && is.near;
  bool found = !about && c->new && (c->other || (left.part > 0 && home.part <= 0)); // By whoever chose it.
  if (!left.seen && !out && !found) return false;
  // As much of it as before. What was cut off when somebody chose the view may be so again.
  float least = c->own ? 0 : home.seen ? home.part : left.part;
  if (is.seen && is.part >= (out ? 1 : least) - 0.01f) return false;
  if (!c->own) make_lower(l, about);
  bring_in(l, about);
  const look_view after = view_now(l);
  return !same_pose(&now.pose, &after.pose);
}

// The same stretch of the scene as at home, in a scene of another size.
static void show_stretch(look *l) {
  ses_pose to = l->home.pose;
  if (l->home.mode == SES_VIEW_2D) to.zoom *= l->scene.w / l->home.width;
  ses_view_set_pose(l->ses, to);
}

// What is chosen stays in view. Without that, or if it is out of view or larger than that, like the ground,
// the work is about the one who is played.
static void keep_subject(look *l, const change *c) {
  const ses_item player = ses_player(l->ses);
  uint64_t chosen = look_chosen_key(l);
  sight home = sight_of(l, NULL, &l->home), left = sight_of(l, NULL, c->left);
  if (!chosen || !left.fits || !(left.seen || c->new)) keep_in_view(l, &player, c);
  if (!chosen || !keep_in_view(l, NULL, c) || home.seen) return;
  // It is the view from now on: else a panel at the side would bring back the one without it.
  const look_view now = view_now(l);
  still_at(l, &now);
  l->close = 0;
}

// Every arrangement has its own view of what somebody last chose to see: a thing that F brought close is
// brought close there too, and anything else is the same stretch of the scene. It keeps that view until the
// view is moved in one of them, so going back changes nothing.
static void show_in_other(look *l, const look_view *left) {
  look_card *card = &l->card;
  const look_view own = l->views[l->way];
  bool canvas = l->way == LOOK_CANVAS, wide = own.width > 0 && own.width == l->scene.w;
  bool same_size = wide && own.height == l->scene.h;
  if (canvas) { // It gets its place by the view that comes now, unless it had found one for the same view.
    if ((!same_size || card->looks_again) && !card->moved) card->placed = false;
    card->waits = 0;
    card->slides = card->looks_again = false;
  }
  if (l->close && l->close == look_chosen_key(l) && !same_size) {
    ses_view_frame(l->ses, look_close_pixels(l), true, 0);
    const look_view now = view_now(l);
    still_at(l, &now); // A panel at the side leaves what is shown now.
  } else {
    if (wide) // Another height alone leaves the stretch as it was.
      ses_view_set_pose(l->ses, own.pose);
    else
      show_stretch(l);
    bool new = wide ? is_new_in(l, &own) : l->since || is_new_in(l, &l->home);
    bool sheet = canvas && l->sides.sheet;
    if (!same_size || new)
      keep_subject(l, &(change){.left = left, .other = true, .own = wide, .new = new, .sheet = sheet});
  }
  if (!canvas) return;
  const look_view now = view_now(l);
  if (!same_pose(&now.pose, &own.pose) || !same_rect(now.thing, own.thing)) look_card_check(l);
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

static void put_box(look *l, spfx_rect box) {
  l->scene = box;
  ses_view_set_rect(l->ses, look_scene_pixels(l));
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
  show_stretch(l);
  keep_subject(l, &(change){.left = left, .new = l->since || is_new_in(l, &l->home)});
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
    left.thing = where_chosen(l, &left);
    moved_to(l, &left, 0);
    l->slide.on = false;
  }
  const spfx_rect rest = box_at_rest(l);
  bool same_width = left.width == l->scene.w && rest.w == l->scene.w;
  if (left.way != l->way) {
    l->views[left.way] = left;
    l->slide.on = false;
    show_in_other(l, &left);
    now = view_now(l);
  } else if (l->slide.on || (l->refit && !same_width) || rest.w != l->scene.w) {
    if (!l->slide.on || fabsf(l->slide.to.width - rest.w) > 0.5f || l->slide.chosen != look_chosen_key(l))
      begin_slide(l, &left, rest);
    go_on_sliding(l);
    now = view_now(l);
  } else if (!same_width || left.height != l->scene.h) { // The window has another size.
    still_at(l, &now);
  }
  if (l->refit) spfx_ui_invalidate(l->ui, l->screen);
  l->refit = false;
  l->views[l->way] = l->shown = now;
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
  if (!same_pose(&before, &after))
    asked = after; // The scene's pictures are there, and it got its first view.
  fit_view(l, &asked);
  // A flat scene has its grid over the pictures, which would hide the one behind them (scene.c).
  bool deep = ses_view_get_mode(l->ses) == SES_VIEW_3D;
  ses_view_set_grid(l->ses, (l->grid || look_steps_show(l)) && deep, (spfx_color){1, 1, 1, 0.10f});
  ses_view_draw(l->ses);
  return moved;
}

// ---- Between 2D and 3D ----

// Pictures face the view and models don't, so the middle of the view can't stay the same for both. What the
// work is about stays where it is: what is chosen, or else the one who is played.
void look_turn(look *l) {
  const ses_item player = ses_player(l->ses);
  const ses_item *about = NULL;
  const look_view before = view_now(l);
  sight had = sight_of(l, about, &before);
  if (!had.seen) had = sight_of(l, about = &player, &before);
  ses_measure was = {0}, is;
  if (had.seen) measure(l, about, &before, &was);
  bool back = same_scene(&before, &l->turned) && same_pose(&before.pose, &l->turned.pose);
  ses_view_set_mode(l->ses, before.mode == SES_VIEW_2D ? SES_VIEW_3D : SES_VIEW_2D);
  if (back) ses_view_set_pose(l->ses, l->unturned.pose); // Nobody has moved the view since.
  const look_view now = view_now(l);
  if (!back && had.seen && measure(l, about, &now, &is)) {
    const spfx_rect a = was.bounds, b = is.bounds;
    spfx_vec2 by = {a.x + a.w / 2 - b.x - b.w / 2, a.y + a.h / 2 - b.y - b.h / 2};
    ses_view_set_pose(l->ses, ses_view_shifted(l->ses, about, now.pose, by));
  }
  const look_view there = view_now(l);
  if (had.seen && sight_of(l, about, &there).part < had.part - 0.01f) bring_in(l, about);
  l->unturned = before;
  l->turned = view_now(l);
}
