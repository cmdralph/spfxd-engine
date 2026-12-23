// What the tests of the controls share: acting like a person, one update at a time, and reading what came
// out.
#ifndef UI_WIDGETS_HELPERS_H
#define UI_WIDGETS_HELPERS_H

#include "../ui/ui_fixture.h"
#include "test.h"

#define SEES(f, what)                                                                                        \
  do {                                                                                                       \
    if (!strstr(ui_dump_of(f), what))                                                                        \
      test_fail(__FILE__, __LINE__, "\"%s\" is not in\n%s", what, (f)->dump);                                \
  } while (0)
#define LACKS(f, what)                                                                                       \
  do {                                                                                                       \
    if (strstr(ui_dump_of(f), what)) test_fail(__FILE__, __LINE__, "\"%s\" is in\n%s", what, (f)->dump);     \
  } while (0)

// The phases that edit controls reported, a word per build that had any: B began, C changed, K committed,
// X cancelled, E Enter was pressed.
typedef struct story {
  char text[256];
} story;

static inline void note(story *s, uint32_t flags) {
  if (!flags) return;
  size_t at = strlen(s->text);
  if (at + 7 >= sizeof(s->text)) return;
  if (at) s->text[at++] = ' ';
  if (flags & SPFX_UI_EDIT_BEGAN) s->text[at++] = 'B';
  if (flags & SPFX_UI_EDIT_CHANGED) s->text[at++] = 'C';
  if (flags & SPFX_UI_EDIT_COMMITTED) s->text[at++] = 'K';
  if (flags & SPFX_UI_EDIT_CANCELLED) s->text[at++] = 'X';
  if (flags & SPFX_UI_EDIT_ENTERED) s->text[at++] = 'E';
  s->text[at] = 0;
}

static inline void settle(ui_fixture *f) {
  ui_step(f);
  ui_step(f);
}

static inline void press(ui_fixture *f, uint32_t key, uint8_t mods) {
  ui_feed_key(f, key, mods);
  spfx_ui_feed(f->ui, f->surface, &(spfx_ui_event){.type = SPFX_UI_EVENT_KEY_UP, .key = key, .mods = mods});
  ui_step(f);
}

static inline void nav(ui_fixture *f, spfx_ui_nav direction) {
  ui_feed_nav(f, direction);
  ui_step(f);
}

static inline void write_text(ui_fixture *f, const char *text) {
  ui_feed_text(f, text);
  ui_step(f);
}

static inline void paste(ui_fixture *f, const char *text) {
  spfx_ui_feed(f->ui, f->surface, &(spfx_ui_event){.type = SPFX_UI_EVENT_PASTE, .text = text});
  ui_step(f);
}

static inline spfx_vec2 middle_of(ui_fixture *f, const char *path) {
  spfx_rect r = ui_rect_at(f, path);
  return (spfx_vec2){r.x + r.w / 2, r.y + r.h / 2};
}

static inline void pointer(ui_fixture *f, spfx_ui_event_type type, float x, float y) {
  ui_feed_pointer(f, type, x, y);
  ui_step(f);
}

static inline void click_at(ui_fixture *f, float x, float y) {
  pointer(f, SPFX_UI_EVENT_POINTER_MOVE, x, y);
  ui_click(f, x, y);
  settle(f);
}

static inline void click(ui_fixture *f, const char *path) {
  spfx_vec2 p = middle_of(f, path);
  click_at(f, p.x, p.y);
}

static inline void secondary_click(ui_fixture *f, float x, float y) {
  pointer(f, SPFX_UI_EVENT_POINTER_MOVE, x, y);
  spfx_ui_feed(f->ui, f->surface,
               &(spfx_ui_event){.type = SPFX_UI_EVENT_POINTER_DOWN, .button = 1, .x = x, .y = y});
  spfx_ui_feed(f->ui, f->surface,
               &(spfx_ui_event){.type = SPFX_UI_EVENT_POINTER_UP, .button = 1, .x = x, .y = y});
  settle(f);
}

static inline bool act(ui_fixture *f, const char *path, spfx_ui_action action, const char *value) {
  bool done = spfx_ui_perform(f->ui, f->surface, ui_id_at(f, path), action, value);
  settle(f);
  return done;
}

static inline void wait_ms(ui_fixture *f, uint64_t ms) {
  f->now += ms * 1000000;
  settle(f);
}

static inline int count_of(ui_fixture *f, const char *what) {
  int n = 0;
  for (const char *at = ui_dump_of(f); (at = strstr(at, what)) != NULL; at += strlen(what)) n++;
  return n;
}

#endif
