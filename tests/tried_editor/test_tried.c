// Values that were tried in a running game, in all three arrangements: what is said of them, and every way
// out.
#include "editor/support.h"

#include "session/internal.h"

#include <math.h>
#include <spfx/transform.h>
#include <spfx/world.h>
#include <stdio.h>
#include <string.h>

#define PLACE "transform.position"
#define REACH "script.coin.reach"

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

static spfx_color color_in(desk *d, const char *name, const char *key) {
  size_t count = ses_properties(d->ses, NULL, 0);
  spfx_property all[96];
  CHECK(count <= 96);
  ses_properties(d->ses, all, count);
  for (size_t i = 0; i < count; i++) {
    if (strcmp(all[i].key, key) != 0) continue;
    const spfx_color *c = spfx_property_get(ses_world(d->ses), desk_item(d, name).entity, &all[i]);
    if (c) return *c;
  }
  test_fail(__FILE__, __LINE__, "%s has no color", name);
  return (spfx_color){0};
}

static spfx_color color_of(desk *d, const char *name) {
  return color_in(d, name, "light.color");
}

static const char *const color_field[] = {"Color/value/Color/Color", "Color/now/Color/Color",
                                          "Color/Color/Color"};

static void typed_color(desk *d, look_way way) {
  const char *const *field = color_field;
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
  char before[80];
  snprintf(before, sizeof(before), "%s", ses_undo_label(d->ses) ? ses_undo_label(d->ses) : "");

  // What is no color, or no longer one, changes nothing, and the field says again what is true.
  CHECK(desk_press(d, field[way]));
  desk_key(d, SPFX_UI_MOD_PRIMARY, 'a');
  desk_type(d, "#ff0000");
  CHECK_NEAR(color_of(d, "Lantern").g, 0, 1e-6);
  desk_key(d, 0, SPFX_UI_KEY_BACKSPACE);
  desk_key(d, 0, SPFX_UI_KEY_ENTER);
  redraw(d);
  CHECK_NEAR(color_of(d, "Lantern").g, 0xce / 255.0, 1e-3);
  CHECK_NEAR(color_of(d, "Lantern").b, 0x8f / 255.0, 1e-3);
  CHECK(desk_shows(d, "#ffce8f"));
  CHECK_STR(ses_undo_label(d->ses) ? ses_undo_label(d->ses) : "", before);
}

TEST(a_typed_color_counts_like_a_typed_number) {
  everywhere("color", typed_color);
}

static void check_color(desk *d, const char *name, float r, float g, float b) {
  spfx_color c = color_in(d, name, "sprite.color");
  CHECK_NEAR(c.r, r, 1e-6);
  CHECK_NEAR(c.g, g, 1e-6);
  CHECK_NEAR(c.b, b, 1e-6);
}

static void type_color(desk *d, look_way way, const char *text) {
  CHECK(desk_press(d, color_field[way]));
  desk_key(d, SPFX_UI_MOD_PRIMARY, 'a');
  desk_type(d, text);
  desk_key(d, 0, SPFX_UI_KEY_ENTER);
  redraw(d);
}

// Only what is set in the scene is on every arrangement's screen.
static void give_color(desk *d, const char *name, spfx_color color) {
  desk_select(d, name);
  size_t count = ses_properties(d->ses, NULL, 0);
  spfx_property all[96];
  CHECK(count <= 96);
  ses_properties(d->ses, all, count);
  for (size_t i = 0; i < count; i++)
    if (!strcmp(all[i].key, "sprite.color")) CHECK(ses_property_set(d->ses, &all[i], &color, SES_EDIT_DONE));
}

// What the thing shown last has already is still new for the others.
static void typed_for_several(desk *d, look_way way) {
  give_color(d, "Signpost", (spfx_color){0, 1, 0, 1});
  give_color(d, "Old tree", (spfx_color){1, 1, 1, 1});
  choose(d, "Signpost", "Old tree");
  type_color(d, way, "#ff0000");
  check_color(d, "Signpost", 1, 0, 0);
  check_color(d, "Old tree", 1, 0, 0);
  CHECK(ses_undo(d->ses));
  redraw(d);
  check_color(d, "Signpost", 0, 1, 0);
  check_color(d, "Old tree", 1, 1, 1);
  type_color(d, way, "#ffffff");
  check_color(d, "Signpost", 1, 1, 1);

  desk_type_number(d, control(way, PLACE, "Position X"), "8.5"); // Where the tree is.
  desk_select(d, "Signpost");
  CHECK_NEAR(desk_number(d, PLACE), 8.5, 1e-6);
  desk_select(d, "Old tree");
  CHECK_NEAR(desk_number(d, PLACE), 8.5, 1e-6);
  // The numbers beside it are still their own.
  const spfx_vec3 *sign = &spfx_transform_get(ses_world(d->ses), desk_item(d, "Signpost").entity)->position;
  const spfx_vec3 *tree = &spfx_transform_get(ses_world(d->ses), desk_item(d, "Old tree").entity)->position;
  CHECK_NEAR(sign->y, 0.5, 1e-6);
  CHECK_NEAR(tree->y, 2, 1e-6);
}

TEST(what_is_typed_for_several_things_reaches_all_of_them) {
  everywhere("typed-several", typed_for_several);
}

static float *spark_x(desk *d, spfx_entity spark) {
  return &spfx_transform_edit(ses_world(d->ses), spark)->position.x;
}

static void choose_sparks(desk *d, const spfx_entity *sparks, int count) {
  for (int i = 0; i < count; i++)
    ses_select_item(d->ses, ses_item_of(d->ses, sparks[i]), i ? SES_SELECT_ADD : SES_SELECT_ONLY);
  redraw(d);
}

// Two of them have the same name and no lasting ID. Each has its own tried value all the same.
static void two_sparks(desk *d, look_way way) {
  const char *x = control(way, PLACE, "Position X");
  desk_play(d);
  desk_do(d, LOOK_DO_PAUSE);
  spfx_entity sparks[2];
  for (int i = 0; i < 2; i++) sparks[i] = spfx_spawn(ses_world(d->ses), &(spfx_spawn_desc){.name = "Spark"});
  redraw(d);
  choose_sparks(d, &sparks[0], 1);
  desk_type_number(d, x, "2");
  choose_sparks(d, &sparks[1], 1);
  spfx_rect row;
  CHECK(desk_find(d, PLACE, &row));
  desk_right_click(d, row.x + 24, row.y + 12);
  desk_frames(d, 4);
  CHECK(!desk_has(d, "Menu/Discard")); // Nothing was tried on this one.
  desk_key(d, 0, SPFX_UI_KEY_ESCAPE);
  desk_frames(d, 4);
  desk_type_number(d, x, "7");
  desk_choose_fox(d);
  desk_type_number(d, desk_jump(way), "3.4");
  CHECK_INT(d->look->tried_count, 3);

  choose_sparks(d, &sparks[1], 1);
  by_menu(d, PLACE, "Menu/Discard");
  CHECK_INT(d->look->tried_count, 2);
  CHECK_NEAR(*spark_x(d, sparks[0]), 2, 1e-6);
  CHECK_NEAR(*spark_x(d, sparks[1]), 0, 1e-6);
  desk_type_number(d, x, "7");
  choose_sparks(d, sparks, 2);
  by_menu(d, PLACE, "Menu/Discard");
  CHECK_INT(d->look->tried_count, 1);
  CHECK_NEAR(*spark_x(d, sparks[0]), 0, 1e-6);
  CHECK_NEAR(*spark_x(d, sparks[1]), 0, 1e-6);
  desk_choose_fox(d);
  CHECK_NEAR(desk_number(d, JUMP), 3.4, 1e-6); // What was tried on the fox has nothing to do with it.

  // One that a later game makes is another one.
  choose_sparks(d, &sparks[0], 1);
  desk_type_number(d, x, "2");
  desk_stop(d);
  desk_play(d);
  desk_do(d, LOOK_DO_PAUSE);
  spfx_entity later = spfx_spawn(ses_world(d->ses), &(spfx_spawn_desc){.name = "Spark"});
  redraw(d);
  choose_sparks(d, &later, 1);
  CHECK(desk_find(d, PLACE, &row));
  desk_right_click(d, row.x + 24, row.y + 12);
  desk_frames(d, 4);
  CHECK(!desk_has(d, "Menu/Discard"));
}

TEST(things_the_game_made_with_one_name_keep_their_tried_values_apart) {
  everywhere("sparks", two_sparks);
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
