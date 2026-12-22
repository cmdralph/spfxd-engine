// A graphics backend for tests that draws nothing. It writes down what gfx.c asks for and fails the test when
// gfx.c breaks a promise of gfx_backend.h, such as writing inside a pass or using a destroyed object.
//
//   recording r;
//   gfx_device *gfx = recording_open(&r);
//   ... CHECK_STR(r.log, "buffer_create #1 vertices 64\n");
//   recording_close(&r); // Also checks that every object was destroyed.
//
// Tests of other folders include "gfx/recording.c" in one of their files.
#ifndef SPFX_TEST_RECORDING_H
#define SPFX_TEST_RECORDING_H

#include "gfx/gfx_backend.h"

typedef struct recording {
  gfx_device *gfx;
  // One line per call: its name in gfx_ops, then what matters. Objects are numbered from 1 as they are made.
  char log[32768];
  size_t log_used;

  // Set these to make the backend fail.
  const char *fail; // The gfx_ops member that fails from now on, or NULL.
  bool minimised;   // Windows have no image.

  // The diagnostics filed since the last recording_clear.
  int diag_count;
  char diag_code[64], diag_message[1024]; // Of the last one.
  bool diag_hint;

  int allocations; // Calls that asked the device's allocator for memory.

  // The backend's own state.
  gfx_caps caps;
  int next_object, live_objects;
  bool in_frame, in_pass, lost;
  uint32_t width, height; // Of the pass.
  uint32_t window_width, window_height;
} recording;

// Its context is a recording.
extern const gfx_ops recording_ops;

// Change the caps between recording_init and recording_start to test other devices.
void recording_init(recording *r);
gfx_device *recording_start(recording *r);
gfx_device *recording_open(recording *r); // Both.
void recording_close(recording *r);
// Forgets the log, the diagnostics and the allocation count.
void recording_clear(recording *r);
int recording_count(const recording *r, const char *text); // How often it is in the log.

#endif
