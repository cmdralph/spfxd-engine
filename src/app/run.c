// spfx_run: the command line, the loop, and saving a picture.
#include "app/app.h"

#include <SDL3/SDL.h>
#define SDL_MAIN_HANDLED
#include <SDL3/SDL_main.h>
#include <spfx/math.h>
#include <stdlib.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#define CAPTURE_WAIT_MS 60000 // For a project that has everything to import first.
#define DESC_PROPERTY   "spfx.run.desc"

typedef struct options {
  const char *capture;
  int ticks;
  bool scaled;
} options;

// ---- The command line ----

static bool refuse(const spfx_app_desc *desc, const char *arg, const char *hint) {
  bas_report(desc->diag, (spfx_diag){.severity = SPFX_ERROR, .code = "app.bad-option", .hint = hint},
             "The option \"%s\" makes no sense.", arg);
  return false;
}

static bool read_graphics(const char *name, spfx_graphics *out) {
  static const char *const names[] = {"auto", "metal", "vulkan", "opengl", "opengles"};
  for (int i = 0; i < BAS_COUNT(names); i++)
    if (!strcmp(name, names[i])) {
      *out = (spfx_graphics)i;
      return true;
    }
  return false;
}

// The text after "--name=", or NULL.
static const char *value_of(const char *arg, const char *name) {
  size_t length = strlen(name);
  return strncmp(arg, name, length) == 0 ? arg + length : NULL;
}

// What it doesn't know may be the game's own, and is left alone.
static bool read_options(int argc, char **argv, spfx_app_desc *desc, options *out) {
  *out = (options){.ticks = -1};
  for (int i = 1; i < argc && argv[i]; i++) {
    const char *arg = argv[i], *value;
    if ((value = value_of(arg, "--graphics="))) {
      if (!read_graphics(value, &desc->graphics))
        return refuse(desc, arg, "Use --graphics=metal, vulkan, opengl or opengles.");
    } else if ((value = value_of(arg, "--scene="))) {
      desc->scene = value;
    } else if ((value = value_of(arg, "--capture="))) {
      if (!*value) return refuse(desc, arg, "Name the picture's file: --capture=picture.bmp");
      out->capture = value;
    } else if ((value = value_of(arg, "--ticks="))) {
      char *end;
      long ticks = strtol(value, &end, 10);
      if (!*value || *end || ticks < 0 || ticks > 100000000)
        return refuse(desc, arg, "Give a number of ticks, such as --ticks=60.");
      out->ticks = (int)ticks;
    } else if ((value = value_of(arg, "--scale="))) {
      char *end;
      double scale = strtod(value, &end);
      if (!*value || *end || !(scale >= (double)APP_LEAST_SCALE && scale <= (double)APP_MOST_SCALE))
        return refuse(desc, arg, "Give a number from 0.5 to 4, such as --scale=2.");
      desc->scale = (float)scale;
      out->scaled = true;
    }
  }
  if (out->ticks >= 0 && !out->capture)
    return refuse(desc, "--ticks", "It says when --capture=FILE.bmp takes its picture, so give both.");
  if (out->scaled && !out->capture)
    return refuse(desc, "--scale", "It's for the picture that --capture=FILE.bmp takes, so give both.");
  if (out->ticks < 0) out->ticks = 1;
  return true;
}

// ---- Saving a picture ----

typedef struct shot {
  spfx_diag_sink diag;
  const char *path;
  bool done, saved;
} shot;

static void save_shot(void *user, const uint8_t *rgba, int width, int height) {
  shot *s = user;
  s->done = true;
  if (!rgba) {
    bas_report(s->diag,
               (spfx_diag){.severity = SPFX_ERROR,
                           .code = "app.no-picture",
                           .hint = "Pictures need graphics, so don't run the program headless."},
               "There is no picture to save.");
    return;
  }
  // Without alpha: what's on screen is opaque, and many viewers show anything else wrongly.
  SDL_Surface *all =
      SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_RGBA32, (void *)(uintptr_t)rgba, width * 4);
  SDL_Surface *opaque = all ? SDL_ConvertSurface(all, SDL_PIXELFORMAT_BGR24) : NULL;
  s->saved = opaque && SDL_SaveBMP(opaque, s->path);
  if (!s->saved)
    bas_report(s->diag,
               (spfx_diag){.severity = SPFX_ERROR,
                           .code = "app.picture-not-saved",
                           .hint = "Check that the folder exists and can be written to.",
                           .path = s->path},
               "The picture could not be saved: %s.", SDL_GetError());
  SDL_DestroySurface(opaque);
  SDL_DestroySurface(all);
}

// The same picture every time: time goes by in whole ticks, and nothing is drawn half loaded.
static int run_capture(spfx_app *app, const options *o) {
  app->load_all = true;
  uint64_t start = SDL_GetTicks();
  while (!app->scenes.started && SDL_GetTicks() - start < CAPTURE_WAIT_MS) {
    app_update(app, 0, false);
    SDL_Delay(1);
  }
  app->unwatched = true;
  for (int i = 0; i < o->ticks && !app->quit; i++) app_update(app, 1.0 / app->settings.tick_rate, false);
  app->unwatched = false;
  app->paused = app->show_latest = true;
  // Pictures are asked for when they're first drawn, so some arrive only now.
  start = SDL_GetTicks();
  do {
    app->stale = true;
    app_update(app, 0, false);
  } while ((app->arriving || app->scenes.waiting) && SDL_GetTicks() - start < CAPTURE_WAIT_MS);

  if (!app->scenes.started || app->scenes.waiting)
    bas_report(app->diag,
               (spfx_diag){.severity = SPFX_ERROR,
                           .code = "app.scene-late",
                           .hint = "Try again once the project has been imported.",
                           .asset = app->scenes.wanted},
               "The scene took too long to load, so there is no picture of it.");
  // Whatever else is wrong has been reported. A picture without part of the scene could pass for the result.
  if (!app_scenes_complete(app)) return 1;

  shot s = {.diag = app->diag, .path = o->capture};
  spfx_app_capture(app, save_shot, &s);
  start = SDL_GetTicks();
  while (!s.done && SDL_GetTicks() - start < CAPTURE_WAIT_MS) app_update(app, 0, false);
  if (!s.done) app_captures_drop(app);
  return s.saved ? 0 : 1;
}

// ---- The loop ----

static void rest(spfx_app *app) {
  uint64_t ns = app_rest_ns(app);
  if (!ns) return;
  if (!app->window.handle) {
    SDL_DelayNS(ns);
    return;
  }
  // Wakes up as soon as there's an event. The window may be resized during the wait too.
  app->pumping = true;
  SDL_WaitEventTimeout(NULL, (int)BAS_MAX(ns / 1000000u, 1u));
  app->pumping = false;
}

#ifdef __EMSCRIPTEN__
static void browser_frame(void *user) {
  spfx_app *app = user;
  if (app_update(app, 0, true)) return;
  emscripten_cancel_main_loop();
  spfx_app_destroy(app);
}
#endif

static int run_main(int argc, char **argv) {
  SDL_PropertiesID properties = SDL_GetGlobalProperties();
  const spfx_app_desc *given = SDL_GetPointerProperty(properties, DESC_PROPERTY, NULL);
  SDL_ClearProperty(properties, DESC_PROPERTY);
  spfx_app_desc desc = *given;
  options o;
  if (!read_options(argc, argv, &desc, &o)) return 1;
  if (o.capture) desc.hidden = true;
  spfx_app *app = spfx_app_create(&desc);
  if (!app) return 1;
  int code = 0;
  if (o.capture) {
    code = run_capture(app, &o);
  } else {
#ifdef __EMSCRIPTEN__
    // Never returns: the browser calls from here on.
    emscripten_set_main_loop_arg(browser_frame, app, 0, true);
#else
    while (app_update(app, 0, true)) rest(app);
#endif
  }
  spfx_app_destroy(app);
  return code;
}

int spfx_run(int argc, char **argv, const spfx_app_desc *desc) {
  // SDL starts the program the way each system wants, but its callback takes no pointer. SDL's own properties
  // carry it, so that there's no global here.
  if (!SDL_SetPointerProperty(SDL_GetGlobalProperties(), DESC_PROPERTY, (void *)(uintptr_t)desc)) return 1;
#ifdef _WIN32
  // The arguments of `main` are in the system's old code page. Asked for none, SDL reads them as UTF-8.
  if (argv == __argv) return SDL_RunApp(0, NULL, run_main, NULL);
#endif
  return SDL_RunApp(argc, argv, run_main, NULL);
}
