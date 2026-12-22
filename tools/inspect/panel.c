// Where the tuning panel meets the app. Apart from panel_ui.c so that nothing else needs a window.
#include "inspect/panel.h"

#include <spfx/app_ui.h>

#include <SDL3/SDL_timer.h>

typedef struct app_panel {
  spfx_app *app;
  spfx_ui_surface surface; // Zero: there's no UI here, which has been reported once.
  ins_panel panel;
} app_panel;

static void close_panel(spfx_inspector *inspector) {
  app_panel *screen = inspector->screen;
  if (screen->surface.id) spfx_ui_surface_destroy(spfx_app_ui(screen->app), screen->surface);
  BAS_DELETE(inspector->allocator, screen);
}

static app_panel *open_panel(spfx_app *app, spfx_inspector *inspector) {
  app_panel *screen = BAS_NEW(inspector->allocator, app_panel);
  if (!screen) return NULL;
  *screen = (app_panel){.app = app, .panel = {.inspector = inspector}};
  inspector->screen = screen;
  inspector->screen_close = close_panel;
  spfx_ui *ui = spfx_app_ui(app);
  if (!ui) return screen;
  // It lies on a game, so it is dark whatever the system says, and from the start so that nothing flashes.
  spfx_ui_set_prefs(ui, &(spfx_ui_prefs){.dark = true});
  screen->surface =
      spfx_app_ui_screen(app, &(spfx_ui_surface_desc){.build = ins_panel_build, .user = &screen->panel});
  return screen;
}

void spfx_tune_panel(spfx_app *app, spfx_inspector *inspector) {
  if (!app || !inspector) return;
  spfx_world *world = spfx_app_world(app);
  spfx_tune_update(inspector, world);
  app_panel *screen = inspector->screen ? inspector->screen : open_panel(app, inspector);
  if (!screen || screen->app != app) return;
  spfx_window_info window = spfx_get_window(app);
  screen->panel.world = world;
  screen->panel.width = (float)window.width;
  screen->panel.height = (float)window.height;
  screen->panel.now_ns = SDL_GetTicksNS(); // Not game time, which stands still while paused.
}
