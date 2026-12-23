// A small project held in memory, and an app that runs it and writes down what happens.
#ifndef TEST_APP_SUPPORT_H
#define TEST_APP_SUPPORT_H

#include "assets/support.h"

#include <spfx/app.h>
#include <spfx/app_ui.h>
#include <spfx/math.h>
#include <spfx/render.h>

enum {
  SETTINGS = 50,
  FIRST_SCENE = 51,  // "scenes/first.scene": "First", "Camera", "Picture" (a sprite) and "Model" (a mesh).
  SECOND_SCENE = 52, // "scenes/second.scene": "Second" and nothing else.
  SAMPLE_SCENE = 53, // "scenes/sample.scene": a lit sprite beside a textured cube, to be looked at.
  PICTURE = 60,
  MODEL = 61,
  MATERIAL = 62,
  CUBE = 63,
  CUBE_MATERIAL = 64
};

typedef struct play play;
typedef struct play_hooks { // Called after the play's own notes.
  void (*start)(play *p);
  void (*event)(play *p, const spfx_event *event);
  void (*tick)(play *p);
  void (*frame)(play *p);
} play_hooks;

struct play {
  spfx_app *app;
  fake *source;
  heap heap;
  reports reports;
  play_hooks hooks;
  int starts, ticks, frames, stops;
  int events[SPFX_EVENT_CLOSE_REQUESTED + 1];
  float frame_seconds; // All that `frame` was told.
  char log[4096];      // One letter per call: s, e, t, f, x.
  size_t log_used;
  int count; // For the test's own use.
};

// The project's settings payload. Its actions: "jump" (space, south button, left mouse button), "left" (A,
// left stick), "right" (D, left stick), "down" (S), "up" (W) and "fire", which is bound to nothing.
blob settings_payload(uint32_t tick_rate, uint64_t start_scene);
void play_put_settings(play *p, uint32_t tick_rate, uint64_t start_scene);
fake_item *play_item(play *p, uint64_t id);

// The callbacks, project, heap and reports. Change what the test needs before play_start.
spfx_app_desc play_prepare(play *p);
void play_start(play *p, const spfx_app_desc *desc);
void play_open(play *p); // Headless, at 60 ticks per second, with the first scene.
// Checks that all memory came back and that nothing was reported beyond what the test expected.
void play_close(play *p);
void play_expect(play *p, const char *code); // Exactly one report since the last time, with this code.

void send_key(play *p, spfx_key key, bool down);
void send_button(play *p, spfx_button button, bool down, float x, float y);

// Goes through the graphics APIs this build supports, chosen as in tests/gpu_backends.h.
typedef struct graphics_test {
  spfx_graphics graphics;
  const char *name;
  int next;
} graphics_test;
bool graphics_next(graphics_test *g);
// A hidden app on that API. False, failing the test, if it didn't start.
bool play_open_hidden(play *p, const graphics_test *g);

#endif
