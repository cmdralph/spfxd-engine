// The tuning panel over a running game: a project opened from disk, run by the app and drawn on every
// graphics API of this machine. SPFX_GPU_TESTS chooses them as in tests/gpu_backends.h.
#include "app/app.h"
#include "gpu_backends.h"
#include "support.h"

#include <spfx/app_ui.h>
#include <spfx/input.h>
#include <spfx/math.h>
#include <spfx/ui_widgets.h>

#include <SDL3/SDL.h>
#include <stdlib.h>

enum { WIDTH = 800, HEIGHT = 600, PIXELS = WIDTH * HEIGHT * 4 };

static const char PROJECT[] = "spfx = \"project 1\"\nid = \"59s346q3d25v\"\nname = \"Test\"\n"
                              "start_scene = \"@2f5kznwj47ta scenes/one.scene.toml\"\n";
static const char SCENE[] =
    "spfx = \"scene 1\"\nid = \"2f5kznwj47ta\"\n\n"
    "[entity.59zt24mnpzx4]\nname = \"Camera\"\ncamera.projection = \"orthographic\"\n\n"
    "[entity.25b9ee0zbgj0]\nname = \"Fox\"\n"
    "script.fox.source = \"@5th82f7ag3bc scripts/fox.luau\"\n";
static const char SCRIPT[] = "-- spfx:id 5th82f7ag3bc\n--!strict\n"
                             "local fields = spfx.fields({ speed = spfx.range(6, 0, 20, \"m/s\") })\n"
                             "return { fields = fields }\n";

typedef struct game {
  char folder[900], root[1024];
  spfx_project *project;
  spfx_inspector *inspector;
  spfx_app *app;
  spfx_ui_surface screen; // The game's own, which the panel lies over.
  int errors, no_ui;
  int presses, keys; // That reached the game.
  uint8_t *picture;  // The last capture.
  int captures;
} game;

static void hear(void *user, const spfx_diag *diag) {
  game *g = user;
  if (diag->code && !strcmp(diag->code, "app.no-ui")) g->no_ui++;
  if (diag->severity != SPFX_ERROR) return;
  g->errors++;
  printf("  %s: %s\n", diag->code ? diag->code : "?", diag->message);
}

// A HUD in the theme every game starts with, which is light, across the place where the panel opens.
static void hud(spfx_ui *ui, void *user) {
  (void)user;
  spfx_ui_begin(ui, &(spfx_ui_box){.id = "hud",
                                   .width = SPFX_UI_GROW,
                                   .height = SPFX_UI_PT(300),
                                   .style = SPFX_UI_STYLE_PANEL,
                                   .pad_x = SPFX_UI_TOKEN(SPACE_M),
                                   .pad_y = SPFX_UI_TOKEN(SPACE_M)});
  spfx_ui_label(ui, "Score 12", &(spfx_ui_box){.id = "score", .style = SPFX_UI_STYLE_HEADING});
  spfx_ui_end(ui);
}

static int brightness(const game *g, float x, float y) {
  const uint8_t *p = g->picture + ((int)y * WIDTH + (int)x) * 4;
  return (p[0] + p[1] + p[2]) / 3;
}

static void frame(spfx_app *app, void *state, float dt) {
  (void)dt;
  game *g = state;
  spfx_project_update(g->project);
  if (g->inspector) spfx_tune_panel(app, g->inspector);
}

static void heard_input(spfx_app *app, void *state, const spfx_event *event) {
  (void)app;
  game *g = state;
  g->presses += event->kind == SPFX_EVENT_BUTTON_DOWN;
  g->keys += event->kind == SPFX_EVENT_KEY_DOWN;
}

static void step(game *g, int frames) {
  for (int i = 0; i < frames; i++) {
    CHECK(spfx_app_update(g->app, 1.0 / 30));
    SDL_Delay(1); // Fades go by the clock on the wall.
  }
}

static spfx_entity fox(game *g) {
  return spfx_find(spfx_app_world(g->app), (spfx_entity){0}, "Fox");
}

static bool start(game *g, spfx_graphics graphics, bool headless) {
  *g = (game){.picture = calloc(1, PIXELS)};
  char user[1024];
  fixture_folders(g->folder, g->root, user);
  fixture_write(g->root, "project.toml", PROJECT);
  fixture_write(g->root, "scenes/one.scene.toml", SCENE);
  fixture_write(g->root, "scripts/fox.luau", SCRIPT);
  spfx_diag_sink sink = {hear, g};
  g->project = spfx_project_open(&(spfx_project_desc){.root = g->root, .user_dir = user, .diag = sink});
  CHECK(g->project != NULL);
  g->inspector = spfx_inspector_create(&(spfx_inspector_desc){
      .project = g->project, .scripts = spfx_project_script_env(g->project), .diag = sink});
  g->app = spfx_app_create(&(spfx_app_desc){.title = "Tuning",
                                            .width = WIDTH,
                                            .height = HEIGHT,
                                            .assets = spfx_project_source(g->project),
                                            .user = g,
                                            .frame = frame,
                                            .event = heard_input,
                                            .graphics = graphics,
                                            .hidden = !headless,
                                            .headless = headless,
                                            .diag = sink});
  CHECK(g->app != NULL);
  if (!g->app) return false;
  for (int i = 0; i < 2000 && !fox(g).id; i++) step(g, 1);
  CHECK(fox(g).id != 0);
  return fox(g).id != 0;
}

static void finish(game *g) {
  spfx_inspector_destroy(g->inspector);
  spfx_app_destroy(g->app);
  spfx_project_close(g->project);
  fixture_remove(g->folder);
  free(g->picture);
}

static void took(void *user, const uint8_t *rgba, int width, int height) {
  game *g = user;
  CHECK_INT(width, WIDTH);
  CHECK_INT(height, HEIGHT);
  if (width == WIDTH && height == HEIGHT) memcpy(g->picture, rgba, PIXELS);
  g->captures++;
}

// The picture as it is now, also written to SPFX_TEST_OUTPUT to be looked at.
static void look(game *g, const char *api, const char *name) {
  int before = g->captures;
  spfx_app_capture(g->app, took, g);
  for (int i = 0; i < 500 && g->captures == before; i++) step(g, 1);
  CHECK_INT(g->captures, before + 1);
  const char *folder = getenv("SPFX_TEST_OUTPUT");
  if (!folder) return;
  char path[1024];
  snprintf(path, sizeof(path), "%s/tuning-%s-%s.png", folder, api, name);
  SDL_Surface *picture = SDL_CreateSurfaceFrom(WIDTH, HEIGHT, SDL_PIXELFORMAT_RGBA32, g->picture, WIDTH * 4);
  CHECK(picture && SDL_SavePNG(picture, path));
  SDL_DestroySurface(picture);
}

// The part of a rectangle's pixels that differ between two pictures.
static double changed(const uint8_t *a, const uint8_t *b, spfx_rect r) {
  int differ = 0, total = 0;
  for (int y = (int)r.y; y < (int)(r.y + r.h) && y < HEIGHT; y++) {
    for (int x = (int)r.x; x < (int)(r.x + r.w) && x < WIDTH; x++, total++)
      differ += memcmp(a + (y * WIDTH + x) * 4, b + (y * WIDTH + x) * 4, 3) != 0;
  }
  return total ? (double)differ / total : 0;
}

static char dumped[32768];

static void gather(void *user, const char *bytes, size_t length) {
  size_t *used = user;
  if (*used + length < sizeof(dumped)) {
    memcpy(dumped + *used, bytes, length);
    *used += length;
    dumped[*used] = 0;
  }
}

static spfx_ui_surface panel_surface(const game *g) {
  return g->app->ui.tool.surface;
}

// The game's own UI and the panel over it.
static const char *dump(game *g) {
  size_t used = 0;
  dumped[0] = 0;
  spfx_ui_dump(spfx_app_ui(g->app), g->screen, gather, &used);
  if (panel_surface(g).id) spfx_ui_dump(spfx_app_ui(g->app), panel_surface(g), gather, &used);
  return dumped;
}

static spfx_rect panel_rect(const game *g) {
  spfx_ui *ui = spfx_app_ui(g->app);
  return spfx_ui_rect_of(ui, spfx_ui_find(ui, panel_surface(g), "tuning"));
}

static void act(game *g, const char *path, spfx_ui_action action, const char *value) {
  spfx_ui *ui = spfx_app_ui(g->app);
  spfx_ui_id id = spfx_ui_find(ui, panel_surface(g), path);
  if (!id.id || !spfx_ui_perform(ui, panel_surface(g), id, action, value))
    test_fail(__FILE__, __LINE__, "\"%s\" can't do that\n%s", path, dump(g));
  step(g, 3);
}

static void press_f1(game *g) {
  spfx_input_send(g->app, &(spfx_event){.kind = SPFX_EVENT_KEY_DOWN, .key = SPFX_KEY_F1});
  step(g, 1);
  spfx_input_send(g->app, &(spfx_event){.kind = SPFX_EVENT_KEY_UP, .key = SPFX_KEY_F1});
  step(g, 30);
  SDL_Delay(300);
  step(g, 3);
}

static const spfx_property *speed_property(game *g) {
  static spfx_property properties[64];
  size_t count = spfx_inspect(g->inspector, spfx_app_world(g->app), fox(g), properties, 64);
  for (size_t i = 0; i < count; i++) {
    if (!strcmp(properties[i].key, "script.fox.speed")) return &properties[i];
  }
  test_fail(__FILE__, __LINE__, "the fox has no speed");
  return &properties[0];
}

static double speed(game *g) {
  double value = -1;
  memcpy(&value, spfx_property_get(spfx_app_world(g->app), fox(g), speed_property(g)), sizeof(value));
  return value;
}

static void press(game *g, float x, float y) {
  spfx_input_send(g->app, &(spfx_event){.kind = SPFX_EVENT_POINTER_MOVE, .position = SPFX_VEC2(x, y)});
  step(g, 2);
  spfx_input_send(
      g->app,
      &(spfx_event){.kind = SPFX_EVENT_BUTTON_DOWN, .button = SPFX_BUTTON_LEFT, .position = SPFX_VEC2(x, y)});
  step(g, 1);
  spfx_input_send(
      g->app,
      &(spfx_event){.kind = SPFX_EVENT_BUTTON_UP, .button = SPFX_BUTTON_LEFT, .position = SPFX_VEC2(x, y)});
  step(g, 2);
}

static void over_a_game(spfx_graphics graphics, const char *api) {
  game g;
  if (!start(&g, graphics, false)) {
    finish(&g);
    return;
  }
  // A HUD that only rebuilds when told to, set after the panel was asked for.
  g.screen = spfx_app_ui_screen(g.app, &(spfx_ui_surface_desc){.on_demand = true, .build = hud});
  step(&g, 5);
  look(&g, api, "closed");
  CHECK(brightness(&g, 200, 150) > 200); // The panel is dark; asking for it leaves the game's UI light.
  uint8_t *closed = malloc(PIXELS);
  memcpy(closed, g.picture, PIXELS);

  press_f1(&g);
  CHECK(strstr(dump(&g), "Score 12") != NULL);
  spfx_rect panel = panel_rect(&g);
  CHECK_NEAR(panel.x + panel.w, WIDTH - 16, 0.01);
  act(&g, "tuning/body/script.fox.speed/Speed", SPFX_UI_ACT_SET_VALUE, "9");
  CHECK_NEAR(speed(&g), 9, 0);
  look(&g, api, "tuned");
  panel = panel_rect(&g);
  CHECK(changed(closed, g.picture, panel) > 0.9);
  CHECK(brightness(&g, panel.x + 4, panel.y + panel.h / 2) < 80);
  CHECK(brightness(&g, 200, 150) > 200);
  CHECK_NEAR(changed(closed, g.picture, (spfx_rect){0, 0, 200, HEIGHT}), 0, 0); // The game is as it was.

  // What the game changes is shown, though its HUD only rebuilds when told to.
  const spfx_property *property = speed_property(&g);
  uint8_t *component = spfx_edit(spfx_app_world(g.app), fox(&g), property->type);
  memcpy(component + property->info->offset, &(double){11}, sizeof(double));
  step(&g, 3);
  CHECK(strstr(dump(&g), "value=\"11 m/s\"") != NULL);
  act(&g, "tuning/body/script.fox.speed/Speed", SPFX_UI_ACT_SET_VALUE, "9");

  // The panel takes the pointer only where it is, and the keys stay the game's.
  g.presses = g.keys = 0;
  press(&g, 100, 300);
  CHECK_INT(g.presses, 1);
  press(&g, panel.x + panel.w / 2, panel.y + 8);
  CHECK_INT(g.presses, 1);
  spfx_input_send(g.app, &(spfx_event){.kind = SPFX_EVENT_KEY_DOWN, .key = SPFX_KEY_A});
  spfx_input_send(g.app, &(spfx_event){.kind = SPFX_EVENT_KEY_UP, .key = SPFX_KEY_A});
  step(&g, 2);
  CHECK_INT(g.keys, 1);

  // Keep writes the file at once.
  act(&g, "tuning/footer/all/Keep", SPFX_UI_ACT_ACTIVATE, NULL);
  CHECK(strstr(dump(&g), "Kept in one.scene.toml") != NULL);
  tls_os os = tls_os_system();
  tls_os_data file;
  CHECK_INT(os.read_file(os.user, g.root, "scenes/one.scene.toml", 1 << 20, (spfx_allocator){0}, &file),
            TLS_OS_OK);
  CHECK(file.bytes && strstr((const char *)file.bytes, "script.fox.speed = 9.0"));
  tls_os_data_free((spfx_allocator){0}, &file);

  // Without the inspector the panel is gone and the game's UI is not.
  spfx_inspector_destroy(g.inspector);
  g.inspector = NULL;
  spfx_ui_invalidate(spfx_app_ui(g.app), g.screen);
  step(&g, 5);
  CHECK(strstr(dump(&g), "Score 12") != NULL);
  CHECK(strstr(dump(&g), "Tuning") == NULL);
  CHECK_INT(g.errors, 0);
  free(closed);
  finish(&g);
}

TEST(app_shows_the_panel_over_a_running_game) {
  static const struct {
    const char *name;
    spfx_graphics graphics;
  } all[] = {{"metal", SPFX_GRAPHICS_METAL},
             {"vulkan", SPFX_GRAPHICS_VULKAN},
             {"gl", SPFX_GRAPHICS_OPENGL},
             {"es", SPFX_GRAPHICS_OPENGL_ES}};
#if defined(__APPLE__)
  const char *meant = "metal,gl";
#elif defined(_WIN32)
  const char *meant = "vulkan,gl";
#else
  const char *meant = "vulkan,gl,es";
#endif
  const char *chosen = getenv("SPFX_GPU_TESTS");
  if (chosen && chosen[0]) meant = chosen;
  gpu_check_names(meant);
  for (int i = 0; i < BAS_COUNT(all); i++) {
    if (gpu_named(meant, all[i].name)) over_a_game(all[i].graphics, all[i].name);
  }
}

TEST(app_without_a_window_is_told_once_that_there_is_no_panel) {
  game g;
  if (start(&g, SPFX_GRAPHICS_AUTO, true)) {
    step(&g, 20);
    CHECK_INT(g.no_ui, 1);
  }
  finish(&g);
}
