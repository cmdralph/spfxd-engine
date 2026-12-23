// What the fields of a row, condition, action or variable hold.
#include "sheet/sheet.h"

#include "document/model.h"

#include <math.h>
#include <stdio.h>

static bool refuse(sht_names *names, const char *hint, const char *format, ...) SPFX_PRINTF(3, 4);
static bool refuse(sht_names *names, const char *hint, const char *format, ...) {
  va_list args;
  va_start(args, format);
  names->problem = bas_arena_vprintf(names->arena, format, args);
  names->hint = hint;
  va_end(args);
  return false;
}

// The bytes of a mark at the start of text that turns the direction of writing, or ends a line without being
// a line break: U+061C, U+200E, U+200F, U+2028 to U+202E and U+2066 to U+2069. 0 if there is none.
static size_t mark_at(spfx_str text, uint32_t *code) {
  size_t end = 0;
  *code = bas_utf8_next(text, &end);
  bool mark = *code == 0x61c || *code == 0x200e || *code == 0x200f || (*code >= 0x2028 && *code <= 0x202e) ||
              (*code >= 0x2066 && *code <= 0x2069);
  return mark ? end : 0;
}

const char *sht_quote(bas_arena *arena, spfx_str text, char quote) {
  // The longest escape has four letters for a byte.
  char *out = bas_arena_alloc(arena, bas_mul_size(text.len, 4) + 1), *at = out;
  for (size_t i = 0; i < text.len; i++) {
    unsigned char c = (unsigned char)text.ptr[i];
    uint32_t code = 0;
    size_t mark = c >= 0x80 ? mark_at((spfx_str){text.ptr + i, text.len - i}, &code) : 0;
    if (mark) {
      if (quote) at += snprintf(at, mark * 4, "\\u{%x}", (unsigned)code);
      i += mark - 1;
    } else if (c >= 0x20 && c != 0x7f) {
      if (quote && (c == '\\' || c == (unsigned char)quote || (quote == '`' && c == '{'))) *at++ = '\\';
      *at++ = (char)c;
    } else if (!quote) {
      *at++ = ' ';
    } else if (c == '\n') {
      *at++ = '\\';
      *at++ = 'n';
    } else { // Always three digits, so that one that follows isn't taken for a part of it.
      *at++ = '\\';
      *at++ = (char)('0' + c / 100);
      *at++ = (char)('0' + c / 10 % 10);
      *at++ = (char)('0' + c % 10);
    }
  }
  *at = 0;
  return out;
}

// ---- Reading fields ----

// The text of a TOML string, in the arena. False for any other value.
static bool text_of(const sht_names *names, const char *raw, spfx_str *out) {
  doc_text text = {.allocator = names->env->allocator};
  bool ok = doc_value_string(bas_str(raw), &text);
  if (ok)
    *out =
        (spfx_str){bas_arena_strdup(names->arena, (spfx_str){text.ptr ? text.ptr : "", text.len}), text.len};
  doc_text_free(&text);
  return ok;
}

const char *sht_field_text(const sht_names *names, const spfx_store *store, spfx_at at, const char *key) {
  const char *raw = spfx_doc_get(store, at, key);
  spfx_str text;
  return raw && text_of(names, raw, &text) && strlen(text.ptr) == text.len ? text.ptr : NULL;
}

// A TOML number as Luau writes it. NULL if the value is no finite number.
static const char *number_of(const sht_names *names, const char *raw) {
  float finite;
  int64_t whole;
  if (!doc_value_floats(bas_str(raw), &finite, 1)) return NULL;
  // Only TOML has octal numbers and a plus sign.
  if (doc_value_int(bas_str(raw), &whole)) return bas_arena_printf(names->arena, "%lld", (long long)whole);
  return raw + (*raw == '+');
}

// "vector.create(1, 0.5)" for an array of two or three numbers. NULL for anything else.
static const char *vector_of(const sht_names *names, const char *raw) {
  float v[3];
  size_t count = doc_value_floats(bas_str(raw), v, 3) ? 3 : doc_value_floats(bas_str(raw), v, 2) ? 2 : 0;
  if (!count) return NULL;
  doc_text out = {.allocator = names->env->allocator};
  doc_text_add(&out, SPFX_STR("vector.create("));
  for (size_t i = 0; i < count; i++) {
    if (i) doc_text_add(&out, SPFX_STR(", "));
    if (fabsf(v[i]) < 1e6f && v[i] == truncf(v[i]))
      doc_value_add_int(&out, (int64_t)v[i]);
    else
      (void)doc_value_add_float(&out, v[i]);
  }
  doc_text_add(&out, SPFX_STR(")"));
  const char *text = bas_arena_strdup(names->arena, (spfx_str){out.ptr, out.len});
  doc_text_free(&out);
  return text;
}

// ---- Texts with values in them ----

// Where the expression that starts at i ends: at its closing bracket, or at the end of the text.
static size_t end_of_insert(spfx_str text, size_t i) {
  int open = 0;
  for (; i < text.len; i++) {
    char c = text.ptr[i];
    if (c == '"' || c == '\'' || c == '`') {
      for (i++; i < text.len && text.ptr[i] != c; i++)
        if (text.ptr[i] == '\\') i++;
    } else if (c == '{') {
      open++;
    } else if (c == '}' && !open--) {
      return i;
    }
  }
  return text.len;
}

bool sht_read_text(sht_names *names, spfx_str text, sht_value *out) {
  names->problem = names->hint = NULL;
  const char *typed = sht_quote(names->arena, (spfx_str){text.ptr, BAS_MIN(text.len, SHT_MAX_VALUE)}, 0);
  *out = (sht_value){
      .typed = typed, .type = {.kind = SHT_TEXT}, .priority = SHT_WORD_BINDS, .said = SHT_WORD_BINDS};
  if (text.len > SHT_MAX_VALUE) return refuse(names, "Split it in two.", "This text is too long.");
  if (!bas_utf8_valid(text)) return refuse(names, NULL, "This isn't plain text.");
  const char *code = "", *warning = NULL, *warning_hint = NULL;
  char *letters = bas_arena_alloc(names->arena, text.len + 1); // Since the last insert.
  size_t count = 0;
  out->constant = true;
  for (size_t i = 0; i < text.len; i++) {
    char c = text.ptr[i];
    bool twice = i + 1 < text.len && text.ptr[i + 1] == c;
    if (c != '{' || twice) {
      letters[count++] = c;
      if ((c == '{' || c == '}') && twice) i++;
      continue;
    }
    size_t end = end_of_insert(text, i + 1);
    if (end >= text.len)
      return refuse(names, "To show the bracket itself, write {{.", "A { in the text has no } after it.");
    sht_value value;
    if (!sht_read_value(names, SHT_FORM_VALUE, (spfx_str){text.ptr + i + 1, end - i - 1}, &value))
      return false;
    if (value.first)
      return refuse(names, "Store it in a variable first, with the action `set`, and use the variable here.",
                    "`%s` would be called twice here.", value.typed);
    if (!warning) {
      warning = names->problem;
      warning_hint = names->hint;
    }
    // `{{` in a Luau text means something else, and a table would begin like that.
    code = bas_arena_printf(names->arena, *value.code == '{' ? "%s%s{(%s)}" : "%s%s{%s}", code,
                            sht_quote(names->arena, (spfx_str){letters, count}, '`'), value.code);
    count = 0;
    out->constant = false;
    i = end;
  }
  const char *rest = sht_quote(names->arena, (spfx_str){letters, count}, out->constant ? '"' : '`');
  out->code = bas_arena_printf(names->arena, out->constant ? "\"%s%s\"" : "`%s%s`", code, rest);
  names->problem = warning;
  names->hint = warning_hint;
  return true;
}

// ---- Parameters ----

static bool read_expression(sht_names *names, sht_form form, const char *key, const char *raw,
                            sht_value *out) {
  spfx_str text;
  bool truth;
  if (!text_of(names, raw, &text)) {
    const char *plain = number_of(names, raw);
    if (!plain && doc_value_bool(bas_str(raw), &truth)) plain = truth ? "true" : "false";
    if (!plain) plain = vector_of(names, raw);
    if (!plain)
      return refuse(names, "Write it in quotes: \"score + 1\".", "`%s` has to be a value in quotes.", key);
    text = bas_str(plain);
  }
  return sht_read_value(names, form, text, out);
}

static bool read_choice(sht_names *names, const spfx_sheet_param *param, const char *text, sht_value *out) {
  size_t count = 0;
  while (param->choices[count]) count++;
  for (size_t i = 0; i < count; i++)
    if (!strcmp(param->choices[i], text)) {
      out->code = bas_arena_printf(names->arena, "\"%s\"", sht_quote(names->arena, bas_str(text), '"'));
      return true;
    }
  const char *near = !strcmp(text, "=")    ? "=="
                     : !strcmp(text, "!=") ? "~="
                                           : sct_nearest(text, param->choices, count);
  const char *hint = "It can be";
  for (size_t i = 0; i < count && i < 12; i++)
    hint = bas_arena_printf(names->arena, "%s%s `%s`", hint,
                            !i               ? ""
                            : i + 1 == count ? " or"
                                             : ",",
                            param->choices[i]);
  hint = near ? bas_arena_printf(names->arena, "Did you mean `%s`?", near)
              : bas_arena_printf(names->arena, "%s.", hint);
  return refuse(names, hint, "`%s` can't be `%s`.", param->name, sht_cut(names->arena, out->typed, 60));
}

// "@id" or "@id:part", without the hint. NULL if the text doesn't name an asset.
static const char *asset_of(const sht_names *names, const char *text, spfx_ref *ref) {
  if (!spfx_ref_parse(text, ref) || !ref->asset.value || ref->depth) return NULL;
  char whole[SPFX_ID_TEXT_SIZE + sizeof(ref->part) + 4];
  spfx_ref_format(ref, NULL, whole, sizeof(whole));
  return sht_quote(names->arena, bas_str(whole), '"');
}

static bool read_image(sht_names *names, const char *key, const char *text, sht_value *out) {
  spfx_ref ref;
  const char *asset = asset_of(names, text, &ref);
  if (!asset)
    return refuse(names, "Write \"@\" and the ID of an image, or drag one here.",
                  "`%s` has to name an image.", key);
  char id[SPFX_ID_TEXT_SIZE];
  spfx_id_format(ref.part[0] ? spfx_id_derive_name(ref.asset, ref.part) : ref.asset, id);
  sht_name_list_add(names, &names->images,
                    bas_arena_printf(names->arena, "image_%s = spfx.hidden(spfx.image(\"%s\")),", id, asset));
  out->code = bas_arena_printf(names->arena, "self.image_%s", id);
  // People know the file by its name, which is the last part of the hint.
  const char *hint = strchr(out->typed, ' '), *slash = hint ? strrchr(hint, '/') : NULL;
  out->words = slash ? slash + 1 : hint ? hint + 1 : "an image";
  return true;
}

bool sht_read_param(sht_names *names, const spfx_store *store, spfx_at at, const spfx_sheet_param *param,
                    sht_value *out) {
  *out = (sht_value){.typed = "...", .priority = SHT_WORD_BINDS, .said = SHT_WORD_BINDS};
  names->problem = names->hint = NULL;
  const char *raw = spfx_doc_get(store, at, param->name);
  if (!raw) {
    if (!param->optional) return refuse(names, NULL, "`%s` is missing.", param->name);
    // What's acted on is this entity, unless something else is named.
    return !strcmp(param->name, "seconds") || sht_read_value(names, SHT_FORM_VALUE, SPFX_STR("self"), out);
  }
  if (param->kind == SPFX_SHEET_EXPRESSION || param->kind == SPFX_SHEET_TARGET) {
    const char *op = sht_field_text(names, store, at, "op");
    bool truth = op && (!strcmp(op, "test") || !strcmp(op, "wait_until"));
    sht_form form = param->kind == SPFX_SHEET_TARGET ? SHT_FORM_TARGET
                    : truth                          ? SHT_FORM_CONDITION
                    : !strcmp(param->name, "call")   ? SHT_FORM_CALL
                                                     : SHT_FORM_VALUE;
    return read_expression(names, form, param->name, raw, out);
  }
  spfx_str text;
  if (!text_of(names, raw, &text) || strlen(text.ptr) != text.len)
    return refuse(names, NULL, "`%s` has to be a text in quotes.", param->name);
  if (param->kind == SPFX_SHEET_TEXT) return sht_read_text(names, text, out);
  out->typed = sht_quote(names->arena, text, 0);
  if (!text.len) return refuse(names, NULL, "`%s` is empty.", param->name);
  if (text.len > SHT_MAX_VALUE) return refuse(names, NULL, "`%s` is too long.", param->name);
  if (param->kind == SPFX_SHEET_CHOICE) return read_choice(names, param, text.ptr, out);
  if (param->kind == SPFX_SHEET_ASSET) return read_image(names, param->name, text.ptr, out);
  out->code = bas_arena_printf(names->arena, "\"%s\"", sht_quote(names->arena, text, '"'));
  return true;
}

const char *sht_entity_code(sht_names *names, const sht_value *value) {
  if (value->type.kind != SHT_ENTITY && value->type.kind != SHT_ANY) {
    refuse(names, "Write `self`, or a variable that holds an entity.", "`%s` isn't an entity.",
           sht_cut(names->arena, value->typed, 60));
    return NULL;
  }
  if (value->type.maybe)
    return bas_arena_printf(
        names->arena, value->priority < SHT_WORD_BINDS ? "((%s) :: Entity)" : "(%s :: Entity)", value->code);
  return value->priority < SHT_WORD_BINDS ? bas_arena_printf(names->arena, "(%s)", value->code) : value->code;
}

// ---- Variables ----

typedef struct variable_type {
  const char *name;
  sht_kind kind;
  const char *start; // Its Luau if no value is given.
  const char *form;  // How to write a value, if that isn't plain.
} variable_type;

static const variable_type types[] = {
    {"number", SHT_NUMBER, "0", NULL},
    {"bool", SHT_BOOL, "false", "Write true or false."},
    {"text", SHT_TEXT, "\"\"", "Write it in quotes."},
    {"vector", SHT_VECTOR, "vector.zero", "Write it like [1, 2] or [1, 2, 3]."},
    {"color", SHT_COLOR, "color.white", "Write it like \"#ff8800\"."},
    {"entity", SHT_ENTITY, "spfx.entity()", NULL},
    {"image", SHT_ASSET, "spfx.image()", "Write \"@\" and the ID of an image, or drag one here."},
};

static const variable_type *find_type(sht_names *names, const char *variable, const char *word) {
  const char *all[BAS_COUNT(types)];
  for (int i = 0; i < BAS_COUNT(types); i++) {
    if (!strcmp(types[i].name, word)) return &types[i];
    all[i] = types[i].name;
  }
  if (!strcmp(word, "sound") || !strcmp(word, "prefab")) {
    refuse(names, NULL, "Variables can't hold a %s yet.", word);
    return NULL;
  }
  const char *near = sct_nearest(word, all, (size_t)BAS_COUNT(all));
  refuse(names,
         near ? bas_arena_printf(names->arena, "Did you mean `%s`?", near)
              : "It can be number, bool, text, vector, color, entity or image.",
         "`%s` has the unknown type `%s`.", variable,
         sht_cut(names->arena, sht_quote(names->arena, bas_str(word), 0), 60));
  return NULL;
}

static bool is_color(const char *text) {
  size_t length = strlen(text);
  return *text == '#' && (length == 7 || length == 9) &&
         strspn(text + 1, "0123456789abcdefABCDEF") == length - 1;
}

// The value of a variable as Luau, or NULL if it isn't of that kind.
static const char *start_value(sht_names *names, sht_kind kind, bool local, const char *raw) {
  spfx_str text;
  bool truth;
  if (kind == SHT_NUMBER) return number_of(names, raw);
  if (kind == SHT_VECTOR) return vector_of(names, raw);
  if (kind == SHT_BOOL) return doc_value_bool(bas_str(raw), &truth) ? (truth ? "true" : "false") : NULL;
  if (!text_of(names, raw, &text) || strlen(text.ptr) != text.len) return NULL;
  if (kind == SHT_COLOR)
    return is_color(text.ptr) ? bas_arena_printf(names->arena, "color.hex(\"%s\")", text.ptr) : NULL;
  if (kind == SHT_TEXT) {
    const char *quoted = sht_quote(names->arena, text, '"');
    if (local || text.len < SCT_TEXT_SIZE) return bas_arena_printf(names->arena, "\"%s\"", quoted);
    // Room for a little more than it starts with.
    size_t bytes = BAS_MIN(text.len + SCT_TEXT_SIZE, (size_t)SPFX_MAX_COMPONENT_SIZE);
    return bas_arena_printf(names->arena, "spfx.text(\"%s\", %zu)", quoted, bytes);
  }
  spfx_ref ref;
  const char *asset = kind == SHT_ASSET ? asset_of(names, text.ptr, &ref) : NULL;
  return asset ? bas_arena_printf(names->arena, "spfx.image(\"%s\")", asset) : NULL;
}

// Whether the code of a row calls a global of this name, which a variable of the row would hide.
static bool called_by_rows(const sht_names *names, const char *name) {
  static const char *const built_in[] = {"wait",  "wait_until", "print",   "nearest",
                                         "count", "tostring",   "tonumber"};
  for (int i = 0; i < BAS_COUNT(built_in); i++)
    if (!strcmp(built_in[i], name)) return true;
  bool method = false;
  return sht_find_function(names->env->registry, name, &method) && !method;
}

static bool check_name(sht_names *names, const char *name, bool local) {
  if (!name || !*name) return refuse(names, NULL, "A variable has no name.");
  const char *shown = sht_cut(names->arena, sht_quote(names->arena, bas_str(name), 0), 60);
  if (!sct_good_name(name))
    return refuse(names, "Use small letters, digits and _, starting with a letter: jump_height.",
                  "`%s` can't be the name of a variable.", shown);
  const char *reason = sht_taken_name(name);
  if (!reason && local && called_by_rows(names, name))
    reason = "is the name of a function that the actions of a row use";
  return !reason || refuse(names, bas_arena_printf(names->arena, "Call it `my_%s`, for example.", shown),
                           "A variable can't be called `%s`, because that %s.", shown, reason);
}

bool sht_read_variable(sht_names *names, const spfx_store *store, spfx_at at, sht_variable *out,
                       const char **code) {
  names->problem = names->hint = NULL;
  bool local = spfx_doc_parent(store, at).value != 0, truth;
  const char *name = sht_field_text(names, store, at, "name");
  *out = (sht_variable){.name = name, .local = local};
  if (!check_name(names, name, local)) return false;
  const char *word = sht_field_text(names, store, at, "type"), *raw = spfx_doc_get(store, at, "value");
  spfx_str text;
  if (!word && !raw)
    return refuse(names, "Give it a value or a type.", "`%s` has no value to start with.", name);
  if (!word)
    word = text_of(names, raw, &text)             ? "text"
           : doc_value_bool(bas_str(raw), &truth) ? "bool"
           : vector_of(names, raw)                ? "vector"
                                                  : "number";
  const variable_type *type = find_type(names, name, word);
  if (!type) return false;
  if (local && type->kind == SHT_ASSET)
    return refuse(names, "Make it a variable of the sheet.", "A variable of a row can't hold an image.");
  // A script's entity fields can hold nothing too, and their type doesn't say so either.
  const char *start = local && type->kind == SHT_ENTITY ? "nil :: any" : type->start;
  *code = raw ? start_value(names, type->kind, local, raw) : start;
  if (raw && type->kind == SHT_ENTITY)
    return refuse(names, "Leave out its value, and set it in a row or in the inspector.",
                  "`%s` holds an entity, which can't be written here.", name);
  if (!*code) return refuse(names, type->form, "The value of `%s` has to be a %s.", name, type->name);
  out->type = (sht_type){.kind = type->kind,
                         .nobody = !local && type->kind == SHT_ENTITY,
                         .gone = local && type->kind == SHT_ENTITY};
  return true;
}

void sht_declare_around(sht_names *names, const spfx_store *store, spfx_at at) {
  spfx_id owners[SHT_MAX_DEPTH + 2];
  int count = 0;
  for (spfx_id id = at.object; id.value && count <= SHT_MAX_DEPTH;
       id = spfx_doc_parent(store, (spfx_at){at.doc, id}))
    owners[count++] = id;
  owners[count] = (spfx_id){0}; // The sheet itself.
  for (int i = count; i >= 0; i--) {
    spfx_at owner = {at.doc, owners[i]};
    size_t total = spfx_doc_children(store, owner, NULL, 0);
    spfx_id *children = BAS_ARENA_ARRAY(names->arena, spfx_id, total);
    spfx_doc_children(store, owner, children, total);
    for (size_t k = 0; k < total; k++) {
      spfx_at child = {at.doc, children[k]};
      const char *kind = spfx_doc_kind(store, child), *code;
      if (!kind || strcmp(kind, "variable")) continue;
      sht_variable *variable = BAS_ARENA_ARRAY(names->arena, sht_variable, 1);
      if (!sht_read_variable(names, store, child, variable, &code)) continue;
      variable->next = names->variables;
      names->variables = variable;
    }
  }
}
