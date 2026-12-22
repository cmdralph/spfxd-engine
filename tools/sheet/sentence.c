// Rows, conditions and actions as English sentences.
//
// The wording is settled with the design owner. The entity a sheet is on is "this", and what belongs to it is
// "its". A value a person typed stays as typed. Sentences are also made for rows with mistakes in them, so
// nothing here reports anything.
#include "sheet/sheet.h"

#include "document/model.h"

#define LONGEST_VALUE 40 // Characters of a typed value or text before it's cut.

typedef struct writer {
  sht_names *names;
  spfx_script_env *env;
  const spfx_store *store;
  bool curly;
  doc_text text;
} writer;

static void put(writer *w, const char *text) {
  doc_text_add(&w->text, bas_str(text));
}

static bool begins(const char *text, const char *start) {
  return !strncmp(text, start, strlen(start));
}

// ---- Pieces ----

const char *sht_cut(bas_arena *arena, const char *text, size_t bytes) {
  static const char ellipsis[] = "\xe2\x80\xa6";
  size_t length = strlen(text);
  if (length <= bytes) return text;
  length = bytes - (sizeof(ellipsis) - 1);
  while (length && ((unsigned char)text[length] & 0xc0) == 0x80) length--;
  return bas_arena_printf(arena, "%.*s%s", (int)length, text, ellipsis);
}

static const char *shortened(const writer *w, const char *text) {
  spfx_str all = bas_str(text);
  size_t end = 0;
  for (int i = 0; i < LONGEST_VALUE; i++)
    if (!bas_utf8_next(all, &end)) return text;
  if (end == all.len) return text;
  return bas_arena_printf(w->names->arena, "%.*s\xe2\x80\xa6", (int)end, text);
}

static void put_quoted(writer *w, const char *text) {
  put(w, w->curly ? "\xe2\x80\x9c" : "\"");
  put(w, text);
  put(w, w->curly ? "\xe2\x80\x9d" : "\"");
}

// A typed text that goes between quotes: the mark that would end them is escaped.
static const char *inside_quotes(const writer *w, const char *text) {
  const char *marks[2] = {w->curly ? "\xe2\x80\x9c" : "\"", w->curly ? "\xe2\x80\x9d" : "\""};
  doc_text out = {.allocator = w->names->env->allocator};
  for (const char *c = text; *c; c++) {
    if (begins(c, marks[0]) || begins(c, marks[1])) doc_text_add(&out, SPFX_STR("\\"));
    doc_text_add(&out, (spfx_str){c, 1});
  }
  const char *kept = bas_arena_strdup(w->names->arena, (spfx_str){out.ptr ? out.ptr : "", out.len});
  doc_text_free(&out);
  return kept;
}

// A value where the sentence says what is done with it: as typed. Only a plain vector is shorter.
static const char *typed(const writer *w, const sht_value *value) {
  return shortened(w, value->words && value->words[0] == '(' ? value->words : value->typed);
}

// A value the sentence is about: "its color" instead of `self.sprite.color`.
static const char *named(const writer *w, const sht_value *value) {
  return value->words ? value->words : typed(w, value);
}

static sht_value param(const writer *w, spfx_at at, const spfx_sheet_verb *verb, const char *name) {
  sht_value value = {.typed = "...", .said = SHT_WORD_BINDS};
  for (size_t i = 0; i < verb->param_count; i++)
    if (!strcmp(verb->params[i].name, name)) sht_read_param(w->names, w->store, at, &verb->params[i], &value);
  return value;
}

static bool is_literal(const sht_value *value, const char *word) {
  return value->code && !strcmp(value->code, word);
}

// "Sprite" for a component; "Player" for the tag `player`.
static const char *label_of(const writer *w, const char *name) {
  const spfx_item_meta *meta = sht_item_meta(w->env, name, false);
  if (meta && meta->label) return meta->label;
  char *label = bas_arena_strdup(w->names->arena, bas_str(shortened(w, name)));
  for (char *c = label; *c; c++)
    if (*c == '_') *c = ' ';
  if (*label >= 'a' && *label <= 'z') *label = (char)(*label - 'a' + 'A');
  return label;
}

// ---- Functions of the schema ----

// Fills a phrase such as "Move {entity} by {delta}". not: its opposite, "this isn't on the floor". The words
// to change are looked for in the phrase, so that nothing a person typed is taken for them.
static const char *fill_phrase(const writer *w, spfx_at at, const sht_verb *verb, bool not) {
  doc_text out = {.allocator = w->names->env->allocator};
  const char *phrase = verb->verb.phrase;
  if (not) {
    const char *is = strstr(phrase, " is ");
    phrase = is ? bas_arena_printf(w->names->arena, "%.*s isn't %s", (int)(is - phrase), phrase, is + 4)
                : bas_arena_printf(w->names->arena, "it isn't true that %s", phrase);
  }
  for (const char *c = phrase; *c;) {
    size_t plain = strcspn(c, "{"), length = c[plain] ? strcspn(c + plain, "}") : 0;
    doc_text_add(&out, (spfx_str){c, plain});
    c += plain;
    if (!*c) break;
    if (!c[length]) length--; // A bracket that is never closed.
    const char *name = bas_arena_strdup(w->names->arena, (spfx_str){c + 1, length ? length - 1 : 0});
    c += length + 1;
    sht_value value = param(w, at, &verb->verb, name);
    bool entity = false;
    for (size_t i = 0; i < verb->verb.param_count; i++)
      entity = entity || (!strcmp(verb->verb.params[i].name, name) && verb->params[i] == SPFX_KIND_ENTITY);
    bool image = value.code && begins(value.code, "self.image_");
    doc_text_add(&out, bas_str(entity || image ? named(w, &value) : typed(w, &value)));
  }
  const char *text = bas_arena_strdup(w->names->arena, (spfx_str){out.ptr ? out.ptr : "", out.len});
  doc_text_free(&out);
  return text;
}

static void put_lower(writer *w, const char *text) {
  char first[2] = {*text >= 'A' && *text <= 'Z' ? (char)(*text - 'A' + 'a') : *text, 0};
  put(w, first);
  if (*text) put(w, text + 1);
}

// ---- Conditions ----

// A typed value, in brackets if its operator holds less strongly than the words around it.
static void put_held(writer *w, const sht_value *value, int binds) {
  bool brackets = value->said <= binds && !value->words;
  if (brackets) put(w, "(");
  put(w, typed(w, value));
  if (brackets) put(w, ")");
}

// beside: it stands next to another condition.
static void put_truth(writer *w, const sht_value *value, bool not, bool beside) {
  if (value->predicate) {
    put(w, value->subject);
    put(w, not ? " isn't " : " is ");
    put(w, value->predicate);
  } else if (value->words) {
    put(w, value->words);
    put(w, not ? " isn't true" : " is true");
  } else if (not) {
    put(w, "it isn't true that ");
    put_held(w, value, SHT_COMPARE_BINDS);
  } else {
    put_held(w, value, beside ? SHT_OR_BINDS : 0);
  }
}

static void put_compare(writer *w, spfx_at at, const spfx_sheet_verb *verb, bool not) {
  static const char *const words[][3] = {
      {"\"==\"", " is ", " is not "},
      {"\"~=\"", " is not ", " is "},
      {"\"<\"", " is less than ", " is at least "},
      {"\"<=\"", " is at most ", " is more than "},
      {"\">\"", " is more than ", " is at most "},
      {"\">=\"", " is at least ", " is less than "},
  };
  sht_value left = param(w, at, verb, "left"), is = param(w, at, verb, "is"),
            right = param(w, at, verb, "right");
  bool equal = is_literal(&is, "\"==\""), different = is_literal(&is, "\"~=\"");
  bool truth = is_literal(&right, "true");
  if (left.predicate && (equal || different) && (truth || is_literal(&right, "false"))) {
    put_truth(w, &left, (truth == different) != not, false);
    return;
  }
  if (left.type.kind == SHT_ENTITY && left.words && is_literal(&right, "nil") && (equal || different)) {
    put(w, left.words);
    put(w, equal != not ? " isn't there" : " is there");
    return;
  }
  const char *between = NULL;
  for (int i = 0; i < BAS_COUNT(words); i++)
    if (is_literal(&is, words[i][0])) between = words[i][not ? 2 : 1];
  if (left.predicate || !left.words)
    put_held(w, &left, SHT_COMPARE_BINDS);
  else
    put(w, left.words);
  put(w, between ? between : bas_arena_printf(w->names->arena, " %s ", shortened(w, is.typed)));
  put_held(w, &right, SHT_COMPARE_BINDS);
}

static void put_condition(writer *w, spfx_at at, bool beside) {
  const char *op = sht_field_text(w->names, w->store, at, "op");
  const sht_verb *verb = op ? sht_find_verb(w->env, SPFX_SHEET_CONDITION, op) : NULL;
  bool not = false;
  spfx_doc_get_bool(w->store, at, "not", &not);
  if (!verb) {
    put(w, op ? shortened(w, sht_quote(w->names->arena, bas_str(op), 0)) : "...");
    return;
  }
  sht_value value;
  switch (verb->op) {
  case SHT_OP_COMPARE: put_compare(w, at, &verb->verb, not); return;
  case SHT_OP_TEST:
    value = param(w, at, &verb->verb, "value");
    put_truth(w, &value, not, beside);
    return;
  case SHT_OP_PRESSED:
  case SHT_OP_RELEASED:
  case SHT_OP_HELD:
    value = param(w, at, &verb->verb, "action");
    put(w, typed(w, &value));
    if (verb->op == SHT_OP_HELD)
      put(w, not ? " isn't held" : " is held");
    else
      put(w, bas_arena_printf(w->names->arena, " %s just %s", not ? "wasn't" : "was",
                              verb->op == SHT_OP_PRESSED ? "pressed" : "released"));
    return;
  case SHT_OP_HAS: {
    value = param(w, at, &verb->verb, "of");
    put(w, named(w, &value));
    value = param(w, at, &verb->verb, "name");
    const char *label = label_of(w, value.typed);
    put(w, not ? " has no " : *label && strchr("AEIOU", *label) ? " has an " : " has a ");
    put(w, label);
    return;
  }
  default: break;
  }
  const char *statement = fill_phrase(w, at, verb, not);
  if (not)
    put(w, statement);
  else
    put_lower(w, statement);
}

// ---- Rows, up to their actions ----

static void put_when(writer *w, spfx_at at) {
  const char *on = sht_field_text(w->names, w->store, at, "on");
  const sht_verb *verb = sht_find_verb(w->env, SPFX_SHEET_TRIGGER, on ? on : "");
  size_t total = spfx_doc_children(w->store, at, NULL, 0);
  spfx_id *children = BAS_ARENA_ARRAY(w->names->arena, spfx_id, total);
  spfx_doc_children(w->store, at, children, total);
  if (!verb) {
    put(w, "When ");
    put(w, shortened(w, sht_quote(w->names->arena, bas_str(on), 0)));
  } else if (verb->op == SHT_OP_EVERY) {
    sht_value seconds = param(w, at, &verb->verb, "seconds");
    put(w, "Every ");
    put(w, typed(w, &seconds));
    put(w, seconds.constant ? " s" : " seconds");
  } else if (verb->op != SHT_OP_ALWAYS) {
    put(w, verb->verb.phrase);
  }
  int count = 0, conditions = 0;
  for (size_t i = 0; i < total; i++) {
    const char *kind = spfx_doc_kind(w->store, (spfx_at){at.doc, children[i]});
    conditions += kind && !strcmp(kind, "if");
  }
  for (size_t i = 0; i < total; i++) {
    spfx_at child = {at.doc, children[i]};
    const char *kind = spfx_doc_kind(w->store, child);
    if (!kind || strcmp(kind, "if")) continue;
    put(w, count++ ? " and " : w->text.len ? ", if " : "If ");
    put_condition(w, child, conditions > 1);
  }
  if (!w->text.len) put(w, "Always");
}

static writer beside(const writer *w) {
  writer out = *w;
  out.text = (doc_text){.allocator = w->text.allocator};
  return out;
}

static const char *finish(writer *w) {
  const char *text =
      bas_arena_strdup(w->names->arena, (spfx_str){w->text.ptr ? w->text.ptr : "", w->text.len});
  doc_text_free(&w->text);
  return text;
}

// ---- Actions ----

static void put_set(writer *w, spfx_at at, const spfx_sheet_verb *verb) {
  sht_value target = param(w, at, verb, "target"), value = param(w, at, verb, "value");
  if (target.predicate && (is_literal(&value, "true") || is_literal(&value, "false"))) {
    put(w, "make ");
    put(w, target.subject);
    put(w, is_literal(&value, "true") ? " " : " not ");
    put(w, target.predicate);
    return;
  }
  put(w, target.predicate ? "set whether " : "set ");
  put(w, named(w, &target));
  put(w, " to ");
  put(w, typed(w, &value));
}

static void put_stop(writer *w, spfx_at at) {
  spfx_ref ref;
  spfx_at row = {.doc = at.doc};
  if (spfx_doc_get_ref(w->store, at, "row", &ref) && ref.depth == 1) row.object = ref.object[0];
  const char *kind = row.object.value ? spfx_doc_kind(w->store, row) : NULL;
  put(w, "stop ");
  if (!kind || strcmp(kind, "row")) {
    put(w, "a row");
    return;
  }
  writer inner = beside(w);
  put_when(&inner, row);
  put_quoted(w, finish(&inner));
}

static void put_action(writer *w, spfx_at at) {
  const char *op = sht_field_text(w->names, w->store, at, "op");
  const sht_verb *known = op ? sht_find_verb(w->env, SPFX_SHEET_ACTION, op) : NULL;
  if (!known) {
    put(w, op ? shortened(w, sht_quote(w->names->arena, bas_str(op), 0)) : "...");
    return;
  }
  const spfx_sheet_verb *verb = &known->verb;
  sht_value value;
  switch (known->op) {
  case SHT_OP_SET: put_set(w, at, verb); return;
  case SHT_OP_ADD:
  case SHT_OP_SUBTRACT:
    value = param(w, at, verb, "value");
    put(w, known->op == SHT_OP_ADD ? "add " : "subtract ");
    put(w, typed(w, &value));
    put(w, known->op == SHT_OP_ADD ? " to " : " from ");
    value = param(w, at, verb, "target");
    put(w, named(w, &value));
    return;
  case SHT_OP_TOGGLE:
    value = param(w, at, verb, "target");
    put(w, "switch ");
    put(w, value.predicate ? value.predicate : named(w, &value));
    put(w, " on or off");
    if (value.predicate) put(w, " for "), put(w, value.subject);
    return;
  case SHT_OP_DESTROY:
    value = param(w, at, verb, "target");
    put(w, "destroy ");
    put(w, named(w, &value));
    return;
  case SHT_OP_WAIT:
    value = param(w, at, verb, "seconds");
    if (!value.code && !strcmp(value.typed, "...")) {
      put(w, "wait a moment");
      return;
    }
    put(w, "wait ");
    put(w, typed(w, &value));
    put(w, value.constant ? " s" : " seconds");
    return;
  case SHT_OP_WAIT_UNTIL:
    value = param(w, at, verb, "value");
    put(w, "wait until ");
    put_truth(w, &value, false, false);
    return;
  case SHT_OP_STOP: put_stop(w, at); return;
  case SHT_OP_LOG:
    value = param(w, at, verb, "text");
    put(w, "write ");
    put_quoted(w, inside_quotes(w, shortened(w, value.typed)));
    put(w, " to the log");
    return;
  case SHT_OP_SCRIPT:
    value = param(w, at, verb, "call");
    put(w, "run ");
    put(w, typed(w, &value));
    return;
  default: put_lower(w, fill_phrase(w, at, known, false)); return;
  }
}

// ---- Whole sentences ----

static void put_row(writer *w, spfx_at at) {
  put_when(w, at);
  bool once = false;
  spfx_doc_get_bool(w->store, at, "once", &once);
  const char *busy = sht_field_text(w->names, w->store, at, "busy");
  if (once) put(w, " (only once)");
  if (busy && !strcmp(busy, "restart")) put(w, " (starts over if it's still running)");
  if (busy && !strcmp(busy, "parallel")) put(w, " (can run several times at once)");
  put(w, ": ");

  size_t total = spfx_doc_children(w->store, at, NULL, 0), actions = 0, rows = 0, done = 0;
  spfx_id *children = BAS_ARENA_ARRAY(w->names->arena, spfx_id, total);
  spfx_doc_children(w->store, at, children, total);
  for (size_t i = 0; i < total; i++) {
    const char *kind = spfx_doc_kind(w->store, (spfx_at){at.doc, children[i]});
    actions += kind && !strcmp(kind, "do");
    rows += kind && !strcmp(kind, "row");
  }
  for (size_t i = 0; i < total; i++) {
    spfx_at child = {at.doc, children[i]};
    const char *kind = spfx_doc_kind(w->store, child);
    if (!kind || strcmp(kind, "do")) continue;
    if (done) put(w, done + 1 == actions ? ", then " : ", ");
    put_action(w, child);
    done++;
  }
  if (!actions) put(w, rows ? "do the rows inside" : "do nothing yet");
}

static void put_variable(writer *w, spfx_at at) {
  const char *name = sht_field_text(w->names, w->store, at, "name"),
             *raw = spfx_doc_get(w->store, at, "value");
  put(w, name ? shortened(w, sht_quote(w->names->arena, bas_str(name), 0)) : "A variable without a name");
  put(w, raw ? " starts as " : " starts empty");
  if (raw) put(w, shortened(w, sht_quote(w->names->arena, bas_str(raw), 0)));
}

const char *sht_sentence(sht_names *names, spfx_script_env *env, const spfx_store *store, spfx_at at,
                         bool curly) {
  const char *kind = at.object.value ? spfx_doc_kind(store, at) : NULL;
  if (!kind) return "";
  writer w = {names, env, store, curly, {.allocator = env->allocator}};
  bool capital = true;
  if (!strcmp(kind, "row")) {
    put_row(&w, at);
  } else if (!strcmp(kind, "do")) {
    put_action(&w, at);
  } else if (!strcmp(kind, "if")) {
    put_condition(&w, at, false);
    // A name keeps its spelling.
    const char *text = w.text.ptr ? w.text.ptr : "";
    capital = begins(text, "this ") || begins(text, "its ") || begins(text, "it ");
  } else if (!strcmp(kind, "variable")) {
    put_variable(&w, at);
    capital = false;
  }
  if (capital && w.text.len && *w.text.ptr >= 'a' && *w.text.ptr <= 'z')
    *w.text.ptr = (char)(*w.text.ptr - 'a' + 'A');
  // Reading a value for a sentence isn't a mistake of the caller's.
  names->problem = names->hint = NULL;
  return finish(&w);
}

size_t spfx_sheet_sentence(spfx_script_env *env, const spfx_store *store, spfx_at at, char *out,
                           size_t size) {
  bas_arena arena;
  bas_arena_init(&arena, env->allocator, 0);
  sht_names names;
  sht_names_open(&names, env, NULL, at.doc, &arena);
  const char *text = "";
  const char *type = spfx_store_type(store, at.doc);
  if (type && !strcmp(type, "sheet")) {
    sht_declare_around(&names, store, at);
    text = sht_sentence(&names, env, store, at, true);
    const char *kind = spfx_doc_kind(store, at);
    if (*text && kind && !strcmp(kind, "row")) text = bas_arena_printf(&arena, "%s.", text);
  }
  size_t length = strlen(text);
  if (size) {
    size_t copied = BAS_MIN(length, size - 1);
    while (copied < length && copied && ((unsigned char)text[copied] & 0xc0) == 0x80) copied--;
    memcpy(out, text, copied);
    out[copied] = 0;
  }
  sht_names_free(&names);
  bas_arena_free(&arena);
  return length;
}
