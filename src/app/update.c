// One update, in the order docs/modules/app.md gives: events, assets, ticks, frame, scenes.
#include "app/app.h"

#include <SDL3/SDL_timer.h>
#include <spfx/math.h>

// Adding up tick lengths loses a little. This much short of a whole one still counts, in seconds.
#define TICK_ROUNDING 1e-9
// How often a sleeping program looks for changed assets, and any program for a scene on its way.
#define LOOK_AGAIN_NS 50000000u
#define LOADING_NS    4000000u

// ---- Ticks ----

static void run_tick(spfx_app *app) {
  double length = 1.0 / app->settings.tick_rate;
  app_input_take_sent(app);
  app->phase = APP_TICK;
  app->ticks++;
  app->ticks_total++;
  spfx_world_tick_begin(app->world);
  if (app->desc.tick) app->desc.tick(app, app->state, (float)length);
  spfx_scripts_tick(app->scripts, (float)length);
  spfx_world_tick_end(app->world);
  app->phase = APP_OUTSIDE;
  app_input_tick_done(app);
  // A scene asked for just now, whose assets are all there, is in place before the next tick.
  if (app->scenes.waiting) app_scenes_update(app);
}

static void run_ticks(spfx_app *app, double elapsed) {
  if (!app->scenes.started) return;
  if (app->paused) {
    if (!app->step) return;
    app->step = false;
    app->show_latest = true;
    app->stale = true;
    run_tick(app);
    return;
  }
  app->owed += elapsed;
  while (!app->quit && !app->paused) {
    // Read again each time: a tick may load a scene, and with it nothing else changes the length.
    double length = 1.0 / app->settings.tick_rate;
    if (app->owed + TICK_ROUNDING < length) break;
    app->owed = BAS_MAX(app->owed - length, 0.0);
    run_tick(app);
  }
  // Paused by one of several ticks that were due: the others aren't made up for when the game goes on.
  if (app->paused) app->owed = BAS_MIN(app->owed, 1.0 / app->settings.tick_rate);
}

// ---- The frame ----

static bool capture_wanted(const spfx_app *app) {
  for (int i = 0; i < app->captures.count; i++)
    if (!app->captures.items[i].drawn) return true;
  return false;
}

static void draw(spfx_app *app) {
  bool wanted = capture_wanted(app);
  const app_window *w = &app->window;
  bool changed = !app_idle(app) || app->stale || app->arriving || app->ui.redraw;
  if (!wanted && app->unwatched) { // As good as drawn, or a program that draws on demand would never rest.
    app->stale = app->arriving = false;
    return;
  }
  if (!wanted && (!w->visible || !changed)) return;

  gfx_texture target = {0};
  uint32_t width = (uint32_t)w->info.pixel_width, height = (uint32_t)w->info.pixel_height;
  bool canvas = wanted || !w->handle;
  if (!canvas)
    target = gfx_window_acquire(app->gfx, w->handle, &width, &height);
  else if (app_canvas_fit(app, width, height))
    target = app->canvas.texture;
  if (target.id) {
    app->arriving = false;
    app_views_draw(app, target, width, height);
    app_ui_draw(app, target);
    app->pictures++;
    // After a capture the window still shows the picture before it.
    app->stale = canvas && w->handle;
  }
  if (wanted) app_captures_ask(app);
}

static void run_frame(spfx_app *app) {
  double alpha = app->show_latest ? 1.0 : app->owed * app->settings.tick_rate;
  float dt = (float)BAS_MIN(app->unseen, APP_MAX_ELAPSED);
  app->unseen = 0;
  app->phase = APP_FRAME;
  app->views.count = 0;
  spfx_world_frame_begin(app->world, spfx_clamp((float)alpha, 0, 1));
  if (app->scenes.started) {
    if (app->desc.frame) app->desc.frame(app, app->state, dt);
    spfx_scripts_frame(app->scripts, dt);
  }
  // Before the matrices are made final, because building the UI may change things in the world.
  app_ui_update(app);
  spfx_world_frame_sync(app->world);
  if (app->in_frame) draw(app);
  spfx_world_frame_end(app->world);
  app->phase = APP_OUTSIDE;
  app_input_frame_done(app);
}

static bool frame_due(const spfx_app *app) {
  if (capture_wanted(app)) return true;
  if (!app->desc.headless && !app->window.visible) return false;
  return !app->desc.on_demand || !app_idle(app) || app->stale || app->arriving ||
         app->clock >= app->ui.wake_at;
}

// ---- The update ----

static void begin(spfx_app *app) {
  if (!app->gfx) return;
  app->in_frame = gfx_frame_begin(app->gfx);
  if (app->in_frame) rnd_frame_begin(app->renderer);
}

static void end(spfx_app *app) {
  if (app->in_frame) gfx_frame_end(app->gfx);
  app->in_frame = false;
  if (!app->gfx || app->said_lost || !gfx_lost(app->gfx)) return;
  app->said_lost = true;
  bas_report(app->diag,
             (spfx_diag){.severity = SPFX_ERROR,
                         .code = "app.graphics-lost",
                         .hint = "Restart the program. If it happens again, update the graphics driver."},
             "The graphics card stopped answering, so nothing more can be drawn. The game goes on.");
}

static double measure(spfx_app *app) {
  uint64_t now = SDL_GetTicksNS();
  double seconds = app->last_ns ? (double)(now - app->last_ns) * 1e-9 : 0.0;
  app->last_ns = now;
  return seconds;
}

// Everything after the events.
static void finish(spfx_app *app, double seconds) {
  if (!(seconds > 0) || !isfinite(seconds)) seconds = 0;
  app->clock += seconds;
  // After the computer slept, or a debugger held the program, the game goes on where it was.
  double elapsed = BAS_MIN(seconds, APP_MAX_ELAPSED);
  app_assets_take(app);
  run_ticks(app, elapsed);
  app->unseen += elapsed;
  if (frame_due(app)) {
    run_frame(app);
    if (app->desc.headless) app->stale = false;
  }
  end(app);
  app_scenes_update(app);
}

void app_update_held_up(spfx_app *app) {
  bool inside = app->in_frame;
  // The picture must fit the window as it is now, or it's stretched while the edge is dragged.
  app_window_follow(app);
  app->pumping = false;
  if (!inside) begin(app);
  app->stale = true;
  finish(app, app->measured ? measure(app) : 0.0);
  if (inside) begin(app);
  app->pumping = true;
}

bool app_update(spfx_app *app, double seconds, bool measured) {
  app->measured = measured;
  if (atomic_exchange(&app->redraw, false)) app->stale = true;
  begin(app);
  app_events_take(app);
  app_input_take_sent(app);
  app_captures_deliver(app);
  finish(app, measured ? measure(app) : seconds);
  return !app->quit;
}

bool spfx_app_update(spfx_app *app, double seconds) {
  return app_update(app, seconds, false);
}

// ---- Resting ----

// The game goes on, or someone is dragging, steering or holding a direction.
static bool moving(const spfx_app *app) {
  const app_input *in = &app->input;
  if (!app->paused && (app->desc.tick || spfx_first_child(app->world, (spfx_entity){0}).id)) return true;
  if (in->down || in->nav != SPFX_UI_NAV_NONE) return true;
  for (int i = 0; i < SPFX_PAD_AXIS_COUNT; i++)
    if (in->axes[i] != 0) return true;
  return false;
}

bool app_idle(const spfx_app *app) {
  if (app->desc.on_demand) return !moving(app);
  return !app->desc.tick && !app->desc.frame && !app->scenes.waiting && !moving(app);
}

uint64_t app_rest_ns(const spfx_app *app) {
  if (app->quit || app->captures.count || app->input.sent.count || atomic_load(&app->redraw)) return 0;
  if (app->scenes.waiting && !app->scenes.started) return LOADING_NS;
  bool shown = app->window.handle && app->window.visible && !(app->gfx && gfx_lost(app->gfx));
  if (app_idle(app)) {
    if (app->scenes.waiting || (shown && (app->stale || app->arriving))) return LOADING_NS;
    double until = BAS_MAX(app->ui.wake_at - app->clock, 0.0) * 1e9;
    return until < LOOK_AGAIN_NS ? (uint64_t)until : LOOK_AGAIN_NS;
  }
  if (shown) return 0; // The screen sets the pace.
  if (app->paused) return app->step ? 0 : app->scenes.waiting ? LOADING_NS : LOOK_AGAIN_NS;
  double wait = 1.0 / app->settings.tick_rate - app->owed;
  return wait > 0 ? (uint64_t)(wait * 1e9) : 0;
}
