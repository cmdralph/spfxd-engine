// Chooses the backend. Kept apart from gfx.c so that tests with a recording backend link neither real one.
#include "gfx/gfx_backend.h"

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_stdinc.h>
#include <stdio.h>

static const char *const backend_names[] = {
    [GFX_AUTO] = "none", [GFX_SDL] = "SDL GPU", [GFX_GL] = "OpenGL 4.1", [GFX_GLES] = "OpenGL ES 3.0"};

#ifdef __EMSCRIPTEN__
static const gfx_backend automatic[] = {GFX_GLES};
#else
static const gfx_backend automatic[] = {GFX_SDL, GFX_GL, GFX_GLES};
#endif

// Drivers that draw on the processor, by a part of the name they give themselves. Mesa's Vulkan one,
// lavapipe, calls itself llvmpipe too.
static bool is_software(const char *device_name) {
  static const char *const names[] = {
      "llvmpipe", "softpipe", "SwiftShader", "GDI Generic", "Basic Render Driver", "Software"};
  for (int i = 0; i < BAS_COUNT(names); i++)
    if (SDL_strcasestr(device_name, names[i])) return true;
  return false;
}

static void *open_backend(const gfx_desc *desc, bool hardware_only, const gfx_ops **ops, gfx_caps *caps) {
  SDL_ClearError(); // So that an old message never explains this failure.
  void *ctx = desc->backend == GFX_SDL ? gfx_sdl_open(desc, hardware_only, ops) : gfx_gl_open(desc, ops);
  if (!ctx) return NULL;
  (*ops)->get_caps(ctx, caps);
  if (!hardware_only || !is_software(caps->device_name)) return ctx;
  (*ops)->destroy(ctx);
  return NULL;
}

gfx_device *gfx_create(const gfx_desc *desc) {
  bool any = desc->backend == GFX_AUTO;
  const gfx_backend *tried = any ? automatic : &desc->backend;
  int count = any ? BAS_COUNT(automatic) : 1;
  char reasons[1024] = "";
  size_t used = 0;
  // Linux often has a Vulkan driver that draws on the processor. It must not win over a graphics card that
  // only has OpenGL, so the first round takes graphics cards only. Who names a backend gets any driver.
  for (int round = any ? 0 : 1; round < 2; round++) {
    bool hardware_only = round == 0;
    for (int i = 0; i < count; i++) {
      gfx_desc d = *desc;
      d.backend = tried[i];
      if ((unsigned)d.backend > GFX_GLES) break;
      const gfx_ops *ops = NULL;
      gfx_caps caps = {0};
      void *ctx = open_backend(&d, hardware_only, &ops, &caps);
      if (ctx) {
        if (is_software(caps.device_name))
          bas_report(
              desc->diag,
              (spfx_diag){.severity = SPFX_NOTE,
                          .code = "gfx.software-driver",
                          .hint = "If the computer has a graphics card, install or update its driver."},
              "The processor draws the graphics (%s), which is slow.", caps.device_name);
        return gfx_create_with(&d, ops, ctx);
      }
      if (hardware_only) continue; // The second round tries it again and says why it fails.
      const char *reason = SDL_GetError();
      int wrote = snprintf(reasons + used, sizeof reasons - used, "%s%s: %s", used ? "; " : "",
                           backend_names[d.backend], reason[0] ? reason : "no reason given");
      if (wrote > 0) used = BAS_MIN(used + (size_t)wrote, sizeof reasons - 1);
    }
  }
  bas_report(desc->diag,
             (spfx_diag){.severity = SPFX_ERROR,
                         .code = "gfx.no-device",
                         .hint = "Update the graphics driver, or use a computer with Metal, Vulkan or OpenGL "
                                 "4.1."},
             "Graphics could not be started. %s.", used ? reasons : "The backend asked for is unknown");
  return NULL;
}
