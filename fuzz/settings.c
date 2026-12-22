// A project's settings, as they lie in a game's pack. Whatever is accepted must be safe to use without
// another look.
#include "app/app.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

static void count_report(void *user, const spfx_diag *diag) {
  if (!diag->code || !diag->message || !diag->message[0]) __builtin_trap();
  ++*(int *)user;
}

static int codes(uint8_t kind) {
  switch (kind) {
  case SPFX_BIND_KEY: return SPFX_KEY_COUNT;
  case SPFX_BIND_BUTTON: return SPFX_BUTTON_COUNT;
  case SPFX_BIND_PAD_BUTTON: return SPFX_PAD_BUTTON_COUNT;
  case SPFX_BIND_PAD_AXIS: return SPFX_PAD_AXIS_COUNT;
  default: return 0;
  }
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  int reports = 0;
  app_settings s;
  bool ok = app_settings_read((spfx_bytes){data, size}, (spfx_allocator){0},
                              (spfx_diag_sink){count_report, &reports}, &s);
  if (ok != (reports == 0) || ok != (s.bytes != NULL)) __builtin_trap();
  if (strlen(s.name) > size || s.width <= 0 || s.height <= 0) __builtin_trap();
  if (!(s.tick_rate > 0) || !(s.pixels_per_unit > 0)) __builtin_trap();
  for (uint32_t i = 0; i < s.action_count; i++) {
    if (!strlen(s.strings + s.actions[i].name)) __builtin_trap();
    for (uint32_t k = 0; k < s.actions[i].binding_count; k++) {
      const spfx_settings_binding *b = &s.bindings[s.actions[i].first_binding + k];
      if (b->code >= codes(b->kind)) __builtin_trap();
    }
  }
  app_settings_free(&s);
  return 0;
}
