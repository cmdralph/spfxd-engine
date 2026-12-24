// Drawing without a visible window, on every graphics API of this machine.
#include "app/app.h"
#include "app/overlay.h"
#include "support.h"

#include <SDL3/SDL.h>
#include <spfx/camera.h>
#include <stdlib.h>

typedef struct picture {
  int calls, width, height;
  uint8_t *rgba;
} picture;

static void keep(void *user, const uint8_t *rgba, int width, int height) {
  picture *pic = user;
  pic->calls++;
  pic->width = width;
  pic->height = height;
  if (!rgba) return;
  size_t size = (size_t)width * (size_t)height * 4;
  pic->rgba = malloc(size);
  memcpy(pic->rgba, rgba, size);
}

static picture take(play *p) {
  picture pic = {0};
  spfx_app_capture(p->app, keep, &pic);
  for (Uint64 end = SDL_GetTicks() + 10000; !pic.calls && SDL_GetTicks() < end;) spfx_app_update(p->app, 0);
  CHECK_INT(pic.calls, 1);
  if (!pic.rgba) test_fail(__FILE__, __LINE__, "The capture came without a picture.");
  return pic;
}

static bool close_to(const picture *pic, int x, int y, int r, int g, int b, int tolerance) {
  if (!pic->rgba) return false;
  const uint8_t *c = pic->rgba + ((size_t)y * (size_t)pic->width + (size_t)x) * 4;
  return abs(c[0] - r) <= tolerance && abs(c[1] - g) <= tolerance && abs(c[2] - b) <= tolerance;
}

TEST(a_hidden_app_draws_its_scene) {
  for (graphics_test g = {0}; graphics_next(&g);) {
    play p;
    if (!play_open_hidden(&p, &g)) continue;
    // Not quietly another one: their pictures are the same.
    static const spfx_shader_target targets[] = {
        [SPFX_GRAPHICS_METAL] = SPFX_SHADER_TARGET_MSL,
        [SPFX_GRAPHICS_VULKAN] = SPFX_SHADER_TARGET_SPIRV,
        [SPFX_GRAPHICS_OPENGL] = SPFX_SHADER_TARGET_GLSL410,
        [SPFX_GRAPHICS_OPENGL_ES] = SPFX_SHADER_TARGET_ESSL300,
    };
    CHECK_INT(gfx_get_caps(p.app->gfx)->shader_target, targets[g.graphics]);
    CHECK_INT(spfx_app_graphics(p.app), g.graphics);
    spfx_window_info info = spfx_get_window(p.app);
    CHECK_INT(info.pixel_width, 320);
    CHECK_INT(info.pixel_height, 200);
    CHECK(!info.focused);
    spfx_app_update(p.app, 1.0 / 60);
    picture pic = take(&p);
    CHECK_INT(pic.width, 320);
    CHECK_INT(pic.height, 200);
    CHECK(close_to(&pic, 2, 2, 26, 31, 41, 2));      // The background.
    CHECK(close_to(&pic, 60, 75, 230, 80, 70, 3));   // The sprite's top left quarter.
    CHECK(!close_to(&pic, 285, 95, 26, 31, 41, 12)); // The mesh.
    CHECK(spfx_render_get_stats(p.app).draws > 0);
    free(pic.rgba);
    play_close(&p);
  }
}

static void build_bar(spfx_ui *ui, void *user) {
  const float *width = user;
  spfx_ui_leaf(ui, &(spfx_ui_box){.id = "bar",
                                  .style = SPFX_UI_STYLE_PANEL,
                                  .width = SPFX_UI_PT(*width),
                                  .height = SPFX_UI_PT(60)});
}

static bool same_at(const picture *a, const picture *b, int x, int y) {
  if (!a->rgba || !b->rgba) return false;
  const uint8_t *c = b->rgba + ((size_t)y * (size_t)b->width + (size_t)x) * 4;
  return close_to(a, x, y, c[0], c[1], c[2], 0);
}

TEST(an_overlay_is_drawn_over_the_games_ui) {
  for (graphics_test g = {0}; graphics_next(&g);) {
    play p;
    if (!play_open_hidden(&p, &g)) continue;
    float wide = 300, narrow = 100;
    spfx_app_ui_screen(p.app, &(spfx_ui_surface_desc){.on_demand = true, .build = build_bar, .user = &wide});
    for (int i = 0; i < 4; i++) spfx_app_update(p.app, 0.2);
    spfx_set_paused(p.app, true);
    picture before = take(&p);
    app_ui_overlay(p.app, build_bar, &narrow, &(spfx_ui_prefs){.dark = true});
    for (int i = 0; i < 4; i++) spfx_app_update(p.app, 0.2);
    picture after = take(&p);
    CHECK(!same_at(&before, &after, 20, 30));         // The tool's bar.
    CHECK(same_at(&before, &after, 200, 30));         // The game's beside it, as bright as it was.
    CHECK(!close_to(&after, 200, 30, 26, 31, 41, 2)); // And there at all.
    CHECK(close_to(&after, 2, 198, 26, 31, 41, 2));   // The scene below both.
    free(before.rgba);
    free(after.rgba);
    play_close(&p);
  }
}

TEST(captures_come_back_once_even_when_the_app_ends) {
  for (graphics_test g = {0}; graphics_next(&g);) {
    play p;
    if (!play_open_hidden(&p, &g)) continue;
    picture a = {0}, b = {0}, late = {0};
    spfx_app_capture(p.app, keep, &a);
    spfx_app_capture(p.app, keep, &b);
    for (Uint64 end = SDL_GetTicks() + 10000; !(a.calls && b.calls) && SDL_GetTicks() < end;)
      spfx_app_update(p.app, 0);
    CHECK_INT(a.calls, 1);
    CHECK_INT(b.calls, 1);
    CHECK(a.rgba && b.rgba && !memcmp(a.rgba, b.rgba, 320 * 200 * 4));
    spfx_app_capture(p.app, keep, &late);
    play_close(&p);
    CHECK_INT(late.calls, 1);
    CHECK(!late.rgba);
    free(a.rgba);
    free(b.rgba);
  }
}

TEST(a_headless_capture_has_no_picture) {
  play p;
  play_open(&p);
  picture pic = {0};
  spfx_app_capture(p.app, keep, &pic);
  CHECK_INT(pic.calls, 0); // During a later update, not at once.
  spfx_app_update(p.app, 0);
  CHECK_INT(pic.calls, 1);
  CHECK(!pic.rgba);
  play_close(&p);
}

static spfx_entity other_camera;

static void two_views(play *p) {
  spfx_render_view(p->app, &(spfx_view_desc){.rect = {0, 0, 160, 200}});
  spfx_render_view(p->app, &(spfx_view_desc){.camera = other_camera, .rect = {160, 0, 160, 200}});
}

TEST(views_share_the_window) {
  for (graphics_test g = {0}; graphics_next(&g);) {
    play p;
    if (!play_open_hidden(&p, &g)) continue;
    spfx_world *w = spfx_app_world(p.app);
    other_camera = spfx_spawn(w, &(spfx_spawn_desc){.name = "Other", .position = {500, 0, 10}});
    spfx_camera_add(w, other_camera,
                    &(spfx_camera){.projection = SPFX_PROJECTION_ORTHOGRAPHIC,
                                   .height = 4,
                                   .near_plane = 0.1f,
                                   .far_plane = 100,
                                   .priority = -1,
                                   .background = {1, 0, 0, 1}});
    p.hooks.frame = two_views;
    picture pic = take(&p);
    CHECK(close_to(&pic, 2, 2, 26, 31, 41, 2));
    CHECK(close_to(&pic, 162, 100, 255, 0, 0, 2));
    CHECK(close_to(&pic, 317, 197, 255, 0, 0, 2));
    free(pic.rgba);
    play_close(&p);
  }
}

static void view_with_grid(play *p) {
  spfx_render_view(p->app, &(spfx_view_desc){.grid = {1, 1, 1, 1}});
}

TEST(a_view_can_show_a_grid) {
  for (graphics_test g = {0}; graphics_next(&g);) {
    play p;
    if (!play_open_hidden(&p, &g)) continue;
    picture without = take(&p);
    p.hooks.frame = view_with_grid;
    picture with = take(&p);
    int changed = 0;
    if (with.rgba && without.rgba)
      for (int i = 0; i < 320 * 200; i++) changed += memcmp(with.rgba + i * 4, without.rgba + i * 4, 4) != 0;
    CHECK(changed > 200 && changed < 320 * 200 / 4);
    free(with.rgba);
    free(without.rgba);
    play_close(&p);
  }
}

TEST(a_scene_without_a_camera_is_mentioned_once) {
  for (graphics_test g = {0}; graphics_next(&g);) {
    play p;
    if (!play_open_hidden(&p, &g)) continue;
    spfx_load_scene(p.app, "scenes/second.scene");
    for (int i = 0; i < 6; i++) spfx_app_update(p.app, 0.02);
    play_expect(&p, "app.no-camera");
    play_close(&p);
  }
}

TEST(a_camera_that_is_switched_off_is_not_called_missing) {
  for (graphics_test g = {0}; graphics_next(&g);) {
    play p;
    if (!play_open_hidden(&p, &g)) continue;
    spfx_world *world = spfx_app_world(p.app);
    CHECK(spfx_count(world, SPFX_TYPE_CAMERA) > 0);
    spfx_camera_row row = {0};
    while (spfx_camera_next(world, &row)) spfx_set_active(world, row.entity, false);
    for (int i = 0; i < 6; i++) spfx_app_update(p.app, 0.02);
    CHECK_STR(p.reports.message, "Nothing can be seen, because the scene's camera is switched off.");
    play_expect(&p, "app.no-camera");
    play_close(&p);
  }
}

TEST(hidden_apps_come_and_go) {
  for (graphics_test g = {0}; graphics_next(&g);)
    for (int i = 0; i < 5; i++) {
      play p;
      if (!play_open_hidden(&p, &g)) break;
      spfx_app_update(p.app, 0.02);
      play_close(&p);
    }
}

TEST(graphics_that_do_not_exist_here_are_refused) {
  play p;
  spfx_app_desc desc = play_prepare(&p);
  desc.headless = false;
  desc.hidden = true;
#ifdef __APPLE__
  desc.graphics = SPFX_GRAPHICS_VULKAN;
#else
  desc.graphics = SPFX_GRAPHICS_METAL;
#endif
  CHECK(!spfx_app_create(&desc));
  play_expect(&p, "app.wrong-graphics");
  play_close(&p);
}

// ---- The command line ----

static int run_with(play *p, int count, const char *const *options) {
  spfx_app_desc desc = play_prepare(p);
  desc.headless = false;
  char *argv[8] = {(char *)(uintptr_t)"game"};
  for (int i = 0; i < count; i++) argv[i + 1] = (char *)(uintptr_t)options[i];
  int code = spfx_run(count + 1, argv, &desc);
  p->app = NULL; // spfx_run destroyed it.
  return code;
}

TEST(capture_on_the_command_line_saves_a_picture) {
  static const char *const names[] = {"auto", "metal", "vulkan", "opengl", "opengles"};
  const char *folder = getenv("SPFX_TEST_OUTPUT");
  for (graphics_test g = {0}; graphics_next(&g);) {
    char file[1024], graphics[64], capture[1100];
    snprintf(file, sizeof(file), "%s/app-sample-%s.bmp", folder && folder[0] ? folder : ".", g.name);
    snprintf(graphics, sizeof(graphics), "--graphics=%s", names[g.graphics]);
    snprintf(capture, sizeof(capture), "--capture=%s", file);
    SDL_RemovePath(file);
    play p;
    CHECK_INT(
        run_with(&p, 4, (const char *[]){graphics, "--scene=scenes/sample.scene", capture, "--ticks=30"}), 0);
    CHECK_INT(p.ticks, 30);
    size_t size = 0;
    void *bytes = SDL_LoadFile(file, &size);
    CHECK(bytes && size > 320 * 200 * 3 && !memcmp(bytes, "BM", 2));
    SDL_free(bytes);
    play_close(&p);
  }
}

static uint64_t drawn_unseen; // Before the last tick, while nobody was to see it.

static void note_drawn(play *p) {
  drawn_unseen = p->app->pictures;
}

// A scene that is read for the first 40 times it is asked for.
typedef struct slow {
  const spfx_asset_source *behind;
  int asked;
} slow;

static spfx_load_state slow_get(void *user, spfx_id asset, const void **blob, size_t *size) {
  slow *s = user;
  if (asset.value == SAMPLE_SCENE && s->asked++ < 40) return SPFX_LOAD_PENDING;
  return s->behind->get(s->behind->user, asset, blob, size);
}

static spfx_id slow_find(void *user, const char *path) {
  const slow *s = user;
  return s->behind->find(s->behind->user, path);
}

static bool slow_changed(void *user, spfx_id *asset) {
  const slow *s = user;
  return s->behind->changed(s->behind->user, asset);
}

TEST(capture_draws_nothing_that_nobody_sees) {
  graphics_test g = {0};
  if (!graphics_next(&g)) return;
  char file[1024], capture[1100];
  const char *folder = getenv("SPFX_TEST_OUTPUT");
  snprintf(file, sizeof(file), "%s/app-unseen.bmp", folder && folder[0] ? folder : ".");
  snprintf(capture, sizeof(capture), "--capture=%s", file);
  play p;
  spfx_app_desc desc = play_prepare(&p);
  desc.headless = false;
  slow scene = {.behind = desc.assets};
  spfx_asset_source source = {&scene, slow_get, slow_find, slow_changed};
  desc.assets = &source;
  p.hooks.tick = note_drawn;
  char *argv[] = {(char *)(uintptr_t)"game", (char *)(uintptr_t)"--scene=scenes/sample.scene", capture,
                  (char *)(uintptr_t)"--ticks=30"};
  CHECK_INT(spfx_run(4, argv, &desc), 0);
  p.app = NULL;
  CHECK_INT(p.ticks, 30);
  CHECK(p.frames >= 30); // The program itself notices nothing.
  CHECK(scene.asked > 40);
  CHECK_INT(drawn_unseen, 0); // Nor while the scene was loading.
  play_close(&p);
}

TEST(what_draws_on_demand_rests_during_a_capture_too) {
  graphics_test g = {0};
  if (!graphics_next(&g)) return;
  char file[1024], capture[1100];
  const char *folder = getenv("SPFX_TEST_OUTPUT");
  snprintf(file, sizeof(file), "%s/app-resting.bmp", folder && folder[0] ? folder : ".");
  snprintf(capture, sizeof(capture), "--capture=%s", file);
  int frames[2];
  for (int i = 0; i < 2; i++) {
    play p;
    spfx_app_desc desc = play_prepare(&p);
    desc.headless = false;
    desc.on_demand = true;
    desc.tick = NULL;
    char *argv[] = {(char *)(uintptr_t)"game", (char *)(uintptr_t)"--scene=", capture,
                    (char *)(uintptr_t)(i ? "--ticks=200" : "--ticks=1")};
    CHECK_INT(spfx_run(4, argv, &desc), 0);
    p.app = NULL;
    frames[i] = p.frames;
    play_close(&p);
  }
  CHECK_INT(frames[1], frames[0]);
}

TEST(no_picture_is_saved_of_a_scene_that_could_not_be_loaded) {
  graphics_test g = {0};
  if (!graphics_next(&g)) return;
  const char *folder = getenv("SPFX_TEST_OUTPUT");
  char file[1024], capture[1100];
  snprintf(file, sizeof(file), "%s/app-nothing.bmp", folder && folder[0] ? folder : ".");
  snprintf(capture, sizeof(capture), "--capture=%s", file);
  // `said`: NULL where the source has said why, as sources do.
  static const struct {
    const char *scene;
    uint64_t broken;
    spfx_load_state state;
    const char *said;
  } cases[] = {{"scenes/nowhere.scene", 0, SPFX_LOAD_READY, "asset.not-found"},
               {"scenes/second.scene", SECOND_SCENE, SPFX_LOAD_READY, "cooked.damaged"},
               {"scenes/second.scene", SECOND_SCENE, SPFX_LOAD_FAILED, NULL},
               {"scenes/first.scene", PICTURE, SPFX_LOAD_UNKNOWN, "asset.missing"},
               {"scenes/first.scene", PICTURE, SPFX_LOAD_FAILED, NULL}};
  for (int i = 0; i < 5; i++) {
    play p;
    spfx_app_desc desc = play_prepare(&p);
    desc.headless = false;
    desc.hidden = true;
    if (cases[i].broken) {
      bool damaged = cases[i].state == SPFX_LOAD_READY;
      fake_put(p.source, cases[i].broken, cases[i].state,
               damaged ? make_blob(SPFX_BLOB_SCENE, cases[i].broken, NULL, 0, "x", 1) : (blob){0});
    }
    char scene[64];
    snprintf(scene, sizeof(scene), "--scene=%s", cases[i].scene);
    SDL_RemovePath(file);
    char *argv[] = {(char *)(uintptr_t)"game", capture, scene};
    CHECK_INT(spfx_run(3, argv, &desc), 1);
    p.app = NULL;
    CHECK(!SDL_GetPathInfo(file, NULL));
    if (cases[i].said) play_expect(&p, cases[i].said);
    play_close(&p);
  }
}

TEST(options_that_make_no_sense_are_refused) {
  const char *const wrong[] = {"--graphics=glide", "--capture=",  "--ticks=3",   "--ticks=many",
                               "--ticks=-1",       "--scale=2",   "--scale=",    "--scale=big",
                               "--scale=0.4",      "--scale=4.1", "--scale=nan", "--scale=2x"};
  for (int i = 0; i < BAS_COUNT(wrong); i++) {
    play p;
    CHECK_INT(run_with(&p, 1, &wrong[i]), 1);
    CHECK_INT(p.starts, 0);
    play_expect(&p, "app.bad-option");
    play_close(&p);
  }
}

TEST(a_picture_that_cannot_be_saved_is_an_error) {
  graphics_test g = {0};
  if (!graphics_next(&g)) return; // It takes a device to get this far.
  play p;
  CHECK_INT(run_with(&p, 1, (const char *[]){"--capture=no/such/folder/here.bmp"}), 1);
  play_expect(&p, "app.picture-not-saved");
  play_close(&p);
}

TEST(a_hidden_window_can_have_more_pixels_per_point) {
  graphics_test g = {0};
  if (!graphics_next(&g)) return;
  const char *folder = getenv("SPFX_TEST_OUTPUT");
  char file[1024], capture[1100];
  snprintf(file, sizeof(file), "%s/app-scaled.bmp", folder && folder[0] ? folder : ".");
  snprintf(capture, sizeof(capture), "--capture=%s", file);
  SDL_Point sizes[2] = {0};
  for (int i = 0; i < 2; i++) {
    play p;
    CHECK_INT(
        run_with(&p, 3,
                 (const char *[]){"--scene=scenes/sample.scene", capture, i ? "--scale=2" : "--scale=1"}),
        0);
    play_close(&p);
    SDL_Surface *picture = SDL_LoadBMP(file);
    CHECK(picture != NULL);
    if (picture) sizes[i] = (SDL_Point){picture->w, picture->h};
    SDL_DestroySurface(picture);
  }
  CHECK(sizes[0].x > 0 && sizes[0].y > 0);
  CHECK_INT(sizes[1].x, sizes[0].x * 2);
  CHECK_INT(sizes[1].y, sizes[0].y * 2);

  play p;
  spfx_app_desc desc = play_prepare(&p);
  desc.headless = false;
  desc.hidden = true;
  desc.width = 301;
  desc.height = 200;
  desc.scale = 1.5f;
  play_start(&p, &desc);
  spfx_window_info info = spfx_get_window(p.app);
  CHECK_INT(info.width, 301);
  CHECK_INT(info.pixel_width, 452);
  CHECK_INT(info.pixel_height, 300);
  CHECK_NEAR(info.scale, 1.5, 0);
  play_close(&p);

  desc = play_prepare(&p);
  desc.headless = false;
  desc.hidden = true;
  desc.scale = 5;
  CHECK(!spfx_app_create(&desc));
  play_expect(&p, "app.bad-scale");
  play_close(&p);
}
