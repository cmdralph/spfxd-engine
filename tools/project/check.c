// Looks for everything in a project that would go wrong later: files that can't be read, IDs that two files
// share, and references that lead nowhere.
#include "document/model.h"
#include "import/cook.h"

typedef struct reference {
  const prj_file *file;
  spfx_id object;
  int line;
  spfx_ref ref;
  const char *hint;
} reference;

typedef struct check {
  spfx_project *project;
  bas_arena hints;
  bas_map read;    // Documents whose objects are known.
  bas_map objects; // Of those, by derive(document, object).
  BAS_ARRAY(reference) references;
  // Of the entry being looked at.
  reference at;
  bool inside; // It belongs to a prefab, so object IDs in it are that one's.
} check;

static void collect(void *user, const spfx_ref *ref, const char *hint) {
  check *c = user;
  if (c->inside && !ref->asset.value) return;
  reference found = c->at;
  found.ref = *ref;
  found.hint = bas_arena_strdup(&c->hints, bas_str(hint));
  BAS_PUSH(c->project->allocator, &c->references, found);
}

static void look_through(check *c, const prj_file *file, const doc_tree *tree) {
  bas_map_set(&c->read, file->id.value, 1);
  for (const doc_object *object = &tree->root; object; object = doc_next(object)) {
    if (object->id.value) bas_map_set(&c->objects, spfx_id_derive(file->id, object->id).value, 1);
    for (int i = 0; i < object->entries.count && !tree->script; i++) {
      const doc_entry *entry = &object->entries.items[i];
      if (!entry->value.ptr) continue;
      c->at = (reference){.file = file, .object = object->id, .line = entry->line};
      c->inside = !strncmp(entry->key.ptr, "inside.", 7);
      prj_each_reference(entry->value.ptr, entry->value.len, collect, c);
    }
  }
}

// The text as it is now, or the damaged text on disk that the store refuses to write.
static bool current_text(spfx_project *project, const prj_file *file, const char *path, tls_os_data *out) {
  if (prj_read_text(project, file, out) == TLS_OS_OK) return true;
  tls_os_status status =
      project->os.read_file(project->os.user, project->root, path, PRJ_MAX_TEXT, project->allocator, out);
  if (status == TLS_OS_OK) return true;
  if (status != TLS_OS_NOT_FOUND) // An image without a sidecar yet has none.
    bas_report(project->diag,
               (spfx_diag){.severity = SPFX_ERROR,
                           .code = "project.unreadable",
                           .hint = "Check that you may open it and that it isn't larger than 64 MiB.",
                           .path = path,
                           .asset = file->id},
               "This file can't be read: %s.", tls_os_explain(status));
  return false;
}

static void check_file(check *c, const prj_file *file) {
  spfx_project *project = c->project;
  prj_report_problem(project, file);
  if (file->problem != PRJ_FINE) return;
  char buffer[TLS_PATH_BUFFER];
  const char *path = prj_text_path(file, buffer);
  if (prj_file_missing(file) && file->sidecar.there)
    bas_report(project->diag,
               (spfx_diag){.severity = SPFX_WARNING,
                           .code = "project.lost-sidecar",
                           .hint = "Put the file back beside it, or delete it.",
                           .path = path,
                           .asset = file->id},
               "The file this belongs to is gone.");
  tls_os_data text;
  if (!current_text(project, file, path, &text)) return;
  doc_context context = {.allocator = project->allocator, .schema = project->schema, .diag = project->diag};
  doc_tree *tree = doc_parse(&context, path, file->id, text.bytes, text.size);
  tls_os_data_free(project->allocator, &text);
  if (!tree) return;
  look_through(c, file, tree);
  doc_tree_free(tree);
}

static void check_reference(const check *c, const reference *r) {
  spfx_project *project = c->project;
  spfx_id doc = r->ref.asset.value ? r->ref.asset : r->file->id;
  const prj_file *target = prj_file_of(project, doc);
  char hint[TLS_PATH_MAX + 128], path[TLS_PATH_BUFFER];
  spfx_diag diag = {.severity = SPFX_ERROR,
                    .code = "project.missing-asset",
                    .path = prj_text_path(r->file, path),
                    .asset = r->file->id,
                    .object = r->object,
                    .line = r->line};
  if (!target || !cok_exists(project, target)) {
    const char *name = r->hint[0] ? r->hint : target ? target->path : NULL;
    if (name)
      snprintf(hint, sizeof(hint), "Put back \"%.*s\" with its ID, or choose another file here.", TLS_PATH_MAX,
               name);
    diag.hint = name ? hint : "Put the file back with its ID, or choose another one here.";
    bas_report(project->diag, diag, "This refers to a file that isn't in the project.");
    return;
  }
  // Only the first ID is an object of that document; the rest are inside prefabs.
  if (!r->ref.depth || !bas_map_get(&c->read, doc.value, NULL) ||
      bas_map_get(&c->objects, spfx_id_derive(doc, r->ref.object[0]).value, NULL))
    return;
  diag.code = "project.missing-object";
  diag.hint = "Choose another object here, or bring the old one back.";
  if (r->hint[0])
    bas_report(project->diag, diag, "This refers to an object that is gone: \"%s\".", r->hint);
  else
    bas_report(project->diag, diag, "This refers to an object that is gone.");
}

size_t spfx_project_check(spfx_project *project) {
  prj_flush_changes(project);
  size_t before = project->errors;
  check c = {.project = project};
  bas_arena_init(&c.hints, project->allocator, 0);
  bas_map_init(&c.read, project->allocator);
  bas_map_init(&c.objects, project->allocator);
  for (int i = 0; i < project->files.count; i++) check_file(&c, project->files.items[i]);
  for (int i = 0; i < c.references.count; i++) check_reference(&c, &c.references.items[i]);
  BAS_ARRAY_FREE(project->allocator, &c.references);
  bas_map_free(&c.read);
  bas_map_free(&c.objects);
  bas_arena_free(&c.hints);
  return project->errors - before;
}
