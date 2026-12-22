// A context with one surface and its own clock, for driving the toolkit without a window. Tests look at dumps
// and at what the program's build function was told.
#ifndef UI_FIXTURE_H
#define UI_FIXTURE_H

#include "test.h"
#include "ui/internal.h"

typedef struct ui_fixture {
  spfx_ui *ui;
  spfx_ui_surface surface;
  uint64_t now;   // Nanoseconds. ui_step moves it on by 16 ms.
  int reports;    // Diagnostics so far.
  char code[64];  // Of the last one.
  char text[512]; // Its message.
  int64_t live_bytes;
  int allocations; // Calls that asked for memory.
  char dump[32768];
  size_t dump_length;
} ui_fixture;

// Opens a surface of `width` by `height` points at one pixel per point.
void ui_fixture_open(ui_fixture *f, float width, float height, spfx_ui_build_fn build, void *user);
void ui_fixture_open_with(ui_fixture *f, const spfx_ui_desc *desc, const spfx_ui_surface_desc *surface);
// Destroys it and checks that all memory came back.
void ui_fixture_close(ui_fixture *f);
spfx_ui_update_result ui_step(ui_fixture *f);
const char *ui_dump_of(ui_fixture *f);
ui_surface *ui_inner(ui_fixture *f);
spfx_rect ui_rect_at(ui_fixture *f, const char *path);
spfx_ui_id ui_id_at(ui_fixture *f, const char *path);

bool ui_feed_pointer(ui_fixture *f, spfx_ui_event_type type, float x, float y);
bool ui_feed_key(ui_fixture *f, uint32_t key, uint8_t mods);
bool ui_feed_nav(ui_fixture *f, spfx_ui_nav nav);
bool ui_feed_text(ui_fixture *f, const char *text);
void ui_click(ui_fixture *f, float x, float y); // Press and release, without an update.

#define UI_BOX(...) (&(spfx_ui_box){__VA_ARGS__})

#define CHECK_RECT(r, x_, y_, w_, h_)                                                                        \
  do {                                                                                                       \
    spfx_rect r_ = (r);                                                                                      \
    CHECK_NEAR(r_.x, x_, 0.01);                                                                              \
    CHECK_NEAR(r_.y, y_, 0.01);                                                                              \
    CHECK_NEAR(r_.w, w_, 0.01);                                                                              \
    CHECK_NEAR(r_.h, h_, 0.01);                                                                              \
  } while (0)

#endif
