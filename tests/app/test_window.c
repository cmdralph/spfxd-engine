// The way from SDL to the app: windows, events and gamepads. The window lies outside the screen and can't
// take the keyboard, so these tests don't disturb anyone.
#include "app/app.h"
#include "support.h"

#include <SDL3/SDL.h>

static bool open_window(play *p, const graphics_test *g) {
  if (!play_open_hidden(p, g)) return false;
  SDL_PropertiesID q = SDL_CreateProperties();
  SDL_SetNumberProperty(q, SDL_PROP_WINDOW_CREATE_X_NUMBER, -20000);
  SDL_SetNumberProperty(q, SDL_PROP_WINDOW_CREATE_Y_NUMBER, -20000);
  SDL_SetNumberProperty(q, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, 300);
  SDL_SetNumberProperty(q, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, 150);
  SDL_SetNumberProperty(q, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER,
                        (Sint64)(gfx_window_flags(p->app->gfx) | SDL_WINDOW_NOT_FOCUSABLE |
                                 SDL_WINDOW_UTILITY | SDL_WINDOW_BORDERLESS | SDL_WINDOW_RESIZABLE |
                                 SDL_WINDOW_HIGH_PIXEL_DENSITY));
  app_window *w = &p->app->window;
  w->handle = SDL_CreateWindowWithProperties(q);
  SDL_DestroyProperties(q);
  if (!w->handle) {
    test_fail(__FILE__, __LINE__, "No window: %s", SDL_GetError());
    play_close(p);
    return false;
  }
  w->attached = gfx_window_attach(p->app->gfx, w->handle, true);
  CHECK(w->attached);
  for (int i = 0; i < 10; i++) spfx_app_update(p->app, 0);
  memset(p->events, 0, sizeof(p->events));
  return true;
}

static void push(play *p, SDL_Event event) {
  event.window.windowID = SDL_GetWindowID(p->app->window.handle); // At the same place in every event.
  SDL_PushEvent(&event);
}

TEST(a_window_is_drawn_and_followed) {
  for (graphics_test g = {0}; graphics_next(&g);) {
    play p;
    if (!open_window(&p, &g)) continue;
    int width, height;
    SDL_GetWindowSizeInPixels(p.app->window.handle, &width, &height);
    spfx_window_info info = spfx_get_window(p.app);
    CHECK_INT(info.pixel_width, width);
    CHECK_INT(info.pixel_height, height);
    CHECK_NEAR((float)info.width * info.scale, width, 1);
    // Without a window manager even a window that asks for no focus can get it.
    CHECK_INT(info.focused, (SDL_GetWindowFlags(p.app->window.handle) & SDL_WINDOW_INPUT_FOCUS) != 0);
    spfx_set_title(p.app, "Test");
    CHECK_STR(SDL_GetWindowTitle(p.app->window.handle), "Test");
    spfx_set_title_bar(p.app, (spfx_color){0.1f, 0.1f, 0.12f, 1}, true);
    spfx_set_title_bar(p.app, (spfx_color){1, 1, 1, 1}, false);

    SDL_SetWindowSize(p.app->window.handle, 200, 260);
    SDL_SyncWindow(p.app->window.handle);
    for (int i = 0; i < 10; i++) spfx_app_update(p.app, 0);
    CHECK_INT(p.events[SPFX_EVENT_WINDOW_RESIZED], 1);
    SDL_GetWindowSizeInPixels(p.app->window.handle, &width, &height);
    CHECK_INT(spfx_get_window(p.app).pixel_width, width);
    CHECK_INT(spfx_get_window(p.app).pixel_height, height);
    play_close(&p);
  }
}

TEST(a_window_is_drawn_while_the_system_holds_the_loop) {
  for (graphics_test g = {0}; graphics_next(&g);) {
    play p;
    if (!open_window(&p, &g)) continue;
    int frames = p.frames;
    app_update_held_up(p.app); // From a wait between updates.
    CHECK_INT(p.frames, frames + 1);
    CHECK(gfx_frame_begin(p.app->gfx)); // From inside an update.
    p.app->in_frame = true;
    rnd_frame_begin(p.app->renderer);
    app_update_held_up(p.app);
    CHECK_INT(p.frames, frames + 2);
    CHECK(p.app->in_frame);
    CHECK(gfx_frame_end(p.app->gfx));
    p.app->in_frame = false;
    spfx_app_update(p.app, 0);
    play_close(&p);
  }
}

TEST(a_window_dragged_by_its_edge_tells_the_game_its_size) {
  graphics_test g = {0};
  play p;
  if (!graphics_next(&g) || !open_window(&p, &g)) return;
  SDL_SetWindowSize(p.app->window.handle, 220, 240);
  SDL_SyncWindow(p.app->window.handle);
  app_update_held_up(p.app); // While the edge is held.
  CHECK_INT(p.events[SPFX_EVENT_WINDOW_RESIZED], 1);
  for (int i = 0; i < 10; i++) spfx_app_update(p.app, 0);
  CHECK_INT(p.events[SPFX_EVENT_WINDOW_RESIZED], 1);
  play_close(&p);
}

static char typed[64];
static spfx_event last;

static void hear(play *p, const spfx_event *event) {
  (void)p;
  last = *event;
  if (event->text) snprintf(typed, sizeof(typed), "%s", event->text);
}

TEST(events_of_the_system_become_the_apps) {
  graphics_test g = {0};
  play p;
  if (!graphics_next(&g) || !open_window(&p, &g)) return;
  p.hooks.event = hear;
  SDL_PumpEvents();
  SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
  float density = SDL_GetWindowPixelDensity(p.app->window.handle);

  push(&p, (SDL_Event){
               .key = {.type = SDL_EVENT_KEY_DOWN, .scancode = SDL_SCANCODE_W, .key = 'z', .down = true}});
  spfx_app_update(p.app, 0);
  CHECK_INT(last.kind, SPFX_EVENT_KEY_DOWN);
  CHECK_INT(last.key, SPFX_KEY_W); // By place, whatever is printed on it.
  CHECK(spfx_action_held(p.app, "up"));

  push(&p, (SDL_Event){.text = {.type = SDL_EVENT_TEXT_INPUT, .text = "\xC3\xA9"}});
  spfx_app_update(p.app, 0);
  CHECK_INT(last.kind, SPFX_EVENT_TEXT);
  CHECK_STR(typed, "\xC3\xA9");

  push(&p, (SDL_Event){.wheel = {.type = SDL_EVENT_MOUSE_WHEEL, .x = 1, .y = 2}});
  spfx_app_update(p.app, 0);
  CHECK_INT(last.kind, SPFX_EVENT_WHEEL);
  CHECK_NEAR(last.delta.x, 1, 0);
  CHECK_NEAR(last.delta.y, 2, 0);

  push(&p, (SDL_Event){.button = {.type = SDL_EVENT_MOUSE_BUTTON_DOWN,
                                  .button = SDL_BUTTON_X1,
                                  .down = true,
                                  .clicks = 1,
                                  .x = 10,
                                  .y = 20}});
  spfx_app_update(p.app, 0);
  CHECK_INT(last.kind, SPFX_EVENT_BUTTON_DOWN);
  CHECK_INT(last.button, SPFX_BUTTON_BACK);
  CHECK_NEAR(last.position.x, 10 * density, 1e-3);
  CHECK_NEAR(spfx_pointer(p.app).y, 20 * density, 1e-3);

  char path[] = "/art/hero.png";
  push(&p, (SDL_Event){.drop = {.type = SDL_EVENT_DROP_FILE, .data = path}});
  spfx_app_update(p.app, 0);
  CHECK_INT(last.kind, SPFX_EVENT_FILE_DROPPED);
  CHECK_STR(typed, "/art/hero.png");

  push(&p, (SDL_Event){.window = {.type = SDL_EVENT_WINDOW_FOCUS_LOST}});
  spfx_app_update(p.app, 0);
  CHECK(!spfx_key_held(p.app, SPFX_KEY_W));
  CHECK(!spfx_button_held(p.app, SPFX_BUTTON_BACK));

  // The system asks twice when the last window closes.
  push(&p, (SDL_Event){.window = {.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED}});
  SDL_PushEvent(&(SDL_Event){.type = SDL_EVENT_QUIT});
  CHECK(!spfx_app_update(p.app, 0));
  CHECK_INT(p.events[SPFX_EVENT_CLOSE_REQUESTED], 1);
  play_close(&p);
}

TEST(a_sleeping_window_wakes_for_a_redraw_from_elsewhere) {
  graphics_test g = {0};
  play p;
  if (!graphics_next(&g) || !open_window(&p, &g)) return;
  SDL_PumpEvents();
  SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
  spfx_app_redraw(p.app);
  CHECK(SDL_HasEvent(SDL_EVENT_USER));
  spfx_app_redraw(p.app); // One event is enough.
  SDL_FlushEvent(SDL_EVENT_USER);
  spfx_app_redraw(p.app);
  CHECK(!SDL_HasEvent(SDL_EVENT_USER));
  play_close(&p);
}

TEST(a_window_looks_again_when_the_system_changed) {
  graphics_test g = {0};
  play p;
  if (!graphics_next(&g) || !open_window(&p, &g)) return;
  // No system answers with an accent like this, so it shows when the answer came.
  const app_prefs marked = {.accent = {0.1f, 0.2f, 0.3f, 0.5f}};
  app_prefs_take(p.app, &marked);
  spfx_app_update(p.app, 0);
  spfx_ui_prefs prefs = {0};
  spfx_app_ui_system_prefs(p.app, &prefs);
  CHECK_NEAR(prefs.accent.a, 0.5, 0);
  SDL_PushEvent(&(SDL_Event){.type = SDL_EVENT_SYSTEM_THEME_CHANGED});
  spfx_app_update(p.app, 0);
  spfx_app_ui_system_prefs(p.app, &prefs);
#ifdef __APPLE__
  CHECK_NEAR(prefs.accent.a, 1, 0);
#else
  CHECK(prefs.accent.a == 0 || prefs.accent.a == 1);
#endif
  CHECK(prefs.dark == (SDL_GetSystemTheme() == SDL_SYSTEM_THEME_DARK));

  app_prefs_take(p.app, &marked);
  push(&p, (SDL_Event){.type = SDL_EVENT_WINDOW_FOCUS_GAINED});
  spfx_app_update(p.app, 0);
  spfx_app_ui_system_prefs(p.app, &prefs);
  CHECK(prefs.accent.a == 0 || prefs.accent.a == 1);

  void *watch = app_system_watch(&p.app->system.changed);
  if (watch) app_system_unwatch(watch);
  play_close(&p);
}

// ---- Gamepads ----

TEST(sticks_have_a_dead_zone_and_press_actions) {
  play p;
  play_open(&p);
  app_pad *pad = &p.app->input.pads[0], *other = &p.app->input.pads[1];
  app_pads_axis(p.app, pad, SPFX_PAD_LEFT_X, 0.1f);
  CHECK_NEAR(spfx_pad_axis_value(p.app, SPFX_PAD_LEFT_X), 0, 0);
  app_pads_axis(p.app, pad, SPFX_PAD_LEFT_X, 0.4f);
  CHECK_NEAR(spfx_pad_axis_value(p.app, SPFX_PAD_LEFT_X), 0.25 / 0.85, 1e-5);
  CHECK_NEAR(spfx_action_axis(p.app, "left", "right"), 0.25 / 0.85, 1e-5);
  CHECK(!spfx_action_held(p.app, "right"));
  app_pads_axis(p.app, pad, SPFX_PAD_LEFT_X, 1);
  CHECK(spfx_action_held(p.app, "right"));
  CHECK_NEAR(spfx_action_strength(p.app, "right"), 1, 1e-6);
  app_pads_axis(p.app, pad, SPFX_PAD_LEFT_X, 0.53f); // 0.45 past the dead zone: neither press nor release.
  CHECK(spfx_action_held(p.app, "right"));
  app_pads_axis(p.app, pad, SPFX_PAD_LEFT_X, 0.45f);
  CHECK(!spfx_action_held(p.app, "right"));
  app_pads_axis(p.app, pad, SPFX_PAD_LEFT_X, 0.53f);
  CHECK(!spfx_action_held(p.app, "right"));

  // The stick that's moved furthest counts, corner to corner no further than 1.
  app_pads_axis(p.app, other, SPFX_PAD_LEFT_X, -1);
  app_pads_axis(p.app, other, SPFX_PAD_LEFT_Y, 1);
  float x = spfx_pad_axis_value(p.app, SPFX_PAD_LEFT_X), y = spfx_pad_axis_value(p.app, SPFX_PAD_LEFT_Y);
  CHECK_NEAR(x, -0.70710678, 1e-5);
  CHECK_NEAR(y, 0.70710678, 1e-5);
  app_pads_axis(p.app, pad, SPFX_PAD_RIGHT_TRIGGER, 0.7f);
  CHECK_NEAR(spfx_pad_axis_value(p.app, SPFX_PAD_RIGHT_TRIGGER), 0.7, 1e-6);
  app_pads_axis(p.app, pad, SPFX_PAD_RIGHT_TRIGGER, NAN);
  CHECK_NEAR(spfx_pad_axis_value(p.app, SPFX_PAD_RIGHT_TRIGGER), 0, 0);
  play_close(&p);
}

TEST(a_button_held_on_two_pads_is_released_with_the_last) {
  play p;
  play_open(&p);
  app_input *in = &p.app->input;
  app_pads_button(p.app, &in->pads[0], SPFX_PAD_SOUTH, true);
  app_pads_button(p.app, &in->pads[1], SPFX_PAD_SOUTH, true);
  CHECK_INT(p.events[SPFX_EVENT_PAD_DOWN], 1);
  app_pads_button(p.app, &in->pads[0], SPFX_PAD_SOUTH, false);
  CHECK(spfx_action_held(p.app, "jump"));
  in->pads[1].id = 5; // It's unplugged.
  app_pads_close(p.app, 5);
  CHECK(!spfx_action_held(p.app, "jump"));
  CHECK_INT(p.events[SPFX_EVENT_PAD_UP], 1);
  CHECK(!app_pads_find(p.app, 5));
  play_close(&p);
}
