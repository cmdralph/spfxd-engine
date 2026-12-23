// The Workbench's own parts: the table with its two columns, the strip at the bottom, the top bar and the
// widths of the columns, as docs/design/bench.md has them.
#include "editor/support.h"

#include <math.h>

#define SPEED "table/Speed/now/Speed"

static spfx_rect rect(desk *d, const char *path) {
  spfx_rect r = {0};
  if (!desk_find(d, path, &r)) test_fail(__FILE__, __LINE__, "\"%s\" is not on the screen", path);
  return r;
}

static void redraw(desk *d) {
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_frames(d, 4);
}

static void say(desk *d, spfx_severity severity, const char *code, const char *text, int line) {
  spfx_diag_sink sink = ses_diag(d->ses);
  sink.fn(sink.user,
          &(spfx_diag){
              .severity = severity, .code = code, .message = text, .path = "scripts/fox.luau", .line = line});
}

static void print(desk *d, const char *text) {
  say(d, SPFX_NOTE, "script.print", text, 3);
}

// A second click close behind the first, which is how a person makes a double click.
static void double_click(desk *d, float x, float y) {
  desk_click(d, x, y);
  app_event e = {
      .event = {.kind = SPFX_EVENT_BUTTON_DOWN, .button = SPFX_BUTTON_LEFT, .position = d->pointer},
      .clicks = 2};
  app_input_take(d->app, &e);
  desk_frames(d, 1);
  e.event.kind = SPFX_EVENT_BUTTON_UP;
  app_input_take(d->app, &e);
  desk_frames(d, 3);
}

static void double_click_on(desk *d, const char *path) {
  spfx_rect r = rect(d, path);
  double_click(d, r.x + r.w / 2, r.y + r.h / 2);
}

static bool focused(desk *d, const char *path, spfx_rect *out) {
  spfx_ui_id id = spfx_ui_find(d->look->ui, d->look->screen, path);
  if (!spfx_ui_get_signal(d->look->ui, id).focused) return false;
  *out = spfx_ui_rect_of(d->look->ui, id);
  return true;
}

TEST(a_section_name_stays_in_view_and_never_covers_the_focus) {
  desk d;
  if (!desk_open_sized(&d, "band", LOOK_BENCH, 1280, 600)) return; // Too low for the whole table.
  desk_select(&d, "Fox");
  spfx_rect table = rect(&d, "body/Properties/table");
  CHECK(rect(&d, "table/Fox/band").y > table.y + 50); // Below the transform, for now.
  desk_move(&d, table.x + table.w / 2, table.y + 200);
  for (int i = 0; i < 40 && rect(&d, SPEED).y > table.y + 10; i++) {
    desk_wheel(&d, 0, -1);
    desk_frames(&d, 3);
  }
  desk_frames(&d, 20);
  spfx_rect band = rect(&d, "table/Fox/band");
  CHECK_NEAR(band.y, table.y, 0.5); // Its rows are in view, so it is.
  CHECK(rect(&d, SPEED).y < band.y + band.h);

  // Back from a field further down, the keyboard reaches the ones under the band, which scrolls clear of
  // them.
  static const char *const fields[] = {"table/Disabled/now/Disabled", SPEED,
                                       "table/Acceleration/now/Acceleration", "table/Braking/now/Braking"};
  spfx_ui_focus(d.look->ui, spfx_ui_find(d.look->ui, d.look->screen, "table/Gravity/now/Gravity"));
  desk_frames(&d, 10);
  int reached = 0;
  for (int step = 0; step < 8; step++) {
    desk_key(&d, SPFX_UI_MOD_SHIFT, SPFX_UI_KEY_TAB);
    desk_frames(&d, 20);
    for (size_t i = 0; i < LOOK_COUNT(fields); i++) {
      spfx_rect at;
      if (!focused(&d, fields[i], &at)) continue;
      band = rect(&d, "table/Fox/band");
      CHECK(at.y >= band.y + band.h - 0.5f);
      reached++;
    }
  }
  CHECK(reached >= 3);
  desk_close(&d);
}

TEST(the_scene_name_is_followed_by_what_is_going_on) {
  desk d;
  if (!desk_open(&d, "word", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  desk_select(&d, "Fox");
  CHECK(!desk_has(&d, "scene name/state"));
  CHECK(desk_shows(&d, "Value")); // Nothing beside it, so it is not called what is saved.
  spfx_rect play = rect(&d, "middle/Play");

  desk_type_number(&d, desk_jump(LOOK_BENCH), "3");
  desk_frames(&d, 4);
  CHECK(desk_shows(&d, "Unsaved"));

  desk_play(&d);
  desk_frames(&d, 4);
  CHECK(desk_shows(&d, "Playing a copy"));
  CHECK(desk_shows(&d, "Now"));
  CHECK(!desk_shows(&d, "Unsaved"));
  CHECK_NEAR(rect(&d, "middle/Stop").x, play.x, 0.5); // Nothing moves when play starts.
  desk_do(&d, LOOK_DO_PAUSE);
  desk_frames(&d, 10);
  CHECK(strchr(look_play_time(d.look), '.')); // With tenths while it stands.
  CHECK(desk_shows(&d, look_play_time(d.look)));
  desk_close(&d);
}

// While the game runs, a saved value stands only where it differs from what is there now.
TEST(a_saved_value_stands_only_beside_one_that_differs) {
  desk d;
  if (!desk_open(&d, "saved", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  desk_select(&d, "Fox");
  CHECK(desk_has(&d, "table/add part"));
  desk_play(&d);
  desk_run_and_jump(&d);
  desk_frames(&d, 4);
  CHECK(desk_has(&d, "table/Position/other/saved")); // The game has moved the fox.
  CHECK(!desk_has(&d, "table/Speed/other/saved"));
  CHECK(!desk_has(&d, "table/Position/other/keep")); // Nothing a person could keep.
  CHECK(!desk_has(&d, "head/keep all"));

  desk_type_number(&d, desk_jump(LOOK_BENCH), "3.4");
  desk_frames(&d, 4);
  CHECK(desk_has(&d, "table/Jump height/other/back"));
  CHECK(desk_shows(&d, "Discard")); // One value is not "all".
  CHECK(desk_shows(&d, "Keep"));
  spfx_rect back = rect(&d, "table/Jump height/other/back");
  desk_move(&d, back.x + back.w / 2, back.y + back.h / 2);
  desk_frames(&d, 90);
  CHECK(desk_shows(&d, "Go back to the saved value: 2.5 m")); // All of it, should it be cut.
  CHECK(desk_press(&d, "table/Jump height/other/back"));
  desk_frames(&d, 4);
  CHECK_NEAR(desk_number(&d, JUMP), 2.5, 1e-6);
  CHECK(!desk_has(&d, "table/Jump height/other/back"));
  CHECK(!desk_has(&d, "head/keep all"));

  desk_type_number(&d, desk_jump(LOOK_BENCH), "3.4");
  desk_type_number(&d, SPEED, "7");
  desk_frames(&d, 4);
  CHECK(desk_shows(&d, "Discard all"));
  CHECK(desk_shows(&d, "Keep 2"));
  desk_stop(&d);
  desk_frames(&d, 4);
  CHECK(desk_shows(&d, "Tried"));
  CHECK(!desk_has(&d, "table/Position/other/saved"));
  ses_select_none(d.ses); // The two buttons stay, also when the values are about another thing.
  redraw(&d);
  CHECK(desk_has(&d, "head/keep all"));
  CHECK(desk_has(&d, "head/Discard all"));
  desk_close(&d);
}

TEST(a_long_name_gives_way_and_an_empty_scene_offers_a_start) {
  static const char name[] = "A very long name for a fox that carries a lantern through the dusk, for ever";
  desk d;
  if (!desk_open(&d, "head", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  ses_select_none(d.ses);
  redraw(&d);
  CHECK(desk_shows(&d, "Choose something in the scene or in the outline to see its values."));
  CHECK(desk_shows(&d, "Start with Fox"));
  CHECK(!desk_has(&d, "Properties/columns"));

  desk_select(&d, "Fox");
  ses_select_item(d.ses, desk_item(&d, "Signpost"), SES_SELECT_ADD);
  redraw(&d);
  CHECK(desk_shows(&d, "2 things"));
  CHECK(desk_has(&d, "table/Position"));
  CHECK(!desk_has(&d, "table/Speed")); // Only the components both of them have.

  desk_select(&d, "Fox");
  CHECK(ses_rename(d.ses, desk_item(&d, "Fox"), name));
  redraw(&d);
  desk_play(&d);
  desk_type_number(&d, desk_jump(LOOK_BENCH), "3");
  desk_type_number(&d, SPEED, "7");
  desk_stop(&d);
  desk_frames(&d, 4);
  spfx_rect title = rect(&d, "head/title"), keep = rect(&d, "head/keep all");
  CHECK(title.w >= 64 - 0.5f);
  CHECK(title.x + title.w <= rect(&d, "head/Discard all").x);
  CHECK(keep.x + keep.w <= (float)d.width);

  desk_do(&d, LOOK_DO_ALL);
  desk_key(&d, 0, SPFX_UI_KEY_DELETE);
  desk_frames(&d, 10);
  CHECK_INT(desk_things(&d), 0);
  CHECK(desk_has(&d, "table/nothing/add first"));
  CHECK(!desk_has(&d, "table/nothing/things"));
  desk_close(&d);
}

TEST(the_strip_opens_to_a_height_a_person_can_drag) {
  desk d;
  if (!desk_open(&d, "height", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  CHECK_NEAR(rect(&d, "bench/Problems").h, 26, 0.5);
  CHECK(!desk_has(&d, "Height of the problems")); // Nothing to drag while it is closed.
  CHECK(desk_press(&d, "strip/latest"));
  desk_frames(&d, 4);
  CHECK_NEAR(rect(&d, "bench/Problems").h, 180, 0.5);
  spfx_rect edge = rect(&d, "Height of the problems");
  float x = edge.x + edge.w / 2;
  desk_drag(&d, x, edge.y, x, 40); // No further than half the window.
  desk_frames(&d, 4);
  CHECK_NEAR(rect(&d, "bench/Problems").h, 450, 0.5);
  edge = rect(&d, "Height of the problems");
  desk_drag(&d, x, edge.y, x, (float)d.height - 4);
  desk_frames(&d, 4);
  CHECK_NEAR(rect(&d, "bench/Problems").h, 100, 0.5);
  double_click_on(&d, "Height of the problems");
  CHECK_NEAR(rect(&d, "bench/Problems").h, 180, 0.5);
  desk_close(&d);
}

static float top_of(desk *d, const char *text) {
  char path[200];
  snprintf(path, sizeof(path), "strip/lines/%s", text);
  return rect(d, path).y;
}

TEST(the_strip_lists_problems_first_and_then_what_each_play_printed) {
  desk d;
  if (!desk_open(&d, "strip", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  CHECK(desk_press(&d, "strip/latest"));
  desk_frames(&d, 4);
  CHECK(desk_shows(&d, "1 problem"));
  CHECK(!desk_has(&d, "latest/clear")); // Nothing was printed, so there is nothing to clear,
  CHECK(!desk_has(&d, "lines/played")); // and nothing was played.

  desk_play(&d);
  print(&d, "from the first play");
  desk_stop(&d);
  desk_play(&d);
  for (int i = 0; i < 12; i++) print(&d, "again and again");
  print(&d, "the last line");
  desk_stop(&d);
  desk_frames(&d, 10);
  CHECK(desk_shows(&d, "1 problem, 3 printed lines")); // A line that came twelve times is one line.
  CHECK(desk_shows(&d, "× 12"));
  CHECK(rect(&d, "lines/hint").y < top_of(&d, "the last line")); // The problem, with what to do.
  CHECK(top_of(&d, "the last line") < top_of(&d, "again and again"));
  CHECK(top_of(&d, "again and again") < rect(&d, "lines/played").y);
  CHECK(rect(&d, "lines/played").y < top_of(&d, "from the first play"));

  CHECK(desk_press(&d, "latest/clear"));
  desk_frames(&d, 4);
  CHECK(desk_shows(&d, "1 problem"));
  CHECK(!desk_has(&d, "latest/clear"));
  CHECK(!desk_has(&d, "lines/played"));
  CHECK(d.look->strip_open); // The button is the head's, and leaves the list open.

  CHECK(desk_press(&d, "lines/place/go"));
  desk_frames(&d, 10);
  CHECK_STR(desk_chosen(&d), "Signpost");
  CHECK(desk_press(&d, "lines/ways/fix"));
  desk_frames(&d, 10);
  CHECK(desk_shows(&d, "No problems"));
  CHECK(desk_shows(&d, "What goes wrong, and what scripts print, is listed here."));
  desk_close(&d);
}

static void open_and_close(desk *d) {
  CHECK(desk_press(d, "strip/latest"));
  desk_frames(d, 4);
  CHECK(desk_press(d, "strip/latest"));
  desk_move(d, 700, 400);
  desk_frames(d, 20);
}

TEST(a_new_problem_waits_in_the_closed_strip_until_it_was_seen) {
  desk d;
  if (!desk_open(&d, "unseen", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  // With one problem, its sentence is red until it was looked at.
  spfx_rect what = rect(&d, "latest/what");
  CHECK(desk_changed_by(&d, what, open_and_close) > 0.01f);
  CHECK(desk_changed_by(&d, what, open_and_close) < 0.001f);
  CHECK(!desk_has(&d, "latest/rule"));
  say(&d, SPFX_ERROR, "script.broke", "The fox fell through the floor.", 12);
  redraw(&d);
  CHECK(!d.look->strip_open);
  CHECK(desk_shows(&d, "The fox fell through the floor."));
  CHECK(desk_shows(&d, "2 problems"));
  // How many, then a line, then the newest. The number is what is red until it was looked at.
  spfx_rect count = rect(&d, "latest/count"), rule = rect(&d, "latest/rule");
  what = rect(&d, "latest/what");
  CHECK_NEAR(rule.h, 12, 0.5);
  CHECK(count.x + count.w < rule.x && rule.x + rule.w <= what.x);
  CHECK(desk_changed_by(&d, count, open_and_close) > 0.01f);
  CHECK(desk_changed_by(&d, count, open_and_close) < 0.001f);

  CHECK(desk_press(&d, "strip/latest"));
  desk_frames(&d, 10);
  CHECK(desk_has(&d, "lines/place/where")); // There is no file to open, so the place is only said.
  CHECK(!desk_has(&d, "lines/place/go"));
  desk_close(&d);
}

// A list of a thousand lines builds what is in view, and stays where a person has it.
TEST(a_long_list_stays_at_the_top_unless_it_was_scrolled_away) {
  desk d;
  if (!desk_open(&d, "long", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  char text[40];
  for (int i = 0; i < 1000; i++) {
    snprintf(text, sizeof(text), "line %d", i);
    print(&d, text);
  }
  d.look->strip_open = true;
  redraw(&d);
  desk_frames(&d, 10);
  CHECK(desk_shows(&d, "line 999"));
  CHECK(!desk_shows(&d, "line 500"));
  CHECK(!desk_shows(&d, "line 0"));
  float first = top_of(&d, "line 999");

  print(&d, "one more");
  redraw(&d);
  CHECK_NEAR(top_of(&d, "one more"), first + 0, 44.5); // In view, above the one that was first.
  CHECK(top_of(&d, "one more") < top_of(&d, "line 999"));

  spfx_rect list = rect(&d, "strip/lines");
  desk_move(&d, list.x + 300, list.y + list.h / 2);
  for (int i = 0; i < 6; i++) desk_wheel(&d, 0, -1);
  desk_frames(&d, 30);
  CHECK(!desk_shows(&d, "one more"));
  spfx_ui_id id = spfx_ui_find(d.look->ui, d.look->screen, "strip/lines/what");
  spfx_rect before = spfx_ui_rect_of(d.look->ui, id);
  print(&d, "and another");
  redraw(&d);
  desk_frames(&d, 10);
  CHECK(!desk_shows(&d, "and another"));
  CHECK_NEAR(spfx_ui_rect_of(d.look->ui, id).y, before.y, 0.5);
  desk_close(&d);
}

static void widths(desk *d, float outline, float properties) {
  CHECK_NEAR(rect(d, "body/Outline").w, outline, 0.5);
  CHECK_NEAR(rect(d, "body/Properties").w, properties, 0.5);
}

TEST(the_columns_follow_the_window_until_a_person_drags_them) {
  desk d;
  if (!desk_open(&d, "wide", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  widths(&d, 232, 344);
  spfx_rect edge = rect(&d, "Width of the outline");
  desk_drag(&d, edge.x, 300, edge.x + 100, 300);
  desk_frames(&d, 4);
  widths(&d, 332, 344);
  if (!desk_open_again(&d)) return; // Also on the next day.
  widths(&d, 332, 344);
  double_click_on(&d, "Width of the outline");
  widths(&d, 232, 344);
  if (!desk_open_again(&d)) return;
  widths(&d, 232, 344);
  edge = rect(&d, "Width of the properties");
  desk_drag(&d, edge.x, 300, edge.x - 400, 300); // No wider than 520.
  desk_frames(&d, 4);
  widths(&d, 232, 520);
  double_click_on(&d, "Width of the properties");
  widths(&d, 232, 344);
  desk_close(&d);

  if (!desk_open_sized(&d, "middle", LOOK_BENCH, 1280, 720)) return;
  widths(&d, 200, 312);
  desk_close(&d);

  if (!desk_open_sized(&d, "slim", LOOK_BENCH, 900, 700)) return;
  widths(&d, 180, 280);
  desk_select(&d, "Fox");
  CHECK_NEAR(rect(&d, "table/Speed/label").w, 96 - 14, 0.5); // The labels get what they need there.
  CHECK_NEAR(rect(&d, "table/Speed/other").w, 68, 0.5);
  desk_play(&d);
  desk_type_number(&d, desk_jump(LOOK_BENCH), "3.4");
  desk_frames(&d, 4);
  // A short value and its check mark fit: a button that had to cut its words would be as wide as it may be.
  spfx_rect back = rect(&d, "table/Jump height/other/back"), keep = rect(&d, "table/Jump height/other/keep");
  CHECK(back.w < 68 - 18 - 10);
  CHECK(back.x + back.w <= keep.x);
  CHECK(keep.x + keep.w <= (float)d.width - 9);
  edge = rect(&d, "Width of the properties");
  desk_drag(&d, edge.x, 300, 20, 300); // The scene keeps 320.
  desk_frames(&d, 4);
  CHECK_NEAR(rect(&d, "body/Scene").w, 320, 0.5);
  CHECK_NEAR(rect(&d, "body/Outline").w, 180, 0.5);
  desk_close(&d);
}

// Nothing leaves the top bar while there is room. What would come too close to Play goes.
TEST(a_narrow_window_loses_the_step_and_then_the_word) {
  static const struct {
    int width;
    bool step, word;
  } sizes[] = {{900, true, true}, {640, false, true}, {440, false, false}};
  for (size_t i = 0; i < LOOK_COUNT(sizes); i++) {
    desk d;
    if (!desk_open_sized(&d, "bar", LOOK_BENCH, sizes[i].width, 560)) return;
    desk_play(&d);
    desk_frames(&d, 10);
    CHECK(desk_has(&d, "view/step") == sizes[i].step);
    CHECK(desk_has(&d, "scene name/state") == sizes[i].word);
    spfx_rect middle = rect(&d, "top/middle"), view = rect(&d, "top/view"), name = rect(&d, "top/scene name");
    CHECK_NEAR(middle.x + middle.w / 2, (float)sizes[i].width / 2, 1);
    if (sizes[i].width >= 640) {
      CHECK(view.x >= middle.x + middle.w + 16 - 1);
      CHECK(name.x + name.w <= middle.x - 16 + 1);
    }
    desk_close(&d);
  }
}

// The narrowest panel, with everything in its head that can be there at once.
TEST(the_name_keeps_its_room_whatever_stands_beside_it) {
  static const int widths[] = {900, 1280, 1440};
  for (size_t i = 0; i < LOOK_COUNT(widths); i++) {
    desk d;
    if (!desk_open_sized(&d, "head-full", LOOK_BENCH, widths[i], 700)) return;
    desk_select(&d, "Fox");
    CHECK(ses_rename(d.ses, desk_item(&d, "Fox"), "A very long name for a fox with a lantern"));
    redraw(&d);
    desk_play(&d);
    desk_type_number(&d, desk_jump(LOOK_BENCH), "3");
    desk_type_number(&d, SPEED, "7");
    desk_type_number(&d, "table/Gravity/now/Gravity", "20");
    desk_stop(&d);
    CHECK_INT(d.look->tried_count, 3);
    desk_do(&d, LOOK_DO_SWITCH);
    desk_frames(&d, 5);
    spfx_rect head = rect(&d, "Properties/head"), more = rect(&d, "Properties/head/more");
    spfx_rect name = rect(&d, "Properties/head/title/name");
    if (name.w < 64 - 0.5f)
      test_fail(__FILE__, __LINE__, "%d wide: the name has %.0f points", widths[i], (double)name.w);
    CHECK(name.x + name.w <= rect(&d, "Properties/head/Discard all").x);
    CHECK(more.x + more.w <= head.x + head.w);
    CHECK(desk_has(&d, "Properties/head/off")); // Said by a sign, for want of room for the word.
    CHECK(!desk_has(&d, "Properties/head/title/off"));
    if (!i) desk_picture(&d, "bench-head-900");
    CHECK(desk_press(&d, "Properties/head/Discard all"));
    desk_frames(&d, 5);
    CHECK(desk_has(&d, "Properties/head/title/off")); // There is room again.
    desk_close(&d);
  }
}

// The name of a file that is gone is what to look for, so it has the empty column too.
TEST(the_name_of_a_missing_file_runs_into_the_empty_column) {
  desk d;
  if (!desk_open(&d, "gone", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  desk_select(&d, "Fox");
  CHECK(desk_has(&d, "table/Image/other"));
  char file[1000];
  snprintf(file, sizeof(file), "%s/art/fox.png", d.root);
  CHECK(!remove(file));
  if (!desk_open_again(&d)) return;
  desk_select(&d, "Fox");
  CHECK(!desk_has(&d, "table/Image/other"));
  CHECK(rect(&d, "table/Image/now").w > rect(&d, "table/Color/now").w + 50);
  desk_close(&d);
}

TEST(a_line_of_the_strip_goes_and_fixes_by_the_keyboard) {
  desk d;
  if (!desk_open(&d, "keys", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  CHECK(desk_press(&d, "strip/latest"));
  desk_frames(&d, 4);
  CHECK_STR(desk_chosen(&d), "");
  spfx_ui_focus(d.look->ui, spfx_ui_find(d.look->ui, d.look->screen, "strip/lines"));
  desk_frames(&d, 4);
  desk_key(&d, 0, SPFX_UI_KEY_ENTER); // On the problem's first row.
  desk_frames(&d, 10);
  CHECK_STR(desk_chosen(&d), "Signpost");
  desk_key(&d, 0, SPFX_UI_KEY_DOWN); // Its second, with what to do.
  desk_frames(&d, 4);
  desk_key(&d, 0, SPFX_UI_KEY_ENTER);
  desk_frames(&d, 10);
  CHECK_INT(d.look->trouble_count, 0);

  // A problem about a thing that has been deleted chooses nothing and does nothing else.
  desk_do(&d, LOOK_DO_UNDO);
  desk_frames(&d, 10);
  CHECK_INT(d.look->trouble_count, 1);
  desk_select(&d, "Signpost");
  size_t things = desk_things(&d);
  CHECK(ses_delete_selection(d.ses));
  redraw(&d);
  CHECK_INT(desk_things(&d), things - 1);
  if (desk_has(&d, "lines/place/go")) CHECK(desk_press(&d, "lines/place/go"));
  desk_frames(&d, 10);
  CHECK_STR(desk_chosen(&d), "");
  CHECK_INT(desk_things(&d), things - 1);
  desk_close(&d);
}

// What was tried on a thing that has been deleted since can only be let go.
TEST(values_of_things_that_are_gone_can_only_be_discarded) {
  desk d;
  if (!desk_open(&d, "vanished", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  desk_select(&d, "Fox");
  desk_play(&d);
  desk_type_number(&d, desk_jump(LOOK_BENCH), "3.4");
  desk_stop(&d);
  desk_frames(&d, 4);
  CHECK(ses_delete_selection(d.ses));
  redraw(&d);
  CHECK_INT(d.look->tried_count, 1);
  CHECK(d.look->tried[0].cannot_keep != NULL);
  spfx_rect keep = rect(&d, "head/keep all");
  desk_move(&d, keep.x + keep.w / 2, keep.y + keep.h / 2);
  desk_frames(&d, 90);
  CHECK(desk_shows(&d, d.look->tried[0].cannot_keep)); // Why, in the session's words.
  CHECK(desk_press(&d, "head/keep all"));
  desk_frames(&d, 4);
  CHECK_INT(d.look->tried_count, 1); // It did nothing.
  CHECK(desk_press(&d, "head/Discard all"));
  desk_frames(&d, 4);
  CHECK_INT(d.look->tried_count, 0);
  CHECK(!desk_has(&d, "head/keep all"));
  desk_close(&d);
}
