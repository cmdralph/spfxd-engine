// What the editor shows of the things in a scene, in every arrangement: drawn, outlined, listed, and changed
// one by one or together.
#include "editor/support.h"

#include "session/internal.h"

#include <SDL3/SDL.h>

static void check_all_drawn(desk *d, const char *when) {
  static const struct {
    const char *name;
    float x;
    spfx_vec2 low, high;
  } all[] = {{"Well", -8, {-8.5f, 0.2f}, {-7.5f, 0.8f}},
             {"Fox", -6, {-6.2f, 0.4f}, {-5.8f, 0.6f}},
             {"Arch", 12, {10.3f, 1.2f}, {10.8f, 1.8f}},
             {"Bars", 12, {11.9f, 1.05f}, {12.1f, 1.25f}}};
  bool playing = ses_play_state(d->ses) == SES_PLAYING;
  for (size_t i = 0; i < LOOK_COUNT(all); i++) {
    if (playing) { // The game's camera follows the fox, and never as far as the well in a narrow view.
      if (i < 2) continue;
      spfx_world *world = ses_world(d->ses);
      spfx_transform_edit(world, ses_entity(d->ses, desk_item(d, "Fox")))->position.x = 9;
      desk_frames(d, 120);
    } else {
      ses_select_item(d->ses, desk_item(d, all[i].name), SES_SELECT_ONLY);
      desk_key(d, 0, 'f');
      desk_frames(d, 30);
      ses_select_none(d->ses);
      desk_frames(d, 20);
    }
    desk_check_drawn(d, when, all[i].name, all[i].low, all[i].high);
  }
}

// The scene shows sprites and models together, or it isn't the scene.
TEST(sprites_and_models_are_in_the_picture_at_any_time) {
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!desk_open_uncooked(&d, "both", (look_way)way)) return;
    desk_move(&d, d.look->scene.x + 4, d.look->scene.y + 4);
    desk_check_drawn(&d, "first", "Well", SPFX_VEC2(-8.5f, 0.2f), SPFX_VEC2(-7.5f, 0.8f));
    check_all_drawn(&d, "at rest");
    desk_key(&d, SPFX_UI_MOD_PRIMARY, 'r');
    desk_until(&d, SES_PLAYING);
    check_all_drawn(&d, "playing");
    char name[32];
    snprintf(name, sizeof(name), "arch-%d", way);
    desk_picture(&d, name);
    desk_key(&d, SPFX_UI_MOD_PRIMARY, 'r');
    desk_until(&d, SES_EDITING);
    check_all_drawn(&d, "after Stop");
    // What is made of the models is kept beside the project, and has to be found again there.
    if (!desk_open_again(&d)) return;
    CHECK_INT(d.look->trouble_count, 1);
    desk_move(&d, d.look->scene.x + 4, d.look->scene.y + 4);
    check_all_drawn(&d, "opened again");
    desk_close(&d);
  }
}

static spfx_entity sky; // For the callback below.

static void hide_sky(desk *d) {
  spfx_set_active(ses_world(d->ses), sky, false);
  desk_frames(d, 1);
}

// The game's camera shows sky up to its upper edge wherever it can go, and no gap below the ground.
TEST(the_sample_has_sky_everywhere) {
  desk d;
  if (!desk_open(&d, "sky", LOOK_CANVAS, LOOK_DARK, 1)) return;
  desk_key(&d, SPFX_UI_MOD_PRIMARY, 'r');
  desk_until(&d, SES_PLAYING);
  // Both ends, and as high as a jump from the high ledge goes.
  static const spfx_vec2 places[] = {{-11, 0}, {30, 0}, {3, 6.5f}};
  static const char *const names[] = {"sky-left", "sky-right", "sky-high"};
  for (int i = 0; i < 3; i++) {
    for (int frame = 0; frame < 120; frame++) { // Held there until the camera has come.
      spfx_transform *fox = spfx_transform_edit(ses_world(d.ses), ses_entity(d.ses, desk_item(&d, "Fox")));
      fox->position = SPFX_VEC3(places[i].x, places[i].y, 0);
      desk_frames(&d, 1);
    }
    desk_picture(&d, names[i]);
    sky = ses_entity(d.ses, desk_item(&d, "Sky"));
    float w = d.look->scene.w, h = d.look->scene.h;
    CHECK(desk_changed_by(&d, (spfx_rect){4, 4, w - 8, 60}, hide_sky) > 0.95f);
    spfx_set_active(ses_world(d.ses), sky, true);
    // The earth reaches the lower edge: without the sky nothing changes there.
    CHECK(desk_changed_by(&d, (spfx_rect){4, h - 40, 300, 30}, hide_sky) < 0.05f);
    spfx_set_active(ses_world(d.ses), sky, true);
  }
  desk_close(&d);
}

// An outline that ends where the view ends is left open there: the thing goes on.
TEST(an_outline_is_open_where_the_view_ends) {
  look_line line[SES_OUTLINE_POINTS];
  ses_outline_point p[4] = {{{0, 0}, false}, {{9, 0}, false}, {{9, 5}, false}, {{0, 5}, false}};
  CHECK_INT(look_outline_lines(p, 4, line), 1);
  CHECK_INT(line[0].count, 5); // Back to where it began.
  CHECK_NEAR(line[0].at[4].x, 0, 0);
  CHECK_NEAR(line[0].at[4].y, 0, 0);

  p[1].cut = true; // One line from the third point round to the second.
  CHECK_INT(look_outline_lines(p, 4, line), 1);
  CHECK_INT(line[0].count, 4);
  CHECK_NEAR(line[0].at[0].y, 5, 0);
  CHECK_NEAR(line[0].at[3].x, 9, 0);
  CHECK_NEAR(line[0].at[3].y, 0, 0);

  p[3].cut = true; // Two sides that don't touch.
  CHECK_INT(look_outline_lines(p, 4, line), 2);
  CHECK_INT(line[0].count, 2);
  CHECK_INT(line[1].count, 2);

  p[0].cut = p[2].cut = true; // It covers the whole view.
  CHECK_INT(look_outline_lines(p, 4, line), 0);
  CHECK_INT(look_outline_lines(p, 0, line), 0);
}

// In 3D, a model that is larger than the view, as the ground under a player is.
TEST(a_model_that_goes_on_outside_can_be_seen_to_be_chosen) {
  desk d;
  if (!desk_open(&d, "ground", LOOK_CANVAS, LOOK_DARK, 1)) return;
  desk_select(&d, "Well");
  desk_press(&d, "all");
  size_t count = ses_properties(d.ses, NULL, 0);
  spfx_property *all = look_grow(NULL, count, sizeof(*all));
  ses_properties(d.ses, all, count);
  const spfx_vec3 flat = {14, 0.1f, 30};
  for (size_t i = 0; i < count; i++)
    if (!strcmp(all[i].key, "transform.scale")) CHECK(ses_property_set(d.ses, &all[i], &flat, SES_EDIT_DONE));
  free(all);
  ses_view_set_mode(d.ses, SES_VIEW_3D);
  desk_frames(&d, 30);
  static const char *const names[] = {"ground-canvas", "ground-bench", "ground-pages"};
  for (int way = 0; way < LOOK_WAYS; way++) {
    look_set_way(d.look, (look_way)way);
    desk_frames(&d, 30);
    ses_outline_shape shapes[4]; // Also of what is under the pointer.
    size_t got = ses_view_shapes(d.ses, shapes, 4), chosen = 0;
    for (size_t i = 0; i < got && i < 4; i++) chosen += shapes[i].selected;
    CHECK_INT(chosen, 1);
    desk_picture(&d, names[way]);
  }
  desk_close(&d);
}

static spfx_id model_of(desk *d) {
  spfx_id out = {0};
  size_t count = ses_properties(d->ses, NULL, 0);
  spfx_property *all = look_grow(NULL, count, sizeof(*all));
  ses_properties(d->ses, all, count);
  for (size_t i = 0; i < count; i++)
    if (!strcmp(all[i].key, "mesh.mesh")) memcpy(&out, ses_property_get(d->ses, &all[i], NULL), sizeof(out));
  free(all);
  return out;
}

// Opens the list of models with the pointer and goes to another line of it with the keys.
static void choose_model(desk *d, uint32_t key, int times) {
  desk_press(d, "mesh.mesh/Shape");
  desk_frames(d, 20);
  for (int i = 0; i < times; i++) desk_key(d, 0, key);
  desk_key(d, 0, SPFX_UI_KEY_ENTER);
  desk_frames(d, 20);
}

TEST(a_model_is_chosen_by_its_name) {
  desk d;
  if (!desk_open(&d, "models", LOOK_CANVAS, LOOK_DARK, 1)) return;
  static const char *const names[] = {"model-canvas", "model-bench", "model-pages"};
  for (int way = 0; way < LOOK_WAYS; way++) {
    look_set_way(d.look, (look_way)way);
    desk_select(&d, "Well");
    desk_settle(&d);
    CHECK(desk_shows(&d, "well.glb"));
    const spfx_id well = model_of(&d);
    CHECK(well.value != 0);

    desk_press(&d, "mesh.mesh/Shape");
    desk_frames(&d, 20);
    CHECK(desk_shows(&d, "arch.glb") && desk_shows(&d, "gate.glb") && desk_shows(&d, "None"));
    desk_picture(&d, names[way]);
    // Escape closes the list and nothing else.
    desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
    CHECK(!desk_shows(&d, "arch.glb"));
    CHECK_INT(ses_selection(d.ses, NULL, 0), 1);
    CHECK(model_of(&d).value == well.value);
    CHECK(!ses_unsaved(d.ses));

    choose_model(&d, SPFX_UI_KEY_UP, 2); // None, arch, gate, well.
    CHECK(desk_shows(&d, "arch.glb") && !desk_shows(&d, "well.glb"));
    CHECK(model_of(&d).value != well.value && model_of(&d).value != 0);
    desk_key(&d, SPFX_UI_MOD_PRIMARY, 'z');
    CHECK(model_of(&d).value == well.value);
    choose_model(&d, SPFX_UI_KEY_UP, 3);
    CHECK(model_of(&d).value == 0);
    desk_key(&d, SPFX_UI_MOD_PRIMARY, 'z');
    CHECK(model_of(&d).value == well.value);
  }
  desk_close(&d);
}

static void delete_well(desk *d) {
  desk_select(d, "Well");
  desk_key(d, 0, SPFX_UI_KEY_DELETE);
  desk_settle(d);
}

TEST(a_model_whose_file_is_gone_is_marked) {
  desk d;
  if (!desk_open(&d, "gone", LOOK_CANVAS, LOOK_DARK, 1)) return;
  char file[1000];
  snprintf(file, sizeof(file), "%s/models/well.glb", d.root);
  CHECK(SDL_RemovePath(file));
  snprintf(file, sizeof(file), "%s/models/well.glb.meta.toml", d.root);
  CHECK(SDL_RemovePath(file));
  if (!desk_open_again(&d)) return;
  for (int light = 0; light < 2; light++) { // Its sign stands where the model was, in both themes.
    look_set_shade(d.look, light ? LOOK_LIGHT : LOOK_DARK);
    desk_settle(&d);
    spfx_vec2 at = desk_place(&d, -8, 0);
    CHECK(desk_changed_by(&d, (spfx_rect){at.x - 6, at.y - 6, 12, 12}, delete_well) > 0.9f);
    desk_key(&d, SPFX_UI_MOD_PRIMARY, 'z');
    ses_select_none(d.ses);
    desk_settle(&d);
    desk_picture(&d, light ? "gone-light" : "gone-dark");
  }
  static const char *const names[] = {"gone-canvas", "gone-bench", "gone-pages"};
  for (int way = 0; way < LOOK_WAYS; way++) {
    look_set_way(d.look, (look_way)way);
    desk_select(&d, "Well");
    desk_settle(&d);
    CHECK(desk_shows(&d, "Missing: well.glb"));
    desk_picture(&d, names[way]);
  }
  desk_close(&d);
}

// Several things show what they share, and one step changes all of them. Also with high contrast, as a person
// can choose it in their system while the editor runs.
TEST(several_things_are_changed_together) {
  desk d;
  if (!desk_open(&d, "several", LOOK_CANVAS, LOOK_LIGHT, 1)) return;
  static const char *const path[] = {"coin-canvas", "coin-bench", "coin-pages"};
  static const char *const coins[] = {"Ledge coin", "High coin", "Path coin"};
  for (int contrast = 0; contrast < 2; contrast++) {
    app_prefs_take(d.app, &(app_prefs){.high_contrast = contrast});
    for (int way = 0; way < LOOK_WAYS; way++) {
      look_set_way(d.look, (look_way)way);
      desk_select(&d, coins[0]);
      for (int i = 1; i < 3; i++) ses_select_item(d.ses, desk_item(&d, coins[i]), SES_SELECT_ADD);
      spfx_ui_invalidate(d.look->ui, d.look->screen);
      desk_settle(&d);
      CHECK(desk_shows(&d, "3 things"));
      CHECK(d.look->prefs.high_contrast == contrast);
      char name[40];
      snprintf(name, sizeof(name), "%s%s", path[way], contrast ? "-contrast" : "");
      desk_picture(&d, name);

      const spfx_vec3 large = {2, 2, 1};
      for (size_t i = 0; i < d.look->prop_count; i++)
        if (!strcmp(d.look->props[i].p.key, "transform.scale")) {
          CHECK(ses_property_set(d.ses, &d.look->props[i].p, &large, SES_EDIT_DONE));
          break;
        }
      spfx_vec3 scale[3] = {0};
      for (int i = 0; i < 3; i++) {
        desk_select(&d, coins[i]);
        for (size_t p = 0; p < d.look->prop_count; p++)
          if (!strcmp(d.look->props[p].p.key, "transform.scale"))
            memcpy(&scale[i], d.look->props[p].value, sizeof(scale[i]));
        CHECK_NEAR(scale[i].x, 2, 1e-6);
      }
      desk_key(&d, SPFX_UI_MOD_PRIMARY, 'z');
      CHECK(!ses_unsaved(d.ses)); // It was one step.
    }
  }
  desk_close(&d);
}

// What is chosen in the scene is in view in the list of things, wherever its row was before.
TEST(the_chosen_row_is_in_view) {
  desk d;
  if (!desk_open(&d, "in-view", LOOK_BENCH, LOOK_DARK, 1)) return;
  static const char *const names[] = {"Fox", "Camera", "Far coin", "Sky"};
  for (int way = LOOK_BENCH; way < LOOK_WAYS; way++) {
    look_set_way(d.look, (look_way)way);
    for (size_t i = 0; i < LOOK_COUNT(names); i++) {
      desk_select(&d, names[i]);
      char path[80];
      snprintf(path, sizeof(path), way == LOOK_BENCH ? "Outline/%s" : "index/%s", names[i]);
      spfx_rect row, list;
      bool there = desk_find(&d, path, &row) && desk_find(&d, way == LOOK_BENCH ? "Outline" : "index", &list);
      if (!there) test_fail(__FILE__, __LINE__, "%s has no row in view", names[i]);
      if (!there) continue;
      if (row.y < list.y - 1 || row.y + row.h > list.y + list.h + 1)
        test_fail(__FILE__, __LINE__, "%s is out of view: %.0f to %.0f", names[i], (double)row.y,
                  (double)(row.y + row.h));
    }
  }
  desk_picture(&d, "index-reveals");
  desk_close(&d);
}

// Whether the row is wholly in the list of Pages and clear of the fade at its end.
static void check_row_shown(desk *d, const char *name, const char *when) {
  char path[160];
  snprintf(path, sizeof(path), "index/%s", name);
  spfx_rect row = {0}, list = {0};
  bool there = desk_find(d, path, &row) && desk_find(d, "index", &list);
  float end = list.y + list.h - (desk_has(d, "index/goes on") ? 46 : 8);
  if (!there || row.y < list.y - 1 || row.y + row.h > end + 1)
    test_fail(__FILE__, __LINE__, "%s %s: %s at %.0f to %.0f in a list from %.0f to %.0f", name, when,
              there ? "stands" : "has no row,", (double)row.y, (double)(row.y + row.h), (double)list.y,
              (double)end);
}

// A coin that is picked up makes the list of Pages shorter, and Stop makes it longer again. Both move the
// rest to other rows.
TEST(the_chosen_row_stays_in_view_when_others_come_and_go) {
  desk d;
  if (!desk_open(&d, "in-view", LOOK_PAGES, LOOK_DARK, 1)) return;
  desk_choose_fox(&d);
  check_row_shown(&d, "Fox", "at first");
  desk_play(&d);
  desk_type_number(&d, desk_jump(LOOK_PAGES), "3.4");
  spfx_ui_focus(d.look->ui, (spfx_ui_id){0});
  size_t before = d.look->node_count;
  desk_run_and_jump(&d);
  CHECK(d.look->node_count < before);
  check_row_shown(&d, "Fox", "with a coin less");
  desk_stop(&d);
  desk_frames(&d, 12);
  check_row_shown(&d, "Fox", "after Stop");

  // Who looks at something else meanwhile keeps that in view. The ledge is far down with a coin less, too.
  desk_select(&d, "High ledge");
  check_row_shown(&d, "High ledge", "when chosen");
  spfx_rect list;
  CHECK(desk_find(&d, "index", &list));
  desk_play(&d);
  spfx_ui_focus(d.look->ui, (spfx_ui_id){0});
  desk_move(&d, list.x + 40, list.y + 40);
  desk_wheel(&d, 0, 20);
  desk_frames(&d, 12);
  check_row_shown(&d, "Camera", "after scrolling there");
  before = d.look->node_count;
  desk_run_and_jump(&d);
  CHECK(d.look->node_count < before);
  check_row_shown(&d, "Camera", "with a coin less");
  desk_close(&d);
}

// In Pages the list fades out at its lower edge. A chosen row there would look switched off.
TEST(the_chosen_row_is_clear_of_the_fade) {
  static const int sizes[][2] = {{1440, 900}, {900, 700}};
  for (size_t s = 0; s < LOOK_COUNT(sizes); s++) {
    desk d;
    if (!desk_open_sized(&d, "fade", LOOK_PAGES, sizes[s][0], sizes[s][1])) return;
    for (size_t i = 1; i < d.look->node_count; i++) {
      ses_item item = d.look->nodes[i].row.item;
      if (!strncmp(d.look->nodes[i].row.name, "Grass", 5)) continue; // On the page of the ground.
      ses_select_item(d.ses, item, SES_SELECT_ONLY);
      spfx_ui_invalidate(d.look->ui, d.look->screen);
      desk_frames(&d, 6);
      check_row_shown(&d, d.look->nodes[i].row.name, "when chosen");
    }
    desk_close(&d);
  }
}
