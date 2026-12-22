// Runs a test on every graphics backend of this machine:
//
//   TEST(something) {
//     for (gpu_test g = {0}; gpu_next(&g);) {
//       ... g.gfx ... (`continue` to give up on one backend, never `break` or `return`)
//     }
//   }
//
// Which backends: the environment variable SPFX_GPU_TESTS names them, comma separated, from "metal",
// "vulkan", "gl" (OpenGL 4.1) and "es" (OpenGL ES 3.0). "none" skips the tests, for machines without any
// driver. When it is not set, every backend the build supports is meant: metal and gl on macOS, vulkan and gl
// on Windows, vulkan, gl and es on Linux. Each one that is meant must start, or the test fails.
//
// Every diagnostic must be expected with gpu_expect. Pictures of failed comparisons go to a folder for each
// backend inside SPFX_TEST_OUTPUT. No window becomes visible and the test never takes the focus.
#ifndef SPFX_TEST_GPU_BACKENDS_H
#define SPFX_TEST_GPU_BACKENDS_H

#include "gfx/gfx.h"
#include "test.h"

#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_stdinc.h>
#include <stdlib.h>

typedef struct gpu_test {
  gfx_device *gfx;
  const char *name; // Such as "metal".
  int next;
  int diag_count;
  char diag_code[64], diag_message[2048]; // Of the last one.
  int allocations;                        // Calls that asked the device's allocator for memory.
} gpu_test;

static inline void *gpu_alloc(void *user, void *ptr, size_t old_size, size_t new_size) {
  (void)old_size;
  if (!new_size) {
    free(ptr);
    return NULL;
  }
  ((gpu_test *)user)->allocations++;
  return realloc(ptr, new_size);
}

static inline void gpu_take_diag(void *user, const spfx_diag *diag) {
  gpu_test *g = user;
  if (diag->severity != SPFX_ERROR) return; // Drivers chat.
  g->diag_count++;
  snprintf(g->diag_code, sizeof g->diag_code, "%s", diag->code);
  snprintf(g->diag_message, sizeof g->diag_message, "%s", diag->message);
}

// Fails the test unless exactly one diagnostic, with this code, came since the last call.
static inline void gpu_expect(gpu_test *g, const char *code) {
  if (g->diag_count != 1 || strcmp(g->diag_code, code) != 0)
    test_fail(__FILE__, __LINE__, "%s: expected one %s, got %d, the last being %s: %s", g->name, code,
              g->diag_count, g->diag_code, g->diag_message);
  g->diag_count = 0;
}

static inline bool gpu_named(const char *list, const char *name) {
  size_t length = strlen(name);
  for (const char *at = list; at; at = strchr(at, ',') ? strchr(at, ',') + 1 : NULL)
    if (!strncmp(at, name, length) && (at[length] == ',' || !at[length])) return true;
  return false;
}

// A misspelt name would quietly leave a backend untested.
static inline void gpu_check_names(const char *list) {
  for (const char *at = list; at; at = strchr(at, ',') ? strchr(at, ',') + 1 : NULL) {
    int length = (int)strcspn(at, ",");
    char name[16];
    snprintf(name, sizeof name, "%.*s", length, at);
    if (length >= (int)sizeof name || !length || !gpu_named("metal,vulkan,gl,es,none", name))
      test_fail(__FILE__, __LINE__, "SPFX_GPU_TESTS=\"%s\": \"%.*s\" is no backend.", list, length, at);
  }
}

// Closes the device of the last round and opens the next one. False when all are done.
static inline bool gpu_next(gpu_test *g) {
  static const struct {
    const char *name;
    gfx_backend backend;
    spfx_shader_target target;
  } all[] = {{"metal", GFX_SDL, SPFX_SHADER_TARGET_MSL},
             {"vulkan", GFX_SDL, SPFX_SHADER_TARGET_SPIRV},
             {"gl", GFX_GL, SPFX_SHADER_TARGET_GLSL410},
             {"es", GFX_GLES, SPFX_SHADER_TARGET_ESSL300}};
#if defined(__APPLE__)
  const char *meant = "metal,gl";
#elif defined(_WIN32)
  const char *meant = "vulkan,gl";
#else
  const char *meant = "vulkan,gl,es";
#endif
  const char *chosen = getenv("SPFX_GPU_TESTS");
  if (chosen && chosen[0]) meant = chosen;
  if (g->gfx) {
    if (gfx_lost(g->gfx)) test_fail(__FILE__, __LINE__, "%s: the device was lost.", g->name);
    gfx_destroy(g->gfx);
    g->gfx = NULL;
    if (g->diag_count)
      test_fail(__FILE__, __LINE__, "%s: unexpected %s: %s", g->name, g->diag_code, g->diag_message);
  } else if (!g->next) {
    gpu_check_names(meant);
  }
  while (g->next < 4) {
    int i = g->next++;
    if (!gpu_named(meant, all[i].name)) continue;
    *g = (gpu_test){.name = all[i].name, .next = g->next};
    SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1"); // No icon in the Dock, and the focus stays where it is.
    SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
    // A mistake that only SDL notices must end the test instead of opening a dialog.
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "SDL_ASSERT", "abort", true);
    const char *output = getenv("SPFX_TEST_OUTPUT"); // SDL's environment is a copy, so this stays the same.
    if (output && output[0]) {
      char folder[1024];
      snprintf(folder, sizeof folder, "%s/%s", output, g->name);
      SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "SPFX_TEST_OUTPUT", folder, true);
    }
    g->gfx = gfx_create(&(gfx_desc){
        .backend = all[i].backend, .debug = true, .allocator = {gpu_alloc, g}, .diag = {gpu_take_diag, g}});
    if (!g->gfx) {
      test_fail(__FILE__, __LINE__, "%s did not start: %s", g->name, g->diag_message);
      continue;
    }
    if (gfx_get_caps(g->gfx)->shader_target == all[i].target) return true;
    test_fail(__FILE__, __LINE__, "This system has no %s: another driver started.", g->name);
    gfx_destroy(g->gfx);
    g->gfx = NULL;
  }
  return false;
}

// Loads the plain variant of a container that spfx_shaders cooked into the test: gen/test_shaders.h.
static inline gfx_shader gpu_shader(gpu_test *g, const char *name, const void *bytes, size_t size) {
  gfx_container container;
  gfx_shader_desc desc;
  if (!gfx_container_open(bytes, size, (spfx_diag_sink){gpu_take_diag, g}, &container) ||
      !gfx_container_variant(&container, SPFX_SHADER_GEOMETRY_CUSTOM, SPFX_SHADER_PASS_COLOR, 0,
                             gfx_get_caps(g->gfx)->shader_target, &desc)) {
    test_fail(__FILE__, __LINE__, "%s: the shader %s has no code for this backend.", g->name, name);
    return (gfx_shader){0};
  }
  desc.name = name;
  return gfx_shader_create(g->gfx, &desc);
}

#endif
