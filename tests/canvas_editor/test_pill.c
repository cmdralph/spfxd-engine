// Canvas: the pill, and the two bars that stand above it.
#include "editor/support.h"

#include "ui/internal.h"
#include <SDL3/SDL.h>
#include <stdio.h>

#define COUNT "pill/after/problems"

static spfx_rect rect(desk *d, const char *path) {
  spfx_rect r = {0};
  CHECK(desk_find(d, path, &r));
  return r;
}

static void redraw(desk *d) {
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_frames(d, 5);
}

static float middle(spfx_rect r) {
  return r.x + r.w / 2;
}

TEST(play_stays_in_the_middle_of_what_is_left) {
  desk d;
  if (!desk_open_sized(&d, "pill-middle", LOOK_CANVAS, 1440, 900)) return;
  CHECK_NEAR(middle(rect(&d, "pill/Play")), 720, 1);
  desk_play(&d);
  CHECK_NEAR(middle(rect(&d, "pill/Stop")), 720, 1);
  desk_stop(&d);
  d.look->card_pinned = true;
  redraw(&d);
  desk_frames(&d, 30);
  CHECK_NEAR(middle(rect(&d, "pill/Play")), (1440 - 304) / 2, 1);
  desk_close(&d);
}

TEST(the_magnet_stays_under_the_hand_that_pressed_it) {
  desk d;
  if (!desk_open_sized(&d, "pill-snap", LOOK_CANVAS, 1440, 900)) return;
  float before = middle(rect(&d, "pill/after/Snap to steps"));
  CHECK(!desk_has(&d, "pill/after/step"));
  CHECK(desk_press(&d, "pill/after/Snap to steps"));
  desk_frames(&d, 3);
  CHECK(ses_view_snap(d.ses) > 0);
  CHECK_NEAR(middle(rect(&d, "pill/after/Snap to steps")), before, 0.5);
  spfx_rect step = rect(&d, "pill/after/step"), count = rect(&d, COUNT);
  CHECK(step.x >= count.x + count.w && step.x + step.w <= before - 12);
  desk_close(&d);
}

TEST(it_says_how_long_the_game_has_run) {
  desk d;
  if (!desk_open_sized(&d, "pill-time", LOOK_CANVAS, 1440, 900)) return;
  CHECK(!desk_has(&d, "pill/before/time"));
  desk_play(&d);
  desk_frames(&d, 90);
  double ran = ses_play_time(d.ses);
  CHECK(ran >= 1 && ran < 9);
  char text[16];
  snprintf(text, sizeof(text), "0:0%d", (int)ran);
  CHECK(desk_shows(&d, "Playing a copy"));
  CHECK(desk_shows(&d, text));
  desk_do(&d, LOOK_DO_PAUSE); // A paused game goes on by sixtieths, so then it has tenths.
  int tenths = (int)(ses_play_time(d.ses) * 10 + 1e-6);
  snprintf(text, sizeof(text), "0:0%d.%d", tenths / 10, tenths % 10);
  CHECK(desk_shows(&d, text));
  for (int i = 0; i < 6; i++) desk_do(&d, LOOK_DO_STEP);
  tenths++;
  snprintf(text, sizeof(text), "0:0%d.%d", tenths / 10, tenths % 10);
  CHECK(desk_shows(&d, text));
  desk_stop(&d);
  CHECK(!desk_shows(&d, "Playing a copy"));
  desk_close(&d);
}

TEST(a_narrow_pill_leaves_out_what_the_menu_has) {
  desk d;
  if (!desk_open_sized(&d, "pill-narrow", LOOK_CANVAS, 600, 700)) return;
  spfx_rect pill = rect(&d, "pill");
  CHECK(pill.x >= 16 && pill.x + pill.w <= 600 - 16);
  CHECK(!desk_has(&d, "pill/before/scene") && !desk_shows(&d, "%"));
  CHECK(desk_press(&d, "pill/after/more"));
  desk_frames(&d, 3);
  CHECK(desk_has(&d, "Menu/Another scene…") && desk_has(&d, "Menu/Zoom") &&
        desk_has(&d, "Menu/Snap to steps"));
  desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
  desk_do(&d, LOOK_DO_SCENES); // They have no button here, but their key works.
  CHECK(desk_shows(&d, "Go back to the saved version"));
  desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
  desk_close(&d);
}

static void look_at_it(desk *d) {
  desk_do(d, LOOK_DO_PROBLEM);
  desk_move(d, 700, 30);
}

TEST(the_number_of_problems_has_their_colour_until_somebody_looked) {
  desk d;
  if (!desk_open_sized(&d, "pill-problems", LOOK_CANVAS, 1440, 900)) return;
  desk_move(&d, 700, 30);
  spfx_rect count = rect(&d, COUNT);
  CHECK(look_unseen(d.look));
  CHECK(desk_changed_by(&d, count, look_at_it) > 0.01f);
  CHECK(!look_unseen(d.look));
  CHECK(desk_changed_by(&d, count, look_at_it) < 0.001f);
  CHECK_STR(desk_chosen(&d), "Signpost");
  desk_close(&d);
}

TEST(a_card_that_shows_a_problem_counts_as_looking) {
  desk d;
  if (!desk_open_sized(&d, "pill-card", LOOK_CANVAS, 1440, 900)) return;
  desk_select(&d, "Fox");
  CHECK(look_unseen(d.look));
  desk_select(&d, "Signpost");
  CHECK(!look_unseen(d.look));
  // Solved and back again, it is as new as it was.
  CHECK(desk_press(&d, "card/trouble/fix"));
  desk_frames(&d, 5);
  CHECK(!desk_has(&d, COUNT) && !look_unseen(d.look));
  ses_select_none(d.ses);
  desk_do(&d, LOOK_DO_UNDO);
  ses_select_none(d.ses);
  redraw(&d);
  CHECK(desk_has(&d, COUNT));
  desk_close(&d);
}

// A file that another program saved with a fault in it.
static bool break_script(desk *d) {
  char path[900];
  snprintf(path, sizeof(path), "%s/scripts/fox.luau", d->root);
  static const char broken[] = "local fox = {\n";
  size_t had = d->look->trouble_count;
  if (!SDL_SaveFile(path, broken, sizeof(broken) - 1)) return false;
  uint64_t end = SDL_GetTicks() + 20000;
  while (d->look->trouble_count == had && SDL_GetTicks() < end) {
    desk_frames(d, 1);
    SDL_Delay(1);
  }
  return d->look->trouble_count > had;
}

TEST(a_problem_of_a_file_is_said_above_the_pill) {
  desk d;
  if (!desk_open_sized(&d, "pill-file", LOOK_CANVAS, 1440, 900)) return;
  CHECK(break_script(&d));
  for (int i = 0; i < 9 && !d.look->trouble_open; i++) desk_do(&d, LOOK_DO_PROBLEM);
  CHECK(d.look->trouble_open);
  CHECK_STR(desk_chosen(&d), ""); // It is no thing's.
  desk_settle(&d);
  desk_picture(&d, "canvas-file-problem");
  spfx_rect bar = rect(&d, "trouble"), pill = rect(&d, "pill"), what = rect(&d, "trouble/problem/words/what");
  spfx_rect link = rect(&d, "trouble/problem/words/ways/go");
  CHECK_NEAR(bar.y + bar.h + 8, pill.y, 0.5);
  CHECK_NEAR(link.x, what.x, 0.5);                                // In one line with the words above it,
  CHECK_NEAR(bar.y + bar.h - link.y - link.h, what.y - bar.y, 1); // and as far from the edge as those.
  desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
  desk_frames(&d, 5);
  CHECK(!d.look->trouble_open && !desk_has(&d, "trouble/problem"));
  desk_close(&d);
}

// ---- What was tried ----

static void try_values(desk *d, int count) {
  static const char *const keys[] = {"speed", "acceleration", "braking"};
  desk_play(d);
  for (int i = 0; i < count; i++) {
    char path[80];
    snprintf(path, sizeof(path), "card/script.fox.%s", keys[i]);
    desk_type_number(d, path, "5");
  }
  desk_stop(d);
}

TEST(tried_values_are_beside_their_fields_and_from_three_on_in_one_bar) {
  desk d;
  if (!desk_open_sized(&d, "pill-tried", LOOK_CANVAS, 1440, 900)) return;
  desk_select(&d, "Fox");
  try_values(&d, 2);
  CHECK_INT(d.look->tried_count, 2);
  CHECK(!desk_has(&d, "changes")); // The card has them.
  ses_select_none(d.ses);
  redraw(&d);
  CHECK(desk_has(&d, "changes") && !desk_has(&d, "changes/all"));
  desk_select(&d, "Fox");
  CHECK(!desk_has(&d, "changes"));
  ses_tune_discard(d.ses, SPFX_TUNED_ALL);
  redraw(&d);
  try_values(&d, 3);
  CHECK_INT(d.look->tried_count, 3);
  CHECK(desk_shows(&d, "3 values tried"));
  spfx_rect bar = rect(&d, "changes"), pill = rect(&d, "pill");
  CHECK_NEAR(bar.y + bar.h + 8, pill.y, 0.6);
  CHECK(desk_press(&d, "changes/all/open"));
  desk_frames(&d, 5);
  CHECK(rect(&d, "changes").h > bar.h + 60);
  CHECK(desk_press(&d, "changes/all/Discard all"));
  desk_frames(&d, 5);
  CHECK_INT(d.look->tried_count, 0);
  CHECK(!desk_has(&d, "changes"));
  desk_close(&d);
}

static void check_line(desk *d, int line, const char *says) {
  char path[80];
  char row[32] = "changes/change"; // The first; "#1" is the second.
  if (line > 1) snprintf(row, sizeof(row), "changes/change#%d", line - 1);
  snprintf(path, sizeof(path), "%s/whose", row);
  spfx_ui_id id = spfx_ui_find(d->look->ui, d->look->screen, path);
  const ui_node *n = ui_find_node(d->look->ui, id.id, NULL);
  if (!n) {
    test_fail(__FILE__, __LINE__, "there is no %s", path);
    return;
  }
  CHECK_STR(n->decl.box.text, says);
  static const char *const in_order[] = {"whose", "before", "to", "now", "Discard", "Keep"};
  float x = 0, y = 0;
  for (size_t i = 0; i < LOOK_COUNT(in_order); i++) {
    snprintf(path, sizeof(path), "%s/%s", row, in_order[i]);
    spfx_rect r = rect(d, path);
    if (i == 1 && r.y >= y - 0.5f) x = 0; // The numbers have a line of their own where they need one.
    CHECK(r.w > 0 && r.x >= x - 0.5f);
    id = spfx_ui_find(d->look->ui, d->look->screen, path);
    n = ui_find_node(d->look->ui, id.id, NULL);
    if (i && n && r.w < (float)n->fit[0] - 0.5f) // Only the name gives way.
      test_fail(__FILE__, __LINE__, "%s has %.0f of %.0f points", path, (double)r.w, (double)n->fit[0]);
    if (i == 1 || i == 3) CHECK(n && n->decl.box.tip); // Six numbers of any length still may not fit.
    x = r.x + r.w;
    if (!i) y = r.y + r.h;
  }
  spfx_rect bar = rect(d, "changes");
  CHECK(x <= bar.x + bar.w + 0.5f);
}

// Two coins have the same values, and a person has to know which of them "Keep" is about.
TEST(a_tried_value_says_whose_it_is) {
  desk d;
  if (!desk_open_sized(&d, "pill-whose", LOOK_CANVAS, 900, 700)) return;
  CHECK(ses_rename(d.ses, desk_item(&d, "High coin"), "The coin that lies highest of all of them"));
  desk_select(&d, "Ledge coin");
  desk_play(&d);
  desk_type_number(&d, "card/script.coin.reach", "2");
  desk_select(&d, "The coin that lies highest of all of them");
  desk_type_number(&d, "card/script.coin.reach", "3");
  desk_stop(&d);
  ses_select_none(d.ses);
  redraw(&d);
  check_line(&d, 1, "Reach of Ledge coin");
  check_line(&d, 2, "Reach of The coin that lies highest of all of them");
  CHECK(rect(&d, "changes/change#1/Keep").y >
        rect(&d, "changes/change/Keep").y + rect(&d, "changes/change/Keep").h + 2);
  desk_picture(&d, "whose");
  // The card's head says it for its own, so the other one is left, with its name.
  desk_select(&d, "Ledge coin");
  CHECK(!desk_has(&d, "changes/change#1"));
  check_line(&d, 1, "Reach of The coin that lies highest of all of them");
  // A place has three numbers, and beside long ones no name has room.
  ses_tune_discard(d.ses, SPFX_TUNED_ALL);
  desk_play(&d);
  desk_select(&d, "Well");
  desk_type_number(&d, "card/transform.position/Position X", "-6.25");
  desk_type_number(&d, "card/transform.position/Position Y", "0.5");
  desk_select(&d, "Low ledge");
  desk_type_number(&d, "card/transform.position/Position X", "-1.5");
  desk_type_number(&d, "card/transform.position/Position Y", "2.25");
  desk_stop(&d);
  ses_select_none(d.ses);
  redraw(&d);
  check_line(&d, 1, "Position of Well");
  check_line(&d, 2, "Position of Low ledge");
  desk_picture(&d, "whose-place");
  desk_close(&d);
}
