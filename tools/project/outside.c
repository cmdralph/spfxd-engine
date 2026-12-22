// What other programs do to the project's files, and what this one does to its documents: both end up here
// and are passed on to whoever built something from them.
#include "document/model.h"
#include "import/cook.h"
#include "project/project.h"

#include <stdio.h>

void prj_outside_start(spfx_project *project) {
  tls_os_status status = tls_watch_create(project->allocator, project->root, &project->watch);
  if (status == TLS_OS_OK) return;
  bas_report(project->diag,
             (spfx_diag){.severity = SPFX_WARNING,
                         .code = "project.watch",
                         .hint = "Open the project again after changing files with another program."},
             "Changes made by other programs won't be noticed: %s.", tls_os_explain(status));
}

void prj_outside_stop(spfx_project *project) {
  tls_watch_destroy(project->watch);
  project->watch = NULL;
}

// Only files that count make the project wait for quiet: a program that logs into .git doesn't.
static bool add_hints(spfx_project *project, const tls_changes *changes) {
  if (changes->rescan) {
    tls_path_set_rescan(&project->hints);
    return true;
  }
  bool any = false;
  for (int i = 0; i < changes->count; i++) {
    if (prj_ignored(changes->paths[i])) continue;
    tls_path_set_add(&project->hints, changes->paths[i]);
    any = true;
  }
  return any;
}

void prj_outside_update(spfx_project *project) {
  tls_changes changes;
  uint64_t now = project->os.clock_ns(project->os.user);
  if (project->watch && tls_watch_poll(project->watch, &changes) && add_hints(project, &changes))
    project->last_hint_ns = now;
  bool waiting = project->hints.rescan || project->hints.paths.count;
  if (!waiting) {
    project->hinted = false;
    return;
  }
  if (!project->hinted) {
    project->hinted = true;
    project->first_hint_ns = project->last_hint_ns = now;
  }
  bool quiet = now - project->last_hint_ns >= (uint64_t)PRJ_QUIET_MS * 1000000 ||
               now - project->first_hint_ns >= (uint64_t)PRJ_QUIET_MAX_MS * 1000000;
  if (!quiet || spfx_doc_step_open(project->store)) return;
  project->hinted = false;
  // The sync may add hints for the next time, so it reads from a set of its own.
  tls_path_set taken;
  tls_path_set_init(&taken, project->allocator);
  if (tls_path_set_take(&project->hints, &taken, &changes)) {
    static const char *const everything[] = {""};
    prj_sync(project, changes.rescan ? everything : changes.paths, changes.rescan ? 1 : changes.count);
  }
  tls_path_set_free(&taken);
}

// ---- Documents ----

static bool same_hash(const tls_sha256 *a, const tls_sha256 *b) {
  return !memcmp(a, b, sizeof(*a));
}

// For text that has no mistake of its own but doesn't fit the open document.
static prj_take refuse(spfx_project *project, prj_file *file, const tls_sha256 *hash, const char *why) {
  file->refused = *hash;
  bas_report(project->diag,
             (spfx_diag){.severity = SPFX_ERROR,
                         .code = "project.damaged-outside",
                         .hint =
                             "Undo the other program's change. Until then the last good version is used and "
                             "it can't be saved.",
                         .path = file->path,
                         .asset = file->id},
             "Another program changed this file, and now %s.", why);
  prj_event(project, SPFX_PROJECT_DAMAGED, file->id);
  return PRJ_TAKE_DAMAGED;
}

// A document that was damaged or of a newer format when it was opened can only become the mended text step by
// step if its first line stays the same.
static bool can_follow(const spfx_store *store, spfx_id doc) {
  if (spfx_store_state(store, doc) != SPFX_DOC_DAMAGED && spfx_store_state(store, doc) != SPFX_DOC_NEWER)
    return true;
  char now[80] = "", wanted[80];
  spfx_doc_get_string(store, (spfx_at){.doc = doc}, "spfx", now, sizeof(now));
  snprintf(wanted, sizeof(wanted), "%s %d", spfx_store_type(store, doc), DOC_FORMAT);
  return !strcmp(now, wanted);
}

// Takes the text into the open document, with the ID it has here. Negative if it can't be read.
static int reload(spfx_project *project, const prj_file *file, const void *text, size_t size) {
  if (!prj_is_copy(file)) return spfx_store_reload(project->store, file->id, text, size);
  tls_os_data own = {bas_alloc(project->allocator, size + 1), size};
  if (size) memcpy(own.bytes, text, size);
  own.bytes[size] = 0;
  int conflicts = -1;
  if (prj_own_text(project, file, &own))
    conflicts = spfx_store_reload(project->store, file->id, own.bytes, own.size);
  tls_os_data_free(project->allocator, &own);
  return conflicts;
}

bool prj_drop_document(spfx_project *project, prj_file *file) {
  if (!spfx_store_removed(project->store, file->id)) return false;
  file->known = false;
  prj_link_dropped(project, file->id);
  return true;
}

prj_take prj_take_in(spfx_project *project, prj_file *file, const void *text, size_t size) {
  spfx_store *store = project->store;
  tls_sha256 hash = tls_sha256_of(text, size);
  if (same_hash(&hash, &file->hash)) {
    file->refused = (tls_sha256){0};
    spfx_doc_state state = spfx_store_state(store, file->id);
    if (state == SPFX_DOC_OK) file->faulty = (tls_sha256){0};
    if (state != SPFX_DOC_MISSING) return PRJ_TAKE_SAME;
  }
  if (prj_examine(project, file, text, size)) {
    file->refused = hash;
    return PRJ_TAKE_DAMAGED;
  }
  if (same_hash(&hash, &file->refused)) return PRJ_TAKE_DAMAGED;
  if (spfx_doc_step_open(store)) return PRJ_TAKE_LATER;
  char path[TLS_PATH_BUFFER];
  prj_identity found = prj_identify(project, prj_text_path(file, path), text, size);
  if (!found.type) return refuse(project, file, &hash, "it is no project file");
  if (strcmp(found.type, spfx_store_type(store, file->id)) != 0) {
    // It is loaded anew when someone needs it.
    if (spfx_store_dirty(store, file->id) || !prj_drop_document(project, file))
      return refuse(project, file, &hash, "it is another kind of document");
  } else if (!can_follow(store, file->id) && prj_drop_document(project, file)) {
    file->refused = (tls_sha256){0};
  } else {
    int conflicts = reload(project, file, text, size);
    if (conflicts < 0) return refuse(project, file, &hash, "it can't be read");
    file->hash = hash;
    file->refused = (tls_sha256){0};
    if (conflicts) {
      file->conflicted = true;
      prj_event(project, SPFX_PROJECT_CONFLICT, file->id);
      return PRJ_TAKE_CONFLICT;
    }
  }
  prj_event(project, SPFX_PROJECT_RELOADED, file->id);
  return PRJ_TAKE_DONE;
}

void prj_take_removal(spfx_project *project, prj_file *file) {
  if (spfx_store_state(project->store, file->id) == SPFX_DOC_NONE) return;
  file->hash = file->refused = (tls_sha256){0};
  if (prj_drop_document(project, file)) return;
  bool gone = prj_file_missing(file);
  bas_report(project->diag,
             (spfx_diag){.severity = SPFX_WARNING,
                         .code = "project.removed-unsaved",
                         .hint = "Saving writes it again.",
                         .path = file->path,
                         .asset = file->id},
             gone ? "Another program removed this file, which has unsaved changes here."
                  : "Another program removed this file's settings, which have unsaved changes here.");
}

// ---- Edits ----

void prj_edit_listener(void *user, const spfx_doc_edit *edit, spfx_doc_origin origin) {
  (void)origin;
  spfx_project *project = user;
  if (!edit)
    project->edits_over = true;
  else if (edit->at.doc.value)
    bas_map_set(&project->edited, edit->at.doc.value, 1);
}

// Moves the edits of finished steps to what is to be told.
static void take_edits(spfx_project *project) {
  if (!project->edits_over) return;
  project->edits_over = false;
  if (!project->edited.count) return;
  project->revision++;
  for (uint32_t i = 0; i < project->edited.capacity; i++)
    if (project->edited.keys[i]) bas_map_set(&project->touched, project->edited.keys[i], 1);
  bas_map_clear(&project->edited);
}

void prj_flush_changes(spfx_project *project) {
  take_edits(project);
  if (!project->touched.count && !project->files_changed) return;
  // Taken first: a callback may ask for a blob, which comes back here.
  bas_map touched = project->touched;
  bool files_changed = project->files_changed;
  bas_map_init(&project->touched, project->allocator);
  project->files_changed = false;
  for (int i = 0; i < project->attachments.count; i++) {
    prj_attachment attachment = project->attachments.items[i];
    if (attachment.changed) attachment.changed(project, attachment.data);
  }
  if (files_changed) {
    cok_files_changed(project->cook);
    prj_index_write(project);
  }
  for (uint32_t i = 0; i < touched.capacity; i++)
    if (touched.keys[i]) cok_touch(project->cook, (spfx_id){touched.keys[i]});
  bas_map_free(&touched);
}
