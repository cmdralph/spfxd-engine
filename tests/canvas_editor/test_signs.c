// Canvas: a problem of a thing shows at the thing.
#include "editor/support.h"
#include "session/internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

// As the engine would report it.
static void wrong(desk *d, const char *name, const char *code, const char *text) {
  spfx_diag_sink sink = ses_diag(d->ses);
  sink.fn(sink.user, &(spfx_diag){.severity = SPFX_ERROR,
                                  .code = code,
                                  .message = text,
                                  .asset = ses_scene(d->ses),
                                  .object = desk_item(d, name).id});
}

static void redraw(desk *d) {
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_frames(d, 5);
}

static spfx_rect bounds(desk *d, const char *name) {
  ses_outline_shape shape;
  CHECK(ses_view_shape(d->ses, desk_item(d, name), &shape));
  return shape.bounds;
}

TEST(a_sign_stands_at_the_upper_right_of_its_thing_and_chooses_it) {
  desk d;
  if (!desk_open_sized(&d, "sign", LOOK_CANVAS, 1440, 900)) return;
  redraw(&d);
  spfx_rect sign, thing = bounds(&d, "Signpost");
  CHECK(desk_find(&d, "sign", &sign));
  CHECK(sign.w == 24 && sign.h == 24);
  // Its picture is empty at the corners, so the sign is on the oval within the bounds and not at their
  // corner.
  CHECK_NEAR(sign.x + 12 - thing.x - thing.w / 2, thing.w / 2 * 0.71f, 1);
  CHECK_NEAR(thing.y + thing.h / 2 - sign.y - 12, thing.h / 2 * 0.71f, 1);
  desk_click(&d, sign.x + 12, sign.y + 12);
  desk_frames(&d, 5);
  CHECK_STR(desk_chosen(&d), "Signpost");
  CHECK(desk_press(&d, "card/trouble/fix"));
  desk_frames(&d, 5);
  CHECK(!desk_has(&d, "sign")); // Solved.
  desk_close(&d);
}

// On the oval it would cover the coin that it is about.
TEST(the_sign_of_a_small_thing_stands_at_its_corner) {
  desk d;
  if (!desk_open_sized(&d, "sign-small", LOOK_CANVAS, 1440, 900)) return;
  wrong(&d, "High coin", "test.coin", "The coin is bent.");
  redraw(&d);
  spfx_rect sign, coin = bounds(&d, "High coin");
  CHECK(coin.w < 48);
  CHECK(desk_find(&d, "The coin is bent.", &sign));
  CHECK_NEAR(sign.x + 12, coin.x + coin.w, 1);
  CHECK_NEAR(sign.y + 12, coin.y, 1);
  desk_close(&d);
}

TEST(a_sign_goes_with_its_thing_and_stays_in_view) {
  desk d;
  if (!desk_open_sized(&d, "sign-edge", LOOK_CANVAS, 1440, 900)) return;
  redraw(&d);
  spfx_rect sign, thing = bounds(&d, "Signpost");
  // The view is moved until only the lower left part of the thing is in it.
  desk_right_drag(&d, 720, 300, 720 + 1440 - thing.x - 10, 300);
  redraw(&d);
  thing = bounds(&d, "Signpost");
  CHECK(thing.x < 1440 && thing.x + thing.w > 1440);
  CHECK(desk_find(&d, "sign", &sign));
  CHECK_NEAR(sign.x + sign.w, 1440 - 4, 0.5);
  desk_right_drag(&d, 720, 300, 760, 300);
  redraw(&d);
  CHECK(!desk_has(&d, "sign")); // Nothing of it is in view, so its sign would point at another thing.
  desk_close(&d);
}

TEST(several_problems_of_a_thing_are_one_sign) {
  desk d;
  if (!desk_open_sized(&d, "sign-many", LOOK_CANVAS, 1440, 900)) return;
  wrong(&d, "Well", "test.one", "The well is dry.");
  redraw(&d);
  spfx_rect sign;
  CHECK(desk_find(&d, "The well is dry.", &sign));
  CHECK(sign.w == 24);
  wrong(&d, "Well", "test.two", "The well leans.");
  wrong(&d, "Well", "test.three", "The well has no rope.");
  redraw(&d);
  CHECK(!desk_has(&d, "The well leans."));
  CHECK(desk_find(&d, "The well is dry. And 2 more.", &sign));
  CHECK(sign.w > 28 && sign.w < 48); // With the number beside the mark.
  desk_close(&d);
}

TEST(too_many_signs_would_hide_the_scene) {
  desk d;
  if (!desk_open_sized(&d, "sign-flood", LOOK_CANVAS, 1440, 900)) return;
  desk_do(&d, LOOK_DO_HOME);
  desk_frames(&d, 30);
  static const char *const few[] = {"Fox", "Well", "High ledge", "Old tree"};
  for (size_t i = 0; i < LOOK_COUNT(few); i++) wrong(&d, few[i], "test.few", "It is wrong.");
  redraw(&d);
  CHECK(desk_has(&d, "sign"));
  for (size_t i = 1; i < d.look->node_count; i++) {
    char text[64];
    snprintf(text, sizeof(text), "Thing %zu is wrong.", i);
    spfx_diag_sink sink = ses_diag(d.ses);
    sink.fn(sink.user, &(spfx_diag){.severity = SPFX_ERROR,
                                    .code = "test.all",
                                    .message = text,
                                    .asset = ses_scene(d.ses),
                                    .object = d.look->nodes[i].row.item.id});
  }
  desk_do(&d, LOOK_DO_NOTHING);
  desk_do(&d, LOOK_DO_FRAME); // Everything.
  desk_frames(&d, 30);
  CHECK(d.look->trouble_count > 30);
  CHECK(!desk_has(&d, "sign"));
  CHECK(desk_has(&d, "pill/after/problems")); // They are still counted.
  desk_close(&d);
}

TEST(signs_go_while_a_game_runs_and_while_something_waits_for_its_place) {
  desk d;
  if (!desk_open_sized(&d, "sign-play", LOOK_CANVAS, 1440, 900)) return;
  redraw(&d);
  CHECK(desk_has(&d, "sign"));
  desk_play(&d);
  CHECK(!desk_has(&d, "sign"));
  desk_do(&d, LOOK_DO_PAUSE);
  CHECK(desk_has(&d, "sign"));
  desk_stop(&d);
  CHECK(desk_has(&d, "sign"));
  desk_do(&d, LOOK_DO_ADD);
  CHECK(desk_press(&d, "Light"));
  desk_frames(&d, 5);
  CHECK(d.look->placing.name[0]);
  CHECK(!desk_has(&d, "sign")); // A click there puts the new thing down.
  desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
  desk_frames(&d, 5);
  CHECK(desk_has(&d, "sign"));
  desk_close(&d);
}

TEST(panels_lie_over_signs) {
  desk d;
  if (!desk_open_sized(&d, "sign-under", LOOK_CANVAS, 1440, 900)) return;
  redraw(&d);
  spfx_rect sign;
  CHECK(desk_find(&d, "sign", &sign));
  desk_right_drag(&d, 720, 300, 720 + 100 - sign.x, 300 + 200 - sign.y); // Where the outline opens.
  desk_do(&d, LOOK_DO_LIST);
  desk_frames(&d, 30);
  desk_click(&d, 112, 212);
  desk_frames(&d, 5);
  CHECK(strcmp(desk_chosen(&d), "Signpost") != 0); // The click was for a row of the outline.
  desk_close(&d);
}

static int bounds_order(const void *a, const void *b) { // By how far up they are.
  float x = ((const spfx_rect *)a)->y, y = ((const spfx_rect *)b)->y;
  return (x > y) - (x < y);
}

// The signs on the screen, from the top.
static int signs(desk *d, spfx_rect *out, int max) {
  int count = d->look->sign_count < max ? d->look->sign_count : max;
  for (int i = 0; i < count; i++) out[i] = spfx_ui_rect_of(d->look->ui, d->look->signs[i].box);
  qsort(out, (size_t)count, sizeof(*out), bounds_order);
  return d->look->sign_count;
}

TEST(a_sign_leaves_the_wheel_and_the_other_buttons_to_the_scene) {
  desk d;
  if (!desk_open_sized(&d, "sign-through", LOOK_CANVAS, 1440, 900)) return;
  redraw(&d);
  spfx_rect sign, before = bounds(&d, "Signpost"), after;
  CHECK(desk_find(&d, "sign", &sign));
  desk_move(&d, sign.x + 12, sign.y + 12);
  desk_wheel(&d, 0, 2);
  desk_frames(&d, 30);
  after = bounds(&d, "Signpost");
  CHECK(fabsf(after.y - before.y) > 5); // The view moved.

  CHECK(desk_find(&d, "sign", &sign));
  before = after;
  desk_right_drag(&d, sign.x + 12, sign.y + 12, sign.x + 112, sign.y + 62);
  redraw(&d);
  after = bounds(&d, "Signpost");
  CHECK_NEAR(after.x - before.x, 100, 1.5);
  CHECK_NEAR(after.y - before.y, 50, 1.5);

  CHECK(desk_find(&d, "sign", &sign));
  desk_right_click(&d, sign.x + 12, sign.y + 12);
  desk_frames(&d, 5);
  CHECK(desk_has(&d, "Menu")); // The scene's, as beside the sign.
  desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
  desk_frames(&d, 5);
  CHECK(desk_has(&d, "sign"));
  desk_close(&d);
}

// What a thing holds may be all there is to see of it, and then both have the same corner.
TEST(two_signs_never_hide_each_other) {
  desk d;
  if (!desk_open_sized(&d, "sign-two", LOOK_CANVAS, 1440, 900)) return;
  desk_select(&d, "Signpost");
  CHECK(ses_delete_selection(d.ses));
  wrong(&d, "Flame", "test.flame", "The flame is out."); // First, and still the lower one.
  wrong(&d, "Lantern", "test.lantern", "The lantern is dark.");
  redraw(&d);
  spfx_rect r[4], lantern, flame;
  CHECK_INT(signs(&d, r, 4), 2);
  CHECK(desk_find(&d, "The lantern is dark.", &lantern));
  CHECK(desk_find(&d, "The flame is out.", &flame));
  CHECK_NEAR(flame.x, lantern.x, 1);
  CHECK_NEAR(flame.y - lantern.y, 28, 0.6);
  desk_picture(&d, "canvas-two-signs");
  desk_click(&d, flame.x + 12, flame.y + 12);
  desk_frames(&d, 5);
  CHECK_STR(desk_chosen(&d), "Flame");
  desk_click(&d, lantern.x + 12, lantern.y + 12);
  desk_frames(&d, 5);
  CHECK_STR(desk_chosen(&d), "Lantern");

  // At the lower edge there is no room below, so it goes up.
  desk_right_drag(&d, 720, 300, 720, 300 + 896 - 26 - lantern.y);
  redraw(&d);
  CHECK_INT(signs(&d, r, 4), 2);
  CHECK(r[1].y + r[1].h <= 896.5f);
  CHECK(r[1].y - r[0].y >= 27.5f);
  CHECK(desk_find(&d, "The flame is out.", &flame));
  CHECK_NEAR(flame.y, r[0].y, 0.6);
  desk_close(&d);
}

// However many things have a problem elsewhere, the one in view keeps its sign.
TEST(problems_out_of_view_take_no_sign_away) {
  desk d;
  if (!desk_open_sized(&d, "sign-elsewhere", LOOK_CANVAS, 1440, 900)) return;
  desk_select(&d, "Far coin");
  for (int i = 0; i < 40; i++) CHECK(ses_duplicate_selection(d.ses));
  redraw(&d);
  desk_select(&d, "High coin");
  desk_do(&d, LOOK_DO_FRAME);
  desk_frames(&d, 30);
  int out = 0;
  for (size_t i = 1; i < d.look->node_count; i++) {
    ses_outline_shape shape;
    if (ses_view_shape(d.ses, d.look->nodes[i].row.item, &shape)) {
      spfx_rect b = shape.bounds;
      if (b.x < 1440 && b.y < 900 && b.x + b.w > 0 && b.y + b.h > 0) continue;
    }
    char text[64];
    snprintf(text, sizeof(text), "Thing %zu is wrong.", i);
    spfx_diag_sink sink = ses_diag(d.ses);
    sink.fn(sink.user, &(spfx_diag){.severity = SPFX_ERROR,
                                    .code = "test.out",
                                    .message = text,
                                    .asset = ses_scene(d.ses),
                                    .object = d.look->nodes[i].row.item.id});
    out++;
  }
  CHECK(out > 64); // So many are looked at, and more than LOOK_SIGNS.
  wrong(&d, "High coin", "test.coin", "The coin is bent."); // The last one in the list.
  redraw(&d);
  CHECK(desk_has(&d, "The coin is bent."));
  CHECK_INT(d.look->sign_count, 1);
  desk_close(&d);
}
