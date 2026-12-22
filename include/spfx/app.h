// The program around a game: window, main loop, project, input and the current world.
//
// A game fills in spfx_app_desc and calls spfx_run, or writes SPFX_GAME(...) in place of `main`. The engine
// owns the loop, because browsers and phones demand it, and calls back:
//
//   start    once, after the first scene is in place
//   event    for each key, pointer or window event, before the tick that sees it
//   tick     at a fixed rate, 60 times a second unless the project says otherwise: movement and rules
//   frame    once per drawn picture: cameras and effects
//   stop     once, before everything is freed
//
// All of it runs on one thread. Every callback may be NULL.
#ifndef SPFX_APP_H
#define SPFX_APP_H

#include <spfx/blob.h>
#include <spfx/input.h>
#include <spfx/world.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct spfx_app spfx_app;
typedef struct spfx_scripts spfx_scripts; // spfx/script.h

typedef enum spfx_graphics {
  SPFX_GRAPHICS_AUTO = 0, // The best one this machine offers.
  SPFX_GRAPHICS_METAL,
  SPFX_GRAPHICS_VULKAN,
  SPFX_GRAPHICS_OPENGL,
  SPFX_GRAPHICS_OPENGL_ES
} spfx_graphics;

typedef struct spfx_app_desc {
  const char *title; // NULL: the project's name.
  int width, height; // Window size in points. 0: the project's.

  // Where scenes, images and scripts come from: spfx_project_source(project) while developing. NULL: the pack
  // beside the program, or nothing if there's none.
  const spfx_asset_source *assets;
  bool needs_pack;   // A program that is nothing without its pack: without one beside it, it says so and does
                     // not start.
  const char *scene; // The first scene, by path or "@id". NULL: the project's start scene. "": none.

  size_t state_size; // The game's own state: this much zeroed memory is given to every callback.
  void *user;        // Given to every callback instead when state_size is 0.
  void (*start)(spfx_app *app, void *state);
  void (*event)(spfx_app *app, void *state, const spfx_event *event);
  void (*tick)(spfx_app *app, void *state, float dt);
  void (*frame)(spfx_app *app, void *state, float dt);
  void (*stop)(spfx_app *app, void *state);

  const spfx_schema *const *schemas; // The project's own component types.
  size_t schema_count;

  spfx_graphics graphics;
  bool manual_views;        // Draw only what spfx_render_view asks for, not the active camera. For editors.
  bool hidden;              // Draw, but keep the window out of sight. For tests.
  float scale;              // Pixels per point of a hidden window, for pictures and tests; 0: 1.
  bool on_demand;           // Draws only after input, a change of the UI or an asset, or spfx_app_redraw. For
                            // tools; a game leaves it off.
  bool headless;            // No window, graphics or sound. For tests and servers.
  int workers;              // Threads that help with big jobs. 0: chosen for this machine, -1: none.
  spfx_allocator allocator; // Zero: the C heap.
  spfx_diag_sink diag;      // No function: stderr.
} spfx_app_desc;

// Runs a program until it quits and returns its exit code: 0, or 1 if it could not start, which has been
// reported. In a browser it returns only on failure. Understands --graphics=metal|vulkan|opengl|opengles,
// --scene=PATH, and --capture=FILE.bmp with --ticks=N and --scale=N, which saves the picture after N ticks,
// with N pixels per point, and quits. If the scene or anything it needs can't be loaded, it saves no picture
// and returns 1.
SPFX_API int spfx_run(int argc, char **argv, const spfx_app_desc *desc);

// A whole program: SPFX_GAME(.title = "Coins", .state_size = sizeof(game), .start = start, .tick = tick)
#define SPFX_GAME(...)                                                                                       \
  int main(int argc, char **argv) {                                                                          \
    return spfx_run(argc, argv, &(spfx_app_desc){__VA_ARGS__});                                              \
  }

// ---- Driving an app by hand, for tests and tools. Not available in browsers. ----

// Everything spfx_run does before the loop. NULL, with a diagnostic, on failure.
SPFX_API spfx_app *spfx_app_create(const spfx_app_desc *desc);
// Handles waiting events, runs as many ticks as `seconds` calls for and draws one frame. False once the app
// wants to quit.
SPFX_API bool spfx_app_update(spfx_app *app, double seconds);
// Calls `stop` and frees everything. NULL is ignored.
SPFX_API void spfx_app_destroy(spfx_app *app);

// ---- During the game ----

// Ends the program after this frame.
SPFX_API void spfx_app_quit(spfx_app *app);
// Asks for one more frame from an app that draws on demand. Safe from any thread.
SPFX_API void spfx_app_redraw(spfx_app *app);

// The world the app ticks and draws. The same one for the app's whole life.
SPFX_API spfx_world *spfx_app_world(spfx_app *app);
// The scripts of that world.
SPFX_API spfx_scripts *spfx_app_scripts(spfx_app *app);

// Replaces everything in the world with a scene, by path or "@id", between this tick and the next. Assets the
// scene needs are loaded first, so nothing pops in; the old scene runs until then. "" empties the world.
// False, changing nothing, if there's no such scene.
SPFX_API bool spfx_load_scene(spfx_app *app, const char *scene);
// The scene now in the world, or zero.
SPFX_API spfx_id spfx_current_scene(const spfx_app *app);

// Stops and resumes ticks. Frames go on.
SPFX_API void spfx_set_paused(spfx_app *app, bool paused);
SPFX_API bool spfx_is_paused(const spfx_app *app);
// While paused, runs one tick at the next update.
SPFX_API void spfx_step(spfx_app *app);

// Seconds of game time since the start: ticks times the tick length.
SPFX_API double spfx_time(const spfx_app *app);

// The graphics API in use. SPFX_GRAPHICS_AUTO: there is none, as when headless.
SPFX_API spfx_graphics spfx_app_graphics(const spfx_app *app);

// Assets by project path, or "@id" which survives renames. An unknown one is reported, and drawing it shows a
// placeholder.
SPFX_API spfx_image_ref spfx_find_image(spfx_app *app, const char *path);
SPFX_API spfx_mesh_ref spfx_find_mesh(spfx_app *app, const char *path);
SPFX_API spfx_material_ref spfx_find_material(spfx_app *app, const char *path);
SPFX_API spfx_id spfx_find_script(spfx_app *app, const char *path);
// An image for use in the UI. Shows nothing until it's loaded.
SPFX_API spfx_texture spfx_image_texture(spfx_app *app, spfx_image_ref image);

// ---- The window ----

typedef struct spfx_window_info {
  int width, height;             // Points.
  int pixel_width, pixel_height; // What cameras and views work in.
  float scale;                   // Pixels per point.
  bool focused, minimized, fullscreen;
} spfx_window_info;

// All zero without a window.
SPFX_API spfx_window_info spfx_get_window(const spfx_app *app);
SPFX_API void spfx_set_title(spfx_app *app, const char *title);
SPFX_API void spfx_set_fullscreen(spfx_app *app, bool fullscreen);
// Colours the system's own title bar to go with what's below it, with light or dark text. Does nothing where
// the system doesn't offer that: it works on macOS and Windows 11.
SPFX_API void spfx_set_title_bar(spfx_app *app, spfx_color color, bool dark);

typedef void (*spfx_capture_fn)(void *user, const uint8_t *rgba, int width, int height);
// Hands over the next frame's picture as RGBA8, top row first. `done` runs once, during a later update; its
// pixels are NULL if there is no picture.
SPFX_API void spfx_app_capture(spfx_app *app, spfx_capture_fn done, void *user);

#ifdef __cplusplus
}
#endif
#endif
