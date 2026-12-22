#include "document/read.h"

#include <stdio.h>
#include <stdlib.h>

void doc_reader_free(doc_reader *p) {
  doc_text_free(&p->key);
  BAS_ARRAY_FREE(p->allocator, &p->objects);
  BAS_ARRAY_FREE(p->allocator, &p->unnamed);
  BAS_ARRAY_FREE(p->allocator, &p->written);
}

void doc_report(doc_reader *p, spfx_diag diag, const char *format, ...) {
  char message[400];
  va_list args;
  va_start(args, format);
  vsnprintf(message, sizeof(message), format, args);
  va_end(args);
  if (p->why && !p->why[0]) snprintf(p->why, DOC_WHY_SIZE, "%s", message);
  if (!p->path || p->silent || ++p->reports > DOC_MAX_REPORTS) return;
  diag.path = p->path;
  diag.asset = p->tree->id;
  bas_report(p->context->diag, diag, "%s", message);
}

// Reports a problem that makes an object unreadable, but only the first one: the rest are often its echo.
void doc_damage(doc_reader *p, doc_object *object, bool limit, int line, int column, const char *why) {
  p->tree->state = p->tree->state == SPFX_DOC_NEWER ? SPFX_DOC_NEWER : SPFX_DOC_DAMAGED;
  if (object->damaged) return;
  object->damaged = true;
  doc_report(
      p,
      (spfx_diag){.code = limit ? "document.limit" : "document.syntax",
                  .hint = limit ? "Split it up into smaller parts."
                                : "Fix this line in a text editor. Until then the file is read-only here.",
                  .object = object->id,
                  .line = line,
                  .column = column},
      "This can't be read: %s.", why);
}

static void damage_at_scan(doc_reader *p, doc_object *object) {
  doc_damage(p, object, p->scan.over_limit, p->scan.why_line, p->scan.why_column, p->scan.why);
  p->scan.over_limit = false;
}

spfx_str doc_slice(const doc_reader *p, size_t from, size_t to) {
  return (spfx_str){p->scan.text + from, to - from};
}

spfx_str doc_keep_key(doc_reader *p, spfx_str group, spfx_str key) {
  char *text = bas_arena_alloc(p->arena, group.len + key.len + 2), *at = text;
  if (group.len) {
    doc_store_str(&at, group);
    at[-1] = '.';
  }
  doc_store_str(&at, key);
  return (spfx_str){text, (size_t)(at - text) - 1};
}

// Reads one field at a line that isn't blank. group is the name of the [group] it stands in, or empty.
bool doc_read_entry(doc_reader *p, size_t above, spfx_str group, doc_entry *out) {
  doc_scan *s = &p->scan;
  size_t start = s->at;
  *out = (doc_entry){.above = doc_slice(p, above, start), .line = s->line};
  p->key.len = 0;
  doc_scan_spaces(s);
  if (!doc_scan_key(s, &p->key, NULL)) return false;
  doc_scan_spaces(s);
  if (s->at == s->end || s->text[s->at] != '=')
    return doc_scan_fail(s, "\"=\" is missing after the field's name");
  s->at++;
  doc_scan_spaces(s);
  size_t value = s->at;
  if (!doc_scan_value(s)) return false;
  size_t tail = s->at;
  if (!doc_scan_line_end(s)) return false;
  out->key = doc_keep_key(p, group, (spfx_str){p->key.ptr, p->key.len});
  out->lead = doc_slice(p, start, value);
  out->value = doc_slice(p, value, tail);
  out->tail = doc_slice(p, tail, s->at);
  return true;
}

bool doc_read_header(doc_reader *p, bool after_object, doc_header *out) {
  doc_scan *s = &p->scan;
  int parts = 0;
  *out = (doc_header){.start = s->at};
  p->key.len = 0;
  doc_scan_spaces(s);
  s->at++;
  if (s->at < s->end && s->text[s->at] == '[') {
    return doc_scan_fail(
        s, "project files have no [[lists of tables]]; give each one an ID, like [row.6cybvn5sxs5a]");
  }
  doc_scan_spaces(s);
  if (!doc_scan_key(s, &p->key, &parts)) return false;
  doc_scan_spaces(s);
  if (s->at == s->end || s->text[s->at] != ']') return doc_scan_fail(s, "\"]\" is missing");
  out->close = ++s->at;
  if (!doc_scan_line_end(s)) return false;
  out->end = s->at;
  out->name = (spfx_str){p->key.ptr, p->key.len};
  size_t first = doc_key_part(p->key.ptr);
  out->kind = (spfx_str){p->key.ptr, first};
  if (parts == 2) out->id = spfx_id_parse(p->key.ptr + first + 1);
  bool bare = p->key.ptr[0] != '"';
  if (bare && out->id.value) {
    out->is_object = true;
    return true;
  }
  // Without an ID only the schema can tell an object from a group.
  const spfx_doc_schema *schema = p->context->schema;
  bool known = after_object;
  if (schema && schema->object_kind) {
    char kind[64];
    snprintf(kind, sizeof(kind), "%.*s", (int)BAS_MIN(first, sizeof(kind)), p->key.ptr);
    known = first < sizeof(kind) && p->tree->type && schema->object_kind(schema->user, p->tree->type, kind);
  }
  out->is_object = bare && parts <= 2 && known;
  if (after_object && !out->is_object) {
    s->at = s->line_start = out->start;
    s->line--;
    return doc_scan_fail(s, "only objects like [entity.25b9ee0zbgj0] may follow the first object");
  }
  return true;
}

// Reads the "spfx" line as soon as it is there, because the type decides what later headers mean.
static void read_type(doc_reader *p, const doc_entry *entry) {
  doc_text text = {.allocator = p->allocator};
  if (doc_value_string(entry->value, &text)) {
    size_t len = 0;
    while ((text.ptr[len] >= 'a' && text.ptr[len] <= 'z') || text.ptr[len] == '_') len++;
    size_t digits = text.ptr[len] == ' ' ? strspn(text.ptr + len + 1, "0123456789") : 0;
    if (len && len < 64 && digits && digits < 9 && len + 1 + digits == text.len && text.ptr[len + 1] != '0') {
      p->tree->format = atoi(text.ptr + len + 1);
      p->tree->type = bas_arena_strdup(p->arena, (spfx_str){text.ptr, len});
    }
  }
  doc_text_free(&text);
}

// Reads fields up to the next object or the end. Returns false at the end; else next is that object's header
// and above where its comments start. The bytes after the last field are left to the caller, from *above.
doc_entry doc_group_entry(doc_reader *p, size_t above, const doc_header *h, int line) {
  // "[window]" can't be the normal spelling of any field, so it never meets one.
  size_t size = h->name.len + 3;
  char *name = bas_arena_alloc(p->arena, size);
  snprintf(name, size, "[%s]", h->name.ptr);
  return (doc_entry){.key = {name, size - 1},
                     .above = doc_slice(p, above, h->start),
                     .lead = doc_slice(p, h->start, h->close),
                     .tail = doc_slice(p, h->close, h->end),
                     .line = line};
}

bool doc_read_entries(doc_reader *p, doc_object *object, size_t block, size_t *above, doc_header *next) {
  doc_scan *s = &p->scan;
  bool head = !object->kind.len, full = false;
  spfx_str group = {0};
  for (;;) {
    *above = s->at;
    if (!doc_scan_blank_lines(s)) {
      damage_at_scan(p, object);
      doc_scan_skip_line(s);
      continue;
    }
    if (s->at == s->end) return false;
    size_t start = s->at, line_start = s->line_start;
    int line = s->line;
    size_t first = start;
    while (s->text[first] == ' ' || s->text[first] == '\t') first++;
    doc_entry entry = {0};
    bool ok;
    if (s->text[first] == '[') {
      ok = doc_read_header(p, !head, next);
      if (ok && next->is_object) return true;
      if (ok) {
        group = doc_keep_key(p, (spfx_str){0}, next->name);
        entry = doc_group_entry(p, *above, next, line);
      }
    } else {
      ok = doc_read_entry(p, *above, group, &entry);
      if (ok && head && !p->tree->type && !strcmp(entry.key.ptr, "spfx")) read_type(p, &entry);
    }
    if (!ok) {
      damage_at_scan(p, object);
      // Whatever went wrong may have swallowed the lines below, so they are looked at again.
      s->at = start, s->line = line, s->line_start = line_start;
      doc_scan_skip_line(s);
      continue;
    }
    if (full) continue;
    if (s->at - block > DOC_MAX_BLOCK || object->entries.count == DOC_MAX_FIELDS) {
      full = true;
      doc_damage(p, object, true, line, 1,
                 s->at - block > DOC_MAX_BLOCK ? "one object is larger than 1 MiB"
                                               : "one object has more than 1024 fields");
      continue;
    }
    BAS_PUSH(p->allocator, &object->entries, entry);
  }
}

// ---- Checking ----

bool doc_find_bad_utf8(spfx_str text, int *line) {
  if (bas_utf8_valid(text)) return false;
  while (text.len) {
    const char *newline = memchr(text.ptr, '\n', text.len);
    size_t len = newline ? (size_t)(newline - text.ptr) + 1 : text.len;
    if (!bas_utf8_valid((spfx_str){text.ptr, len})) break;
    text.ptr += len, text.len -= len;
    ++*line;
  }
  return true;
}

// Keeps only the lines of a damaged object that can be read alone, so that its name and place still show.
static void keep_readable(doc_object *object) {
  int kept = 0;
  for (int i = 0; i < object->entries.count; i++) {
    doc_entry e = object->entries.items[i];
    toml_result_t parsed;
    bool ok = bas_utf8_valid(e.above) && bas_utf8_valid(e.lead) && bas_utf8_valid(e.tail);
    if (ok && e.value.ptr) {
      ok = e.value.len <= DOC_MAX_BLOCK && doc_value_parse(e.value, &parsed, NULL);
      if (ok) toml_free(parsed);
    }
    for (int j = 0; ok && j < kept; j++) ok = !bas_str_eq(object->entries.items[j].key, e.key);
    if (ok) object->entries.items[kept++] = e;
  }
  object->entries.count = kept;
}

// Follows a normal key from a parsed block down to its value. False for quoted parts, which are rare.
static bool find_datum(toml_datum_t table, spfx_str key, toml_datum_t *out) {
  size_t at = 0;
  while (table.type == TOML_TABLE && key.ptr[at] != '"') {
    size_t len = strcspn(key.ptr + at, ".");
    int i = 0;
    while (i < table.u.tab.size && !bas_str_eq((spfx_str){key.ptr + at, len},
                                               (spfx_str){table.u.tab.key[i], (size_t)table.u.tab.len[i]})) {
      i++;
    }
    if (i == table.u.tab.size) return false;
    table = table.u.tab.value[i];
    at += len + 1;
    if (at > key.len) {
      *out = table;
      return true;
    }
  }
  return false;
}

// Gives fields their current names and checks their values. parsed may be NULL.
static void apply_schema(doc_reader *p, doc_object *object, const toml_datum_t *parsed) {
  for (int i = 0; i < object->entries.count; i++) {
    doc_entry *e = &object->entries.items[i];
    spfx_doc_field_rule rule;
    if (!e->value.ptr || !doc_rule(p->context->schema, p->tree->type, object->kind.ptr, e->key.ptr, &rule))
      continue;
    char why[DOC_WHY_SIZE] = "";
    toml_datum_t v;
    if (parsed && find_datum(*parsed, e->key, &v)) {
      e->invalid = !doc_value_check(&rule, v, why);
    } else {
      toml_result_t alone;
      e->invalid = !doc_value_parse(e->value, &alone, why);
      if (!e->invalid) {
        e->invalid = !doc_value_check(&rule, doc_value_of(&alone), why);
        toml_free(alone);
      }
    }
    if (e->invalid && p->path) {
      doc_report(p,
                 (spfx_diag){.severity = SPFX_WARNING,
                             .code = "document.value",
                             .hint = "The default is used until this is changed.",
                             .object = object->id,
                             .line = e->line},
                 "\"%s\" %s.", e->key.ptr, why);
    }
    // Where a file has both names, the old one stays a field nobody knows.
    if (rule.current_key && doc_entry_find(object, rule.current_key) < 0) {
      e->key = doc_keep_key(p, (spfx_str){0}, bas_str(rule.current_key));
    }
  }
}

// Checks an object's text from block to the end of its last field. fields is where the fields start.
void doc_check_object(doc_reader *p, doc_object *object, size_t block, size_t fields, size_t end,
                      int block_line, int fields_line) {
  int line = block_line;
  if (!object->damaged && end - block > DOC_MAX_BLOCK) {
    doc_damage(p, object, true, line, 1, "one object is larger than 1 MiB");
  }
  if (doc_find_bad_utf8(doc_slice(p, block, end), &line)) {
    doc_damage(p, object, false, line, 0, "this line is not valid UTF-8 text");
  }
  toml_result_t parsed = {0};
  if (!object->damaged) {
    parsed = toml_parse(p->scan.text + fields, (int)(end - fields));
    if (!parsed.ok) {
      const char *message = parsed.errmsg;
      line = fields_line;
      if (!strncmp(message, "(line ", 6)) {
        char *rest;
        line += (int)strtol(message + 6, &rest, 10) - 1;
        message = rest[0] == ')' && rest[1] == ' ' ? rest + 2 : rest;
      }
      doc_damage(p, object, false, line, 0, message);
    }
  }
  if (object->damaged) keep_readable(object);
  apply_schema(p, object, parsed.ok ? &parsed.toptab : NULL);
  toml_free(parsed);
}
