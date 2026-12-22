#include "document/store.h"

#include <stdio.h>

// ---- Changes ----

doc_change doc_change_copy(spfx_allocator a, const spfx_doc_edit *edit) {
  doc_change change = {.edit = *edit, .earlier = -1};
  const char **strings[] = {&change.edit.key,         &change.edit.before,     &change.edit.after,
                            &change.edit.before_line, &change.edit.after_line, &change.edit.from_key,
                            &change.edit.to_key,      &change.edit.block};
  size_t sizes[BAS_COUNT(strings)] = {0};
  for (int i = 0; i < BAS_COUNT(strings); i++) {
    if (*strings[i]) sizes[i] = strlen(*strings[i]) + 1;
    change.size += sizes[i];
  }
  if (!change.size) return change;
  char *out = change.memory = bas_alloc(a, change.size);
  for (int i = 0; i < BAS_COUNT(strings); i++) {
    if (!sizes[i]) continue;
    memcpy(out, *strings[i], sizes[i]);
    *strings[i] = out;
    out += sizes[i];
  }
  return change;
}

void doc_change_free(spfx_allocator a, doc_change *change) {
  bas_free(a, change->memory, change->size);
  *change = (doc_change){.earlier = -1};
}

void doc_changes_free(spfx_allocator a, doc_changes *changes) {
  for (int i = 0; i < changes->count; i++) doc_change_free(a, &changes->items[i]);
  BAS_ARRAY_FREE(a, changes);
}

spfx_doc_edit doc_edit_inverse(const spfx_doc_edit *edit) {
  spfx_doc_edit out = *edit;
  if (edit->kind == SPFX_DOC_EDIT_INSERT) out.kind = SPFX_DOC_EDIT_REMOVE;
  if (edit->kind == SPFX_DOC_EDIT_REMOVE) out.kind = SPFX_DOC_EDIT_INSERT;
  out.before = edit->after, out.after = edit->before;
  out.had_component = edit->has_component, out.has_component = edit->had_component;
  out.before_line = edit->after_line, out.after_line = edit->before_line;
  out.from_key = edit->to_key, out.to_key = edit->from_key;
  out.from = edit->to, out.to = edit->from;
  return out;
}

// ---- Looking at objects ----

const char *doc_entry_text(const doc_entry *entry) {
  return entry->value.ptr ? entry->value.ptr : "";
}

bool doc_same_value(const spfx_doc_field_rule *rule, const char *a, const char *b) {
  if (!a || !b) return a == b;
  return strcmp(a, b) == 0 || doc_value_equal(rule, a, b);
}

static bool is_empty_table(const char *value) {
  if (*value++ != '{') return false;
  while (*value == ' ' || *value == '\t') value++;
  return *value == '}';
}

size_t doc_component_length(const char *key, const char *value) {
  if (!*key || *key == '[') return 0;
  size_t length = doc_key_component(key);
  return !length && value && is_empty_table(value) ? strlen(key) : length;
}

static bool in_component(const doc_entry *entry, const char *component, size_t length) {
  return entry->key.len >= length && memcmp(entry->key.ptr, component, length) == 0 &&
         (entry->key.len == length || entry->key.ptr[length] == '.');
}

bool doc_component_present(const doc_object *object, const char *component, size_t length) {
  if (!length) return false;
  for (int i = 0; i < object->entries.count; i++)
    if (in_component(&object->entries.items[i], component, length)) return true;
  return false;
}

int doc_component_marker(const doc_object *object, const char *component, size_t length) {
  for (int i = 0; i < object->entries.count; i++) {
    const doc_entry *entry = &object->entries.items[i];
    if (entry->key.len == length && memcmp(entry->key.ptr, component, length) == 0)
      return is_empty_table(doc_entry_text(entry)) ? i : -1;
  }
  return -1;
}

void doc_object_label(const doc_object *object, doc_text *out) {
  int name = doc_entry_find(object, "name");
  size_t start = out->len;
  if (name >= 0 && doc_value_string(object->entries.items[name].value, out) && out->len > start) return;
  char id[SPFX_ID_TEXT_SIZE];
  spfx_id_format(object->id, id);
  doc_text_add(out, object->id.value ? bas_str(id) : SPFX_STR("the document"));
}

static bool same_object(const doc_context *context, const doc_tree *tree, const doc_object *a,
                        const doc_object *b) {
  if (a->id.value != b->id.value || !bas_str_eq(a->kind, b->kind) || a->entries.count != b->entries.count)
    return false;
  for (int i = 0; i < a->entries.count; i++) {
    const doc_entry *entry = &a->entries.items[i];
    int other = doc_entry_find(b, entry->key.ptr);
    if (other < 0) return false;
    spfx_doc_field_rule rule;
    bool known = doc_rule(context->schema, tree->type, a->kind.ptr, entry->key.ptr, &rule);
    if (!doc_same_value(known ? &rule : NULL, doc_entry_text(entry),
                        doc_entry_text(&b->entries.items[other])))
      return false;
  }
  return true;
}

// Whether a parent line's value leads to this object. "<instance>/<child>" hangs below the instance.
static bool names_parent(const doc_tree *tree, const doc_entry *line, const doc_object *parent) {
  doc_text text = {tree->allocator};
  bool same = false;
  if (doc_value_string(line->value, &text) && text.len) {
    char *slash = strchr(text.ptr, '/');
    if (slash) *slash = 0;
    spfx_id id = spfx_id_parse(text.ptr);
    same = id.value && id.value == parent->id.value;
  }
  doc_text_free(&text);
  return same;
}

// The object a parent line names, or NULL.
static const doc_object *named_by(const doc_tree *tree, const doc_entry *line) {
  doc_text text = {tree->allocator};
  const doc_object *named = NULL;
  if (doc_value_string(line->value, &text) && text.len) {
    char *slash = strchr(text.ptr, '/');
    if (slash) *slash = 0;
    spfx_id id = spfx_id_parse(text.ptr);
    if (id.value) named = doc_find(tree, id);
  }
  doc_text_free(&text);
  return named;
}

// ---- Making one edit ----

typedef struct maker {
  const doc_context *context;
  doc_tree *tree;
  const spfx_doc_edit *edit;
  doc_mode mode;
  char *why;
  bas_arena scratch;  // Strings of done until they are copied.
  spfx_doc_edit done; // What really changed.
  size_t before_at, after_at;
} maker;

static doc_outcome refuse(maker *m, const char *why) {
  snprintf(m->why, DOC_WHY_SIZE, "%s", why);
  return DOC_REFUSED;
}

static const char *line_text(maker *m, const doc_entry *entry, size_t *value_at) {
  spfx_str parts[] = {entry->above, entry->lead, entry->value, entry->tail};
  size_t size = 1;
  for (int i = 0; i < BAS_COUNT(parts); i++) size += parts[i].len;
  char *text = bas_arena_alloc(&m->scratch, size), *out = text;
  for (int i = 0; i < BAS_COUNT(parts); i++) {
    if (parts[i].len) memcpy(out, parts[i].ptr, parts[i].len);
    out += parts[i].len;
  }
  *out = 0;
  *value_at = entry->above.len + entry->lead.len;
  return text;
}

static const char *keep(maker *m, const char *text) {
  return bas_arena_strdup(&m->scratch, bas_str(text));
}

static const char *key_before(const doc_object *object, int index) {
  return index > 0 ? object->entries.items[index - 1].key.ptr : "";
}

static void note_before(maker *m, const doc_object *object, int index) {
  const doc_entry *entry = &object->entries.items[index];
  m->done.before = keep(m, doc_entry_text(entry));
  m->done.before_line = line_text(m, entry, &m->before_at);
  m->done.from_key = keep(m, key_before(object, index));
}

// Also works out whether the value breaks its rule.
static void note_after(maker *m, doc_object *object, int index, const spfx_doc_field_rule *rule) {
  doc_entry *entry = &object->entries.items[index];
  m->done.after = keep(m, doc_entry_text(entry));
  m->done.after_line = line_text(m, entry, &m->after_at);
  m->done.to_key = keep(m, key_before(object, index));
  entry->invalid = false;
  toml_result_t parsed;
  char why[DOC_WHY_SIZE];
  if (rule && rule->type != SPFX_DOC_FIELD_ANY && doc_value_parse(entry->value, &parsed, why)) {
    entry->invalid = !doc_value_check(rule, doc_value_of(&parsed), why);
    toml_free(parsed);
  }
}

static bool is_toml(const char *value) {
  toml_result_t parsed;
  char why[DOC_WHY_SIZE];
  if (!doc_value_parse(bas_str(value), &parsed, why)) return false;
  toml_free(parsed);
  return true;
}

// Reads lines for an index of an object. They must say this value, or an edit could claim one thing and write
// another.
static bool read_line(maker *m, const doc_object *object, int index, const char *key, const char *line,
                      const char *value, doc_entry *out) {
  char why[DOC_WHY_SIZE];
  if (!doc_entry_parse(m->context, m->tree, object, index, key, bas_str(line), out, why)) return false;
  if (!value || strcmp(doc_entry_text(out), value) == 0) return true;
  doc_entry_free(m->tree, out);
  return false;
}

static bool is_head_word(const char *key) {
  return !strcmp(key, "spfx") || !strcmp(key, "id");
}

// Whether a field's line at this index reads as that field: under its group, or before any.
static bool in_home(const doc_object *object, int index, const char *key) {
  return bas_str_eq(doc_group_at(object, index), doc_group_home(object, bas_str(key)));
}

static doc_outcome add_line(maker *m, doc_object *object, const char *key, const char *value,
                            const spfx_doc_field_rule *rule) {
  int index = -1;
  if (m->edit->to_key) {
    int previous = *m->edit->to_key ? doc_entry_find(object, m->edit->to_key) : -1;
    if (previous >= 0 || !*m->edit->to_key) index = previous + 1;
  }
  // The first line of a file says what it is. Undo puts back what stood there.
  if (index == 0 && object == &m->tree->root && m->mode != DOC_EXACT && !is_head_word(key)) index = -1;
  if (index < 0) index = doc_entry_place(m->context, m->tree, object, key);
  if (*key == '[') {
    // A group goes where it takes no line out of the group it is in.
    while (index < object->entries.count && object->entries.items[index].value.ptr) index++;
  } else if (!m->tree->script && !in_home(object, index, key)) {
    index = doc_entry_place(m->context, m->tree, object, key);
  }
  doc_entry entry;
  if (!m->edit->after_line || !read_line(m, object, index, key, m->edit->after_line, value, &entry)) {
    if (*key == '[' || !is_toml(value)) return refuse(m, "its new value can't be read");
    index = doc_entry_place(m->context, m->tree, object, key);
    entry = doc_entry_new(m->tree, object, index, key, bas_str(value));
  }
  doc_entry_insert(m->tree, object, index, entry);
  note_after(m, object, index, rule);
  return DOC_MADE;
}

static void take_line(maker *m, doc_object *object, int index) {
  note_before(m, object, index);
  doc_entry entry = doc_entry_take(object, index);
  doc_entry_free(m->tree, &entry);
}

// Picks one part of a line that three versions have. False if both sides rewrote it and neither may win.
static bool pick(doc_mode mode, spfx_str now, spfx_str before, spfx_str after, spfx_str *out) {
  *out = now;
  if (bas_str_eq(before, after) || bas_str_eq(now, after)) return true;
  if (bas_str_eq(now, before) || mode == DOC_OURS) *out = after;
  return bas_str_eq(now, before) || mode != DOC_EXACT;
}

// The line that has the edit's change of comments and spacing on top of what is there now. NULL if there is
// nothing to merge. Sets clash if both changed a comment and the mode is exact.
static const char *merged_line(maker *m, const doc_object *object, int index, const char *key,
                               const char *value, bool *clash) {
  const spfx_doc_edit *edit = m->edit;
  doc_entry before, after;
  if (!edit->before_line || !read_line(m, object, index, key, edit->before_line, NULL, &before)) return NULL;
  if (!read_line(m, object, index, key, edit->after_line, NULL, &after)) {
    doc_entry_free(m->tree, &before);
    return NULL;
  }
  doc_entry line = object->entries.items[index];
  size_t at;
  *clash = !pick(m->mode, line.above, before.above, after.above, &line.above) ||
           !pick(m->mode, line.lead, before.lead, after.lead, &line.lead) ||
           !pick(m->mode, line.tail, before.tail, after.tail, &line.tail);
  if (line.value.ptr) line.value = bas_str(value);
  const char *text = line_text(m, &line, &at);
  doc_entry_free(m->tree, &before);
  doc_entry_free(m->tree, &after);
  return text;
}

static doc_outcome replace_line(maker *m, doc_object *object, int index, const char *key, const char *wanted,
                                const spfx_doc_field_rule *rule) {
  const spfx_doc_edit *edit = m->edit;
  note_before(m, object, index);
  const char *now = m->done.before;
  // A value both sides reached in different spelling keeps the one it has.
  const char *value =
      (!edit->before || strcmp(now, edit->before) != 0) && doc_same_value(rule, now, wanted) ? now : wanted;
  const char *line = NULL;
  if (!m->tree->script && edit->after_line && edit->before) {
    bool clash = false;
    if (!edit->before_line || strcmp(edit->before_line, m->done.before_line) == 0) {
      line = edit->after_line;
    } else {
      line = merged_line(m, object, index, key, value, &clash);
    }
    if (clash) return refuse(m, "its comment has changed since");
  }

  int target = index;
  if (line && edit->from_key && edit->to_key && strcmp(edit->from_key, edit->to_key) != 0 &&
      strcmp(edit->to_key, m->done.from_key) != 0) {
    int previous = *edit->to_key ? doc_entry_find(object, edit->to_key) : -1;
    if (previous >= 0 || !*edit->to_key) target = previous < index ? previous + 1 : previous;
    if (target == 0 && object == &m->tree->root && m->mode != DOC_EXACT && !is_head_word(key)) target = index;
    // A line may only go where it keeps its name, and a group never passes a field.
    spfx_str there = doc_group_at(object, target < index ? target : target + 1);
    if (target != index && (*key == '[' || !bas_str_eq(there, doc_group_home(object, bas_str(key)))))
      target = index;
  }
  // A line that stays as it is only counts if it already says the value: an edit's line may say another one.
  if (target == index && strcmp(value, now) == 0 && (!line || strcmp(line, m->done.before_line) == 0))
    return DOC_HELD;

  if (line) {
    doc_entry old = doc_entry_take(object, index), entry;
    if (read_line(m, object, target, key, line, value, &entry)) {
      doc_entry_free(m->tree, &old);
      doc_entry_insert(m->tree, object, target, entry);
      note_after(m, object, target, rule);
      return DOC_MADE;
    }
    doc_entry_insert(m->tree, object, index, old);
  }
  if (strcmp(value, now) == 0) return DOC_HELD;
  if (*key == '[' || !is_toml(value)) return refuse(m, "its new value can't be read");
  doc_entry_set_value(m->tree, object, index, bas_str(value));
  note_after(m, object, index, rule);
  return DOC_MADE;
}

// Brings one line to a value, or away with NULL. The caller has checked that this is allowed.
static doc_outcome change_line(maker *m, doc_object *object, const char *key, const char *value,
                               const spfx_doc_field_rule *rule) {
  int index = doc_entry_find(object, key);
  if (value) {
    return index < 0 ? add_line(m, object, key, value, rule)
                     : replace_line(m, object, index, key, value, rule);
  }
  if (index < 0) return DOC_HELD;
  // Fields left below a group line that goes would take the name of the group above it.
  if (*key == '[' && index + 1 < object->entries.count && object->entries.items[index + 1].value.ptr)
    return refuse(m, "fields still stand below it");
  take_line(m, object, index);
  return DOC_MADE;
}

// ---- Comments above a header, and the header line ----

// Takes the header line out of the lines of a header edit, the comment block above it being known. False, with
// out untouched, if they are not that block and then one line: edits as data may say anything.
static bool header_in(const char *lines, spfx_str above, spfx_str *out) {
  spfx_str all = bas_str(lines);
  if (all.len <= above.len || (above.len && memcmp(all.ptr, above.ptr, above.len) != 0)) return false;
  spfx_str rest = {all.ptr + above.len, all.len - above.len};
  const char *end = memchr(rest.ptr, '\n', rest.len);
  if (end && end != rest.ptr + rest.len - 1) return false;
  *out = rest;
  return true;
}

static doc_outcome make_header(maker *m, doc_object *object) {
  const spfx_doc_edit *edit = m->edit;
  bool root = object == &m->tree->root;
  if (m->tree->script) return refuse(m, "a script has no comment block");
  spfx_str now = root ? m->tree->footer : object->above, above;
  spfx_str before = bas_str(edit->before), after = bas_str(edit->after);
  if (!pick(m->mode, now, before, after, &above)) return refuse(m, "its comment has changed since");
  // The header's own comment repeats the object's name, so a difference there is never worth a refusal.
  spfx_str header = root ? (spfx_str){0} : object->header;
  spfx_str old, new;
  if (!root && edit->before_line && edit->after_line && header_in(edit->before_line, before, &old) &&
      header_in(edit->after_line, after, &new))
    pick(m->mode, header, old, new, &header);
  if (bas_str_eq(above, now) && (root || bas_str_eq(header, object->header))) return DOC_HELD;

  m->done.before = bas_arena_strdup(&m->scratch, now);
  m->done.after = bas_arena_strdup(&m->scratch, above);
  const char *lines = m->done.after;
  if (!root) {
    m->done.before_line = bas_arena_printf(&m->scratch, "%s%s", m->done.before, object->header.ptr);
    lines = m->done.after_line =
        bas_arena_printf(&m->scratch, "%s%.*s", m->done.after, (int)header.len, header.ptr);
  }
  return doc_object_set_header(m->context, m->tree, object, bas_str(lines), m->why) ? DOC_MADE : DOC_REFUSED;
}

// ---- The four edits ----

// Keys that say what a file or an object is follow their own rules.
static const char *check_reserved(const maker *m, const doc_object *object, const char *now) {
  const spfx_doc_edit *edit = m->edit;
  const doc_tree *tree = m->tree;
  if (tree->script)
    return strcmp(edit->key, DOC_SCRIPT_KEY) == 0 && edit->after ? NULL : "a script has only text";
  // The line of a child must go on naming its parent, or the file would read back as another tree. Only a
  // move, which changes both, gets past this.
  if (object != &tree->root && strcmp(edit->key, "parent") == 0 && object->parent != &tree->root) {
    doc_entry line = {.value = bas_str(edit->after)};
    return edit->after && named_by(tree, &line) == object->parent ? NULL : "only a move can change a parent";
  }
  // Undo and diffs put lines back as they were, in whatever order that takes.
  if (m->mode == DOC_EXACT) return NULL;
  if (object == &tree->root) {
    if (strcmp(edit->key, "spfx") == 0 && !doc_same_value(NULL, now, edit->after))
      return "a file's type can't be changed";
    if (strcmp(edit->key, "id") == 0 && edit->after) {
      doc_text text = {tree->allocator};
      bool same = doc_value_string(bas_str(edit->after), &text) && text.len &&
                  spfx_id_parse(text.ptr).value == tree->id.value;
      doc_text_free(&text);
      if (!same) return "a file's ID can't be changed";
    }
    return NULL;
  }
  // At the top the line may be respelled or, where it leads nowhere, go. Anything else would be a move.
  if (strcmp(edit->key, "parent") != 0 || !edit->after) return NULL;
  doc_text text = {tree->allocator};
  bool found = doc_value_string(bas_str(edit->after), &text) && text.len &&
               doc_find(tree, spfx_id_parse(text.ptr)) != NULL && spfx_id_parse(text.ptr).value;
  doc_text_free(&text);
  return found ? "only a move can change a parent" : NULL;
}

bool doc_is_marker_pair(const char *a, const char *a_value, const char *b, const char *b_value) {
  size_t length = strlen(a);
  bool a_holds = is_empty_table(a_value) && strncmp(a, b, length) == 0 && b[length] == '.' &&
                 doc_component_length(b, b_value) == length;
  length = strlen(b);
  return a_holds || (is_empty_table(b_value) && strncmp(b, a, length) == 0 && a[length] == '.' &&
                     doc_component_length(a, a_value) == length);
}

static bool is_normal_key(const doc_tree *tree, const char *key) {
  doc_text normal = {tree->allocator};
  bool same = doc_key_normalize(bas_str(key), &normal) && strcmp(normal.ptr, key) == 0;
  doc_text_free(&normal);
  return same;
}

// Below a group only what follows the group's name is spelled, so the limit on parts is for that.
static bool is_key(const doc_tree *tree, const doc_object *object, const char *key) {
  if (is_normal_key(tree, key)) return true;
  spfx_str home = doc_group_home(object, bas_str(key));
  return home.len && is_normal_key(tree, key + home.len + 1);
}

static doc_outcome make_set(maker *m) {
  const spfx_doc_edit *edit = m->edit;
  doc_object *object = doc_find(m->tree, edit->at.object);
  if (!object) return refuse(m, "the object is gone");
  if (!edit->key) return refuse(m, "the edit names no field");
  if (!*edit->key) return make_header(m, object);
  if (*edit->key == '[' && object != &m->tree->root)
    return refuse(m, "only the document itself can have groups");
  int index = doc_entry_find(object, edit->key);
  const char *now = index < 0 ? NULL : doc_entry_text(&object->entries.items[index]);
  const char *reserved = check_reserved(m, object, now);
  if (reserved) return refuse(m, reserved);

  spfx_doc_field_rule rule_value;
  const spfx_doc_field_rule *rule =
      doc_rule(m->context->schema, m->tree->type, object->kind.ptr, edit->key, &rule_value) ? &rule_value
                                                                                            : NULL;
  // Comparing what two values mean takes reading both, so equal text is settled first.
  bool expected = now && edit->before && strcmp(now, edit->before) == 0;
  bool holds = !expected && doc_same_value(rule, now, edit->after);
  if (!expected && !holds && !doc_same_value(rule, now, edit->before))
    return refuse(m, "it has changed since");
  size_t component = doc_component_length(edit->key, edit->after ? edit->after : edit->before);
  m->done.had_component = doc_component_present(object, edit->key, component);
  if (!holds && edit->had_component && component && !m->done.had_component)
    return refuse(m, "its component is gone");

  if (index < 0 && edit->after) {
    if (*edit->key != '[' && !is_key(m->tree, object, edit->key)) return refuse(m, "its name is not a key");
    for (int clash = m->mode == DOC_EXACT ? -1 : doc_key_conflict(object, edit->key, 0); clash >= 0;
         clash = doc_key_conflict(object, edit->key, clash + 1)) {
      const doc_entry *other = &object->entries.items[clash];
      if (!doc_is_marker_pair(edit->key, edit->after, other->key.ptr, doc_entry_text(other)))
        return refuse(m, "another field stands in its way");
    }
  }
  doc_outcome outcome = change_line(m, object, edit->key, edit->after, rule);
  m->done.has_component = doc_component_present(object, edit->key, component);
  if (outcome != DOC_MADE) return outcome;
  if (object == &m->tree->root && strcmp(edit->key, "id") == 0) m->tree->id_written = edit->after != NULL;
  if (object != &m->tree->root && strcmp(edit->key, "parent") == 0)
    object->misplaced = object->parent == &m->tree->root && edit->after;
  return outcome;
}

static spfx_doc_place place_of(const doc_object *object) {
  return (spfx_doc_place){object->parent->id, object->previous ? object->previous->id : SPFX_DOC_FIRST};
}

// The sibling an object goes behind, NULL for the first place. An anchor that is gone means the last place.
static doc_object *anchor(const doc_tree *tree, const doc_object *parent, spfx_id after,
                          const doc_object *self) {
  if (after.value == SPFX_DOC_FIRST.value) return NULL;
  doc_object *sibling = after.value ? doc_find(tree, after) : NULL;
  if (sibling && sibling->parent == parent) return sibling == self ? self->previous : sibling;
  return parent->last_child && parent->last_child == self ? self->previous : parent->last_child;
}

static const char *object_text(maker *m, const doc_object *object) {
  doc_text text = {m->tree->allocator};
  doc_object_write(object, &text);
  const char *copy = bas_arena_strdup(&m->scratch, (spfx_str){text.ptr, text.len});
  doc_text_free(&text);
  return copy;
}

// The value a parent line must have. NULL for none.
static const char *parent_value(maker *m, const doc_object *parent) {
  if (parent == &m->tree->root) return NULL;
  char id[SPFX_ID_TEXT_SIZE];
  spfx_id_format(parent->id, id);
  return bas_arena_printf(&m->scratch, "\"%s\"", id);
}

static bool is_object_id(spfx_id id) {
  char text[SPFX_ID_TEXT_SIZE];
  if (!id.value || id.value == SPFX_DOC_FIRST.value) return false;
  spfx_id_format(id, text);
  return spfx_id_parse(text).value == id.value;
}

static doc_outcome make_insert(maker *m) {
  const spfx_doc_edit *edit = m->edit;
  if (m->tree->script) return refuse(m, "a script holds no objects");
  if (!is_object_id(edit->at.object) || !edit->block) return refuse(m, "the edit names no object");
  doc_object *object = doc_object_parse(m->context, m->tree, bas_str(edit->block), m->why);
  if (!object) return DOC_REFUSED;
  doc_object *parent = doc_find(m->tree, edit->to.parent);
  const doc_object *present = doc_find(m->tree, edit->at.object);
  const char *problem = NULL;
  if (object->id.value != edit->at.object.value) {
    problem = "its lines name another object";
  } else if (present) {
    bool same = present->parent == parent && same_object(m->context, m->tree, present, object);
    doc_object_free(m->tree, object);
    return same ? DOC_HELD : refuse(m, "its ID is already in use");
  } else if (!parent) {
    problem = "its parent is gone";
  }
  if (problem) {
    doc_object_free(m->tree, object);
    return refuse(m, problem);
  }
  // The tree and the parent line must agree, or the file would read back differently.
  int line = doc_entry_find(object, "parent");
  const char *wanted = parent_value(m, parent);
  if (wanted && (line < 0 || !names_parent(m->tree, &object->entries.items[line], parent))) {
    if (line >= 0) {
      doc_entry_set_value(m->tree, object, line, bas_str(wanted));
    } else {
      int index = doc_entry_place(m->context, m->tree, object, "parent");
      doc_entry_insert(m->tree, object, index,
                       doc_entry_new(m->tree, object, index, "parent", bas_str(wanted)));
    }
  } else if (!wanted && line >= 0 && m->mode != DOC_EXACT) {
    doc_text text = {m->tree->allocator};
    if (doc_value_string(object->entries.items[line].value, &text) && text.len &&
        spfx_id_parse(text.ptr).value && doc_find(m->tree, spfx_id_parse(text.ptr))) {
      doc_entry entry = doc_entry_take(object, line);
      doc_entry_free(m->tree, &entry);
      line = -1;
    }
    doc_text_free(&text);
  }
  object->misplaced = !wanted && line >= 0;
  doc_attach(m->tree, object, parent, anchor(m->tree, parent, edit->to.after, NULL));
  m->done.block = object_text(m, object);
  m->done.to = place_of(object);
  return DOC_MADE;
}

static doc_outcome make_remove(maker *m) {
  const spfx_doc_edit *edit = m->edit;
  if (!edit->at.object.value) return refuse(m, "a document can't be removed from itself");
  doc_object *object = doc_find(m->tree, edit->at.object);
  if (!object) return DOC_HELD;
  if (object->first_child) return refuse(m, "something was added below it");
  m->done.block = object_text(m, object);
  if (!edit->block || strcmp(edit->block, m->done.block) != 0) {
    doc_object *expected =
        edit->block ? doc_object_parse(m->context, m->tree, bas_str(edit->block), m->why) : NULL;
    bool same = expected && same_object(m->context, m->tree, object, expected);
    doc_object_free(m->tree, expected);
    if (!same) return refuse(m, "it has changed since");
  }
  m->done.from = place_of(object);
  doc_detach(m->tree, object);
  doc_object_free(m->tree, object);
  return DOC_MADE;
}

static doc_outcome make_move(maker *m) {
  const spfx_doc_edit *edit = m->edit;
  if (!edit->at.object.value) return refuse(m, "a document can't be moved within itself");
  doc_object *object = doc_find(m->tree, edit->at.object), *parent = doc_find(m->tree, edit->to.parent);
  if (!object) return refuse(m, "the object is gone");
  bool other_parent = edit->from.parent.value != edit->to.parent.value;
  if (parent && object->parent == parent && other_parent) return DOC_HELD;
  if (object->parent->id.value != edit->from.parent.value) return refuse(m, "it was moved elsewhere");
  if (!parent) return refuse(m, "its new parent is gone");
  for (const doc_object *above = parent; above; above = above->parent)
    if (above == object) return refuse(m, "it would end up below itself");
  doc_object *after = anchor(m->tree, parent, edit->to.after, object);
  if (!other_parent && after == object->previous) return DOC_HELD;

  m->done.from = place_of(object);
  if (other_parent) {
    const char *value = parent_value(m, parent);
    int line = doc_entry_find(object, "parent");
    if (!value && edit->after_line) {
      // Back to a line that leads nowhere, which is what kept it at the top.
      doc_entry entry;
      if (read_line(m, object, line < 0 ? 0 : line, "parent", edit->after_line, NULL, &entry)) {
        value = keep(m, doc_entry_text(&entry));
        doc_entry_free(m->tree, &entry);
      }
    } else if (value && line >= 0 && names_parent(m->tree, &object->entries.items[line], parent)) {
      value = keep(m, doc_entry_text(&object->entries.items[line]));
    } else if (value && edit->after_line) {
      doc_entry entry;
      if (read_line(m, object, line < 0 ? 0 : line, "parent", edit->after_line, NULL, &entry)) {
        if (names_parent(m->tree, &entry, parent)) value = keep(m, doc_entry_text(&entry));
        doc_entry_free(m->tree, &entry);
      }
    }
    // The line is changed like any other, with the text that is there now as what the edit expects.
    spfx_doc_edit set = *edit;
    set.before = line < 0 ? NULL : keep(m, doc_entry_text(&object->entries.items[line]));
    m->edit = &set;
    doc_outcome outcome = change_line(m, object, "parent", value, NULL);
    m->edit = edit;
    if (outcome == DOC_REFUSED) return outcome;
    if (outcome == DOC_HELD) {
      // The line that stays is part of the move both ways, or the move back would take it away.
      int kept = doc_entry_find(object, "parent");
      m->done.before_line = m->done.after_line = m->done.from_key = m->done.to_key = NULL;
      if (kept >= 0) {
        size_t at;
        m->done.before_line = m->done.after_line = line_text(m, &object->entries.items[kept], &at);
        m->done.from_key = m->done.to_key = keep(m, key_before(object, kept));
      }
    }
    m->done.before = m->done.after = NULL;
    object->misplaced = parent == &m->tree->root && value;
  }
  doc_move(object, parent, after);
  m->done.to = place_of(object);
  return DOC_MADE;
}

doc_outcome doc_edit_make(const doc_context *context, doc_tree *tree, const spfx_doc_edit *edit,
                          doc_mode mode, doc_change *done, char why[DOC_WHY_SIZE]) {
  maker m = {.context = context, .tree = tree, .mode = mode, .why = why};
  why[0] = 0;
  bas_arena_init(&m.scratch, tree->allocator, 1024);
  // The key may belong to the very line that goes.
  spfx_doc_edit own = *edit;
  if (own.key) own.key = keep(&m, own.key);
  m.edit = &own;
  m.done = (spfx_doc_edit){.kind = own.kind, .at = {tree->id, own.at.object}, .key = own.key};
  doc_outcome outcome = DOC_REFUSED;
  switch (edit->kind) {
  case SPFX_DOC_EDIT_SET: outcome = make_set(&m); break;
  case SPFX_DOC_EDIT_INSERT: outcome = make_insert(&m); break;
  case SPFX_DOC_EDIT_REMOVE: outcome = make_remove(&m); break;
  case SPFX_DOC_EDIT_MOVE: outcome = make_move(&m); break;
  case SPFX_DOC_EDIT_NONE: refuse(&m, "the edit does nothing"); break;
  }
  if (outcome == DOC_MADE) {
    *done = doc_change_copy(tree->allocator, &m.done);
    done->before_at = m.before_at, done->after_at = m.after_at;
  }
  bas_arena_free(&m.scratch);
  return outcome;
}

static bool has_comment(spfx_str text) {
  return text.len && memchr(text.ptr, '#', text.len);
}

bool doc_edit_carry(const doc_object *object, int marker, size_t length, spfx_at at, bas_arena *scratch,
                    spfx_doc_edit *out) {
  const doc_entry *empty = &object->entries.items[marker];
  if (!has_comment(empty->above) && !has_comment(empty->tail)) return false;
  int first = 0;
  while (first < object->entries.count &&
         (first == marker || !in_component(&object->entries.items[first], empty->key.ptr, length)))
    first++;
  if (first == object->entries.count) return false;
  const doc_entry *field = &object->entries.items[first];
  // A field with a comment of its own keeps it, and the marker's goes on the line above.
  bool both = has_comment(field->tail) && has_comment(empty->tail);
  spfx_str comment = empty->tail, tail = has_comment(field->tail) ? field->tail : empty->tail;
  while (both && comment.len && (*comment.ptr == ' ' || *comment.ptr == '\t')) comment.ptr++, comment.len--;
  if (!has_comment(tail)) tail = field->tail;
  *out = (spfx_doc_edit){.kind = SPFX_DOC_EDIT_SET, .at = at, .had_component = true, .has_component = true};
  out->key = bas_arena_strdup(scratch, field->key);
  out->before = out->after = bas_arena_strdup(scratch, field->value);
  out->before_line = bas_arena_printf(scratch, "%s%s%s%s", field->above.ptr, field->lead.ptr,
                                      field->value.ptr, field->tail.ptr);
  out->after_line = bas_arena_printf(scratch, "%s%.*s%s%s%s%.*s", empty->above.ptr,
                                     both ? (int)comment.len : 0, comment.ptr, field->above.ptr,
                                     field->lead.ptr, field->value.ptr, (int)tail.len, tail.ptr);
  return true;
}

int doc_edit_settle(bas_map *seen, const doc_tree *tree, const spfx_doc_edit *made, spfx_doc_edit out[2],
                    bas_arena *scratch) {
  if (made->kind != SPFX_DOC_EDIT_SET || !made->key || tree->script) return 0;
  size_t length = doc_component_length(made->key, made->after ? made->after : made->before);
  const doc_object *object = doc_find(tree, made->at.object);
  if (!length || !object) return 0;
  uint64_t component = bas_hash(made->key, length, bas_hash_u64(tree->id.value) ^ object->id.value) | 1;
  if (bas_map_get(seen, component, NULL)) return 0;
  bas_map_set(seen, component, 1);
  int marker = doc_component_marker(object, made->key, length), fields = 0, count = 0;
  for (int i = 0; i < object->entries.count; i++)
    fields += i != marker && in_component(&object->entries.items[i], made->key, length);
  spfx_doc_edit edit = {.kind = SPFX_DOC_EDIT_SET, .at = made->at};
  if (marker >= 0 && fields) {
    count += doc_edit_carry(object, marker, length, made->at, scratch, &out[0]);
    edit.before = bas_arena_strdup(scratch, bas_str(doc_entry_text(&object->entries.items[marker])));
  } else if (marker < 0 && !fields && !made->after && made->has_component &&
             !doc_group_holds(object, made->key, length)) {
    edit.after = "{}";
  } else {
    return 0;
  }
  edit.key = bas_arena_strdup(scratch, (spfx_str){made->key, length});
  out[count++] = edit;
  return count;
}

// An object read as top level for want of the one it names belongs below it as soon as that is there.
bool doc_edit_adopt(const doc_tree *tree, bas_arena *scratch, spfx_doc_edit *out) {
  if (tree->script) return false;
  for (const doc_object *o = tree->root.first_child; o; o = o->next) {
    int line = o->misplaced ? doc_entry_find(o, "parent") : -1;
    const doc_object *parent = line < 0 ? NULL : named_by(tree, &o->entries.items[line]);
    if (!parent) continue;
    const doc_object *above = parent;
    while (above && above != o) above = above->parent;
    if (above) continue; // It would end up below itself.
    doc_text text = {tree->allocator};
    doc_entry_write(&o->entries.items[line], &text);
    *out = (spfx_doc_edit){.kind = SPFX_DOC_EDIT_MOVE, .at = {tree->id, o->id}, .to = {parent->id, {0}}};
    out->from = place_of(o);
    out->before_line = out->after_line = bas_arena_strdup(scratch, (spfx_str){text.ptr, text.len});
    out->from_key = out->to_key = bas_arena_strdup(scratch, bas_str(key_before(o, line)));
    doc_text_free(&text);
    return true;
  }
  return false;
}
