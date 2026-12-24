// Somebody who changes the arrangement now and then, in a window of any size, with a game in between, two
// changes at once, or before what they did last has come to rest. On arrival this asks what the rule
// promises: what F brought close is as F would show it there, what was in view still is, and so is what was
// chosen in between. Beside something larger than the view, or with nothing in view that is chosen, the one
// who is played stays. Twice D changes nothing. Unlike the other walk it doesn't go back after every step,
// which lets every arrangement see all.
#include "look/canvas.h"
#include "view_editor/walk.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct place { // How an arrangement was left.
  bool known;          // The view has not been moved since.
  bool perhaps;        // Nobody can tell, because a panel was on its way.
  float width, height;
  char chosen[32];
  spfx_vec3 thing; // Where it stood.
  ses_lens lens;
} place;

typedef struct turned { // The last D, and what it was pressed in.
  bool known;
  float width, height;
  ses_lens before;
  ses_pose after;
  char chosen[32];
  spfx_vec3 thing;
} turned;

typedef struct watched { // Who has to stay in view.
  bool chosen, player;
  bool either; // Somebody may argue which of them.
} watched;

typedef struct wander {
  walk w;
  turned turned;
  place left[LOOK_WAYS];
  char close[32];   // What F brought close, while nobody has moved the view.
  char home[32];    // What was chosen where the view was moved last,
  bool home_is_new; // if that has been found out.
  ses_pose arrived; // To tell whether the view was moved here, and not moved back.
  bool framed;      // F counts as a movement in any case.
  bool in_a_hurry;  // Nothing has come to rest after the last step.
  bool unsure;      // A panel was still on its way, so `arrived` is too early.
  bool large;       // The ground, the sky and groups are chosen as well.
} wander;

static void forget_views(wander *v, bool perhaps) {
  v->home_is_new = true;
  for (int i = 0; i < LOOK_WAYS; i++) {
    place *p = &v->left[i];
    p->perhaps = perhaps && (p->known || p->perhaps);
    p->known = false;
  }
}

static bool same_lens(const ses_lens *a, const ses_lens *b) {
  return spfx_vec3_distance(a->position, b->position) <= a->height * 1e-4f &&
         fabsf(b->height - a->height) <= a->height * 1e-4f;
}

// How much of something is in view by the editor's own measure: 1 is what it calls enough. NULL: of what is
// chosen.
static float measured(desk *d, const char *name) {
  ses_item item = {0};
  if (name) item = desk_item(d, name);
  const ses_pose pose = ses_view_pose(d->ses);
  const spfx_rect free = look_free_pixels(d->look);
  ses_measure m;
  if (!ses_view_measure(d->ses, name ? &item : NULL, &pose, look_scene_pixels(d->look), free, &m)) return 0;
  if (m.area <= 0) return 0;
  const spfx_rect b = m.bounds;
  const float x = fmaxf(b.x, free.x), y = fmaxf(b.y, free.y);
  const float w = fminf(b.x + b.w, free.x + free.w) - x, h = fminf(b.y + b.h, free.y + free.h) - y;
  bool filled = w > 0 && h > 0 && m.inside >= w * h / 2; // Of something long, half of what fits into it.
  const float along = filled ? 2 * w * h / (fminf(b.w, free.w) * fminf(b.h, free.h)) : 0;
  return fmaxf(along, fmaxf(2 * m.inside / m.area, 8 * m.inside / (free.w * free.h)));
}

// The same of what is chosen, or will be in view of it, by the thing itself. Groups have none.
static float in_view(desk *d) {
  static const char *const groups[] = {"Ground", "Coins", "Level"};
  for (size_t i = 0; i < LOOK_COUNT(groups); i++)
    if (!strcmp(desk_chosen(d), groups[i])) return measured(d, NULL);
  float k = look_pixels_per_point(d->look);
  const spfx_rect p = look_free_pixels(d->look), free = {p.x / k, p.y / k, p.w / k, p.h / k};
  return part_in_view(d, &free);
}

static bool is_in_view(desk *d) { // Clearly, so that nobody argues about the edge.
  return in_view(d) >= 1.4f;
}

// With depth the pictures and the models of this group lie apart, and if there is no room for both, the
// larger kind is shown.
static bool is_apart(desk *d) {
  return ses_view_get_mode(d->ses) == SES_VIEW_3D && !strcmp(desk_chosen(d), "Level");
}

// Larger than twice the view, or close to that, or a group whose parts lie far apart.
static bool is_large(desk *d) {
  const ses_pose pose = ses_view_pose(d->ses);
  const spfx_rect free = look_free_pixels(d->look);
  ses_measure m;
  if (!ses_view_measure(d->ses, NULL, &pose, look_scene_pixels(d->look), free, &m)) return false;
  const spfx_rect b = m.bounds;
  if (b.w <= free.w && b.h <= free.h) return false;
  return b.w > 1.6f * free.w || b.h > 1.6f * free.h || m.area < b.w * b.h / 6;
}

static watched who_is_in_view(const wander *v) {
  desk *d = (desk *)&v->w.d;
  // Not what is only there while the view is on its way elsewhere.
  bool passing = v->in_a_hurry && measured(d, NULL) < 1;
  watched who = {.chosen = d->look->chosen_count && is_in_view(d) && !passing};
  const float fox = measured(d, "Fox");
  who.player = (!who.chosen || is_large(d)) && fox >= 1.4f;
  who.either = !who.player && who.chosen && is_large(d) && fox >= 0.6f;
  return who;
}

static void check_still_there(wander *v, watched who) {
  desk *d = &v->w.d;
  if (d->look->chosen_count && in_view(d) >= (is_apart(d) ? 0.3f : 0.6f)) return;
  if (who.player || who.either ? measured(d, "Fox") >= 0.6f : !who.chosen) return;
  test_fail(__FILE__, __LINE__, "%s: %s is out of view", v->w.steps, who.player ? "Fox" : desk_chosen(d));
  v->w.wrong = true;
}

static spfx_vec3 stands_at(desk *d) {
  ses_lens lens = ses_lens_edit(d->ses);
  ses_box box = {0};
  ses_item item;
  if (ses_selection(d->ses, &item, 1) != 1) return (spfx_vec3){0, 0, 0};
  ses_bounds(d->ses, item.entity, &lens, &box);
  spfx_vec3 at = spfx_vec3_lerp(box.min, box.max, 0.5f);
  if (box.layers) at.z = 0; // With depth the arrows move it to and fro, and a flat picture looks the same.
  return at;
}

// Until everything rests, or not.
static void rest(wander *v, int frames) {
  v->in_a_hurry = draw(&v->w, 4) == 0;
  if (v->in_a_hurry) say_step(&v->w, "at once");
  desk_frames(&v->w.d, v->in_a_hurry ? 1 + (int)draw(&v->w, 6) : frames);
}

static void choose_one(wander *v) {
  enum { SMALL = 6 };
  static const char *const names[] = {"Fox",        "Well",   "High coin", "Signpost", "Gate",
                                      "Ledge coin", "Ground", "Coins",     "Sky",      "Level"};
  desk *d = &v->w.d;
  const char *name = names[draw(&v->w, v->large ? LOOK_COUNT(names) : SMALL)];
  bool list = draw(&v->w, 2);
  say_step(&v->w, name);
  ses_lens before = lens_to_be(d);
  if (!list) {
    desk_select(d, name);     // As a click does it, which moves nothing but what lies under the sheet.
    list = in_view(d) < 1.4f; // Nobody can click on what isn't there.
  }
  if (list) {
    say_step(&v->w, "by the list");
    d->look->wanted = desk_item(d, name);
    look_ask(d->look, LOOK_DO_CHOOSE, 0);
    spfx_ui_invalidate(d->look->ui, d->look->screen);
    desk_frames(d, 1);
    rest(v, 40);
    CHECK_STR(desk_chosen(d), name);
    if (d->look->slide.on) desk_frames(d, 20);
    float part = in_view(d);
    if (part < (is_apart(d) ? 0.3f : 0.6f)) {
      test_fail(__FILE__, __LINE__, "%s: chosen, and %.0f %% of enough of it is in view", v->w.steps,
                (double)(100 * part));
      v->w.wrong = true;
    }
  }
  ses_lens now = lens_to_be(d);
  if (!same_lens(&before, &now)) v->close[0] = 0;
}

// A panel at the side comes to stay, or goes. That is no movement of the view. An outline that goes stays
// open where it was, over whatever is there.
static void pin(wander *v) {
  desk *d = &v->w.d;
  look_do what = draw(&v->w, 2) ? LOOK_DO_PIN_CARD : LOOK_DO_PIN_OUTLINE;
  if (d->look->way != LOOK_CANVAS || d->look->sides.sheet || !look_can(d->look, what, NULL)) return;
  say_step(&v->w, what == LOOK_DO_PIN_CARD ? "pin card" : "pin outline");
  bool over = what == LOOK_DO_PIN_OUTLINE && d->look->outline_pinned;
  const watched before = who_is_in_view(v);
  ses_pose pose = ses_view_pose(d->ses);
  bool moved = memcmp(&v->arrived, &pose, sizeof(pose)) != 0;
  look_ask(d->look, what, 0);
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_frames(d, 1);
  rest(v, 40);
  if (moved) v->framed = true;
  v->arrived = ses_view_pose(d->ses);
  v->unsure |= v->in_a_hurry;
  const float under = d->look->chosen_count ? part_in_view(d, NULL) : share_of(d, "Fox");
  if (v->in_a_hurry || (over && under >= 0.45f)) return;
  check_still_there(v, before);
}

// What is chosen goes some steps to one side.
static void move_thing(wander *v) {
  static const uint32_t arrows[] = {SPFX_UI_KEY_UP, SPFX_UI_KEY_DOWN, SPFX_UI_KEY_LEFT, SPFX_UI_KEY_RIGHT};
  desk *d = &v->w.d;
  if (d->look->chosen_count != 1) return;
  char what[32];
  uint32_t arrow = arrows[draw(&v->w, 4)];
  int times = 1 + (int)draw(&v->w, 8);
  snprintf(what, sizeof(what), "moved %d times", times);
  say_step(&v->w, what);
  spfx_ui_focus(d->look->ui, (spfx_ui_id){0});
  for (int i = 0; i < times; i++) desk_key(d, SPFX_UI_MOD_SHIFT, arrow);
  desk_frames(d, 4);
}

// To depth or back. What is chosen and in view stays there, and right after another D all is as before that.
static void turn(wander *v) {
  desk *d = &v->w.d;
  const look *l = d->look;
  say_step(&v->w, "D");
  const watched who = who_is_in_view(v);
  const ses_pose pose = ses_view_pose(d->ses);
  const turned last = v->turned;
  bool rests = !v->in_a_hurry && !l->slide.on;
  bool same = !l->chosen_count ||
              (!strcmp(last.chosen, desk_chosen(d)) && spfx_vec3_distance(last.thing, stands_at(d)) < 1e-4f);
  bool back = same && !memcmp(&pose, &last.after, sizeof(pose)) && last.width == l->scene.w &&
              last.height == l->scene.h;
  turned now = {.known = rests, .width = l->scene.w, .height = l->scene.h, .before = lens_to_be(d)};
  desk_do(d, LOOK_DO_MODE);
  rest(v, 30);
  v->framed = true;
  v->close[0] = 0;
  now.after = ses_view_pose(d->ses);
  now.thing = stands_at(d);
  snprintf(now.chosen, sizeof(now.chosen), "%s", desk_chosen(d));
  v->turned = now;
  if (!back) check_still_there(v, who);
  if (!back || !last.known || !rests) return; // Nobody knows what was on its way then.
  const ses_lens lens = lens_to_be(d);
  if (same_lens(&last.before, &lens)) return;
  test_fail(__FILE__, __LINE__, "%s: twice D, and the view is another one", v->w.steps);
  v->w.wrong = true;
}

// To another arrangement: with a game in between, by way of the third one, or as most people do it.
static void change_to(wander *v, look_way to) {
  desk *d = &v->w.d;
  uint32_t how = draw(&v->w, 12);
  if (how == 0) {
    say_step(&v->w, "play");
    desk_play(d);
    look_set_way(d->look, to);
    desk_frames(d, 10);
    desk_stop(d);
  } else if (how < 3) {
    look_way third = (look_way)(LOOK_WAYS * (LOOK_WAYS - 1) / 2 - to - d->look->way);
    say_step(&v->w, desk_way_names[third]);
    look_set_way(d->look, third);
  }
  say_step(&v->w, desk_way_names[to]);
  switch_to(d, to);
}

// As large and as high up as F shows it here. The view stays as it is. From left to right it stands on the
// side that the card leaves, and either is fine.
static void check_close(wander *v) {
  desk *d = &v->w.d;
  spfx_rect is = {0}, would = {0};
  ses_pose pose = ses_view_pose(d->ses);
  CHECK(look_chosen_rect(d->look, &is));
  ses_view_frame(d->ses, look_close_pixels(d->look), true, 0);
  CHECK(look_chosen_rect(d->look, &would));
  ses_view_set_pose(d->ses, pose);
  // On the other side of the card, the models in it look a little different.
  const float off = is_apart(d) ? 0.1f * would.h : 1;
  if (fabsf(is.h - would.h) <= off && fabsf(is.y - would.y) <= off) return;
  test_fail(__FILE__, __LINE__, "%s: %.0f points high at %.0f, and F shows it %.0f high at %.0f", v->w.steps,
            (double)is.h, (double)is.y, (double)would.h, (double)would.y);
  v->w.wrong = true;
}

static void go(wander *v) {
  desk *d = &v->w.d;
  const look *l = d->look;
  look_way from = l->way, to = (look_way)((from + 1 + draw(&v->w, LOOK_WAYS - 1)) % LOOK_WAYS);
  place here = {.known = true, .width = l->scene.w, .height = l->scene.h, .lens = lens_to_be(d)};
  here.thing = stands_at(d);
  snprintf(here.chosen, sizeof(here.chosen), "%s", desk_chosen(d));
  bool any = l->chosen_count > 0;
  const watched who = who_is_in_view(v);
  ses_pose pose = ses_view_pose(d->ses);
  if (v->framed || memcmp(&v->arrived, &pose, sizeof(pose)) != 0) forget_views(v, v->unsure && !v->framed);
  v->framed = false;
  if (v->home_is_new) snprintf(v->home, sizeof(v->home), "%s", here.chosen);
  v->home_is_new = false;
  v->left[from] = here;
  change_to(v, to);

  const place *was = &v->left[to];
  ses_lens now = lens_to_be(d);
  bool wide = was->known && was->width == l->scene.w, same_size = wide && was->height == l->scene.h;
  bool same = strcmp(was->chosen, here.chosen) == 0, stays = same_lens(&was->lens, &now);
  if (same_size && (!any || (same && spfx_vec3_distance(was->thing, here.thing) < 1e-4f))) {
    if (!stays) test_fail(__FILE__, __LINE__, "%s: the view is another one", v->w.steps);
    v->w.wrong |= !stays;
  } else if (any && !same_size && !v->unsure && !strcmp(v->close, here.chosen)) {
    check_close(v);
  } else {
    bool chosen_since = wide ? !same : strcmp(v->home, here.chosen) != 0;
    if (!was->perhaps)
      check_still_there(v, (watched){who.chosen || (any && chosen_since), who.player, who.either});
    if (any && !(wide && stays)) v->close[0] = 0; // Perhaps the view was moved to show it.
    if (chosen_since) snprintf(v->home, sizeof(v->home), "%s", here.chosen); // It has been shown now.
  }
  v->arrived = ses_view_pose(d->ses);
  v->unsure = false;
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

static void wander_on(uint32_t seed, bool deep, bool large) {
  wander v = {.w.at = seed, .large = large};
  walk *w = &v.w;
  if (!desk_open_sized(&w->d, "wander", LOOK_CANVAS, 1440, 900)) return;
  if (deep) desk_do(&w->d, LOOK_DO_MODE);
  forget_views(&v, false);
  v.arrived = ses_view_pose(w->d.ses);
  int i = 0;
  while (i++ < 60 && !w->wrong) {
    switch (draw(w, 14)) {
    case 0:
    case 1: choose_one(&v); break;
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
      rest(&v, 30);
      v.framed = true;
      snprintf(v.close, sizeof(v.close), "%s", desk_chosen(&w->d));
      break;
    case 4:
      move_view(w);
      v.framed = true; // Also if it is moved back.
      desk_frames(&w->d, 60);
      v.close[0] = 0;
      break;
    case 5: another_size(&v); break;
    case 6: move_thing(&v); break;
    case 7: pin(&v); break;
    case 8: turn(&v); break;
    default: go(&v);
    }
  }
  if (w->wrong) test_fail(__FILE__, __LINE__, "seed %u, step %d", seed, i);
  desk_close(&w->d);
}

TEST(what_is_promised_on_arrival_holds_wherever_somebody_comes_from) {
  wander_on(286, false, false); // These are walks that found something.
  wander_on(1087, false, false);
}

TEST(what_is_promised_on_arrival_holds_with_depth) {
  wander_on(210, true, false);
  wander_on(297, true, false);
}

TEST(what_is_promised_on_arrival_holds_with_large_things_and_groups) {
  wander_on(220, false, true);
  wander_on(753, true, true);
}
