// Values that were tried in a running game, in all three arrangements: what is said of them, and every way
// out.
#include "editor/support.h"

#include "session/internal.h"

#include <math.h>
#include <spfx/world.h>
#include <stdio.h>
#include <string.h>

#define PLACE "transform.position"
#define REACH "script.coin.reach"
#define COLOR "light.color"

static void redraw(desk *d) {
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_frames(d, 4);
}

// The control of a value, wherever this arrangement has it.
static const char *control(look_way way, const char *key, const char *label) {
  static char path[96];
  static const char *const in[LOOK_WAYS] = {"/value", "/now", ""};
  snprintf(path, sizeof(path), "%s%s/%s", key, in[way], label);
  return path;
}

static void choose(desk *d, const char *first, const char *second) {
  desk_select(d, first);
  if (second) ses_select_item(d->ses, desk_item(d, second), SES_SELECT_ADD);
  redraw(d);
}

// Opens the menu of a value and takes this line of it.
static void by_menu(desk *d, const char *key, const char *line) {
  spfx_rect row;
  CHECK(desk_find(d, key, &row));
  desk_right_click(d, row.x + 24, row.y + 12); // On its name.
  desk_frames(d, 4);
  CHECK(desk_press(d, line));
  desk_frames(d, 4);
}

static void everywhere(const char *name, void (*what)(desk *d, look_way way)) {
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!desk_open(&d, name, (look_way)way, LOOK_DARK, 1)) return;
    what(&d, (look_way)way);
    desk_close(&d);
  }
}

// The game has moved the fox before a person did, so there are two places to go back to.
static void ways_back(desk *d, look_way way) {
  desk_choose_fox(d);
  double saved = desk_number(d, PLACE);
  desk_play(d);
  desk_run_and_jump(d);
  desk_do(d, LOOK_DO_PAUSE);
  double ran = desk_number(d, PLACE);
  CHECK(fabs(ran - saved) > 0.5);

  desk_type_number(d, control(way, PLACE, "Position X"), "2");
  CHECK_INT(d->look->tried_count, 1);
  by_menu(d, PLACE, "Menu/Discard");
  CHECK_INT(d->look->tried_count, 0);
  CHECK_NEAR(desk_number(d, PLACE), ran, 1e-4);

  desk_type_number(d, control(way, PLACE, "Position X"), "2");
  by_menu(d, PLACE, "Menu/Go back to the saved value");
  CHECK_INT(d->look->tried_count, 0);
  CHECK_NEAR(desk_number(d, PLACE), saved, 1e-4);

  // The game left the jump height alone. Then "Discard" goes there already.
  desk_type_number(d, desk_jump(way), "3.4");
  spfx_rect row;
  CHECK(desk_find(d, JUMP, &row));
  desk_right_click(d, row.x + 24, row.y + 12);
  desk_frames(d, 4);
  CHECK(desk_has(d, "Menu/Discard"));
  CHECK(!desk_has(d, "Menu/Go back to the saved value"));
  CHECK(desk_press(d, "Menu/Keep"));
  desk_frames(d, 4);
  CHECK_INT(d->look->tried_count, 0);
  desk_stop(d);
  CHECK_NEAR(desk_number(d, JUMP), 3.4, 1e-6);
  CHECK_NEAR(desk_number(d, PLACE), saved, 1e-6);
  CHECK_STR(ses_undo_label(d->ses), "Keep Jump height");
}

TEST(the_menu_of_a_tried_value_has_every_way_out) {
  everywhere("ways_back", ways_back);
}

// What the way back says when the pointer rests on it.
static bool back_says(desk *d, look_way way, const char *text) {
  static const char *const back[] = {REACH "/was/Discard", REACH "/other/back", REACH "/Discard"};
  spfx_rect r;
  if (!desk_find(d, back[way], &r)) return false;
  desk_move(d, r.x + r.w / 2, r.y + r.h / 2);
  desk_frames(d, 90);
  bool says = desk_shows(d, text);
  desk_move(d, 700, 20);
  desk_frames(d, 20);
  return says;
}

static void words_for_several(desk *d, look_way way) {
  const char *reach = control(way, REACH, "Reach");
  desk_select(d, "Path coin");
  desk_type_number(d, reach, "2");
  choose(d, "Path coin", "Far coin");
  desk_play(d);
  choose(d, "Path coin", "Far coin");
  desk_type_number(d, reach, "1.5");
  redraw(d);
  CHECK_INT(d->look->tried_count, 2);
  // They had 2 and 0.9, so no number would be true of both. The Workbench goes back to what is saved.
  const char *all = way == LOOK_BENCH ? "Go back to the saved values" : "Back to what each of them had";
  CHECK(back_says(d, way, all));
  if (way == LOOK_CANVAS) CHECK(desk_shows(d, "Was \xE2\x80\x94"));
  desk_picture(d, way == LOOK_CANVAS  ? "canvas-several"
                  : way == LOOK_BENCH ? "bench-several"
                                      : "pages-several");

  choose(d, "Path coin", NULL); // Alone it had one value.
  CHECK(!back_says(d, way, all));
  desk_type_number(d, reach, "3");
  desk_stop(d);
  choose(d, "Path coin", "Far coin");
  CHECK_INT(d->look->tried_count, 2);
  CHECK(back_says(d, way, "Forget the tried values"));
  if (way == LOOK_CANVAS) CHECK(desk_shows(d, "Tried \xE2\x80\x94"));
  by_menu(d, REACH, "Menu/Discard");
  CHECK_INT(d->look->tried_count, 0);
}

TEST(what_is_not_the_same_for_every_chosen_thing_is_not_said_as_if_it_were) {
  everywhere("several", words_for_several);
}

static spfx_color color_of(desk *d, const char *name) {
  size_t count = ses_properties(d->ses, NULL, 0);
  spfx_property all[96];
  CHECK(count <= 96);
  ses_properties(d->ses, all, count);
  for (size_t i = 0; i < count; i++) {
    if (strcmp(all[i].key, COLOR) != 0) continue;
    const spfx_color *c = spfx_property_get(ses_world(d->ses), desk_item(d, name).entity, &all[i]);
    if (c) return *c;
  }
  test_fail(__FILE__, __LINE__, "%s has no color", name);
  return (spfx_color){0};
}

static void typed_color(desk *d, look_way way) {
  static const char *const field[] = {"Color/value/Color/Color", "Color/now/Color/Color",
                                      "Color/Color/Color"};
  desk_select(d, "Lantern");
  if (way == LOOK_CANVAS) CHECK(desk_press(d, "card/Light")); // Folded.
  desk_frames(d, 20);
  CHECK(desk_press(d, field[way]));
  desk_key(d, SPFX_UI_MOD_PRIMARY, 'a');
  desk_type(d, "#ff0000");
  CHECK_NEAR(color_of(d, "Lantern").g, 0, 1e-6); // At once, as a number does.
  desk_choose_fox(d);                            // A click in the scene, and no Enter.
  desk_select(d, "Lantern");
  CHECK_NEAR(color_of(d, "Lantern").r, 1, 1e-6);
  CHECK_NEAR(color_of(d, "Lantern").g, 0, 1e-6);
  CHECK(ses_undo(d->ses)); // All of it is one step.
  redraw(d);
  CHECK_NEAR(color_of(d, "Lantern").g, 0xce / 255.0, 1e-3);

  // What is no color changes nothing, and the field says again what is true.
  CHECK(desk_press(d, field[way]));
  desk_key(d, 0, SPFX_UI_KEY_END);
  desk_key(d, 0, SPFX_UI_KEY_BACKSPACE);
  desk_key(d, 0, SPFX_UI_KEY_ENTER);
  redraw(d);
  CHECK_NEAR(color_of(d, "Lantern").g, 0xce / 255.0, 1e-3);
  CHECK_NEAR(color_of(d, "Lantern").b, 0x8f / 255.0, 1e-3);
  CHECK(desk_shows(d, "#ffce8f"));
}

TEST(a_typed_color_counts_like_a_typed_number) {
  everywhere("color", typed_color);
}

// Made by the running game, so it has no lasting ID to know it by.
static void spawned(desk *d, look_way way) {
  desk_play(d);
  desk_do(d, LOOK_DO_PAUSE);
  spfx_entity spark = spfx_spawn(ses_world(d->ses), &(spfx_spawn_desc){.name = "Spark"});
  spfx_diag_sink sink = ses_diag(d->ses);
  sink.fn(sink.user, &(spfx_diag){.severity = SPFX_ERROR,
                                  .code = "script.broke",
                                  .message = "The spark went out.",
                                  .entity = spark});
  redraw(d);
  desk_select(d, "Spark");
  CHECK_STR(desk_chosen(d), "Spark");
  if (way == LOOK_CANVAS) CHECK(desk_has(d, "card/trouble"));
  if (way == LOOK_PAGES) CHECK(desk_shows(d, "The spark went out."));
  desk_select(d, "Fox");
  if (way == LOOK_CANVAS) CHECK(!desk_has(d, "card/trouble"));
}

TEST(a_problem_of_a_thing_that_the_game_made_is_said_with_it) {
  everywhere("spawned", spawned);
}
