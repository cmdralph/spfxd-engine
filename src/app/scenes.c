// The project's settings, and scenes: a scene replaces the world's contents once everything it needs is
// there.
#include "app/app.h"

#include <SDL3/SDL_timer.h>
#include <spfx/cooked.h>

#define SETTINGS_WAIT_MS 10000 // For a project that cooks its settings when they're first asked for.

// ---- Settings ----

static void apply_settings(spfx_app *app, spfx_bytes payload) {
  app_settings fresh, old = app->settings;
  if (!app_settings_read(payload, app->allocator, app->diag, &fresh)) return;
  if (fresh.tick_rate != old.tick_rate) {
    app->time_before = spfx_time(app);
    app->ticks = 0;
  }
  app->settings = fresh;
  app_actions_load(app);
  app_settings_free(&old);
}

// Inside a frame when there are graphics, because pictures may be uploaded.
static void update_assets(spfx_app *app, bool all) {
  bool frame = app->gfx && !app->in_frame && !gfx_lost(app->gfx) && gfx_frame_begin(app->gfx);
  ast_update(app->assets, all);
  if (frame) gfx_frame_end(app->gfx);
}

void app_settings_find(spfx_app *app) {
  if (!app->source) return;
  spfx_id id = app->source->find(app->source->user, "project.toml");
  if (!id.value) return;
  app->scenes.settings = id;
  ast_state state;
  uint64_t start = SDL_GetTicks();
  for (;;) {
    ast_get_payload(app->assets, id, SPFX_BLOB_SETTINGS, &state);
    update_assets(app, true);
    spfx_bytes payload = ast_get_payload(app->assets, id, SPFX_BLOB_SETTINGS, &state);
    if (state == AST_READY) apply_settings(app, payload);
#ifdef __EMSCRIPTEN__
    return; // Nothing arrives while a browser waits. A pack has them at once.
#else
    if (state != AST_LOADING) return;
    if (SDL_GetTicks() - start > SETTINGS_WAIT_MS) break;
    SDL_Delay(1);
#endif
  }
  bas_report(app->diag,
             (spfx_diag){.severity = SPFX_WARNING,
                         .code = "app.settings-late",
                         .hint = "They're applied as soon as they arrive.",
                         .path = "project.toml",
                         .asset = id},
             "The project's settings take very long to load, so the program starts without them.");
}

// ---- Scripts ----

// Loads those of `ids` that have a payload, all together. False if any is missing or refused.
static bool load_scripts(spfx_app *app) {
  app_scenes *s = &app->scenes;
  s->payloads.count = 0;
  bool complete = true;
  int kept = 0;
  for (int i = 0; i < s->ids.count; i++) {
    ast_state state;
    spfx_bytes payload = ast_get_payload(app->assets, s->ids.items[i], SPFX_BLOB_SCRIPT, &state);
    if (state != AST_READY) {
      complete = false; // Reported by whoever failed to make it.
      continue;
    }
    BAS_PUSH(app->allocator, &s->payloads, payload);
    s->ids.items[kept++] = s->ids.items[i];
  }
  s->ids.count = kept;
  if (!kept) return complete;
  if (!spfx_scripts_load(app->scripts, s->payloads.items, (size_t)kept, NULL)) return false;
  for (int i = 0; i < kept; i++) bas_map_set(&s->scripts, s->ids.items[i].value, 1);
  ast_forget_scenes(app->assets); // Fields may have come, gone or moved.
  return complete;
}

static bool load_scripts_of(spfx_app *app, spfx_id scene) {
  app_scenes *s = &app->scenes;
  size_t count = ast_list_needs(app->assets, scene, SPFX_BLOB_SCRIPT, NULL, 0);
  BAS_RESERVE(app->allocator, &s->ids, (int)count);
  ast_list_needs(app->assets, scene, SPFX_BLOB_SCRIPT, s->ids.items, count);
  s->ids.count = 0;
  for (size_t i = 0; i < count; i++)
    if (!bas_map_get(&s->scripts, s->ids.items[i].value, NULL))
      s->ids.items[s->ids.count++] = s->ids.items[i];
  return load_scripts(app);
}

// ---- Changes ----

static uint64_t content_of(spfx_app *app, spfx_id scene) {
  spfx_bytes payload = ast_get_payload(app->assets, scene, SPFX_BLOB_SCENE, NULL);
  return bas_hash(payload.ptr, payload.len, 0);
}

// A project cooks a scene again when a script it uses changed, and mostly the scene comes out the same.
static void mention_change(spfx_app *app) {
  app_scenes *s = &app->scenes;
  ast_get_scene(app->assets, s->current, NULL); // Takes over the new version, if it can be read.
  uint64_t content = content_of(app, s->current);
  if (content == s->content) return;
  s->content = content;
  bas_report(app->diag,
             (spfx_diag){.severity = SPFX_NOTE,
                         .code = "app.scene-changed",
                         .hint = "Load the scene again or restart the program to see the new version.",
                         .asset = s->current},
             "The scene changed while the game is running. The game goes on with the old one.");
}

void app_assets_take(spfx_app *app) {
  app_scenes *s = &app->scenes;
  if (app->gfx && !app->in_frame && !gfx_lost(app->gfx)) return;
  ast_update(app->assets, app->load_all || !s->started);

  spfx_id id;
  spfx_blob_type type;
  s->ids.count = 0;
  bool scene_changed = false;
  while (ast_next_change(app->assets, &id, &type)) {
    app->stale = true;
    if (type == SPFX_BLOB_SCRIPT) {
      BAS_PUSH(app->allocator, &s->ids, id);
    } else if (type == SPFX_BLOB_SETTINGS && id.value == s->settings.value) {
      apply_settings(app, ast_get_payload(app->assets, id, type, NULL));
    } else if (type == SPFX_BLOB_SCENE && id.value == s->current.value) {
      scene_changed = true;
    }
  }
  if (s->ids.count && s->incomplete && !s->waiting) {
    // The scene came up without some of its scripts. Now that one of them is mended, it starts over.
    s->wanted = s->current;
    s->waiting = true;
    return;
  }
  if (s->ids.count) load_scripts(app);
  if (scene_changed && !s->waiting) mention_change(app); // After the scripts, whose types it needs.
}

// ---- Scenes ----

bool spfx_load_scene(spfx_app *app, const char *scene) {
  spfx_id id = {0};
  if (scene && *scene) {
    id = ast_find(app->assets, scene);
    if (!id.value) return false;
    ast_preload(app->assets, &id, 1);
  }
  app->scenes.wanted = id;
  app->scenes.waiting = true;
  return true;
}

spfx_id spfx_current_scene(const spfx_app *app) {
  return app->scenes.current;
}

static void start(spfx_app *app) {
  if (app->scenes.started) return;
  app->scenes.started = true;
  if (app->desc.start) app->desc.start(app, app->state);
}

void app_scenes_update(spfx_app *app) {
  app_scenes *s = &app->scenes;
  if (!s->waiting) {
    start(app);
    return;
  }
  spfx_id id = s->wanted;
  if (id.value && !ast_preload(app->assets, &id, 1)) return;
  s->waiting = false;

  spfx_prefab *scene = NULL;
  bool complete = true;
  if (id.value) {
    complete = load_scripts_of(app, id);
    scene = ast_get_scene(app->assets, id, NULL); // Says what's wrong if it can't be read.
  }
  if (scene || !id.value) {
    spfx_world_clear(app->world);
    if (scene) spfx_instantiate(app->world, scene, NULL);
    s->current = id;
    s->incomplete = !complete;
    s->content = id.value ? content_of(app, id) : 0;
    s->said_camera = false;
  }
  app->stale = true;
  start(app);
}

void app_scenes_free(spfx_app *app) {
  BAS_ARRAY_FREE(app->allocator, &app->scenes.ids);
  BAS_ARRAY_FREE(app->allocator, &app->scenes.payloads);
  bas_map_free(&app->scenes.scripts);
}
