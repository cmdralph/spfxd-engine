// Canvas: the outline and the card float, or stay at the sides of the window.
#include "editor/support.h"
#include "session/internal.h"
#include <SDL3/SDL.h>
#include <stdio.h>

#define OUTLINE_PIN "outline/tools/pin"
#define CARD_PIN    "card/head/pin"

static float scene_width(const desk *d) {
  return d->look->scene.w;
}

static spfx_rect card_of(desk *d) {
  return spfx_ui_rect_of(d->look->ui, d->look->card_box);
}

static void press(desk *d, const char *path) {
  CHECK(desk_press(d, path));
  desk_frames(d, 30);
}

static bool open(desk *d, const char *name, int width, int height) {
  return desk_open_sized(d, name, LOOK_CANVAS, width, height);
}

// The pixels that show a place, from the middle of the scene's part of the window: what is in view.
static float from_middle(desk *d, float x) {
  return desk_place(d, x, 0).x - d->look->scene.x - d->look->scene.w / 2;
}

TEST(the_outline_stays_at_the_side_and_the_scene_makes_room) {
  desk d;
  if (!open(&d, "pin-outline", 1440, 900)) return;
  spfx_vec2 before = desk_place(&d, -6, 0);
  float zoom = ses_view_zoom(d.ses), near = from_middle(&d, 3);
  desk_do(&d, LOOK_DO_LIST);
  press(&d, OUTLINE_PIN);
  spfx_rect outline;
  CHECK(desk_find(&d, "outline", &outline));
  CHECK(outline.x == 0 && outline.y == 0 && outline.w == 264 && outline.h == 900);
  CHECK_NEAR(scene_width(&d), 1440 - 264, 0.5);
  CHECK_NEAR(from_middle(&d, 3) / near, scene_width(&d) / 1440, 0.01); // The same stretch, a little smaller.
  CHECK(!desk_has(&d, "pill/before/Outline"));                         // Nothing left to open.
  press(&d, OUTLINE_PIN);
  CHECK(desk_find(&d, "outline", &outline));
  CHECK(outline.x > 0 && outline.h < 900); // Still open where it floats.
  CHECK_NEAR(scene_width(&d), 1440, 0.5);
  CHECK_NEAR(ses_view_zoom(d.ses), zoom, 1e-4);
  CHECK_NEAR(desk_place(&d, -6, 0).x, before.x, 0.5);
  CHECK_NEAR(desk_place(&d, -6, 0).y, before.y, 0.5);
  desk_close(&d);
}

TEST(the_card_stays_at_the_side_also_when_nothing_is_chosen) {
  desk d;
  if (!open(&d, "pin-card", 1440, 900)) return;
  desk_choose_fox(&d);
  desk_settle(&d);
  spfx_rect floating = card_of(&d);
  press(&d, CARD_PIN);
  spfx_rect card = card_of(&d);
  CHECK(card.x == 1440 - 304 && card.y == 0 && card.w == 304 && card.h == 900);
  CHECK(desk_has(&d, desk_jump(LOOK_CANVAS)));
  ses_select_none(d.ses);
  spfx_ui_invalidate(d.look->ui, d.look->screen);
  desk_frames(&d, 5);
  CHECK_NEAR(scene_width(&d), 1440 - 304, 0.5); // The scene doesn't jump whenever something is let go.
  CHECK(desk_shows(&d, "Choose something to see its values."));
  press(&d, "card/nothing/start");
  CHECK_STR(desk_chosen(&d), "Fox");
  press(&d, CARD_PIN);
  CHECK_NEAR(card_of(&d).x, floating.x, 0.5);
  CHECK_NEAR(card_of(&d).y, floating.y, 0.5);
  ses_select_none(d.ses);
  spfx_ui_invalidate(d.look->ui, d.look->screen);
  desk_frames(&d, 5);
  CHECK(!desk_has(&d, "card"));
  desk_close(&d);
}

TEST(both_are_in_the_menu) {
  desk d;
  if (!open(&d, "pin-menu", 1440, 900)) return;
  static const char *const lines[] = {"Keep the outline at the side", "Keep the card at the side"};
  for (int i = 0; i < 2; i++) {
    char path[64];
    snprintf(path, sizeof(path), "Menu/%s", lines[i]);
    press(&d, "pill/after/more");
    press(&d, path);
  }
  CHECK(d.look->outline_pinned && d.look->card_pinned);
  CHECK_NEAR(scene_width(&d), 1440 - 264 - 304, 0.5);
  press(&d, "pill/after/more");
  press(&d, "Menu/Keep the outline at the side");
  CHECK(!d.look->outline_pinned);
  look_set_way(d.look, LOOK_BENCH); // Where nothing floats, there is nothing to keep.
  desk_frames(&d, 5);
  press(&d, "top/more");
  CHECK(desk_has(&d, "Menu/Arrangement"));
  CHECK(!desk_has(&d, "Menu/Keep the card at the side"));
  desk_close(&d);
}

TEST(nothing_is_pinned_where_there_is_no_room_for_it) {
  desk d;
  if (!open(&d, "pin-narrow", 899, 700)) return;
  const char *why = NULL;
  CHECK(!look_can(d.look, LOOK_DO_PIN_CARD, &why));
  CHECK_STR(why, "There is no room for it in a window this narrow.");
  desk_do(&d, LOOK_DO_LIST);
  CHECK(!desk_has(&d, OUTLINE_PIN));
  desk_select(&d, "Fox");
  CHECK(!desk_has(&d, CARD_PIN));
  desk_close(&d);
}

// 900 less the card leaves 596, and the scene keeps 440 of that.
TEST(where_only_one_has_room_it_is_the_card) {
  desk d;
  if (!open(&d, "pin-one", 900, 700)) return;
  desk_do(&d, LOOK_DO_LIST);
  press(&d, OUTLINE_PIN);
  CHECK(d.look->sides.left > 0);
  desk_select(&d, "Fox");
  press(&d, CARD_PIN);
  CHECK(d.look->sides.right > 0 && d.look->sides.left <= 0);
  CHECK(d.look->outline_pinned); // It waits for a larger window, and can still be let go of.
  CHECK(look_can(d.look, LOOK_DO_PIN_OUTLINE, NULL));
  desk_do(&d, LOOK_DO_LIST);
  CHECK(desk_has(&d, "outline"));
  press(&d, OUTLINE_PIN);
  CHECK(!d.look->outline_pinned);
  const char *why = NULL;
  CHECK(!look_can(d.look, LOOK_DO_PIN_OUTLINE, &why));
  CHECK_STR(why, "There is no room for it beside the card. Make the window wider.");
  desk_close(&d);
}

TEST(a_border_can_be_dragged_and_goes_back_with_two_clicks) {
  desk d;
  if (!open(&d, "pin-border", 1440, 900)) return;
  d.look->outline_pinned = d.look->card_pinned = true;
  desk_select(&d, "Fox");
  desk_frames(&d, 30);
  spfx_rect edge;
  CHECK(desk_find(&d, "outline's edge", &edge));
  desk_drag(&d, 264, 450, 330, 450);
  desk_frames(&d, 5);
  CHECK_NEAR(d.look->sides.left, 330, 1.5);
  desk_drag(&d, d.look->sides.left, 450, 40, 450); // Not narrower than its rows can be read.
  desk_frames(&d, 5);
  CHECK_NEAR(d.look->sides.left, 200, 0.5);
  desk_drag(&d, 1440 - 304, 450, 700, 450);
  desk_frames(&d, 5);
  CHECK_NEAR(d.look->sides.right, 480, 0.5);
  CHECK(scene_width(&d) >= 440);
  CHECK(card_of(&d).w == d.look->sides.right);
  desk_double_click(&d, 1440 - 480, 300);
  desk_frames(&d, 5);
  CHECK_NEAR(d.look->sides.right, 304, 0.5);
  desk_close(&d);
}

TEST(what_is_pinned_is_so_tomorrow) {
  desk d;
  if (!open(&d, "pin-kept", 1440, 900)) return;
  d.look->outline_pinned = d.look->card_pinned = true;
  desk_frames(&d, 30);
  desk_drag(&d, 264, 450, 300, 450);
  desk_frames(&d, 5);
  float left = d.look->sides.left;
  CHECK_NEAR(left, 300, 1.5);
  if (!desk_open_again(&d)) return;
  desk_frames(&d, 5);
  CHECK_NEAR(d.look->sides.left, left, 0.5);
  CHECK(d.look->sides.right == 304);
  d.width = 820;
  if (!desk_open_again(&d)) return;
  CHECK(d.look->sides.sheet && d.look->sides.left <= 0 && d.look->sides.right <= 0);
  d.width = 1440;
  if (!desk_open_again(&d)) return;
  CHECK_NEAR(d.look->sides.left, left, 0.5); // A small window in between changes nothing.
  CHECK(d.look->sides.right == 304);
  desk_close(&d);
}

// ---- By its header ----

// Takes the card by its header and leaves it held `x`, `y` further on.
static void carry(desk *d, float x, float y) {
  spfx_rect kind;
  CHECK(desk_find(d, "card/head/kind", &kind));
  spfx_vec2 at = {kind.x + kind.w / 2, kind.y + kind.h / 2};
  desk_move(d, at.x, at.y);
  desk_down(d);
  for (int i = 1; i <= 8; i++) desk_move(d, at.x + x * (float)i / 8, at.y + y * (float)i / 8);
  desk_frames(d, 3);
}

TEST(the_card_is_pinned_by_dragging_it_to_the_edge) {
  desk d;
  if (!open(&d, "pin-drag", 1440, 900)) return;
  desk_select(&d, "Fox");
  desk_settle(&d);
  spfx_rect before = card_of(&d);
  float in = before.x + 20;
  carry(&d, 1440 - in - 60, 0); // Near it isn't at it.
  CHECK(!desk_has(&d, "to the side"));
  desk_up(&d);
  desk_frames(&d, 30);
  CHECK(!d.look->card_pinned);
  desk_do(&d, LOOK_DO_UNDO); // Nothing in the scene has changed by this.
  CHECK_STR(desk_chosen(&d), "Fox");
  in = card_of(&d).x + 20;
  float moved = card_of(&d).x;
  carry(&d, 1440 - in - 4, 0);
  CHECK(desk_has(&d, "to the side")); // It says so before the hand lets go.
  desk_up(&d);
  desk_frames(&d, 30);
  CHECK(d.look->card_pinned && !desk_has(&d, "to the side"));
  CHECK_NEAR(card_of(&d).h, 900, 0.5);
  carry(&d, -10, 0); // A hand that only shook.
  desk_up(&d);
  desk_frames(&d, 30);
  CHECK(d.look->card_pinned);
  press(&d, CARD_PIN);
  CHECK_NEAR(card_of(&d).x, moved, 1); // It floats again where it was before the drag that pinned it.
  desk_close(&d);
}

TEST(the_card_is_pulled_off_the_edge_and_escape_puts_it_back) {
  desk d;
  if (!open(&d, "pin-pull", 1440, 900)) return;
  d.look->card_pinned = true;
  desk_select(&d, "Fox");
  desk_frames(&d, 30);
  carry(&d, -300, 40);
  CHECK(!d.look->card_pinned);
  desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
  desk_frames(&d, 30);
  CHECK(d.look->card_pinned);
  CHECK_STR(desk_chosen(&d), "Fox"); // Only the drag was given up.
  desk_up(&d);
  desk_frames(&d, 30);
  CHECK(d.look->card_pinned);
  carry(&d, -300, 40);
  spfx_rect held = card_of(&d);
  CHECK(d.pointer.x >= held.x && d.pointer.x < held.x + held.w); // It hangs at the hand.
  CHECK(d.pointer.y >= held.y && d.pointer.y < held.y + 48);
  desk_up(&d);
  desk_frames(&d, 30);
  CHECK(!d.look->card_pinned && d.look->card.moved);
  CHECK_NEAR(card_of(&d).x, held.x, 1);
  desk_close(&d);
}

TEST(in_a_large_window_the_card_stands_near_its_thing) {
  desk d;
  if (!open(&d, "near", 2560, 1440)) return;
  desk_choose_fox(&d);
  desk_settle(&d);
  ses_outline_shape fox;
  CHECK(ses_view_shape(d.ses, desk_item(&d, "Fox"), &fox));
  spfx_rect card = card_of(&d);
  CHECK(card.y + card.h <= fox.bounds.y); // It hides nothing of it,
  float away = fabsf(card.x + card.w / 2 - fox.bounds.x - fox.bounds.w / 2);
  if (away > 200) test_fail(__FILE__, __LINE__, "the card is %.0f points beside the fox", (double)away);
  desk_close(&d);
}

TEST(a_card_makes_way_for_the_outline) {
  desk d;
  if (!open(&d, "outline-way", 900, 700)) return;
  desk_select(&d, "High ledge");
  desk_settle(&d);
  desk_do(&d, LOOK_DO_LIST);
  desk_frames(&d, 30);
  CHECK(card_of(&d).x >= 16 + 264 + 16);
  desk_do(&d, LOOK_DO_LIST);
  desk_frames(&d, 30);
  carry(&d, -900, 500); // By hand into the corner, where the outline opens.
  desk_up(&d);
  desk_frames(&d, 5);
  spfx_rect put = card_of(&d);
  CHECK(put.x < 16);
  desk_do(&d, LOOK_DO_LIST);
  desk_frames(&d, 30);
  CHECK_NEAR(card_of(&d).x, 16 + 264 + 16, 0.5);
  desk_do(&d, LOOK_DO_LIST);
  desk_frames(&d, 30);
  CHECK_NEAR(card_of(&d).x, put.x, 0.5); // Back where the hand had put it.
  desk_close(&d);
}

// Whether the last jump goes through the card.
static bool over_the_jump(desk *d) {
  spfx_rect card = card_of(d);
  size_t count = ses_view_trail(d->ses, 0, NULL, 0);
  spfx_vec2 *points = SDL_calloc(count + 1, sizeof(*points));
  count = SDL_min(ses_view_trail(d->ses, 0, points, count), count);
  CHECK(count > 10);
  bool over = false;
  float k = look_pixels_per_point(d->look);
  for (size_t i = 0; i < count; i++) {
    float x = points[i].x / k, y = points[i].y / k;
    over = over || (x > card.x && x < card.x + card.w && y > card.y && y < card.y + card.h);
  }
  SDL_free(points);
  return over;
}

// Nothing moves when play starts, although the outline closes then. After Stop the card goes back, or it
// would lie over the very jump that was tuned.
TEST(a_card_that_stepped_aside_goes_back_when_the_outline_is_gone) {
  desk d;
  if (!open(&d, "outline-back", 1440, 900)) return;
  desk_choose_fox(&d);
  desk_settle(&d);
  float home = card_of(&d).x;
  desk_do(&d, LOOK_DO_LIST);
  desk_frames(&d, 30);
  float aside = card_of(&d).x;
  CHECK(aside >= 16 + 264 + 16 && home < aside);
  desk_do(&d, LOOK_DO_LIST);
  desk_frames(&d, 30);
  CHECK_NEAR(card_of(&d).x, home, 0.5);

  desk_do(&d, LOOK_DO_LIST);
  desk_frames(&d, 30);
  CHECK_NEAR(card_of(&d).x, aside, 0.5);
  desk_play(&d);
  desk_frames(&d, 30);
  CHECK(!d.look->outline_open);
  CHECK_NEAR(card_of(&d).x, aside, 0.5);
  desk_run_and_jump(&d);
  desk_stop(&d);
  desk_frames(&d, 40);
  CHECK_NEAR(card_of(&d).x, home, 0.5);
  CHECK(!over_the_jump(&d));
  desk_close(&d);

  // One that opened far from the outline has no reason to move.
  if (!open(&d, "outline-far", 1440, 900)) return;
  desk_select(&d, "High ledge");
  desk_settle(&d);
  float far_away = card_of(&d).x;
  CHECK(far_away >= 16 + 264 + 16);
  desk_do(&d, LOOK_DO_LIST);
  desk_frames(&d, 30);
  CHECK_NEAR(card_of(&d).x, far_away, 0.5);
  desk_do(&d, LOOK_DO_LIST);
  desk_frames(&d, 30);
  CHECK_NEAR(card_of(&d).x, far_away, 0.5);
  desk_close(&d);
}

// ---- Motion ----

static int frames_until_still(desk *d) {
  int moved = 0;
  float width = scene_width(d);
  for (int i = 0; i < 60; i++) {
    desk_frames(d, 1);
    if (scene_width(d) != width) moved = i + 1;
    width = scene_width(d);
  }
  return moved;
}

TEST(a_pinned_panel_slides_and_does_not_with_reduced_motion) {
  desk d;
  if (!open(&d, "pin-slides", 1440, 900)) return;
  desk_do(&d, LOOK_DO_LIST);
  CHECK(desk_press(&d, OUTLINE_PIN));
  int frames = frames_until_still(&d);
  CHECK(frames >= 5 && frames <= 20);
  app_prefs_take(d.app, &(app_prefs){.reduced_motion = true});
  desk_frames(&d, 3);
  CHECK(desk_press(&d, OUTLINE_PIN));
  CHECK(frames_until_still(&d) <= 3);
  CHECK_NEAR(scene_width(&d), 1440, 0.5);
  desk_close(&d);
}

TEST(two_clicks_on_its_header_give_a_card_back_its_own_place) {
  desk d;
  if (!open(&d, "card-back", 1440, 900)) return;
  desk_select(&d, "Fox");
  desk_settle(&d);
  spfx_rect own = card_of(&d);
  carry(&d, 500, 120);
  desk_up(&d);
  desk_frames(&d, 30);
  spfx_rect moved = card_of(&d);
  CHECK(moved.x > own.x + 300);
  desk_double_click(&d, moved.x + 20, moved.y + 24);
  desk_frames(&d, 30);
  CHECK(!d.look->card.moved);
  CHECK_NEAR(card_of(&d).x, own.x, 1);
  CHECK_NEAR(card_of(&d).y, own.y, 1);
  desk_close(&d);
}
