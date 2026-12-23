// Unsaved edits across a close, for a program that asks for it: what was not saved is written to the user
// folder and put back when the project is opened again, still unsaved.
//
// Each document is kept with the text it was last saved as, so that what another program changes in between
// is merged with the edits, as it would be while the project is open. The list stays until the edits are
// saved: putting them back a second time changes nothing.
#include "document/model.h"
#include "document/store.h"
#include "project/project.h"

#include <SDL3/SDL.h>

#define MAGIC      "SPFXDRF1"
#define MAGIC_SIZE 8
#define HEAD       (MAGIC_SIZE + 8 + 8 + 4)
#define ITEM_HEAD  (8 + 1 + 1 + 2 + 4 + 4) // Then the type, the path and the two texts.
#define LIMIT      ((size_t)256 << 20)
#define MOST_TYPE  31

enum { BASED = 1, CONFLICTED = 2 };

// ---- The bytes ----

static void put(uint8_t **at, uint64_t value, int bytes) {
  for (int i = 0; i < bytes; i++) *(*at)++ = (uint8_t)(value >> (8 * i));
}

static uint64_t get(const uint8_t **at, int bytes) {
  uint64_t value = 0;
  for (int i = 0; i < bytes; i++) value |= (uint64_t)*(*at)++ << (8 * i);
  return value;
}

static void put_text(uint8_t **at, const void *text, size_t size) {
  if (size) memcpy(*at, text, size);
  *at += size;
}

// A copy with a NUL behind it.
static tls_os_data copy_of(spfx_allocator a, const void *text, size_t size) {
  uint8_t *bytes = bas_alloc(a, size + 1);
  if (size) memcpy(bytes, text, size);
  bytes[size] = 0;
  return (tls_os_data){bytes, size};
}

// NULL, or why the list can't hold the item beside `others` bytes. What it lets through, decoding takes.
static const char *fault_of(const prj_draft_item *item, size_t others) {
  size_t type = strlen(item->type), path = strlen(item->path), base = item->based ? item->base.size : 0;
  char normal[TLS_PATH_MAX + 1];
  if (!item->doc.value || !type || type > MOST_TYPE)
    return "can't be kept, because what kind of document it is can't be told";
  if (tls_path_normalise(bas_str(item->path), normal) || strcmp(normal, item->path) != 0)
    return "can't be kept, because its path can't be used";
  if (base > PRJ_MAX_TEXT || item->mine.size > PRJ_MAX_TEXT) return "are too large to keep for next time";
  if (ITEM_HEAD + type + path + base + item->mine.size > LIMIT - HEAD - sizeof(tls_sha256) - others)
    return "can't be kept, because there is too much beside them that is unsaved";
  return NULL;
}

static void put_item(uint8_t **at, const prj_draft_item *item) {
  size_t type = strlen(item->type), path = strlen(item->path), base = item->based ? item->base.size : 0;
  put(at, item->doc.value, 8);
  put(at, (uint64_t)((item->based ? BASED : 0) | (item->conflicted ? CONFLICTED : 0)), 1);
  put(at, type, 1);
  put(at, path, 2);
  put(at, base, 4);
  put(at, item->mine.size, 4);
  put_text(at, item->type, type);
  put_text(at, item->path, path);
  put_text(at, item->base.bytes, base);
  put_text(at, item->mine.bytes, item->mine.size);
}

void prj_draft_encode(spfx_allocator a, const prj_draft *draft, tls_os_data *out, prj_draft_left left,
                      void *user) {
  int all = draft->items.count;
  bool *held = BAS_NEW_ARRAY(a, bool, (size_t)all + 1);
  size_t others = 0, count = 0;
  for (int i = 0; i < all; i++) {
    const prj_draft_item *item = &draft->items.items[i];
    const char *why = fault_of(item, others);
    held[i] = !why;
    if (why) {
      left(user, item, why);
      continue;
    }
    others += ITEM_HEAD + strlen(item->type) + strlen(item->path) + (item->based ? item->base.size : 0) +
              item->mine.size;
    count++;
  }
  size_t size = HEAD + others + sizeof(tls_sha256);
  uint8_t *at = bas_alloc(a, size + 1);
  *out = (tls_os_data){at, size};
  put_text(&at, MAGIC, MAGIC_SIZE);
  put(&at, draft->project.value, 8);
  put(&at, draft->focus.value, 8);
  put(&at, count, 4);
  for (int i = 0; i < all; i++)
    if (held[i]) put_item(&at, &draft->items.items[i]);
  tls_sha256 sum = tls_sha256_of(out->bytes, size - sizeof(sum));
  memcpy(at, sum.bytes, sizeof(sum.bytes));
  out->bytes[size] = 0;
  BAS_FREE_ARRAY(a, held, (size_t)all + 1);
}

static bool read_item(spfx_allocator a, const uint8_t **at, const uint8_t *end, prj_draft *out) {
  if ((size_t)(end - *at) < ITEM_HEAD) return false;
  prj_draft_item item = {.doc = {get(at, 8)}};
  uint64_t flags = get(at, 1);
  size_t type = (size_t)get(at, 1), path = (size_t)get(at, 2);
  size_t base = (size_t)get(at, 4), mine = (size_t)get(at, 4);
  if (!item.doc.value || flags > (BASED | CONFLICTED) || !type || type > MOST_TYPE || base > PRJ_MAX_TEXT ||
      mine > PRJ_MAX_TEXT || (!(flags & BASED) && base))
    return false;
  if (type + path + base + mine > (size_t)(end - *at)) return false;
  const char *words = (const char *)*at;
  char normal[TLS_PATH_MAX + 1];
  if (memchr(words, 0, type) || tls_path_normalise((spfx_str){words + type, path}, normal) ||
      strlen(normal) != path || memcmp(normal, words + type, path) != 0)
    return false;
  item.based = flags & BASED;
  item.conflicted = flags & CONFLICTED;
  item.type = (char *)copy_of(a, words, type).bytes;
  item.path = (char *)copy_of(a, words + type, path).bytes;
  *at += type + path;
  item.base = copy_of(a, *at, base);
  *at += base;
  item.mine = copy_of(a, *at, mine);
  *at += mine;
  BAS_PUSH(a, &out->items, item);
  return true;
}

bool prj_draft_decode(spfx_allocator a, const void *data, size_t size, prj_draft *out) {
  *out = (prj_draft){0};
  if (size < HEAD + sizeof(tls_sha256) || memcmp(data, MAGIC, MAGIC_SIZE) != 0) return false;
  const uint8_t *at = (const uint8_t *)data + MAGIC_SIZE;
  const uint8_t *end = (const uint8_t *)data + size - sizeof(tls_sha256);
  tls_sha256 sum = tls_sha256_of(data, size - sizeof(sum));
  if (memcmp(sum.bytes, end, sizeof(sum.bytes)) != 0) return false;
  out->project.value = get(&at, 8);
  out->focus.value = get(&at, 8);
  uint64_t count = get(&at, 4);
  bool good = count <= (size_t)(end - at) / ITEM_HEAD;
  for (uint64_t i = 0; good && i < count; i++) good = read_item(a, &at, end, out);
  if (good && at == end) return true;
  prj_draft_free(a, out);
  return false;
}

static void free_item(spfx_allocator a, prj_draft_item *item) {
  if (item->type) bas_free(a, item->type, strlen(item->type) + 1);
  if (item->path) bas_free(a, item->path, strlen(item->path) + 1);
  tls_os_data_free(a, &item->base);
  tls_os_data_free(a, &item->mine);
}

void prj_draft_free(spfx_allocator a, prj_draft *draft) {
  for (int i = 0; i < draft->items.count; i++) free_item(a, &draft->items.items[i]);
  BAS_ARRAY_FREE(a, &draft->items);
  *draft = (prj_draft){0};
}

// ---- What can't be put back or kept ----

// Puts a copy of an edited text where a person can find it, and says so. Without a path that can be used it
// is named after the document. False if there is no copy.
static bool set_aside_text(spfx_project *project, spfx_id doc, const char *path, const void *text,
                           size_t size, const char *why) {
  char normal[TLS_PATH_MAX + 1], id[SPFX_ID_TEXT_SIZE], name[SPFX_ID_TEXT_SIZE + 8];
  spfx_id_format(doc, id);
  SDL_snprintf(name, sizeof(name), "%s.toml", id);
  bool usable = path && !tls_path_normalise(bas_str(path), normal);
  bool copied = text && !project->read_only && prj_backup(project, usable ? normal : name, text, size);
  bas_report(project->diag,
             (spfx_diag){.severity = SPFX_ERROR,
                         .code = "project.kept-changes-aside",
                         .hint = copied ? "A copy of them is in " PRJ_BACKUP_FOLDER "."
                                 : text ? "No copy could be made either: make sure the project folder can be "
                                          "written to."
                                        : "Nothing of them could be written down.",
                         .path = usable ? normal : NULL,
                         .asset = doc},
             "Your unsaved changes to %s %s.", path && *path ? path : id, why);
  return copied;
}

static bool set_aside(spfx_project *project, const prj_draft_item *item, const char *why) {
  return set_aside_text(project, item->doc, item->path, item->mine.bytes, item->mine.size, why);
}

static bool set_all_aside(spfx_project *project, const prj_draft *draft, const char *why) {
  bool all = true;
  for (int i = 0; i < draft->items.count; i++) all &= set_aside(project, &draft->items.items[i], why);
  return all;
}

// ---- Putting back ----

static bool same_text(const tls_os_data *a, const char *b, size_t size) {
  return a->size == size && (!size || !memcmp(a->bytes, b, size));
}

// A document whose file is there, with `disk` as that file's text is now.
static bool merge_into(spfx_project *project, prj_file *file, const prj_draft_item *item,
                       const tls_os_data *disk) {
  spfx_store *store = project->store;
  if (spfx_store_reload(store, item->doc, item->mine.bytes, item->mine.size) < 0) return false;
  spfx_store_saved(store, item->doc, item->base.bytes, item->base.size);
  file->conflicted |= item->conflicted;
  if (same_text(&item->base, (const char *)disk->bytes, disk->size)) return true;
  // Another program has changed the file since: that is taken in as it is while a project is open.
  file->hash = tls_sha256_of(item->base.bytes, item->base.size);
  prj_take taken = prj_take_in(project, file, disk->bytes, disk->size);
  if (taken == PRJ_TAKE_DAMAGED || taken == PRJ_TAKE_LATER) return false;
  bas_report(project->diag,
             (spfx_diag){.severity = SPFX_WARNING,
                         .code = "project.kept-changes",
                         .hint = taken == PRJ_TAKE_CONFLICT
                                     ? "Where both changed the same thing, yours is kept, and saving puts a "
                                       "copy of the other one in " PRJ_BACKUP_FOLDER "."
                                     : "Look it over, then save.",
                         .path = file->path,
                         .asset = item->doc},
             "Another program changed %s while you had unsaved changes to it. Both are in it now.",
             file->path);
  return true;
}

// NULL, or why it can't be put back.
static const char *put_back(spfx_project *project, const prj_draft_item *item) {
  spfx_store *store = project->store;
  prj_file *file = prj_file_of(project, item->doc);
  if (file && file->problem != PRJ_FINE) return "can't be put back, because of a problem with that file";
  if (file && !prj_file_missing(file)) {
    if (!prj_load(project, item->doc) || spfx_store_state(store, item->doc) != SPFX_DOC_OK ||
        strcmp(spfx_store_type(store, item->doc), item->type) != 0)
      return "can't be put back, because the file can't be read as what it was";
    const doc_file *open = doc_file_find(store, item->doc);
    if (same_text(&item->mine, open->saved, open->saved_size)) return NULL; // Saved meanwhile.
    if (!item->based) return "can't be put back, because another program has made that file since";
    tls_os_data disk = copy_of(project->allocator, open->saved, open->saved_size);
    tls_sha256 was = file->hash;
    bool merged = merge_into(project, file, item, &disk);
    if (same_text(&item->base, (const char *)disk.bytes, disk.size)) file->hash = was;
    tls_os_data_free(project->allocator, &disk);
    return merged ? NULL : "can't be put together with what the file says now";
  }
  // Its document was never saved, or another program has removed the file.
  if (file && file->home == PRJ_HOME_SIDECAR) return "can't be put back, because the file is gone";
  if (!file && prj_new_path_fault(project, item->path, item->doc))
    return "can't be put back, because there is something else at that path now";
  const char *path = file ? file->path : item->path;
  spfx_id loaded = spfx_store_load(store, path, item->doc, item->mine.bytes, item->mine.size);
  if (loaded.value != item->doc.value || spfx_store_state(store, loaded) != SPFX_DOC_OK)
    return "can't be read any more";
  spfx_store_saved(store, loaded, "", 0); // Nothing of it is on disk.
  if (file) file->known = true;
  if (item->based)
    bas_report(project->diag,
               (spfx_diag){.severity = SPFX_WARNING,
                           .code = "project.kept-changes",
                           .hint = "Saving writes it again.",
                           .path = path,
                           .asset = item->doc},
               "Another program removed %s, which you had unsaved changes to. It is here with them.", path);
  return NULL;
}

static bool draft_name(spfx_project *project, char out[PRJ_USER_NAME]) {
  return prj_user_file(project, "drafts", ".draft", out);
}

void prj_draft_restore(spfx_project *project) {
  spfx_allocator a = project->allocator;
  char name[PRJ_USER_NAME];
  if (!draft_name(project, name)) return;
  tls_os_data data;
  tls_os_status status = project->os.read_file(project->os.user, project->user_dir, name, LIMIT, a, &data);
  if (status == TLS_OS_NOT_FOUND) return;
  if (status != TLS_OS_OK) {
    bas_report(project->diag, (spfx_diag){.severity = SPFX_ERROR, .code = "project.kept-changes"},
               "The unsaved changes from last time can't be read: %s. They stay where they are.",
               tls_os_explain(status));
    return;
  }
  prj_draft draft;
  if (!prj_draft_decode(a, data.bytes, data.size, &draft) || draft.project.value != project->id.value) {
    bool copied = !project->read_only && prj_backup(project, "unsaved.draft", data.bytes, data.size);
    if (copied) project->draft_hash = tls_sha256_of(data.bytes, data.size);
    bas_report(project->diag,
               (spfx_diag){.severity = SPFX_ERROR,
                           .code = "project.kept-changes",
                           .hint = copied ? "A copy of the file is in " PRJ_BACKUP_FOLDER "." : NULL},
               "The unsaved changes from last time are damaged and were not put back.");
  } else {
    project->draft_hash = tls_sha256_of(data.bytes, data.size);
    project->focus = draft.focus;
    for (int i = 0; i < draft.items.count; i++) {
      const char *why = put_back(project, &draft.items.items[i]);
      // Without a copy the list must not be overwritten.
      if (why && !set_aside(project, &draft.items.items[i], why)) project->draft_hash = (tls_sha256){0};
    }
    prj_adopt_documents(project, true);
  }
  prj_draft_free(a, &draft);
  tls_os_data_free(a, &data);
}

// ---- Keeping ----

static void gather_unsaved(spfx_project *project, prj_draft *out) {
  spfx_allocator a = project->allocator;
  spfx_store *store = project->store;
  size_t count = spfx_store_documents(store, NULL, 0);
  spfx_id *docs = BAS_NEW_ARRAY(a, spfx_id, count + 1);
  spfx_store_documents(store, docs, count);
  for (size_t i = 0; i < count; i++) {
    if (!spfx_store_dirty(store, docs[i])) continue;
    const prj_file *file = prj_file_of(project, docs[i]);
    const doc_file *open = doc_file_find(store, docs[i]);
    const char *type = spfx_store_type(store, docs[i]);
    const char *path = file ? file->path : spfx_store_path(store, docs[i]);
    size_t size = 0;
    char *text = spfx_store_write(store, docs[i], &size);
    char normal[TLS_PATH_MAX + 1];
    bool usable = path && !tls_path_normalise(bas_str(path), normal);
    if (!text) {
      set_aside_text(project, docs[i], path, NULL, 0, "can't be kept, because its text can't be written");
    } else if (!type || !usable) {
      set_aside_text(project, docs[i], path, text, size,
                     usable ? "can't be kept, because what kind of document it is can't be told"
                            : "can't be kept, because its path can't be used");
    } else {
      prj_draft_item item = {
          .doc = docs[i], .based = open->saved_size > 0, .conflicted = file && file->conflicted};
      item.type = (char *)copy_of(a, type, strlen(type)).bytes;
      item.path = (char *)copy_of(a, normal, strlen(normal)).bytes;
      item.base = copy_of(a, open->saved, item.based ? open->saved_size : 0);
      item.mine = copy_of(a, text, size);
      BAS_PUSH(a, &out->items, item);
    }
    spfx_store_free(store, text);
  }
  BAS_FREE_ARRAY(a, docs, count + 1);
}

// The list another program wrote for this project, which this one is about to replace: its edits are copied.
// False if they could not all be, and so the list has to stay.
static bool set_others_aside(spfx_project *project, const tls_os_data *data) {
  prj_draft other;
  bool copied = prj_draft_decode(project->allocator, data->bytes, data->size, &other)
                    ? set_all_aside(project, &other, "from another window were not put back")
                    : !project->read_only && prj_backup(project, "unsaved.draft", data->bytes, data->size);
  prj_draft_free(project->allocator, &other);
  return copied;
}

static void leave_out(void *user, const prj_draft_item *item, const char *why) {
  set_aside(user, item, why);
}

static bool write_draft(spfx_project *project, const char *name, const prj_draft *draft) {
  const tls_os *os = &project->os;
  tls_os_data data;
  prj_draft_encode(project->allocator, draft, &data, leave_out, project);
  tls_os_status status = os->make_folders(os->user, project->user_dir, "drafts");
  if (status == TLS_OS_OK) status = tls_os_replace(os, project->user_dir, name, data.bytes, data.size);
  if (status == TLS_OS_OK) project->draft_hash = tls_sha256_of(data.bytes, data.size);
  tls_os_data_free(project->allocator, &data);
  return status == TLS_OS_OK;
}

void prj_draft_keep(spfx_project *project) {
  if (!project->keeping) return;
  spfx_allocator a = project->allocator;
  prj_draft draft = {.project = project->id, .focus = project->focus};
  gather_unsaved(project, &draft);
  char name[PRJ_USER_NAME];
  prj_save_lock lock;
  if (!draft_name(project, name) || !prj_save_lock_take(project, &lock)) {
    set_all_aside(project, &draft, "can't be kept for next time");
    prj_draft_free(a, &draft);
    return;
  }
  tls_os_data old;
  tls_os_status status = project->os.read_file(project->os.user, project->user_dir, name, LIMIT, a, &old);
  tls_sha256 hash = status == TLS_OS_OK ? tls_sha256_of(old.bytes, old.size) : (tls_sha256){0};
  bool foreign = status != TLS_OS_NOT_FOUND &&
                 (status != TLS_OS_OK || memcmp(&hash, &project->draft_hash, sizeof(hash)) != 0);
  if (draft.items.count) {
    if (foreign && (status != TLS_OS_OK || !set_others_aside(project, &old)))
      set_all_aside(project, &draft, "can't be kept, because another list of unsaved changes is in the way");
    else if (!write_draft(project, name, &draft))
      set_all_aside(project, &draft, "can't be written to your user folder");
  } else if (!foreign && status == TLS_OS_OK) {
    project->os.remove_path(project->os.user, project->user_dir, name);
    project->draft_hash = (tls_sha256){0};
  }
  tls_os_data_free(a, &old);
  prj_save_lock_drop(project, &lock);
  prj_draft_free(a, &draft);
}

// ---- Throwing them away ----

bool spfx_project_can_revert(const spfx_project *project, spfx_id doc) {
  const prj_file *file = prj_file_of(project, doc);
  return file && !prj_file_missing(file) && spfx_store_dirty(project->store, doc);
}

// What the file on disk says now, not what the store holds.
static bool disk_text(spfx_project *project, const prj_file *file, tls_os_data *out) {
  char path[TLS_PATH_BUFFER];
  tls_os_status status = project->os.read_file(project->os.user, project->root, prj_text_path(file, path),
                                               PRJ_MAX_TEXT, project->allocator, out);
  if (status == TLS_OS_OK) return true;
  bas_report(project->diag,
             (spfx_diag){.severity = SPFX_ERROR,
                         .code = "project.unreadable",
                         .hint = "Your changes stay as they are.",
                         .path = file->path,
                         .asset = file->id},
             "This file can't be read, so there is nothing to go back to: %s.", tls_os_explain(status));
  return false;
}

bool spfx_project_revert(spfx_project *project, spfx_id doc, const char *label) {
  spfx_store *store = project->store;
  if (spfx_doc_step_open(store) || !spfx_project_can_revert(project, doc)) return false;
  prj_file *file = prj_file_of(project, doc);
  tls_os_data text;
  if (!disk_text(project, file, &text)) return false;
  // What another program wrote since the last look is taken in first, as it would be by itself.
  prj_take taken = prj_take_in(project, file, text.bytes, text.size);
  bool good = taken != PRJ_TAKE_DAMAGED && taken != PRJ_TAKE_LATER &&
              (!prj_is_copy(file) || prj_own_text(project, file, &text));
  spfx_doc_edits edits = {0};
  good = good && spfx_doc_diff(store, doc, text.bytes, text.size, &edits);
  if (good && edits.count) good = !spfx_doc_apply(store, edits.items, edits.count, label, NULL, 0);
  spfx_doc_edits_free(&edits);
  if (good) file->conflicted = false; // Nothing of what is on disk is overwritten.
  tls_os_data_free(project->allocator, &text);
  return good;
}

// ---- The document being worked on ----

void spfx_project_set_focus(spfx_project *project, spfx_id doc) {
  project->focus = doc;
}

spfx_id spfx_project_focus(const spfx_project *project) {
  return project->focus;
}
