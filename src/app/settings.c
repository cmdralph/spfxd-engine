#include "app/app.h"

#include <spfx/math.h>

#define MAX_TICK_RATE   1000u
#define MAX_WINDOW_SIDE 16384u

void app_settings_default(app_settings *out) {
  *out = (app_settings){.name = "", .width = 1280, .height = 720, .tick_rate = 60, .pixels_per_unit = 100};
}

static bool damaged(spfx_diag_sink diag, const char *what) {
  bas_report(diag,
             (spfx_diag){.severity = SPFX_ERROR,
                         .code = "app.settings-damaged",
                         .hint = "Export the game again, or save the project's settings again."},
             "The project's settings can't be read: %s.", what);
  return false;
}

// True if `count` records of `size` bytes at `offset` lie in the payload and are aligned for reading in
// place.
static bool fits(size_t payload, uint32_t offset, uint32_t count, size_t size, size_t align) {
  return offset % align == 0 && offset <= payload && (uint64_t)count * size <= payload - offset;
}

static bool binding_ok(const spfx_settings_binding *b) {
  switch (b->kind) {
  case SPFX_BIND_KEY: return !b->sign && b->code > SPFX_KEY_NONE && b->code < SPFX_KEY_COUNT;
  case SPFX_BIND_BUTTON: return !b->sign && b->code < SPFX_BUTTON_COUNT;
  case SPFX_BIND_PAD_BUTTON: return !b->sign && b->code < SPFX_PAD_BUTTON_COUNT;
  case SPFX_BIND_PAD_AXIS: return (b->sign == 1 || b->sign == -1) && b->code < SPFX_PAD_AXIS_COUNT;
  default: return false;
  }
}

// What is wrong with the payload, or NULL.
static const char *problem(const spfx_settings_payload *p, const uint8_t *bytes, size_t size) {
  if (p->action_count > SPFX_SETTINGS_MAX_ACTIONS || p->binding_count > SPFX_SETTINGS_MAX_BINDINGS)
    return "it has too many actions";
  if (!fits(size, p->strings_offset, p->strings_size, 1, 1) || !p->strings_size)
    return "its names are cut off";
  const char *strings = (const char *)bytes + p->strings_offset;
  if (strings[0] || strings[p->strings_size - 1]) return "its names have no end";
  if (!fits(size, p->actions_offset, p->action_count, sizeof(spfx_settings_action), 4) ||
      !fits(size, p->bindings_offset, p->binding_count, sizeof(spfx_settings_binding), 2))
    return "its actions are cut off";
  if (p->name >= p->strings_size || !bas_utf8_valid(bas_str(strings + p->name))) return "its name is broken";
  if (!p->window_width || p->window_width > MAX_WINDOW_SIDE || !p->window_height ||
      p->window_height > MAX_WINDOW_SIDE)
    return "the window has an impossible size";
  if (!p->tick_rate || p->tick_rate > MAX_TICK_RATE) return "the number of ticks per second is impossible";
  if (!(p->pixels_per_unit > 0.0f) || !isfinite(p->pixels_per_unit)) return "pixels per unit is impossible";
  const spfx_settings_action *actions = (const void *)(bytes + p->actions_offset);
  for (uint32_t i = 0; i < p->action_count; i++) {
    const spfx_settings_action *a = &actions[i];
    if (a->name >= p->strings_size || !strings[a->name] || !bas_utf8_valid(bas_str(strings + a->name)))
      return "an action's name is broken";
    if (a->first_binding > p->binding_count || a->binding_count > p->binding_count - a->first_binding)
      return "an action's keys are cut off";
  }
  const spfx_settings_binding *bindings = (const void *)(bytes + p->bindings_offset);
  for (uint32_t i = 0; i < p->binding_count; i++)
    if (!binding_ok(&bindings[i])) return "an action has a key that doesn't exist";
  return NULL;
}

bool app_settings_read(spfx_bytes payload, spfx_allocator allocator, spfx_diag_sink diag, app_settings *out) {
  app_settings_default(out);
  if (payload.len < sizeof(spfx_settings_payload)) return damaged(diag, "they are cut off");
  allocator = bas_allocator_or_default(allocator);
  // The copy is aligned, unlike what the source hands out.
  uint8_t *bytes = bas_alloc(allocator, payload.len);
  memcpy(bytes, payload.ptr, payload.len);
  const spfx_settings_payload *p = (const void *)bytes;
  const char *wrong = problem(p, bytes, payload.len);
  if (wrong) {
    bas_free(allocator, bytes, payload.len);
    return damaged(diag, wrong);
  }
  const char *strings = (const char *)bytes + p->strings_offset;
  *out = (app_settings){.allocator = allocator,
                        .bytes = bytes,
                        .size = payload.len,
                        .name = strings + p->name,
                        .width = (int)p->window_width,
                        .height = (int)p->window_height,
                        .tick_rate = p->tick_rate,
                        .pixels_per_unit = p->pixels_per_unit,
                        .start_scene = p->start_scene,
                        .strings = strings,
                        .actions = (const void *)(bytes + p->actions_offset),
                        .bindings = (const void *)(bytes + p->bindings_offset),
                        .action_count = p->action_count,
                        .binding_count = p->binding_count};
  return true;
}

void app_settings_free(app_settings *settings) {
  if (settings->bytes) bas_free(settings->allocator, settings->bytes, settings->size);
  app_settings_default(settings);
}
