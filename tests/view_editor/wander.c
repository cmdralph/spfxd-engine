// Somebody who works in no order: clicks, chooses in the list, gathers several things, moves them, pins
// panels, changes the arrangement, the window and between 2D and 3D, with a game in between, two changes at
// once, or before the last one has come to rest. After every step the walk asks what the rules of the view
// promise, and works out by itself whom the view follows. It doesn't go back after every step, which lets
// every arrangement see all. At an edge of a rule both sides of a narrow band pass; each use is counted
// (SPFX_WANDER_COUNTS).
#include "view_editor/wander.h"

#include "view_editor/rules.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { CHOSEN = 1, PLAYER = 2, NOBODY = 4, KEYS = LOOK_WAYS * 4 };

typedef struct judged {
  unsigned who, why; // Whom the view may be following, and which edges leave that open.
} judged;
typedef struct place { // A view that somebody left: an arrangement with its pinned panels, or the last D.
  tri known, closed;   // NO: the view has been moved since. And what F had brought close in it.
  edge why;            // Why nobody can tell, with MAYBE.
  float width, height, stretch;
  float low; // Where the free part ended below: a sheet may have come since.
  uint64_t close;
  judged who; // Whom the view followed then, what of it was whole, and in which step.
  bool chosen_whole, fox_whole;
  float chosen_part, fox_part; // By `measured`.
  bool panel;                  // Whether only a panel comes or goes now.
  int step;
  ses_view_mode mode; // The one that D led to.
  ses_lens lens;
  ses_pose pose;
} place;
typedef struct moved {         // The step before this one, if it moved what is chosen.
  int step, chosen_at, fox_at; // The last two as they were until then.
  ses_box from;
} moved;
typedef struct wander {
  walk w;
  moved last;
  place turned, left[KEYS];
  uint64_t chosen, close;                // What is chosen (look_chosen_key) and what F brought close.
  uint32_t choice;                       // And look.choice.
  tri closed;                            // Whether nobody has moved the view since F.
  int step, chosen_at, fox_at, moved_at; // When it was chosen or moved, the Fox was, and a person moved.
  float home, sized, found; // The stretch that a person last chose, one since a new size, and one
                            // that something chosen since needed.
  bool large;               // The ground, the sky and groups are chosen as well.
  bool sliding;             // A panel was still on its way when this step began.
  bool arrived;             // From another arrangement, and no panel has taken its room here since.
  int checks, excused[EDGE_COUNT];
} wander;

#define FAIL(v, ...) (test_fail(__FILE__, __LINE__, __VA_ARGS__), (v)->w.wrong = true)
static void excuse(wander *v, unsigned why) {
  for (int i = 0; i < EDGE_COUNT; i++) v->excused[i] += (why >> i) & 1;
}

static tri since(const wander *v, int step, unsigned *why) {
  if (step > v->moved_at) return YES;
  if (step < v->moved_at || !step) return NO;
  *why |= 1u << EDGE_BY_LIST;
  return MAYBE;
}

// Rule 1: whom the view follows, judged by the view that somebody leaves.
static judged followed(wander *v, bool arrangement) {
  desk *d = &v->w.d;
  judged j = {0};
  const sight fox = see_named(d, "Fox"), chosen = see(d, NULL);
  tri in_view = NO, large = NO, fresh = NO, some = NO, fetched = NO, large_there = NO;
  if (chosen.placed || chosen.behind) {
    in_view = band(measured(chosen), 0.9f, 1.1f, EDGE_IN_VIEW, &j.why);
    large = is_large(chosen, &j.why);
    fresh = since(v, v->chosen_at, &j.why);
    const float trace =
        fmaxf(50 * chosen.inside / chosen.area, 1000 * chosen.inside / (chosen.free.w * chosen.free.h));
    some = chosen.placed ? band(trace, 0.5f, 2, EDGE_PARTLY, &j.why) : NO;
    fetched = arrangement ? BOTH(fresh, NOT(some)) : NO; // Rule 1b, but for the size.
    if (fetched != NO) large_there = is_large_when_shown(d, &j.why);
    const tri first = ONE_OF(BOTH(NOT(large), in_view), BOTH(NOT(large_there), fetched)); // Rules 1a and 1b.
    if (first != NO) j.who |= CHOSEN;
    if (first == YES) return j;
  }
  const tri player = band(measured(fox), 0.9f, 1.1f, EDGE_IN_VIEW, &j.why); // Rule 1c.
  if (player != NO) j.who |= PLAYER;
  if (player == YES) return j;
  const tri last = ONE_OF(BOTH(fresh, some), ONE_OF(BOTH(large, in_view), fetched)); // Rule 1d.
  if (last != NO) j.who |= CHOSEN;
  if (last != YES) j.who |= NOBODY;
  return j;
}

// Whether one of those who may be followed is treated as promised.
static bool verdict(wander *v, judged j, bool chosen_well, bool fox_well) {
  const bool chosen = (j.who & CHOSEN) != 0, fox = (j.who & PLAYER) != 0;
  const bool any = (j.who & NOBODY) || (chosen && chosen_well) || (fox && fox_well);
  if (any && ((chosen && !chosen_well) || (fox && !fox_well))) excuse(v, j.why);
  return any;
}

static void note(wander *v) { // A new choice is noted with the step it was made in, also of the same thing.
  const look *l = v->w.d.look;
  if (l->choice == v->choice) return;
  v->choice = l->choice;
  v->chosen = look_chosen_key(l);
  v->chosen_at = v->step;
}
static void moved_by_a_person(wander *v) {
  v->moved_at = v->step;
  v->arrived = false;
  v->found = 0;
  v->home = v->sized = v->sliding || v->w.d.look->slide.on ? 0 : stretch(&v->w.d);
  v->closed = NO;
  v->turned.known = NO;
  for (int i = 0; i < KEYS; i++) v->left[i] = (place){0};
}

// As a button does it. Then everything comes to rest, or the walk goes on at once.
static void ask(wander *v, look_do what) {
  look_ask(v->w.d.look, what, 0);
  spfx_ui_invalidate(v->w.d.look->ui, v->w.d.look->screen);
  const bool hurry = draw(&v->w, 10) == 0;
  if (hurry) say_step(&v->w, "at once");
  desk_frames(&v->w.d, hurry ? 2 + (int)draw(&v->w, 6) : 40); // Two, so that a panel starts.
}

// What was done only chooses, or moves a thing, which leaves the view alone.
static void check_unmoved(wander *v, const ses_lens *before, const char *what) {
  spfx_ui_invalidate(v->w.d.look->ui, v->w.d.look->screen);
  desk_frames(&v->w.d, 20);
  note(v);
  const ses_lens now = lens_to_be(&v->w.d);
  v->checks++;
  if (same_lens(before, &now)) return;
  if (v->sliding) { // By the panel, or by this.
    excuse(v, 1u << EDGE_SLIDING);
    v->home = v->sized = 0;
    for (int i = 0; i < KEYS; i++) v->left[i].known = BOTH(v->left[i].known, MAYBE);
  } else if (has_sheet(&v->w.d)) {
    excuse(v, 1u << EDGE_SHEET);
    v->home = v->sized = stretch(&v->w.d); // It is a new view, but F and D still count.
    v->arrived = false;
    for (int i = 0; i < KEYS; i++) v->left[i] = (place){0};
  } else
    FAIL(v, "%s: %s moved the view", v->w.steps, what);
}

// Whether a person can click the thing there: it, one of its parts, or for "Grass" a piece of soil is in the
// free part, under no card, and lights up.
static bool reachable(desk *d, const char *name, spfx_vec2 at) {
  const spfx_rect f = look_free_pixels(d->look);
  spfx_rect c = {0};
  if (at.x < f.x + 2 || at.y < f.y + 2 || at.x > f.x + f.w - 2 || at.y > f.y + f.h - 2) return false;
  if (desk_has(d, "card") && desk_find(d, "card", &c) && at.x >= c.x - 2 && at.y >= c.y - 2 &&
      at.x <= c.x + c.w + 2 && at.y <= c.y + c.h + 2)
    return false;
  if (look_sign_at(d->look, at)) return false; // Like the list, a sign brings its thing into view.
  desk_move(d, at.x, at.y);
  desk_frames(d, 1);
  const spfx_entity hit = ses_hovered(d->ses).entity;
  const char *found = "";
  for (size_t i = 1; hit.id && i < d->look->node_count; i++)
    if (d->look->nodes[i].row.item.entity.id == hit.id) found = d->look->nodes[i].row.name;
  if (!strcmp(name, "Grass")) return !strncmp(found, name, 5);
  return *found && (!strcmp(found, name) || !strcmp(desk_parent(d, found), name));
}

// Any point of the thing that is really visible, also of one that is hardly in view. The soil is clicked just
// under the Fox.
static bool point_on(wander *v, const char *name, spfx_vec2 *out) {
  desk *d = &v->w.d;
  desk_frames(d, 30); // A person clicks what stands still.
  const bool soil = !strcmp(name, "Grass");
  const sight s = see_named(d, soil ? "Fox" : name);
  if (!s.placed) return false;
  if (soil) {
    *out = (spfx_vec2){s.bounds.x + s.bounds.w / 2, s.bounds.y + s.bounds.h + 25};
    return reachable(d, name, *out);
  }
  const float x = fmaxf(s.bounds.x, s.free.x), y = fmaxf(s.bounds.y, s.free.y);
  const float w = fminf(s.bounds.x + s.bounds.w, s.free.x + s.free.w) - x;
  const float h = fminf(s.bounds.y + s.bounds.h, s.free.y + s.free.h) - y;
  for (int tries = 0; w > 0 && h > 0 && tries < 12; tries++) {
    *out = (spfx_vec2){x + w * (float)(1 + draw(&v->w, 9)) / 10, y + h * (float)(1 + draw(&v->w, 9)) / 10};
    if (reachable(d, name, *out)) return true;
  }
  return false;
}

static void click(wander *v, const char *name) {
  desk *d = &v->w.d;
  spfx_vec2 at;
  if (!point_on(v, name, &at)) return;
  say_step(&v->w, "click on");
  say_step(&v->w, name);
  const ses_lens before = lens_to_be(d);
  desk_click(d, at.x, at.y);
  check_unmoved(v, &before, "a click");
}

// Rule 5.
static void choose_in_the_list(wander *v, const char *name) {
  desk *d = &v->w.d;
  say_step(&v->w, name);
  say_step(&v->w, "by the list");
  const ses_item item = desk_item(d, name);
  const bool nowhere = ses_nowhere(d->ses, item);
  const ses_lens before = lens_to_be(d);
  const float far = fminf(stretch(d), stretch_to_be(d)); // F may still be coming closer beside a panel.
  const float seen_before = nowhere ? 0 : measured(see(d, &item));
  d->look->wanted = item;
  ask(v, LOOK_DO_CHOOSE);
  CHECK_STR(desk_chosen(d), name);
  if (d->look->slide.on) desk_frames(d, 20);
  const ses_lens now = lens_to_be(d);
  const bool moved = !same_lens(&before, &now);
  const tri turned = v->turned.known;
  if (moved && v->sliding) // By the panel, or by this.
    excuse(v, 1u << EDGE_SLIDING), v->home = v->sized = 0;
  else if (moved)
    moved_by_a_person(v);
  // Else nobody knows whether this counts as a movement:
  for (int i = 0; (!moved || v->sliding) && i < KEYS; i++)
    v->left[i].known = BOTH(v->left[i].known, MAYBE), v->left[i].why = EDGE_BY_LIST;
  // From under the sheet it comes out by itself, and D still leads back.
  const bool sheet = has_sheet(d) && seen_before >= 0.9f;
  v->turned.known = BOTH(sheet ? turned : v->turned.known, MAYBE);
  v->moved_at = v->step;
  v->choice = d->look->choice - 1;
  note(v); // Chosen and shown in one step.
  if (nowhere) {
    check_unmoved(v, &before, "choosing what has no place");
    return;
  }
  v->checks++;
  const float part = measured(see(d, NULL)), after = stretch(d);
  if (part >= 0.9f && part < 1) excuse(v, 1u << EDGE_IN_VIEW);
  if (part < 0.9f && is_apart(d) && part >= 0.3f)
    excuse(v, 1u << EDGE_APART);
  else if (part < 0.9f)
    FAIL(v, "%s: rule 5: chosen, and %.0f %% of enough of it is in view", v->w.steps, (double)(100 * part));
  if (!moved) return;
  if (seen_before >= 1.1f && (has_sheet(d) || v->sliding))
    excuse(v, 1u << (v->sliding ? EDGE_SLIDING : EDGE_SHEET));
  else if (seen_before >= 1.1f)
    FAIL(v, "%s: rule 5: it was in view, and the view moved", v->w.steps);
  else if (after < clamped(d, far) * 0.995f)
    FAIL(v, "%s: rule 5: the list brought the view closer, from %g to %g", v->w.steps, (double)far,
         (double)after);
}
static void choose_one(wander *v) {
  enum { CLICKED = 8 }; // The first are small enough to be clicked on.
  static const char *const names[] = {"Fox",      "Well",       "High coin", "Signpost", "Gate", "Ledge coin",
                                      "Old tree", "High ledge", "Ground",    "Coins",    "Sky",  "Level"};
  const uint32_t which = draw(&v->w, v->large ? LOOK_COUNT(names) : CLICKED), how = draw(&v->w, 10);
  if (how == 0)
    choose_in_the_list(v, "Night");
  else if (how < 4 || which >= CLICKED)
    choose_in_the_list(v, names[which]);
  else
    click(v, names[which]);
}

static void choose_several(wander *v) { // As the outline adds to what is chosen.
  static const char *const pairs[][2] = {{"Gate", "Path coin"}, {"Well", "Gate"}, {"Fox", "Well"}};
  desk *d = &v->w.d;
  const char *const *pair = pairs[draw(&v->w, LOOK_COUNT(pairs))];
  say_step(&v->w, pair[0]);
  say_step(&v->w, pair[1]);
  const ses_lens before = lens_to_be(d);
  ses_select_item(d->ses, desk_item(d, pair[0]), SES_SELECT_ONLY);
  ses_select_item(d->ses, desk_item(d, pair[1]), SES_SELECT_ADD);
  check_unmoved(v, &before, "choosing");
}
static void let_go(wander *v) {
  desk *d = &v->w.d;
  say_step(&v->w, "nothing");
  const ses_lens before = lens_to_be(d);
  ses_select_none(d->ses);
  check_unmoved(v, &before, "letting go");
}

// What is chosen goes some steps to one side.
static void move_thing(wander *v) {
  static const uint32_t arrows[] = {SPFX_UI_KEY_UP, SPFX_UI_KEY_DOWN, SPFX_UI_KEY_LEFT, SPFX_UI_KEY_RIGHT};
  desk *d = &v->w.d;
  const ses_item player = desk_item(d, "Fox");
  const ses_box was = box_in_scene(d, NULL), fox = box_in_scene(d, &player);
  if (!see(d, NULL).placed) return;
  char what[32];
  const uint32_t arrow = arrows[draw(&v->w, 4)];
  const int times = 1 + (int)draw(&v->w, 8);
  snprintf(what, sizeof(what), "moved %d times", times);
  say_step(&v->w, what);
  spfx_ui_focus(d->look->ui, (spfx_ui_id){0});
  for (int i = 0; i < times; i++) desk_key(d, SPFX_UI_MOD_SHIFT, arrow);
  desk_frames(d, 4);
  const ses_box is = box_in_scene(d, NULL), fox_is = box_in_scene(d, &player);
  if (same_box(&was, &is)) return; // It may not go that way.
  const moved last = v->last;
  if (last.step && last.step == v->step - 1 && v->chosen_at == last.step && same_box(&last.from, &is)) {
    v->chosen_at = last.chosen_at, v->fox_at = last.fox_at; // Back again, so it stands where it did.
    return;
  }
  v->last = (moved){v->step, v->chosen_at, v->fox_at, was};
  v->chosen_at = v->step;
  if (!same_box(&fox, &fox_is)) v->fox_at = v->step;
  v->closed = BOTH(v->closed, MAYBE);
}

// The Fox is dragged elsewhere, and then nothing is chosen. The arrows move it when it is chosen.
static void drag_the_fox_and_let_go(wander *v) {
  desk *d = &v->w.d;
  spfx_vec2 at;
  if (!point_on(v, "Fox", &at)) return;
  const spfx_rect free = look_free_pixels(d->look);
  const float to = free.x + 90 + (float)draw(&v->w, (uint32_t)free.w - 180);
  say_step(&v->w, "drag the Fox");
  const ses_lens before = lens_to_be(d);
  const sight was = see_named(d, "Fox");
  const bool fills = !ses_selected(d->ses, desk_item(d, "Fox")) && fills_the_scene(d, was);
  desk_drag(d, at.x, at.y, to, at.y);
  // What fills the scene is a backdrop unless it is chosen, so a drag on it moves the view.
  const ses_lens after = lens_to_be(d);
  const bool pans = fills && !same_lens(&before, &after);
  pans ? moved_by_a_person(v) : check_unmoved(v, &before, "dragging a thing");
  if (fabsf(see_named(d, "Fox").bounds.x - was.bounds.x) > 1) v->fox_at = v->chosen_at = v->step;
  let_go(v);
}

static place *left_here(wander *v) { // Each arrangement, and Canvas with each set of pinned panels.
  const look *l = v->w.d.look;
  const int pinned = l->way == LOOK_CANVAS ? (l->sides.left > 0 ? 2 : 0) + (l->sides.right > 0 ? 1 : 0) : 0;
  return &v->left[(int)l->way * 4 + pinned];
}
// What is left here now, and what a change of the arrangement or of a panel starts from.
static place remember(wander *v, tri known, bool arrangement) {
  desk *d = &v->w.d;
  place p = {.known = known,
             .why = EDGE_TWICE,
             .step = v->step,
             .panel = !arrangement,
             .stretch = stretch(d),
             .who = followed(v, arrangement),
             .width = d->look->scene.w,
             .height = d->look->scene.h,
             .low = look_free_pixels(d->look).h,
             .lens = lens_to_be(d),
             .pose = ses_view_pose(d->ses)};
  p.chosen_part = measured(see(d, NULL));
  p.fox_part = measured(see_named(d, "Fox"));
  p.chosen_whole = d->look->chosen_count && quite_whole(see(d, NULL));
  p.fox_whole = quite_whole(see_named(d, "Fox"));
  *left_here(v) = p;
  return p;
}

// A panel slid when somebody left, and nobody chose what was to be seen then. Where it was going still
// counts.
static place on_the_way(wander *v) {
  desk *d = &v->w.d;
  return (place){.why = EDGE_SLIDING,
                 .step = v->step,
                 .stretch = stretch_to_be(d),
                 .lens = lens_to_be(d),
                 .pose = d->look->slide.on ? d->look->slide.to.pose : ses_view_pose(d->ses)};
}

static bool is_where_it_went(desk *d, const place *p) {
  const ses_pose is = ses_view_pose(d->ses);
  const float off = is_deep(d) ? spfx_vec3_distance(is.focus, p->pose.focus)
                               : hypotf(is.center.x - p->pose.center.x, is.center.y - p->pose.center.y);
  return off <= p->lens.height * 5e-3f && fabsf(stretch(d) - p->stretch) <= p->stretch * 5e-3f;
}

// Rule 2a for one of them.
static bool still_there(wander *v, sight s, bool was_whole) {
  const float part = measured(s);
  if (part >= 0.9f && part < 1) excuse(v, 1u << EDGE_IN_VIEW);
  return part >= 0.9f && (!was_whole || against_free(s) > 1.02f || whole(s));
}

static void arrive(wander *v, const place *from, bool twice) {
  const place *p = left_here(v);
  if (from->known == NO) { // A panel slid when it was left.
    excuse(v, 1u << EDGE_SLIDING);
    return;
  }
  desk *d = &v->w.d;
  const look *l = d->look;
  const sight fox = see_named(d, "Fox"), chosen = see(d, NULL);
  const ses_lens now = lens_to_be(d);
  v->checks++;
  if (v->close != v->chosen) v->closed = BOTH(v->closed, MAYBE); // To show that one, the view may leave F's.
  const bool close = !from->panel && v->closed != NO && l->chosen_count && v->close == v->chosen;
  if (l->slide.on) {
    excuse(v, 1u << EDGE_SLIDING);
    return;
  }
  if (close) { // Rule 2d: as large and as high up as F shows it here, on either side of the card.
    spfx_rect is = {0}, would = {0};
    const ses_pose pose = ses_view_pose(d->ses);
    look_chosen_rect(d->look, &is);
    const look_card card = l->card;
    for (int i = 0; i < 2; i++) {
      if (i && !card.moved) d->look->card.placed = false; // As it was when the view came.
      ses_view_frame(d->ses, look_close_pixels(d->look), true, 0);
      look_chosen_rect(d->look, &would);
      ses_view_set_pose(d->ses, pose);
      d->look->card = card;
      if (fabsf(is.h - would.h) <= 2 && fabsf(is.y - would.y) <= 2) return;
    }
    const place *own = left_here(v); // Rule 2c: as it was left, in a window of another size since F.
    if (own->known != NO && own->width == l->scene.w && own->height == l->scene.h &&
        same_lens(&own->lens, &now))
      return;
    if (v->closed == YES && own->why != EDGE_SLIDING) { // Else a panel kept the stretch that F showed.
      FAIL(v, "%s: rule 2d: %.0f points high at %.0f, and F shows it %.0f high at %.0f", v->w.steps,
           (double)is.h, (double)is.y, (double)would.h, (double)would.y);
      return;
    }
    excuse(v, 1u << EDGE_F_KEPT);
  }
  // An arrangement comes back with the same stretch in a window of another height, and with what it cut off.
  const bool back = p->known != NO && p->width == l->scene.w;
  const bool chosen_as_left = back && v->chosen_at <= p->step;
  const bool fox_as_left = back && v->fox_at <= p->step;
  bool chosen_there = (chosen_as_left && p->chosen_part < 1) ||
                      still_there(v, chosen, from->chosen_whole && !(chosen_as_left && !p->chosen_whole));
  // None of them was in view, and they have no room together.
  const bool fetched = from->chosen_part < 0.1f && against_free(chosen) > 1;
  if (!chosen_there && ((is_apart(d) && measured(chosen) >= 0.3f) || (fetched && shows_the_last(d)))) {
    excuse(v, 1u << EDGE_APART);
    chosen_there = true;
  }
  const bool fox_there = (fox_as_left && p->fox_part < 1) ||
                         still_there(v, fox, from->fox_whole && !(fox_as_left && !p->fox_whole));
  const bool about_chosen = (from->who.who & CHOSEN) != 0, about_fox = (from->who.who & PLAYER) != 0;
  if (back && p->height == l->scene.h) {
    // Rule 2c: the reasons to show something else than what was left there.
    const bool for_chosen = v->chosen_at > p->step, for_fox = v->fox_at > p->step;
    if (same_lens(&p->lens, &now)) { // Only what happened since then has a claim on it.
      if (verdict(v, from->who, chosen_there || !for_chosen, fox_there || !for_fox)) return;
      if (twice)
        excuse(v, 1u << EDGE_TWICE);
      else
        FAIL(v, "%s: rule 2a: taken back as it was left, without what is followed now", v->w.steps);
      return;
    }
    if (!(about_chosen && for_chosen) && !((about_fox || !chosen.placed) && for_fox)) {
      const ses_item item = desk_item(d, "Fox");
      const sight then = see_at(d, about_chosen ? NULL : &item, &p->pose);
      const bool same_room = fabsf(p->low - look_free_pixels(l).h) < 1;
      // The one that was shown for a moment may have gone to what is new, and then this one goes on from
      // there.
      const bool sure = p->known == YES && (!twice || (!for_chosen && !for_fox));
      if (sure && (same_room ? measured(then) >= 1 : whole(then))) {
        FAIL(v, "%s: rule 2c: not the view that was left there", v->w.steps);
        return;
      }
      if (sure && same_room) {
        FAIL(v, "%s: rule 2c: the view that was left there lacks what is followed now", v->w.steps);
        return;
      }
      excuse(v, 1u << (p->known != YES ? p->why : sure ? EDGE_SHEET : EDGE_TWICE));
    }
  }
  // As above, only what happened since somebody left here has a claim on it, and it is where it went then.
  if (p->known == NO && p->why == EDGE_SLIDING && is_where_it_went(d, p) &&
      verdict(v, from->who, chosen_there || v->chosen_at <= p->step, fox_there || v->fox_at <= p->step)) {
    excuse(v, 1u << EDGE_SLIDING);
    return;
  }
  if (!verdict(v, from->who, chosen_there, fox_there) && twice) {
    excuse(v, 1u << EDGE_TWICE); // The one between them had a view of its own, without that.
    return;
  }
  if (!verdict(v, from->who, chosen_there, fox_there)) {
    const float part = measured(about_fox ? fox : chosen);
    FAIL(v, "%s: rule 2a: %s is %s (%.0f %% of enough of it)", v->w.steps,
         about_fox ? "Fox" : "what is chosen", part < 0.9f ? "out of view" : "no longer in view as a whole",
         (double)(100 * part));
    return;
  }
  if (v->home <= 0) { // The panel went on, so nobody has seen what that person chose.
    excuse(v, 1u << EDGE_SLIDING);
    return;
  }
  // What one arrangement needed more room for, the next may show as it was chosen, and so may a view that F
  // has brought closer in one of them.
  const float after = stretch(d), left = clamped(d, from->stretch);
  const float home = clamped(d, v->home), sized = clamped(d, v->sized), own = back ? p->stretch : left;
  const float found = v->found > 0 ? clamped(d, v->found) : left;
  const float least = fminf(fminf(fminf(left, own), found), fminf(home, sized));
  const float most = fmaxf(fmaxf(fmaxf(left, own), found), fmaxf(home, sized));
  const float before = after < least ? least : fmaxf(fminf(after, most), least), grown = after / before;
  const ses_box box = box_in_scene(d, NULL);
  if (grown < 0.995f && is_deep(d) && about_chosen && box.flats.any && box.bodies.any) {
    excuse(v, 1u << EDGE_APART); // The only place from which both are seen may be a little nearer.
  } else if (grown < 0.995f) {
    FAIL(v, "%s: rule 2b: the view came closer, from %g to %g", v->w.steps, (double)before, (double)after);
  } else if (grown > 1.005f) {
    const float most_grown = after / least; // Any of them may be the one that it had no room in.
    const ses_item player = desk_item(d, "Fox");
    if (about_chosen && needed_the_room(d, NULL, most_grown)) {
      if (is_apart(d)) excuse(v, 1u << EDGE_APART);
      v->found = stretch(d); // It may have come into view by that, and then the others go by this view.
      return;
    }
    if (about_fox && needed_the_room(d, &player, most_grown)) return;
    if (twice)
      excuse(v, 1u << EDGE_TWICE);
    else if (close && !is_deep(d) && ses_view_pose(d->ses).zoom >= ses_view_feel(d->ses)->frame_zoom * 0.999f)
      excuse(v, 1u << EDGE_F_KEPT); // F goes no closer than this.
    else
      FAIL(v, "%s: rule 2b: the view stepped back without need, from %g to %g", v->w.steps, (double)before,
           (double)after);
  }
}

// To another arrangement: with a game in between, by way of the third one, or as most people do it.
static void go(wander *v) {
  desk *d = &v->w.d;
  const look_way to = (look_way)((d->look->way + 1 + draw(&v->w, LOOK_WAYS - 1)) % LOOK_WAYS);
  const uint32_t how = draw(&v->w, 24);
  const place from = d->look->slide.on ? (place){0} : remember(v, YES, true);
  if (from.known == NO) *left_here(v) = on_the_way(v);
  if (how < 2) {
    say_step(&v->w, "play");
    desk_play(d);
    look_set_way(d->look, to);
    desk_frames(d, 10);
    desk_stop(d);
  } else if (how == 2) {
    const look_way third = (look_way)(LOOK_WAYS * (LOOK_WAYS - 1) / 2 - to - d->look->way);
    say_step(&v->w, desk_way_names[third]);
    look_set_way(d->look, third);
    desk_frames(d, 1 + (int)draw(&v->w, 3));
    remember(v, MAYBE, true); // It was shown for a moment.
  }
  say_step(&v->w, desk_way_names[to]);
  switch_to(d, to);
  arrive(v, &from, how == 2);
  v->arrived = true;
}

// A panel at the side comes to stay, or goes. That is no movement of the view.
static void pin(wander *v) {
  desk *d = &v->w.d;
  const look_do what = draw(&v->w, 2) ? LOOK_DO_PIN_CARD : LOOK_DO_PIN_OUTLINE;
  if (d->look->way != LOOK_CANVAS || d->look->sides.sheet || !look_can(d->look, what, NULL)) return;
  say_step(&v->w, what == LOOK_DO_PIN_CARD ? "pin card" : "pin outline");
  const place from = d->look->slide.on ? (place){0} : remember(v, YES, false);
  if (from.known == NO) *left_here(v) = on_the_way(v);
  ask(v, what);
  if (from.known != NO && v->arrived)
    v->sized = from.stretch; // The panel takes its room from what this arrangement showed.
  v->arrived = false;
  arrive(v, &from, false);
}

// Rule 3a: at the same place, within 12 points, and one metre of it as many pixels as before, within 2 %.
static bool stayed(wander *v, const anchor *was, const ses_item *item, char how[96]) {
  desk *d = &v->w.d;
  const sight now = see(d, item);
  if (!was->ok) {
    snprintf(how, 96, "is out of view");
    return measured(now) >= 0.9f || measured(was->sight) < 1.1f;
  }
  const anchor is = anchor_at(d, was->point, was->layer);
  const float grown = is.scale / was->scale;
  const float x = centre_of(now).x - was->at.x, y = centre_of(now).y - was->at.y;
  // It may step back only if the thing doesn't fit at the old scale. A flat view has a least zoom.
  const bool size =
      fabsf(grown - 1) <= 0.02f || (grown < 1 && against_free(now) / grown >= 0.9f) ||
      (grown > 1 && !is_deep(d) && ses_view_pose(d->ses).zoom <= ses_view_feel(d->ses)->zoom_min);
  // It may move in, if at its old place it wouldn't be a whole in view.
  const spfx_vec2 by = {was->at.x - centre_of(now).x, was->at.y - centre_of(now).y};
  const ses_pose old = ses_view_shifted(d->ses, item, ses_view_pose(d->ses), by);
  const bool away = hypotf(x, y) > 12;
  const bool moved_in = !contained(see_at(d, item, &old), 0) && (whole(now) || against_free(now) > 1);
  if (away && moved_in && !whole(was->sight)) excuse(v, 1u << EDGE_CUT);
  const bool placed = !away || moved_in;
  snprintf(how, 96, "went %.0f, %.0f and is %.2f times as large", (double)x, (double)y, (double)grown);
  return is.ok && size && placed;
}

static void turn(wander *v) {
  desk *d = &v->w.d;
  const look *l = d->look;
  say_step(&v->w, "D");
  const bool sliding = l->slide.on;
  desk_frames(d, sliding ? 0 : 1);
  const place last = v->turned;
  place now = {.known = sliding ? MAYBE : YES,
               .why = sliding ? EDGE_SLIDING : EDGE_BY_LIST,
               .closed = v->closed,
               .close = v->close,
               .lens = lens_to_be(d),
               .width = l->scene.w,
               .height = l->scene.h,
               .low = look_free_pixels(l).h,
               .stretch = stretch(d),
               .step = v->step,
               .pose = ses_view_pose(d->ses)};
  const judged who = followed(v, false);
  ses_item only = {0};
  const ses_item player = desk_item(d, "Fox");
  const bool one = ses_selection(d->ses, &only, 1) == 1 && !look_nowhere(l);
  const bool all = ses_selection(d->ses, NULL, 0) > 1 && quite_whole(see(d, NULL));
  const anchor fox = anchor_of(d, &player);
  const sight had = see(d, NULL);
  anchor chosen = {0};
  if (one) chosen = anchor_of(d, &only);
  // Rule 3c: what is picked in the middle of a view that nothing covers in part.
  const spfx_rect scene = look_scene_pixels(l), free = look_free_pixels(l);
  const spfx_vec2 middle = {scene.x + scene.w / 2, scene.y + scene.h / 2};
  const bool open = free.w == scene.w && free.h == scene.h;
  spfx_vec3 point = {0};
  const float slop = d->ses->view.feel.pick_slop;
  d->ses->view.feel.pick_slop = 0; // A pointer may be a little beside a thing, and the middle may not.
  spfx_entity hit = open ? ses_pick(d->ses, middle, &point) : (spfx_entity){0};
  ses_body mark;
  if (hit.id && ses_marked(d->ses, d->ses->edit, hit, &mark)) hit.id = 0; // A sign over what is there.
  d->ses->view.feel.pick_slop = slop;
  ses_box box = {0};
  const ses_lens lens_of_hit = lens_to_be(d);
  ses_bounds(d->ses, hit, &lens_of_hit, &box);
  ask(v, LOOK_DO_MODE);
  moved_by_a_person(v);
  now.mode = ses_view_get_mode(d->ses);
  v->turned = now;
  if (sliding) {
    excuse(v, 1u << EDGE_SLIDING);
    return;
  }
  v->checks++;
  if (last.known == MAYBE && last.why == EDGE_SLIDING) { // Nobody knows what that one had left.
    excuse(v, 1u << EDGE_SLIDING);
    return;
  }
  if (last.known != NO && last.mode != now.mode) {
    if (last.closed != NO) { // What F had brought close may be in view again.
      v->close = last.close;
      v->closed = MAYBE;
    }
    // Rule 3d: exactly the old view, or in another size the same stretch of it: as much across a flat view,
    // and as far away a deep one.
    const bool sized = last.width == l->scene.w && last.height == l->scene.h;
    const float is = stretch(d);
    const ses_lens lens = lens_to_be(d);
    if (sized ? same_lens(&last.lens, &lens) : fabsf(is - clamped(d, last.stretch)) <= last.stretch * 5e-3f)
      return;
    // What was chosen or moved since may be out of the old view. Then this is a first D.
    ses_pose old = last.pose;
    old.zoom *= l->scene.w / last.width;
    const sight chosen_then = see_at(d, NULL, &old), fox_then = see_at(d, &player, &old);
    const bool sheet = has_sheet(d) && d->look->chosen_count &&
                       l->scene.h - look_free_pixels(l).h > last.height - last.low + 1;
    const bool lacks =
        ((sheet || v->chosen_at > last.step) &&
         (!shows_as_much(chosen_then, had) || cut_above_or_below(chosen_then, had) ||
          measured(chosen_then) < 1)) ||
        ((sheet || v->fox_at > last.step) && (!shows_as_much(fox_then, fox.sight) || measured(fox_then) < 1));
    const float grown = is / clamped(d, last.stretch);
    if (!sized && grown > 1 &&
        (((who.who & CHOSEN) && needed_the_room(d, NULL, grown)) ||
         ((who.who & PLAYER) && needed_the_room(d, &player, grown))))
      return; // In a smaller part of the window.
    if (!sized && grown < 1 && (who.who & CHOSEN) && is_mixed(d) && whole(see(d, NULL))) {
      excuse(v, 1u << EDGE_APART); // The only place from which both are seen may be a little nearer.
      return;
    }
    if (last.known == YES && !lacks) {
      FAIL(v, "%s: rule 3d: D again shows %g for %g%s", v->w.steps, (double)is, (double)last.stretch,
           sized ? " in the same size" : "");
      return;
    }
    excuse(v, 1u << EDGE_BY_LIST); // Else it is judged as a first D.
  }
  const sight s = see(d, NULL);
  if (all && !whole(s) && is_apart(d)) {
    excuse(v, 1u << EDGE_APART);
    return;
  }
  if (all && !whole(s)) { // Rule 3b.
    FAIL(v, "%s: rule 3b: of the several chosen, that were in view as a whole, %.0f %% is in view",
         v->w.steps, (double)(100 * s.inside / s.area));
    return;
  }
  if (hit.id && who.who == NOBODY) {
    const anchor is = anchor_at(d, point, box.layers);
    const float x = is.at.x - middle.x, y = is.at.y - middle.y;
    if (hypotf(x, y) > 12)
      FAIL(v, "%s: rule 3c: the middle went %.0f, %.0f", v->w.steps, (double)x, (double)y);
  }
  char chosen_how[96] = "", fox_how[96] = "";
  const bool chosen_stays = !one || stayed(v, &chosen, &only, chosen_how);
  const bool fox_stays = stayed(v, &fox, &player, fox_how);
  if (verdict(v, who, chosen_stays, fox_stays)) return;
  const bool about_chosen = (who.who & CHOSEN) && !chosen_stays;
  FAIL(v, "%s: rule 3a: %s %s", v->w.steps, about_chosen ? desk_chosen(d) : "Fox",
       about_chosen ? chosen_how : fox_how);
}

// What F brought close stays so, rule 2d, until somebody moves the view.
static void frame_it(wander *v) {
  desk *d = &v->w.d;
  if (!see(d, NULL).placed) return;
  say_step(&v->w, "F");
  ask(v, LOOK_DO_FRAME);
  moved_by_a_person(v);
  v->close = v->chosen;
  v->closed = YES;
}

static void another_size(wander *v) {
  static const int sizes[][2] = {{1440, 900}, {1440, 600},  {1200, 900}, {1200, 640},
                                 {1000, 700}, {1920, 1080}, {800, 700}};
  desk *d = &v->w.d;
  const int *size = sizes[draw(&v->w, LOOK_COUNT(sizes))];
  char what[32];
  snprintf(what, sizeof(what), "%d x %d", size[0], size[1]);
  say_step(&v->w, what);
  if (size[0] == d->width && size[1] == d->height) return;
  place *here = left_here(v);
  const place old = *here;
  remember(v, v->sliding ? MAYBE : YES, false);
  const ses_pose was = ses_view_pose(d->ses);
  const float width = d->look->scene.w;
  desk_resize(d, size[0], size[1]);
  desk_frames(d, 30);
  const ses_pose is = ses_view_pose(d->ses);
  if (has_sheet(d) && memcmp(&was, &is, sizeof(was)) != 0) { // The sheet that came moved the view.
    for (int i = 0; i < KEYS; i++)
      if (v->left[i].known == YES) v->left[i].known = MAYBE, v->left[i].why = EDGE_SHEET;
  }
  if (left_here(v) == here) *here = old; // Else a panel came or went by that, and this is what it left.
  v->arrived = false;
  // The size of things stays, so more of a flat scene is across a wider window. With depth a stretch is a
  // distance, which stays too.
  if (!is_deep(d)) v->home *= d->look->scene.w / width;
  v->sized = stretch(d);
}

static void step(wander *v) {
  walk *w = &v->w;
  note(v);
  v->sliding = w->d.look->slide.on;
  switch (draw(w, 20)) {
  case 0:
  case 1:
  case 2: choose_one(v); break;
  case 3: click(v, "Grass"); break;
  case 4: choose_several(v); break;
  case 5: drag_the_fox_and_let_go(v); break;
  case 6: let_go(v); break;
  case 7: frame_it(v); break;
  case 8: {
    const ses_pose before = ses_view_pose(w->d.ses);
    move_view(w);
    desk_frames(&w->d, 60);
    const ses_pose after = ses_view_pose(w->d.ses);
    if (v->sliding || memcmp(&before, &after, sizeof(after))) moved_by_a_person(v); // A zoom has an end.
    break;
  }
  case 9: another_size(v); break;
  case 10: move_thing(v); break;
  case 11: pin(v); break;
  case 12:
  case 13: turn(v); break;
  default: go(v);
  }
}

void wander_on(uint32_t seed, bool deep, bool large) {
  wander v = {.w.at = seed, .large = large};
  walk *w = &v.w; // Its desk and its steps.
  if (!desk_open_sized(&w->d, "wander", LOOK_CANVAS, 1440, 900)) return;
  if (deep) { // The way back from there is this first view.
    const look *l = w->d.look;
    v.turned = (place){.known = YES,
                       .pose = ses_view_pose(w->d.ses),
                       .lens = lens_to_be(&w->d),
                       .width = l->scene.w,
                       .height = l->scene.h,
                       .low = look_free_pixels(l).h,
                       .stretch = stretch(&w->d)};
    desk_do(&w->d, LOOK_DO_MODE);
    v.turned.mode = ses_view_get_mode(w->d.ses);
  }
  v.home = v.sized = stretch(&w->d);
  while (v.step < 60 && !w->wrong) {
    v.step++;
    step(&v);
  }
  if (w->wrong) test_fail(__FILE__, __LINE__, "seed %u, step %d", seed, v.step);
  if (getenv("SPFX_WANDER_COUNTS")) {
    fprintf(stderr, "seed %u %d %d: checks %d, edges as listed", seed, deep, large, v.checks);
    for (int i = 0; i < EDGE_COUNT; i++)
      fprintf(stderr, " %d%s", v.excused[i], i + 1 < EDGE_COUNT ? "" : "\n");
  }
  desk_close(&w->d);
}
