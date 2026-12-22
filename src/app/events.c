// What SDL says, in the app's own words. Positions become pixels here.
#include "app/app.h"

#include <SDL3/SDL.h>
#include <spfx/math.h>

_Static_assert((int)SDL_SCANCODE_A == (int)SPFX_KEY_A && (int)SDL_SCANCODE_RGUI == (int)SPFX_KEY_RIGHT_SUPER,
               "keys have the numbers of the USB standard");
_Static_assert((int)SDL_GAMEPAD_BUTTON_NORTH == (int)SPFX_PAD_NORTH &&
                   (int)SDL_GAMEPAD_BUTTON_DPAD_RIGHT == (int)SPFX_PAD_DPAD_RIGHT,
               "gamepad buttons are in SDL's order");
_Static_assert((int)SDL_GAMEPAD_AXIS_RIGHTY == (int)SPFX_PAD_RIGHT_Y &&
                   (int)SDL_GAMEPAD_AXIS_RIGHT_TRIGGER == (int)SPFX_PAD_RIGHT_TRIGGER,
               "gamepad axes are in SDL's order");

static uint8_t mods_of(SDL_Keymod mod) {
  int mods = (mod & SDL_KMOD_SHIFT ? SPFX_UI_MOD_SHIFT : 0) | (mod & SDL_KMOD_CTRL ? SPFX_UI_MOD_CTRL : 0) |
             (mod & SDL_KMOD_ALT ? SPFX_UI_MOD_ALT : 0) | (mod & SDL_KMOD_GUI ? SPFX_UI_MOD_SUPER : 0);
#ifdef __APPLE__
  if (mod & SDL_KMOD_GUI) mods |= SPFX_UI_MOD_PRIMARY;
#else
  if (mod & SDL_KMOD_CTRL) mods |= SPFX_UI_MOD_PRIMARY;
#endif
  return (uint8_t)mods;
}

// The character on the key in the person's own layout, or the key's name.
static uint32_t ui_key_of(const SDL_KeyboardEvent *key) {
  if (key->key > ' ' && key->key != SDLK_DELETE && !(key->key & SDLK_SCANCODE_MASK) &&
      !(key->key & SDLK_EXTENDED_MASK))
    return key->key;
  if (key->scancode == SDL_SCANCODE_APPLICATION) return SPFX_UI_KEY_MENU;
  uint32_t named = app_ui_key((spfx_key)key->scancode);
  // A key without a character here must not pass for the one a US keyboard has in its place.
  return named >= SPFX_UI_KEY_LEFT || named == ' ' ? named : 0;
}

static void take_key(spfx_app *app, const SDL_KeyboardEvent *key) {
  if ((int)key->scancode >= (int)SPFX_KEY_COUNT) return;
  app_input_take(app, &(app_event){.event = {.kind = key->down ? SPFX_EVENT_KEY_DOWN : SPFX_EVENT_KEY_UP,
                                             .key = (spfx_key)key->scancode,
                                             .repeat = key->repeat},
                                   .ui_key = ui_key_of(key),
                                   .mods = mods_of(key->mod)});
}

static spfx_button button_of(uint8_t sdl) {
  switch (sdl) {
  case SDL_BUTTON_LEFT: return SPFX_BUTTON_LEFT;
  case SDL_BUTTON_RIGHT: return SPFX_BUTTON_RIGHT;
  case SDL_BUTTON_MIDDLE: return SPFX_BUTTON_MIDDLE;
  case SDL_BUTTON_X1: return SPFX_BUTTON_BACK;
  case SDL_BUTTON_X2: return SPFX_BUTTON_FORWARD;
  default: return SPFX_BUTTON_COUNT;
  }
}

static void take_pointer(spfx_app *app, const SDL_Event *e) {
  float k = SDL_GetWindowPixelDensity(app->window.handle);
  app_event out = {.mods = mods_of(SDL_GetModState())};
  switch (e->type) {
  case SDL_EVENT_MOUSE_MOTION:
    out.touch = e->motion.which == SDL_TOUCH_MOUSEID;
    out.event.kind = SPFX_EVENT_POINTER_MOVE;
    out.event.position = SPFX_VEC2(e->motion.x * k, e->motion.y * k);
    out.event.delta = SPFX_VEC2(e->motion.xrel * k, e->motion.yrel * k);
    // A held pointer moves without going anywhere.
    if (app->window.pointer_locked) out.event.position = app->input.pointer;
    break;
  case SDL_EVENT_MOUSE_WHEEL:
    out.event.kind = SPFX_EVENT_WHEEL;
    out.event.position = SPFX_VEC2(e->wheel.mouse_x * k, e->wheel.mouse_y * k);
    out.event.delta = SPFX_VEC2(e->wheel.x, e->wheel.y);
    break;
  default:
    out.touch = e->button.which == SDL_TOUCH_MOUSEID;
    out.clicks = e->button.clicks;
    out.event.kind = e->button.down ? SPFX_EVENT_BUTTON_DOWN : SPFX_EVENT_BUTTON_UP;
    out.event.button = button_of(e->button.button);
    out.event.position = SPFX_VEC2(e->button.x * k, e->button.y * k);
    if (app->window.pointer_locked) out.event.position = app->input.pointer;
    break;
  }
  app_input_take(app, &out);
}

static void take_kind(spfx_app *app, spfx_event_kind kind, const char *text) {
  app_input_take(app, &(app_event){.event = {.kind = kind, .text = text}});
}

static void take(spfx_app *app, const SDL_Event *e, bool *close) {
  switch (e->type) {
  case SDL_EVENT_KEY_DOWN:
  case SDL_EVENT_KEY_UP: take_key(app, &e->key); break;
  case SDL_EVENT_TEXT_INPUT: take_kind(app, SPFX_EVENT_TEXT, e->text.text); break;
  case SDL_EVENT_TEXT_EDITING:
    app_input_take(app, &(app_event){.event = {.text = e->edit.text},
                                     .ui_only = SPFX_UI_EVENT_COMPOSITION,
                                     .sel_start = e->edit.start,
                                     .sel_length = e->edit.length});
    break;
  case SDL_EVENT_MOUSE_MOTION:
  case SDL_EVENT_MOUSE_BUTTON_DOWN:
  case SDL_EVENT_MOUSE_BUTTON_UP:
  case SDL_EVENT_MOUSE_WHEEL: take_pointer(app, e); break;
  case SDL_EVENT_WINDOW_MOUSE_LEAVE:
    app_input_take(app, &(app_event){.ui_only = SPFX_UI_EVENT_POINTER_LEAVE});
    break;
  case SDL_EVENT_WINDOW_FOCUS_GAINED:
    app->system.changed = true; // The person may have been in the system's settings.
    take_kind(app, SPFX_EVENT_FOCUS_GAINED, NULL);
    break;
  case SDL_EVENT_WINDOW_FOCUS_LOST: take_kind(app, SPFX_EVENT_FOCUS_LOST, NULL); break;
  case SDL_EVENT_WINDOW_EXPOSED:
  case SDL_EVENT_WINDOW_SHOWN:
  case SDL_EVENT_WINDOW_RESTORED: app->stale = true; break;
  case SDL_EVENT_DROP_FILE: take_kind(app, SPFX_EVENT_FILE_DROPPED, e->drop.data); break;
  case SDL_EVENT_WINDOW_CLOSE_REQUESTED: *close = true; break;
  default: break;
  }
}

static void take_pad(spfx_app *app, const SDL_Event *e) {
  app_pad *pad;
  switch (e->type) {
  case SDL_EVENT_GAMEPAD_ADDED: app_pads_open(app, e->gdevice.which); break;
  case SDL_EVENT_GAMEPAD_REMOVED: app_pads_close(app, e->gdevice.which); break;
  case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
  case SDL_EVENT_GAMEPAD_BUTTON_UP:
    pad = app_pads_find(app, e->gbutton.which);
    if (pad && e->gbutton.button < SPFX_PAD_BUTTON_COUNT)
      app_pads_button(app, pad, (spfx_pad_button)e->gbutton.button, e->gbutton.down);
    break;
  case SDL_EVENT_GAMEPAD_AXIS_MOTION:
    pad = app_pads_find(app, e->gaxis.which);
    if (pad && e->gaxis.axis < SPFX_PAD_AXIS_COUNT) {
      bool vertical = e->gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY || e->gaxis.axis == SDL_GAMEPAD_AXIS_RIGHTY;
      float value = (float)e->gaxis.value / 32767.0f;
      app_pads_axis(app, pad, (spfx_pad_axis)e->gaxis.axis, vertical ? -value : value);
    }
    break;
  default: return;
  }
  app->stale = true;
}

void app_window_follow(spfx_app *app) {
  if (!app_window_refresh(app)) return;
  app_ui_resize(app);
  take_kind(app, SPFX_EVENT_WINDOW_RESIZED, NULL);
}

void app_events_take(spfx_app *app) {
  if (app->desc.headless) return;
  app->pumping = true;
  SDL_PumpEvents();
  app->pumping = false;

  // Closing the last window asks twice, once for the window and once for the program.
  bool close = false;
  SDL_Event e;
  while (SDL_PeepEvents(&e, 1, SDL_GETEVENT, SDL_EVENT_FIRST, SDL_EVENT_LAST) > 0) {
    if (e.type == SDL_EVENT_QUIT) {
      close = true;
      continue;
    }
    if (!app->window.handle) continue;
    if (e.type == SDL_EVENT_SYSTEM_THEME_CHANGED) app->system.changed = true;
    SDL_Window *window = SDL_GetWindowFromEvent(&e);
    if (window == app->window.handle)
      take(app, &e, &close);
    else if (!window)
      take_pad(app, &e);
  }
  app_prefs_refresh(app);
  app_window_follow(app);
  if (close) take_kind(app, SPFX_EVENT_CLOSE_REQUESTED, NULL);
}
