// The list of things, which all three arrangements have: its signs, and what the filter finds.
#include "editor/support.h"

#include <stdio.h>

static const char *const lists[] = {"outline/Outline", "Outline"}; // Pages has an index instead.

static void open_list(desk *d) {
  if (look_get_way(d->look) == LOOK_CANVAS) desk_do(d, LOOK_DO_LIST);
  desk_frames(d, 20);
}

static spfx_rect in_row(desk *d, const char *thing, const char *part) {
  char path[128];
  snprintf(path, sizeof(path), "%s/%s%s%s", lists[look_get_way(d->look)], thing, part ? "/" : "",
           part ? part : "");
  spfx_rect r = {0};
  desk_find(d, path, &r);
  return r;
}

static void check_columns(look_way way) {
  desk d;
  if (desk_open(&d, "columns", way, LOOK_DARK, 1)) {
    open_list(&d);
    desk_check_picture(&d, "outline-signs");
    // The sample has one thing with a problem, so there is a column for it, and none for what is off.
    CHECK(d.look->any_wrong && !d.look->any_off);
    spfx_rect sky = in_row(&d, "Sky", "name"), post = in_row(&d, "Signpost", "name"),
              sign = in_row(&d, "Signpost", "problem");
    CHECK_NEAR(sky.x + sky.w, post.x + post.w, 0.5);
    CHECK(sign.x >= post.x + post.w);
    float room = sky.w;

    ses_item night = desk_item(&d, "Night");
    ses_set_active(d.ses, &night, 1, false);
    desk_frames(&d, 10);
    sky = in_row(&d, "Sky", "name");
    spfx_rect dark = in_row(&d, "Night", "name"), eye = in_row(&d, "Night", "eye");
    CHECK(sky.w < room - 15);
    CHECK_NEAR(sky.x + sky.w, dark.x + dark.w, 0.5);
    CHECK(eye.x >= dark.x + dark.w);
    CHECK(eye.x + eye.w <= in_row(&d, "Signpost", "problem").x + 0.5f);

    // Without a sign in any row, the names have all the room.
    ses_set_active(d.ses, &night, 1, true);
    desk_do(&d, LOOK_DO_PROBLEM);
    CHECK(desk_press(&d, "fix"));
    desk_settle(&d);
    CHECK(!d.look->any_wrong && !d.look->any_off);
    CHECK(in_row(&d, "Sky", "name").w > room + 15);
  }
  desk_close(&d);
}

TEST(signs_line_up_and_take_no_room_when_there_are_none) {
  check_columns(LOOK_CANVAS);
  check_columns(LOOK_BENCH);
}

static void type_gr(desk *d) {
  desk_key(d, SPFX_UI_MOD_PRIMARY, 'a');
  desk_type(d, "gr");
  desk_frames(d, 20);
}

static void type_more(desk *d) {
  desk_type(d, "a");
  desk_frames(d, 20);
}

// "le" finds Level itself. "gr" finds what lies in it, and Level only leads there.
TEST(what_enter_would_choose_is_lit_up) {
  for (int way = LOOK_CANVAS; way <= LOOK_BENCH; way++) {
    desk d;
    if (!desk_open(&d, "lit", (look_way)way, LOOK_DARK, 1)) return;
    desk_do(&d, LOOK_DO_FIND);
    desk_type(&d, "le");
    desk_frames(&d, 20);
    spfx_rect row = in_row(&d, "Level", NULL), end = {row.x + row.w * 0.6f, row.y + 4, 20, row.h - 8};
    float now = desk_changed_by(&d, end, type_gr);
    CHECK_NEAR(now, 1, 0.01);
    spfx_rect same = in_row(&d, "Level", NULL);
    CHECK_NEAR(same.y, row.y, 0.5);
    CHECK_NEAR(desk_changed_by(&d, end, type_more), 0, 0.01);
    desk_key(&d, 0, SPFX_UI_KEY_ENTER);
    desk_frames(&d, 10);
    CHECK_STR(desk_chosen(&d), "Grass 1");
    desk_close(&d);
  }
}

TEST(a_component_is_added_from_the_table_like_from_any_button) {
  desk d;
  if (!desk_open(&d, "row", LOOK_BENCH, LOOK_DARK, 1)) return;
  desk_select(&d, "Night");
  spfx_rect row = {0}, plus = {0}, label = {0};
  CHECK(desk_find(&d, "add part", &row) && desk_find(&d, "add part/plus", &plus) &&
        desk_find(&d, "table/label", &label));
  CHECK_NEAR(plus.x, label.x, 0.5); // Nothing in the table begins further left than its labels.
  CHECK_NEAR(row.h, spfx_ui_points(d.look->ui, SPFX_UI_N_ROW_H), 0.1);
  CHECK(desk_press(&d, "add part"));
  desk_frames(&d, 10);
  CHECK(desk_has(&d, "components to add"));
  desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
  desk_frames(&d, 5);
  desk_play(&d); // The components of a running game are its own.
  CHECK(!desk_has(&d, "add part"));
  desk_close(&d);
}

TEST(the_time_of_the_game_is_told_like_a_clock) {
  desk d;
  if (!desk_open(&d, "time", LOOK_CANVAS, LOOK_DARK, 1)) return;
  CHECK_STR(look_play_time(d.look), "0:00");
  desk_play(&d);
  CHECK(!strchr(look_play_time(d.look), '.'));
  desk_do(&d, LOOK_DO_PAUSE);
  desk_frames(&d, 5);
  double at = ses_play_time(d.ses);
  char before[32], now[32];
  snprintf(now, sizeof(now), "0:%02d.%d", (int)at, (int)(at * 10 + 1e-6) % 10);
  CHECK_STR(look_play_time(d.look), now);
  snprintf(before, sizeof(before), "%s", now);
  for (int i = 0; i < 6; i++) { // A tenth of a second.
    desk_do(&d, LOOK_DO_STEP);
    desk_frames(&d, 2);
  }
  CHECK(strcmp(look_play_time(d.look), before) > 0);
  desk_close(&d);
}
