#include "ui_fixture.h"

#include <stdlib.h>

static void *count_memory(void *user, void *ptr, size_t old_size, size_t new_size) {
  ui_fixture *f = user;
  f->live_bytes += (int64_t)new_size - (int64_t)(ptr ? old_size : 0);
  if (new_size) f->allocations++;
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  return heap.fn(heap.user, ptr, old_size, new_size);
}

static void hear(void *user, const spfx_diag *diag) {
  ui_fixture *f = user;
  f->reports++;
  snprintf(f->code, sizeof(f->code), "%s", diag->code);
  snprintf(f->text, sizeof(f->text), "%s", diag->message);
}

void ui_fixture_open_with(ui_fixture *f, const spfx_ui_desc *desc, const spfx_ui_surface_desc *surface) {
  *f = (ui_fixture){.now = 1000000000};
  spfx_ui_desc d = *desc;
  d.allocator = (spfx_allocator){count_memory, f};
  d.diag = (spfx_diag_sink){hear, f};
  d.bundled_fonts_only = true;
  f->ui = spfx_ui_create(&d);
  if (!f->ui) {
    test_fail(__FILE__, __LINE__, "The context couldn't be made.");
    exit(1);
  }
  f->surface = spfx_ui_surface_create(f->ui, surface);
}

void ui_fixture_open(ui_fixture *f, float width, float height, spfx_ui_build_fn build, void *user) {
  ui_fixture_open_with(
      f, &(spfx_ui_desc){0},
      &(spfx_ui_surface_desc){.width = width, .height = height, .build = build, .user = user});
}

void ui_fixture_close(ui_fixture *f) {
  spfx_ui_destroy(f->ui);
  CHECK_INT(f->live_bytes, 0);
}

spfx_ui_update_result ui_step(ui_fixture *f) {
  f->now += 16000000;
  return spfx_ui_update(f->ui, f->now);
}

static void append(void *user, const char *bytes, size_t length) {
  ui_fixture *f = user;
  if (length > sizeof(f->dump) - 1 - f->dump_length) length = sizeof(f->dump) - 1 - f->dump_length;
  memcpy(f->dump + f->dump_length, bytes, length);
  f->dump_length += length;
  f->dump[f->dump_length] = 0;
}

const char *ui_dump_of(ui_fixture *f) {
  f->dump_length = 0;
  f->dump[0] = 0;
  spfx_ui_dump(f->ui, f->surface, append, f);
  return f->dump;
}

ui_surface *ui_inner(ui_fixture *f) {
  return ui_surface_of(f->ui, f->surface);
}

spfx_ui_id ui_id_at(ui_fixture *f, const char *path) {
  spfx_ui_id id = spfx_ui_find(f->ui, f->surface, path);
  if (!id.id) test_fail(__FILE__, __LINE__, "There is no box \"%s\" in\n%s", path, ui_dump_of(f));
  return id;
}

spfx_rect ui_rect_at(ui_fixture *f, const char *path) {
  return spfx_ui_rect_of(f->ui, ui_id_at(f, path));
}

bool ui_feed_pointer(ui_fixture *f, spfx_ui_event_type type, float x, float y) {
  return spfx_ui_feed(f->ui, f->surface, &(spfx_ui_event){.type = (uint8_t)type, .x = x, .y = y});
}

void ui_click(ui_fixture *f, float x, float y) {
  ui_feed_pointer(f, SPFX_UI_EVENT_POINTER_DOWN, x, y);
  ui_feed_pointer(f, SPFX_UI_EVENT_POINTER_UP, x, y);
}

bool ui_feed_key(ui_fixture *f, uint32_t key, uint8_t mods) {
  return spfx_ui_feed(f->ui, f->surface,
                      &(spfx_ui_event){.type = SPFX_UI_EVENT_KEY_DOWN, .key = key, .mods = mods});
}

bool ui_feed_nav(ui_fixture *f, spfx_ui_nav nav) {
  return spfx_ui_feed(f->ui, f->surface, &(spfx_ui_event){.type = SPFX_UI_EVENT_NAV, .nav = (uint8_t)nav});
}

bool ui_feed_text(ui_fixture *f, const char *text) {
  return spfx_ui_feed(f->ui, f->surface, &(spfx_ui_event){.type = SPFX_UI_EVENT_TEXT, .text = text});
}
