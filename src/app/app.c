// The program's life: making every part in order, and taking them down again.
#include "app/app.h"

#include "assets/pack.h"

#include <spfx/math.h>

#include <SDL3/SDL.h>
#define SDL_MAIN_HANDLED
#include <SDL3/SDL_main.h>

// ---- What scripts can ask for ----

static bool script_action(void *user, const char *name, spfx_script_press press) {
  switch (press) {
  case SPFX_SCRIPT_PRESSED: return spfx_action_pressed(user, name);
  case SPFX_SCRIPT_RELEASED: return spfx_action_released(user, name);
  case SPFX_SCRIPT_HELD: break;
  }
  return spfx_action_held(user, name);
}

static float script_axis(void *user, const char *negative, const char *positive) {
  return spfx_action_axis(user, negative, positive);
}

// ---- Making ----

static bool open_graphics(spfx_app *app) {
  gfx_backend backend = GFX_AUTO;
  const char *wrong = NULL;
#ifdef __APPLE__
  const bool metal = true;
#else
  const bool metal = false;
#endif
  switch (app->desc.graphics) {
  case SPFX_GRAPHICS_AUTO: break;
  case SPFX_GRAPHICS_METAL:
    backend = GFX_SDL;
    if (!metal) wrong = "Metal exists only on Apple's systems.";
    break;
  case SPFX_GRAPHICS_VULKAN:
    backend = GFX_SDL;
    if (metal) wrong = "Vulkan isn't available on Apple's systems.";
    break;
  case SPFX_GRAPHICS_OPENGL: backend = GFX_GL; break;
  case SPFX_GRAPHICS_OPENGL_ES: backend = GFX_GLES; break;
  }
  if (wrong) {
    bas_report(app->diag,
               (spfx_diag){.severity = SPFX_ERROR,
                           .code = "app.wrong-graphics",
                           .hint = "Leave the choice of graphics to the program."},
               "%s", wrong);
    return false;
  }
  // A hidden program doesn't appear in the Dock or take the keyboard from the one in front.
  if (app->desc.hidden) SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");
  gfx_desc desc = {.backend = backend, .allocator = app->allocator, .diag = app->diag};
#ifndef NDEBUG
  desc.debug = true;
#endif
  app->gfx = gfx_create(&desc);
  return app->gfx != NULL;
}

static bool make_world(spfx_app *app) {
  app->registry = spfx_registry_create(app->allocator, app->diag);
  for (size_t i = 0; i < app->desc.schema_count; i++)
    if (!spfx_registry_add(app->registry, app->desc.schemas[i])) return false;
  app->world = spfx_world_create(
      &(spfx_world_desc){.allocator = app->allocator, .registry = app->registry, .diag = app->diag});
  return app->world != NULL;
}

typedef struct pack_reports {
  spfx_diag_sink to;
  int count;
} pack_reports;

static void pass_on(void *user, const spfx_diag *diag) {
  pack_reports *r = user;
  r->count++;
  bas_report(r->to, *diag, "%s", diag->message);
}

static bool open_assets(spfx_app *app) {
  app->source = app->desc.assets;
  if (!app->source) {
    // A program without a pack simply has no assets. One whose pack is damaged must not start empty.
    pack_reports reports = {.to = app->diag};
    app->source = app->pack = ast_pack_open(NULL, app->allocator, (spfx_diag_sink){pass_on, &reports});
    if (!app->pack && app->desc.needs_pack && !reports.count)
      bas_report(app->diag,
                 (spfx_diag){.severity = SPFX_ERROR,
                             .code = "app.no-pack",
                             .hint = "Install the game again, or put the file back in that folder.",
                             .path = AST_PACK_NAME},
                 "The game's data is missing: there is no file \"%s\" in the folder \"%s\".", AST_PACK_NAME,
                 ast_pack_folder());
    if (!app->pack && (app->desc.needs_pack || reports.count)) return false;
  }
  app->assets = ast_create(&(ast_desc){.gfx = app->gfx,
                                       .source = app->source,
                                       .registry = app->registry,
                                       .allocator = app->allocator,
                                       .diag = {app_scenes_report, app}});
  return app->assets != NULL;
}

static bool open_renderer(spfx_app *app) {
  if (!app->gfx) return true;
  app->renderer = rnd_create(
      &(rnd_desc){.gfx = app->gfx, .jobs = app->jobs, .allocator = app->allocator, .diag = app->diag});
  if (app->renderer) app->gatherer = rnd_gatherer_create(app->renderer, app->jobs, app->allocator);
  return app->gatherer != NULL;
}

static bool open_scripts(spfx_app *app) {
  app->scripts = spfx_scripts_create(
      app->world, &(spfx_scripts_desc){.allocator = app->allocator,
                                       .diag = app->diag,
                                       .host = {.user = app, .action = script_action, .axis = script_axis}});
  return app->scripts != NULL;
}

static void want_first_scene(spfx_app *app) {
  const char *scene = app->desc.scene;
  if (scene) {
    app->scenes.missing = !spfx_load_scene(app, scene);
  } else if (app->settings.start_scene.value) {
    app->scenes.wanted = app->settings.start_scene;
    app->scenes.waiting = true;
    ast_preload(app->assets, &app->scenes.wanted, 1);
  }
}

spfx_app *spfx_app_create(const spfx_app_desc *desc) {
  spfx_allocator allocator = bas_allocator_or_default(desc->allocator);
  spfx_app *app = BAS_NEW(allocator, spfx_app);
  app->desc = *desc;
  app->allocator = allocator;
  app->diag = desc->diag;
  app->stale = true;
  app->ui.wake_at = (double)INFINITY;
  app->state = desc->state_size ? bas_alloc_zero(allocator, desc->state_size) : desc->user;
  app_settings_default(&app->settings);
  app_input_init(app);
  bas_map_init(&app->scenes.scripts, allocator);
  SDL_SetMainReady(); // The program's own `main` is in charge, not SDL's.

  int workers = desc->workers < 0 ? 0 : desc->workers ? desc->workers : PLT_JOBS_AUTO;
  app->jobs = plt_jobs_create(allocator, workers);
  bool ok = make_world(app) && (desc->headless || open_graphics(app)) && open_assets(app);
  if (ok) app_settings_find(app);
  ok = ok && app_window_open(app) && open_renderer(app) && open_scripts(app);
  if (!ok) {
    spfx_app_destroy(app);
    return NULL;
  }
  want_first_scene(app);
  // What is there already is put in place at once, so that a program with everything at hand starts complete.
  // Anything else arrives during updates.
  if (app->gfx) app->in_frame = gfx_frame_begin(app->gfx);
  app_assets_take(app);
  if (app->in_frame) gfx_frame_end(app->gfx);
  app->in_frame = false;
  app_scenes_update(app);
  return app;
}

void spfx_app_destroy(spfx_app *app) {
  if (!app) return;
  if (app->scenes.started && app->desc.stop) app->desc.stop(app, app->state);
  app->scenes.started = false;
  app_captures_drop(app);
  spfx_scripts_destroy(app->scripts);
  spfx_ui_destroy(app->ui.ui);
  rnd_gatherer_destroy(app->gatherer);
  if (app->renderer) rnd_destroy(app->renderer);
  if (app->canvas.texture.id) gfx_texture_destroy(app->gfx, app->canvas.texture);
  ast_destroy(app->assets);
  bool pads = app->window.handle != NULL;
  app_window_close(app);
  app_input_free(app);
  if (pads) SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
  gfx_destroy(app->gfx);
  spfx_world_destroy(app->world);
  spfx_registry_destroy(app->registry);
  plt_jobs_destroy(app->jobs);
  ast_pack_close(app->pack);
  app_scenes_free(app);
  app_settings_free(&app->settings);
  BAS_ARRAY_FREE(app->allocator, &app->captures);
  BAS_ARRAY_FREE(app->allocator, &app->views);
  spfx_allocator allocator = app->allocator;
  if (app->desc.state_size) bas_free(allocator, app->state, app->desc.state_size);
  BAS_DELETE(allocator, app);
}

// ---- Asking and telling ----

void spfx_app_quit(spfx_app *app) {
  app->quit = true;
}

void spfx_app_redraw(spfx_app *app) {
  if (atomic_exchange(&app->redraw, true)) return;
  // The loop may be asleep until something happens.
  if (app->window.handle) SDL_PushEvent(&(SDL_Event){.type = SDL_EVENT_USER});
}

spfx_world *spfx_app_world(spfx_app *app) {
  return app->world;
}

spfx_scripts *spfx_app_scripts(spfx_app *app) {
  return app->scripts;
}

void spfx_set_paused(spfx_app *app, bool paused) {
  if (app->paused && !paused && app->show_latest) {
    // What is on screen is where the last tick left things, so the next tick is due now. Going on from
    // anywhere else would make everything jump back.
    app->owed = 1.0 / app->settings.tick_rate;
    app->show_latest = false;
  }
  app->paused = paused;
  app->step = app->step && paused;
  app->stale = true;
}

bool spfx_is_paused(const spfx_app *app) {
  return app->paused;
}

void spfx_step(spfx_app *app) {
  app->step = app->paused;
}

double spfx_time(const spfx_app *app) {
  return app->time_before + (double)app->ticks / app->settings.tick_rate;
}

spfx_graphics spfx_app_graphics(const spfx_app *app) {
  if (!app->gfx) return SPFX_GRAPHICS_AUTO;
  const gfx_caps *caps = gfx_get_caps(app->gfx);
  switch (caps->backend) {
  case GFX_AUTO: break;
  case GFX_SDL:
    return caps->shader_target == SPFX_SHADER_TARGET_MSL ? SPFX_GRAPHICS_METAL : SPFX_GRAPHICS_VULKAN;
  case GFX_GL: return SPFX_GRAPHICS_OPENGL;
  case GFX_GLES: return SPFX_GRAPHICS_OPENGL_ES;
  }
  return SPFX_GRAPHICS_AUTO;
}

spfx_image_ref spfx_find_image(spfx_app *app, const char *path) {
  return (spfx_image_ref){ast_find(app->assets, path)};
}

spfx_mesh_ref spfx_find_mesh(spfx_app *app, const char *path) {
  return (spfx_mesh_ref){ast_find(app->assets, path)};
}

spfx_material_ref spfx_find_material(spfx_app *app, const char *path) {
  return (spfx_material_ref){ast_find(app->assets, path)};
}

spfx_id spfx_find_script(spfx_app *app, const char *path) {
  return ast_find(app->assets, path);
}
