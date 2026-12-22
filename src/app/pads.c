// Gamepads. A game sees all of them as one; the UI sees directions and two buttons.
#include "app/app.h"

#include <SDL3/SDL.h>
#include <spfx/math.h>

// How long a direction is held before the UI's focus moves again, and between moves after that. Seconds.
#define NAV_FIRST_DELAY 0.4
#define NAV_NEXT_DELAY  0.1

static bool feed_nav(spfx_app *app, spfx_ui_nav nav, bool repeat) {
  if (!app->ui.screen.id || nav == SPFX_UI_NAV_NONE) return false;
  spfx_ui_event event = {.type = SPFX_UI_EVENT_NAV, .nav = (uint8_t)nav, .repeat = repeat};
  return spfx_ui_feed(app->ui.ui, app->ui.screen, &event);
}

static spfx_ui_nav nav_of_button(spfx_pad_button button) {
  switch (button) {
  case SPFX_PAD_SOUTH: return SPFX_UI_NAV_ACCEPT;
  case SPFX_PAD_EAST: return SPFX_UI_NAV_CANCEL;
  case SPFX_PAD_START: return SPFX_UI_NAV_MENU;
  case SPFX_PAD_LEFT_SHOULDER: return SPFX_UI_NAV_PREV;
  case SPFX_PAD_RIGHT_SHOULDER: return SPFX_UI_NAV_NEXT;
  case SPFX_PAD_DPAD_UP: return SPFX_UI_NAV_UP;
  case SPFX_PAD_DPAD_DOWN: return SPFX_UI_NAV_DOWN;
  case SPFX_PAD_DPAD_LEFT: return SPFX_UI_NAV_LEFT;
  case SPFX_PAD_DPAD_RIGHT: return SPFX_UI_NAV_RIGHT;
  default: return SPFX_UI_NAV_NONE;
  }
}

static bool is_direction(spfx_ui_nav nav) {
  return nav >= SPFX_UI_NAV_UP && nav <= SPFX_UI_NAV_RIGHT;
}

static void hold_nav(spfx_app *app, spfx_ui_nav nav) {
  app->input.nav = nav;
  app->input.nav_again = app->clock + NAV_FIRST_DELAY;
}

void app_pads_nav(spfx_app *app) {
  app_input *in = &app->input;
  if (in->nav == SPFX_UI_NAV_NONE || app->clock < in->nav_again) return;
  in->nav_again = app->clock + NAV_NEXT_DELAY;
  feed_nav(app, in->nav, true);
}

// ---- Buttons ----

static bool any_holds(const app_input *in, spfx_pad_button button) {
  for (int i = 0; i <= APP_MAX_PADS; i++)
    if (in->pads[i].buttons[button]) return true;
  return false;
}

void app_pads_button(spfx_app *app, app_pad *pad, spfx_pad_button button, bool down) {
  app_input *in = &app->input;
  if (pad->buttons[button] == down) return;
  bool before = any_holds(in, button);
  pad->buttons[button] = down;
  bool after = any_holds(in, button);
  if (before == after) return; // Another pad holds it too.

  spfx_ui_nav nav = nav_of_button(button);
  if (after && feed_nav(app, nav, false)) {
    in->ui_pad[button] = true;
    if (is_direction(nav)) hold_nav(app, nav);
    return;
  }
  if (!after && in->ui_pad[button]) {
    in->ui_pad[button] = false;
    if (in->nav == nav) in->nav = SPFX_UI_NAV_NONE;
    return;
  }
  app_press_set(&in->pad[button], after);
  app_actions_refresh(app);
  spfx_event event = {.kind = after ? SPFX_EVENT_PAD_DOWN : SPFX_EVENT_PAD_UP, .pad_button = button};
  app_input_tell(app, &event);
}

// ---- Sticks and triggers ----

// Nothing within a circle around the middle, then rising from 0 so that slow movement stays possible.
static spfx_vec2 past_dead_zone(float x, float y) {
  spfx_vec2 v = {x, y};
  float length = spfx_vec2_length(v);
  if (!(length > APP_STICK_DEAD)) return SPFX_VEC2(0, 0);
  float wanted = spfx_min((length - APP_STICK_DEAD) / (1.0f - APP_STICK_DEAD), 1.0f);
  return spfx_vec2_scale(v, wanted / length);
}

static spfx_ui_nav nav_of_stick(spfx_vec2 v) {
  if (fabsf(v.x) < APP_AXIS_PRESS && fabsf(v.y) < APP_AXIS_PRESS) return SPFX_UI_NAV_NONE;
  if (fabsf(v.x) > fabsf(v.y)) return v.x > 0 ? SPFX_UI_NAV_RIGHT : SPFX_UI_NAV_LEFT;
  return v.y > 0 ? SPFX_UI_NAV_UP : SPFX_UI_NAV_DOWN;
}

void app_pads_axis(spfx_app *app, app_pad *pad, spfx_pad_axis axis, float value) {
  app_input *in = &app->input;
  pad->axes[axis] = isfinite(value) ? spfx_clamp(value, -1, 1) : 0;

  // The stick or trigger that's moved furthest counts.
  spfx_vec2 sticks[2] = {{0, 0}, {0, 0}};
  float triggers[2] = {0, 0};
  for (int i = 0; i <= APP_MAX_PADS; i++) {
    const float *a = in->pads[i].axes;
    for (int k = 0; k < 2; k++) {
      spfx_vec2 v = past_dead_zone(a[SPFX_PAD_LEFT_X + 2 * k], a[SPFX_PAD_LEFT_Y + 2 * k]);
      if (spfx_vec2_length(v) > spfx_vec2_length(sticks[k])) sticks[k] = v;
      triggers[k] = spfx_max(triggers[k], a[SPFX_PAD_LEFT_TRIGGER + k]);
    }
  }

  spfx_ui_nav nav = nav_of_stick(sticks[0]);
  bool centred = sticks[0].x == 0 && sticks[0].y == 0;
  if (in->ui_stick && centred) {
    in->ui_stick = false;
    in->nav = SPFX_UI_NAV_NONE;
  } else if (in->ui_stick && nav != in->nav) {
    feed_nav(app, nav, false);
    hold_nav(app, nav);
  } else if (!in->ui_stick && in->stick_nav == SPFX_UI_NAV_NONE && feed_nav(app, nav, false)) {
    // Offered when it's pushed far enough to mean a direction. A push the game got stays the game's.
    in->ui_stick = true;
    hold_nav(app, nav);
  }
  in->stick_nav = nav;
  if (in->ui_stick) sticks[0] = SPFX_VEC2(0, 0);

  const float now[SPFX_PAD_AXIS_COUNT] = {sticks[0].x, sticks[0].y, sticks[1].x,
                                          sticks[1].y, triggers[0], triggers[1]};
  if (!memcmp(in->axes, now, sizeof(now))) return;
  memcpy(in->axes, now, sizeof(now));
  app_actions_refresh(app);
}

// ---- Coming and going ----

app_pad *app_pads_find(spfx_app *app, uint32_t id) {
  for (int i = 0; id && i < APP_MAX_PADS; i++)
    if (app->input.pads[i].id == id) return &app->input.pads[i];
  return NULL;
}

void app_pads_open(spfx_app *app, uint32_t id) {
  if (app_pads_find(app, id)) return;
  for (int i = 0; i < APP_MAX_PADS; i++) {
    app_pad *pad = &app->input.pads[i];
    if (pad->id) continue;
    SDL_Gamepad *handle = SDL_OpenGamepad(id);
    if (handle) *pad = (app_pad){.id = id, .handle = handle};
    return; // One that can't be opened, or a ninth, is left alone.
  }
}

void app_pads_close(spfx_app *app, uint32_t id) {
  app_pad *pad = app_pads_find(app, id);
  if (!pad) return;
  for (int i = 0; i < SPFX_PAD_BUTTON_COUNT; i++) app_pads_button(app, pad, (spfx_pad_button)i, false);
  for (int i = 0; i < SPFX_PAD_AXIS_COUNT; i++) app_pads_axis(app, pad, (spfx_pad_axis)i, 0);
  SDL_CloseGamepad(pad->handle);
  *pad = (app_pad){0};
}

bool spfx_pad_held(const spfx_app *app, spfx_pad_button button) {
  return (unsigned)button < SPFX_PAD_BUTTON_COUNT && app->input.pad[button].held;
}

float spfx_pad_axis_value(const spfx_app *app, spfx_pad_axis axis) {
  return (unsigned)axis < SPFX_PAD_AXIS_COUNT ? app->input.axes[axis] : 0.0f;
}
