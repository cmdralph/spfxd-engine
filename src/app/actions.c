// Named actions: what they're bound to, and how far they're pressed.
#include "app/app.h"

#include <spfx/math.h>

#include <stdio.h>

#define MAX_REPORTED 256u // Different unknown names. A script may make them up as it goes.

static uint64_t name_key(const char *name) {
  uint64_t hash = bas_hash_str(bas_str(name));
  return hash ? hash : 1;
}

static int find(const app_input *in, const char *name) {
  uint64_t index;
  if (!bas_map_get(&in->action_names, name_key(name), &index)) return -1;
  if (!strcmp(in->actions.items[index].name, name)) return (int)index;
  for (int i = 0; i < in->actions.count; i++) // Two names with one hash.
    if (!strcmp(in->actions.items[i].name, name)) return i;
  return -1;
}

void app_actions_load(spfx_app *app) {
  app_input *in = &app->input;
  const app_settings *s = &app->settings;
  app_action *fresh = BAS_NEW_ARRAY(app->allocator, app_action, s->action_count);
  for (uint32_t i = 0; i < s->action_count; i++) {
    const char *name = s->strings + s->actions[i].name;
    int old = find(in, name);
    if (old >= 0) fresh[i] = in->actions.items[old];
    fresh[i].name = name;
    fresh[i].first_binding = s->actions[i].first_binding;
    fresh[i].binding_count = s->actions[i].binding_count;
  }
  // What waits to be sent names actions by number.
  int kept = 0;
  for (int i = 0; i < in->sent.count; i++) {
    app_sent sent = in->sent.items[i];
    if (sent.action >= 0) {
      const char *name = in->actions.items[sent.action].name;
      sent.action = -1;
      for (uint32_t k = 0; k < s->action_count && sent.action < 0; k++)
        if (!strcmp(fresh[k].name, name)) sent.action = (int)k;
      if (sent.action < 0) {
        if (i < in->sent_next) in->sent_next--;
        continue;
      }
    }
    in->sent.items[kept++] = sent;
  }
  in->sent.count = kept;
  BAS_ARRAY_FREE(app->allocator, &in->actions);
  in->actions.items = fresh;
  in->actions.count = in->actions.capacity = (int)s->action_count;
  bas_map_clear(&in->action_names);
  bas_map_clear(&in->unknown);
  for (int i = in->actions.count - 1; i >= 0; i--) // The first of two equal names wins.
    bas_map_set(&in->action_names, name_key(fresh[i].name), (uint64_t)i);
  app_actions_refresh(app);
}

void app_actions_refresh(spfx_app *app) {
  app_input *in = &app->input;
  for (int i = 0; i < in->actions.count; i++) {
    app_action *a = &in->actions.items[i];
    bool held = a->sent;
    float strength = a->sent ? 1.0f : 0.0f, axis = 0;
    for (uint32_t k = 0; k < a->binding_count; k++) {
      const spfx_settings_binding *b = &app->settings.bindings[a->first_binding + k];
      bool down = false;
      switch (b->kind) {
      case SPFX_BIND_KEY: down = in->keys[b->code].held; break;
      case SPFX_BIND_BUTTON: down = in->buttons[b->code].held; break;
      case SPFX_BIND_PAD_BUTTON: down = in->pad[b->code].held; break;
      case SPFX_BIND_PAD_AXIS: axis = spfx_max(axis, in->axes[b->code] * (float)b->sign); break;
      }
      held = held || down;
    }
    if (held) strength = 1;
    a->stick_held = axis >= (a->stick_held ? APP_AXIS_RELEASE : APP_AXIS_PRESS);
    a->strength = spfx_max(strength, axis);
    app_press_set(&a->press, held || a->stick_held);
  }
}

// ---- Names that don't exist ----

// How many letters have to be changed, added or left out to get from one name to the other. Longer names than
// this are cut.
static int letters_apart(const char *a, const char *b) {
  enum { MOST = 63 };
  int row[MOST + 1], length = (int)strnlen(b, MOST);
  for (int i = 0; i <= length; i++) row[i] = i;
  for (int i = 0; i < MOST && a[i]; i++) {
    int corner = row[0];
    row[0] = i + 1;
    for (int k = 0; k < length; k++) {
      int change = corner + (a[i] != b[k]);
      corner = row[k + 1];
      row[k + 1] = BAS_MIN(change, BAS_MIN(row[k], corner) + 1);
    }
  }
  return row[length];
}

int app_action_find(spfx_app *app, const char *name) {
  app_input *in = &app->input;
  if (!name) name = "";
  int index = find(in, name);
  if (index >= 0) return index;
  uint64_t key = name_key(name);
  if (in->unknown.count >= MAX_REPORTED || bas_map_get(&in->unknown, key, NULL)) return -1;
  bas_map_set(&in->unknown, key, 1);

  const char *near = NULL;
  int nearest = BAS_MAX(2, (int)strlen(name) / 2) + 1;
  for (int i = 0; i < in->actions.count; i++) {
    int apart = letters_apart(name, in->actions.items[i].name);
    if (apart < nearest) {
      nearest = apart;
      near = in->actions.items[i].name;
    }
  }
  char hint[256] = "Add it to the project's input actions.";
  if (near) snprintf(hint, sizeof(hint), "Did you mean \"%.200s\"?", near);
  bas_report(app->diag, (spfx_diag){.severity = SPFX_ERROR, .code = "app.unknown-action", .hint = hint},
             "There's no input action called \"%s\".", name);
  return -1;
}

// ---- Asking ----

static const app_action *look_up(spfx_app *app, const char *name) {
  int index = app_action_find(app, name);
  return index < 0 ? NULL : &app->input.actions.items[index];
}

bool spfx_action_held(spfx_app *app, const char *action) {
  const app_action *a = look_up(app, action);
  return a && a->press.held;
}

bool spfx_action_pressed(spfx_app *app, const char *action) {
  const app_action *a = look_up(app, action);
  return a && (app->phase == APP_FRAME ? a->press.frame_downs : a->press.tick_downs);
}

bool spfx_action_released(spfx_app *app, const char *action) {
  const app_action *a = look_up(app, action);
  return a && (app->phase == APP_FRAME ? a->press.frame_ups : a->press.tick_ups);
}

float spfx_action_strength(spfx_app *app, const char *action) {
  const app_action *a = look_up(app, action);
  return a ? a->strength : 0.0f;
}

float spfx_action_axis(spfx_app *app, const char *negative, const char *positive) {
  return spfx_action_strength(app, positive) - spfx_action_strength(app, negative);
}

spfx_vec2 spfx_action_vector(spfx_app *app, const char *left, const char *right, const char *down,
                             const char *up) {
  spfx_vec2 v = {spfx_action_axis(app, left, right), spfx_action_axis(app, down, up)};
  return spfx_vec2_length(v) > 1.0f ? spfx_vec2_normalize(v) : v;
}
