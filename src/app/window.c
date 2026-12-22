// The window: its size in points and pixels, its state and its cursor.
#include "app/app.h"

#include <SDL3/SDL.h>

// SDL counts in window coordinates: points on a Mac, pixels on Windows and mostly on Linux. This many of them
// make a point.
static float coordinates_per_point(SDL_Window *window) {
  float scale = SDL_GetWindowDisplayScale(window), density = SDL_GetWindowPixelDensity(window);
  return scale > 0 && density > 0 ? scale / density : 1.0f;
}

static bool SDLCALL on_event(void *user, SDL_Event *event) {
  spfx_app *app = user;
  // While a window is being resized the system doesn't return from its event loop, and SDL asks for pictures
  // from inside with data1 set to 1. Everything else waits for its turn.
  if (event->type == SDL_EVENT_WINDOW_EXPOSED && event->window.data1 == 1 && app->pumping &&
      event->window.windowID == SDL_GetWindowID(app->window.handle))
    app_update_held_up(app);
  return true;
}

static bool refused(spfx_app *app) {
  bas_report(app->diag,
             (spfx_diag){.severity = SPFX_ERROR,
                         .code = "app.no-window",
                         .hint = "Check that a screen is connected and that you're logged in to a desktop."},
             "The window could not be opened: %s.", SDL_GetError());
  return false;
}

bool app_window_open(spfx_app *app) {
  app_window *w = &app->window;
  float scale = app->desc.scale != 0 ? app->desc.scale : 1;
  if (!(scale >= APP_LEAST_SCALE && scale <= APP_MOST_SCALE)) {
    bas_report(app->diag,
               (spfx_diag){.severity = SPFX_ERROR,
                           .code = "app.bad-scale",
                           .hint = "Use 1 for an ordinary screen and 2 for a sharp one."},
               "The scale must lie between %g and %g.", (double)APP_LEAST_SCALE, (double)APP_MOST_SCALE);
    return false;
  }
  w->nominal_width = app->desc.width > 0 ? app->desc.width : app->settings.width;
  w->nominal_height = app->desc.height > 0 ? app->desc.height : app->settings.height;
  if (app->desc.headless) return true;
  if (app->desc.hidden) {
    // Drawn into a picture of its own: the system gives hidden windows nothing to draw into, and this looks
    // the same on every screen.
    int most = (int)gfx_get_caps(app->gfx)->max_texture_size;
    int width = (int)BAS_MIN((float)w->nominal_width * scale + 0.5f, (float)most);
    int height = (int)BAS_MIN((float)w->nominal_height * scale + 0.5f, (float)most);
    w->info = (spfx_window_info){.width = (int)((float)width / scale + 0.5f),
                                 .height = (int)((float)height / scale + 0.5f),
                                 .pixel_width = width,
                                 .pixel_height = height,
                                 .scale = scale};
    w->visible = true;
    return true;
  }

  const char *title = app->desc.title ? app->desc.title : app->settings.name;
  SDL_WindowFlags flags =
      gfx_window_flags(app->gfx) | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN;
  w->handle = SDL_CreateWindow(title, w->nominal_width, w->nominal_height, flags);
  if (!w->handle) return refused(app);
  float k = coordinates_per_point(w->handle);
  if (k != 1.0f) {
    SDL_SetWindowSize(w->handle, (int)((float)w->nominal_width * k + 0.5f),
                      (int)((float)w->nominal_height * k + 0.5f));
    SDL_SetWindowPosition(w->handle, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
  }
  w->attached = gfx_window_attach(app->gfx, w->handle, true);
  if (!w->attached) return false;
  w->watched = SDL_AddEventWatch(on_event, app);
  SDL_ShowWindow(w->handle);
  app_window_refresh(app);
  app_prefs_open(app);
  // A computer without gamepad support still runs games.
  SDL_InitSubSystem(SDL_INIT_GAMEPAD);
  return true;
}

void app_window_close(spfx_app *app) {
  app_window *w = &app->window;
  app_prefs_close(app);
  if (w->watched) SDL_RemoveEventWatch(on_event, app);
  for (int i = 0; i < BAS_COUNT(w->cursors); i++)
    if (w->cursors[i]) SDL_DestroyCursor(w->cursors[i]);
  if (w->attached) gfx_window_detach(app->gfx, w->handle);
  if (w->handle) SDL_DestroyWindow(w->handle);
  *w = (app_window){0};
}

bool app_window_refresh(spfx_app *app) {
  app_window *w = &app->window;
  if (!w->handle) return false;
  spfx_window_info old = w->info;
  SDL_WindowFlags flags = SDL_GetWindowFlags(w->handle);
  SDL_GetWindowSizeInPixels(w->handle, &w->info.pixel_width, &w->info.pixel_height);
  float scale = SDL_GetWindowDisplayScale(w->handle);
  w->info.scale = scale > 0 ? scale : 1.0f;
  w->info.width = (int)((float)w->info.pixel_width / w->info.scale + 0.5f);
  w->info.height = (int)((float)w->info.pixel_height / w->info.scale + 0.5f);
  w->info.focused = flags & SDL_WINDOW_INPUT_FOCUS;
  w->info.minimized = flags & SDL_WINDOW_MINIMIZED;
  w->info.fullscreen = flags & SDL_WINDOW_FULLSCREEN;
  bool visible = !(flags & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN | SDL_WINDOW_OCCLUDED));
  if (visible && !w->visible) app->stale = true;
  w->visible = visible;
  return old.pixel_width != w->info.pixel_width || old.pixel_height != w->info.pixel_height ||
         old.scale != w->info.scale;
}

spfx_window_info spfx_get_window(const spfx_app *app) {
  return app->window.info;
}

void spfx_set_title(spfx_app *app, const char *title) {
  if (app->window.handle) SDL_SetWindowTitle(app->window.handle, title ? title : "");
}

void spfx_set_fullscreen(spfx_app *app, bool fullscreen) {
  if (app->window.handle) SDL_SetWindowFullscreen(app->window.handle, fullscreen);
}

void spfx_set_title_bar(spfx_app *app, spfx_color color, bool dark) {
  if (app->window.handle) app_title_bar(app->window.handle, color, dark);
}
