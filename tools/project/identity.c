// What a file is and what it is called: its kind, its ID, and how an ID gets into it.
#include "document/model.h"
#include "project/project.h"

#include <stdio.h>

static bool ends_with(const char *text, const char *end) {
  size_t len = strlen(text), end_len = strlen(end);
  return len >= end_len && !strcmp(text + len - end_len, end);
}

static char lower(char c) {
  return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c;
}

bool prj_ignored(const char *path) {
  for (const char *part = path; part; part = strchr(part, '/')) {
    if (*part == '/') part++;
    if (*part == '.') return true;
  }
  return !strcmp(path, "export") || !strncmp(path, "export/", 7) || ends_with(path, TLS_TEMP_SUFFIX);
}

bool prj_is_sidecar(const char *path) {
  size_t len = strlen(path), suffix = sizeof(PRJ_SIDECAR_SUFFIX) - 1;
  return ends_with(path, PRJ_SIDECAR_SUFFIX) && len > suffix && path[len - suffix - 1] != '/';
}

static const char *ending_of(const char *path) {
  const char *slash = strrchr(path, '/'), *dot = strrchr(path, '.');
  return dot && (!slash || dot > slash) ? dot + 1 : "";
}

prj_home prj_home_of(const char *path) {
  const char *ending = ending_of(path);
  if (!strcmp(ending, "toml")) return PRJ_HOME_DOCUMENT;
  return !strcmp(ending, "luau") || !strcmp(ending, "slang") ? PRJ_HOME_SCRIPT : PRJ_HOME_SIDECAR;
}

const char *prj_type_of(const char *path) {
  static const struct {
    const char *ending, *type;
  } known[] = {{"luau", "script"}, {"slang", "shader"}, {"png", "image"}, {"jpg", "image"}, {"jpeg", "image"},
               {"glb", "model"},   {"gltf", "model"},   {"wav", "sound"}, {"ogg", "sound"}, {"mp3", "sound"},
               {"flac", "sound"},  {"ttf", "font"},     {"otf", "font"},  {"c", "source"},  {"h", "source"}};
  char ending[8] = "";
  const char *from = ending_of(path);
  if (strlen(from) >= sizeof(ending)) return "file";
  for (int i = 0; from[i]; i++) ending[i] = lower(from[i]);
  for (int i = 0; i < BAS_COUNT(known); i++)
    if (!strcmp(ending, known[i].ending)) return known[i].type;
  return "file";
}

const char *prj_keep_type(spfx_project *project, const char *type) {
  for (int i = 0; i < project->types.count; i++)
    if (!strcmp(project->types.items[i], type)) return project->types.items[i];
  const char *copy = bas_arena_strdup(&project->names, bas_str(type));
  BAS_PUSH(project->allocator, &project->types, copy);
  return copy;
}

spfx_id prj_derived_id(const spfx_project *project, const char *path) {
  return spfx_id_derive_name(project->id, path);
}

// ---- Reading ----

// Where the first line that starts with a bracket begins. The keys of a file itself all stand above it.
static size_t head_size(const char *text, size_t size) {
  for (size_t at = 0; at < size;) {
    if (text[at] == '[') return at;
    const char *newline = memchr(text + at, '\n', size - at);
    if (!newline) break;
    at = (size_t)(newline - text) + 1;
  }
  return size;
}

// What stands behind "key =" in the first line of the head that has it, without the opening quote. Empty if
// none has. This finds what a reader that stops at the first mistake can't.
static spfx_str raw_value(const char *text, size_t size, const char *key) {
  size_t end = head_size(text, size), key_len = strlen(key);
  for (size_t at = end >= 3 && !memcmp(text, "\xef\xbb\xbf", 3) ? 3 : 0; at < end;) {
    const char *newline = memchr(text + at, '\n', end - at);
    size_t stop = newline ? (size_t)(newline - text) : end;
    while (at < stop && (text[at] == ' ' || text[at] == '\t')) at++;
    if (stop - at > key_len && !memcmp(text + at, key, key_len)) {
      at += key_len;
      while (at < stop && (text[at] == ' ' || text[at] == '\t')) at++;
      if (at < stop && text[at] == '=') {
        at++;
        while (at < stop && (text[at] == ' ' || text[at] == '\t')) at++;
        if (at < stop && (text[at] == '"' || text[at] == '\'')) at++;
        return (spfx_str){text + at, stop - at};
      }
    }
    at = stop + 1;
  }
  return (spfx_str){0};
}

static bool in_word(char c) {
  return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
}

static spfx_id raw_id(const char *text, size_t size) {
  char id[SPFX_ID_TEXT_SIZE] = "";
  spfx_str value = raw_value(text, size, "id");
  if (value.len < sizeof(id) - 1 || (value.len >= sizeof(id) && in_word(value.ptr[sizeof(id) - 1])))
    return (spfx_id){0};
  memcpy(id, value.ptr, sizeof(id) - 1);
  return spfx_id_parse(id);
}

static const char *known_type(spfx_project *project, spfx_str word) {
  char type[16];
  if (!word.len || word.len >= sizeof(type)) return NULL;
  memcpy(type, word.ptr, word.len);
  type[word.len] = 0;
  return doc_type_known(type) ? prj_keep_type(project, type) : NULL;
}

// Whether a name promises one of our files, like red.material.toml.
static bool type_in_name(spfx_project *project, const char *path) {
  size_t end = strlen(path) - strlen(ending_of(path)), at;
  if (!end) return false;
  for (at = --end; at && path[at - 1] != '.' && path[at - 1] != '/'; at--) continue;
  return at && path[at - 1] == '.' && known_type(project, (spfx_str){path + at, end - at});
}

static bool hex_digit(char c, uint8_t *out) {
  if (c >= '0' && c <= '9')
    *out = (uint8_t)(c - '0');
  else if (c >= 'a' && c <= 'f')
    *out = (uint8_t)(c - 'a' + 10);
  else
    return false;
  return true;
}

// The size and hash a save wrote into a sidecar. Both or nothing.
static prj_content noted_content(const doc_tree *tree) {
  prj_content out = {0};
  int size = doc_entry_find(&tree->root, "size"), hash = doc_entry_find(&tree->root, "hash");
  if (size < 0 || hash < 0) return out;
  spfx_str digits = tree->root.entries.items[size].value, text = tree->root.entries.items[hash].value;
  if (!digits.len || digits.len > 18 || text.len != 2 * PRJ_CONTENT_HASH + 2) return out;
  for (size_t i = 0; i < digits.len; i++) {
    if (digits.ptr[i] < '0' || digits.ptr[i] > '9') return (prj_content){0};
    out.size = out.size * 10 + (uint64_t)(digits.ptr[i] - '0');
  }
  for (int i = 0; i < PRJ_CONTENT_HASH; i++) {
    uint8_t high, low;
    if (!hex_digit(text.ptr[1 + i * 2], &high) || !hex_digit(text.ptr[2 + i * 2], &low))
      return (prj_content){0};
    out.hash[i] = (uint8_t)(high << 4 | low);
  }
  out.known = true;
  return out;
}

static prj_identity identify_toml(spfx_project *project, const char *path, const void *text, size_t size) {
  const spfx_id none = {1}; // Any ID: whether it was written is asked, not compared.
  doc_context context = {.allocator = project->allocator, .diag = project->diag, .quiet = true};
  prj_identity found = {0};
  bool ours = false;
  doc_tree *tree = doc_parse(&context, path, none, text, size);
  if (tree) {
    if (tree->type && tree->type[0]) found.type = prj_keep_type(project, tree->type);
    if (tree->id_written) found.id = tree->id;
    if (prj_is_sidecar(path)) found.content = noted_content(tree);
    found.damaged = tree->state != SPFX_DOC_OK;
    doc_tree_free(tree);
  } else {
    spfx_str value = raw_value(text, size, "spfx");
    size_t len = 0;
    while (len < value.len && in_word(value.ptr[len])) len++;
    found.type = known_type(project, (spfx_str){value.ptr, len});
    found.damaged = value.ptr || prj_is_sidecar(path);
    // Without that line it isn't ours, but a name like level.scene.toml and an ID are enough to know which
    // asset someone means by it.
    ours = type_in_name(project, path);
  }
  if ((found.damaged || ours) && !found.id.value) found.id = raw_id(text, size);
  return found;
}

static prj_identity identify_script(spfx_project *project, const char *path, const void *text, size_t size) {
  prj_identity found = {.type = prj_type_of(path),
                        .id = doc_id_in_script((spfx_str){size ? text : "", size})};
  doc_context context = {.allocator = project->allocator, .diag = project->diag, .quiet = true};
  doc_tree *tree = doc_parse(&context, path, (spfx_id){1}, text, size);
  found.damaged = !tree || tree->state != SPFX_DOC_OK;
  doc_tree_free(tree);
  return found;
}

prj_identity prj_identify(spfx_project *project, const char *path, const void *text, size_t size) {
  if (!size) text = "";
  if (prj_home_of(path) == PRJ_HOME_SCRIPT) return identify_script(project, path, text, size);
  // Most of a large scene says nothing about what it is.
  size_t head = prj_is_sidecar(path) ? size : head_size(text, size);
  prj_identity found = identify_toml(project, path, text, head);
  // A value with several lines may have been cut in two.
  bool sure = found.id.value && !found.damaged;
  return sure || head == size ? found : identify_toml(project, path, text, size);
}

// ---- Writing ----

static void take_text(spfx_allocator a, const doc_text *text, tls_os_data *out) {
  out->bytes = bas_alloc(a, text->len + 1);
  if (text->len) memcpy(out->bytes, text->ptr, text->len);
  out->bytes[text->len] = 0;
  out->size = text->len;
}

static void set_field(const doc_tree *tree, doc_object *head, const char *after, const char *key,
                      const char *value) {
  int index = doc_entry_find(head, key);
  if (index >= 0) {
    doc_entry_set_value(tree, head, index, bas_str(value));
    return;
  }
  index = doc_entry_find(head, after) + 1;
  doc_entry_insert(tree, head, index, doc_entry_new(tree, head, index, key, bas_str(value)));
}

static bool write_toml_identity(spfx_project *project, const prj_file *file, const void *text, size_t size,
                                const prj_source_facts *source, tls_os_data *out) {
  char path[TLS_PATH_BUFFER], id[SPFX_ID_TEXT_SIZE], value[64];
  doc_context context = {.allocator = project->allocator, .diag = project->diag, .quiet = true};
  doc_tree *tree = doc_parse(&context, prj_text_path(file, path), file->id, text, size);
  if (!tree) return false;
  bool ok = tree->state == SPFX_DOC_OK;
  if (ok) {
    if (!tree->id_written || tree->id.value != file->id.value) {
      spfx_id_format(file->id, id);
      snprintf(value, sizeof(value), "\"%s\"", id);
      set_field(tree, &tree->root, "spfx", "id", value);
    }
    if (source) {
      snprintf(value, sizeof(value), "%llu", (unsigned long long)source->size);
      set_field(tree, &tree->root, "id", "size", value);
      value[0] = '"';
      for (int i = 0; i < 16; i++) snprintf(value + 1 + i * 2, 3, "%02x", source->hash.bytes[i]);
      value[33] = '"', value[34] = 0;
      set_field(tree, &tree->root, "size", "hash", value);
    }
    doc_text written = {.allocator = project->allocator};
    doc_tree_write(tree, &written);
    take_text(project->allocator, &written, out);
    doc_text_free(&written);
  }
  doc_tree_free(tree);
  return ok;
}

bool prj_write_identity(spfx_project *project, const prj_file *file, const void *text, size_t size,
                        const prj_source_facts *source, tls_os_data *out) {
  *out = (tls_os_data){0};
  if (file->home != PRJ_HOME_SCRIPT) return write_toml_identity(project, file, text, size, source, out);
  spfx_str old = {size ? text : "", size};
  doc_text written = {.allocator = project->allocator};
  spfx_id there = doc_id_in_script(old);
  char id[SPFX_ID_TEXT_SIZE];
  spfx_id_format(file->id, id);
  if (there.value && there.value != file->id.value) {
    char other[SPFX_ID_TEXT_SIZE];
    spfx_id_format(there, other);
    size_t at = 0, len = strlen(other);
    // The first place that reads like it: the ID was read from the first comment that has one.
    while (at + len < old.len && memcmp(old.ptr + at, other, len) != 0) at++;
    doc_text_add(&written, (spfx_str){old.ptr, at});
    doc_text_add(&written, bas_str(id));
    old.ptr += at + len, old.len -= at + len;
  } else if (!there.value) {
    char line[64];
    size_t bom = size >= 3 && !memcmp(old.ptr, "\xef\xbb\xbf", 3) ? 3 : 0;
    const char *newline = size ? memchr(old.ptr, '\n', size) : NULL;
    bool crlf = newline && newline > old.ptr && newline[-1] == '\r';
    snprintf(line, sizeof(line), "%s spfx:id %s%s", ends_with(file->path, ".slang") ? "//" : "--", id,
             crlf ? "\r\n" : "\n");
    doc_text_add(&written, (spfx_str){old.ptr, bom});
    doc_text_add(&written, bas_str(line));
    old.ptr += bom, old.len -= bom;
  }
  doc_text_add(&written, old);
  take_text(project->allocator, &written, out);
  doc_text_free(&written);
  return true;
}

// ---- References ----

// Length of the string starting at text, quotes included; 0 for one that never ends.
static size_t string_length(const char *text, size_t size, bool *block) {
  char quote = text[0];
  *block = size >= 3 && text[1] == quote && text[2] == quote;
  size_t mark = *block ? 3 : 1;
  for (size_t i = mark; i < size; i++) {
    if (quote == '"' && text[i] == '\\') {
      i++;
    } else if (text[i] == quote &&
               (!*block || (size - i >= 3 && text[i + 1] == quote && text[i + 2] == quote))) {
      return i + mark;
    } else if (!*block && text[i] == '\n') {
      return 0;
    }
  }
  return 0;
}

static void visit(const char *text, size_t size,
                  void (*fn)(void *user, const spfx_ref *ref, const char *hint), void *user) {
  // Longer than any reference with a path as its hint.
  char copy[TLS_PATH_MAX + 512];
  if (!size || size >= sizeof(copy) || (text[0] != '@' && text[0] != '#')) return;
  memcpy(copy, text, size);
  copy[size] = 0;
  spfx_ref ref;
  if (!spfx_ref_parse(copy, &ref)) return;
  const char *space = strchr(copy, ' ');
  fn(user, &ref, space ? space + 1 : "");
}

void prj_each_reference(const char *text, size_t size,
                        void (*fn)(void *user, const spfx_ref *ref, const char *hint), void *user) {
  for (size_t at = 0; at < size;) {
    char c = text[at];
    if (c == '#') {
      const char *newline = memchr(text + at, '\n', size - at);
      if (!newline) return;
      at = (size_t)(newline - text) + 1;
    } else if (c == '"' || c == '\'') {
      bool block;
      size_t length = string_length(text + at, size - at, &block);
      if (!length) {
        at++;
        continue;
      }
      if (!block) visit(text + at + 1, length - 2, fn, user);
      at += length;
    } else {
      at++;
    }
  }
}
