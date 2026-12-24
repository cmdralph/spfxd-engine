// What each arrangement shows of the scene, and what becomes of it when the arrangement, the panels at its
// sides or the depth change. The view follows one thing. Where a change ends is worked out once, from the
// view that somebody left: first what has to hold of the new view, then the first of several views of which
// it does. A panel that slides only takes it there.
#include "look/view.h"

#include "look/parts.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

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
                   .chosen = look_chosen_now(l, NULL),
                   .choice = l->choice};
  const ses_item player = ses_player(l->ses);
  now.thing = ses_place_of(l->ses, NULL);
  now.player = ses_place_of(l->ses, &player);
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

#define VIEWS (LOOK_PLACES + 7)

static void all_views(look *l, look_view *out[VIEWS]) {
  for (size_t i = 0; i < LOOK_PLACES; i++) *out++ = &l->views[i];
  *out++ = &l->shown;
  *out++ = &l->home;
  *out++ = &l->slide.from;
  *out++ = &l->slide.to;
  *out++ = &l->unturned;
  *out++ = &l->lifted.from;
  *out++ = &l->lifted.home;
}

// All views from before are in the pixels of the screen that the window was on.
static void follow_screen(look *l) {
  float scale = look_pixels_per_point(l), by = l->scale > 0 ? scale / l->scale : 1;
  l->scale = scale;
  if (by == 1) return;
  look_view *views[VIEWS];
  all_views(l, views);
  for (size_t i = 0; i < VIEWS; i++) {
    spfx_rect *all[] = {&views[i]->scene_at, &views[i]->free};
    for (size_t k = 0; k < LOOK_COUNT(all); k++)
      *all[k] = (spfx_rect){all[k]->x * by, all[k]->y * by, all[k]->w * by, all[k]->h * by};
  }
}

void look_follow_the_rest(look *l) {
  if (ses_play_state(l->ses) != SES_EDITING) return; // What a game takes away is back once it stops.
  // A choice that the panels have yet to hear of, or a rectangle that is still being drawn.
  if (ses_selected_times(l->ses) != l->chosen_times || ses_view_box(l->ses, NULL)) return;
  const uint64_t was = l->shown.chosen, now = look_chosen_now(l, NULL);
  if (!was || !now || was == now || l->shown.choice != l->choice) return;
  const ses_place before = l->shown.thing, rest = ses_place_of(l->ses, NULL);
  look_view *views[VIEWS];
  all_views(l, views);
  for (size_t i = 0; i < VIEWS; i++) {
    if (views[i]->chosen != was) continue;
    views[i]->chosen = now;
    if (ses_same_place(&views[i]->thing, &before)) views[i]->thing = rest; // Else it was moved since then.
  }
  if (l->slide.chosen == was) l->slide.chosen = now;
  if (l->sheet_for == was) l->sheet_for = now;
}

bool look_sees_chosen(look *l) {
  const look_view now = view_now(l);
  look_sight is = look_sight_of(l, NULL, &now);
  if (!is.somewhere) return look_nowhere(l);      // The light of those shows where the view is now.
  return is.seen && !(l->sheet_shows && is.fits); // From under the sheet it comes out altogether.
}

// Straight into view. Of something as large as the soil no more comes in than counts as in view, if the
// player would go for the rest and stays for that: what stands on it is still there then.
void look_bring_chosen(look *l, float seconds) {
  const look_view now = view_now(l);
  const look_sight is = look_sight_of(l, NULL, &now);
  const ses_item player = ses_player(l->ses);
  look_view to = look_posed(l, &now, look_brought(l, NULL, &now));
  if (is.near && !is.fits &&
      (is.large || (look_sight_of(l, &player, &now).near && !look_sight_of(l, &player, &to).seen))) {
    const look_view up = look_moved_a_little(l, NULL, &now);
    if (look_sight_of(l, NULL, &up).seen && (is.large || look_sight_of(l, &player, &up).seen)) to = up;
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
  const uint64_t chosen = look_chosen_now(l, NULL);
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
  ses_view_let_go(l->ses);
  look_note_choice(l);
  const spfx_rect here = l->scene;
  if (l->slide.on) put_box(l, l->slide.rest);
  ses_view_frame(l->ses, look_close_pixels(l), true, seconds);
  const look_view close = view_now(l);
  put_box(l, here);
  moved_to(l, &close, look_chosen_now(l, NULL));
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
  const uint64_t had = still ? l->close : 0;
  look_show_chosen(l);
  const look_view after = view_now(l);
  const bool stepped = after.pose.zoom != before.pose.zoom || after.pose.distance != before.pose.distance;
  const uint64_t close = stepped && had != after.chosen ? 0 : had; // For something else, F's view is gone.
  if (same_pose(&before.pose, &after.pose)) return;
  moved_to(l, &after, close);
  l->unturned = unturned;
  l->shown = after;
  if (l->way != LOOK_CANVAS || !l->sides.sheet) return;
  const bool again = still && same_pose(&before.pose, &lifted.to) && !is_new_in(l, &lifted.from);
  l->lifted =
      again
          ? lifted
          : (look_lifted){.from = before, .home = home, .width = l->room.width, .since = since, .close = had};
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
  l->close = was.close;
  l->since = was.since || was.from.choice != l->choice; // Chosen again meanwhile, it may be out of view here.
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
  look_sight chosen = look_sight_of(l, NULL, left);
  bool since = (chosen.somewhere || chosen.behind) && (l->since || is_new_in(l, &l->home));
  bool found = since && other && !chosen.some;
  // Beside the camera anything looks large, so it's judged in front of it, and in the box that the view had.
  if (found && left->mode == SES_VIEW_3D) {
    ses_view_set_rect(l->ses, left->scene_at);
    const look_view there = look_posed(l, left, look_brought(l, NULL, left));
    ses_view_set_rect(l->ses, look_scene_pixels(l));
    chosen.large = look_sight_of(l, NULL, &there).large;
  }
  if ((chosen.seen || found) && !chosen.large)
    f.who = CHOSEN;
  else if (look_sight_of(l, &f.player, left).seen)
    f.who = PLAYER;
  else if (chosen.seen || found || (since && chosen.some))
    f.who = CHOSEN;
  return f;
}

// The one chosen last that is anywhere: surroundings have no place. One without any size, as a model scaled
// to nothing, only if there is no other: there is nothing of it to see.
static bool find_last(const look *l, const look_view *view, ses_item *out) {
  bool found = false, point = false;
  ses_item *items = look_grow(NULL, l->chosen_count, sizeof(*items));
  size_t i = ses_selection(l->ses, items, l->chosen_count);
  for (i = i < l->chosen_count ? i : l->chosen_count; i-- > 0 && !found;) {
    const look_sight is = look_sight_of(l, &items[i], view);
    const spfx_rect r = look_where(l, &items[i], view);
    if (is.behind || r.w > 0 || r.h > 0)
      *out = items[i], found = true;
    else if (is.somewhere && !point)
      *out = items[i], point = true;
  }
  free(items);
  return found || point;
}

// Whether what is followed is still where it was in a view from before, and nobody has pointed at it since.
static bool is_as_in(const look *l, const look_view *view, const followed *f) {
  if (f->who == NOBODY) return true;
  if (f->who == CHOSEN) return view->choice == l->choice && !is_new_in(l, view);
  const ses_place now = ses_place_of(l->ses, &f->player);
  return ses_same_place(&view->player, &now);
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
  const bool close = other && l->close && l->close == look_chosen_now(l, NULL);
  if (close && !(wide && own.height == l->scene.h)) {
    ses_view_frame(l->ses, look_close_pixels(l), true, 0);
    return;
  }
  followed f = followed_in(l, left, other);
  bool as_before = wide && is_as_in(l, &own, &f);
  const look_view start = look_posed(l, &now, as_before ? own.pose : stretch_of(l, &l->home));
  ses_view_set_pose(l->ses, start.pose);
  // Exactly the old one, unless a sheet lies over a part of it by now. A panel at the side, which is still on
  // its way out here, doesn't count.
  if (as_before && fabsf(own.free.h - now.free.h) < 0.01f) return;
  const look_sight chosen = look_sight_of(l, NULL, &start);
  bool sheet = other && l->way == LOOK_CANVAS && l->sides.sheet;
  bool under = sheet && f.who != PLAYER && chosen.near && chosen.fits;
  if (under) f.who = CHOSEN; // What is chosen stands above the sheet.
  if (f.who == NOBODY) return;
  bool at_home = look_sight_of(l, about(&f), &l->home).seen;
  look_need n = look_need_as_in(l, about(&f), as_before ? &own : left, false);
  if (as_before) n.seen = look_sight_of(l, about(&f), &own).seen;
  if (under) n.part = 1, n.fits = n.seen = true;
  ses_item last;
  if (f.who == CHOSEN && !as_before && l->chosen_count > 1 && find_last(l, &start, &last))
    n.last = &last, n.keeps_last = look_sight_of(l, &last, left).seen;
  if (n.last && !look_sight_of(l, NULL, left).some) { // None of them was in view.
    look_need_last(l, &n, &start);
    look_need all = n;
    all.part = 1, all.fits = all.before = all.wide = all.high = true;
    const look_view shown = look_posed(l, &start, look_nearest(l, &all, &start));
    if (look_holds(l, &all, &shown)) n = all;
  }
  // What was moved since may be in the view that this one had, too.
  const look_view again = look_posed(l, &now, own.pose);
  const bool as_there = wide && !under && look_holds(l, &n, &again);
  if (close && !as_there) { // Chosen again since, and not whole in the view that was left here.
    ses_view_set_pose(l->ses, now.pose);
    ses_view_frame(l->ses, look_close_pixels(l), true, 0);
    return;
  }
  const ses_pose to = as_there ? own.pose : look_nearest(l, &n, &start);
  ses_view_set_pose(l->ses, to);
  if (f.who != CHOSEN || at_home || same_pose(&to, &start.pose)) return;
  // It is the view from now on: else a panel at the side would bring back the one without it.
  const float across = l->home.width / l->home.pose.zoom;
  const look_view moved = view_now(l);
  still_at(l, &moved);
  // A narrow scene may show less than that at its smallest zoom, which is no choice of anybody.
  if (moved.mode == SES_VIEW_2D && to.zoom == start.pose.zoom) l->home.width = across * to.zoom;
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
  l->sheet_for = look_chosen_now(l, NULL);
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
  slide->chosen = look_chosen_now(l, NULL);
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
  look_follow_the_rest(l);
  look_view now = view_now(l);
  look_view left = l->shown;
  if (left.width <= 0 || !same_scene(&left, &now)) { // Nothing is left of what was shown before.
    l->shown = left = now;
    moved_to(l, &now, 0);
    l->slide.on = false;
  } else if (!same_pose(asked, &left.pose)) {
    left.pose = *asked;
    left.chosen = look_chosen_now(l, NULL);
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
        l->slide.chosen != look_chosen_now(l, NULL))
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
  ses_view_let_go(l->ses); // It ends anyway, and what it chooses is chosen before the view turns.
  look_note_choice(l);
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
  look_need n = look_need_as_in(l, about(&f), &before, true);
  const look_sight had = look_sight_of(l, n.about, &before);
  const float shown = look_worth(l, &n, &before);
  if (f.who == NOBODY || (had.large && !had.middle))
    ses_view_set_mode(l->ses, mode);
  else
    ses_view_turn(l->ses, mode, n.about);
  look_view after = view_now(l);
  if (back) {
    const look_view again = look_posed(l, &after, stretch_of(l, &old));
    // Under a sheet that came since, the thing isn't where somebody saw it. Then it stays where it is now.
    const float covers = after.scene_at.h - after.free.h, covered = old.scene_at.h - old.free.h;
    const bool sheet = l->way == LOOK_CANVAS && l->sides.sheet && look_chosen_now(l, NULL);
    const bool under = sheet && f.who != NOBODY && covers > covered + 0.01f;
    const bool as_before = is_as_in(l, &old, &f) && !under;
    // What is cut off anyway may be so there as well, if no more of it is.
    const bool no_less = n.part < 1 && look_worth(l, &n, &again) >= shown - 0.01f;
    back = as_before || no_less || look_holds(l, &n, &again);
    if (back) ses_view_set_pose(l->ses, again.pose);
    if (as_before) { // What was cut off there may be so again.
      n = look_need_as_in(l, about(&f), &old, false);
      n.seen = look_sight_of(l, n.about, &old).seen;
    }
    after = view_now(l);
  }
  // Nor may a sheet have come over it since.
  bool same = back && old.width == after.width && fabsf(old.free.h - after.free.h) < 0.01f;
  if (!same && f.who != NOBODY) ses_view_set_pose(l->ses, look_nearest(l, &n, &after));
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
