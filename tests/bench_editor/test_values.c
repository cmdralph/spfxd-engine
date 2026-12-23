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

static void write_file(desk *d, const char *path, const char *text) {
  char file[1000];
  snprintf(file, sizeof(file), "%s/%s", d->root, path);
  CHECK(SDL_SaveFile(file, text, strlen(text)));
}

TEST(a_reference_that_the_game_changed_is_shown_by_name) {
  desk d;
  if (!desk_open(&d, "friend", LOOK_BENCH, LOOK_LIGHT, 1)) return;
  // Two fields of a script: one points at something else as soon as it runs, one at something for the first
  // time.
  write_file(&d, "scripts/lamp.luau",
             "-- spfx:id 3pm5q1nxw1rn\nlocal fields = spfx.fields({ friend = spfx.entity(), other = "
             "spfx.entity() })\nlocal Lamp = { fields = fields }\nfunction Lamp.tick(self, dt)\n"
             "    self.friend = self.entity\n    self.other = self.entity\nend\nreturn Lamp\n");
  char file[1000];
  snprintf(file, sizeof(file), "%s/scenes/dusk.scene.toml", d.root);
  char *scene = SDL_LoadFile(file, NULL), *sign = scene ? strstr(scene, "] # Signpost") : NULL;
  CHECK(sign != NULL);
  if (sign) {
    char id[16], more[400];
    snprintf(id, sizeof(id), "%.12s", sign - 12);
    size_t length = strlen(scene);
    snprintf(more, sizeof(more),
             "\n[entity.1aa5r7t9w3x0]\nname = \"Lamp\"\nscript.lamp.source = \"@3pm5q1nxw1rn "
             "scripts/lamp.luau\"\nscript.lamp.friend = \"#%s Signpost\"\n",
             id);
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
  CHECK(desk_shows(&d, "Signpost"));
  CHECK(desk_shows(&d, "nothing"));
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
