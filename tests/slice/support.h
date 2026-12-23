// The sample project, copied where a test may change it, and everything it had to say.
#ifndef TEST_SLICE_SUPPORT_H
#define TEST_SLICE_SUPPORT_H

#include "test.h"

#include "../../examples/lantern_c/lantern.h"

#include <spfx/spfx.h>
#include <spfx/tools/project.h>
#include <spfx/tools/script.h>

#define SAMPLE_ROOT "examples/lantern"
#define MOST_HEARD  64
// The longest that something may take on the busiest machine: importing the project, or a change on disk
// arriving. The tests go on as soon as it has happened.
#define WAIT_MS 30000

typedef struct heard {
  spfx_severity severity;
  char code[48], path[160], message[400];
  int line;
} heard;

typedef struct slice {
  char folder[1024]; // A fresh folder of this test's own.
  char root[1100];   // The copy of the sample inside it.
  char user[1100];   // Where its cache goes.
  heard all[MOST_HEARD];
  int count; // Diagnostics of any severity, also those past MOST_HEARD.
  spfx_project *project;
} slice;

spfx_diag_sink slice_sink(slice *s);
// Copies the sample into SPFX_TEST_OUTPUT/slice/<name>, emptied first. False, failing the test, if it can't.
bool slice_copy(slice *s, const char *name);
// Opens the copy. watch: follow changes made on disk. False, failing the test, if it doesn't open.
bool slice_open(slice *s, bool watch);
void slice_close(slice *s);
// How many diagnostics came that are as bad as `worst` or worse, and the first one with this code, or NULL.
int slice_count(const slice *s, spfx_severity worst);
const heard *slice_find(const slice *s, const char *code);
// Fails the test, printing them, if anything was said besides the sample's one deliberate warning.
void slice_expect_only_the_sign(const slice *s);
void slice_print(const slice *s);
// Replaces `from` by `to` in a file of the copy. False, failing the test, if `from` isn't there once.
bool slice_edit(slice *s, const char *file, const char *from, const char *to);

// ---- The plain C program, driven by hand ----

typedef struct game {
  slice files;
  spfx_app *app;
  spfx_world *world;
  spfx_id fox_script;
} game;

// The graphics this run tests, as SPFX_GPU_TESTS chooses them (tests/gpu_backends.h). False when done.
typedef struct backend {
  spfx_graphics graphics;
  const char *name;
  int next;
} backend;
bool backend_next(backend *b);

// Runs the C program's app over the already copied project in g->files, opening it if it isn't open, and
// waits until the first scene plays. SPFX_GRAPHICS_AUTO with headless false draws hidden on the best API.
bool game_run(game *g, spfx_graphics graphics, bool headless);
// A fresh copy of the sample, then game_run.
bool game_start(game *g, const char *name, spfx_graphics graphics, bool headless);
void game_close(game *g);
// Runs that many ticks, one update each.
void game_ticks(game *g, int ticks);
// The entity at a path such as "Level/Gate"; fails the test if there is none.
spfx_entity game_find(game *g, const char *path);
spfx_vec3 game_position(game *g, const char *path);
// A number or a yes/no field of the fox's script.
double game_fox(game *g, const char *field);
void game_set_fox(game *g, const char *field, double number);
// Puts the fox's feet somewhere, at rest, and lets the camera settle there.
void game_put_fox(game *g, float x, float y);
// The next picture, as RGBA8 top row first. Free with SDL_free. NULL, failing the test, if none came.
uint8_t *game_picture(game *g, int *width, int *height);

#endif
