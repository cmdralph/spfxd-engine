// From one arrangement to another: what the view shows there, where the card stands, and that going back
// changes nothing.
#include "look/canvas.h"
#include "view_editor/switch.h"
#include "view_editor/things.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct switched {
  int w, h;
  const char *name;
  look_way from;
  bool close, before; // Brought close there. Chosen in Canvas before.
  float dragged;      // Where a hand had put the card, from the left. 0: nowhere.
} switched;

static void check_clear(desk *d, const switched *c) {
  look_set_way(d->look, LOOK_CANVAS);
  ses_select_none(d->ses);
  desk_do(d, LOOK_DO_HOME);
  if (c->before || c->dragged > 0) desk_select(d, c->name);
  desk_frames(d, 20);
  if (c->dragged > 0) {
    spfx_rect card = card_at(d);
    desk_drag(d, card.x + 150, card.y + 20, c->dragged + 150, 120);
    CHECK_NEAR(card_at(d).x, c->dragged, 1);
  }
  look_set_way(d->look, c->from);
  desk_select(d, c->name);
  if (c->close) desk_do(d, LOOK_DO_FRAME);
  desk_frames(d, 20);
  float zoom = ses_view_zoom(d->ses);
  spfx_rect thing = {0}, again = {0};
  CHECK(look_chosen_rect(d->look, &thing));
  look_set_way(d->look, LOOK_CANVAS);
  desk_frames(d, 60);
  if (touches_it(d))
    test_fail(__FILE__, __LINE__, "%d x %d, %s from %s: the card touches it", c->w, c->h, c->name,
              desk_way_names[c->from]);
  if (c->dragged > 0) CHECK_NEAR(card_at(d).x, c->dragged, 1); // It stays, and the view makes room.
  CHECK(look_chosen_rect(d->look, &again));
  if (c->close && (again.y < 0 || again.y + again.h > (float)c->h))
    test_fail(__FILE__, __LINE__, "%d x %d, %s from %s is cut off: %.0f to %.0f", c->w, c->h, c->name,
              desk_way_names[c->from], (double)again.y, (double)(again.y + again.h));
  // The way back shows what was there before.
  look_set_way(d->look, c->from);
  desk_frames(d, 20);
  CHECK_NEAR(ses_view_zoom(d->ses), zoom, zoom * 2e-3f);
  CHECK(look_chosen_rect(d->look, &again));
  CHECK_NEAR(again.x, thing.x, 1.5);
  CHECK_NEAR(again.y, thing.y, 1.5);
}

// The view gets another size with the arrangement, and what was brought close there left the card no room.
TEST(the_card_is_clear_of_its_thing_after_another_arrangement) {
  static const switched cases[] = {{1440, 900, "Fox", LOOK_PAGES, true, false, 0},
                                   {1440, 900, "Fox", LOOK_PAGES, true, true, 0},
                                   {1440, 900, "High coin", LOOK_BENCH, false, false, 0},
                                   {1440, 900, "Signpost", LOOK_PAGES, true, false, 0},
                                   {1440, 900, "Fox", LOOK_BENCH, true, false, 560},
                                   {900, 700, "Well", LOOK_BENCH, true, false, 0},
                                   {2560, 1440, "Fox", LOOK_BENCH, true, false, 0},
                                   {2560, 1440, "Well", LOOK_BENCH, true, false, 0}};
  desk d;
  for (size_t i = 0; i < LOOK_COUNT(cases); i++) {
    bool same = i && cases[i].w == cases[i - 1].w && !(cases[i - 1].dragged > 0);
    if (i && !same) desk_close(&d);
    if (!same && !desk_open_sized(&d, "another", LOOK_CANVAS, cases[i].w, cases[i].h)) return;
    check_clear(&d, &cases[i]);
  }
  desk_close(&d);
}

// The two corners are nearer to them than the card likes, but nothing is hidden there.
TEST(the_card_leaves_each_of_several_things_free_where_a_corner_is_free) {
  static const char *const three[] = {"Fox", "Well", "High coin"};
  for (int from = LOOK_BENCH; from < LOOK_WAYS; from++) {
    desk d;
    if (!desk_open_sized(&d, "card-corner", (look_way)from, 1280, 720)) return;
    choose_both(&d, three, 3);
    press(&d, LOOK_DO_FRAME);
    press(&d, LOOK_DO_MODE);
    switch_to(&d, LOOK_CANVAS);
    const spfx_rect card = card_at(&d);
    for (int i = 0; i < 3; i++) {
      const spfx_rect r = on_screen(&d, three[i]);
      if (card.x < r.x + r.w && r.x < card.x + card.w && card.y < r.y + r.h && r.y < card.y + card.h)
        test_fail(__FILE__, __LINE__, "from %s: the card lies over %s", desk_way_names[from], three[i]);
    }
    desk_close(&d);
  }
}

static bool lies_on(spfx_rect a, spfx_rect b) {
  return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

// In the corner only the line that a tried value would add has no room. That hides nothing yet.
TEST(the_card_lies_over_nothing_while_it_has_room_in_a_corner) {
  static const struct {
    int w, h;
    const char *both[2];
    spfx_vec2 center;
    float zoom;
  } cases[] = {{1200, 640, {"Low ledge", "Fox"}, {-3.0116f, 1.2553f}, 1.3086f},
               {1200, 640, {"Low ledge", "Fox"}, {-4.2660f, 1.2344f}, 0.9517f},
               {1000, 700, {"Old tree", "Arch"}, {9.2874f, 2.5483f}, 1.0546f},
               {900, 700, {"Low ledge", "Signpost"}, {-2.3250f, 1.2786f}, 1.5354f}};
  for (size_t i = 0; i < LOOK_COUNT(cases); i++) {
    desk d;
    if (!desk_open_sized(&d, "card-room", LOOK_CANVAS, cases[i].w, cases[i].h)) return;
    ses_pose pose = ses_view_pose(d.ses);
    pose.center = cases[i].center;
    pose.zoom = cases[i].zoom;
    ses_view_set_pose(d.ses, pose);
    choose_both(&d, cases[i].both, 2);
    desk_frames(&d, 30);
    const spfx_rect card = card_at(&d);
    const spfx_rect a = on_screen(&d, cases[i].both[0]), b = on_screen(&d, cases[i].both[1]);
    const float right = d.look->scene.w - CANVAS_MARGIN - card.w;
    const spfx_rect first = {CANVAS_MARGIN, CANVAS_MARGIN, card.w, card.h};
    const spfx_rect second = {right, CANVAS_MARGIN, card.w, card.h};
    CHECK(!(lies_on(first, a) || lies_on(first, b)) || !(lies_on(second, a) || lies_on(second, b)));
    if (lies_on(card, a) || lies_on(card, b))
      test_fail(__FILE__, __LINE__, "%d: the card at %.0f, %.0f lies over %s", (int)i, (double)card.x,
                (double)card.y, cases[i].both[lies_on(card, b)]);
    desk_close(&d);
  }
}

// Above it the card has room as it is, but not with the line that a tried value adds. The Arch leaves another
// place free. Beside the ledge there is none, so there the card has to scroll then.
TEST(a_line_more_never_brings_the_card_over_what_it_is_about) {
  static const struct {
    const char *name;
    int h;
    float zoom;
    spfx_vec2 at;
  } cases[] = {{"Arch", 888, 1.6f, {276, 216}},   {"Arch", 888, 1.6f, {276, 220}},
               {"Arch", 888, 1.6f, {276, 224}},   {"Low ledge", 600, 3, {197, 266}},
               {"Low ledge", 600, 3, {197, 276}}, {"Low ledge", 600, 3, {197, 286}}};
  for (size_t i = 0; i < LOOK_COUNT(cases); i++) {
    desk d;
    if (!desk_open_sized(&d, "card-line", LOOK_CANVAS, 900, cases[i].h)) return;
    desk_select(&d, "Signpost");
    ses_pose pose = ses_view_pose(d.ses);
    pose.zoom *= cases[i].zoom;
    ses_view_set_pose(d.ses, pose);
    const ses_item item = desk_item(&d, cases[i].name);
    const spfx_rect was = on_screen(&d, cases[i].name);
    const spfx_vec2 by = {cases[i].at.x - was.x, cases[i].at.y - was.y};
    ses_view_set_pose(d.ses, ses_view_shifted(d.ses, &item, ses_view_pose(d.ses), by));
    desk_select(&d, cases[i].name);
    desk_frames(&d, 30);
    const spfx_rect thing = on_screen(&d, cases[i].name);
    spfx_rect card = card_at(&d);
    CHECK_NEAR(thing.y, cases[i].at.y, 1);
    CHECK(!lies_on(card, thing));
    const float most = d.look->card.most, line = spfx_ui_points(d.look->ui, SPFX_UI_N_ROW_H);
    card.h = most > 0 ? fminf(most, card.h + line) : card.h + line;
    if (lies_on(card, thing))
      test_fail(__FILE__, __LINE__, "%s at %.0f: with a line more the card reaches from %.0f to %.0f",
                cases[i].name, (double)thing.y, (double)card.y, (double)(card.y + card.h));
    desk_close(&d);
  }
}

// Another thing was brought close, so the hand that put the card there has the last word.
TEST(a_dragged_card_may_lie_over_what_nobody_brought_close) {
  desk d;
  if (!desk_open_sized(&d, "stays", LOOK_CANVAS, 900, 700)) return;
  desk_select(&d, "Fox");
  spfx_rect card = card_at(&d);
  desk_drag(&d, card.x + 150, card.y + 20, 298 + 150, 120);
  CHECK_NEAR(card_at(&d).x, 298, 1);
  look_set_way(d.look, LOOK_BENCH);
  desk_do(&d, LOOK_DO_FRAME);
  desk_do(&d, LOOK_DO_HOME);
  desk_select(&d, "Signpost");
  look_set_way(d.look, LOOK_CANVAS);
  desk_frames(&d, 60);
  CHECK_NEAR(card_at(&d).x, 298, 1);
  CHECK(touches_it(&d));
  desk_close(&d);
}

// The card had its place already, and in the other arrangement the view went on.
TEST(a_card_looks_again_where_its_thing_is_when_canvas_comes_back) {
  desk d;
  if (!desk_open_sized(&d, "back", LOOK_CANVAS, 900, 700)) return;
  desk_select(&d, "Fox");
  desk_frames(&d, 20);
  look_set_way(d.look, LOOK_PAGES);
  desk_frames(&d, 10);
  spfx_rect scene = d.look->scene;
  desk_right_drag(&d, scene.x + scene.w / 2, scene.y + 300, scene.x + scene.w / 2, scene.y + 160);
  float zoom = ses_view_zoom(d.ses) / d.look->scene.w;
  look_set_way(d.look, LOOK_CANVAS);
  desk_frames(&d, 60);
  CHECK(!touches_it(&d));
  CHECK_NEAR(ses_view_zoom(d.ses) / d.look->scene.w, zoom,
             zoom * 2e-3f); // There was room without moving the view.
  desk_close(&d);
}

// ---- The first frame ----

// Asked for in a build, as a key and a menu do. The scene was drawn before that, for the old arrangement.
TEST(the_first_frame_of_another_arrangement_is_right_already) {
  static const int sizes[][2] = {{1440, 900}, {800, 700}};
  for (size_t s = 0; s < LOOK_COUNT(sizes); s++) {
    desk d;
    if (!desk_open_sized(&d, "first", LOOK_BENCH, sizes[s][0], sizes[s][1])) return;
    desk_select(&d, "Fox");
    for (int i = 1; i <= LOOK_WAYS; i++) {
      look_way way = (look_way)((LOOK_BENCH + i) % LOOK_WAYS);
      look_ask(d.look, LOOK_DO_WAY, way);
      spfx_ui_invalidate(d.look->ui, d.look->screen);
      desk_frames(&d, 1);
      CHECK_INT(d.look->way, way);
      spfx_rect scene = d.look->scene;
      ses_lens lens = ses_lens_now(d.ses);
      desk_frames(&d, 40);
      spfx_rect later = d.look->scene;
      ses_lens after = ses_lens_now(d.ses);
      CHECK(memcmp(&scene, &later, sizeof(scene)) == 0);
      CHECK(memcmp(&lens.rect, &after.rect, sizeof(lens.rect)) == 0);
      CHECK_NEAR(spfx_vec3_distance(lens.position, after.position), 0, 1e-4);
      CHECK_NEAR(lens.height, after.height, 1e-4);
    }
    desk_close(&d);
  }
}

// ---- Nothing touched, nothing changed ----

// Backdrops, a thing at the edge, and things that somebody has zoomed into: no place is clear of those.
static void round_trips(int width, int height, bool deep, bool backdrops) {
  static const struct {
    const char *name;
    int closer; // Steps, after it was brought close. -1: it wasn't.
  } things[] = {{"Sky", -1}, {"Hills", -1}, {"Fox", -1}, {"Fox", 0}, {"Well", 2}, {"High coin", 0}};
  desk d;
  if (!desk_open_sized(&d, "round", LOOK_CANVAS, width, height)) return;
  if (deep) desk_do(&d, LOOK_DO_MODE);
  for (size_t i = backdrops ? 0 : 2; i < (backdrops ? 2 : LOOK_COUNT(things)); i++)
    for (int way = 0; way < LOOK_WAYS; way++) {
      switch_to(&d, (look_way)way);
      desk_do(&d, LOOK_DO_HOME);
      desk_select(&d, things[i].name);
      if (things[i].closer >= 0) desk_do(&d, LOOK_DO_FRAME);
      desk_frames(&d, 16);
      for (int n = 0; n < things[i].closer; n++) desk_do(&d, LOOK_DO_CLOSER);
      desk_frames(&d, 30);
      char what[80];
      snprintf(what, sizeof(what), "%d wide, %s, %s, %d closer", width, deep ? "3D" : "2D", things[i].name,
               things[i].closer);
      check_round_trips(&d, what);
    }
  desk_close(&d);
}

TEST(a_round_trip_changes_neither_the_view_nor_the_card) {
  round_trips(1440, 900, false, false);
  round_trips(1440, 900, false, true);
}

TEST(a_round_trip_changes_nothing_with_depth) {
  round_trips(1440, 900, true, false);
}

TEST(a_round_trip_changes_nothing_with_depth_and_a_backdrop) {
  round_trips(1440, 900, true, true);
}

TEST(a_round_trip_changes_nothing_in_a_small_window) {
  round_trips(900, 700, false, false);
  round_trips(900, 700, false, true);
}

TEST(a_round_trip_changes_nothing_with_depth_in_a_small_window) {
  round_trips(900, 700, true, false);
  round_trips(900, 700, true, true);
}

// ---- What was done long ago ----

// With nothing chosen no card comes. What is chosen a while later must not pay for the change.
TEST(a_click_long_after_a_switch_moves_nothing) {
  desk d;
  if (!desk_open(&d, "later", LOOK_PAGES, LOOK_DARK, 1)) return;
  switch_to(&d, LOOK_CANVAS);
  desk_right_drag(&d, 700, 300, 500, 340);
  desk_frames(&d, 30);
  seen before = seen_now(&d);
  desk_click(&d, 720, 100);
  CHECK_STR(desk_chosen(&d), "Sky");
  desk_frames(&d, 60);
  before.card = card_at(&d); // It comes, and the view has nothing to do with that.
  check_same_view(&d, &before, "a click on the sky");
  float middle = middle_of(&d);
  switch_to(&d, LOOK_PAGES);
  CHECK_NEAR(middle_of(&d), middle, 0.05); // What the hand did is not forgotten either.
  desk_close(&d);
}

static void pin(desk *d, look_do what) { // No key does it.
  look_ask(d->look, what, 0);
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_frames(d, 60);
}

static void pin_card(desk *d, bool pinned) {
  pin(d, LOOK_DO_PIN_CARD);
  CHECK(d->look->card_pinned == pinned);
}

// Beside the pinned outline there is no room for both. Without it, the thing is back where the card stood.
TEST(a_card_steps_aside_when_the_outline_beside_it_is_let_go) {
  desk d;
  if (!desk_open_sized(&d, "let-go", LOOK_CANVAS, 900, 600)) return;
  desk_do(&d, LOOK_DO_LIST);
  desk_select(&d, "Fox");
  desk_do(&d, LOOK_DO_FRAME);
  desk_frames(&d, 40);
  CHECK(!touches_it(&d));
  pin(&d, LOOK_DO_PIN_OUTLINE);
  CHECK(d.look->outline_pinned);
  pin(&d, LOOK_DO_PIN_OUTLINE);
  CHECK(!d.look->outline_pinned && !touches_it(&d));
  desk_close(&d);
}

TEST(a_card_that_is_let_go_after_a_switch_keeps_the_stretch) {
  desk d;
  if (!desk_open(&d, "let-go", LOOK_CANVAS, LOOK_DARK, 1)) return;
  desk_select(&d, "Well");
  pin_card(&d, true);
  switch_to(&d, LOOK_PAGES);
  switch_to(&d, LOOK_CANVAS);
  desk_do(&d, LOOK_DO_FRAME);
  desk_frames(&d, 16);
  for (int i = 0; i < 3; i++) desk_do(&d, LOOK_DO_CLOSER);
  desk_frames(&d, 60);
  float across = d.look->scene.w / ses_view_zoom(d.ses);
  pin_card(&d, false);
  CHECK_NEAR(d.look->scene.w / ses_view_zoom(d.ses), across, across * 2e-3f);
  desk_close(&d);
}

// A panel at the side takes room from what Canvas shows, whatever it was in the arrangement before.
TEST(a_card_that_is_pinned_after_a_switch_keeps_the_stretch_too) {
  desk d;
  if (!desk_open(&d, "pinned", LOOK_BENCH, LOOK_DARK, 1)) return;
  desk_select(&d, "Fox");
  desk_do(&d, LOOK_DO_FRAME);
  switch_to(&d, LOOK_CANVAS);
  seen before = seen_now(&d);
  float across = d.look->scene.w / before.zoom;
  pin_card(&d, true);
  CHECK_NEAR(d.look->scene.w / ses_view_zoom(d.ses), across, across * 2e-3f);
  pin_card(&d, false);
  before.card = card_at(&d);
  check_same_view(&d, &before, "let go again");
  // It is still what was brought close.
  switch_to(&d, LOOK_PAGES);
  seen pages = seen_now(&d);
  desk_do(&d, LOOK_DO_FRAME);
  desk_frames(&d, 30);
  check_same_view(&d, &pages, "F shows the same");
  desk_close(&d);
}

// Somebody has gone back to the whole scene since, and a dragged card may lie over the thing then.
TEST(what_was_brought_close_before_the_view_moved_on_counts_no_more) {
  desk d;
  if (!desk_open_sized(&d, "long-ago", LOOK_CANVAS, 900, 700)) return;
  desk_select(&d, "Fox");
  spfx_rect card = card_at(&d);
  desk_drag(&d, card.x + 150, card.y + 20, 180 + 150, 340);
  CHECK_NEAR(card_at(&d).x, 180, 1);
  desk_frames(&d, 20);
  seen before = seen_now(&d);
  CHECK(touches_it(&d));
  switch_to(&d, LOOK_BENCH);
  desk_do(&d, LOOK_DO_FRAME);
  desk_do(&d, LOOK_DO_HOME);
  desk_frames(&d, 60);
  switch_to(&d, LOOK_CANVAS);
  CHECK_NEAR(seen_now(&d).card.x, before.card.x, 0.5);
  CHECK_NEAR(ses_view_zoom(d.ses), before.zoom, before.zoom * 0.02f);
  CHECK_NEAR(middle_of(&d), before.lens.position.x, 0.05);
  desk_close(&d);
}

// ---- Brought close ----

// Also with depth, and beside a card that was dragged. Twice, because the second time must be like the first.
TEST(what_was_brought_close_is_so_in_every_arrangement) {
  static const char *const names[] = {"Fox", "Well"};
  desk d;
  if (!desk_open_sized(&d, "close", LOOK_CANVAS, 1000, 700)) return;
  for (int deep = 0; deep < 2; deep++) {
    if (deep) desk_do(&d, LOOK_DO_MODE);
    for (int dragged = 0; dragged < 2; dragged++)
      for (size_t i = 0; i < LOOK_COUNT(names); i++) {
        switch_to(&d, LOOK_CANVAS);
        desk_select(&d, names[i]);
        desk_frames(&d, 20);
        spfx_rect card = card_at(&d);
        if (dragged) desk_drag(&d, card.x + 150, card.y + 20, 640 + 150, 60);
        switch_to(&d, LOOK_BENCH);
        desk_do(&d, LOOK_DO_FRAME);
        desk_frames(&d, 30);
        seen bench = seen_now(&d), canvas = {0};
        for (int n = 0; n < 2; n++) {
          switch_to(&d, LOOK_CANVAS);
          if (touches_it(&d))
            test_fail(__FILE__, __LINE__, "%s, deep %d, dragged %d: the card touches it", names[i], deep,
                      dragged);
          if (n) check_same_view(&d, &canvas, "Canvas again");
          canvas = seen_now(&d);
          switch_to(&d, LOOK_PAGES);
          switch_to(&d, LOOK_BENCH);
          check_same_view(&d, &bench, names[i]);
        }
      }
  }
  desk_close(&d);
}

TEST(of_what_is_cut_off_a_little_no_more_is_lost_in_another_arrangement) {
  for (int deep = 0; deep < 2; deep++)
    for (int from = 0; from < LOOK_WAYS; from++) {
      desk d;
      if (!open_with(&d, "cut-a-little", deep, "Well")) return;
      switch_to(&d, (look_way)from);
      spfx_rect r = {0};
      CHECK(whole_rect(&d, &r));
      put_at_the_right(&d, -0.15f * r.w);
      const float was = part_in_view(&d, NULL);
      CHECK(was < 0.98f);
      switch_to(&d, (look_way)((from + 1) % LOOK_WAYS));
      check_in_view(&d, was - 0.01f, "in the next");
      desk_close(&d);
    }
}
