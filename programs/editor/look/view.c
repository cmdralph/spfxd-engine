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
  // What reaches behind the camera has no end, and is not the same to a hundredth of a pixel.
  float size = fabsf(a.x) + fabsf(a.y) + fabsf(a.w) + fabsf(a.h);
  return fabsf(a.x - b.x) + fabsf(a.y - b.y) + fabsf(a.w - b.w) + fabsf(a.h - b.h) < 0.01f + size * 1e-5f;
}

// All views from before are in the pixels of the screen that the window was on.
static void follow_screen(look *l) {
  float scale = look_pixels_per_point(l), by = l->scale > 0 ? scale / l->scale : 1;
  l->scale = scale;
  if (by == 1) return;
  look_view *others[] = {&l->shown, &l->home, &l->slide.from, &l->slide.to, &l->turned, &l->unturned};
  for (size_t i = 0; i < LOOK_COUNT(others) + LOOK_PLACES; i++) {
    look_view *v = i < LOOK_PLACES ? &l->views[i] : others[i - LOOK_PLACES];
    spfx_rect *all[] = {&v->scene_at, &v->free, &v->thing};
    for (size_t k = 0; k < LOOK_COUNT(all); k++)
      *all[k] = (spfx_rect){all[k]->x * by, all[k]->y * by, all[k]->w * by, all[k]->h * by};
  }
}

// ---- What is in view ----

// How much of two stretches is the same.
static float shared(float a, float a_size, float b, float b_size) {
  return fmaxf(fminf(a + a_size, b + b_size) - fmaxf(a, b), 0);
}

typedef struct sight {
  float part; // Of what the free part of the view could show of it at once, 0 to 1.
  bool seen;  // Half of it, or half of what fits of something long, or so much as fills an eighth of the free
              // part.
  bool near;  // Some of it is in the scene, perhaps under something.
  bool fits;  // Into the free part.
  bool large; // More than twice as wide or high as that, like the ground, or in parts with much between them.
  bool middle; // Its middle is in the free part.
} sight;

// A sky or the ground never fits, and moving to its middle would only lose what somebody was looking at.
static sight sight_of(const look *l, const ses_item *about, const look_view *view) {
  ses_measure m;
  if (!measure(l, about, view, &m)) return (sight){0};
  const spfx_rect r = m.bounds, free = view->free, s = view->scene_at;
  float w = fmaxf(r.w, 1), h = fmaxf(r.h, 1), most = free.w * free.h;
  float seen = shared(r.x, w, free.x, free.w) * shared(r.y, h, free.y, free.h);
  float share = seen / (fminf(w, free.w) * fminf(h, free.h));
  bool line = m.area < 1;                             // As a picture seen from its edge.
  float inside = line ? seen : fminf(m.inside, seen); // Its parts may lie over each other.
  bool fits = w <= free.w && h <= free.h;
  bool whole = share >= 0.5f && inside >= seen / 2; // Like a long wall, and not like scattered coins.
  return (sight){.part = share,
                 .seen = inside >= (line ? w * h : m.area) / 2 || inside >= most / 8 || whole,
                 .near = shared(r.x, w, s.x, s.w) * shared(r.y, h, s.y, s.h) > 0,
                 .fits = fits,
                 .large = !fits && (w > 2 * free.w || h > 2 * free.h || inside < seen / 8),
                 .middle =
                     shared(r.x + w / 2, 1, free.x, free.w) * shared(r.y + h / 2, 1, free.y, free.h) > 0};
}

bool look_sees_chosen(look *l) {
  const look_view now = view_now(l);
  ses_measure m;
  if (!measure(l, NULL, &now, &m)) return look_nowhere(l); // The light of those shows where the view is now.
  sight is = sight_of(l, NULL, &now);
  return is.seen && !(l->sheet_shows && is.fits); // From under the sheet it comes out altogether.
}

void look_bring_chosen(look *l, float seconds) {
  const spfx_rect free = look_free_pixels(l);
  ses_view_frame(l->ses, free, false, seconds);
  const look_view there = view_now(l);
  ses_measure m;
  if (measure(l, NULL, &there, &m) && !sight_of(l, NULL, &there).seen)
    ses_view_frame(l->ses, free, true, seconds);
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
  if (!about && !sight_of(l, about, &now).seen) look_bring_chosen(l, 0);
}

// What fitted and no longer does gets smaller: true if it did. A flat scene shows the same stretch, so only
// its height matters there, and only if all of it was in view.
static bool make_fit(look *l, const ses_item *about, bool fitted) {
  look_view now = view_now(l);
  if (now.mode == SES_VIEW_3D) {
    if (about || !fitted || sight_of(l, about, &now).fits) return false;
    ses_view_frame(l->ses, now.free, true, 0);
    return true;
  }
  const spfx_rect before = l->home.scene_at;
  ses_measure was, is;
  float room = now.free.h - 2 * SUBJECT_ROOM * look_pixels_per_point(l);
  if (!measure(l, about, &l->home, &was) || !measure(l, about, &now, &is)) return false;
  bool whole = was.bounds.y >= before.y && was.bounds.y + was.bounds.h <= before.y + before.h;
  if (!whole || is.bounds.h <= room || room <= 0) return false;
  now.pose.zoom *= room / is.bounds.h;
  ses_view_set_pose(l->ses, now.pose);
  return true;
}

typedef struct change {
  const look_view *left; // What was in view for whoever made it.
  bool other;            // The arrangement is another one, not only its panels.
  bool own;              // What it shows is what somebody saw there before.
  bool new;              // What is chosen was chosen or moved since that view.
  bool sheet;            // Which has a sheet, and things come out from under it.
} change;

// Brings a thing into view if it was in view before, or if it is new and nobody has seen it since. True if
// that took a movement.
static bool keep_in_view(look *l, const ses_item *about, const change *c) {
  const look_view now = view_now(l);
  sight left = sight_of(l, about, c->left), home = sight_of(l, about, &l->home),
        is = sight_of(l, about, &now);
  bool out = !about && c->sheet && is.fits && is.near;
  bool found = !about && c->new && (c->other || (left.part > 0 && home.part <= 0)); // By whoever chose it.
  if (!left.seen && !out && !found) return false;
  // As much of it as before. What was cut off when somebody chose the view may be so again, and what doesn't
  // fit always is.
  float least = c->own || !(left.fits || is.fits) ? 0 : home.seen ? home.part : left.part;
  bool enough = is.seen && is.part >= (out ? 1 : least) - 0.01f;
  if (enough && (is.fits || c->own)) return false;
  bool smaller = (!c->own || now.mode == SES_VIEW_3D) && make_fit(l, about, left.fits);
  if (enough && !smaller) return false;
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

// The work is about what is chosen. Without that, or if it is out of view or larger than that, like the
// ground, it is about the one who is played. Never about both: there may be no view that shows both.
static void keep_subject(look *l, const change *c) {
  const ses_item player = ses_player(l->ses);
  sight home = sight_of(l, NULL, &l->home), left = sight_of(l, NULL, c->left);
  if ((left.large || !(left.seen || c->new)) && sight_of(l, &player, c->left).seen) {
    keep_in_view(l, &player, c);
    return;
  }
  if (!look_chosen_key(l) || !keep_in_view(l, NULL, c) || home.seen) return;
  // It is the view from now on: else a panel at the side would bring back the one without it.
  const look_view now = view_now(l);
  still_at(l, &now);
  l->close = 0;
}

// Every arrangement, and Canvas with every set of panels, has its own view of what somebody last chose to
// see. It keeps that until somebody moves the view in one of them, so going back changes nothing. One that
// has none yet shows the same stretch of the scene.
static void show_place(look *l, const look_view *left, bool other) {
  const look_view own = l->views[place_of(l)];
  bool wide = own.width > 0 && own.width == l->scene.w, same_size = wide && own.height == l->scene.h;
  if (wide) // Another height alone leaves the stretch as it was.
    ses_view_set_pose(l->ses, own.pose);
  else
    show_stretch(l);
  bool new = look_chosen_key(l) && (wide ? is_new_in(l, &own) : l->since || is_new_in(l, &l->home));
  if (same_size && !new) return;
  bool sheet = other && l->way == LOOK_CANVAS && l->sides.sheet;
  keep_subject(l, &(change){.left = left, .other = other, .own = wide, .new = new, .sheet = sheet});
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
  if (l->close && l->close == look_chosen_key(l) && !same_size) { // F brings it close here as well.
    ses_view_frame(l->ses, look_close_pixels(l), true, 0);
    const look_view now = view_now(l);
    still_at(l, &now); // A panel at the side leaves what is shown now.
  } else {
    show_place(l, left, true);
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

// What the work is about stays where it is: what is chosen, or else the one who is played. Without either,
// what is in the middle stays there (ses_view_set_mode).
void look_turn(look *l) {
  // A movement is over at once, and ends where it would have.
  ses_view_set_pose(l->ses, ses_view_pose(l->ses));
  const ses_item player = ses_player(l->ses);
  const ses_item *about = NULL;
  const look_view before = view_now(l), old = l->unturned;
  bool back = same_scene(&before, &l->turned) && same_pose(&before.pose, &l->turned.pose);
  sight had = sight_of(l, about, &before);
  if (!had.seen || had.large) {
    const sight of_player = sight_of(l, &player, &before);
    if (of_player.seen) {
      had = of_player;
      about = &player;
    }
  }
  // Of something large whose middle is elsewhere, somebody was looking at a part.
  bool stays = had.seen && (!had.large || had.middle);
  ses_measure was = {0}, is;
  if (had.seen) measure(l, about, &before, &was);
  ses_view_set_mode(l->ses, before.mode == SES_VIEW_2D ? SES_VIEW_3D : SES_VIEW_2D);
  if (back) { // Nobody has moved the view since.
    ses_pose pose = old.pose;
    if (old.mode == SES_VIEW_2D) pose.zoom *= l->scene.w / old.width;
    ses_view_set_pose(l->ses, pose);
  }
  const look_view now = view_now(l);
  if (!back && stays && measure(l, about, &now, &is)) {
    const spfx_rect a = was.bounds, b = is.bounds;
    spfx_vec2 by = {a.x + a.w / 2 - b.x - b.w / 2, a.y + a.h / 2 - b.y - b.h / 2};
    ses_view_set_pose(l->ses, ses_view_shifted(l->ses, about, now.pose, by));
  }
  bool same = back && old.width == now.width && old.height == now.height && !is_new_in(l, &old);
  const look_view there = view_now(l);
  const sight has = sight_of(l, about, &there);
  if (!same && had.seen && (!has.seen || (!had.large && has.part < had.part - 0.01f))) bring_in(l, about);
  l->unturned = before;
  l->turned = view_now(l);
}
