// Opening a project, keeping up with it, saving and undoing.
#include "internal.h"

#include <spfx/app.h>
#include <stdlib.h>

// ---- Scripts and sheets, as far as editing needs them ----

static spfx_id find_file(void *user, const char *path) {
  return spfx_project_find(((ses_session *)user)->project, path);
}

// Gives the environment the text of every script and sheet, so that their fields and sentences are known.
static void read_scripts(ses_session *ses) {
  ses->scripts_changed = false;
  size_t count = spfx_project_assets(ses->project, NULL, 0);
  spfx_id *ids = ses_arena_alloc(ses->frame, count * sizeof(*ids));
  ses->files = count = spfx_project_assets(ses->project, ids, count);
  for (int sheets = 0; sheets < 2; sheets++) // Sheets can use the fields of scripts.
    for (size_t i = 0; i < count; i++) {
      spfx_asset_info info;
      if (!spfx_project_asset(ses->project, ids[i], &info) || info.missing ||
          strcmp(info.type, sheets ? "sheet" : "script") != 0 || !spfx_project_find(ses->project, info.path).value)
        continue;
      if (!sheets) {
        const char *raw = spfx_doc_get(ses->store, (spfx_at){ids[i], {0}}, "text");
        size_t size = raw ? strlen(raw) + 1 : 1;
        char *text = ses_arena_alloc(ses->frame, size);
        if (raw) spfx_doc_get_string(ses->store, (spfx_at){ids[i], {0}}, "text", text, size);
        spfx_script_env_set_file(ses->env, ids[i], info.path, text, strlen(text));
        continue;
      }
      ses_problems_forget(ses, ids[i], (spfx_id){0});
      spfx_bytes luau = {0}, payload = {0};
      spfx_sheet_compile(ses->env, ses->store, ids[i], false, &luau, &payload);
      spfx_script_free(ses->env, luau);
      spfx_script_free(ses->env, payload);
    }
}

// ---- Following the documents ----

static void heard(void *user, const spfx_doc_edit *edit, spfx_doc_origin origin) {
  (void)origin; // Undo and changes from outside arrive as the same edits.
  ses_session *ses = user;
  if (!edit) {
    // Before the edited world takes in the end of this step: it asks for the new fields then.
    if (ses->scripts_changed) read_scripts(ses);
    return;
  }
  ses->unsaved_known = false;
  ses_problems_forget(ses, edit->at.doc, edit->at.object);
  const char *type = spfx_store_type(ses->store, edit->at.doc);
  ses->scripts_changed |= type && (!strcmp(type, "script") || !strcmp(type, "sheet"));
  if (edit->at.doc.value != ses->scene.value) return;
  if (edit->kind == SPFX_DOC_EDIT_INSERT || edit->kind == SPFX_DOC_EDIT_REMOVE) ses->names_known = false;
  if (edit->kind == SPFX_DOC_EDIT_INSERT && ses->gathering)
    SES_PUSH(ses->allocator, &ses->returned, edit->at.object);
  if (edit->kind != SPFX_DOC_EDIT_SET || strncmp(edit->key, "transform.", 10) != 0) ses->outline++;
}

static void project_diag(void *user, const spfx_diag *diag) {
  ses_problem_add(user, SES_FROM_PROJECT, diag);
}

// ---- Opening and closing ----

static void *heap(void *user, void *ptr, size_t old_size, size_t new_size) {
  (void)user;
  (void)old_size;
  if (new_size) return realloc(ptr, new_size);
  free(ptr);
  return NULL;
}

static spfx_id first_scene(ses_session *ses, const char *wanted) {
  if (wanted && wanted[0] == '@') return spfx_id_parse(wanted + 1);
  if (wanted) return spfx_project_find(ses->project, wanted);
  spfx_id settings = spfx_project_find(ses->project, "project.toml");
  spfx_ref ref;
  if (settings.value && spfx_doc_get_ref(ses->store, (spfx_at){settings, {0}}, "start_scene", &ref))
    return ref.asset;
  return (spfx_id){0};
}

ses_session *ses_open(const ses_desc *desc) {
  if (!desc || !desc->project) return NULL;
  spfx_allocator a = desc->allocator.fn ? desc->allocator : (spfx_allocator){heap, NULL};
  ses_session *ses = ses_make(a, sizeof(*ses));
  ses->allocator = a;
  ses->frame = ses_make(a, sizeof(ses_arena));
  ses->frame->a = a;
  ses->updates = 1;
  spfx_diag_sink diag = {project_diag, ses};
  ses->registry = spfx_registry_create(a, diag);
  ses->env = spfx_script_env_create(&(spfx_script_env_desc){.allocator = a,
                                                            .diag = diag,
                                                            .registry = ses->registry,
                                                            .metas = spfx_engine_meta,
                                                            .meta_count = spfx_engine_meta_count,
                                                            .find = find_file,
                                                            .user = ses});
  ses->project = spfx_project_open(&(spfx_project_desc){
      .root = desc->project, .allocator = a, .diag = diag, .workers = -1, .watch = true});
  if (ses->project) {
    ses->root = ses_copy(a, desc->project);
    ses->store = spfx_project_store(ses->project);
    ses->listener = spfx_store_listen(ses->store, heard, ses);
    ses->inspector = spfx_inspector_create(
        &(spfx_inspector_desc){.project = ses->project, .scripts = ses->env, .allocator = a, .diag = diag});
    ses->commands = spfx_commands_create(a);
  }
  if (!ses->registry || !ses->env || !ses->project || !ses->listener || !ses->inspector || !ses->commands ||
      !spfx_script_add_importers(ses->project, ses->env)) {
    for (size_t i = 0; i < ses->problems.count; i++) {
      const ses_known *p = &ses->problems.items[i];
      fprintf(stderr, "%s%s%s\n", p->what, p->hint ? " " : "", p->hint ? p->hint : "");
    }
    ses_close(ses);
    return NULL;
  }
  ses_assets_init(ses);
  spfx_id settings = spfx_project_find(ses->project, "project.toml");
  char name[256];
  if (!settings.value || !spfx_doc_get_string(ses->store, (spfx_at){settings, {0}}, "name", name, sizeof(name)))
    snprintf(name, sizeof(name), "%s", ses_file_stem(ses, desc->project));
  ses->name = ses_copy(a, name);
  read_scripts(ses);
  ses_assets_update(ses);
  // Without a scene the project is still open, and the problems say what is wrong.
  ses_open_scene(ses, first_scene(ses, desc->scene));
  return ses;
}

bool ses_attach(ses_session *ses, spfx_app *app) {
  if (!app || ses->app) return false;
  ses->app = app;
  return true;
}

void ses_close(ses_session *ses) {
  if (!ses) return;
  ses->app = NULL;
  ses->game.state = SES_EDITING;
  spfx_allocator a = ses->allocator;
  if (ses->store && spfx_doc_step_open(ses->store)) spfx_doc_cancel(ses->store);
  if (ses->project) ses_scene_close(ses);
  spfx_inspector_destroy(ses->inspector);
  spfx_commands_destroy(ses->commands);
  if (ses->listener) spfx_store_unlisten(ses->store, ses->listener);
  spfx_project_close(ses->project);
  spfx_script_env_destroy(ses->env);
  spfx_registry_destroy(ses->registry);
  ses_trails_free(ses, &ses->game.runs[0]);
  ses_trails_free(ses, &ses->game.runs[1]);
  ses_problems_free(ses);
  SES_FREE(a, &ses->names);
  SES_FREE(a, &ses->returned);
  SES_FREE(a, &ses->selection);
  SES_FREE(a, &ses->sizes);
  SES_FREE(a, &ses->live.items);
  SES_FREE(a, &ses->live.bytes);
  SES_FREE(a, &ses->held.things);
  SES_FREE(a, &ses->held.before);
  ses_copy_free(a, ses->name);
  ses_copy_free(a, ses->root);
  ses_arena_free(ses->frame);
  ses_release(a, ses->frame, sizeof(ses_arena));
  ses_release(a, ses, sizeof(*ses));
}

// ---- Every frame ----

static void take_scene_event(ses_session *ses, spfx_project_event_type type) {
  spfx_asset_info info;
  if (type == SPFX_PROJECT_MOVED && spfx_project_asset(ses->project, ses->scene, &info)) {
    ses_copy_free(ses->allocator, ses->scene_name);
    ses->scene_name = ses_copy(ses->allocator, ses_file_stem(ses, info.path));
  }
  // With unsaved changes the scene outlives its file, and saving brings the file back.
  if (type != SPFX_PROJECT_REMOVED || spfx_store_state(ses->store, ses->scene) != SPFX_DOC_NONE) return;
  ses_play_stop(ses);
  ses_say(ses, SPFX_WARNING, "editor.scene-gone", "Open another scene, or put the file back.",
          "The file of %s is gone.", ses_scene_name(ses));
  ses_scene_close(ses);
}

static void take_events(ses_session *ses) {
  spfx_project_event event;
  bool any = false;
  while (spfx_project_next_event(ses->project, &event)) {
    any = true;
    if (event.type == SPFX_PROJECT_COOKED) ses_problems_forget(ses, event.asset, (spfx_id){0});
    if (event.type == SPFX_PROJECT_REMOVED) spfx_script_env_set_file(ses->env, event.asset, NULL, NULL, 0);
    if (ses->edit && event.asset.value == ses->scene.value) take_scene_event(ses, event.type);
  }
  if (any) {
    ses->unsaved_known = false;
    ses_problems_refresh(ses);
  }
  if (spfx_project_assets(ses->project, NULL, 0) != ses->files) read_scripts(ses);
}

void ses_update(ses_session *ses, float dt) {
  if (!isfinite(dt) || dt < 0) dt = 0;
  ses_arena_reset(ses->frame);
  ses->updates++;
  spfx_project_update(ses->project);
  take_events(ses);
  ses_assets_update(ses);
  if (ses->edit) { // It never ticks. This only frees what was removed from it.
    spfx_world_frame_begin(ses->edit, 1);
    spfx_world_frame_sync(ses->edit);
    spfx_world_frame_end(ses->edit);
  }
  ses_play_update(ses);
  ses_selection_update(ses);
  ses_camera_update(ses, dt);
}

bool ses_busy(const ses_session *ses) {
  return ses->waiting || ses->view.moving || ses->view.zoom_left != 0 || ses->game.state == SES_STARTING ||
         ses->game.state == SES_PLAYING;
}

// ---- Files ----

const char *ses_project_name(const ses_session *ses) {
  return ses->name;
}

size_t ses_files(const ses_session *ses, spfx_asset_info *out, size_t max) {
  size_t count = spfx_project_assets(ses->project, NULL, 0);
  if (!max) return count;
  spfx_id *ids = ses_arena_alloc(ses->frame, count * sizeof(*ids));
  count = spfx_project_assets(ses->project, ids, count);
  for (size_t i = 0; i < count && i < max; i++)
    if (!spfx_project_asset(ses->project, ids[i], &out[i]))
      out[i] = (spfx_asset_info){.id = ids[i], .path = "", .type = "file", .missing = true};
  return count;
}

bool ses_file(const ses_session *ses, spfx_id id, spfx_asset_info *out) {
  return spfx_project_asset(ses->project, id, out);
}

bool ses_unsaved(const ses_session *shared) {
  ses_session *ses = (ses_session *)shared; // Remembers the answer until something changes.
  if (ses->unsaved_known) return ses->unsaved;
  size_t count = spfx_store_documents(ses->store, NULL, 0);
  spfx_id *ids = ses_arena_alloc(ses->frame, count * sizeof(*ids));
  count = spfx_store_documents(ses->store, ids, count);
  ses->unsaved = false;
  for (size_t i = 0; i < count && !ses->unsaved; i++) ses->unsaved = spfx_store_dirty(ses->store, ids[i]);
  ses->unsaved_known = true;
  return ses->unsaved;
}

bool ses_save(ses_session *ses) {
  ses_settle(ses);
  ses->unsaved_known = false;
  return spfx_project_save(ses->project);
}

// ---- Undo ----

const char *ses_undo_label(const ses_session *ses) {
  return ses_playing(ses) ? NULL : spfx_doc_undo_label(ses->store, (spfx_id){0});
}

const char *ses_redo_label(const ses_session *ses) {
  return ses_playing(ses) ? NULL : spfx_doc_redo_label(ses->store, (spfx_id){0});
}

static bool step(ses_session *ses, bool (*take)(spfx_store *store, spfx_id focus)) {
  if (ses_playing(ses)) return false;
  // In the middle of a change, that change is what goes back.
  if (ses->held.hold == SES_HOLD_MOVE) return ses_view_cancel(ses);
  if (ses->live.on) {
    ses->live.on = false;
    spfx_doc_cancel(ses->store);
    return true;
  }
  ses_settle(ses);
  ses->returned.count = 0;
  ses->gathering = true;
  bool good = take(ses->store, (spfx_id){0});
  ses->gathering = false;
  ses_selection_update(ses);
  // What came back is what the person wants to see, without what lies below it.
  bool first = true;
  for (size_t i = 0; good && i < ses->returned.count; i++) {
    spfx_id object = ses->returned.items[i], parent = spfx_doc_parent(ses->store, ses_at(ses, object));
    bool below = !spfx_doc_kind(ses->store, ses_at(ses, object));
    for (size_t k = 0; k < ses->returned.count && !below; k++)
      below = parent.value && ses->returned.items[k].value == parent.value;
    if (below) continue;
    ses_select_item(ses, (ses_item){.id = object}, first ? SES_SELECT_ONLY : SES_SELECT_ADD);
    first = false;
  }
  return good;
}

bool ses_undo(ses_session *ses) {
  return step(ses, spfx_doc_undo);
}

bool ses_redo(ses_session *ses) {
  return step(ses, spfx_doc_redo);
}
