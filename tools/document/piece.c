// Reads single objects and fields from their exact lines, as edits carry them.
#include "document/read.h"

#include <stdio.h>

typedef struct piece {
  doc_reader reader;
  doc_tree tree; // Takes what reading changes, so the real tree stays as it is.
} piece;

static bool fail(char *why, const char *text) {
  snprintf(why, DOC_WHY_SIZE, "%s", text);
  return false;
}

static bool begin(piece *p, const doc_context *context, const doc_tree *tree, spfx_str lines, size_t limit,
                  char *why) {
  why[0] = 0;
  *p = (piece){0};
  if (lines.len > limit) return fail(why, "it is too large");
  if (!lines.len || lines.ptr[lines.len - 1] != '\n') return fail(why, "its last line has no line ending");
  p->tree =
      (doc_tree){.allocator = tree->allocator, .id = tree->id, .type = tree->type, .state = SPFX_DOC_OK};
  bas_arena_init(&p->tree.arena, tree->allocator, 4096);
  p->reader = (doc_reader){.context = context,
                           .allocator = tree->allocator,
                           .tree = &p->tree,
                           .why = why,
                           .arena = &p->tree.arena,
                           .key = {.allocator = tree->allocator}};
  doc_scan_start(&p->reader.scan, lines.ptr, lines.len);
  return true;
}

static void end(piece *p) {
  doc_reader_free(&p->reader);
  bas_arena_free(&p->tree.arena);
}

// Reads the comments and the header line that lines start with, for an object with an ID.
static bool read_object_header(piece *p, doc_header *h, char *why) {
  doc_scan *s = &p->reader.scan;
  if (!doc_scan_blank_lines(s)) return fail(why, s->why);
  size_t at = s->at;
  while (at < s->end && (s->text[at] == ' ' || s->text[at] == '\t')) at++;
  if (at == s->end || s->text[at] != '[') return fail(why, "it has no header like [entity.25b9ee0zbgj0]");
  if (!doc_read_header(&p->reader, true, h)) return fail(why, s->why);
  return h->id.value || fail(why, "its header has no valid ID");
}

doc_object *doc_object_parse(const doc_context *context, const doc_tree *tree, spfx_str lines,
                             char why[DOC_WHY_SIZE]) {
  piece p;
  doc_header h, next;
  if (!begin(&p, context, tree, lines, DOC_MAX_BLOCK, why)) return NULL;
  doc_object *object = NULL;
  if (read_object_header(&p, &h, why)) {
    object = BAS_NEW(tree->allocator, doc_object);
    object->id = h.id;
    doc_object_make_header(tree, object, h.kind, doc_slice(&p.reader, 0, h.start),
                           doc_slice(&p.reader, h.start, h.end));
    size_t rest;
    if (doc_read_entries(&p.reader, object, 0, &rest, &next)) {
      doc_damage(&p.reader, object, false, 0, 0, "there is more than one object");
    } else if (rest != p.reader.scan.end) {
      doc_damage(&p.reader, object, false, 0, 0, "there are comments after its last line");
    }
    doc_check_object(&p.reader, object, 0, h.end, rest, 1, 1);
    // The entries point into the lines and the arena until each gets its own copy.
    for (int i = 0; i < object->entries.count; i++) {
      doc_entry *e = &object->entries.items[i], old = *e;
      *e = doc_entry_make(tree, old.key, old.above, old.lead, old.value, old.tail);
      e->invalid = old.invalid;
    }
    if (object->damaged) {
      doc_object_free(tree, object);
      object = NULL;
    }
  }
  end(&p);
  return object;
}

bool doc_object_set_header(const doc_context *context, doc_tree *tree, doc_object *object, spfx_str lines,
                           char why[DOC_WHY_SIZE]) {
  piece p;
  why[0] = 0;
  if (object == &tree->root && !lines.len) {
    bas_free(tree->allocator, tree->footer_memory, tree->footer_size);
    tree->footer_memory = NULL, tree->footer_size = 0;
    tree->footer = SPFX_STR("");
    return true;
  }
  // The comments after the last line are no object's block: only the file limits them.
  size_t limit = object == &tree->root ? DOC_MAX_FILE : DOC_MAX_BLOCK;
  if (!begin(&p, context, tree, lines, limit, why)) return false;
  bool ok = bas_utf8_valid(lines) || fail(why, "it is not valid UTF-8 text");
  if (ok && object == &tree->root) {
    ok = doc_scan_blank_lines(&p.reader.scan) || fail(why, p.reader.scan.why);
    ok = ok && (p.reader.scan.at == p.reader.scan.end || fail(why, "it holds more than comments"));
    if (ok) {
      char *memory = bas_alloc(tree->allocator, lines.len + 1), *at = memory;
      tree->footer = doc_store_str(&at, lines);
      bas_free(tree->allocator, tree->footer_memory, tree->footer_size);
      tree->footer_memory = memory, tree->footer_size = lines.len + 1;
    }
  } else if (ok) {
    doc_header h;
    ok = read_object_header(&p, &h, why);
    ok = ok && (p.reader.scan.at == p.reader.scan.end || fail(why, "it holds more than a header"));
    ok = ok && ((h.id.value == object->id.value && bas_str_eq(h.kind, object->kind)) ||
                fail(why, "it is the header of another object"));
    if (ok) {
      doc_object_make_header(tree, object, h.kind, doc_slice(&p.reader, 0, h.start),
                             doc_slice(&p.reader, h.start, h.end));
    }
  }
  end(&p);
  return ok;
}

// Whether a key is this field, by its current name or an old one.
static bool names_field(const doc_context *context, const doc_tree *tree, const char *kind,
                        const char *written, const char *key) {
  spfx_doc_field_rule rule;
  if (!strcmp(written, key)) return true;
  return doc_rule(context->schema, tree->type, kind, written, &rule) && rule.current_key &&
         !strcmp(rule.current_key, key);
}

bool doc_entry_parse(const doc_context *context, const doc_tree *tree, const doc_object *object, int index,
                     const char *key, spfx_str lines, doc_entry *out, char why[DOC_WHY_SIZE]) {
  piece p;
  if (!begin(&p, context, tree, lines, DOC_MAX_BLOCK, why)) return false;
  doc_scan *s = &p.reader.scan;
  doc_object alone = {.id = object->id, .kind = object->kind};
  doc_header h;
  doc_entry e;
  spfx_str name = bas_str(key), group = doc_group_at(object, index);
  bool is_group = key[0] == '[', respell = false;
  bool ok = doc_scan_blank_lines(s) || fail(why, s->why);
  if (ok && s->at == s->end) ok = fail(why, "it holds only comments");
  if (ok && is_group) {
    // A header looks like a field name to the other branch and the other way round, so both fail in time.
    size_t above = s->at;
    while (s->text[above] == ' ' || s->text[above] == '\t') above++;
    ok = (s->text[above] == '[' && doc_read_header(&p.reader, false, &h) && !h.is_object) ||
         fail(why, "it is no group like [window]");
    if (ok) e = doc_group_entry(&p.reader, 0, &h, 0);
    ok = ok && (bas_str_eq(e.key, name) || fail(why, "it is the line of another group"));
  } else if (ok) {
    ok = doc_read_entry(&p.reader, 0, (spfx_str){0}, &e) || fail(why, s->why);
    if (ok) {
      spfx_str written = e.key, below = doc_keep_key(&p.reader, group, written);
      const char *kind = object->kind.ptr;
      bool full = names_field(context, tree, kind, written.ptr, key);
      bool in_group = group.len && names_field(context, tree, kind, below.ptr, key);
      bool in_other = name.len > written.len && name.ptr[name.len - written.len - 1] == '.' &&
                      !strcmp(name.ptr + name.len - written.len, written.ptr);
      ok = full || in_group || in_other || fail(why, "it is the line of another field");
      // Spelled for another place, it would be read as another field here.
      respell = !(in_group && doc_key_in_group(below, group)) && !(full && !group.len);
      e.key = name;
    }
  }
  if (ok && s->at != s->end) ok = fail(why, "it holds more than one field");
  if (ok) {
    BAS_PUSH(tree->allocator, &alone.entries, e);
    doc_check_object(&p.reader, &alone, 0, 0, lines.len, 1, 1);
    ok = !alone.damaged;
    if (ok) {
      doc_text lead = {.allocator = tree->allocator};
      if (respell) doc_key_add_lead(&lead, name, group);
      e = alone.entries.items[0];
      *out = doc_entry_make(tree, name, e.above, respell ? (spfx_str){lead.ptr, lead.len} : e.lead, e.value,
                            e.tail);
      out->invalid = e.invalid;
      doc_text_free(&lead);
    }
    BAS_ARRAY_FREE(tree->allocator, &alone.entries);
  }
  end(&p);
  return ok;
}
