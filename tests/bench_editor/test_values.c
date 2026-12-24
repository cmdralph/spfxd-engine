// Tried values and what is saved beside them, also with several things chosen.
#include "helpers.h"

#include "session/internal.h"

#include <SDL3/SDL.h>
#include <math.h>

static const char *const discard[] = {"Layer/was/Discard", "table/Layer/other/back", "Layer/Discard"};
static const char *const keep[] = {"Layer/was/Keep", "table/Layer/other/keep", "Layer/Keep"};

static bool property(desk *d, const char *key, spfx_property *out) {
  size_t count = ses_properties(d->ses, NULL, 0);
  spfx_property *all = SDL_calloc(count + 1, sizeof(*all));
  ses_properties(d->ses, all, count);
  bool found = false;
  for (size_t i = 0; i < count && !found; i++)
    if ((found = !strcmp(all[i].key, key))) *out = all[i];
  SDL_free(all);
  if (!found) test_fail(__FILE__, __LINE__, "nothing chosen has %s", key);
  return found;
}

static void try_layer(desk *d, int32_t layer) {
  spfx_property p;
  if (property(d, "sprite.layer", &p)) CHECK(ses_property_set(d->ses, &p, &layer, SES_EDIT_DONE));
  redraw(d);
}

static int32_t layer_of(desk *d, const char *name) {
  spfx_entity entity = desk_item(d, name).entity;
  spfx_property p;
  if (!property(d, "sprite.layer", &p)) return -1;
  const int32_t *value = spfx_property_get(ses_world(d->ses), entity, &p);
  return value ? *value : -1;
}

static void choose_both(desk *d) {
  desk_select(d, "Grass 1");
  ses_select_item(d->ses, desk_item(d, "Grass 2"), SES_SELECT_ADD);
  redraw(d);
}

TEST(a_row_keeps_and_discards_for_everything_that_is_chosen) {
  for (look_way way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!desk_open(&d, "both", way, LOOK_LIGHT, 1)) return;
    choose_both(&d);
    desk_play(&d);
    try_layer(&d, 5);
    CHECK_INT(d.look->tried_count, 2);
    CHECK(desk_press(&d, discard[way]));
    desk_frames(&d, 4);
    CHECK_INT(d.look->tried_count, 0);
    CHECK_INT(layer_of(&d, "Grass 1"), 20);
    CHECK_INT(layer_of(&d, "Grass 2"), 20);

    try_layer(&d, 5);
    // The row speaks for both, so Canvas has no bar for the one that isn't shown.
    CHECK(!desk_has(&d, "changes"));
    CHECK(desk_press(&d, keep[way]));
    desk_frames(&d, 4);
    CHECK_INT(d.look->tried_count, 0);
    desk_stop(&d);
    redraw(&d);
    choose_both(&d);
    CHECK_INT(layer_of(&d, "Grass 1"), 5);
    CHECK_INT(layer_of(&d, "Grass 2"), 5);
    CHECK(ses_undo(d.ses)); // It was one step.
    redraw(&d);
    choose_both(&d);
    CHECK_INT(layer_of(&d, "Grass 1"), 20);
    CHECK_INT(layer_of(&d, "Grass 2"), 20);
    desk_close(&d);
  }
}

// The game has moved the fox before a person did, so what was there before the change isn't what is saved.
TEST(the_saved_column_goes_back_to_what_is_saved) {
  desk d;
  if (!desk_open(&d, "column", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  desk_select(&d, "Fox");
  double saved = desk_number(&d, "transform.position");
  desk_play(&d);
  desk_run_and_jump(&d);
  desk_do(&d, LOOK_DO_PAUSE);
  desk_frames(&d, 10);
  CHECK(desk_shows(&d, "-6, 0, 0 m"));
  CHECK(fabs(desk_number(&d, "transform.position") - saved) > 0.5);
  desk_type_number(&d, "table/Position/now/Position Y", "2");
  redraw(&d);
  CHECK_INT(d.look->tried_count, 1);
  spfx_rect back = rect(&d, "table/Position/other/back");
  desk_move(&d, back.x + back.w / 2, back.y + back.h / 2);
  desk_frames(&d, 90);
  CHECK(desk_shows(&d, "Go back to the saved value: -6, 0, 0 m"));
  CHECK(desk_press(&d, "table/Position/other/back"));
  redraw(&d);
  CHECK_INT(d.look->tried_count, 0);
  CHECK_NEAR(desk_number(&d, "transform.position"), saved, 1e-5);
  CHECK(!desk_has(&d, "table/Position/other/back"));
  CHECK(!desk_has(&d, "table/Position/other/saved")); // It is the same now.
  desk_close(&d);
}

static void try_numbers(desk *d, const char *key, spfx_vec3 value) {
  spfx_property p;
  if (!property(d, key, &p)) return;
  double one = (double)value.x;
  CHECK(ses_property_set(d->ses, &p, p.info->kind == SPFX_KIND_F64 ? (void *)&one : (void *)&value,
                         SES_EDIT_DONE));
}

// Whether the second cell of a row is written like this. A button that had to cut its words would be as wide
// as it may be, and never as wide as they are.
static bool written(desk *d, const char *row, const char *form) {
  char path[128];
  snprintf(path, sizeof(path), "table/%s/other/forms/%s", row, form);
  float width = rect(d, path).w;
  snprintf(path, sizeof(path), "table/%s/other/back", row);
  return fabsf(rect(d, path).w - width) < 0.1f;
}

// A place has its letters in every window, and its numbers stand above those of the rows below. While there
// is a second column it needs the room for that, and gives it back afterwards.
TEST(a_place_has_room_for_its_letters) {
  static const int sizes[][2] = {{900, 700}, {1280, 720}, {1440, 900}, {2560, 1440}};
  for (size_t i = 0; i < LOOK_COUNT(sizes); i++) {
    desk d;
    if (!desk_open_sized(&d, "letters", LOOK_BENCH, sizes[i][0], sizes[i][1])) return;
    desk_select(&d, "Fox");
    try_numbers(&d, "transform.position", (spfx_vec3){-4.5f, 1, 0});
    redraw(&d);
    spfx_rect x = rect(&d, "table/Position/Position X"), y = rect(&d, "table/Position/Position Y"),
              z = rect(&d, "table/Position/Position Z"), below = rect(&d, "table/Offset/Offset Y");
    CHECK(x.w > 55); // "X -4.5" takes 50.
    CHECK_NEAR(y.x, below.x, 1);
    CHECK(z.x + z.w <= (float)sizes[i][0] - 10); // The scroll bar is there.
    desk_play(&d);
    spfx_rect playing = rect(&d, "table/Position/Position Z"), other = rect(&d, "table/Position/other");
    CHECK(playing.x + playing.w <= other.x + 0.5f);
    desk_stop(&d);
    CHECK_NEAR(rect(&d, "table/Position/Position Z").x, z.x, 0.5);
    desk_close(&d);
  }
}

TEST(a_number_is_never_cut_in_its_middle) {
  desk d;
  if (!desk_open_sized(&d, "narrow", LOOK_BENCH, 900, 700)) return;
  desk_select(&d, "Fox");
  desk_play(&d);
  desk_do(&d, LOOK_DO_PAUSE);
  try_numbers(&d, "script.fox.jump_height", (spfx_vec3){3.4f, 0, 0});
  try_numbers(&d, "script.fox.gravity", (spfx_vec3){20, 0, 0});
  try_numbers(&d, "transform.rotation", (spfx_vec3){0, 0, 12.5f});
  try_numbers(&d, "transform.position", (spfx_vec3){-12.25f, 1.75f, 0});
  redraw(&d);
  CHECK(written(&d, "Jump height", "2.5 m")); // With its unit where there is room for it,
  CHECK(written(&d, "Gravity", "28"));        // and without it before the number loses anything.
  CHECK(written(&d, "Rotation", "0, 0, 0"));
  desk_stop(&d);
  redraw(&d);
  CHECK(written(&d, "Jump height", "3.4 m"));
  CHECK(written(&d, "Gravity", "20"));
  CHECK(written(&d, "Rotation", "Z 12.5")); // What was tried, and not the two that are as they were.
  // No room for both numbers: which ones they are. All of it is in what the button says.
  spfx_rect back = rect(&d, "table/Position/other/back");
  CHECK(back.w < 68 - 18 - 10);
  CHECK(back.w < rect(&d, "table/Position/other/forms/X -12.25, Y 1.75").w);
  desk_move(&d, back.x + back.w / 2, back.y + back.h / 2);
  desk_frames(&d, 90);
  CHECK(desk_shows(&d, "Forget the tried value: -12.25, 1.75, 0 m"));
  desk_picture(&d, "bench-narrow-values");
  desk_close(&d);

  if (!desk_open(&d, "wide", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  desk_select(&d, "Fox");
  desk_play(&d);
  try_numbers(&d, "transform.rotation", (spfx_vec3){0, 0, 12.5f});
  redraw(&d);
  CHECK(written(&d, "Rotation", "0, 0, 0"));
  desk_stop(&d);
  redraw(&d);
  CHECK(written(&d, "Rotation", "0, 0, 12.5"));
  desk_close(&d);
}

static void write_file(desk *d, const char *path, const char *text) {
  char file[1000];
  snprintf(file, sizeof(file), "%s/%s", d->root, path);
  CHECK(SDL_SaveFile(file, text, strlen(text)));
}

TEST(a_reference_that_the_game_changed_is_shown_by_name) {
  desk d;
  if (!desk_open(&d, "friend", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  // Three fields of a script: one points at something else as soon as it runs, one at something for the first
  // time, one at nothing any more.
  write_file(
      &d, "scripts/lamp.luau",
      "-- spfx:id 3pm5q1nxw1rn\nlocal fields = spfx.fields({ friend = spfx.entity(), other = "
      "spfx.entity(), lost = spfx.entity() })\nlocal Lamp = { fields = fields }\nfunction Lamp.tick(self, "
      "dt)\n"
      "    self.friend = self.entity\n    self.other = self.entity\n    self.lost = nil\nend\nreturn Lamp\n");
  char file[1000];
  snprintf(file, sizeof(file), "%s/scenes/dusk.scene.toml", d.root);
  char *scene = SDL_LoadFile(file, NULL), *sign = scene ? strstr(scene, "] # Signpost") : NULL;
  CHECK(sign != NULL);
  if (sign) {
    char id[16], more[400];
    snprintf(id, sizeof(id), "%.12s", sign - 12);
    size_t length = strlen(scene);
    snprintf(
        more, sizeof(more),
        "\n[entity.1aa5r7t9w3x0]\nname = \"Lamp\"\nscript.lamp.source = \"@3pm5q1nxw1rn "
        "scripts/lamp.luau\"\nscript.lamp.friend = \"#%s Signpost\"\nscript.lamp.lost = \"#%s Signpost\"\n",
        id, id);
    char *all = SDL_malloc(length + strlen(more) + 1);
    snprintf(all, length + strlen(more) + 1, "%s%s", scene, more);
    CHECK(SDL_SaveFile(file, all, strlen(all)));
    SDL_free(all);
  }
  SDL_free(scene);
  if (!desk_open_again(&d)) return;
  desk_select(&d, "Lamp");
  CHECK(desk_shows(&d, "Signpost"));
  desk_play(&d);
  desk_frames(&d, 10);
  CHECK(desk_has(&d, "table/Friend/other/saved"));
  CHECK(desk_has(&d, "table/Other/other/saved"));
  CHECK(desk_has(&d, "table/Lost/other/saved"));
  CHECK(desk_shows(&d, "Signpost"));
  CHECK(desk_shows(&d, "nothing"));
  // The scene still says Signpost when the game has removed it.
  desk_do(&d, LOOK_DO_PAUSE);
  spfx_despawn(ses_world(d.ses), desk_item(&d, "Signpost").entity);
  redraw(&d);
  CHECK(desk_shows(&d, "Signpost"));
  CHECK(desk_has(&d, "table/Friend/other/saved"));
  CHECK(desk_has(&d, "table/Lost/other/saved"));
  desk_close(&d);
}

// Choosing something else in any way takes the field away from under what is being typed.
TEST(a_typed_number_never_reaches_what_is_chosen_next) {
  desk d;
  if (!desk_open(&d, "next", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  desk_select(&d, "Fox");
  double fox = desk_number(&d, "transform.position");
  desk_select(&d, "Well");
  float table = rect(&d, "table/Position/now").y;
  CHECK(desk_press(&d, "table/Position/now/Position X"));
  desk_type(&d, "3");
  ses_select_item(d.ses, desk_item(&d, "Fox"), SES_SELECT_ONLY); // As "Next problem" does.
  redraw(&d);
  desk_type(&d, "4");
  desk_key(&d, 0, SPFX_UI_KEY_ENTER);
  redraw(&d);
  CHECK_NEAR(desk_number(&d, "transform.position"), fox, 1e-6);
  CHECK_NEAR(rect(&d, "table/Position/now").y, table, 0.5); // The table itself stayed where it was.
  desk_select(&d, "Well");
  CHECK_NEAR(desk_number(&d, "transform.position"), 3, 1e-6);
  desk_close(&d);
}
