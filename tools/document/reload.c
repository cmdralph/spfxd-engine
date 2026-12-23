#include "document/store.h"

// The unsaved edits are the difference between the last text on disk and the document. They are made again on
// a tree of the new text; where that is refused, both sides changed the same thing and the unsaved side is
// forced through. The document then becomes that tree, and listeners hear the difference.

doc_tree *doc_file_incoming(spfx_store *store, const doc_file *file, const void *text, size_t size) {
  const doc_tree *now = file->tree;
  doc_tree *tree = doc_parse(&store->context, now->path, now->id, text, size);
  if (!tree) return NULL;
  bool other = tree->id.value != now->id.value || tree->script != now->script ||
               strcmp(tree->type ? tree->type : "", now->type ? now->type : "") != 0;
  int id = doc_entry_find(&tree->root, "id"), had = doc_entry_find(&now->root, "id");
  bool unreadable =
      !tree->script && id >= 0 && !tree->id_written &&
      (had < 0 || !bas_str_eq(tree->root.entries.items[id].value, now->root.entries.items[had].value));
  if (tree->state == SPFX_DOC_OK && !other && !unreadable) return tree;
  if (tree->state == SPFX_DOC_OK && !other)
    doc_store_report(store, SPFX_ERROR, "document.bad-id", (spfx_at){now->id, {0}},
                     "Restore the line from an older version of the file.",
                     "The new text's own ID can't be read, so it was not taken in.");
  if (tree->state == SPFX_DOC_OK && other)
    doc_store_report(store, SPFX_ERROR, "document.other-document", (spfx_at){now->id, {0}},
                     "Open it as a new file.",
                     "The new text is another document: its ID or type is different.");
  doc_tree_free(tree);
  return NULL;
}

typedef struct merger {
  spfx_store *store;
  doc_context context; // Quiet.
  doc_tree *result;    // The new text, becoming the document.
  const doc_tree *ours;
  int conflicts;
} merger;

static bool make(merger *m, const spfx_doc_edit *edit, doc_mode mode) {
  doc_change change;
  char why[DOC_WHY_SIZE];
  doc_outcome outcome = doc_edit_make(&m->context, m->result, edit, mode, &change, why);
  if (outcome == DOC_MADE) {
    doc_change_free(m->result->allocator, &change);
  }
  return outcome != DOC_REFUSED;
}

static void conflict(merger *m, spfx_id object, const char *what) {
  const doc_object *seen = doc_find(m->ours, object);
  if (!seen) seen = doc_find(m->result, object);
  doc_text name = {m->store->allocator};
  if (seen) doc_object_label(seen, &name);
  doc_store_report(m->store, SPFX_WARNING, "document.conflict", (spfx_at){m->ours->id, object},
                   "Saving writes your version over the one on disk.", "%s %s", seen ? name.ptr : "An object",
                   what);
  doc_text_free(&name);
  m->conflicts++;
}

// ---- Putting the unsaved side through ----

// Adds an object the new text lacks as it is in the document, and whatever it hangs below.
static void put_back(merger *m, spfx_id id) {
  BAS_ARRAY(const doc_object *) missing = {0};
  for (const doc_object *o = doc_find(m->ours, id); o && !doc_find(m->result, o->id); o = o->parent)
    BAS_PUSH(m->context.allocator, &missing, o);
  for (int i = missing.count - 1; i >= 0; i--) {
    const doc_object *o = missing.items[i];
    doc_text block = {m->context.allocator};
    doc_object_write(o, &block);
    make(m,
         &(spfx_doc_edit){.kind = SPFX_DOC_EDIT_INSERT,
                          .at = {m->ours->id, o->id},
                          .block = block.ptr,
                          .to = {o->parent->id, o->previous ? o->previous->id : SPFX_DOC_FIRST}},
         DOC_OURS);
    doc_text_free(&block);
  }
  BAS_ARRAY_FREE(m->context.allocator, &missing);
}

static bool is_below(const doc_object *object, const doc_object *above) {
  while (object && object != above) object = object->parent;
  return object != NULL;
}

// Moves an object below the parent it has in the document. Where the new text has that parent below the
// object itself, the parent goes to its own place first.
static void place_as_ours(merger *m, spfx_id id) {
  const doc_object *object = doc_find(m->result, id), *wanted = doc_find(m->ours, id);
  if (!object || !wanted || !wanted->parent) return;
  put_back(m, wanted->parent->id);
  BAS_ARRAY(const doc_object *) chain = {0};
  BAS_PUSH(m->context.allocator, &chain, wanted);
  for (const doc_object *above = wanted->parent; above->parent; above = above->parent) {
    const doc_object *there = doc_find(m->result, above->id);
    if (!there || !is_below(there, object)) break;
    BAS_PUSH(m->context.allocator, &chain, above);
  }
  for (int i = chain.count - 1; i >= 0; i--) {
    const doc_object *o = chain.items[i], *now = doc_find(m->result, o->id);
    make(m,
         &(spfx_doc_edit){.kind = SPFX_DOC_EDIT_MOVE,
                          .at = {m->ours->id, o->id},
                          .from = {now->parent->id, {0}},
                          .to = {o->parent->id, o->previous ? o->previous->id : SPFX_DOC_FIRST}},
         DOC_OURS);
  }
  BAS_ARRAY_FREE(m->context.allocator, &chain);
}

static const doc_object *after_subtree(const doc_object *object) {
  while (object && !object->next) object = object->parent;
  return object ? object->next : NULL;
}

// Removes an object with all that only the new text has below it. What the document has elsewhere goes there.
static void remove_whole(merger *m, spfx_id id) {
  spfx_allocator a = m->context.allocator;
  BAS_ARRAY(spfx_id) below = {0};
  const doc_object *object = doc_find(m->result, id), *end = after_subtree(object);
  for (const doc_object *o = object; o && o != end; o = doc_next(o)) BAS_PUSH(a, &below, o->id);
  for (int i = 0; i < below.count; i++)
    if (doc_find(m->ours, below.items[i])) place_as_ours(m, below.items[i]);
  for (int i = below.count - 1; i >= 0; i--) {
    if (doc_find(m->ours, below.items[i])) continue;
    doc_text block = {a};
    doc_object_write(doc_find(m->result, below.items[i]), &block);
    make(m,
         &(spfx_doc_edit){
             .kind = SPFX_DOC_EDIT_REMOVE, .at = {m->ours->id, below.items[i]}, .block = block.ptr},
         DOC_OURS);
    doc_text_free(&block);
  }
  BAS_ARRAY_FREE(a, &below);
}

static void unset(merger *m, spfx_at at, const doc_object *object, int index) {
  const doc_entry *entry = &object->entries.items[index];
  make(m,
       &(spfx_doc_edit){
           .kind = SPFX_DOC_EDIT_SET, .at = at, .key = entry->key.ptr, .before = doc_entry_text(entry)},
       DOC_OURS);
}

// Takes out what can't stand beside the field and came from disk. Fields that belong below a new group are
// handed back in moved, to be written again under it.
static void make_way(merger *m, const spfx_doc_edit *edit, const doc_object *object, doc_changes *moved) {
  bool group = edit->key[0] == '[';
  size_t name = group ? strlen(edit->key) - 2 : 0;
  for (int clash = doc_key_conflict(object, edit->key, 0); clash >= 0;) {
    const doc_entry *entry = &object->entries.items[clash];
    int before = object->entries.count;
    if (doc_is_marker_pair(edit->key, edit->after, entry->key.ptr, doc_entry_text(entry))) {
      clash = doc_key_conflict(object, edit->key, clash + 1);
      continue;
    }
    if (!entry->value.ptr) {
      // A whole table from disk: its fields first, from the last, then its line.
      int end = clash + 1;
      while (end < object->entries.count && object->entries.items[end].value.ptr) end++;
      while (--end > clash) unset(m, edit->at, object, end);
    } else if (group && entry->key.len > name && entry->key.ptr[name] == '.' &&
               !memcmp(entry->key.ptr, edit->key + 1, name)) {
      doc_text line = {m->context.allocator};
      doc_entry_write(entry, &line);
      spfx_doc_edit again = {.kind = SPFX_DOC_EDIT_SET,
                             .at = edit->at,
                             .key = entry->key.ptr,
                             .after = doc_entry_text(entry),
                             .after_line = line.ptr};
      BAS_PUSH(m->context.allocator, moved, doc_change_copy(m->context.allocator, &again));
      doc_text_free(&line);
    }
    unset(m, edit->at, object, clash);
    if (object->entries.count >= before) break;
    clash = doc_key_conflict(object, edit->key, 0);
  }
}

static void force_field(merger *m, const spfx_doc_edit *edit) {
  const doc_object *object = doc_find(m->result, edit->at.object);
  spfx_doc_edit again = *edit;
  doc_changes moved = {0};
  if (edit->after && *edit->key && doc_entry_find(object, edit->key) < 0) make_way(m, edit, object, &moved);
  int index = doc_entry_find(object, edit->key);
  again.before = index < 0 ? NULL : doc_entry_text(&object->entries.items[index]);
  again.had_component = false;
  make(m, &again, DOC_OURS);
  for (int i = 0; i < moved.count; i++) make(m, &moved.items[i].edit, DOC_OURS);
  doc_changes_free(m->context.allocator, &moved);
  bas_map seen;
  bas_map_init(&seen, m->context.allocator);
  bas_arena scratch;
  bas_arena_init(&scratch, m->context.allocator, 512);
  spfx_doc_edit settle[2];
  int count = doc_edit_settle(&seen, m->result, &again, settle, &scratch);
  for (int i = 0; i < count; i++) make(m, &settle[i], DOC_EXACT);
  bas_arena_free(&scratch);
  bas_map_free(&seen);
}

static void refused(merger *m, const spfx_doc_edit *edit) {
  spfx_id id = edit->at.object;
  const doc_object *there = doc_find(m->result, id);
  switch (edit->kind) {
  case SPFX_DOC_EDIT_SET: {
    if (!there) {
      put_back(m, id);
      conflict(m, id, "was removed on disk but has unsaved changes here. It was put back.");
      return;
    }
    if (edit->key[0] == '[' && !edit->after) {
      conflict(m, id, "keeps a group of fields, because the file on disk has more fields below it.");
      return;
    }
    int index = doc_entry_find(there, edit->key);
    const char *disk = index < 0 ? "nothing" : doc_entry_text(&there->entries.items[index]);
    const char *here = edit->after ? edit->after : "nothing";
    bas_arena scratch;
    bas_arena_init(&scratch, m->context.allocator, 1024);
    const char *what =
        strlen(disk) > 80 || strlen(here) > 80
            ? bas_arena_printf(&scratch, "has \"%s\" changed both on disk and here. Yours was kept.",
                               edit->key)
            : bas_arena_printf(&scratch,
                               "has \"%s\" changed both on disk, to %s, and here, to %s. Yours was kept.",
                               edit->key, disk, here);
    force_field(m, edit);
    conflict(m, id, what);
    bas_arena_free(&scratch);
    return;
  }
  case SPFX_DOC_EDIT_INSERT:
    if (there) { // Both sides added it, with different content.
      const doc_object *ours = doc_find(m->ours, id);
      place_as_ours(m, id);
      for (int i = 0; i < ours->entries.count; i++) {
        const doc_entry *entry = &ours->entries.items[i];
        if (strcmp(entry->key.ptr, "parent") == 0) continue;
        force_field(m, &(spfx_doc_edit){.kind = SPFX_DOC_EDIT_SET,
                                        .at = edit->at,
                                        .key = entry->key.ptr,
                                        .after = doc_entry_text(entry)});
      }
      conflict(m, id, "was added both on disk and here. Your fields were kept.");
    } else {
      put_back(m, id);
      conflict(m, id, "was added below an object that was removed on disk. That object was put back.");
    }
    return;
  case SPFX_DOC_EDIT_REMOVE:
    conflict(m, id, "was changed on disk but removed here. It stays removed.");
    remove_whole(m, id);
    return;
  case SPFX_DOC_EDIT_MOVE:
    if (!there) {
      put_back(m, id);
      conflict(m, id, "was removed on disk but moved here. It was put back.");
    } else {
      place_as_ours(m, id);
      conflict(m, id, "was moved here to a place that changed on disk. Yours was kept.");
    }
    return;
  case SPFX_DOC_EDIT_NONE: return;
  }
}

// Makes the unsaved edits again on the new text. False if the result could not be read back.
static bool merge(merger *m, const doc_changes *edits) {
  for (int i = 0; i < edits->count; i++)
    if (!make(m, &edits->items[i].edit, DOC_OURS)) refused(m, &edits->items[i].edit);
  bas_arena scratch;
  bas_arena_init(&scratch, m->context.allocator, 512);
  // What came back may be the parent that other objects name.
  spfx_doc_edit move;
  while (doc_edit_adopt(m->result, &scratch, &move) && make(m, &move, DOC_THEIRS)) {
  }
  bool fits = true;
  bas_map seen;
  bas_map_init(&seen, m->context.allocator);
  for (int i = edits->count - 1; i >= 0; i--) {
    spfx_doc_edit settle[2];
    int count = doc_edit_settle(&seen, m->result, &edits->items[i].edit, settle, &scratch);
    for (int j = 0; j < count; j++) make(m, &settle[j], DOC_EXACT);
    const doc_object *object = doc_find(m->result, edits->items[i].edit.at.object);
    fits = fits && (!object || m->result->script || doc_object_fits(object));
  }
  bas_map_free(&seen);
  bas_arena_free(&scratch);
  return fits;
}

// The document as the last text on disk had it. One never saved starts from nothing but its head.
static doc_tree *parse_base(const merger *m, const doc_file *file) {
  const doc_tree *tree = file->tree;
  doc_tree *base = NULL;
  if (file->saved) base = doc_parse(&m->context, tree->path, tree->id, file->saved, file->saved_size);
  if (base && base->state == SPFX_DOC_OK && base->script == tree->script) return base;
  doc_tree_free(base);
  if (tree->script) return doc_parse(&m->context, tree->path, tree->id, "", 0);
  char id[SPFX_ID_TEXT_SIZE];
  spfx_id_format(tree->id, id);
  bas_arena scratch;
  bas_arena_init(&scratch, m->context.allocator, 512);
  const char *head =
      bas_arena_printf(&scratch, "spfx = \"%s %d\"\nid = \"%s\"\n", tree->type, DOC_FORMAT, id);
  base = doc_parse(&m->context, tree->path, tree->id, head, strlen(head));
  bas_arena_free(&scratch);
  return base;
}

static bool merge_unsaved(merger *m, const doc_file *file) {
  // Read back what would be written, so that both sides of the difference come from text.
  doc_text text = {m->context.allocator};
  doc_tree_write(file->tree, &text);
  doc_tree *ours = doc_parse(&m->context, file->tree->path, file->tree->id, text.ptr, text.len);
  doc_tree *base = parse_base(m, file);
  doc_changes edits = {0};
  doc_tree *copy = doc_tree_borrow(base);
  bool whole = doc_tree_diff(&m->context, copy, ours, &edits);
  m->ours = ours;
  bool fits = merge(m, &edits);
  if (!fits)
    doc_store_report(m->store, SPFX_ERROR, "document.too-big", (spfx_at){file->tree->id, {0}},
                     "Save under another name and merge the two by hand.",
                     "With the changes on disk an object would be larger than a file may hold.");
  else if (!whole || !doc_tree_reads_back(&m->context, m->result)) {
    fits = false;
    doc_store_report(m->store, SPFX_ERROR, "document.merge-failed", (spfx_at){file->tree->id, {0}},
                     "Save under another name and merge the two by hand.",
                     "Your unsaved changes and the changes on disk can't be put together.");
  }
  doc_changes_free(m->context.allocator, &edits);
  doc_tree_free(copy);
  doc_tree_free(base);
  doc_tree_free(ours);
  doc_text_free(&text);
  return fits;
}

int spfx_store_reload(spfx_store *store, spfx_id doc, const void *text, size_t size) {
  if (!doc_store_enter(store)) return -1;
  doc_file *file = doc_file_find(store, doc);
  if (!file || store->depth) {
    doc_store_report(store, SPFX_ERROR, file ? "document.step-open" : "document.not-open",
                     (spfx_at){doc, {0}}, file ? "Finish or cancel it first." : "Open the file first.",
                     file ? "A file can't be read again while a change is being made."
                          : "The document to read again is not open.");
    return -1;
  }
  doc_tree *result = doc_file_incoming(store, file, text, size);
  if (!result) return -1;
  merger m = {.store = store, .context = store->context, .result = result};
  m.context.quiet = true;
  if (doc_file_dirty(store, file) && !merge_unsaved(&m, file)) {
    doc_tree_free(result);
    return -1;
  }

  doc_changes changes = {0};
  doc_tree *copy = doc_tree_borrow(file->tree);
  bool whole = doc_tree_diff(&m.context, copy, result, &changes);
  doc_tree_free(copy);
  file->tree->state = SPFX_DOC_OK;
  char why[DOC_WHY_SIZE];
  for (int i = 0; i < changes.count; i++) {
    doc_outcome outcome =
        doc_store_edit(store, &changes.items[i].edit, DOC_EXACT, SPFX_DOC_ORIGIN_DISK, NULL, why);
    whole = whole && outcome != DOC_REFUSED;
  }
  // The document is right in any case, but a listener may have missed part of the way there.
  if (!whole)
    doc_store_report(store, SPFX_WARNING, "document.reload-partial", (spfx_at){doc, {0}},
                     "Close the file and open it again.",
                     "The new text was taken in, but parts of the editor may still show the old one.");
  // The same content, but also with the new text's line endings, and without the memory of the old text.
  doc_tree_free(file->tree);
  file->tree = result;
  doc_file_set_saved(store, file, text, size);
  if (changes.count) store->serial++;
  doc_changes_free(store->allocator, &changes);
  doc_store_notify(store, NULL, SPFX_DOC_ORIGIN_DISK);
  return m.conflicts;
}
