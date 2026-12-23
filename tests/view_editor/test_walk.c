// Somebody who does this and that in no order, in 2D and with depth. After every step the editor comes to
// rest, a change of the arrangement and back changes nothing, the card is clear of what was brought close,
// and no step moves the view that isn't about the view.
//
// The second walk leaves out the change and back, because that lets every arrangement see every step. Instead
// it changes to one of them now and then, in a window of any size, and asks what the rule promises on
// arrival: what F brought close is as F would show it there, and what was chosen in between is in view.
#include "look/canvas.h"
#include "view_editor/switch.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct walk {
  desk d;
  uint32_t at;     // Of the numbers that decide.
  bool close;      // F was the last thing that was about the view, and is about what is chosen.
  bool made_room;  // And neither the outline nor the hand has changed since where the card may stand.
  bool gone;       // What was chosen is deleted. The next step brings it back first.
  bool wrong;      // It ends with the first step that did something wrong.
  char steps[600]; // For the message, the last ones.
} walk;

static uint32_t draw(walk *w, uint32_t below) {
  w->at ^= w->at << 13;
  w->at ^= w->at >> 17;
  w->at ^= w->at << 5;
  return w->at % below;
}

static void say_step(walk *w, const char *what) {
  size_t used = strlen(w->steps), more = strlen(what) + 2;
  if (used + more >= sizeof(w->steps)) {
    memmove(w->steps, w->steps + used / 2, used - used / 2 + 1);
    used -= used / 2;
  }
  snprintf(w->steps + used, sizeof(w->steps) - used, "%s; ", what);
}

// Whether what is chosen counts as seen, so that choosing it moves nothing: half of it, or an eighth of the
// room.
static bool in_view(desk *d) {
  spfx_rect r = {0}, free = look_free_pixels(d->look);
  float k = look_pixels_per_point(d->look);
  if (!look_chosen_rect(d->look, &r)) return look_nowhere(d->look);
  float x = fminf((r.x + r.w) * k, free.x + free.w) - fmaxf(r.x * k, free.x);
  float y = fminf((r.y + r.h) * k, free.y + free.h) - fmaxf(r.y * k, free.y);
  return x > 0 && y > 0 && (x * y >= r.w * r.h * k * k / 2 || x * y >= free.w * free.h / 8);
}

static void choose(walk *w) {
  static const char *const names[] = {"Fox", "Well",  "High coin", "Signpost",
                                      "Sky", "Hills", "Night",     "Ground"};
  desk *d = &w->d;
  const char *name = names[draw(w, LOOK_COUNT(names))];
  say_step(w, name);
  bool same = strcmp(desk_chosen(d), name) == 0;
  seen before = seen_now(d);
  desk_select(d, name);
  bool stays = in_view(d) && !d->look->sides.sheet;
  desk_frames(d, 20);
  before.card = seen_now(d).card; // It has a place for each thing.
  if (stays) w->wrong |= !check_same_view(d, &before, w->steps);
  w->close &= same;
}

// Nothing is chosen any more, and the view stays.
static void let_go(walk *w) {
  desk *d = &w->d;
  w->gone = draw(w, 2) && look_can(d->look, LOOK_DO_DELETE, NULL);
  say_step(w, w->gone ? "delete" : "nothing");
  seen before = seen_now(d);
  if (w->gone)
    desk_do(d, LOOK_DO_DELETE);
  else
    ses_select_none(d->ses);
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_frames(d, 20);
  before.card = (spfx_rect){0};
  w->wrong |= !check_same_view(d, &before, w->steps);
  w->close = false;
}

static void bring_back(walk *w) {
  if (!w->gone) return;
  w->gone = false;
  say_step(w, "undo");
  desk_do(&w->d, LOOK_DO_UNDO);
  desk_frames(&w->d, 30);
}

static void move_view(walk *w) {
  desk *d = &w->d;
  spfx_rect s = d->look->scene;
  float x = s.x + s.w / 2, y = s.y + s.h / 4;
  switch (draw(w, 4)) {
  case 0:
    say_step(w, "closer");
    desk_do(d, LOOK_DO_CLOSER);
    break;
  case 1:
    say_step(w, "further");
    desk_do(d, LOOK_DO_FURTHER);
    break;
  case 2:
    say_step(w, "wheel");
    desk_move(d, x, y);
    desk_wheel(d, 0, draw(w, 2) ? 1 : -1);
    break;
  default:
    say_step(w, "drag");
    desk_right_drag(d, x, y, x + (float)draw(w, 200) - 100, y + 20 + (float)draw(w, 60));
  }
  w->close = false;
}

static void move_card(walk *w) {
  desk *d = &w->d;
  spfx_rect card = seen_now(d).card;
  if (!(card.w > 0)) return;
  say_step(w, "card");
  float x = card.x + 150, y = card.y + 20;
  desk_drag(d, x, y, 200 + (float)draw(w, (uint32_t)d->width - 400), 40 + (float)draw(w, 200));
  w->made_room = false; // It lies wherever the hand wants it.
}

static void pin(walk *w, look_do what) {
  look_ask(w->d.look, what, 0);
  spfx_ui_invalidate(w->d.look->ui, w->d.look->screen);
  desk_frames(&w->d, 40);
}

// A panel at the side leaves the same stretch in view, and all of it is back when it floats again.
static void pin_and_let_go(walk *w) {
  desk *d = &w->d;
  look_do what = draw(w, 2) ? LOOK_DO_PIN_CARD : LOOK_DO_PIN_OUTLINE;
  if (d->look->way != LOOK_CANVAS || d->look->sides.sheet || !look_can(d->look, what, NULL)) return;
  say_step(w, what == LOOK_DO_PIN_CARD ? "pin card" : "pin outline");
  w->made_room = false; // The outline is open now.
  seen before = seen_now(d);
  float across = d->look->scene.w / before.zoom;
  pin(w, what);
  // The view of a flat scene can't go further away than this.
  across = fminf(across, d->look->scene.w / ses_view_feel(d->ses)->zoom_min);
  float now = d->look->scene.w / ses_view_zoom(d->ses);
  if (before.lens.flat && fabsf(now - across) > across * 5e-3f) {
    test_fail(__FILE__, __LINE__, "%s: %.0f points of the scene are in view instead of %.0f", w->steps,
              (double)now, (double)across);
    w->wrong = true;
  }
  pin(w, what);
  before.card = seen_now(d).card; // It is placed once more when it floats again.
  w->wrong |= !check_same_view(d, &before, w->steps);
}

static void step(walk *w) {
  desk *d = &w->d;
  bring_back(w);
  seen before = seen_now(d);
  bool view = false;
  switch (draw(w, 10)) {
  case 0:
  case 1: choose(w); return;
  case 2:
    say_step(w, "F");
    if (!look_nowhere(d->look)) w->close = w->made_room = view = true;
    desk_do(d, LOOK_DO_FRAME);
    break;
  case 3:
    say_step(w, "Home");
    desk_do(d, LOOK_DO_HOME);
    w->close = false;
    view = true;
    break;
  case 4:
    move_view(w);
    view = true;
    break;
  case 5: move_card(w); break;
  case 6:
    if (d->look->way != LOOK_CANVAS) return;
    say_step(w, "outline");
    desk_do(d, LOOK_DO_LIST);
    w->made_room = false;
    break;
  case 7: pin_and_let_go(w); return;
  case 8: let_go(w); return;
  default: {
    look_way way = (look_way)draw(w, LOOK_WAYS);
    say_step(w, desk_way_names[way]);
    switch_to(d, way);
    return;
  }
  }
  desk_frames(d, 30);
  before.card = seen_now(d).card;
  if (!view) w->wrong |= !check_same_view(d, &before, w->steps);
}

static void check_rest(walk *w) {
  desk *d = &w->d;
  seen before = seen_now(d);
  desk_frames(d, 15);
  w->wrong |= ses_busy(d->ses) || !check_same_view(d, &before, w->steps);
}

// Whether the card, where nobody has dragged it, fits beside the thing as it is now.
static bool fits_beside(const look *l, spfx_rect thing) {
  float left = fmaxf(canvas_left(l), CANVAS_MARGIN), right = l->scene.w - CANVAS_MARGIN;
  float side = fmaxf(thing.x - left, right - thing.x - thing.w);
  return !l->card.moved && side >= CANVAS_CARD_W + CANVAS_MARGIN;
}

static void check_clear_of_it(walk *w) {
  look *l = w->d.look;
  spfx_rect thing, card = seen_now(&w->d).card;
  if (!w->close || !(card.w > 0) || !look_chosen_rect(l, &thing)) return;
  bool makes_room = look_close_pixels(l).w < look_free_pixels(l).w; // Else it needs all there is.
  if (!(w->made_room && makes_room) && !fits_beside(l, thing)) return;
  if (card.x >= thing.x + thing.w || thing.x >= card.x + card.w || card.y >= thing.y + thing.h ||
      thing.y >= card.y + card.h)
    return;
  w->wrong = true;
  test_fail(__FILE__, __LINE__, "%s: the card at %.0f lies over the thing at %.0f to %.0f%s", w->steps,
            (double)card.x, (double)thing.x, (double)(thing.x + thing.w), l->card.moved ? ", dragged" : "");
}

static void walk_on(uint32_t seed, int width, bool deep) {
  walk w = {.at = seed};
  if (!desk_open_sized(&w.d, "walk", LOOK_CANVAS, width, width * 2 / 3)) return;
  if (deep) desk_do(&w.d, LOOK_DO_MODE);
  int i = 0;
  while (i++ < 40 && !w.wrong) {
    step(&w);
    check_rest(&w);
    check_clear_of_it(&w);
    w.wrong |= !check_round_trips(&w.d, w.steps);
  }
  if (w.wrong) test_fail(__FILE__, __LINE__, "seed %u, %d wide, step %d", seed, width, i);
  desk_close(&w.d);
}

TEST(a_walk_through_the_arrangements_in_a_large_window) {
  walk_on(11, 1440, false);
}

TEST(a_walk_through_the_arrangements_with_depth) {
  walk_on(12, 1200, true);
}

TEST(a_walk_through_the_arrangements_in_a_narrow_window) {
  walk_on(13, 800, false);
}

// ---- Now here, now there ----

typedef struct place { // How an arrangement was left.
  bool known;          // The view has not been moved since.
  float width, height;
  char chosen[32];
  ses_lens lens;
} place;

typedef struct wander {
  walk w;
  place left[LOOK_WAYS];
  char close[32];                // What F brought close, while nobody has moved the view.
  char home[32];                 // What was chosen where the view was moved last,
  bool home_has_it, home_is_new; // whether it was in view there, and whether that is still to be found out.
  ses_pose arrived;              // To tell whether the view was moved here, and not moved back.
  bool framed;                   // F counts as a movement in any case.
} wander;

static void forget_views(wander *v) {
  v->home_is_new = true;
  for (int i = 0; i < LOOK_WAYS; i++) v->left[i].known = false;
}

static bool same_lens(const ses_lens *a, const ses_lens *b) {
  return spfx_vec3_distance(a->position, b->position) <= a->height * 1e-4f &&
         fabsf(b->height - a->height) <= a->height * 1e-4f;
}

static void choose_small(wander *v) {
  static const char *const names[] = {"Fox", "Well", "High coin", "Signpost", "Lantern", "Ledge coin"};
  desk *d = &v->w.d;
  const char *name = names[draw(&v->w, LOOK_COUNT(names))];
  bool list = draw(&v->w, 2);
  say_step(&v->w, name);
  if (list) say_step(&v->w, "by the list");
  ses_lens before = ses_lens_edit(d->ses);
  if (list) {
    d->look->wanted = desk_item(d, name);
    look_ask(d->look, LOOK_DO_CHOOSE, 0);
    spfx_ui_invalidate(d->look->ui, d->look->screen);
    desk_frames(d, 40);
    CHECK_STR(desk_chosen(d), name);
  } else {
    desk_select(d, name); // As a click does it, which moves nothing but what lies under the sheet.
  }
  ses_lens now = ses_lens_edit(d->ses);
  if (!same_lens(&before, &now)) v->close[0] = 0;
}

// As large and as high up as F shows it here. The view stays as it is.
static void check_close(wander *v) {
  desk *d = &v->w.d;
  spfx_rect is = {0}, would = {0};
  ses_pose pose = ses_view_pose(d->ses);
  CHECK(look_chosen_rect(d->look, &is));
  ses_view_frame(d->ses, look_close_pixels(d->look), true, 0);
  CHECK(look_chosen_rect(d->look, &would));
  ses_view_set_pose(d->ses, pose);
  if (fabsf(is.h - would.h) <= 1 && fabsf(is.y - would.y) <= 1) return;
  test_fail(__FILE__, __LINE__, "%s: %.0f points high at %.0f, and F shows it %.0f high at %.0f", v->w.steps,
            (double)is.h, (double)is.y, (double)would.h, (double)would.y);
  v->w.wrong = true;
}

static void go(wander *v) {
  desk *d = &v->w.d;
  const look *l = d->look;
  look_way from = l->way, to = (look_way)((from + 1 + draw(&v->w, LOOK_WAYS - 1)) % LOOK_WAYS);
  place here = {.known = true, .width = l->scene.w, .height = l->scene.h, .lens = ses_lens_edit(d->ses)};
  snprintf(here.chosen, sizeof(here.chosen), "%s", desk_chosen(d));
  bool any = l->chosen_count > 0, seen_here = any && in_view(d);
  ses_pose pose = ses_view_pose(d->ses);
  if (v->framed || memcmp(&v->arrived, &pose, sizeof(pose)) != 0) forget_views(v);
  v->framed = false;
  if (v->home_is_new) {
    snprintf(v->home, sizeof(v->home), "%s", here.chosen);
    v->home_has_it = seen_here;
    v->home_is_new = false;
  }
  v->left[from] = here;
  say_step(&v->w, desk_way_names[to]);
  switch_to(d, to);

  const place *was = &v->left[to];
  ses_lens now = ses_lens_edit(d->ses);
  bool wide = was->known && was->width == l->scene.w, same_size = wide && was->height == l->scene.h;
  bool same = strcmp(was->chosen, here.chosen) == 0, stays = same_lens(&was->lens, &now);
  if (same_size && (same || !any)) {
    if (!stays) test_fail(__FILE__, __LINE__, "%s: the view is another one", v->w.steps);
    v->w.wrong |= !stays;
  } else if (any && !same_size && !strcmp(v->close, here.chosen)) {
    check_close(v);
  } else {
    bool promised = wide ? !same : strcmp(v->home, here.chosen) != 0 || v->home_has_it;
    if (seen_here && promised && !in_view(d)) {
      test_fail(__FILE__, __LINE__, "%s: %s is out of view", v->w.steps, here.chosen);
      v->w.wrong = true;
    }
    if (any && !(wide && stays)) v->close[0] = 0; // Perhaps the view was moved to show it.
  }
  v->arrived = ses_view_pose(d->ses);
}

static void another_size(wander *v) {
  static const int sizes[][2] = {{1440, 900}, {1440, 600},  {1200, 900}, {1200, 640},
                                 {1000, 700}, {1920, 1080}, {800, 700}};
  desk *d = &v->w.d;
  const int *size = sizes[draw(&v->w, LOOK_COUNT(sizes))];
  char what[32];
  snprintf(what, sizeof(what), "%d x %d", size[0], size[1]);
  say_step(&v->w, what);
  desk_resize(d, size[0], size[1]);
  desk_frames(d, 30);
}

static void wander_on(uint32_t seed, bool deep) {
  wander v = {.w.at = seed};
  walk *w = &v.w;
  if (!desk_open_sized(&w->d, "wander", LOOK_CANVAS, 1440, 900)) return;
  if (deep) desk_do(&w->d, LOOK_DO_MODE);
  forget_views(&v);
  v.arrived = ses_view_pose(w->d.ses);
  int i = 0;
  while (i++ < 60 && !w->wrong) {
    switch (draw(w, 10)) {
    case 0:
    case 1: choose_small(&v); break;
    case 2:
      say_step(w, "nothing");
      ses_select_none(w->d.ses);
      spfx_ui_invalidate(w->d.look->ui, w->d.look->screen);
      desk_frames(&w->d, 20);
      break;
    case 3:
      if (!w->d.look->chosen_count) break;
      say_step(w, "F");
      desk_do(&w->d, LOOK_DO_FRAME);
      desk_frames(&w->d, 30);
      v.framed = true;
      snprintf(v.close, sizeof(v.close), "%s", desk_chosen(&w->d));
      break;
    case 4:
      move_view(w);
      desk_frames(&w->d, 60);
      v.close[0] = 0;
      break;
    case 5: another_size(&v); break;
    default: go(&v);
    }
  }
  if (w->wrong) test_fail(__FILE__, __LINE__, "seed %u, step %d", seed, i);
  desk_close(&w->d);
}

TEST(what_is_promised_on_arrival_holds_wherever_somebody_comes_from) {
  wander_on(404, false); // These are walks that found something.
  wander_on(691, false);
}

TEST(what_is_promised_on_arrival_holds_with_depth) {
  wander_on(225, true);
  wander_on(285, true);
}
