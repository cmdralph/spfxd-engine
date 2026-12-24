// Opening a project, keeping up with it, saving and undoing.
#include "internal.h"

#include <spfx/app.h>
#include <stdlib.h>

// ---- Following the documents ----

// Whether a value names another file or object. Colours begin like objects, but are shorter.
static bool has_reference(const char *value) {
  for (const char *at = value; at && (at = strpbrk(at, "\"'")) != NULL; at++)
    if (at[1] == '@' || (at[1] == '#' && strcspn(at + 2, " /\"'") == SPFX_ID_TEXT_SIZE - 1)) return true;
  return false;
}

static void heard(void *user, const spfx_doc_edit *edit, spfx_doc_origin origin) {
  ses_session *ses = user;
  if (ses->app) spfx_app_redraw(ses->app);
  if (!edit) return;
  ses->unsaved_known = false;
  ses_changed(ses, false, false);
  // The edited world hears of this after the session, and then says anew what is still wrong.
  ses_problems_forget(ses, edit);
  ses->unchecked |= edit->kind == SPFX_DOC_EDIT_INSERT || edit->kind == SPFX_DOC_EDIT_REMOVE ||
                    has_reference(edit->before) || has_reference(edit->after);
  if (edit->at.doc.value != ses->scene.value) return;
  // Somebody has begun to work: framed anew, what is being moved would move the frame, and run from the hand.
  // A scene that is only not as it was saved, or changes on disk, is still being opened.
  if (origin != SPFX_DOC_ORIGIN_DISK && ses->view.looked) ses->view.shown = true;
  if (edit->kind == SPFX_DOC_EDIT_INSERT || edit->kind == SPFX_DOC_EDIT_REMOVE) ses->names_known = false;
  if (edit->kind == SPFX_DOC_EDIT_INSERT && ses->gathering)
    SES_PUSH(ses->allocator, &ses->returned, edit->at.object);
  const char *end = edit->kind == SPFX_DOC_EDIT_SET ? strrchr(edit->key, '.') : NULL;
  bool source = end && !strcmp(end, ".source");
  // A row shows a name, whether it is switched off, and which components a thing has, but none of their
  // values. Every thing has a place.
  if (edit->kind != SPFX_DOC_EDIT_SET || !strcmp(edit->key, "name") || !strcmp(edit->key, "active") ||
      source || (edit->had_component != edit->has_component && strncmp(edit->key, "transform.", 10) != 0))
    ses_changed(ses, true, true);
  ses->scripts_unasked |= edit->kind == SPFX_DOC_EDIT_INSERT || source;
}

static void project_diag(void *user, const spfx_diag *diag) {
  // check_references says the same with a line and a hint.
  if (diag->code && !strcmp(diag->code, "import.scene-missing")) return;
  if (diag->code && !strcmp(diag->code, "project.kept-changes-back"))
    ((ses_session *)user)->back = SES_BACK_WITH_FILE;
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
  // Where the person left unsaved changes behind, if that is still there.
  spfx_id last = spfx_project_focus(ses->project);
  spfx_asset_info info;
  if (spfx_project_asset(ses->project, last, &info) &&
      (!info.missing || spfx_store_state(ses->store, last) == SPFX_DOC_OK))
    return last;
  spfx_id settings = spfx_project_find(ses->project, "project.toml");
  spfx_ref ref;
  if (settings.value && spfx_doc_get_ref(ses->store, (spfx_at){settings, {0}}, "start_scene", &ref))
    return ref.asset;
  return (spfx_id){0};
}

// For when nobody can look at the list: before there is a window, and once it is gone.
static void print_problems(const ses_session *ses) {
  for (size_t i = 0; i < ses->problems.count; i++) {
    const ses_known *p = &ses->problems.items[i];
    if (p->severity != SPFX_NOTE)
      fprintf(stderr, "%s%s%s\n", p->what, p->hint ? " " : "", p->hint ? p->hint : "");
  }
}

ses_session *ses_open(const ses_desc *desc) {
  if (!desc || !desc->project) return NULL;
  spfx_allocator a = desc->allocator.fn ? desc->allocator : (spfx_allocator){heap, NULL};
  ses_session *ses = ses_make(a, sizeof(*ses));
  ses->game.minute = -1;
  ses->allocator = a;
  ses->frame = ses_make(a, sizeof(ses_arena));
  ses->found = ses_make(a, sizeof(*ses->found));
  ses->frame->a = a;
  ses->updates = 1;
  ses->forget = desc->forget_unsaved;
  spfx_diag_sink diag = {project_diag, ses};
  ses->registry = spfx_registry_create(a, diag);
  ses->project = spfx_project_open(&(spfx_project_desc){.root = desc->project,
                                                        .allocator = a,
                                                        .diag = diag,
                                                        .user_dir = desc->user_dir,
                                                        .workers = -1,
                                                        .watch = true,
                                                        .keep_unsaved = !desc->forget_unsaved});
  if (ses->project) {
    ses->root = ses_dup(a, desc->project);
    ses->keeps = spfx_project_keeps_unsaved(ses->project); // Else the first update takes it for news.
    ses->store = spfx_project_store(ses->project);
    ses->env = spfx_project_script_env(ses->project);
    ses->listener = spfx_store_listen(ses->store, heard, ses);
    spfx_inspector_desc inspector = {
        .project = ses->project, .scripts = ses->env, .allocator = a, .diag = diag};
    ses->inspector = spfx_inspector_create(&inspector);
    ses->saved_inspector = spfx_inspector_create(&inspector);
    ses->commands = spfx_commands_create(a);
  }
  if (!ses->registry || !ses->env || !ses->project || !ses->listener || !ses->inspector ||
      !ses->saved_inspector || !ses->commands) {
    print_problems(ses);
    ses_close(ses);
    return NULL;
  }
  ses_assets_init(ses);
  spfx_id settings = spfx_project_find(ses->project, "project.toml");
  char name[256];
  if (!settings.value ||
      !spfx_doc_get_string(ses->store, (spfx_at){settings, {0}}, "name", name, sizeof(name)))
    snprintf(name, sizeof(name), "%s", ses_file_stem(ses, desc->project));
  ses->name = ses_dup(a, name);
  ses_assets_update(ses);
  // Without a scene the project is still open, and the problems say what is wrong.
  ses_open_scene(ses, first_scene(ses, desc->scene));
  ses_check_references(ses);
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
  // What is being dragged or typed is a change like any other.
  if (ses->store && spfx_doc_step_open(ses->store)) {
    if (!ses->forget) ses_settle(ses);
    if (spfx_doc_step_open(ses->store)) spfx_doc_cancel(ses->store);
  }
  if (ses->project && ses->scene.value) spfx_project_set_focus(ses->project, ses->scene);
  if (ses->project) ses_scene_close(ses);
  spfx_inspector_destroy(ses->inspector);
  spfx_inspector_destroy(ses->saved_inspector);
  spfx_commands_destroy(ses->commands);
  if (ses->listener) spfx_store_unlisten(ses->store, ses->listener);
  // What closing says about unsaved changes. The project says it again when it is opened the next time.
  ses_problems_free(ses);
  spfx_project_close(ses->project);
  print_problems(ses);
  spfx_registry_destroy(ses->registry);
  ses_trails_free(ses, &ses->game.runs[0]);
  ses_trails_free(ses, &ses->game.runs[1]);
  ses_problems_free(ses);
  ses_choices_free(ses);
  SES_FREE(a, &ses->names);
  SES_FREE(a, &ses->objects);
  SES_FREE(a, &ses->returned);
  SES_FREE(a, &ses->selection);
  SES_FREE(a, &ses->found->all);
  ses_release(a, ses->found, sizeof(*ses->found));
  SES_FREE(a, &ses->sizes);
  SES_FREE(a, &ses->live.items);
  SES_FREE(a, &ses->live.bytes);
  SES_FREE(a, &ses->held.things);
  SES_FREE(a, &ses->held.before);
  ses_clip_free(ses, &ses->clip);
  ses_copy_free(a, ses->why);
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
    ses->scene_name = ses_dup(ses->allocator, ses_file_stem(ses, info.path));
  }
  // With unsaved changes the scene outlives its file, and saving brings the file back.
  if (type != SPFX_PROJECT_REMOVED || spfx_store_state(ses->store, ses->scene) != SPFX_DOC_NONE) return;
  ses_play_stop(ses);
  ses_say(ses, SPFX_WARNING, "editor.scene-gone", "Open another scene, or put the file back.",
          "The scene %s is gone.", ses_scene_name(ses));
  ses_scene_close(ses);
}

static void take_events(ses_session *ses) {
  spfx_project_event event;
  bool any = false;
  while (spfx_project_next_event(ses->project, &event)) {
    any = true;
    if (event.type == SPFX_PROJECT_COOKED) {
      ses_problems_forget_cooked(ses, event.asset);
      spfx_asset_info info; // Only now it is known what is in it.
      ses->parts_unchecked |=
          spfx_project_asset(ses->project, event.asset, &info) && !strcmp(info.type, "model");
    }
    if (event.type == SPFX_PROJECT_RELOADED) ses_problems_forget_file(ses, event.asset);
    ses->unchecked |= event.type == SPFX_PROJECT_RELOADED || event.type == SPFX_PROJECT_REMOVED;
    if (ses->edit && event.asset.value == ses->scene.value) take_scene_event(ses, event.type);
  }
  if (any) {
    ses->unsaved_known = false;
    ses_changed(ses, true, true);
    ses_problems_refresh(ses);
    if (ses->app) spfx_app_redraw(ses->app); // What is shown of files may be different now.
  }
  ses->events++;
  if (spfx_doc_step_open(ses->store)) return;
  if (ses->unchecked)
    ses_check_references(ses);
  else if (ses->parts_unchecked)
    ses_check_parts(ses);
}

void ses_update(ses_session *ses, float dt) {
  if (!isfinite(dt) || dt < 0) dt = 0;
  ses_arena_reset(ses->frame);
  ses->updates++;
  spfx_project_update(ses->project);
  bool kept = ses->keeps;
  ses->keeps = spfx_project_keeps_unsaved(ses->project);
  if (ses->keeps && !kept) {
    bool window = ses_problems_forget_code(ses, "project.kept-changes-other-window");
    ses_problems_forget_code(ses, "project.kept-changes-waiting");
    if (ses->back) ses->back = window ? SES_BACK_FROM_WINDOW : SES_BACK_LATE;
  }
  take_events(ses);
  ses_assets_update(ses);
  ses_scripts_ask(ses); // After the update, which finds out anew whether anything is waited for.
  if (ses->edit) {      // It never ticks. This only frees what was removed from it.
    spfx_world_frame_begin(ses->edit, 1);
    spfx_world_frame_sync(ses->edit);
    spfx_world_frame_end(ses->edit);
  }
  ses_play_update(ses);
  ses_live_update(ses);
  ses_selection_update(ses);
  ses_camera_update(ses, dt);
  if (ses->app && ses_busy(ses)) spfx_app_redraw(ses->app);
}

bool ses_busy(const ses_session *ses) {
  return ses->waiting || (ses->reading && ses->updates <= ses->reading) || ses->view.moving ||
         ses->view.zoom_left != 0 || ses->game.state == SES_STARTING || ses->game.state == SES_PLAYING;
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
  size_t count = spfx_store_documents(ses->store, NULL, 0), dirty = 0;
  spfx_id *ids = ses_arena_alloc(ses->frame, count * sizeof(*ids));
  count = spfx_store_documents(ses->store, ids, count);
  for (size_t i = 0; i < count; i++)
    if (spfx_store_dirty(ses->store, ids[i])) ids[dirty++] = ids[i];
  ses_problems_forget_save(ses); // This one says anew what still can't be saved.
  bool good = spfx_project_save(ses->project);
  ses_changed(ses, false, false);
  // What is on disk now is what was chosen here, also if other files could not be saved. Edits that still
  // wait for their file weren't.
  if (good) ses_problems_forget_code(ses, "document.conflict");
  for (size_t i = 0; i < dirty; i++)
    if (!spfx_store_dirty(ses->store, ids[i])) ses_problems_forget_dropped(ses, ids[i]);
  return good;
}

ses_back ses_came_back(ses_session *ses) {
  ses_back back = ses->back;
  ses->back = SES_BACK_NOT;
  return back;
}

bool ses_can_revert(const ses_session *ses) {
  return !ses_playing(ses) && ses->edit && spfx_project_can_revert(ses->project, ses->scene);
}

bool ses_revert(ses_session *ses) {
  if (!ses_can_edit(ses) || !ses_can_revert(ses)) return false;
  bool good = spfx_project_revert(ses->project, ses->scene, "Go back to the saved version");
  ses->unsaved_known = false;
  ses_selection_update(ses);
  if (good) ses_problems_forget_dropped(ses, ses->scene);
  ses_changed(ses, true, true);
  return good;
}

bool ses_file_unsaved(const ses_session *ses, spfx_id file) {
  return spfx_store_dirty(ses->store, file);
}

// ---- Undo ----

// Only steps of the scene that is open, which a person can see go back. A zero ID would mean every document.
static bool has_history(const ses_session *ses) {
  return !ses_playing(ses) && ses->scene.value;
}

const char *ses_undo_label(const ses_session *ses) {
  return has_history(ses) ? spfx_doc_undo_label(ses->store, ses->scene) : NULL;
}

const char *ses_redo_label(const ses_session *ses) {
  return has_history(ses) ? spfx_doc_redo_label(ses->store, ses->scene) : NULL;
}

bool ses_can_undo(const ses_session *ses) {
  bool changing = ses->live.on || ses->held.hold == SES_HOLD_MOVE;
  return has_history(ses) && (changing || spfx_doc_undo_label(ses->store, ses->scene));
}

static bool step(ses_session *ses, bool (*take)(spfx_store *store, spfx_id focus)) {
  if (!has_history(ses)) return false;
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
  bool good = take(ses->store, ses->scene);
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
