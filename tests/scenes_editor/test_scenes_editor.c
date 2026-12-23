// The scene as a whole: choosing another one, what isn't saved, the steps things land on, and the line that
// says what a person couldn't know otherwise.
#include "editor/support.h"

#include <SDL3/SDL.h>

// ---- Scenes ----

static bool write_scene(desk *d, const char *path, const char *id, const char *thing) {
  char file[1000], text[400];
  snprintf(file, sizeof(file), "%s/scenes/%s", d->root, path);
  snprintf(text, sizeof(text),
           "spfx = \"scene 1\"\nid = \"%s\"\n\n[entity.1a2s3d4f5g6h] # %s\nname = \"%s\"\n", id, thing,
           thing);
  return SDL_SaveFile(file, text, strlen(text));
}

// The sample with two more scenes, one of them called like the first.
static bool open_three(desk *d, const char *name, look_way way) {
  if (!desk_open(d, name, way, LOOK_DARK, 1)) return false;
  char folder[1000];
  snprintf(folder, sizeof(folder), "%s/scenes/night", d->root);
  CHECK(SDL_CreateDirectory(folder));
  CHECK(write_scene(d, "cave.scene.toml", "5d0s5p8q3t1b", "Bat"));
  CHECK(write_scene(d, "night/dusk.scene.toml", "6d0s5p8q3t1b", "Owl"));
  return desk_open_again(d);
}

TEST(another_scene_opens_without_a_question) {
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!open_three(&d, "another", (look_way)way)) return;
    desk_select(&d, "Fox");
    desk_do(&d, LOOK_DO_DUPLICATE);
    size_t things = desk_things(&d);
    if (way == LOOK_PAGES) {
      // On a thing's page the scene's name leads to the page of the scene. There the name is the title, the
      // other scenes are links, and the shortcut opens the list.
      CHECK(desk_press(&d, "scenes"));
      desk_frames(&d, 15);
      CHECK_INT(ses_selection(d.ses, NULL, 0), 0);
      CHECK(!desk_has(&d, "all scenes"));
      CHECK(desk_has(&d, "others/cave"));
      desk_do(&d, LOOK_DO_SCENES);
    } else {
      CHECK(desk_press(&d, "scenes"));
    }
    desk_frames(&d, 5);
    CHECK(desk_has(&d, "all scenes/cave"));
    CHECK(desk_has(&d, "all scenes/now")); // The check mark at the open one.
    CHECK(desk_shows(&d, "scenes/night")); // Two are called dusk, so each says where it is.
    CHECK(desk_shows(&d, "scenes, not saved"));
    CHECK(desk_press(&d, "all scenes/cave"));
    desk_settle(&d);
    CHECK_STR(ses_scene_name(d.ses), "cave");
    CHECK_INT(desk_things(&d), 1);
    CHECK_STR(desk_row(&d, "Bat").name, "Bat");
    CHECK_INT(ses_selection(d.ses, NULL, 0), 0);
    CHECK(ses_unsaved(d.ses)); // Nothing was lost.

    if (way == LOOK_PAGES) desk_select(&d, "Bat"); // The shortcut needs no way over the scene's page.
    desk_do(&d, LOOK_DO_SCENES);
    CHECK(desk_press(&d, "all scenes/dusk"));
    desk_settle(&d);
    CHECK_INT(desk_things(&d), things);
    CHECK(desk_has(&d, way == LOOK_BENCH ? "state" : "unsaved"));
    desk_do(&d, LOOK_DO_SCENES);
    CHECK(desk_press(&d, "all scenes/save")); // Saving has its place below them.
    desk_frames(&d, 5);
    CHECK(!ses_unsaved(d.ses));
    CHECK(!desk_has(&d, "unsaved"));
    desk_do(&d, LOOK_DO_SCENES);
    CHECK(desk_press(&d, "all scenes/save"));
    CHECK(desk_has(&d, "all scenes")); // Nothing to save, so nothing happened.
    desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
    desk_close(&d);
  }
}

TEST(a_scene_that_went_missing_is_not_opened) {
  desk d;
  if (!open_three(&d, "missing", LOOK_BENCH)) return;
  desk_do(&d, LOOK_DO_SCENES);
  d.look->wanted_scene = (spfx_id){0x1234567};
  look_ask(d.look, LOOK_DO_OPEN_SCENE, 0);
  spfx_ui_invalidate(d.look->ui, d.look->screen);
  desk_frames(&d, 4);
  CHECK_STR(ses_scene_name(d.ses), "dusk");
  CHECK(desk_has(&d, "scene/notice"));
  desk_close(&d);
}

TEST(a_scene_goes_back_to_what_was_saved) {
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!open_three(&d, "back", (look_way)way)) return;
    desk_select(&d, "Fox");
    size_t things = desk_things(&d);
    double x = desk_number(&d, "transform.position");
    desk_do(&d, LOOK_DO_SCENES);
    CHECK(desk_press(&d, "all scenes/revert"));
    CHECK(desk_has(&d, "all scenes")); // Nothing to go back from.
    CHECK(ses_undo_label(d.ses) == NULL);
    desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);

    desk_key(&d, SPFX_UI_MOD_SHIFT, SPFX_UI_KEY_RIGHT);
    desk_do(&d, LOOK_DO_DUPLICATE);
    CHECK(desk_things(&d) > things);
    desk_do(&d, LOOK_DO_SCENES);
    desk_frames(&d, 12);
    desk_picture(&d, way == 0 ? "revert-canvas" : way == 1 ? "revert-bench" : "revert-pages");
    CHECK(desk_press(&d, "all scenes/revert"));
    desk_frames(&d, 5);
    CHECK(!desk_has(&d, "all scenes"));
    CHECK_INT(desk_things(&d), things);
    CHECK(!ses_unsaved(d.ses));
    CHECK(!desk_has(&d, "unsaved"));
    CHECK(desk_shows(&d, "dusk is as it was saved. Undo brings your changes back."));
    desk_do(&d, LOOK_DO_UNDO); // One step.
    CHECK(desk_things(&d) > things);
    CHECK(ses_unsaved(d.ses));
    desk_select(&d, "Fox");
    CHECK(desk_number(&d, "transform.position") > x);
    desk_close(&d);
  }
}

// ---- What is left from last time ----

TEST(changes_from_last_time_are_pointed_out_once) {
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!desk_open(&d, "left", (look_way)way, LOOK_DARK, 1)) return;
    CHECK(!desk_has(&d, "scene/notice")); // Everything is saved.
    desk_select(&d, "Fox");
    desk_do(&d, LOOK_DO_NUDGE);
    desk_key(&d, 0, SPFX_UI_KEY_RIGHT);
    CHECK(ses_unsaved(d.ses));
    if (!desk_open_again(&d)) return;
    CHECK(ses_unsaved(d.ses));
    CHECK(desk_shows(&d, "Your changes from last time are here. They aren't saved yet."));
    desk_do(&d, LOOK_DO_GRID); // Whoever begins to work at once still gets to read it.
    CHECK(desk_has(&d, "scene/notice"));
    desk_frames(&d, 520);
    CHECK(!desk_has(&d, "scene/notice"));
    look_set_way(d.look, (look_way)((way + 1) % LOOK_WAYS));
    desk_frames(&d, 5);
    CHECK(!desk_has(&d, "scene/notice"));
    desk_close(&d);
  }
}

// ---- Steps ----

TEST(the_size_of_a_step_is_seen_and_changed) {
  static const char *const bars[] = {"pill/after", "top", "controls"};
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    if (!desk_open(&d, "steps", (look_way)way, LOOK_DARK, 1)) return;
    char size[64], magnet[64];
    snprintf(size, sizeof(size), "%s/Size of a step", bars[way]);
    snprintf(magnet, sizeof(magnet), "%s/snap", bars[way]);
    CHECK(desk_has(&d, size) == (way != LOOK_CANVAS)); // They have the room, so nothing moves there.
    CHECK(desk_press(&d, magnet));
    desk_frames(&d, 4);
    CHECK_NEAR(ses_view_snap(d.ses), 1, 1e-6);
    desk_type_number(&d, size, "0.5");
    CHECK_NEAR(ses_view_snap(d.ses), 0.5, 1e-6);
    CHECK(desk_press(&d, magnet));
    desk_frames(&d, 4);
    CHECK_NEAR(ses_view_snap(d.ses), 0, 0);
    CHECK(desk_press(&d, magnet)); // It is as it was left.
    desk_frames(&d, 4);
    CHECK_NEAR(ses_view_snap(d.ses), 0.5, 1e-6);
    desk_close(&d);
  }
}

TEST(steps_show_while_something_is_moved_along_them) {
  desk d;
  if (!desk_open(&d, "shown", LOOK_BENCH, LOOK_DARK, 1)) return;
  desk_do(&d, LOOK_DO_SNAP);
  if (d.look->grid) desk_do(&d, LOOK_DO_GRID);
  desk_select(&d, "Fox");
  CHECK(!look_steps_show(d.look));
  spfx_vec2 fox = desk_place(&d, -6, 0.8f), to = desk_place(&d, -3.8f, 0.8f);
  desk_move(&d, fox.x, fox.y);
  desk_down(&d);
  desk_move(&d, (fox.x + to.x) / 2, fox.y);
  desk_move(&d, to.x, to.y);
  desk_frames(&d, 2);
  CHECK(look_steps_show(d.look));
  desk_picture(&d, "steps");
#ifdef __APPLE__
  spfx_key turn = SPFX_KEY_LEFT_SUPER;
#else
  spfx_key turn = SPFX_KEY_LEFT_CTRL;
#endif
  desk_hold(&d, turn, true); // It turns snapping round for as long as it is held.
  desk_move(&d, to.x + 1, to.y);
  CHECK(!look_steps_show(d.look));
  desk_hold(&d, turn, false);
  desk_move(&d, to.x, to.y);
  desk_up(&d);
  desk_frames(&d, 3);
  CHECK(!look_steps_show(d.look));
  CHECK_NEAR(desk_number(&d, "transform.position"), -4, 1e-4);
  desk_close(&d);
}

// ---- The axes ----

TEST(a_view_in_depth_shows_its_axes) {
  desk d;
  if (!desk_open(&d, "axes", LOOK_CANVAS, LOOK_DARK, 1)) return;
  spfx_vec3 way[3];
  CHECK(!ses_view_compass(d.ses, way));
  desk_do(&d, LOOK_DO_MODE);
  desk_frames(&d, 20);
  CHECK(ses_view_compass(d.ses, way));
  desk_picture(&d, "axes");
  desk_close(&d);
}

// While playing, the scene's name says what it said before, in the same place and as clearly. It opens
// nothing.
TEST(the_name_of_the_scene_stays_while_playing) {
  desk d;
  if (!desk_open(&d, "name", LOOK_BENCH, LOOK_DARK, 1)) return;
  spfx_rect before, after;
  CHECK(desk_find(&d, "scenes", &before));
  desk_play(&d);
  CHECK(desk_find(&d, "scenes", &after));
  CHECK_NEAR(after.x, before.x, 0.5);
  CHECK_NEAR(after.w, before.w, 0.5);
  desk_click(&d, after.x + after.w / 2, after.y + after.h / 2);
  desk_frames(&d, 10);
  CHECK(!desk_has(&d, "all scenes"));
  desk_picture(&d, "bench-name-playing");
  desk_close(&d);
}
