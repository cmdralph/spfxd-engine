// A world whose memory is counted and whose diagnostics are kept, for the storage tests.
#ifndef CORE_FIXTURE_H
#define CORE_FIXTURE_H

#include "test.h"
#include "world/wld_internal.h"
#include <spfx/sprite.h>

#include <stdlib.h>

// Release builds record no lines, and then every mistake of a kind counts as the same one. These tests tell
// mistakes apart by their lines, so they always pass them.
#undef SPFX_SITE
#define SPFX_SITE __FILE__, __LINE__

typedef struct core {
  spfx_world *w;
  long long bytes; // Outstanding.
  int calls;       // Allocations and growths; giving memory back is not counted.
  int told;
  char code[64], message[1024], hint[256], path[256];
  int line;
  spfx_id object;
} core;

static inline void *core_heap(void *user, void *ptr, size_t old_size, size_t new_size) {
  core *c = user;
  c->bytes += (long long)new_size - (long long)old_size;
  if (!new_size) {
    free(ptr);
    return NULL;
  }
  c->calls++;
  return realloc(ptr, new_size);
}

static inline void core_diag(void *user, const spfx_diag *diag) {
  core *c = user;
  c->told++;
  snprintf(c->code, sizeof(c->code), "%s", diag->code);
  snprintf(c->message, sizeof(c->message), "%s", diag->message);
  snprintf(c->hint, sizeof(c->hint), "%s", diag->hint ? diag->hint : "");
  snprintf(c->path, sizeof(c->path), "%s", diag->path ? diag->path : "");
  c->line = diag->line;
  c->object = diag->object;
}

static inline spfx_allocator core_allocator(core *c) {
  return (spfx_allocator){core_heap, c};
}
static inline spfx_diag_sink core_sink(core *c) {
  return (spfx_diag_sink){core_diag, c};
}

static inline void core_open(core *c) {
  *c = (core){0};
  c->w = spfx_world_create(&(spfx_world_desc){.allocator = core_allocator(c), .diag = core_sink(c)});
}

// Every test ends here, so every test also proves that nothing leaks.
static inline void core_close(core *c) {
  spfx_world_destroy(c->w);
  CHECK_INT(c->bytes, 0);
}

static inline void core_tick(core *c) {
  spfx_world_tick_begin(c->w);
  spfx_world_tick_end(c->w);
}

// True if exactly one diagnostic of this code came since the last call.
static inline bool core_told(core *c, const char *code) {
  bool ok = c->told == 1 && strcmp(c->code, code) == 0;
  if (!ok) printf("    %d diagnostics, the last: %s: %s\n", c->told, c->code, c->message);
  c->told = 0;
  return ok;
}

// The same numbers in every run.
static inline uint32_t core_random(uint32_t *state, uint32_t below) {
  *state = *state * 1664525u + 1013904223u;
  return (uint32_t)(((uint64_t)*state * below) >> 32);
}

#endif
