// Canvas in a window under 900 points: nothing is pinned, and the card is a sheet at the lower edge.
#include "editor/support.h"

static spfx_rect sheet_of(desk *d) {
  return spfx_ui_rect_of(d->look->ui, d->look->card_box);
}

static float pill_of(desk *d) {
  spfx_rect pill = {0};
  CHECK(desk_find(d, "pill", &pill));
  return pill.y;
}

TEST(what_is_chosen_comes_out_from_under_the_sheet) {
  desk d;
  if (!desk_open_sized(&d, "sheet-shows", LOOK_CANVAS, 820, 700)) return;
  float zoom = ses_view_zoom(d.ses);
  desk_choose_fox(&d);
  desk_settle(&d);
  spfx_rect fox, sheet = sheet_of(&d);
  CHECK(sheet.x == 0 && sheet.w == 820 && sheet.y + sheet.h == 700);
  CHECK(sheet.h <= 700 * 0.45f + 1);
  CHECK(pill_of(&d) + 40 <= sheet.y);
  CHECK(look_chosen_rect(d.look, &fox));
  CHECK(fox.y >= 0 && fox.y + fox.h <= pill_of(&d));
  CHECK_NEAR(ses_view_zoom(d.ses), zoom, 1e-4);
  desk_close(&d);
}

// More than half of the well is in sight above the sheet, which is enough in a list, but not here: what was
// chosen is what the hand goes to next.
TEST(a_thing_that_the_sheet_would_half_cover_comes_out_altogether) {
  desk d;
  if (!desk_open_sized(&d, "sheet-half", LOOK_CANVAS, 800, 700)) return;
  look_ask(d.look, LOOK_DO_FULL_SIZE, 0);
  spfx_ui_invalidate(d.look->ui, d.look->screen);
  desk_settle(&d);
  spfx_vec2 foot = desk_place(&d, -8, 0);
  ses_view_scroll(d.ses, &(ses_pointer){0}, (spfx_vec2){400 - foot.x, 603 - foot.y}, 0);
  desk_settle(&d);
  foot = desk_place(&d, -8, 0);
  CHECK_NEAR(foot.y, 603, 3);
  desk_click(&d, foot.x, foot.y - 30);
  CHECK_STR(desk_chosen(&d), "Well");
  desk_settle(&d);
  spfx_rect well;
  CHECK(look_chosen_rect(d.look, &well));
  CHECK(sheet_of(&d).y < 603);
  if (well.y < 0 || well.y + well.h > pill_of(&d))
    test_fail(__FILE__, __LINE__, "the well is at %.0f to %.0f, the pill at %.0f", (double)well.y,
              (double)(well.y + well.h), (double)pill_of(&d));
  desk_close(&d);
}

TEST(the_sheet_closes_to_its_header_and_stays_so) {
  desk d;
  if (!desk_open_sized(&d, "sheet-folds", LOOK_CANVAS, 820, 700)) return;
  desk_choose_fox(&d);
  desk_settle(&d);
  float high = sheet_of(&d).h;
  desk_press(&d, "card/head/fold");
  desk_settle(&d);
  float low = sheet_of(&d).h;
  CHECK(low < 60 && low >= 32);
  CHECK(!desk_has(&d, "card/body"));
  CHECK_NEAR(pill_of(&d) + 40 + 8, 700 - low, 0.6); // It comes down with it.
  desk_select(&d, "Signpost");
  desk_settle(&d);
  CHECK_NEAR(sheet_of(&d).h, low, 0.6);
  desk_press(&d, "card/head/fold");
  desk_settle(&d);
  CHECK(sheet_of(&d).h > low + 100);
  desk_select(&d, "Fox");
  desk_settle(&d);
  CHECK_NEAR(sheet_of(&d).h, high, 0.6);
  desk_close(&d);
}

// Nobody can play a game whose lower half is hidden.
TEST(a_game_is_played_above_the_header_until_the_sheet_is_asked_for) {
  desk d;
  if (!desk_open_sized(&d, "sheet-plays", LOOK_CANVAS, 820, 700)) return;
  desk_choose_fox(&d);
  desk_settle(&d);
  float high = sheet_of(&d).h;
  desk_play(&d);
  CHECK(sheet_of(&d).h < 60);
  desk_press(&d, "card/head/fold");
  desk_frames(&d, 4);
  CHECK(sheet_of(&d).h > 200);
  CHECK(desk_has(&d, desk_jump(LOOK_CANVAS)));
  desk_press(&d, "card/head/fold");
  desk_frames(&d, 4);
  CHECK(sheet_of(&d).h < 60);
  desk_stop(&d);
  desk_settle(&d);
  CHECK_NEAR(sheet_of(&d).h, high, 0.6); // What was open before is open again.
  desk_close(&d);
}

TEST(a_wide_sheet_has_two_columns_and_a_narrow_one_has_one) {
  static const struct {
    const char *name;
    int width;
    bool two;
  } all[] = {{"sheet-two", 820, true}, {"sheet-one", 600, false}};
  for (int i = 0; i < 2; i++) {
    desk d;
    if (!desk_open_sized(&d, all[i].name, LOOK_CANVAS, all[i].width, 700)) return;
    desk_select(&d, "Fox");
    desk_settle(&d);
    CHECK(desk_has(&d, "card/second") == all[i].two);
    CHECK(desk_has(&d, desk_jump(LOOK_CANVAS)));
    desk_close(&d);
  }
}

TEST(the_sheet_gets_out_of_the_way_of_what_is_dragged) {
  desk d;
  if (!desk_open_sized(&d, "sheet-carried", LOOK_CANVAS, 820, 700)) return;
  desk_select(&d, "Fox");
  desk_do(&d, LOOK_DO_FRAME);
  desk_settle(&d);
  spfx_vec2 from = desk_place(&d, -6, 0.8f), to = desk_place(&d, -4.4f, 0.8f);
  desk_move(&d, from.x, from.y);
  desk_down(&d);
  for (int i = 1; i <= 10; i++) desk_move(&d, from.x + (to.x - from.x) * (float)i / 10, from.y);
  desk_frames(&d, 3);
  CHECK(sheet_of(&d).h < 60);
  desk_up(&d);
  desk_settle(&d);
  CHECK(sheet_of(&d).h > 200);
  CHECK(desk_number(&d, "transform.position") > -6);
  desk_close(&d);
}

// Whoever moves the view has seen where the thing is then. Only what was carried comes out again.
TEST(the_view_stays_where_a_hand_has_moved_it) {
  static const float out[] = {0.1f, 0.3f, 0.45f};
  desk d;
  if (!desk_open_sized(&d, "sheet-moved", LOOK_CANVAS, 800, 700)) return;
  for (int how = 0; how < 3; how++) // From beside it, and from the thing itself with either hand.
    for (size_t i = 0; i < LOOK_COUNT(out); i++) {
      desk_do(&d, LOOK_DO_HOME);
      desk_select(&d, "Low ledge");
      desk_settle(&d);
      spfx_rect ledge, now;
      CHECK(look_chosen_rect(d.look, &ledge));
      float by = -ledge.x - ledge.w * out[i], x = ledge.x + ledge.w * 0.7f, y = ledge.y + ledge.h / 2;
      if (!how) y -= 120;
      if (how == 2) {
        desk_hold(&d, SPFX_KEY_SPACE, true);
        desk_drag(&d, x, y, x + by, y);
        desk_hold(&d, SPFX_KEY_SPACE, false);
      } else {
        desk_right_drag(&d, x, y, x + by, y);
      }
      desk_settle(&d);
      desk_frames(&d, 20);
      CHECK_STR(desk_chosen(&d), "Low ledge");
      CHECK(look_chosen_rect(d.look, &now));
      if (fabsf(now.x - ledge.x - by) > 1)
        test_fail(__FILE__, __LINE__, "%d: %.0f %% of it out, it went back from %.0f to %.0f", how,
                  (double)(out[i] * 100), (double)(ledge.x + by), (double)now.x);
    }
  desk_close(&d);
}

// Where the open sheet will be, just above the header that a closed one is.
static void lay_the_well_low(desk *d) {
  desk_select(d, "Well");
  desk_settle(d);
  spfx_rect well = {0};
  CHECK(look_chosen_rect(d->look, &well));
  float by = 603 - well.y - well.h;
  ses_select_none(d->ses);
  desk_frames(d, 4);
  desk_right_drag(d, 500, 200, 500, 200 + by);
  desk_settle(d);
  CHECK_NEAR(desk_place(d, -10, 0).y, 603, 1);
}

static void check_above_the_pill(desk *d) {
  desk_frames(d, 20);
  spfx_rect well = {0};
  CHECK_STR(desk_chosen(d), "Well");
  CHECK(look_chosen_rect(d->look, &well));
  if (well.y < 0 || well.y + well.h > pill_of(d))
    test_fail(__FILE__, __LINE__, "the well is at %.0f to %.0f, the pill at %.0f", (double)well.y,
              (double)(well.y + well.h), (double)pill_of(d));
}

// Whenever it was chosen: what lies under the sheet comes out when the sheet opens.
TEST(what_was_chosen_while_paused_comes_out_after_the_stop) {
  desk d;
  if (!desk_open_sized(&d, "sheet-paused", LOOK_CANVAS, 800, 700)) return;
  lay_the_well_low(&d);
  desk_play(&d);
  desk_do(&d, LOOK_DO_PAUSE);
  desk_select(&d, "Well");
  desk_settle(&d);
  desk_stop(&d);
  desk_settle(&d);
  check_above_the_pill(&d);
  desk_close(&d);
}

TEST(what_was_chosen_with_a_closed_sheet_comes_out_when_it_opens) {
  desk d;
  if (!desk_open_sized(&d, "sheet-late", LOOK_CANVAS, 800, 700)) return;
  lay_the_well_low(&d);
  desk_select(&d, "High coin");
  desk_press(&d, "card/head/fold");
  desk_select(&d, "Well");
  desk_settle(&d);
  spfx_rect low, clear, moved;
  CHECK(look_chosen_rect(d.look, &low));
  CHECK_NEAR(low.y + low.h, 603, 1); // The header alone hides nothing of it.
  CHECK(low.y + low.h < pill_of(&d));
  desk_press(&d, "card/head/fold");
  desk_settle(&d);
  check_above_the_pill(&d);

  // Once. Whoever moves the view then has the last word, also when the sheet closes and opens again.
  CHECK(look_chosen_rect(d.look, &clear));
  desk_right_drag(&d, 600, 100, 600, 160);
  for (int i = 0; i < 2; i++) desk_press(&d, "card/head/fold");
  desk_settle(&d);
  CHECK(look_chosen_rect(d.look, &moved));
  CHECK_NEAR(moved.y, clear.y + 60, 1);
  desk_close(&d);
}
