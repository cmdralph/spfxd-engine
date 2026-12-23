#include "document/store.h"

static const doc_object *object_at(const spfx_store *store, spfx_at at) {
  const doc_file *file = doc_file_find(store, at.doc);
  return file ? doc_find(file->tree, at.object) : NULL;
}

static const doc_entry *entry_at(const spfx_store *store, spfx_at at, const char *key) {
  const doc_object *object = object_at(store, at);
  if (!object || !key) return NULL;
  int index = doc_entry_find(object, key);
  if (index < 0) { // Entries go by their current name, whatever the file and the caller call them.
    spfx_doc_field_rule rule;
    const doc_tree *tree = doc_file_find(store, at.doc)->tree;
    if (doc_rule(store->context.schema, tree->type, object->kind.ptr, key, &rule) && rule.current_key)
      index = doc_entry_find(object, rule.current_key);
  }
  return index < 0 || !object->entries.items[index].value.ptr ? NULL : &object->entries.items[index];
}

const char *spfx_doc_get(const spfx_store *store, spfx_at at, const char *key) {
  const doc_entry *entry = entry_at(store, at, key);
  return entry ? entry->value.ptr : NULL;
}

// The entry, if its value may be used: a value of the wrong type or range counts as unset.
static const doc_entry *valid_at(const spfx_store *store, spfx_at at, const char *key) {
  const doc_entry *entry = entry_at(store, at, key);
  return entry && !entry->invalid ? entry : NULL;
}

bool spfx_doc_get_bool(const spfx_store *store, spfx_at at, const char *key, bool *out) {
  const doc_entry *entry = valid_at(store, at, key);
  return entry && doc_value_bool(entry->value, out);
}

bool spfx_doc_get_int(const spfx_store *store, spfx_at at, const char *key, int64_t *out) {
  const doc_entry *entry = valid_at(store, at, key);
  return entry && doc_value_int(entry->value, out);
}

bool spfx_doc_get_float(const spfx_store *store, spfx_at at, const char *key, float *out) {
  const doc_entry *entry = valid_at(store, at, key);
  return entry && doc_value_floats(entry->value, out, 1);
}

bool spfx_doc_get_floats(const spfx_store *store, spfx_at at, const char *key, float *out, size_t count) {
  const doc_entry *entry = valid_at(store, at, key);
  return entry && doc_value_floats(entry->value, out, count);
}

bool spfx_doc_get_string(const spfx_store *store, spfx_at at, const char *key, char *out, size_t size) {
  const doc_entry *entry = valid_at(store, at, key);
  doc_text text = {store->allocator};
  bool found = entry && size && doc_value_string(entry->value, &text);
  if (found) {
    size_t length = text.len;
    if (length >= size) {
      length = size - 1;
      while (length && ((unsigned char)text.ptr[length] & 0xC0) == 0x80) length--; // Not inside a letter.
    }
    if (length) memcpy(out, text.ptr, length);
    out[length] = 0;
  }
  doc_text_free(&text);
  return found;
}

bool spfx_doc_get_ref(const spfx_store *store, spfx_at at, const char *key, spfx_ref *out) {
  const doc_entry *entry = valid_at(store, at, key);
  doc_text text = {store->allocator};
  spfx_ref ref;
  bool found = entry && doc_value_string(entry->value, &text) && text.len && spfx_ref_parse(text.ptr, &ref);
  if (found) *out = ref;
  doc_text_free(&text);
  return found;
}

static bool blank(char c) {
  return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

size_t spfx_doc_comment(const spfx_store *store, spfx_at at, char *out, size_t size) {
  if (size) out[0] = 0;
  const doc_object *object = object_at(store, at);
  if (!object) return 0;
  size_t length = 0, wrote = 0;
  const char *c = object->above.ptr, *end = c + object->above.len;
  while (c < end) {
    const char *newline = memchr(c, '\n', (size_t)(end - c)), *line = c, *line_end = newline ? newline : end;
    c = newline ? newline + 1 : end;
    while (line < line_end && blank(*line)) line++;
    while (line_end > line && blank(line_end[-1])) line_end--;
    if (line == line_end) { // What stands above an empty line is about something else.
      length = wrote = 0;
      continue;
    }
    line++; // The "#".
    if (line < line_end && *line == ' ') line++;
    size_t count = (size_t)(line_end - line), more = length ? count + 1 : count;
    if (size && wrote == length && wrote + 1 < size) {
      if (length) out[wrote++] = '\n';
      size_t fits = BAS_MIN(count, size - 1 - wrote);
      while (fits < count && fits && ((unsigned char)line[fits] & 0xC0) == 0x80)
        fits--; // Not inside a letter.
      memcpy(out + wrote, line, fits);
      wrote += fits;
    }
    length += more;
  }
  if (size) out[wrote] = 0;
  return length;
}

const char *spfx_doc_kind(const spfx_store *store, spfx_at at) {
  const doc_object *object = object_at(store, at);
  return object ? object->kind.ptr : NULL;
}

spfx_id spfx_doc_parent(const spfx_store *store, spfx_at at) {
  const doc_object *object = object_at(store, at);
  return object && object->parent ? object->parent->id : (spfx_id){0};
}

size_t spfx_doc_children(const spfx_store *store, spfx_at at, spfx_id *out, size_t capacity) {
  const doc_object *object = object_at(store, at);
  size_t count = 0;
  for (const doc_object *child = object ? object->first_child : NULL; child; child = child->next) {
    if (count < capacity) out[count] = child->id;
    count++;
  }
  return count;
}

size_t spfx_doc_keys(const spfx_store *store, spfx_at at, const char **out, size_t capacity) {
  const doc_object *object = object_at(store, at);
  size_t count = 0;
  for (int i = 0; object && i < object->entries.count; i++) {
    if (!object->entries.items[i].value.ptr) continue; // The line of a group.
    if (count < capacity) out[count] = object->entries.items[i].key.ptr;
    count++;
  }
  return count;
}

bool spfx_doc_has_component(const spfx_store *store, spfx_at at, const char *component) {
  const doc_object *object = object_at(store, at);
  return object && component && doc_component_present(object, component, strlen(component));
}

static bool has_name(const spfx_store *store, const doc_object *object, spfx_str name) {
  int index = doc_entry_find(object, "name");
  doc_text text = {store->allocator};
  bool same = index >= 0 && doc_value_string(object->entries.items[index].value, &text) &&
              bas_str_eq((spfx_str){text.ptr, text.len}, name);
  doc_text_free(&text);
  return same;
}

typedef struct finder {
  const spfx_store *store;
  const doc_object *found;
  int count;
} finder;

// Depth is bounded by the number of names in the path, and that by its length.
#define MAX_PATH_TEXT 4096
static void find_below(finder *f, const doc_object *parent, const char *path) {
  const char *slash = strchr(path, '/');
  spfx_str name = {path, slash ? (size_t)(slash - path) : strlen(path)};
  for (const doc_object *child = parent->first_child; child; child = child->next) {
    if (!has_name(f->store, child, name)) continue;
    if (slash) {
      find_below(f, child, slash + 1);
    } else {
      f->found = child;
      f->count++;
    }
  }
}

spfx_at spfx_doc_find(const spfx_store *store, spfx_id doc, const char *path) {
  const doc_file *file = doc_file_find(store, doc);
  finder f = {.store = store};
  if (file && path && *path == '#') {
    spfx_id id = spfx_id_parse(path + 1);
    f.found = id.value ? doc_find(file->tree, id) : NULL;
    f.count = f.found != NULL;
  } else if (file && path && strlen(path) < MAX_PATH_TEXT) {
    find_below(&f, &file->tree->root, path);
  }
  if (f.count == 1) return (spfx_at){doc, f.found->id};
  if (f.count) {
    doc_store_report(store, SPFX_ERROR, "document.ambiguous", (spfx_at){doc, {0}},
                     "Rename one of them, or use its ID with a # in front.",
                     "%d objects are called \"%s\", so it isn't clear which is meant.", f.count, path);
  } else {
    doc_store_report(store, SPFX_ERROR, "document.not-found", (spfx_at){doc, {0}},
                     "Write the names from the top, such as \"Lights/Torch\".", "There is no object \"%s\".",
                     path ? path : "");
  }
  return (spfx_at){doc, {0}};
}
