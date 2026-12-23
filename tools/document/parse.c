// Reads project files. The scanner cuts the text into lines and objects, and tomlc17 then checks each object
// on its own: whole files would stop at its limit of keys in one table, and one typo would hide every object.
#include "document/read.h"

#include <stdio.h>

// ---- Trees ----

// Copies an object's strings, which point into the file, into the tree's arena in one piece.
static void settle(doc_reader *p, doc_object *object) {
  size_t size = object->above.len + object->header.len + 2;
  for (int i = 0; i < object->entries.count; i++) {
    const doc_entry *e = &object->entries.items[i];
    size += e->above.len + e->lead.len + e->value.len + e->tail.len + 4;
  }
  char *at = bas_arena_alloc(p->arena, size);
  object->above = doc_store_str(&at, object->above);
  object->header = doc_store_str(&at, object->header);
  for (int i = 0; i < object->entries.count; i++) {
    doc_entry *e = &object->entries.items[i];
    e->above = doc_store_str(&at, e->above);
    e->lead = doc_store_str(&at, e->lead);
    if (e->value.ptr) e->value = doc_store_str(&at, e->value);
    e->tail = doc_store_str(&at, e->tail);
  }
}

static bool ends_marker(const char *line, size_t len) {
  return len == 7 || line[7] == ' ' || line[7] == '\r';
}

// Line of the first merge conflict, or 0. All three marks must be there, since one alone may be ordinary
// text.
static int find_conflict(spfx_str text) {
  static const char marks[] = "<=>";
  int found = 0, conflict = 0;
  for (int line = 1; text.len; line++) {
    const char *newline = memchr(text.ptr, '\n', text.len);
    size_t len = newline ? (size_t)(newline - text.ptr) : text.len;
    if (len >= 7 && text.ptr[0] == marks[found] && ends_marker(text.ptr, len)) {
      size_t run = 1;
      while (run < 7 && text.ptr[run] == marks[found]) run++;
      if (run == 7) {
        if (!found) conflict = line;
        if (++found == 3) return conflict;
      }
    }
    len += newline != NULL;
    text.ptr += len, text.len -= len;
  }
  return 0;
}

static void report_conflict(doc_reader *p, int line) {
  p->tree->state = SPFX_DOC_DAMAGED;
  doc_report(p,
             (spfx_diag){.code = "document.merge-conflict",
                         .hint =
                             "Choose one side of each conflict and remove the marks. Until then the file is "
                             "read-only here.",
                         .line = line},
             "This file still holds both sides of a git merge.");
  p->silent = true; // Everything else that is wrong follows from the marks.
}

// Finds the ID in "\"25b9ee0zbgj0\"" or "\"25b9ee0zbgj0/2penecfseczp\"" without parsing it as TOML.
static spfx_id id_in_value(spfx_str value) {
  char id[SPFX_ID_TEXT_SIZE] = "";
  if (value.len < SPFX_ID_TEXT_SIZE + 1 || (value.ptr[0] != '"' && value.ptr[0] != '\'')) return (spfx_id){0};
  char after = value.ptr[SPFX_ID_TEXT_SIZE];
  if (after != value.ptr[0] && after != '/') return (spfx_id){0};
  memcpy(id, value.ptr + 1, SPFX_ID_TEXT_SIZE - 1);
  return spfx_id_parse(id);
}

static void name_objects(doc_reader *p) {
  bas_map uses; // Written ID, or UINT64_MAX for none, to how many IDs were derived from it.
  bas_map_init(&uses, p->allocator);
  for (int i = 0; i < p->unnamed.count; i++) {
    doc_object *object = p->unnamed.items[i];
    spfx_id written = p->written.items[i];
    uint64_t key = written.value ? written.value : UINT64_MAX, count = 0;
    char id[SPFX_ID_TEXT_SIZE], name[64];
    spfx_id_format(written, id);
    bas_map_get(&uses, key, &count);
    do {
      snprintf(name, sizeof(name), "object %s/%llu", id, (unsigned long long)++count);
      object->id = spfx_id_derive_name(p->tree->id, name);
    } while (bas_map_get(&p->tree->index, object->id.value, NULL));
    bas_map_set(&uses, key, count);
    bas_map_set(&p->tree->index, object->id.value, (uintptr_t)object);
    char fresh[SPFX_ID_TEXT_SIZE];
    spfx_id_format(object->id, fresh);
    // Until now it held only what follows the bracket.
    char *header = bas_arena_printf(p->arena, "[%s.%s]%s", object->kind.ptr, fresh, object->header.ptr);
    object->header = bas_str(header);
    p->tree->altered = true;
    spfx_diag diag = {.severity = SPFX_NOTE,
                      .code = written.value ? "document.repeated-id" : "document.missing-id",
                      .hint = "It is written the next time the file is saved.",
                      .object = object->id,
                      .line = object->line};
    if (written.value)
      doc_report(p, diag, "The ID %s is used twice, so this object got a new one: %s.", id, fresh);
    else
      doc_report(p, diag, "This object has no ID, so it got one: %s.", fresh);
  }
  bas_map_free(&uses);
}

static void misplace(doc_reader *p, doc_object *object, const char *code, const char *message) {
  int entry = doc_entry_find(object, "parent");
  object->parent = &p->tree->root;
  object->misplaced = true;
  if (p->tree->state == SPFX_DOC_DAMAGED) return; // What it belongs to may just be unreadable.
  doc_report(p,
             (spfx_diag){.severity = SPFX_WARNING,
                         .code = code,
                         .hint = "It is shown at the top level. Move it where it belongs.",
                         .object = object->id,
                         .line = entry < 0 ? object->line : object->entries.items[entry].line},
             "%s", message);
}

static void link_objects(doc_reader *p) {
  doc_tree *tree = p->tree;
  for (int i = 0; i < p->objects.count; i++) {
    doc_object *object = p->objects.items[i];
    int entry = doc_entry_find(object, "parent");
    object->parent = &tree->root;
    if (entry < 0) continue;
    spfx_id id = id_in_value(object->entries.items[entry].value);
    doc_object *parent = id.value ? doc_find(tree, id) : NULL;
    if (parent)
      object->parent = parent;
    else
      misplace(p, object, "document.missing-parent", "The object this one belongs to is not in the file.");
  }
  // Walks up from every object. Until the links are made, previous says from where an object was first met,
  // so each is visited once however deep the tree is.
  for (int i = 0; i < p->objects.count; i++) {
    doc_object *start = p->objects.items[i], *at = start;
    while (at != &tree->root && !at->previous) {
      at->previous = start;
      at = at->parent;
    }
    if (at == &tree->root || at->previous != start) continue;
    doc_object *first = at;
    for (doc_object *o = at->parent; o != at; o = o->parent) {
      if (o->line < first->line) first = o;
    }
    misplace(p, first, "document.parent-cycle",
             "This object belongs to itself, through the objects it is in.");
  }
  for (int i = 0; i < p->objects.count; i++) {
    doc_object *object = p->objects.items[i], *parent = object->parent;
    object->parent = object->previous = NULL;
    doc_attach(tree, object, parent, parent->last_child);
  }
  const doc_object *at = &tree->root;
  for (int i = 0; i < p->objects.count && !tree->altered; i++) {
    at = doc_next(at);
    tree->altered = at != p->objects.items[i];
  }
}

static doc_object *new_object(doc_reader *p, const doc_header *h, spfx_str above, int line) {
  doc_object *object = BAS_NEW(p->allocator, doc_object);
  object->id = h->id;
  object->kind = doc_keep_key(p, (spfx_str){0}, h->kind);
  object->above = above;
  object->header = doc_slice(p, h->start, h->end);
  object->line = line;
  return object;
}

// Reads the head's own lines once the head is complete. False if this is no project file.
static bool finish_head(doc_reader *p, spfx_id unwritten_id) {
  doc_tree *tree = p->tree;
  int entry = doc_entry_find(&tree->root, "id");
  tree->id = entry < 0 ? (spfx_id){0} : id_in_value(tree->root.entries.items[entry].value);
  tree->id_written = tree->id.value != 0;
  if (!tree->id_written) tree->id = unwritten_id;
  if (!tree->type) {
    doc_report(p,
               (spfx_diag){.code = "document.not-a-project-file",
                           .hint = "A project file starts with a line like: spfx = \"scene 1\"",
                           .line = 1},
               "This is not a project file.");
    return false;
  }
  if (tree->format > DOC_FORMAT) {
    doc_report(
        p,
        (spfx_diag){.code = "document.newer-format",
                    .hint = "Update the engine to edit this file. Until then it is read-only.",
                    .line = 1},
        "This file was written by a newer version of the engine (%s format %d; this version knows %d).",
        tree->type, tree->format, DOC_FORMAT);
    tree->state = SPFX_DOC_NEWER;
    p->silent = true;
  } else if (entry >= 0 && !tree->id_written) {
    doc_report(p,
               (spfx_diag){.severity = SPFX_WARNING,
                           .code = "document.bad-id",
                           .hint = "Restore the line from an older version of the file.",
                           .line = tree->root.entries.items[entry].line},
               "The file's own ID can't be read, so references to it may not work.");
  }
  return true;
}

static bool parse_toml(doc_reader *p, spfx_id unwritten_id, size_t size) {
  doc_scan *s = &p->scan;
  doc_tree *tree = p->tree;
  doc_object *object = &tree->root;
  size_t block = s->at, fields = s->at, above;
  int block_line = 1, fields_line = 1;
  doc_header h;
  if (size > DOC_MAX_FILE) {
    tree->state = SPFX_DOC_DAMAGED;
    doc_report(p, (spfx_diag){.code = "document.limit", .hint = "Split it up into smaller files."},
               "This file is larger than 64 MiB, so only its beginning was read.");
    p->silent = true;
    s->end = DOC_MAX_BLOCK;
  }
  for (;;) {
    bool head = object == &tree->root;
    bool more = doc_read_entries(p, object, block, &above, &h);
    const doc_entry *last = object->entries.count ? &object->entries.items[object->entries.count - 1] : NULL;
    size_t end = last ? (size_t)(last->tail.ptr + last->tail.len - s->text) : fields;
    if (head && !finish_head(p, unwritten_id)) return false;
    // The header's line number is counted before anything else moves on.
    int next_line = s->line - 1;
    doc_check_object(p, object, block, fields, end, block_line, fields_line);
    settle(p, object);
    if (!more) break;
    // h.kind points into the scratch key, which checking doesn't touch.
    object = new_object(p, &h, doc_slice(p, above, h.start), next_line);
    BAS_PUSH(p->allocator, &p->objects, object);
    uint64_t taken;
    if (h.id.value && !bas_map_get(&tree->index, h.id.value, &taken)) {
      bas_map_set(&tree->index, h.id.value, (uintptr_t)object);
    } else {
      object->id = (spfx_id){0};
      object->header = doc_slice(p, h.close, h.end);
      BAS_PUSH(p->allocator, &p->unnamed, object);
      BAS_PUSH(p->allocator, &p->written, h.id);
    }
    block = above, fields = h.end;
    fields_line = s->line;
    block_line = next_line;
    for (size_t i = above; i < h.start; i++) block_line -= s->text[i] == '\n';
  }
  spfx_str footer = doc_slice(p, above, s->end);
  if (!bas_utf8_valid(footer)) {
    doc_damage(p, object, false, 0, 0, "the last comment is not valid UTF-8 text");
    footer.len = 0;
  }
  char *copy = bas_arena_alloc(p->arena, footer.len + 1);
  tree->footer = doc_store_str(&copy, footer);
  name_objects(p);
  link_objects(p);
  return true;
}

static void parse_script(doc_reader *p, spfx_id unwritten_id, spfx_str text) {
  doc_tree *tree = p->tree;
  int line = 1;
  tree->format = DOC_FORMAT;
  if (text.len > DOC_MAX_FILE) {
    doc_damage(p, &tree->root, true, 0, 0, "the file is larger than 64 MiB");
  } else if (doc_find_bad_utf8(text, &line)) {
    doc_damage(p, &tree->root, false, line, 0, "this line is not valid UTF-8 text");
  }
  tree->id = tree->root.damaged ? (spfx_id){0} : doc_id_in_script(text);
  tree->id_written = tree->id.value != 0;
  if (!tree->id_written) tree->id = unwritten_id;
  if (tree->root.damaged) return;
  doc_text value = {.allocator = p->allocator};
  doc_value_add_string(&value, text);
  doc_entry entry = doc_entry_make(tree, SPFX_STR(DOC_SCRIPT_KEY), (spfx_str){0}, (spfx_str){0},
                                   (spfx_str){value.ptr, value.len}, (spfx_str){0});
  entry.line = 1;
  doc_text_free(&value);
  doc_entry_insert(tree, &tree->root, 0, entry);
}

static bool ends_with(const char *path, const char *end) {
  size_t len = strlen(path), end_len = strlen(end);
  return len >= end_len && !strcmp(path + len - end_len, end);
}

doc_tree *doc_parse(const doc_context *context, const char *path, spfx_id unwritten_id, const void *data,
                    size_t size) {
  BAS_ASSERT(unwritten_id.value, "the caller gives an ID for files without one");
  spfx_allocator a = bas_allocator_or_default(context->allocator);
  spfx_str text = {size ? data : "", size};
  doc_tree *tree = BAS_NEW(a, doc_tree);
  tree->allocator = a;
  tree->id = unwritten_id;
  tree->state = SPFX_DOC_OK;
  tree->root.kind = tree->root.above = tree->root.header = tree->footer = SPFX_STR("");
  bas_arena_init(&tree->arena, a, 0);
  bas_map_init(&tree->index, a);
  tree->path = bas_arena_strdup(&tree->arena, bas_str(path));
  const char *newline = text.len ? memchr(text.ptr, '\n', text.len) : NULL;
  tree->eol = newline && newline > text.ptr && newline[-1] == '\r' ? "\r\n" : "\n";

  doc_reader p = {.context = context,
                  .allocator = a,
                  .tree = tree,
                  .path = tree->path,
                  .arena = &tree->arena,
                  .key = {.allocator = a},
                  .silent = context->quiet};
  const char *script = ends_with(tree->path, ".luau")    ? "script"
                       : ends_with(tree->path, ".slang") ? "shader"
                                                         : NULL;
  int conflict = size <= DOC_MAX_FILE ? find_conflict(text) : 0;
  bool ok = true;
  if (script) {
    tree->script = true;
    tree->type = bas_arena_strdup(&tree->arena, bas_str(script));
    parse_script(&p, unwritten_id, text);
    if (conflict) report_conflict(&p, conflict);
  } else {
    doc_text finished = {.allocator = a};
    if (size <= DOC_MAX_FILE && size && text.ptr[size - 1] != '\n') {
      // Every line then ends in a line ending, wherever an edit moves it.
      tree->unfinished = true;
      doc_text_add(&finished, text);
      // A lone "\r" is no line ending. Adding just "\n" would make it one and hide the mistake.
      doc_text_add(&finished, text.ptr[size - 1] == '\r' ? SPFX_STR("\r\n") : bas_str(tree->eol));
      text = (spfx_str){finished.ptr, finished.len};
    }
    if (conflict) report_conflict(&p, conflict);
    doc_scan_start(&p.scan, text.ptr, text.len);
    tree->bom = text.len >= 3 && !memcmp(text.ptr, "\xef\xbb\xbf", 3);
    if (tree->bom) p.scan.at = p.scan.line_start = 3;
    ok = parse_toml(&p, unwritten_id, size);
    doc_text_free(&finished);
  }
  if (p.reports > DOC_MAX_REPORTS && !p.silent) {
    bas_report(
        context->diag,
        (spfx_diag){.severity = SPFX_NOTE, .code = "document.more", .path = tree->path, .asset = tree->id},
        "There are %d more problems in this file.", p.reports - DOC_MAX_REPORTS);
  }
  if (!ok) {
    doc_tree_free(tree);
    tree = NULL;
  }
  doc_reader_free(&p);
  return tree;
}
