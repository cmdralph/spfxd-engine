// Somebody who does this and that in no order, in 2D and with depth. After every step the editor comes to
// rest, a change of the arrangement and back changes nothing, the card is clear of what was brought close,
// and no step moves the view that isn't about the view.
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

// Whether what is chosen counts as seen, so that choosing it moves nothing.
static bool in_view(desk *d) {
  spfx_rect r = {0}, free = look_free_pixels(d->look);
  float k = look_pixels_per_point(d->look);
  if (!look_chosen_rect(d->look, &r)) return look_nowhere(d->look);
  float x = fminf((r.x + r.w) * k, free.x + free.w) - fmaxf(r.x * k, free.x);
  float y = fminf((r.y + r.h) * k, free.y + free.h) - fmaxf(r.y * k, free.y);
  return x > 0 && y > 0 && x * y >= r.w * r.h * k * k / 2;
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
