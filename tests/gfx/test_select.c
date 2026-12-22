// Which driver a game gets. The two real backends are replaced here by recording ones, so that this test can
// play any computer.
#include "gfx/recording.h"
#include "test.h"

#include <SDL3/SDL_error.h>
#include <stdlib.h>

// The names of the drivers that would start, or NULL.
typedef struct computer {
  const char *vulkan_card, *vulkan, *gl, *es;
} computer;

static struct {
  computer has;
  char tried[256]; // One word per attempt.
  int open, notes, errors;
  char code[64], message[2048];
  bool hint;
} state;

static void destroy(void *ctx) {
  state.open--;
  recording_ops.destroy(ctx);
  free(ctx);
}

static void *start(const char *attempt, const char *driver, gfx_backend backend, const gfx_ops **ops) {
  static gfx_ops closing;
  size_t used = strlen(state.tried);
  snprintf(state.tried + used, sizeof state.tried - used, "%s%s", used ? " " : "", attempt);
  if (!driver) {
    SDL_SetError("no driver for %s", attempt);
    return NULL;
  }
  closing = recording_ops;
  closing.destroy = destroy;
  recording *r = malloc(sizeof *r);
  if (!r) abort();
  recording_init(r);
  r->caps.backend = backend;
  snprintf(r->caps.device_name, sizeof r->caps.device_name, "%s", driver);
  state.open++;
  *ops = &closing;
  return r;
}

void *gfx_sdl_open(const gfx_desc *desc, bool hardware_only, const gfx_ops **ops) {
  CHECK_INT(desc->backend, GFX_SDL);
  return hardware_only ? start("sdl-card", state.has.vulkan_card, GFX_SDL, ops)
                       : start("sdl", state.has.vulkan, GFX_SDL, ops);
}

void *gfx_gl_open(const gfx_desc *desc, const gfx_ops **ops) {
  return desc->backend == GFX_GL ? start("gl", state.has.gl, GFX_GL, ops)
                                 : start("es", state.has.es, GFX_GLES, ops);
}

static void take_diag(void *user, const spfx_diag *diag) {
  (void)user;
  if (diag->severity == SPFX_NOTE) state.notes++;
  if (diag->severity == SPFX_ERROR) state.errors++;
  snprintf(state.code, sizeof state.code, "%s", diag->code);
  snprintf(state.message, sizeof state.message, "%s", diag->message);
  state.hint = diag->hint != NULL;
}

// Starts graphics on that computer and closes them again. Returns the backend, or GFX_AUTO if none started.
static gfx_backend play(computer has, gfx_backend wanted) {
  memset(&state, 0, sizeof state);
  state.has = has;
  gfx_device *gfx = gfx_create(&(gfx_desc){.backend = wanted, .diag = {take_diag, NULL}});
  CHECK_INT(state.open, gfx ? 1 : 0); // Drivers that were passed over are closed.
  gfx_backend got = gfx ? gfx_get_caps(gfx)->backend : GFX_AUTO;
  gfx_destroy(gfx);
  CHECK_INT(state.open, 0);
  return got;
}

static const char lavapipe[] = "llvmpipe (LLVM 17.0.6, 256 bits)";

TEST(a_card_with_vulkan_is_taken_at_once) {
  computer c = {.vulkan_card = "AMD Radeon RX 580", .vulkan = "AMD Radeon RX 580", .gl = "AMD Radeon RX 580"};
  CHECK_INT(play(c, GFX_AUTO), GFX_SDL);
  CHECK_STR(state.tried, "sdl-card");
  CHECK_INT(state.notes + state.errors, 0);
}

TEST(a_card_with_opengl_wins_over_software_vulkan) {
  computer c = {.vulkan = lavapipe, .gl = "Mesa Intel(R) HD Graphics 3000 (SNB GT2)", .es = lavapipe};
  CHECK_INT(play(c, GFX_AUTO), GFX_GL);
  CHECK_STR(state.tried, "sdl-card gl");
  CHECK_INT(state.notes + state.errors, 0);
}

TEST(a_card_with_only_opengl_es_wins_over_software) {
  computer c = {.vulkan = lavapipe, .gl = lavapipe, .es = "V3D 4.2"};
  CHECK_INT(play(c, GFX_AUTO), GFX_GLES);
  CHECK_STR(state.tried, "sdl-card gl es");
  CHECK_INT(state.notes + state.errors, 0);
}

TEST(without_a_card_whatever_starts_is_taken_with_a_note) {
  CHECK_INT(play((computer){.vulkan = lavapipe, .gl = lavapipe, .es = lavapipe}, GFX_AUTO), GFX_SDL);
  CHECK_STR(state.tried, "sdl-card gl es sdl");
  CHECK_INT(state.notes, 1);
  CHECK_INT(state.errors, 0);
  CHECK_STR(state.code, "gfx.software-driver");
  CHECK(strstr(state.message, lavapipe) != NULL);
  CHECK(state.hint);

  CHECK_INT(play((computer){.gl = "softpipe"}, GFX_AUTO), GFX_GL);
  CHECK_STR(state.tried, "sdl-card gl es sdl gl");
  CHECK_INT(state.notes, 1);
  CHECK_INT(state.errors, 0);
}

TEST(a_named_backend_takes_any_driver) {
  computer c = {.vulkan = lavapipe, .gl = lavapipe, .es = lavapipe};
  static const char *const tried[] = {[GFX_SDL] = "sdl", [GFX_GL] = "gl", [GFX_GLES] = "es"};
  for (gfx_backend b = GFX_SDL; b <= GFX_GLES; b++) {
    CHECK_INT(play(c, b), b);
    CHECK_STR(state.tried, tried[b]);
    CHECK_INT(state.notes, 1);
  }
  // It never turns to another one.
  c.vulkan = NULL;
  CHECK_INT(play(c, GFX_SDL), GFX_AUTO);
  CHECK_STR(state.tried, "sdl");
  CHECK_STR(state.message, "Graphics could not be started. SDL GPU: no driver for sdl.");
}

TEST(no_driver_at_all_is_one_error_with_every_reason) {
  CHECK_INT(play((computer){0}, GFX_AUTO), GFX_AUTO);
  CHECK_INT(state.errors, 1);
  CHECK_INT(state.notes, 0);
  CHECK_STR(state.code, "gfx.no-device");
  CHECK_STR(state.message, "Graphics could not be started. SDL GPU: no driver for sdl; OpenGL 4.1: no driver "
                           "for gl; OpenGL ES 3.0: no driver for es.");
}

TEST(software_drivers_are_known_by_name) {
  static const struct {
    const char *name;
    bool software;
  } drivers[] = {{"llvmpipe (LLVM 15.0.7, 128 bits)", true},
                 {"softpipe", true},
                 {"Google SwiftShader", true},
                 {"SwiftShader Device (Subzero)", true},
                 {"GDI Generic", true},
                 {"D3D12 (Microsoft Basic Render Driver)", true},
                 {"Apple Software Renderer", true},
                 {"zink Vulkan 1.3(llvmpipe (LLVM 17.0.6, 256 bits) (MESA_LLVMPIPE))", true},
                 {"Apple M1 Pro", false},
                 {"NVIDIA GeForce GTX 480/PCIe/SSE2", false},
                 {"Mesa DRI Intel(R) HD Graphics 4000 (IVB GT2)", false},
                 {"AMD CEDAR (DRM 2.50.0 / 6.1.0, LLVM 15.0.6)", false},
                 {"NV92", false}};
  for (int i = 0; i < BAS_COUNT(drivers); i++) {
    CHECK_INT(play((computer){.gl = drivers[i].name}, GFX_GL), GFX_GL);
    if (state.notes != drivers[i].software)
      test_fail(__FILE__, __LINE__, "%s was taken for the wrong kind", drivers[i].name);
  }
}
