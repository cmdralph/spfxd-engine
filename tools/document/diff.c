#include "document/store.h"

// A working copy is turned into the target one edit at a time, and what was done to it is the difference.
// Every edit is therefore exact at the moment it is made, whatever moved before it.

typedef struct differ {
  const doc_context *context;
  doc_tree *copy;
  const doc_tree *target;
  doc_changes *out;
  bool failed; // An edit was refused, so the list is not the whole difference.
} differ;

static void emit(differ *d, const spfx_doc_edit *edit) {
  doc_change change;
  char why[DOC_WHY_SIZE];
  doc_outcome outcome = doc_edit_make(d->context, d->copy, edit, DOC_EXACT, &change, why);
  // What a file contains must never end the program, and no edit may be left out in silence.
  if (outcome == DOC_REFUSED) d->failed = true;
  if (outcome == DOC_MADE) BAS_PUSH(d->copy->allocator, d->out, change);
}

// Finds the longest run of positions that already rise, which need not move. -1 marks an item that has none.
static void keep_rising(spfx_allocator a, const int *positions, int count, bool *keep) {
  int *tails = BAS_NEW_ARRAY(a, int, count + 1), *previous = BAS_NEW_ARRAY(a, int, count + 1), length = 0;
  for (int i = 0; i < count; i++) {
    keep[i] = false;
    if (positions[i] < 0) continue;
    int low = 0, high = length;
    while (low < high) {
      int middle = (low + high) / 2;
      if (positions[tails[middle]] < positions[i]) {
        low = middle + 1;
      } else {
        high = middle;
      }
    }
    previous[i] = low ? tails[low - 1] : -1;
    tails[low] = i;
    if (low == length) length++;
  }
  for (int i = length ? tails[length - 1] : -1; i >= 0; i = previous[i]) keep[i] = true;
  BAS_FREE_ARRAY(a, tails, count + 1);
  BAS_FREE_ARRAY(a, previous, count + 1);
}

// ---- The working copy ----

static void borrow_contents(const doc_tree *copy, doc_object *object, const doc_object *from) {
  *object = *from;
  object->memory = NULL;
  object->parent = object->first_child = object->last_child = object->previous = object->next = NULL;
  object->entries.items = NULL;
  object->entries.count = object->entries.capacity = 0;
  BAS_RESERVE(copy->allocator, &object->entries, from->entries.count);
  for (int i = 0; i < from->entries.count; i++) {
    object->entries.items[i] = from->entries.items[i];
    object->entries.items[i].memory = NULL;
  }
  object->entries.count = from->entries.count;
}

doc_tree *doc_tree_borrow(const doc_tree *tree) {
  doc_tree *copy = BAS_NEW(tree->allocator, doc_tree);
  *copy = *tree;
  bas_arena_init(&copy->arena, tree->allocator, 0);
  bas_map_init(&copy->index, tree->allocator);
  copy->footer_memory = NULL;
  borrow_contents(copy, &copy->root, &tree->root);
  for (const doc_object *o = doc_next(&tree->root); o; o = doc_next(o)) {
    doc_object *object = BAS_NEW(tree->allocator, doc_object), *parent = doc_find(copy, o->parent->id);
    borrow_contents(copy, object, o);
    doc_attach(copy, object, parent, parent->last_child);
  }
  return copy;
}

// ---- Fields ----

static const char *key_above(const doc_object *object, int index) {
  return index > 0 ? object->entries.items[index - 1].key.ptr : "";
}

// Brings one line of the working copy to a line of the target, or away if index is -1.
static void set_line(differ *d, const doc_object *target, int index, const char *key, bool moves) {
  const doc_object *now = doc_find(d->copy, target->id);
  int at = doc_entry_find(now, key);
  doc_text before = {d->copy->allocator}, after = {d->copy->allocator};
  spfx_doc_edit edit = {.kind = SPFX_DOC_EDIT_SET, .at = {d->copy->id, target->id}, .key = key};
  if (at >= 0) {
    doc_entry_write(&now->entries.items[at], &before);
    edit.before = doc_entry_text(&now->entries.items[at]);
    edit.from_key = key_above(now, at);
    if (!d->copy->script) edit.before_line = before.ptr;
  }
  if (index >= 0) {
    doc_entry_write(&target->entries.items[index], &after);
    edit.after = doc_entry_text(&target->entries.items[index]);
    edit.to_key = moves || at < 0 ? key_above(target, index) : edit.from_key;
    if (!d->copy->script) edit.after_line = after.ptr;
  }
  size_t component = doc_component_length(key, edit.after ? edit.after : edit.before);
  edit.has_component = doc_component_present(target, key, component);
  emit(d, &edit);
  doc_text_free(&before);
  doc_text_free(&after);
}

static bool same_line(const doc_entry *a, const doc_entry *b) {
  return bas_str_eq(a->above, b->above) && bas_str_eq(a->lead, b->lead) && bas_str_eq(a->value, b->value) &&
         bas_str_eq(a->tail, b->tail);
}

// The group line an entry of the head stands below; "" for none.
static const char *group_of(const doc_object *object, int index) {
  while (index >= 0 && object->entries.items[index].key.ptr[0] != '[') index--;
  return index < 0 ? "" : object->entries.items[index].key.ptr;
}

// Below a group a key is spelled without its prefix, so lines can't change places freely. From the first one
// that is out of place they are taken out and written again.
static void rewrite_tail(differ *d, const doc_object *target) {
  const doc_object *now = doc_find(d->copy, target->id);
  int same = 0;
  for (; same < now->entries.count && same < target->entries.count; same++) {
    const doc_entry *a = &now->entries.items[same], *b = &target->entries.items[same];
    if (!bas_str_eq(a->key, b->key) || strcmp(group_of(now, same), group_of(target, same)) != 0) break;
    if (!same_line(a, b)) set_line(d, target, same, b->key.ptr, false);
  }
  for (int i = now->entries.count - 1; i >= same; i--) {
    doc_text key = {d->copy->allocator};
    doc_text_add(&key, now->entries.items[i].key);
    set_line(d, target, -1, key.ptr, false);
    doc_text_free(&key);
  }
  for (int i = same; i < target->entries.count; i++)
    set_line(d, target, i, target->entries.items[i].key.ptr, false);
}

static void diff_fields(differ *d, const doc_object *target) {
  spfx_allocator a = d->copy->allocator;
  const doc_object *now = doc_find(d->copy, target->id);
  int count = target->entries.count, *positions = BAS_NEW_ARRAY(a, int, count + 1);
  bool *keep = BAS_NEW_ARRAY(a, bool, count + 1), regroup = false, all_kept = true;
  for (int i = 0; i < count; i++) {
    const char *key = target->entries.items[i].key.ptr;
    // Most lines are where they were.
    bool in_place =
        i < now->entries.count && bas_str_eq(now->entries.items[i].key, target->entries.items[i].key);
    positions[i] = in_place ? i : doc_entry_find(now, key);
  }
  keep_rising(a, positions, count, keep);
  if (target == &d->target->root) {
    bool grouped = false;
    for (int i = 0; i < count; i++) {
      grouped = grouped || target->entries.items[i].key.ptr[0] == '[';
      if (positions[i] < 0) continue;
      all_kept = all_kept && keep[i];
      regroup = regroup || strcmp(group_of(now, positions[i]), group_of(target, i)) != 0;
    }
    for (int i = 0; i < now->entries.count; i++) {
      const char *key = now->entries.items[i].key.ptr;
      grouped = grouped || key[0] == '[';
      // A group line can only go once the lines below it have.
      regroup = regroup || (key[0] == '[' && doc_entry_find(target, key) < 0);
    }
    regroup = regroup || (grouped && !all_kept);
  }
  if (regroup) {
    rewrite_tail(d, target);
  } else {
    for (int i = 0; i < count; i++) {
      const doc_entry *entry = &target->entries.items[i];
      int at = positions[i] < 0 ? -1 : doc_entry_find(now, entry->key.ptr);
      if (at >= 0 && keep[i] && same_line(&now->entries.items[at], entry)) continue;
      // A table and a field inside it can't stand together, except for a component's own line.
      for (int clash = at < 0 ? doc_key_conflict(now, entry->key.ptr, 0) : -1; clash >= 0;) {
        const doc_entry *other = &now->entries.items[clash];
        if (doc_is_marker_pair(entry->key.ptr, doc_entry_text(entry), other->key.ptr,
                               doc_entry_text(other))) {
          clash = doc_key_conflict(now, entry->key.ptr, clash + 1);
          continue;
        }
        doc_text key = {a};
        doc_text_add(&key, other->key);
        set_line(d, target, -1, key.ptr, false);
        doc_text_free(&key);
        clash = doc_key_conflict(now, entry->key.ptr, 0);
      }
      set_line(d, target, i, entry->key.ptr, !keep[i]);
    }
    // Added lines come first, so a component that keeps at least one never seems to vanish.
    for (int i = now->entries.count - 1; i >= 0; i--) {
      if (i < now->entries.count && doc_entry_find(target, now->entries.items[i].key.ptr) >= 0) continue;
      doc_text key = {a};
      doc_text_add(&key, now->entries.items[i].key);
      set_line(d, target, -1, key.ptr, false);
      doc_text_free(&key);
    }
  }
  BAS_FREE_ARRAY(a, positions, count + 1);
  BAS_FREE_ARRAY(a, keep, count + 1);
}

static void diff_header(differ *d, const doc_object *target) {
  const doc_object *now = doc_find(d->copy, target->id);
  bool root = target == &d->target->root;
  spfx_str before = root ? d->copy->footer : now->above, after = root ? d->target->footer : target->above;
  if (bas_str_eq(before, after) && (root || bas_str_eq(now->header, target->header))) return;
  doc_text texts[4] = {
      {d->copy->allocator}, {d->copy->allocator}, {d->copy->allocator}, {d->copy->allocator}};
  doc_text_add(&texts[0], before);
  doc_text_add(&texts[1], after);
  spfx_doc_edit edit = {.kind = SPFX_DOC_EDIT_SET, .at = {d->copy->id, target->id}, .key = ""};
  edit.before = texts[0].ptr ? texts[0].ptr : "";
  edit.after = texts[1].ptr ? texts[1].ptr : "";
  if (!root) {
    doc_text_add(&texts[2], before);
    doc_text_add(&texts[2], now->header);
    doc_text_add(&texts[3], after);
    doc_text_add(&texts[3], target->header);
    edit.before_line = texts[2].ptr, edit.after_line = texts[3].ptr;
  }
  emit(d, &edit);
  for (int i = 0; i < BAS_COUNT(texts); i++) doc_text_free(&texts[i]);
}

// ---- Objects ----

static spfx_id previous_id(const doc_object *object) {
  return object->previous ? object->previous->id : SPFX_DOC_FIRST;
}

static void remove_object(differ *d, spfx_id id) {
  const doc_object *object = doc_find(d->copy, id);
  doc_text block = {d->copy->allocator};
  doc_object_write(object, &block);
  emit(d, &(spfx_doc_edit){.kind = SPFX_DOC_EDIT_REMOVE,
                           .at = {d->copy->id, id},
                           .block = block.ptr,
                           .from = {object->parent->id, previous_id(object)}});
  doc_text_free(&block);
}

static void move_object(differ *d, const doc_object *object, const doc_object *target, spfx_doc_place to) {
  doc_text before = {d->copy->allocator}, after = {d->copy->allocator};
  spfx_doc_edit edit = {.kind = SPFX_DOC_EDIT_MOVE, .at = {d->copy->id, object->id}, .to = to};
  edit.from = (spfx_doc_place){object->parent->id, previous_id(object)};
  int now = doc_entry_find(object, "parent"), then = target ? doc_entry_find(target, "parent") : -1;
  if (now >= 0) {
    doc_entry_write(&object->entries.items[now], &before);
    edit.before_line = before.ptr, edit.from_key = key_above(object, now);
  }
  if (then >= 0) {
    doc_entry_write(&target->entries.items[then], &after);
    edit.after_line = after.ptr, edit.to_key = key_above(target, then);
  }
  emit(d, &edit);
  doc_text_free(&before);
  doc_text_free(&after);
}

// Brings all children of an object to their places. Everything above it is in place already, so none of them
// can be one of its own ancestors.
static void place_children(differ *d, const doc_object *target) {
  spfx_allocator a = d->copy->allocator;
  int count = 0;
  for (const doc_object *c = target->first_child; c; c = c->next) count++;
  if (!count) return;
  bas_map order;
  bas_map_init(&order, a);
  uint64_t position = 0;
  const doc_object *parent = doc_find(d->copy, target->id);
  for (const doc_object *c = parent->first_child; c; c = c->next)
    bas_map_set(&order, c->id.value, position++);
  int *positions = BAS_NEW_ARRAY(a, int, count), index = 0;
  bool *keep = BAS_NEW_ARRAY(a, bool, count);
  for (const doc_object *c = target->first_child; c; c = c->next)
    positions[index++] = bas_map_get(&order, c->id.value, &position) ? (int)position : -1;
  keep_rising(a, positions, count, keep);
  spfx_doc_place to = {target->id, SPFX_DOC_FIRST};
  index = 0;
  for (const doc_object *c = target->first_child; c; c = c->next, index++) {
    const doc_object *now = doc_find(d->copy, c->id);
    if (!now) {
      doc_text block = {a};
      doc_object_write(c, &block);
      emit(d, &(spfx_doc_edit){
                  .kind = SPFX_DOC_EDIT_INSERT, .at = {d->copy->id, c->id}, .block = block.ptr, .to = to});
      doc_text_free(&block);
    } else if (!keep[index]) {
      move_object(d, now, c, to);
    }
    to.after = c->id;
  }
  bas_map_free(&order);
  BAS_FREE_ARRAY(a, positions, count);
  BAS_FREE_ARRAY(a, keep, count);
}

bool doc_tree_diff(const doc_context *context, doc_tree *copy, const doc_tree *target, doc_changes *out) {
  differ d = {context, copy, target, out, false};
  if (!copy->script) {
    // An object that became another kind is a new one that happens to have the same ID.
    for (const doc_object *t = &target->root; t; t = doc_next(t)) {
      const doc_object *now = doc_find(copy, t->id);
      if (!now || bas_str_eq(now->kind, t->kind)) continue;
      while (now->first_child) {
        spfx_id last = copy->root.last_child ? copy->root.last_child->id : SPFX_DOC_FIRST;
        move_object(&d, now->first_child, NULL, (spfx_doc_place){{0}, last});
      }
      remove_object(&d, t->id);
    }
    for (const doc_object *t = &target->root; t; t = doc_next(t)) place_children(&d, t);
  }
  for (const doc_object *t = &target->root; t; t = doc_next(t)) {
    if (!copy->script) diff_header(&d, t);
    diff_fields(&d, t);
  }
  BAS_ARRAY(spfx_id) gone = {0};
  for (const doc_object *o = &copy->root; o; o = doc_next(o))
    if (!doc_find(target, o->id)) BAS_PUSH(copy->allocator, &gone, o->id);
  for (int i = gone.count - 1; i >= 0; i--) remove_object(&d, gone.items[i]);
  BAS_ARRAY_FREE(copy->allocator, &gone);
  return !d.failed;
}

// ---- Reading back ----

static bool same_entries(const doc_object *a, const doc_object *b) {
  if (a->entries.count != b->entries.count) return false;
  for (int i = 0; i < a->entries.count; i++) {
    const doc_entry *x = &a->entries.items[i], *y = &b->entries.items[i];
    if (!bas_str_eq(x->key, y->key) || !x->value.ptr != !y->value.ptr ||
        (x->value.ptr && !bas_str_eq(x->value, y->value)))
      return false;
  }
  return true;
}

bool doc_object_reads_back(const doc_context *context, const doc_tree *tree, const doc_object *object) {
  if (tree->script) return true;
  doc_context quiet = *context;
  quiet.quiet = true;
  doc_text text = {tree->allocator};
  doc_object_write(object, &text);
  bool same = false;
  if (object == &tree->root) {
    doc_tree *again = doc_parse(&quiet, tree->path, tree->id, text.ptr, text.len);
    same = again && again->state == SPFX_DOC_OK && same_entries(object, &again->root);
    doc_tree_free(again);
  } else {
    char why[DOC_WHY_SIZE];
    doc_object *again = doc_object_parse(&quiet, tree, (spfx_str){text.ptr, text.len}, why);
    same = again && same_entries(object, again);
    doc_object_free(tree, again);
  }
  doc_text_free(&text);
  return same;
}

bool doc_tree_reads_back(const doc_context *context, const doc_tree *tree) {
  if (tree->script) return true;
  doc_context quiet = *context;
  quiet.quiet = true;
  doc_text text = {tree->allocator};
  doc_tree_write(tree, &text);
  doc_tree *again = doc_parse(&quiet, tree->path, tree->id, text.ptr, text.len);
  bool same = again && again->state == SPFX_DOC_OK;
  const doc_object *a = &tree->root, *b = same ? &again->root : NULL;
  for (; same && a && b; a = doc_next(a), b = doc_next(b))
    same = a->id.value == b->id.value && (!a->parent || a->parent->id.value == b->parent->id.value) &&
           same_entries(a, b);
  same = same && !a && !b;
  doc_tree_free(again);
  doc_text_free(&text);
  return same;
}

// ---- The public calls ----

typedef struct edits_owner {
  spfx_allocator allocator;
  doc_changes changes;
  size_t count;
} edits_owner;

bool spfx_doc_diff(spfx_store *store, spfx_id doc, const void *text, size_t size, spfx_doc_edits *out) {
  *out = (spfx_doc_edits){0};
  doc_file *file = doc_file_editable(store, doc);
  doc_tree *target = file ? doc_file_incoming(store, file, text, size) : NULL;
  if (!target) return false;
  spfx_allocator a = store->allocator;
  edits_owner *owner = BAS_NEW(a, edits_owner);
  owner->allocator = a;
  doc_context quiet = store->context;
  quiet.quiet = true;
  doc_tree *copy = doc_tree_borrow(file->tree);
  bool whole = doc_tree_diff(&quiet, copy, target, &owner->changes);
  doc_tree_free(copy);
  doc_tree_free(target);
  if (!whole) {
    doc_store_report(store, SPFX_ERROR, "document.diff-failed", (spfx_at){doc, {0}},
                     "Open the file as it is instead.",
                     "The difference to this text can't be written as a list of changes.");
    doc_changes_free(a, &owner->changes);
    BAS_DELETE(a, owner);
    return false;
  }
  out->owner = owner;
  out->count = owner->count = (size_t)owner->changes.count;
  if (out->count) out->items = BAS_NEW_ARRAY(a, spfx_doc_edit, out->count);
  for (size_t i = 0; i < out->count; i++) out->items[i] = owner->changes.items[i].edit;
  return true;
}

void spfx_doc_edits_free(spfx_doc_edits *edits) {
  edits_owner *owner = edits ? edits->owner : NULL;
  if (!owner) return;
  spfx_allocator a = owner->allocator;
  BAS_FREE_ARRAY(a, edits->items, owner->count);
  doc_changes_free(a, &owner->changes);
  BAS_DELETE(a, owner);
  *edits = (spfx_doc_edits){0};
}
