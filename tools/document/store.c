#include "document/store.h"

#include "os/os.h"

#include <stdio.h>

// ---- Reports ----

void doc_store_report(const spfx_store *store, spfx_severity severity, const char *code, spfx_at at,
                      const char *hint, const char *format, ...) {
  bas_arena scratch;
  bas_arena_init(&scratch, store->allocator, 512);
  va_list args;
  va_start(args, format);
  const char *message = bas_arena_vprintf(&scratch, format, args);
  va_end(args);
  const doc_file *file = doc_file_find(store, at.doc);
  bas_report(store->context.diag,
             (spfx_diag){.severity = severity,
                         .code = code,
                         .hint = hint,
                         .path = file ? file->tree->path : NULL,
                         .asset = at.doc,
                         .object = at.object},
             "%s", message);
  bas_arena_free(&scratch);
}

// ---- Life ----

spfx_store *spfx_store_create(const spfx_store_desc *desc) {
  spfx_store_desc d = desc ? *desc : (spfx_store_desc){0};
  spfx_allocator a = bas_allocator_or_default(d.allocator);
  spfx_store *store = a.fn(a.user, NULL, 0, sizeof(*store));
  if (!store) return NULL;
  *store = (spfx_store){
      .allocator = a, .random = d.random, .random_user = d.random_user, .now = d.now, .now_user = d.now_user};
  store->context = (doc_context){.allocator = a, .diag = d.diag};
  if (d.schema) {
    store->schema = *d.schema;
    store->context.schema = &store->schema;
  }
  bas_map_init(&store->files_by_id, a);
  bas_map_init(&store->open.last, a);
  return store;
}

void doc_file_free(spfx_store *store, doc_file *file) {
  doc_tree_free(file->tree);
  if (file->saved) bas_free(store->allocator, file->saved, file->saved_size + 1);
  BAS_DELETE(store->allocator, file);
}

void spfx_store_destroy(spfx_store *store) {
  if (!store) return;
  spfx_allocator a = store->allocator;
  for (int i = 0; i < store->files.count; i++) doc_file_free(store, store->files.items[i]);
  for (int i = 0; i < store->steps.count; i++) doc_step_free(store, &store->steps.items[i]);
  doc_step_free(store, &store->open);
  BAS_ARRAY_FREE(a, &store->files);
  BAS_ARRAY_FREE(a, &store->steps);
  BAS_ARRAY_FREE(a, &store->listeners);
  bas_map_free(&store->files_by_id);
  BAS_DELETE(a, store);
}

// Memory handed out starts with its own size, because the allocator wants it back.
#define HANDED_HEAD 16

void spfx_store_free(const spfx_store *store, void *memory) {
  if (!memory) return;
  char *start = (char *)memory - HANDED_HEAD;
  size_t size;
  memcpy(&size, start, sizeof(size));
  bas_free(store->allocator, start, size);
}

static bool random_bits(const spfx_store *store, uint64_t *out) {
  if (store->random) {
    *out = store->random(store->random_user);
    return true;
  }
  tls_os os = tls_os_system();
  if (os.random_u64(os.user, out) == TLS_OS_OK) return true;
  doc_store_report(store, SPFX_ERROR, "document.no-random", (spfx_at){0},
                   "Save your work and restart the computer.",
                   "The operating system gave no random number, so nothing new can get an ID.");
  return false;
}

spfx_id spfx_store_new_id(spfx_store *store) {
  for (;;) {
    uint64_t bits;
    if (!random_bits(store, &bits)) return (spfx_id){0};
    spfx_id id = doc_id_fold(bits);
    bool used = doc_file_find(store, id) != NULL;
    for (int i = 0; i < store->files.count && !used; i++)
      used = bas_map_get(&store->files.items[i]->tree->index, id.value, NULL);
    if (!used) return id;
  }
}

// ---- Files ----

doc_file *doc_file_find(const spfx_store *store, spfx_id doc) {
  uint64_t file;
  return bas_map_get(&store->files_by_id, doc.value, &file) ? (doc_file *)(uintptr_t)file : NULL;
}

static bool writable(const doc_file *file) {
  return file->tree->state == SPFX_DOC_OK || file->tree->state == SPFX_DOC_MISSING;
}

doc_file *doc_file_editable(spfx_store *store, spfx_id doc) {
  doc_file *file = doc_file_find(store, doc);
  if (!file) {
    doc_store_report(store, SPFX_ERROR, "document.not-open", (spfx_at){doc, {0}}, "Open the file first.",
                     "The document to change is not open.");
    return NULL;
  }
  if (writable(file)) return file;
  bool newer = file->tree->state == SPFX_DOC_NEWER;
  doc_store_report(store, SPFX_ERROR, "document.read-only", (spfx_at){doc, {0}},
                   newer ? "Open it with a newer version of SPFXD."
                         : "Repair the file in a text editor first.",
                   newer ? "This file was written by a newer version, so it can't be changed here."
                         : "This file has errors, so it can't be changed here.");
  return NULL;
}

void doc_file_set_saved(spfx_store *store, doc_file *file, const void *text, size_t size) {
  char *copy = bas_alloc(store->allocator, size + 1);
  if (size) memcpy(copy, text, size);
  copy[size] = 0;
  if (file->saved) bas_free(store->allocator, file->saved, file->saved_size + 1);
  file->saved = copy, file->saved_size = size;
  file->revision = ++store->revisions;
}

void doc_file_set_never_saved(spfx_store *store, doc_file *file) {
  if (file->saved) bas_free(store->allocator, file->saved, file->saved_size + 1);
  file->saved = NULL, file->saved_size = 0;
  file->revision = ++store->revisions;
}

bool doc_file_dirty(const spfx_store *store, doc_file *file) {
  if (!writable(file)) return false;
  if (!file->saved) return true;
  if (file->checked_revision == file->revision) return file->dirty;
  doc_text text = {store->allocator};
  doc_tree_write(file->tree, &text);
  file->dirty = text.len != file->saved_size || memcmp(text.ptr, file->saved, text.len) != 0;
  file->checked_revision = file->revision;
  doc_text_free(&text);
  return file->dirty;
}

void doc_file_attach(spfx_store *store, doc_file *file) {
  uint64_t id = file->tree->id.value;
  BAS_PUSH(store->allocator, &store->files, file);
  int at = store->files.count - 1;
  for (; at > 0 && store->files.items[at - 1]->tree->id.value > id; at--)
    store->files.items[at] = store->files.items[at - 1];
  store->files.items[at] = file;
  bas_map_set(&store->files_by_id, id, (uint64_t)(uintptr_t)file);
}

void doc_file_detach(spfx_store *store, doc_file *file) {
  bas_map_remove(&store->files_by_id, file->tree->id.value);
  for (int i = 0; i < store->files.count; i++) {
    if (store->files.items[i] != file) continue;
    store->files.count--;
    memmove(&store->files.items[i], &store->files.items[i + 1],
            sizeof(file) * (size_t)(store->files.count - i));
    break;
  }
}

static spfx_id open_tree(spfx_store *store, doc_tree *tree, const void *text, size_t size) {
  spfx_id id = tree->id;
  const doc_file *other = doc_file_find(store, id);
  if (other) {
    char written[SPFX_ID_TEXT_SIZE];
    spfx_id_format(id, written);
    doc_store_report(store, SPFX_ERROR, "document.already-open", (spfx_at){id, {0}},
                     "If one is a copy of the other, give it an ID of its own.",
                     "%s and %s have the same ID, %s.", tree->path, other->tree->path, written);
    doc_tree_free(tree);
    return (spfx_id){0};
  }
  doc_file *file = BAS_NEW(store->allocator, doc_file);
  file->tree = tree;
  file->revision = ++store->revisions;
  if (text) doc_file_set_saved(store, file, text, size);
  doc_file_attach(store, file);
  return id;
}

spfx_id spfx_store_load(spfx_store *store, const char *path, spfx_id unwritten_id, const void *text,
                        size_t size) {
  if (!doc_store_enter(store)) return (spfx_id){0};
  if (!unwritten_id.value) unwritten_id = spfx_store_new_id(store);
  if (!unwritten_id.value) return unwritten_id;
  doc_tree *tree = doc_parse(&store->context, path, unwritten_id, text, size);
  return tree ? open_tree(store, tree, text ? text : "", size) : (spfx_id){0};
}

spfx_id spfx_store_new(spfx_store *store, const char *type, const char *path) {
  if (!doc_store_enter(store)) return (spfx_id){0};
  spfx_id id = spfx_store_new_id(store);
  if (!id.value) return id;
  char id_text[SPFX_ID_TEXT_SIZE];
  spfx_id_format(id, id_text);
  bas_arena scratch;
  bas_arena_init(&scratch, store->allocator, 512);
  // What a script is follows from its path, so it starts empty.
  const char *text = "";
  if (type && doc_type_known(type))
    text = bas_arena_printf(&scratch, "spfx = \"%s %d\"\nid = \"%s\"\n", type, DOC_FORMAT, id_text);
  doc_context quiet = store->context;
  quiet.quiet = true;
  doc_tree *tree = doc_parse(&quiet, path, id, text, strlen(text));
  bas_arena_free(&scratch);
  if (tree && type && tree->state == SPFX_DOC_OK && strcmp(tree->type, type) == 0) {
    spfx_id made = open_tree(store, tree, NULL, 0);
    if (made.value && store->depth) doc_step_born(store, made);
    return made;
  }
  doc_tree_free(tree);
  doc_store_report(store, SPFX_ERROR, "document.unknown-type", (spfx_at){0}, NULL,
                   "\"%s\" can't be a new document of the type \"%s\".", path ? path : "", type ? type : "");
  return (spfx_id){0};
}

uint64_t doc_store_revision(const spfx_store *store, spfx_id doc) {
  const doc_file *file = doc_file_find(store, doc);
  return file ? file->revision : 0;
}

spfx_doc_state spfx_store_state(const spfx_store *store, spfx_id doc) {
  const doc_file *file = doc_file_find(store, doc);
  return file ? file->tree->state : SPFX_DOC_NONE;
}

const char *spfx_store_type(const spfx_store *store, spfx_id doc) {
  const doc_file *file = doc_file_find(store, doc);
  return file ? file->tree->type : NULL;
}

size_t spfx_store_documents(const spfx_store *store, spfx_id *out, size_t capacity) {
  size_t count = (size_t)store->files.count;
  for (size_t i = 0; i < BAS_MIN(count, capacity); i++) out[i] = store->files.items[i]->tree->id;
  return count;
}

const char *spfx_store_path(const spfx_store *store, spfx_id doc) {
  const doc_file *file = doc_file_find(store, doc);
  return file ? file->tree->path : NULL;
}

void spfx_store_moved(spfx_store *store, spfx_id doc, const char *path) {
  doc_file *file = doc_file_find(store, doc);
  if (file && path) file->tree->path = bas_arena_strdup(&file->tree->arena, bas_str(path));
}

bool spfx_store_dirty(const spfx_store *store, spfx_id doc) {
  doc_file *file = doc_file_find(store, doc);
  return file && doc_file_dirty(store, file);
}

char *spfx_store_write(const spfx_store *store, spfx_id doc, size_t *size) {
  const doc_file *file = doc_file_find(store, doc);
  if (size) *size = 0;
  if (!file || !writable(file)) return NULL;
  doc_text text = {store->allocator};
  static const char head[HANDED_HEAD] = {0};
  doc_text_add(&text, (spfx_str){head, HANDED_HEAD});
  doc_tree_write(file->tree, &text);
  memcpy(text.ptr, &text.capacity, sizeof(text.capacity));
  if (size) *size = text.len - HANDED_HEAD;
  return text.ptr + HANDED_HEAD;
}

void spfx_store_saved(spfx_store *store, spfx_id doc, const void *text, size_t size) {
  doc_file *file = doc_file_find(store, doc);
  if (!file || !writable(file) || (!text && size)) return;
  doc_file_set_saved(store, file, text, size);
  file->tree->state = SPFX_DOC_OK;
}

bool spfx_store_removed(spfx_store *store, spfx_id doc) {
  doc_file *file = doc_file_find(store, doc);
  if (!file || !doc_store_enter(store)) return false;
  if (store->depth) { // It may still be rolled back, which needs the document.
    doc_store_report(store, SPFX_ERROR, "document.step-open", (spfx_at){doc, {0}},
                     "Finish or cancel it first.",
                     "A removed file can't be taken in while a change is being made.");
    return false;
  }
  if (doc_file_dirty(store, file)) {
    file->tree->state = SPFX_DOC_MISSING;
    return false;
  }
  doc_file_detach(store, file);
  doc_file_free(store, file);
  store->serial++;
  return true;
}

// ---- Listeners ----

uint32_t spfx_store_listen(spfx_store *store, spfx_store_listen_fn fn, void *user) {
  if (!fn) return 0;
  doc_listener listener = {fn, user, ++store->last_token};
  BAS_PUSH(store->allocator, &store->listeners, listener);
  return listener.token;
}

void spfx_store_unlisten(spfx_store *store, uint32_t token) {
  for (int i = 0; i < store->listeners.count; i++) {
    if (store->listeners.items[i].token != token) continue;
    store->listeners.items[i].fn = NULL;
    // While they are being called the list must keep its order; the next call clears it up.
    if (store->notifying) return;
    memmove(&store->listeners.items[i], &store->listeners.items[i + 1],
            sizeof(doc_listener) * (size_t)(store->listeners.count - i - 1));
    store->listeners.count--;
    return;
  }
}

void doc_store_notify(spfx_store *store, const spfx_doc_edit *edit, spfx_doc_origin origin) {
  int kept = 0;
  for (int i = 0; i < store->listeners.count; i++)
    if (store->listeners.items[i].fn) store->listeners.items[kept++] = store->listeners.items[i];
  store->listeners.count = kept;
  store->notifying = true;
  for (int i = 0; i < kept; i++) {
    doc_listener listener = store->listeners.items[i]; // The list may grow meanwhile.
    if (listener.fn) listener.fn(listener.user, edit, origin);
  }
  store->notifying = false;
}

bool doc_store_enter(spfx_store *store) {
  if (!store->notifying) return true;
  doc_store_report(store, SPFX_ERROR, "document.edit-in-listener", (spfx_at){0},
                   "Remember what to do and do it once the change has been made.",
                   "A listener tried to change a document while being told about a change.");
  return false;
}

// ---- Edits with everyone told ----

static void made_edit(spfx_store *store, doc_file *file, doc_change *change, spfx_doc_origin origin,
                      doc_changes *made) {
  file->revision = ++store->revisions;
  doc_store_notify(store, &change->edit, origin);
  if (origin == SPFX_DOC_ORIGIN_EDIT) {
    doc_step_record(store, change);
  } else if (made) {
    BAS_PUSH(store->allocator, made, *change);
  } else {
    doc_change_free(store->allocator, change);
  }
}

doc_outcome doc_store_edit(spfx_store *store, const spfx_doc_edit *edit, doc_mode mode,
                           spfx_doc_origin origin, doc_changes *made, char why[DOC_WHY_SIZE]) {
  doc_file *file = doc_file_find(store, edit->at.doc);
  if (!file || !writable(file)) {
    snprintf(why, DOC_WHY_SIZE, "%s", file ? "its file can't be changed" : "its file is no longer open");
    return DOC_REFUSED;
  }
  doc_change change;
  doc_outcome outcome = doc_edit_make(&store->context, file->tree, edit, mode, &change, why);
  if (outcome == DOC_MADE) made_edit(store, file, &change, origin, made);
  return outcome;
}

void doc_store_settle(spfx_store *store, bas_map *seen, const spfx_doc_edit *edit, spfx_doc_origin origin,
                      doc_changes *made) {
  doc_file *file = doc_file_find(store, edit->at.doc);
  spfx_doc_edit settle[2];
  bas_arena scratch;
  bas_arena_init(&scratch, store->allocator, 512);
  doc_change change;
  char why[DOC_WHY_SIZE];
  int count = file ? doc_edit_settle(seen, file->tree, edit, settle, &scratch) : 0;
  for (int i = 0; i < count; i++)
    if (doc_edit_make(&store->context, file->tree, &settle[i], DOC_EXACT, &change, why) == DOC_MADE)
      made_edit(store, file, &change, origin, made);
  bas_arena_free(&scratch);
}

void doc_store_adopt(spfx_store *store, spfx_id doc, spfx_doc_origin origin, doc_changes *made) {
  doc_file *file = doc_file_find(store, doc);
  if (!file || !writable(file)) return;
  bas_arena scratch;
  bas_arena_init(&scratch, store->allocator, 512);
  spfx_doc_edit move;
  char why[DOC_WHY_SIZE];
  while (doc_edit_adopt(file->tree, &scratch, &move) &&
         doc_store_edit(store, &move, DOC_THEIRS, origin, made, why) == DOC_MADE) {
  }
  bas_arena_free(&scratch);
}
