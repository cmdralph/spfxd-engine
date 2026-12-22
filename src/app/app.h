// Private to the app module: the program's state and what its files offer each other. Each block names the
// file that implements it.
#ifndef APP_APP_H
#define APP_APP_H

#include <spfx/app.h>
#include <spfx/app_ui.h>
#include <spfx/render.h>
#include <spfx/script.h>

#include "assets/assets.h"
#include "platform/jobs.h"
#include "render/gather.h"
#include "ui/paint.h"

#include <stdatomic.h>

typedef struct SDL_Cursor SDL_Cursor;
typedef struct SDL_Gamepad SDL_Gamepad;
typedef union SDL_Event SDL_Event;

#define APP_MAX_PADS    8
#define APP_MAX_ELAPSED 0.25 // Seconds of ticks one update makes up for at most.
#define APP_STICK_DEAD  0.15f
#define APP_AXIS_PRESS  0.5f // How far a stick or trigger counts as pressing a button bound to it.
#define APP_AXIS_RELEASE                                                                                     \
  0.4f // And how far back counts as letting go. Apart, so a shaky stick doesn't repeat.

// ---- settings.c: the project's settings, checked ----

typedef struct app_settings {
  spfx_allocator allocator;
  void *bytes; // The payload's copy, which everything below points into. NULL: no project, all defaults.
  size_t size;
  const char *name;
  int width, height; // Points.
  double tick_rate;
  float pixels_per_unit;
  spfx_id start_scene;
  const char *strings;
  const spfx_settings_action *actions;
  const spfx_settings_binding *bindings;
  uint32_t action_count, binding_count;
} app_settings;

void app_settings_default(app_settings *out);
// Copies and checks a payload. False, with a diagnostic and nothing to free, if it's damaged.
bool app_settings_read(spfx_bytes payload, spfx_allocator allocator, spfx_diag_sink diag, app_settings *out);
void app_settings_free(app_settings *settings);

// ---- input.c: what is held, and what changed since when ----

// Something that can be pressed. The counts are of what the running callback hasn't seen yet, kept apart for
// `tick` and `frame` because either may run several times or not at all between two of the other.
typedef struct app_press {
  bool held;
  uint8_t tick_downs, tick_ups, frame_downs, frame_ups;
} app_press;

typedef struct app_action {
  const char *name; // In the settings.
  uint32_t first_binding, binding_count;
  bool sent;       // Held by spfx_action_send.
  bool stick_held; // An axis bound to it is past the point that counts as pressed.
  float strength;
  app_press press;
} app_action;

typedef struct app_pad {
  uint32_t id; // SDL's; 0: free.
  SDL_Gamepad *handle;
  bool buttons[SPFX_PAD_BUTTON_COUNT];
  float axes[SPFX_PAD_AXIS_COUNT]; // As the device says, right and up positive.
} app_pad;

// One thing that happened, with what only the UI wants to know.
typedef struct app_event {
  spfx_event event;
  uint32_t ui_key; // spfx_ui_event.key
  uint8_t mods;    // SPFX_UI_MOD_*
  uint8_t clicks;
  bool touch;
  spfx_ui_event_type ui_only; // A kind the game has no event for.
  int32_t sel_start, sel_length;
} app_event;

typedef struct app_sent { // Waiting for the next tick or update.
  app_event event;
  int text; // Offset in `texts`, or -1.
  int action;
  bool down;
} app_sent;

typedef struct app_input {
  app_press keys[SPFX_KEY_COUNT], buttons[SPFX_BUTTON_COUNT], pad[SPFX_PAD_BUTTON_COUNT];
  float axes[SPFX_PAD_AXIS_COUNT]; // Of all pads, past the dead zone.
  spfx_vec2 pointer;
  uint32_t down; // Bits of the mouse buttons that are down, whoever they went to.
  uint8_t mods;  // From the modifier keys that were sent, for events that were sent.

  app_pad pads[APP_MAX_PADS + 1];     // The last one is what spfx_input_send presses.
  bool ui_pad[SPFX_PAD_BUTTON_COUNT]; // Pressed for the UI, so the game doesn't hear of it.
  bool ui_stick;                      // The left stick moves the UI's focus until it comes back.
  spfx_ui_nav stick_nav;              // Which way the stick points, whoever has it.
  spfx_ui_nav nav;                    // Which way it or the cross points, held.
  double nav_again;                   // app->clock at which that repeats.

  BAS_ARRAY(app_action) actions;
  bas_map action_names;        // Hash of the name to index.
  bas_map unknown;             // Hashes of names already reported.
  BAS_ARRAY(spfx_event) early; // For the game, which hasn't started. Their text is owned.
  BAS_ARRAY(app_sent) sent;
  BAS_ARRAY(char) texts;
  int sent_next;
} app_input;

void app_input_init(spfx_app *app);
void app_input_free(spfx_app *app);
// Gives one event to the UI and, if that doesn't take it, to the game.
void app_input_take(spfx_app *app, const app_event *event);
// The same for everything spfx_input_send and spfx_action_send left.
void app_input_take_sent(spfx_app *app);
// Gives an event to the game, or keeps it until the game has started.
void app_input_tell(spfx_app *app, const spfx_event *event);
void app_input_tell_early(spfx_app *app); // All that was kept. The game has started now.
void app_input_release_all(spfx_app *app);
// After a tick or a frame: it has seen everything until now.
void app_input_tick_done(spfx_app *app);
void app_input_frame_done(spfx_app *app);
uint32_t app_ui_key(spfx_key key); // As on a US keyboard. 0: the UI has no name for it.

// pads.c
void app_pads_open(spfx_app *app, uint32_t id);
void app_pads_close(spfx_app *app, uint32_t id);
void app_pads_button(spfx_app *app, app_pad *pad, spfx_pad_button button, bool down);
void app_pads_axis(spfx_app *app, app_pad *pad, spfx_pad_axis axis, float value);
app_pad *app_pads_find(spfx_app *app, uint32_t id); // NULL if it isn't open.
void app_pads_nav(spfx_app *app);                   // Repeats a held direction for the UI.

// actions.c
// Takes over the bindings of new settings, while the old ones still exist. Actions that keep their name keep
// their state.
void app_actions_load(spfx_app *app);
// Works out every action again after a key, button or axis changed.
void app_actions_refresh(spfx_app *app);
void app_press_set(app_press *press, bool held);
// The index of an action; -1 after reporting an unknown name once.
int app_action_find(spfx_app *app, const char *name);

// ---- window.c, events.c ----

#define APP_LEAST_SCALE 0.5f // Of a hidden window.
#define APP_MOST_SCALE  4.0f

typedef struct app_window {
  SDL_Window *handle; // NULL without a window, and for hidden programs.
  spfx_window_info info;
  int nominal_width, nominal_height; // What was asked for, in points.
  bool attached, watched, visible;
  bool pointer_locked;
  SDL_Cursor *cursors[SPFX_UI_CURSOR_NO + 1];
} app_window;

bool app_window_open(spfx_app *app);
void app_window_close(spfx_app *app);
// Reads size, scale and state from the system. True if the size or scale changed.
bool app_window_refresh(spfx_app *app);
// The same, and fits the UI and tells the game if it did.
void app_window_follow(spfx_app *app);
// Takes in what the system has to say.
void app_events_take(spfx_app *app);

// title_bar_*.{c,m}
void app_title_bar(SDL_Window *window, spfx_color color, bool dark);

// ---- prefs.c, system_prefs_*.{c,m} ----

typedef struct app_prefs {
  bool dark, high_contrast, reduced_motion;
  spfx_color accent; // See-through: the system doesn't say.
} app_prefs;

typedef struct app_system {
  app_prefs prefs;      // All off without a window.
  _Atomic bool changed; // Look again. Set from any thread.
  void *watch;
} app_system;

void app_prefs_open(spfx_app *app);
void app_prefs_close(spfx_app *app);
void app_prefs_refresh(spfx_app *app); // Looks again if something changed.
void app_prefs_take(spfx_app *app, const app_prefs *now);
// Fills in what the system knows and leaves the rest. On the main thread.
void app_system_read(app_prefs *prefs);
// Sets `changed` whenever one of them does, until unwatched. NULL if the system can't tell.
void *app_system_watch(_Atomic bool *changed);
void app_system_unwatch(void *watch);

// ---- views.c ----

void app_views_draw(spfx_app *app, gfx_texture target, uint32_t width, uint32_t height);
extern const ui_image_fn app_ui_image; // What a texture handle stands for. `user` is the app.

// ---- ui.c ----

typedef struct app_layer { // A surface over the whole window.
  spfx_ui_surface surface;
  spfx_ui_surface_desc desc; // As asked for, with the window's size.
  spfx_ui_prefs prefs;       // What `desc` points to, if it has its own.
} app_layer;

typedef struct app_ui_wish { // What a surface asks of the system. Only one gets it.
  spfx_ui_surface typist;    // Where text is typed; zero: nowhere.
  spfx_rect caret;
  spfx_ui_cursor cursor;
} app_ui_wish;

typedef struct app_ui {
  spfx_ui *ui;
  app_layer game, tool; // The tool's lies on top and gets input first.
  spfx_ui_theme theme;  // What `game.desc` points to, if it has its own.
  app_ui_wish game_wish, tool_wish;
  bool over_tool; // The pointer is over something of the tool's.
  double wake_at; // app->clock when it wants its next update.
  bool redraw;
} app_ui;

// Gives it to the surfaces from the top down. True if one of them took it.
bool app_ui_feed(spfx_app *app, const spfx_ui_event *event);
bool app_ui_typing(const spfx_app *app);
spfx_ui_cursor app_ui_cursor(const spfx_app *app);
void app_ui_draw(spfx_app *app, gfx_texture target);
void app_ui_resize(spfx_app *app);
void app_ui_update(spfx_app *app);

// ---- scenes.c ----

#define APP_SETTINGS_WAIT_MS 10000 // For a project that cooks its settings when they're first asked for.

typedef struct app_scenes {
  spfx_id current, wanted;
  bool waiting;               // `wanted` replaces the world's contents when it has arrived.
  bool chosen;                // The game asked for a scene itself.
  bool settings_late;         // The settings are still being loaded.
  bool started;               // `start` has been called.
  bool missing;               // The scene asked for last isn't there or can't be read.
  bool unknown;               // A scene just read has a script that isn't loaded.
  uint64_t content;           // Hash of the current scene's payload.
  bool said_camera;           // That it has none.
  spfx_id settings;           // Their asset.
  bas_map scripts;            // Those tried so far, and how it went.
  BAS_ARRAY(spfx_id) needed;  // Scripts of the scene last looked at.
  BAS_ARRAY(spfx_id) lacking; // What the scene in place has to do without. It starts over with the scripts.
} app_scenes;

// Takes in what arrived or changed. Between ticks, and inside a frame if there are graphics.
void app_assets_take(spfx_app *app);
// Asks for the scene the program or the project starts with.
void app_scenes_first(spfx_app *app);
// Puts the wanted scene in place if everything it needs is there. Between ticks and frames.
void app_scenes_update(spfx_app *app);
// Waits this long for the project's settings and applies them. Without a project the defaults stay.
void app_settings_find(spfx_app *app, uint32_t wait_ms);
// Whether the scene asked for is in place, and everything it needs could be loaded.
bool app_scenes_complete(spfx_app *app);
// A sink for what the assets report, with the app as `user`.
void app_scenes_report(void *user, const spfx_diag *diag);
void app_scenes_free(spfx_app *app);

// ---- capture.c ----

typedef struct app_capture {
  spfx_capture_fn done;
  void *user;
  bool drawn; // Its picture was asked for with `readback`.
  gfx_readback readback;
} app_capture;

typedef struct app_canvas { // What hidden programs and captures draw into.
  gfx_texture texture;
  uint32_t width, height;
} app_canvas;

bool app_canvas_fit(spfx_app *app, uint32_t width, uint32_t height);
void app_captures_ask(spfx_app *app);     // Inside a frame, after drawing into the canvas.
void app_captures_deliver(spfx_app *app); // Those that have arrived.
void app_captures_drop(spfx_app *app);    // All that are left get no picture.

// ---- app.c, update.c ----

typedef enum app_phase { APP_OUTSIDE = 0, APP_TICK, APP_FRAME } app_phase;

struct spfx_app {
  spfx_app_desc desc;
  spfx_allocator allocator;
  spfx_diag_sink diag;
  void *state; // What callbacks get: the game's own memory or desc.user.
  app_settings settings;

  plt_jobs *jobs;
  spfx_registry *registry;
  spfx_world *world;
  gfx_device *gfx;                        // NULL when headless.
  const spfx_asset_source *source, *pack; // `pack` is the source when the app opened it itself.
  spfx_assets *assets;
  rnd_renderer *renderer;
  rnd_gatherer *gatherer;
  spfx_scripts *scripts;

  app_window window;
  app_system system;
  app_input input;
  app_ui ui;
  app_scenes scenes;
  app_canvas canvas;
  BAS_ARRAY(app_capture) captures;
  BAS_ARRAY(spfx_view_desc) views;

  double clock;       // Seconds given to updates, all of them.
  double owed;        // Seconds not yet made up for by ticks.
  double time_before; // Game time before the tick rate last changed.
  uint64_t ticks;     // Since then.
  uint64_t ticks_total;
  uint64_t last_ns; // When time was last measured. 0: not yet.
  app_phase phase;
  bool paused, step;
  bool show_latest; // Draw where the last tick left things, not in between.
  bool quit, keep_open;
  bool pumping;  // The system may ask for a picture before it lets go again.
  bool measured; // Time is, rather than being given to updates.
  bool in_frame; // Between gfx_frame_begin and gfx_frame_end.
  bool said_lost;
  bool stale;          // Something changed that a sleeping program must draw.
  bool arriving;       // Something in the last picture was still loading.
  _Atomic bool redraw; // spfx_app_redraw, from any thread.
  uint64_t pictures;   // Drawn so far.
  bool unwatched; // Nobody sees the pictures, so only captured ones are drawn. All else goes on as usual.
  double unseen;  // Seconds since the last frame.
  bool load_all;  // Take in everything that has arrived, however long that takes.
};

// One update. `measured`: the time since the last one, instead of `seconds`.
bool app_update(spfx_app *app, double seconds, bool measured);
// Draws while the system holds up the event loop, as it does while a window is resized.
void app_update_held_up(spfx_app *app);
// How long nothing needs to happen, in nanoseconds; 0: go on at once.
uint64_t app_rest_ns(const spfx_app *app);
// Nothing on screen changes by itself.
bool app_idle(const spfx_app *app);

#endif
