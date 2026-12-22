// Chooses the backend. Kept apart from gfx.c so that tests with a recording backend link neither real one.
#include "gfx/gfx_backend.h"

#include <SDL3/SDL_error.h>
#include <stdio.h>

static const char *const backend_names[] = {
    [GFX_AUTO] = "none", [GFX_SDL] = "SDL GPU", [GFX_GL] = "OpenGL 4.1", [GFX_GLES] = "OpenGL ES 3.0"};

#ifdef __EMSCRIPTEN__
static const gfx_backend automatic[] = {GFX_GLES};
#else
static const gfx_backend automatic[] = {GFX_SDL, GFX_GL, GFX_GLES};
#endif

gfx_device *gfx_create(const gfx_desc *desc) {
  bool any = desc->backend == GFX_AUTO;
  const gfx_backend *tried = any ? automatic : &desc->backend;
  int count = any ? BAS_COUNT(automatic) : 1;
  char reasons[1024] = "";
  size_t used = 0;
  for (int i = 0; i < count; i++) {
    gfx_desc d = *desc;
    d.backend = tried[i];
    if ((unsigned)d.backend > GFX_GLES) break;
    const gfx_ops *ops = NULL;
    SDL_ClearError(); // So that an old message never explains this failure.
    void *ctx = d.backend == GFX_SDL ? gfx_sdl_open(&d, &ops) : gfx_gl_open(&d, &ops);
    if (ctx) return gfx_create_with(&d, ops, ctx);
    const char *reason = SDL_GetError();
    int wrote = snprintf(reasons + used, sizeof reasons - used, "%s%s: %s", used ? "; " : "",
                         backend_names[d.backend], reason[0] ? reason : "no reason given");
    if (wrote > 0) used = BAS_MIN(used + (size_t)wrote, sizeof reasons - 1);
  }
  bas_report(desc->diag,
             (spfx_diag){.severity = SPFX_ERROR,
                         .code = "gfx.no-device",
                         .hint = "Update the graphics driver, or use a computer with Metal, Vulkan or OpenGL "
                                 "4.1."},
             "Graphics could not be started. %s.", used ? reasons : "The backend asked for is unknown");
  return NULL;
}
