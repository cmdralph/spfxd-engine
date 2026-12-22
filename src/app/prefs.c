// What the person chose in their system: light or dark, contrast, motion and an accent colour. Read when the
// window opens and when the system says that something changed, and kept in between.
#include "app/app.h"

#include <SDL3/SDL.h>
#include <spfx/app_ui.h>

static app_prefs look(void) {
  app_prefs now = {.dark = SDL_GetSystemTheme() == SDL_SYSTEM_THEME_DARK};
  app_system_read(&now);
  return now;
}

static bool same(const app_prefs *a, const app_prefs *b) {
  return a->dark == b->dark && a->high_contrast == b->high_contrast &&
         a->reduced_motion == b->reduced_motion && a->accent.r == b->accent.r && a->accent.g == b->accent.g &&
         a->accent.b == b->accent.b && a->accent.a == b->accent.a;
}

void app_prefs_take(spfx_app *app, const app_prefs *now) {
  if (same(&app->system.prefs, now)) return;
  app->system.prefs = *now;
  app->stale = true;
}

void app_prefs_open(spfx_app *app) {
  app->system.watch = app_system_watch(&app->system.changed);
  app_prefs now = look();
  app_prefs_take(app, &now);
}

void app_prefs_close(spfx_app *app) {
  if (app->system.watch) app_system_unwatch(app->system.watch);
  app->system.watch = NULL;
}

void app_prefs_refresh(spfx_app *app) {
  // Without a window nothing is asked, so that pictures and tests are the same on every machine.
  if (!app->window.handle || !atomic_exchange(&app->system.changed, false)) return;
  app_prefs now = look();
  app_prefs_take(app, &now);
}

void spfx_app_ui_system_prefs(spfx_app *app, spfx_ui_prefs *prefs) {
  const app_prefs *system = &app->system.prefs;
  prefs->dark = system->dark;
  prefs->high_contrast = system->high_contrast;
  prefs->reduced_motion = system->reduced_motion;
  prefs->accent = system->accent;
}
