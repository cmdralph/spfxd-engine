// Looks for everything in a project that would go wrong later: files that can't be read, IDs that two files
// share, and references that lead nowhere.
#include "document/store.h"
#include "import/cook.h"

#include <stdio.h>

// What one text holds and points at.
typedef struct mention {
  spfx_id object;
  int line;
  spfx_ref ref;
  const char *hint;
} mention;

typedef BAS_ARRAY(mention) mentions;
typedef BAS_ARRAY(spfx_diag) diags;

// What a check learned of one file, kept until the file or its unsaved document changes. Only reading and
// parsing are kept: what follows from them is worked out anew by every check.
struct prj_checked {
  bas_arena arena; // Holds the three lists and their strings.

  // Of the look for damage: the text on disk it saw, and what it found.
  bool examined, damaged;
  prj_stamp disk;

  // Of the parsed text, and what it was parsed from.
  bool parsed;
  uint64_t revision; // Of the open document; zero for one that isn't open.
  prj_stamp stamp;   // Of the text on disk.
  spfx_id id;
  bool quiet;
  bool readable;    // All of it could be read, so an object that isn't in it is gone.
  spfx_id *objects; // As derive(document, object).
  mention *mentions;
  spfx_diag *said; // What reading it reported.
  int object_count, mention_count, said_count;
};

typedef struct reference {
  const prj_file *file;
  const mention *to;
} reference;

typedef struct check {
  spfx_project *project;
  bas_map read;      // Documents whose objects are known.
  bas_map strangers; // Files that aren't ours and are referred to.
  bas_map objects;   // Of those, by derive(document, object).
  bas_map wanted;    // Files that are gone and referred to.
  BAS_ARRAY(reference) references;
  size_t repeated;  // Errors that were reported before.
  tls_os_list disk; // What the folder holds now.
  bas_map listed;   // Hash of a path to its index in disk + 1.
} check;

void prj_check_forget(spfx_project *project, prj_file *file) {
  if (!file->checked) return;
  bas_arena_free(&file->checked->arena);
  BAS_DELETE(project->allocator, file->checked);
  file->checked = NULL;
}

void prj_check_forget_all(spfx_project *project) {
  for (int i = 0; i < project->files.count; i++) prj_check_forget(project, project->files.items[i]);
}

void prj_command_over(spfx_project *project) {
  if (--project->in_command) return;
  for (int i = 0; i < project->files.count; i++) {
    prj_file *file = project->files.items[i];
    file->said_problem = PRJ_FINE;
    file->copy_said = false;
  }
}

// ---- Reading one file ----

typedef struct reading {
  spfx_project *project;
  struct prj_checked *kept;
  mentions found;
  diags said;
  // Of the entry being looked at.
  mention at;
  bool inside; // It belongs to a prefab, so object IDs in it are that one's.
} reading;

static const char *keep_text(reading *r, const char *text) {
  return text ? bas_arena_strdup(&r->kept->arena, bas_str(text)) : NULL;
}

static void hear(void *user, const spfx_diag *diag) {
  reading *r = user;
  spfx_diag kept = *diag;
  kept.code = keep_text(r, diag->code);
  kept.message = keep_text(r, diag->message);
  kept.hint = keep_text(r, diag->hint);
  kept.path = keep_text(r, diag->path);
  BAS_PUSH(r->project->allocator, &r->said, kept);
}

static void collect(void *user, const spfx_ref *ref, const char *hint) {
  reading *r = user;
  if (r->inside && !ref->asset.value) return;
  mention found = r->at;
  found.ref = *ref;
  found.hint = keep_text(r, hint);
  BAS_PUSH(r->project->allocator, &r->found, found);
}

// A setting of the project, or of one of its input actions, that nothing reads is kept, but is nearly always
// a typing mistake.
static void look_at_settings(reading *r, const doc_tree *tree) {
  const spfx_doc_schema *schema = r->project->schema;
  if (!schema || strcmp(tree->type, "project") != 0) return;
  for (const doc_object *object = &tree->root; object; object = doc_next(object)) {
    const char *kind = object->id.value ? object->kind.ptr : "";
    if (*kind && strcmp(kind, "action") != 0) continue;
    for (int i = 0; i < object->entries.count; i++) {
      const doc_entry *entry = &object->entries.items[i];
      spfx_doc_field_rule rule;
      if (!entry->value.ptr || !strcmp(entry->key.ptr, "spfx") || !strcmp(entry->key.ptr, "id") ||
          doc_rule(schema, tree->type, kind, entry->key.ptr, &rule))
        continue;
      char message[256];
      snprintf(message, sizeof(message), "%s has no setting called \"%.*s\".",
               *kind ? "An input action" : "The project", 128, entry->key.ptr);
      hear(r, &(spfx_diag){.severity = SPFX_WARNING,
                           .code = "project.unknown-setting",
                           .message = message,
                           .hint = "Check how it is spelled, or remove it.",
                           .path = tree->path,
                           .asset = tree->id,
                           .object = object->id,
                           .line = entry->line});
    }
  }
}

static void look_through(reading *r, const prj_file *file, const doc_tree *tree) {
  struct prj_checked *kept = r->kept;
  BAS_ARRAY(spfx_id) objects = {0};
  // An object that isn't found in a damaged file may just be unreadable.
  kept->readable = tree->state == SPFX_DOC_OK;
  for (const doc_object *object = &tree->root; object; object = doc_next(object)) {
    if (object->id.value) BAS_PUSH(r->project->allocator, &objects, spfx_id_derive(file->id, object->id));
    for (int i = 0; i < object->entries.count && !tree->script; i++) {
      const doc_entry *entry = &object->entries.items[i];
      if (!entry->value.ptr) continue;
      r->at = (mention){.object = object->id, .line = entry->line};
      r->inside = !strncmp(entry->key.ptr, "inside.", 7);
      prj_each_reference(entry->value.ptr, entry->value.len, collect, r);
    }
  }
  look_at_settings(r, tree);
  kept->object_count = objects.count;
  if (objects.count) {
    kept->objects = bas_arena_alloc(&kept->arena, sizeof(spfx_id) * (size_t)objects.count);
    memcpy(kept->objects, objects.items, sizeof(spfx_id) * (size_t)objects.count);
  }
  BAS_ARRAY_FREE(r->project->allocator, &objects);
}

// The text as it is now, or the damaged text on disk that the store refuses to write. NOT_FOUND also for a
// picture or sound that has no sidecar yet. Any other failure is reported.
static tls_os_status current_text(spfx_project *project, const prj_file *file, const char *path,
                                  tls_os_data *out) {
  if (prj_read_text(project, file, out) == TLS_OS_OK) return TLS_OS_OK;
  tls_os_status status =
      project->os.read_file(project->os.user, project->root, path, PRJ_MAX_TEXT, project->allocator, out);
  if (status != TLS_OS_OK && status != TLS_OS_NOT_FOUND)
    bas_report(project->diag,
               (spfx_diag){.severity = SPFX_ERROR,
                           .code = "project.unreadable",
                           .hint = "Check that you may open it and that it isn't larger than 64 MiB.",
                           .path = path,
                           .asset = file->id},
               "This file can't be read: %s.", tls_os_explain(status));
  return status;
}

// Reads and parses a file unless what is kept of it is still right.
static void read_file(check *c, const prj_file *file, const char *path, prj_stamp stamp, bool keepable) {
  spfx_project *project = c->project;
  struct prj_checked *kept = file->checked;
  uint64_t revision = doc_store_revision(project->store, file->id);
  bool quiet = !prj_usable(project, file);
  if (kept->parsed && keepable && kept->revision == revision && kept->id.value == file->id.value &&
      kept->quiet == quiet && prj_stamp_equal(&kept->stamp, &stamp))
    return;
  bas_arena_reset(&kept->arena);
  kept->parsed = kept->readable = false;
  kept->object_count = kept->mention_count = kept->said_count = 0;
  tls_os_data text;
  tls_os_status status = current_text(project, file, path, &text);
  if (status != TLS_OS_OK && status != TLS_OS_NOT_FOUND) return;
  reading r = {.project = project, .kept = kept};
  if (status == TLS_OS_OK) {
    doc_context context = {
        .allocator = project->allocator, .schema = project->schema, .diag = {hear, &r}, .quiet = quiet};
    doc_tree *tree = doc_parse(&context, path, file->id, text.bytes, text.size);
    tls_os_data_free(project->allocator, &text);
    if (tree) look_through(&r, file, tree);
    doc_tree_free(tree);
  }
  kept->mention_count = r.found.count;
  if (r.found.count) {
    kept->mentions = bas_arena_alloc(&kept->arena, sizeof(mention) * (size_t)r.found.count);
    memcpy(kept->mentions, r.found.items, sizeof(mention) * (size_t)r.found.count);
  }
  kept->said_count = r.said.count;
  if (r.said.count) {
    kept->said = bas_arena_alloc(&kept->arena, sizeof(spfx_diag) * (size_t)r.said.count);
    memcpy(kept->said, r.said.items, sizeof(spfx_diag) * (size_t)r.said.count);
  }
  BAS_ARRAY_FREE(project->allocator, &r.found);
  BAS_ARRAY_FREE(project->allocator, &r.said);
  kept->parsed = keepable;
  kept->revision = revision;
  kept->stamp = stamp;
  kept->id = file->id;
  kept->quiet = quiet;
}

// ---- What changed ----

static bool enter_folder(void *user, const char *path) {
  (void)user;
  return !prj_ignored(path);
}

// One walk through the folder costs a small part of asking about its files one by one.
static void list_disk(check *c) {
  spfx_project *project = c->project;
  if (project->os.list(project->os.user, project->root, "", &(tls_os_list_desc){.enter = enter_folder},
                       project->allocator, &c->disk) != TLS_OS_OK)
    return; // Then each file is asked about.
  for (int i = 0; i < c->disk.count; i++)
    bas_map_set(&c->listed, bas_hash_str(bas_str(c->disk.items[i].path)) | 1, (uint64_t)i + 1);
}

// The stamp of a file as it is now. False if it can't be told, and then nothing of the file is kept.
static bool stamp_of(const check *c, const char *path, prj_stamp *stamp) {
  const spfx_project *project = c->project;
  uint64_t at;
  if (bas_map_get(&c->listed, bas_hash_str(bas_str(path)) | 1, &at)) {
    const tls_os_entry *entry = &c->disk.items[at - 1];
    if (entry->info.kind == TLS_KIND_FILE && !strcmp(entry->path, path)) {
      prj_stamp_of(stamp, TLS_OS_OK, &entry->info);
      return true;
    }
  }
  // Not listed under this spelling, or no ordinary file.
  tls_os_info info;
  tls_os_status status = project->os.info(project->os.user, project->root, path, &info);
  prj_stamp_of(stamp, status, &info);
  return status == TLS_OS_OK || status == TLS_OS_NOT_FOUND;
}

// ---- Checking ----

// Counts a damaged file, which is reported only if nobody did so before.
static void check_damage(check *c, prj_file *file, const char *path, prj_stamp stamp, bool keepable) {
  spfx_project *project = c->project;
  // An open document without damage was looked through when it was read.
  if (!prj_damaged(file) && spfx_store_state(project->store, file->id) != SPFX_DOC_NONE) return;
  struct prj_checked *kept = file->checked;
  if (kept->examined && keepable && kept->damaged == prj_damaged(file) &&
      prj_stamp_equal(&kept->disk, &stamp)) {
    c->repeated += kept->damaged;
    return;
  }
  kept->examined = kept->damaged = false;
  tls_os_data text;
  tls_os_status status =
      project->os.read_file(project->os.user, project->root, path, PRJ_MAX_TEXT, project->allocator, &text);
  if (status == TLS_OS_OK) {
    size_t errors = project->errors;
    kept->damaged = prj_examine(project, file, text.bytes, text.size);
    if (kept->damaged && project->errors == errors) c->repeated++;
    tls_os_data_free(project->allocator, &text);
  }
  kept->examined = keepable && (status == TLS_OS_OK || status == TLS_OS_NOT_FOUND);
  kept->disk = stamp;
}

static void check_file(check *c, prj_file *file) {
  spfx_project *project = c->project;
  // A command doesn't repeat what opening the project or a later change already said.
  if (file->problem != PRJ_FINE) {
    if (!project->in_command || file->said_problem != file->problem)
      prj_report_problem(project, file);
    else
      c->repeated += file->problem != PRJ_LINK && file->problem != PRJ_BAD_NAME;
    return;
  }
  if (prj_is_copy(file) && !prj_file_missing(file)) {
    if (project->in_command && file->copy_said)
      c->repeated++;
    else
      prj_report_copy(project, file, SPFX_ERROR);
  }
  char buffer[TLS_PATH_BUFFER];
  const char *path = prj_text_path(file, buffer);
  if (!file->checked) {
    file->checked = BAS_NEW(project->allocator, struct prj_checked);
    bas_arena_init(&file->checked->arena, project->allocator, 256);
  }
  // Whether it was changed, without reading it.
  prj_stamp stamp;
  bool keepable = stamp_of(c, path, &stamp);
  check_damage(c, file, path, stamp, keepable);
  if (prj_stranger(file)) return;
  read_file(c, file, path, stamp, keepable);
  const struct prj_checked *kept = file->checked;
  for (int i = 0; i < kept->said_count; i++)
    bas_report(project->diag, kept->said[i], "%s", kept->said[i].message);
  if (kept->readable) bas_map_set(&c->read, file->id.value, 1);
  for (int i = 0; i < kept->object_count; i++) bas_map_set(&c->objects, kept->objects[i].value, 1);
  for (int i = 0; i < kept->mention_count; i++) {
    reference found = {file, &kept->mentions[i]};
    BAS_PUSH(project->allocator, &c->references, found);
  }
}

// What a file left behind that is gone, unless something refers to the file and has said so.
static void check_leftover(const check *c, const prj_file *file) {
  if (file->problem != PRJ_FINE || !prj_file_missing(file) || !file->sidecar.there ||
      bas_map_get(&c->wanted, file->id.value, NULL))
    return;
  char path[TLS_PATH_BUFFER];
  bas_report(c->project->diag,
             (spfx_diag){.severity = SPFX_WARNING,
                         .code = "project.lost-sidecar",
                         .hint = "Put the file back beside it, or delete it.",
                         .path = prj_text_path(file, path),
                         .asset = file->id},
             "The file this belongs to is gone.");
}

// The file a reference means, though it is not one of ours, or NULL. Its ID may stand nowhere.
static prj_file *stranger_for(const spfx_project *project, prj_file *target, const char *hint) {
  char normal[TLS_PATH_MAX + 1];
  if (!target && hint[0] && !tls_path_normalise(bas_str(hint), normal)) target = prj_file_at(project, normal);
  return target && !prj_file_missing(target) && prj_stranger(target) ? target : NULL;
}

static void check_reference(check *c, const reference *r) {
  spfx_project *project = c->project;
  const mention *to = r->to;
  spfx_id doc = to->ref.asset.value ? to->ref.asset : r->file->id;
  prj_file *target = prj_file_of(project, doc), *stranger = stranger_for(project, target, to->hint);
  if (stranger) {
    if (bas_map_get(&c->strangers, stranger->id.value, NULL)) return;
    bas_map_set(&c->strangers, stranger->id.value, 1);
    c->repeated += stranger->stranger_said;
    prj_report_stranger(project, stranger);
    return;
  }
  char hint[TLS_PATH_MAX + 128], path[TLS_PATH_BUFFER];
  spfx_diag diag = {.severity = SPFX_ERROR,
                    .code = "project.missing-asset",
                    .path = prj_text_path(r->file, path),
                    .asset = r->file->id,
                    .object = to->object,
                    .line = to->line};
  if (!target || !cok_exists(project, target)) {
    if (target) bas_map_set(&c->wanted, target->id.value, 1);
    const char *name = to->hint[0] ? to->hint : target ? target->path : NULL;
    if (name)
      snprintf(hint, sizeof(hint), "Put \"%.*s\" back as it was, or choose another file here.", TLS_PATH_MAX,
               name);
    diag.hint = name ? hint : "Put the file back as it was, or choose another one here.";
    bas_report(project->diag, diag, "This refers to a file that isn't in the project.");
    return;
  }
  // Only the first ID is an object of that document; the rest are inside prefabs.
  if (!to->ref.depth || !bas_map_get(&c->read, doc.value, NULL) ||
      bas_map_get(&c->objects, spfx_id_derive(doc, to->ref.object[0]).value, NULL))
    return;
  diag.code = "project.missing-object";
  diag.hint = "Choose another object here, or bring the old one back.";
  if (to->hint[0])
    bas_report(project->diag, diag, "This refers to an object that is gone: \"%s\".", to->hint);
  else
    bas_report(project->diag, diag, "This refers to an object that is gone.");
}

size_t spfx_project_check(spfx_project *project) {
  // A document just made is one of the files that references may name.
  prj_adopt_documents(project, false);
  prj_flush_changes(project);
  size_t before = project->errors;
  check c = {.project = project};
  bas_map_init(&c.read, project->allocator);
  bas_map_init(&c.strangers, project->allocator);
  bas_map_init(&c.objects, project->allocator);
  bas_map_init(&c.wanted, project->allocator);
  bas_map_init(&c.listed, project->allocator);
  list_disk(&c);
  for (int i = 0; i < project->files.count; i++) check_file(&c, project->files.items[i]);
  for (int i = 0; i < c.references.count; i++) check_reference(&c, &c.references.items[i]);
  for (int i = 0; i < project->files.count; i++) check_leftover(&c, project->files.items[i]);
  BAS_ARRAY_FREE(project->allocator, &c.references);
  bas_map_free(&c.read);
  bas_map_free(&c.strangers);
  bas_map_free(&c.objects);
  bas_map_free(&c.wanted);
  bas_map_free(&c.listed);
  tls_os_list_free(&c.disk);
  return project->errors - before + c.repeated;
}
