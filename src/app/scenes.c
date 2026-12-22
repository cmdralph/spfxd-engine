// The project's settings, and scenes: a scene replaces the world's contents once everything it needs is
// there.
#include "app/app.h"

#include <SDL3/SDL_timer.h>
#include <spfx/cooked.h>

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

void app_settings_find(spfx_app *app, uint32_t wait_ms) {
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
    app->scenes.settings_late = state == AST_LOADING;
#ifdef __EMSCRIPTEN__
    return; // Nothing arrives while a browser waits. A pack has them at once.
#else
    if (state != AST_LOADING) return;
    if (SDL_GetTicks() - start > wait_ms) break;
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

static void take_late_settings(spfx_app *app) {
  app_scenes *s = &app->scenes;
  ast_state state;
  spfx_bytes payload = ast_get_payload(app->assets, s->settings, SPFX_BLOB_SETTINGS, &state);
  if (state == AST_LOADING) return;
  s->settings_late = false; // If they can't be read, their source has said why.
  if (state != AST_READY) return;
  apply_settings(app, payload);
  app->stale = true;
  if (!app->desc.scene && !s->chosen) app_scenes_first(app);
}

// ---- Scripts ----

enum { SCRIPT_LOADED = 1, SCRIPT_REFUSED = 2 }; // In `scripts`. Refused: no version of it ever ran.

static uint64_t script_state(const spfx_app *app, spfx_id script) {
  uint64_t state = 0;
  bas_map_get(&app->scenes.scripts, script.value, &state);
  return state;
}

// Each on its own, so that a broken one is reported once and keeps nothing else from loading. One that broke
// while it's in use goes on with its last good version.
static bool load_script(spfx_app *app, spfx_id script) {
  ast_state state;
  spfx_bytes payload = ast_get_payload(app->assets, script, SPFX_BLOB_SCRIPT, &state);
  bool loaded = state == AST_READY && spfx_scripts_load(app->scripts, &payload, 1, NULL);
  if (loaded) ast_forget_scenes(app->assets); // Fields may have come, gone or moved.
  if (loaded || script_state(app, script) != SCRIPT_LOADED)
    bas_map_set(&app->scenes.scripts, script.value, loaded ? SCRIPT_LOADED : SCRIPT_REFUSED);
  return loaded;
}

static void find_needed(spfx_app *app, spfx_id scene) {
  app_scenes *s = &app->scenes;
  size_t count = ast_list_needs(app->assets, scene, SPFX_BLOB_SCRIPT, NULL, 0);
  s->needed.count = 0;
  BAS_RESERVE(app->allocator, &s->needed, (int)count);
  ast_list_needs(app->assets, scene, SPFX_BLOB_SCRIPT, s->needed.items, count);
  s->needed.count = (int)count;
}

// Refused ones aren't tried again until they change.
static void load_scripts_of(spfx_app *app, spfx_id scene) {
  app_scenes *s = &app->scenes;
  find_needed(app, scene);
  for (int i = 0; i < s->needed.count; i++)
    if (!script_state(app, s->needed.items[i])) load_script(app, s->needed.items[i]);
}

static bool is_lacking(const app_scenes *s, spfx_id script) {
  for (int i = 0; i < s->lacking.count; i++)
    if (s->lacking.items[i].value == script.value) return true;
  return false;
}

// Whether the script runs and is on something in this world.
static bool is_placed(const spfx_app *app, const spfx_world *world, spfx_id script) {
  spfx_type type = spfx_scripts_type(app->scripts, script);
  return type && spfx_count(world, type);
}

// Notes what the scene just placed needs and doesn't have. It may have been cooked while a script couldn't be
// read, and then has no trace of it.
static void find_lacking(spfx_app *app) {
  app_scenes *s = &app->scenes;
  int failed = (int)ast_list_needs(app->assets, s->current, SPFX_BLOB_NONE, NULL, 0);
  s->lacking.count = 0;
  BAS_RESERVE(app->allocator, &s->lacking, failed);
  ast_list_needs(app->assets, s->current, SPFX_BLOB_NONE, s->lacking.items, (size_t)failed);
  s->lacking.count = failed;
  find_needed(app, s->current);
  for (int i = 0; i < s->needed.count; i++)
    if (!is_placed(app, app->world, s->needed.items[i]))
      BAS_PUSH(app->allocator, &s->lacking, s->needed.items[i]);
}

typedef enum scene_news {
  SCENE_SAME,  // As far as scripts go.
  SCENE_GAINS, // Has a script that the one in place lacks.
  SCENE_LOSES  // Was cooked while a script that runs couldn't be read.
} scene_news;

// What another version of the current scene would change about its scripts.
static scene_news compare_scripts(spfx_app *app, spfx_prefab *prefab) {
  app_scenes *s = &app->scenes;
  spfx_world *world =
      spfx_world_create(&(spfx_world_desc){.allocator = app->allocator, .registry = app->registry});
  if (!world) return SCENE_SAME;
  spfx_instantiate(world, prefab, NULL);
  scene_news news = SCENE_SAME;
  find_needed(app, s->current);
  for (int i = 0; i < s->needed.count && news != SCENE_GAINS; i++) {
    spfx_id script = s->needed.items[i];
    if (!spfx_scripts_type(app->scripts, script)) continue;
    bool placed = is_placed(app, world, script), lacking = is_lacking(s, script);
    if (placed == lacking) news = placed ? SCENE_GAINS : SCENE_LOSES;
  }
  spfx_world_destroy(world);
  return news;
}

void app_scenes_report(void *user, const spfx_diag *diag) {
  spfx_app *app = user;
  // Why the script couldn't be loaded has been said, in a message that names its file.
  if (diag->code && !strcmp(diag->code, "cooked.unknown-type") && strstr(diag->message, "\"script:")) {
    app->scenes.unknown = true;
    return;
  }
  bas_report(app->diag, *diag, "%s", diag->message);
}

// Whether a script that never cooked is on its way: the scene, cooked again, already has it.
static bool awaits_script(const spfx_app *app) {
  const app_scenes *s = &app->scenes;
  for (int i = 0; s->unknown && i < s->lacking.count; i++)
    if (!script_state(app, s->lacking.items[i])) return true;
  return false;
}

// ---- Changes ----

static uint64_t content_of(spfx_app *app, spfx_id scene) {
  spfx_bytes payload = ast_get_payload(app->assets, scene, SPFX_BLOB_SCENE, NULL);
  return bas_hash(payload.ptr, payload.len, 0);
}

// The current scene was cooked again, or a script it had to do without is there now.
static void follow_change(spfx_app *app) {
  app_scenes *s = &app->scenes;
  s->unknown = false;
  spfx_prefab *scene = ast_get_scene(app->assets, s->current, NULL); // The new version, if it can be read.
  scene_news news = scene ? compare_scripts(app, scene) : SCENE_LOSES;
  if (news == SCENE_LOSES) return;
  if (news == SCENE_GAINS) {
    s->wanted = s->current;
    s->waiting = true;
    return;
  }
  // A project cooks a scene again when a script it uses changed, and mostly the scene comes out the same.
  uint64_t content = content_of(app, s->current);
  if (awaits_script(app) || content == s->content) return;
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

  if (s->settings_late) take_late_settings(app);

  spfx_id id;
  spfx_blob_type type;
  bool changed = false;
  while (ast_next_change(app->assets, &id, &type)) {
    app->stale = true;
    if (type == SPFX_BLOB_SCRIPT) {
      if (load_script(app, id) && is_lacking(s, id)) changed = true;
    } else if (type == SPFX_BLOB_SETTINGS && id.value == s->settings.value) {
      apply_settings(app, ast_get_payload(app->assets, id, type, NULL));
    } else if (type == SPFX_BLOB_SCENE && id.value == s->current.value) {
      changed = true;
    }
  }
  if (changed && !s->waiting) follow_change(app); // After the scripts, whose types it needs.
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
  app->scenes.waiting = app->scenes.chosen = true;
  return true;
}

void app_scenes_first(spfx_app *app) {
  app_scenes *s = &app->scenes;
  if (app->desc.scene) {
    s->missing = !spfx_load_scene(app, app->desc.scene);
  } else if (app->settings.start_scene.value) {
    s->wanted = app->settings.start_scene;
    s->waiting = true;
    ast_preload(app->assets, &s->wanted, 1);
  }
}

spfx_id spfx_current_scene(const spfx_app *app) {
  return app->scenes.current;
}

static void start(spfx_app *app) {
  if (app->scenes.started) return;
  app->scenes.started = true;
  if (app->desc.start) app->desc.start(app, app->state);
  app_input_tell_early(app);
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
  if (id.value) {
    load_scripts_of(app, id);
    scene = ast_get_scene(app->assets, id, NULL); // Says what's wrong if it can't be read.
  }
  s->missing = id.value && !scene;
  if (!s->missing) {
    spfx_world_clear(app->world);
    if (scene) spfx_instantiate(app->world, scene, NULL);
    s->current = id;
    find_lacking(app);
    s->content = id.value ? content_of(app, id) : 0;
    s->said_camera = false;
  }
  app->stale = true;
  start(app);
}

bool app_scenes_complete(spfx_app *app) {
  app_scenes *s = &app->scenes;
  if (!s->started || s->waiting || s->missing) return false;
  if (!s->current.value) return true;
  if (ast_list_needs(app->assets, s->current, SPFX_BLOB_NONE, NULL, 0)) return false;
  find_needed(app, s->current);
  for (int i = 0; i < s->needed.count; i++)
    if (script_state(app, s->needed.items[i]) == SCRIPT_REFUSED) return false;
  return true;
}

void app_scenes_free(spfx_app *app) {
  BAS_ARRAY_FREE(app->allocator, &app->scenes.needed);
  BAS_ARRAY_FREE(app->allocator, &app->scenes.lacking);
  bas_map_free(&app->scenes.scripts);
}
