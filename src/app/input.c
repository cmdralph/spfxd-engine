// Keys and pointer: who gets an event, what is held, and what changed since the last tick and frame.
//
// A press goes to the UI or to the game, and its release goes to the same one. The UI hears of every event,
// so that it can keep its own books, but the game only hears of what the UI didn't take.
#include "app/app.h"

#include <SDL3/SDL_gamepad.h>
#include <spfx/math.h>

void app_press_set(app_press *p, bool held) {
  if (p->held == held) return;
  p->held = held;
  uint8_t *tick = held ? &p->tick_downs : &p->tick_ups, *frame = held ? &p->frame_downs : &p->frame_ups;
  if (*tick < UINT8_MAX) ++*tick;
  if (*frame < UINT8_MAX) ++*frame;
}

void app_input_init(spfx_app *app) {
  bas_map_init(&app->input.action_names, app->allocator);
  bas_map_init(&app->input.unknown, app->allocator);
}

static void free_early(spfx_app *app, const spfx_event *event) {
  if (event->text) bas_free(app->allocator, (void *)(uintptr_t)event->text, strlen(event->text) + 1);
}

void app_input_free(spfx_app *app) {
  app_input *in = &app->input;
  for (int i = 0; i < APP_MAX_PADS; i++)
    if (in->pads[i].id) SDL_CloseGamepad(in->pads[i].handle); // The game has stopped and hears of nothing.
  BAS_ARRAY_FREE(app->allocator, &in->actions);
  for (int i = 0; i < in->early.count; i++) free_early(app, &in->early.items[i]);
  BAS_ARRAY_FREE(app->allocator, &in->early);
  BAS_ARRAY_FREE(app->allocator, &in->sent);
  BAS_ARRAY_FREE(app->allocator, &in->texts);
  bas_map_free(&in->action_names);
  bas_map_free(&in->unknown);
}

// ---- Passing on ----

static void keep(spfx_app *app, const spfx_event *event) {
  app_input *in = &app->input;
  switch (event->kind) {
  case SPFX_EVENT_WINDOW_RESIZED:
  case SPFX_EVENT_FOCUS_GAINED:
  case SPFX_EVENT_FOCUS_LOST:
  case SPFX_EVENT_CLOSE_REQUESTED: return; // Over by then. How the window is now can be asked.
  default: break;
  }
  spfx_event *last = in->early.count ? &in->early.items[in->early.count - 1] : NULL;
  if (last && event->kind == SPFX_EVENT_POINTER_MOVE && last->kind == event->kind) {
    last->position = event->position;
    last->delta = spfx_vec2_add(last->delta, event->delta);
    return;
  }
  spfx_event kept = *event;
  if (event->text) {
    size_t size = strlen(event->text) + 1;
    char *text = bas_alloc(app->allocator, size);
    memcpy(text, event->text, size);
    kept.text = text;
  }
  BAS_PUSH(app->allocator, &in->early, kept);
}

void app_input_tell(spfx_app *app, const spfx_event *event) {
  if (!app->desc.event) return;
  if (app->scenes.started)
    app->desc.event(app, app->state, event);
  else
    keep(app, event);
}

void app_input_tell_early(spfx_app *app) {
  app_input *in = &app->input;
  for (int i = 0; i < in->early.count; i++) {
    app->desc.event(app, app->state, &in->early.items[i]);
    free_early(app, &in->early.items[i]);
  }
  BAS_ARRAY_FREE(app->allocator, &in->early);
}

static bool tell_ui(spfx_app *app, const app_event *e) {
  if (!app->ui.ui) return false;
  const spfx_event *event = &e->event;
  spfx_ui_event out = {.mods = e->mods,
                       .clicks = e->clicks,
                       .touch = e->touch,
                       .repeat = event->repeat,
                       .key = e->ui_key,
                       .button = (uint8_t)event->button,
                       .x = event->position.x,
                       .y = event->position.y,
                       .dx = event->delta.x,
                       .dy = event->delta.y,
                       .text = event->text,
                       .sel_start = e->sel_start,
                       .sel_length = e->sel_length};
  switch (event->kind) {
  case SPFX_EVENT_NONE: out.type = (uint8_t)e->ui_only; break;
  case SPFX_EVENT_KEY_DOWN: out.type = SPFX_UI_EVENT_KEY_DOWN; break;
  case SPFX_EVENT_KEY_UP: out.type = SPFX_UI_EVENT_KEY_UP; break;
  case SPFX_EVENT_BUTTON_DOWN: out.type = SPFX_UI_EVENT_POINTER_DOWN; break;
  case SPFX_EVENT_BUTTON_UP: out.type = SPFX_UI_EVENT_POINTER_UP; break;
  case SPFX_EVENT_POINTER_MOVE: out.type = SPFX_UI_EVENT_POINTER_MOVE; break;
  case SPFX_EVENT_WHEEL:
    out.type = SPFX_UI_EVENT_SCROLL;
    out.dy = -out.dy; // The UI counts down the page.
    break;
  case SPFX_EVENT_TEXT: out.type = SPFX_UI_EVENT_TEXT; break;
  case SPFX_EVENT_FOCUS_LOST: out.type = SPFX_UI_EVENT_FOCUS_LOST; break;
  default: return false;
  }
  if (out.type == SPFX_UI_EVENT_NONE) return false;
  bool key = out.type == SPFX_UI_EVENT_KEY_DOWN || out.type == SPFX_UI_EVENT_KEY_UP;
  // The UI has no name for modifiers, the number pad and dead keys, but typing takes them.
  if (key && !out.key) return app_ui_typing(app);
  if (event->kind == SPFX_EVENT_BUTTON_DOWN || event->kind == SPFX_EVENT_BUTTON_UP)
    if (event->button > SPFX_BUTTON_MIDDLE) return false;
  return app_ui_feed(app, &out);
}

static bool any_button_held(const app_input *in) {
  for (int i = 0; i < SPFX_BUTTON_COUNT; i++)
    if (in->buttons[i].held) return true;
  return false;
}

static void take_press(spfx_app *app, const app_event *e, app_press *press, bool down, bool taken) {
  if (down) {
    if (taken) return;
    if (press->held && !e->event.repeat) return; // The system said it twice.
    if (!press->held && e->event.repeat) return; // The press went to the UI.
  } else if (!press->held) {
    return; // So did this one.
  }
  app_press_set(press, down);
  app_actions_refresh(app);
  app_input_tell(app, &e->event);
}

static void take_close(spfx_app *app, const spfx_event *event) {
  app->keep_open = false;
  app_input_tell(app, event);
  if (!app->keep_open) app->quit = true;
}

void app_input_take(spfx_app *app, const app_event *e) {
  app_input *in = &app->input;
  const spfx_event *event = &e->event;
  app->stale = true;
  switch (event->kind) {
  case SPFX_EVENT_KEY_DOWN:
  case SPFX_EVENT_KEY_UP:
    if ((unsigned)event->key >= SPFX_KEY_COUNT || event->key == SPFX_KEY_NONE) return;
    take_press(app, e, &in->keys[event->key], event->kind == SPFX_EVENT_KEY_DOWN, tell_ui(app, e));
    break;
  case SPFX_EVENT_BUTTON_DOWN:
  case SPFX_EVENT_BUTTON_UP:
    if ((unsigned)event->button >= SPFX_BUTTON_COUNT) return;
    if (event->kind == SPFX_EVENT_BUTTON_DOWN)
      in->down |= 1u << event->button;
    else
      in->down &= ~(1u << event->button);
    in->pointer = event->position;
    take_press(app, e, &in->buttons[event->button], event->kind == SPFX_EVENT_BUTTON_DOWN, tell_ui(app, e));
    break;
  case SPFX_EVENT_POINTER_MOVE:
    in->pointer = event->position;
    // A drag that began in the game goes on over the UI.
    if (!tell_ui(app, e) || any_button_held(in)) app_input_tell(app, event);
    break;
  case SPFX_EVENT_WHEEL:
  case SPFX_EVENT_TEXT:
    if (!tell_ui(app, e)) app_input_tell(app, event);
    break;
  case SPFX_EVENT_PAD_DOWN:
  case SPFX_EVENT_PAD_UP:
    if ((unsigned)event->pad_button < SPFX_PAD_BUTTON_COUNT)
      app_pads_button(app, &in->pads[APP_MAX_PADS], event->pad_button, event->kind == SPFX_EVENT_PAD_DOWN);
    break;
  case SPFX_EVENT_FOCUS_LOST:
    tell_ui(app, e);
    app_input_tell(app, event); // First, so that it can be told from letting go: a drag is given up.
    app_input_release_all(app);
    break;
  case SPFX_EVENT_CLOSE_REQUESTED: take_close(app, event); break;
  case SPFX_EVENT_WINDOW_RESIZED:
  case SPFX_EVENT_FOCUS_GAINED:
  case SPFX_EVENT_FILE_DROPPED: app_input_tell(app, event); break;
  case SPFX_EVENT_NONE: tell_ui(app, e); break;
  }
}

void app_input_release_all(spfx_app *app) {
  app_input *in = &app->input;
  for (int i = 0; i < SPFX_KEY_COUNT; i++)
    if (in->keys[i].held)
      take_press(app, &(app_event){.event = {.kind = SPFX_EVENT_KEY_UP, .key = (spfx_key)i}}, &in->keys[i],
                 false, false);
  for (int i = 0; i < SPFX_BUTTON_COUNT; i++)
    if (in->buttons[i].held)
      take_press(
          app,
          &(app_event){
              .event = {.kind = SPFX_EVENT_BUTTON_UP, .button = (spfx_button)i, .position = in->pointer}},
          &in->buttons[i], false, false);
  for (int p = 0; p <= APP_MAX_PADS; p++) {
    for (int i = 0; i < SPFX_PAD_BUTTON_COUNT; i++)
      app_pads_button(app, &in->pads[p], (spfx_pad_button)i, false);
    for (int i = 0; i < SPFX_PAD_AXIS_COUNT; i++) app_pads_axis(app, &in->pads[p], (spfx_pad_axis)i, 0);
  }
  for (int i = 0; i < in->actions.count; i++) in->actions.items[i].sent = false;
  in->mods = 0;
  in->down = 0;
  app_actions_refresh(app);
}

// ---- Since the last tick and frame ----

static void seen(app_press *press, int count, bool frame) {
  for (int i = 0; i < count; i++) {
    if (frame)
      press[i].frame_downs = press[i].frame_ups = 0;
    else
      press[i].tick_downs = press[i].tick_ups = 0;
  }
}

static void all_seen(app_input *in, bool frame) {
  seen(in->keys, SPFX_KEY_COUNT, frame);
  seen(in->buttons, SPFX_BUTTON_COUNT, frame);
  seen(in->pad, SPFX_PAD_BUTTON_COUNT, frame);
  for (int i = 0; i < in->actions.count; i++) seen(&in->actions.items[i].press, 1, frame);
}

void app_input_tick_done(spfx_app *app) {
  all_seen(&app->input, false);
}

void app_input_frame_done(spfx_app *app) {
  all_seen(&app->input, true);
}

static bool pressed(const spfx_app *app, const app_press *press) {
  return app->phase == APP_FRAME ? press->frame_downs : press->tick_downs;
}

bool spfx_key_held(const spfx_app *app, spfx_key key) {
  return (unsigned)key < SPFX_KEY_COUNT && app->input.keys[key].held;
}

bool spfx_key_pressed(const spfx_app *app, spfx_key key) {
  return (unsigned)key < SPFX_KEY_COUNT && pressed(app, &app->input.keys[key]);
}

bool spfx_button_held(const spfx_app *app, spfx_button button) {
  return (unsigned)button < SPFX_BUTTON_COUNT && app->input.buttons[button].held;
}

bool spfx_button_pressed(const spfx_app *app, spfx_button button) {
  return (unsigned)button < SPFX_BUTTON_COUNT && pressed(app, &app->input.buttons[button]);
}

spfx_vec2 spfx_pointer(const spfx_app *app) {
  return app->input.pointer;
}

void spfx_event_keep_open(spfx_app *app) {
  app->keep_open = true;
}

// ---- Sending ----
// What is sent waits for the next tick or update, whichever comes first. So a tick that sends something sees
// it in the tick after, whether or not both belong to one update, and nothing arrives in the middle of one.

uint32_t app_ui_key(spfx_key key) {
  if (key >= SPFX_KEY_A && key <= SPFX_KEY_Z) return (uint32_t)('a' + (key - SPFX_KEY_A));
  if (key >= SPFX_KEY_1 && key < SPFX_KEY_0) return (uint32_t)('1' + (key - SPFX_KEY_1));
  if (key >= SPFX_KEY_F1 && key <= SPFX_KEY_F12) return SPFX_UI_KEY_F1 + (uint32_t)(key - SPFX_KEY_F1);
  switch (key) {
  case SPFX_KEY_0: return '0';
  case SPFX_KEY_SPACE: return ' ';
  case SPFX_KEY_MINUS: return '-';
  case SPFX_KEY_EQUALS: return '=';
  case SPFX_KEY_LEFT_BRACKET: return '[';
  case SPFX_KEY_RIGHT_BRACKET: return ']';
  case SPFX_KEY_BACKSLASH: return '\\';
  case SPFX_KEY_SEMICOLON: return ';';
  case SPFX_KEY_APOSTROPHE: return '\'';
  case SPFX_KEY_GRAVE: return '`';
  case SPFX_KEY_COMMA: return ',';
  case SPFX_KEY_PERIOD: return '.';
  case SPFX_KEY_SLASH: return '/';
  case SPFX_KEY_ENTER:
  case SPFX_KEY_PAD_ENTER: return SPFX_UI_KEY_ENTER;
  case SPFX_KEY_ESCAPE: return SPFX_UI_KEY_ESCAPE;
  case SPFX_KEY_BACKSPACE: return SPFX_UI_KEY_BACKSPACE;
  case SPFX_KEY_DELETE: return SPFX_UI_KEY_DELETE;
  case SPFX_KEY_TAB: return SPFX_UI_KEY_TAB;
  case SPFX_KEY_LEFT: return SPFX_UI_KEY_LEFT;
  case SPFX_KEY_RIGHT: return SPFX_UI_KEY_RIGHT;
  case SPFX_KEY_UP: return SPFX_UI_KEY_UP;
  case SPFX_KEY_DOWN: return SPFX_UI_KEY_DOWN;
  case SPFX_KEY_HOME: return SPFX_UI_KEY_HOME;
  case SPFX_KEY_END: return SPFX_UI_KEY_END;
  case SPFX_KEY_PAGE_UP: return SPFX_UI_KEY_PAGE_UP;
  case SPFX_KEY_PAGE_DOWN: return SPFX_UI_KEY_PAGE_DOWN;
  default: return 0;
  }
}

static uint8_t mod_of(spfx_key key) {
#ifdef __APPLE__
  const uint8_t ctrl = SPFX_UI_MOD_CTRL, super = SPFX_UI_MOD_SUPER | SPFX_UI_MOD_PRIMARY;
#else
  const uint8_t ctrl = SPFX_UI_MOD_CTRL | SPFX_UI_MOD_PRIMARY, super = SPFX_UI_MOD_SUPER;
#endif
  switch (key) {
  case SPFX_KEY_LEFT_SHIFT:
  case SPFX_KEY_RIGHT_SHIFT: return SPFX_UI_MOD_SHIFT;
  case SPFX_KEY_LEFT_CTRL:
  case SPFX_KEY_RIGHT_CTRL: return ctrl;
  case SPFX_KEY_LEFT_ALT:
  case SPFX_KEY_RIGHT_ALT: return SPFX_UI_MOD_ALT;
  case SPFX_KEY_LEFT_SUPER:
  case SPFX_KEY_RIGHT_SUPER: return super;
  default: return 0;
  }
}

void spfx_input_send(spfx_app *app, const spfx_event *event) {
  app_input *in = &app->input;
  app_sent sent = {
      .event = {.event = *event, .clicks = 1, .sel_start = -1, .sel_length = -1}, .text = -1, .action = -1};
  sent.event.event.text = NULL;
  if (event->text) {
    int size = (int)strlen(event->text) + 1;
    sent.text = in->texts.count;
    BAS_RESERVE(app->allocator, &in->texts, in->texts.count + size);
    memcpy(in->texts.items + in->texts.count, event->text, (size_t)size);
    in->texts.count += size;
  }
  BAS_PUSH(app->allocator, &in->sent, sent);
}

void spfx_action_send(spfx_app *app, const char *action, bool down) {
  int index = app_action_find(app, action);
  if (index >= 0)
    BAS_PUSH(app->allocator, &app->input.sent, (app_sent){.text = -1, .action = index, .down = down});
}

void app_input_take_sent(spfx_app *app) {
  app_input *in = &app->input;
  // What handlers send meanwhile goes to the back and waits for the next time.
  for (int left = in->sent.count - in->sent_next; left > 0; left--) {
    app_sent sent = in->sent.items[in->sent_next++];
    if (sent.action >= 0) {
      in->actions.items[sent.action].sent = sent.down;
      app_actions_refresh(app);
      continue;
    }
    app_event *e = &sent.event;
    // A handler may send text and move the buffer, so this one can't stay in it.
    char *text = NULL;
    size_t size = 0;
    if (sent.text >= 0) {
      size = strlen(in->texts.items + sent.text) + 1;
      text = bas_alloc(app->allocator, size);
      memcpy(text, in->texts.items + sent.text, size);
      e->event.text = text;
    }
    if (e->event.kind == SPFX_EVENT_KEY_DOWN) in->mods |= mod_of(e->event.key);
    if (e->event.kind == SPFX_EVENT_KEY_UP) in->mods &= (uint8_t)~mod_of(e->event.key);
    e->mods = in->mods;
    e->ui_key = app_ui_key(e->event.key);
    app_input_take(app, e);
    if (text) bas_free(app->allocator, text, size);
  }
  if (in->sent_next == in->sent.count) in->sent_next = in->sent.count = in->texts.count = 0;
}
