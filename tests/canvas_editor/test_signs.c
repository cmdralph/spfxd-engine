// Canvas: a problem of a thing shows at the thing.
#include "editor/support.h"
#include "session/internal.h"
#include <stdio.h>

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

TEST(a_sign_stands_at_the_corner_of_its_thing_and_chooses_it) {
  desk d;
  if (!desk_open_sized(&d, "sign", LOOK_CANVAS, 1440, 900)) return;
  redraw(&d);
  spfx_rect sign, thing = bounds(&d, "Signpost");
  CHECK(desk_find(&d, "sign", &sign));
  CHECK(sign.w == 24 && sign.h == 24);
  CHECK_NEAR(sign.x + 12, thing.x + thing.w, 1);
  CHECK_NEAR(sign.y + 12, thing.y, 1);
  desk_click(&d, sign.x + 12, sign.y + 12);
  desk_frames(&d, 5);
  CHECK_STR(desk_chosen(&d), "Signpost");
  CHECK(desk_press(&d, "card/trouble/fix"));
  desk_frames(&d, 5);
  CHECK(!desk_has(&d, "sign")); // Solved.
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
