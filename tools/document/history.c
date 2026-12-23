#include "document/store.h"
#include "os/os.h"

#include <stdio.h>

// Values at least this long are worth shortening once their step is no longer the newest.
#define CUT_MIN 256

// ---- Steps ----

void doc_step_free(spfx_store *store, doc_step *step) {
  spfx_allocator a = store->allocator;
  if (step->label) bas_free(a, step->label, strlen(step->label) + 1);
  if (step->merge_key) bas_free(a, step->merge_key, strlen(step->merge_key) + 1);
  doc_changes_free(a, &step->changes);
  for (int i = 0; i < step->born.count; i++) {
    doc_born *born = &step->born.items[i];
    bas_free(a, born->text, strlen(born->text) + 1);
    if (born->held) doc_file_free(store, born->held);
  }
  BAS_ARRAY_FREE(a, &step->born);
  BAS_ARRAY_FREE(a, &step->docs);
  bas_map_free(&step->last);
  *step = (doc_step){0};
  bas_map_init(&step->last, a);
}

static char *copy_text(spfx_allocator a, const char *text) {
  size_t size = strlen(text) + 1;
  return memcpy(bas_alloc(a, size), text, size);
}

static bool touches(const doc_step *step, spfx_id doc) {
  if (!doc.value) return true;
  for (int i = 0; i < step->docs.count; i++)
    if (step->docs.items[i].value == doc.value) return true;
  return false;
}

// Equal for changes of the same field, and for everything that adds, removes or moves the same object.
static uint64_t thing(const spfx_doc_edit *edit) {
  uint64_t seed = bas_hash_u64(edit->at.doc.value) ^ edit->at.object.value;
  bool field = edit->kind == SPFX_DOC_EDIT_SET;
  uint64_t hash = field ? bas_hash(edit->key, strlen(edit->key), seed) : bas_hash("object", 7, seed);
  return hash ? hash : 1;
}

static int last_of(const doc_step *step, uint64_t hash) {
  uint64_t index;
  return bas_map_get(&step->last, hash, &index) ? (int)index - 1 : -1;
}

static void append(spfx_store *store, doc_step *step, doc_change change) {
  uint64_t hash = thing(&change.edit);
  change.earlier = last_of(step, hash);
  BAS_PUSH(store->allocator, &step->changes, change);
  bas_map_set(&step->last, hash, (uint64_t)step->changes.count);
}

static doc_change take_last(doc_step *step) {
  doc_change change = step->changes.items[--step->changes.count];
  uint64_t hash = thing(&change.edit);
  if (change.earlier >= 0) {
    bas_map_set(&step->last, hash, (uint64_t)change.earlier + 1);
  } else {
    bas_map_remove(&step->last, hash);
  }
  return change;
}

static bool same_text(const char *a, const char *b) {
  return a == b || (a && b && strcmp(a, b) == 0);
}
static bool same_place(spfx_doc_place a, spfx_doc_place b) {
  return a.parent.value == b.parent.value && a.after.value == b.after.value;
}
static bool same_thing(const spfx_doc_edit *a, const spfx_doc_edit *b) {
  return a->at.doc.value == b->at.doc.value && a->at.object.value == b->at.object.value &&
         (a->kind == SPFX_DOC_EDIT_SET) == (b->kind == SPFX_DOC_EDIT_SET) &&
         (a->kind != SPFX_DOC_EDIT_SET || strcmp(a->key, b->key) == 0);
}

static bool changes_nothing(const spfx_doc_edit *edit) {
  switch (edit->kind) {
  case SPFX_DOC_EDIT_SET:
    return same_text(edit->before, edit->after) && same_text(edit->before_line, edit->after_line) &&
           same_text(edit->from_key, edit->to_key);
  case SPFX_DOC_EDIT_MOVE:
    return same_place(edit->from, edit->to) && same_text(edit->before_line, edit->after_line) &&
           same_text(edit->from_key, edit->to_key);
  default: return false;
  }
}

// Whether a change only rewrites a line where it stands. Such a change can be told apart from no other in the
// step, so it may be folded into an earlier one.
static bool in_place(const spfx_doc_edit *edit) {
  return edit->kind == SPFX_DOC_EDIT_SET && edit->before && edit->after &&
         same_text(edit->from_key, edit->to_key);
}

// One edit from the state before the first to the state after the second. False if a single edit can't say
// it.
static bool join(spfx_allocator a, const doc_change *first, const doc_change *second, doc_change *out) {
  const spfx_doc_edit *f = &first->edit, *s = &second->edit;
  if (!same_thing(f, s) || f->kind != s->kind) return false;
  spfx_doc_edit both = *f;
  if (f->kind == SPFX_DOC_EDIT_SET) {
    if (!same_text(f->after, s->before) || !same_text(f->after_line, s->before_line)) return false;
    both.after = s->after, both.after_line = s->after_line;
    both.has_component = s->has_component;
    if (!in_place(s)) both.to_key = s->to_key;
  } else if (f->kind == SPFX_DOC_EDIT_MOVE) {
    if (!same_place(f->to, s->from)) return false;
    both.to = s->to;
    bool f_line = f->before_line || f->after_line, s_line = s->before_line || s->after_line;
    if (f_line && s_line && !same_text(f->after_line, s->before_line)) return false;
    if (s_line) both.after_line = s->after_line, both.to_key = s->to_key;
    if (s_line && !f_line) both.before_line = s->before_line, both.from_key = s->from_key;
    if (both.from.parent.value == both.to.parent.value) {
      // A move within one parent has no lines, so the two must have left the line as it was.
      if (!same_text(both.before_line, both.after_line) || !same_text(both.from_key, both.to_key))
        return false;
      both.before_line = both.after_line = both.from_key = both.to_key = NULL;
    }
  } else {
    return false;
  }
  *out = doc_change_copy(a, &both);
  out->before_at = first->before_at, out->after_at = second->after_at;
  return true;
}

// Removing an object that this step added leaves nothing, whatever was set on it in between.
static bool forget_added(spfx_store *store, doc_step *step, const spfx_doc_edit *edit) {
  if (edit->kind != SPFX_DOC_EDIT_REMOVE) return false;
  int first = step->changes.count - 1;
  while (first >= 0) {
    const spfx_doc_edit *e = &step->changes.items[first].edit;
    if (e->at.object.value != edit->at.object.value || e->at.doc.value != edit->at.doc.value) return false;
    if (e->kind == SPFX_DOC_EDIT_INSERT) break;
    if (e->kind == SPFX_DOC_EDIT_REMOVE) return false;
    first--;
  }
  if (first < 0) return false;
  while (step->changes.count > first) {
    doc_change change = take_last(step);
    doc_change_free(store->allocator, &change);
  }
  return true;
}

static void fold(spfx_store *store, doc_step *step, doc_change change) {
  spfx_allocator a = store->allocator;
  for (;;) {
    if (changes_nothing(&change.edit) || forget_added(store, step, &change.edit)) {
      doc_change_free(a, &change);
      return;
    }
    doc_change joined;
    int count = step->changes.count;
    if (count && join(a, &step->changes.items[count - 1], &change, &joined)) {
      doc_change last = take_last(step);
      doc_change_free(a, &last);
      doc_change_free(a, &change);
      change = joined;
      continue; // It may now fit one still earlier, or be nothing.
    }
    int earlier = in_place(&change.edit) ? last_of(step, thing(&change.edit)) : -1;
    if (earlier >= 0) {
      spfx_doc_edit object = {.kind = SPFX_DOC_EDIT_INSERT, .at = change.edit.at};
      doc_change *target = &step->changes.items[earlier];
      if (target->edit.after && earlier > last_of(step, thing(&object)) &&
          join(a, target, &change, &joined)) {
        joined.earlier = target->earlier;
        doc_change_free(a, target);
        *target = joined;
        doc_change_free(a, &change);
        return;
      }
    }
    append(store, step, change);
    return;
  }
}

static void note_document(spfx_store *store, doc_step *step, spfx_id doc) {
  if (!step->docs.count || !touches(step, doc)) BAS_PUSH(store->allocator, &step->docs, doc);
}

void doc_step_record(spfx_store *store, doc_change *change) {
  fold(store, &store->open, *change);
}

const doc_change *doc_step_last(const spfx_store *store, spfx_at at, const char *key) {
  spfx_doc_edit edit = {.kind = SPFX_DOC_EDIT_SET, .at = at, .key = key};
  int index = last_of(&store->open, thing(&edit));
  const doc_change *change = index < 0 ? NULL : &store->open.changes.items[index];
  return change && same_thing(&change->edit, &edit) ? change : NULL;
}

// ---- Documents made in a step ----

void doc_step_born(spfx_store *store, spfx_id doc) {
  doc_text text = {store->allocator};
  doc_tree_write(doc_file_find(store, doc)->tree, &text);
  doc_born born = {.id = doc, .text = copy_text(store->allocator, text.ptr ? text.ptr : "")};
  doc_text_free(&text);
  BAS_PUSH(store->allocator, &store->open.born, born);
}

// Takes the documents a step made out of the store, keeping them.
static void take_out(spfx_store *store, doc_step *step) {
  for (int i = step->born.count - 1; i >= 0; i--) {
    doc_born *born = &step->born.items[i];
    doc_file *file = born->held ? NULL : doc_file_find(store, born->id);
    if (!file) continue;
    doc_file_detach(store, file);
    born->held = file;
  }
}

static void put_back(spfx_store *store, doc_step *step) {
  for (int i = 0; i < step->born.count; i++) {
    doc_born *born = &step->born.items[i];
    if (born->held) doc_file_attach(store, born->held);
    born->held = NULL;
  }
}

static bool reads_as_made(const spfx_store *store, const doc_born *born) {
  const doc_file *file = doc_file_find(store, born->id);
  if (!file) return false;
  doc_text text = {store->allocator};
  doc_tree_write(file->tree, &text);
  bool same = !strcmp(text.ptr ? text.ptr : "", born->text);
  doc_text_free(&text);
  return same;
}

// The open document whose file would be the same one. Letter case doesn't tell files apart everywhere.
static bool path_taken(const spfx_store *store, const char *path) {
  for (int i = 0; i < store->files.count; i++)
    if (!tls_path_compare_folded(store->files.items[i]->tree->path, path)) return true;
  return false;
}

// Why the documents of a step can't be taken away, or brought back. NULL if they can; else *born is the one.
static const char *born_stays(const spfx_store *store, const doc_step *step, bool undo,
                              const doc_born **born) {
  for (int i = 0; i < step->born.count; i++) {
    const doc_born *b = *born = &step->born.items[i];
    if (undo) {
      const doc_file *file = doc_file_find(store, b->id);
      if (!file) return "its file is no longer open";
      // Undo never deletes a file.
      if (file->saved) return "it has been saved since";
    } else {
      if (!b->held || doc_file_find(store, b->id)) return "a document with its ID is open";
      if (path_taken(store, b->held->tree->path)) return "another file has its path now";
    }
  }
  return NULL;
}

static void report_born(spfx_store *store, const doc_step *step, const doc_born *born, bool undo,
                        const char *why) {
  const doc_file *file = born->held ? born->held : doc_file_find(store, born->id);
  char id[SPFX_ID_TEXT_SIZE];
  spfx_id_format(born->id, id);
  doc_store_report(
      store, SPFX_WARNING, undo ? "document.undo-stale" : "document.redo-stale", (spfx_at){born->id, {0}},
      undo ? "Delete the file if it isn't wanted." : "Make it again by hand.", "\"%s\" can't be %s: %s: %s.",
      step->label, undo ? "undone" : "redone", file ? file->tree->path : id, why);
}

// ---- Long values ----

static uint64_t text_hash(const char *text, size_t length) {
  return bas_hash(text, length, 0);
}

// Shortens a change of a long value to the middle that differs.
static void cut(spfx_allocator a, doc_change *change) {
  const spfx_doc_edit *edit = &change->edit;
  if (change->cut || edit->kind != SPFX_DOC_EDIT_SET || !edit->before || !edit->after || !edit->before_line ||
      !edit->after_line || !*edit->key)
    return;
  size_t before = strlen(edit->before), after = strlen(edit->after), shorter = BAS_MIN(before, after);
  size_t front = 0, back = 0;
  if (shorter < CUT_MIN) return;
  while (front < shorter && edit->before[front] == edit->after[front]) front++;
  while (back < shorter - front && edit->before[before - 1 - back] == edit->after[after - 1 - back]) back++;
  bas_arena scratch;
  bas_arena_init(&scratch, a, 4096);
  spfx_doc_edit small = *edit;
  small.before = bas_arena_strdup(&scratch, (spfx_str){edit->before + front, before - front - back});
  small.after = bas_arena_strdup(&scratch, (spfx_str){edit->after + front, after - front - back});
  small.before_line = bas_arena_printf(&scratch, "%.*s%s", (int)change->before_at, edit->before_line,
                                       edit->before_line + change->before_at + before);
  small.after_line = bas_arena_printf(&scratch, "%.*s%s", (int)change->after_at, edit->after_line,
                                      edit->after_line + change->after_at + after);
  doc_change out = doc_change_copy(a, &small);
  out.earlier = change->earlier;
  out.before_at = change->before_at, out.after_at = change->after_at;
  out.cut = true, out.cut_front = front, out.cut_back = back;
  out.before_hash = text_hash(edit->before, before), out.after_hash = text_hash(edit->after, after);
  bas_arena_free(&scratch);
  doc_change_free(a, change);
  *change = out;
}

// Puts the start and end of a value around the middle that was kept.
static const char *whole_value(bas_arena *scratch, const doc_change *change, const char *other,
                               const char *middle) {
  size_t length = strlen(other), kept = strlen(middle);
  char *value = bas_arena_alloc(scratch, change->cut_front + kept + change->cut_back + 1);
  memcpy(value, other, change->cut_front);
  memcpy(value + change->cut_front, middle, kept);
  memcpy(value + change->cut_front + kept, other + length - change->cut_back, change->cut_back);
  value[change->cut_front + kept + change->cut_back] = 0;
  return value;
}

// The edit that undoes or redoes a change, with whole values. False if a long value is not the one it was
// shortened from.
static bool replay(const spfx_store *store, bas_arena *scratch, const doc_change *change, bool undo,
                   spfx_doc_edit *out) {
  *out = undo ? doc_edit_inverse(&change->edit) : change->edit;
  if (!change->cut) return true;
  const char *now = spfx_doc_get(store, change->edit.at, change->edit.key);
  uint64_t wanted = undo ? change->after_hash : change->before_hash;
  if (!now || strlen(now) < change->cut_front + change->cut_back || text_hash(now, strlen(now)) != wanted)
    return false;
  size_t before_at = undo ? change->after_at : change->before_at;
  size_t after_at = undo ? change->before_at : change->after_at;
  out->before = bas_arena_strdup(scratch, bas_str(now));
  out->after = whole_value(scratch, change, now, out->after);
  out->before_line = bas_arena_printf(scratch, "%.*s%s%s", (int)before_at, out->before_line, out->before,
                                      out->before_line + before_at);
  out->after_line = bas_arena_printf(scratch, "%.*s%s%s", (int)after_at, out->after_line, out->after,
                                     out->after_line + after_at);
  return true;
}

// ---- Opening and closing steps ----

bool spfx_doc_begin(spfx_store *store, const char *label) {
  if (!doc_store_enter(store)) return false;
  if (store->depth++) return true;
  store->failed = false;
  store->open.label = copy_text(store->allocator, label ? label : "Edit");
  return true;
}

void spfx_doc_merge_key(spfx_store *store, const char *key) {
  if (!store->depth || !key || !doc_store_enter(store)) return;
  if (store->open.merge_key)
    bas_free(store->allocator, store->open.merge_key, strlen(store->open.merge_key) + 1);
  store->open.merge_key = copy_text(store->allocator, key);
}

// Takes back edits that were just made, newest first. Nothing came in between, so none can be refused.
static void take_back(spfx_store *store, const doc_changes *made, spfx_doc_origin origin) {
  char why[DOC_WHY_SIZE];
  for (int i = made->count - 1; i >= 0; i--) {
    spfx_doc_edit edit = doc_edit_inverse(&made->items[i].edit);
    doc_outcome outcome = doc_store_edit(store, &edit, DOC_EXACT, origin, NULL, why);
    BAS_ASSERT(outcome != DOC_REFUSED, why);
    (void)outcome;
  }
}

static void roll_back(spfx_store *store) {
  take_back(store, &store->open.changes, SPFX_DOC_ORIGIN_UNDO);
  take_out(store, &store->open);
  doc_step_free(store, &store->open);
}

static void drop_step(spfx_store *store, int index) {
  store->history_bytes -= store->steps.items[index].bytes;
  doc_step_free(store, &store->steps.items[index]);
  memmove(&store->steps.items[index], &store->steps.items[index + 1],
          sizeof(doc_step) * (size_t)(store->steps.count - index - 1));
  store->steps.count--;
}

static int find_step(const spfx_store *store, spfx_id focus, bool undone) {
  int best = -1;
  for (int i = 0; i < store->steps.count; i++) {
    const doc_step *step = &store->steps.items[i];
    if (step->undone == undone && touches(step, focus) &&
        (best < 0 || step->order > store->steps.items[best].order))
      best = i;
  }
  return best;
}

// Works out what a step needs, after its changes were put in their final form.
static void measure(spfx_store *store, doc_step *step) {
  store->history_bytes -= step->bytes;
  step->bytes = sizeof(doc_step) + strlen(step->label) + 1;
  step->bytes += (size_t)step->changes.capacity * sizeof(doc_change) + (size_t)step->last.capacity * 16;
  for (int i = 0; i < step->born.count; i++)
    step->bytes += sizeof(doc_born) + strlen(step->born.items[i].text) + 1;
  for (int i = 0; i < step->changes.count; i++) step->bytes += step->changes.items[i].size;
  store->history_bytes += step->bytes;
}

// The newest step stays whole, because the next one may still join it.
static void seal(spfx_store *store, doc_step *step) {
  for (int i = 0; i < step->changes.count; i++) cut(store->allocator, &step->changes.items[i]);
  bas_map_free(&step->last);
  measure(store, step);
}

static void finish_changes(spfx_store *store, doc_step *step) {
  int kept = 0;
  for (int i = 0; i < step->born.count; i++) note_document(store, step, step->born.items[i].id);
  for (int i = 0; i < step->changes.count; i++) {
    doc_change *change = &step->changes.items[i];
    if (changes_nothing(&change->edit)) {
      doc_change_free(store->allocator, change);
    } else {
      note_document(store, step, change->edit.at.doc);
      step->changes.items[kept++] = *change;
    }
  }
  if (kept == step->changes.count) return;
  // Indices have moved.
  step->changes.count = 0;
  bas_map_clear(&step->last);
  for (int i = 0; i < kept; i++) append(store, step, step->changes.items[i]);
}

static bool joins(const spfx_store *store, const doc_step *last, const doc_step *next, uint64_t now) {
  return store->now && !last->undone && last->merge_key && next->merge_key &&
         strcmp(last->merge_key, next->merge_key) == 0 && last->serial == store->serial &&
         now >= last->time && now - last->time < DOC_MERGE_MS;
}

static void push_step(spfx_store *store) {
  doc_step *open = &store->open;
  uint64_t now = store->now ? store->now(store->now_user) : 0;
  for (int i = 0; i < open->born.count; i++) note_document(store, open, open->born.items[i].id);
  for (int i = store->steps.count - 1; i >= 0; i--) {
    bool meets = false;
    for (int d = 0; d < open->docs.count; d++)
      meets = meets || touches(&store->steps.items[i], open->docs.items[d]);
    if (store->steps.items[i].undone && meets) drop_step(store, i);
  }
  int newest = find_step(store, (spfx_id){0}, false);
  doc_step *last = newest < 0 ? NULL : &store->steps.items[newest];
  if (last && joins(store, last, open, now)) {
    for (int i = 0; i < open->changes.count; i++) fold(store, last, open->changes.items[i]);
    open->changes.count = 0;
    for (int i = 0; i < open->born.count; i++) BAS_PUSH(store->allocator, &last->born, open->born.items[i]);
    open->born.count = 0;
    doc_step_free(store, open);
    finish_changes(store, last);
    last->time = now;
    last->order = ++store->order;
    if (last->changes.count || last->born.count) {
      measure(store, last);
    } else {
      drop_step(store, newest);
    }
    return;
  }
  if (last && last->last.capacity) seal(store, last);
  open->time = now;
  open->order = ++store->order;
  open->serial = store->serial;
  measure(store, open);
  BAS_PUSH(store->allocator, &store->steps, *open);
  *open = (doc_step){0};
  bas_map_init(&open->last, store->allocator);
  // The newest step is kept whatever its size: the last thing done can always be undone.
  while (store->history_bytes > DOC_HISTORY_BYTES && store->steps.count > 1) {
    int oldest = 0;
    for (int i = 1; i < store->steps.count; i++)
      if (store->steps.items[i].order < store->steps.items[oldest].order) oldest = i;
    drop_step(store, oldest);
  }
}

// The first change that wrote lines into an object which now is too large or would not read back as it is in
// memory, or -1. Each object is read once: a step may change one a thousand times.
static int first_unreadable(const spfx_store *store, const doc_changes *made) {
  bas_map seen;
  bas_map_init(&seen, store->allocator);
  int bad = -1;
  for (int i = 0; i < made->count && bad < 0; i++) {
    const spfx_doc_edit *edit = &made->items[i].edit;
    if (edit->kind != SPFX_DOC_EDIT_SET && edit->kind != SPFX_DOC_EDIT_MOVE) continue;
    uint64_t key = bas_hash_u64(edit->at.doc.value) ^ edit->at.object.value;
    key += !key;
    if (bas_map_get(&seen, key, NULL)) continue;
    bas_map_set(&seen, key, 1);
    const doc_file *file = doc_file_find(store, edit->at.doc);
    const doc_object *object = file ? doc_find(file->tree, edit->at.object) : NULL;
    if (object && !(doc_object_fits(object) && doc_object_reads_back(&store->context, file->tree, object)))
      bad = i;
  }
  bas_map_free(&seen);
  return bad;
}

// Whether the open step may be kept. Reports why not.
static bool step_reads_back(spfx_store *store) {
  int bad = first_unreadable(store, &store->open.changes);
  if (bad >= 0)
    doc_store_report(store, SPFX_ERROR, "document.edit-refused", store->open.changes.items[bad].edit.at, NULL,
                     "Nothing was changed, because the file would not read back as it is shown.");
  return bad < 0;
}

bool spfx_doc_commit(spfx_store *store) {
  if (!store->depth || !doc_store_enter(store)) return false;
  if (--store->depth) return !store->failed;
  bool failed = store->failed || !step_reads_back(store);
  store->failed = false;
  if (failed) {
    roll_back(store);
  } else {
    finish_changes(store, &store->open);
    if (store->open.changes.count || store->open.born.count) {
      push_step(store);
    } else {
      doc_step_free(store, &store->open);
    }
  }
  doc_store_notify(store, NULL, failed ? SPFX_DOC_ORIGIN_UNDO : SPFX_DOC_ORIGIN_EDIT);
  return !failed;
}

void spfx_doc_cancel(spfx_store *store) {
  if (!store->depth || !doc_store_enter(store)) return;
  if (--store->depth) {
    // The callers outside still have to close their part, which then holds nothing.
    take_back(store, &store->open.changes, SPFX_DOC_ORIGIN_UNDO);
    doc_changes_free(store->allocator, &store->open.changes);
    bas_map_clear(&store->open.last);
    take_out(store, &store->open);
    store->failed = true;
    return;
  }
  store->failed = false;
  roll_back(store);
  doc_store_notify(store, NULL, SPFX_DOC_ORIGIN_UNDO);
}

bool spfx_doc_step_open(const spfx_store *store) {
  return store->depth > 0;
}

// ---- Undo and redo ----

static void report_stale(spfx_store *store, const doc_step *step, const spfx_doc_edit *edit, bool undo,
                         const char *why) {
  const doc_file *file = doc_file_find(store, edit->at.doc);
  const doc_object *object = file ? doc_find(file->tree, edit->at.object) : NULL;
  doc_text name = {store->allocator};
  if (object) {
    doc_object_label(object, &name);
  } else {
    char id[SPFX_ID_TEXT_SIZE];
    spfx_id_format(edit->at.object.value ? edit->at.object : edit->at.doc, id);
    doc_text_add(&name, bas_str(id));
  }
  bool field = edit->kind == SPFX_DOC_EDIT_SET && edit->key && *edit->key;
  doc_store_report(store, SPFX_WARNING, undo ? "document.undo-stale" : "document.redo-stale", edit->at,
                   undo ? "Undo again to take back the step before it." : "Make the change again by hand.",
                   "\"%s\" can't be %s: %s%s%s: %s.", step->label, undo ? "undone" : "redone", name.ptr,
                   field ? ", " : "", field ? edit->key : "", why);
  doc_text_free(&name);
}

// Children that come to a parent the step brought back, or that the step's lines name, have to leave it again
// the other way, so the moves join the step: undo goes through it from the end, redo from the start.
static void adopt_in_step(spfx_store *store, doc_step *step, doc_changes *made, bool undo,
                          spfx_doc_origin origin) {
  int replayed = made->count;
  for (int i = 0; i < replayed; i++) {
    spfx_id doc = made->items[i].edit.at.doc;
    if (i + 1 < replayed && made->items[i + 1].edit.at.doc.value == doc.value) continue;
    int first = made->count;
    doc_store_adopt(store, doc, origin, made);
    for (int j = first; j < made->count; j++) {
      spfx_doc_edit move = undo ? doc_edit_inverse(&made->items[j].edit) : made->items[j].edit;
      doc_change change = doc_change_copy(store->allocator, &move);
      change.earlier = -1;
      BAS_PUSH(store->allocator, &step->changes, change);
      if (!undo) continue;
      memmove(step->changes.items + 1, step->changes.items,
              sizeof(change) * (size_t)(step->changes.count - 1));
      step->changes.items[0] = change;
    }
  }
  if (made->count > replayed) measure(store, step);
}

static bool step_back_or_forth(spfx_store *store, spfx_id focus, bool undo) {
  if (!doc_store_enter(store)) return false;
  if (store->depth) {
    doc_store_report(store, SPFX_ERROR, "document.step-open", (spfx_at){focus, {0}},
                     "Finish or cancel it first.", "Nothing can be %s while a change is being made.",
                     undo ? "undone" : "redone");
    return false;
  }
  int index = find_step(store, focus, !undo);
  if (index < 0) return false;
  spfx_doc_origin origin = undo ? SPFX_DOC_ORIGIN_UNDO : SPFX_DOC_ORIGIN_REDO;
  doc_step *step = &store->steps.items[index];
  const doc_born *born = NULL;
  const char *stays = born_stays(store, step, undo, &born);
  if (stays) {
    report_born(store, step, born, undo, stays);
    drop_step(store, index);
    store->serial++;
    doc_store_notify(store, NULL, origin);
    return false;
  }
  if (!undo) put_back(store, step);
  doc_changes made = {0};
  bas_arena scratch;
  bas_arena_init(&scratch, store->allocator, 0);
  char why[DOC_WHY_SIZE];
  bool stale = false;
  for (int i = 0; i < step->changes.count && !stale; i++) {
    const doc_change *change = &step->changes.items[undo ? step->changes.count - 1 - i : i];
    spfx_doc_edit edit;
    bas_arena_mark mark = bas_arena_save(&scratch);
    snprintf(why, sizeof(why), "it has changed since");
    stale = !replay(store, &scratch, change, undo, &edit) ||
            doc_store_edit(store, &edit, DOC_EXACT, origin, &made, why) == DOC_REFUSED;
    if (stale) report_stale(store, step, &change->edit, undo, why);
    bas_arena_restore(&scratch, mark);
  }
  if (!stale) {
    bas_map seen;
    bas_map_init(&seen, store->allocator);
    for (int i = made.count - 1; i >= 0; i--) {
      spfx_doc_edit edit = made.items[i].edit; // Settling may move the list.
      doc_store_settle(store, &seen, &edit, origin, &made);
    }
    bas_map_free(&seen);
    int culprit;
    // Every line that came back must stand beside what is there now.
    culprit = first_unreadable(store, &made);
    if (culprit >= 0) {
      stale = true;
      report_stale(store, step, &made.items[culprit].edit, undo, "something added since stands in its way");
    }
  }
  for (int i = 0; undo && !stale && i < step->born.count; i++) {
    stale = !reads_as_made(store, &step->born.items[i]);
    if (stale) report_born(store, step, &step->born.items[i], undo, "it has changed since");
  }
  if (!stale) adopt_in_step(store, step, &made, undo, origin);
  if (undo && !stale) take_out(store, step);
  if (stale) {
    take_back(store, &made, origin);
    if (!undo) take_out(store, step);
    drop_step(store, index);
  } else {
    step->undone = undo;
    step->order = ++store->order;
  }
  store->serial++;
  doc_changes_free(store->allocator, &made);
  bas_arena_free(&scratch);
  doc_store_notify(store, NULL, origin);
  return !stale;
}

bool spfx_doc_undo(spfx_store *store, spfx_id focus) {
  return step_back_or_forth(store, focus, true);
}
bool spfx_doc_redo(spfx_store *store, spfx_id focus) {
  return step_back_or_forth(store, focus, false);
}

const char *spfx_doc_undo_label(const spfx_store *store, spfx_id focus) {
  int index = find_step(store, focus, false);
  return index < 0 ? NULL : store->steps.items[index].label;
}
const char *spfx_doc_redo_label(const spfx_store *store, spfx_id focus) {
  int index = find_step(store, focus, true);
  return index < 0 ? NULL : store->steps.items[index].label;
}
