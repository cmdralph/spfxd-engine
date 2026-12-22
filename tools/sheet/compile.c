// Turns the rows of a sheet into Luau a person can read, and keeps where each line came from.
//
// Rows become lines in the order of the sheet: one callback per kind of trigger, one line per condition or
// action, and above each row its sentence as a comment. Nothing a person typed reaches the text unless
// expression_shim.cpp printed it.
#include "sheet/sheet.h"

#include "document/model.h"

#define MAX_REPORTS   100 // Of one sheet.
#define MAX_LOCALS    100 // Variables a row can see besides the sheet's. Luau allows 200 in a function.
#define MAX_VARIABLES 253 // Of a sheet, as of any script.

typedef enum busy_mode { BUSY_IGNORE, BUSY_RESTART, BUSY_PARALLEL } busy_mode;

typedef struct id_list {
  spfx_id *items;
  size_t count;
} id_list;

typedef struct sheet_row {
  spfx_at at;
  char id[SPFX_ID_TEXT_SIZE];
  sht_op on;
  bool once, waits;
  busy_mode busy;
  id_list variables, conditions, actions;
  struct sheet_row **rows;
  size_t row_count;
} sheet_row;

// A part of the output, put together at the end.
typedef struct output {
  BAS_ARRAY(char) text;
  BAS_ARRAY(sct_line) lines;
} output;

typedef struct compiler {
  const sht_job *job;
  spfx_allocator a;
  bas_arena *arena;
  sht_names names;
  output *out;
  int depth;
  sct_line origin;         // Of the lines being written, without a block.
  const sheet_row *inside; // The row whose sequence the lines are in, or NULL.
  int errors, reports;
  bool too_long;
  bool actions_known; // The names below were read.
  sht_name_list input_actions;
} compiler;

// ---- Problems ----

static void report(compiler *c, spfx_severity severity, const char *code, spfx_id object, const char *hint,
                   const char *format, ...) SPFX_PRINTF(6, 7);
static void report(compiler *c, spfx_severity severity, const char *code, spfx_id object, const char *hint,
                   const char *format, ...) {
  if (severity == SPFX_ERROR) c->errors++;
  if (c->reports++ >= MAX_REPORTS) return;
  va_list args;
  va_start(args, format);
  const char *message = bas_arena_vprintf(c->arena, format, args);
  va_end(args);
  spfx_diag diag = {.severity = severity,
                    .code = code,
                    .hint = hint,
                    .path = c->job->path,
                    .asset = c->job->sheet,
                    .object = object};
  const char *label = c->origin.label;
  bas_report(c->job->diag, diag, "%s%s%s", label ? label : "", label ? ": " : "", message);
}

// Reports what reading a value found, if anything.
static bool take_problem(compiler *c, spfx_id object, bool ok) {
  if (c->names.problem)
    report(c, ok ? SPFX_WARNING : SPFX_ERROR, "sheet.value", object, c->names.hint, "%s", c->names.problem);
  c->names.problem = c->names.hint = NULL;
  return ok;
}

static const char *nearest_hint(compiler *c, const sht_name_list *list, const char *word) {
  const char *near = sht_nearest(list, word);
  return near ? bas_arena_printf(c->arena, "Did you mean `%s`?", near) : NULL;
}

static const char *shown(compiler *c, const char *text) {
  return sht_cut(c->arena, sht_quote(c->arena, bas_str(text), 0), 60);
}

// ---- Output ----

static void put(compiler *c, spfx_id block, const char *format, ...) SPFX_PRINTF(3, 4);
static void put(compiler *c, spfx_id block, const char *format, ...) {
  output *out = c->out;
  if (out->lines.count >= (int)SPFX_SCRIPT_MAX_LINES || out->text.count > (int)SCT_MAX_SOURCE) {
    c->too_long = true;
    return;
  }
  bas_arena_mark mark = bas_arena_save(c->arena);
  va_list args;
  va_start(args, format);
  const char *line = bas_arena_vprintf(c->arena, format, args);
  va_end(args);
  int length = (int)strlen(line), indent = length ? c->depth * 4 : 0;
  BAS_RESERVE(c->a, &out->text, out->text.count + indent + length + 1);
  char *at = out->text.items + out->text.count;
  memset(at, ' ', (size_t)indent);
  memcpy(at + indent, line, (size_t)length);
  at[indent + length] = '\n';
  out->text.count += indent + length + 1;
  bas_arena_restore(c->arena, mark);
  sct_line origin = c->origin;
  origin.block = block;
  BAS_PUSH(c->a, &out->lines, origin);
}

// A line that begins with a bracket would be taken for a call of what the line before it ends with.
static void put_statement(compiler *c, spfx_id block, const char *code) {
  put(c, block, *code == '(' ? "do %s end" : "%s", code);
}

static void output_free(compiler *c, output *out) {
  BAS_ARRAY_FREE(c->a, &out->text);
  BAS_ARRAY_FREE(c->a, &out->lines);
}

static void append(compiler *c, output *to, const output *from) {
  BAS_RESERVE(c->a, &to->text, to->text.count + from->text.count);
  if (from->text.count) memcpy(to->text.items + to->text.count, from->text.items, (size_t)from->text.count);
  to->text.count += from->text.count;
  for (int i = 0; i < from->lines.count; i++) BAS_PUSH(c->a, &to->lines, from->lines.items[i]);
}

// ---- Reading the rows ----

static id_list children_of(compiler *c, spfx_at at) {
  id_list list = {.count = spfx_doc_children(c->job->store, at, NULL, 0)};
  list.items = BAS_ARENA_ARRAY(c->arena, spfx_id, list.count);
  spfx_doc_children(c->job->store, at, list.items, list.count);
  return list;
}

static id_list of_kind(compiler *c, const id_list *all, const char *wanted) {
  id_list list = {.items = BAS_ARENA_ARRAY(c->arena, spfx_id, all->count)};
  for (size_t i = 0; i < all->count; i++) {
    const char *kind = spfx_doc_kind(c->job->store, (spfx_at){c->job->sheet, all->items[i]});
    if (kind && !strcmp(kind, wanted)) list.items[list.count++] = all->items[i];
  }
  return list;
}

// Refuses a setting nobody would act on: a sheet that ignores part of a row does something else than it says.
static void check_keys(compiler *c, spfx_at at, const char *what, const char *const *known,
                       const spfx_sheet_verb *verb) {
  size_t count = spfx_doc_keys(c->job->store, at, NULL, 0);
  const char **keys = BAS_ARENA_ARRAY(c->arena, const char *, count);
  spfx_doc_keys(c->job->store, at, keys, count);
  sht_name_list all = {0};
  for (; *known; known++) sht_name_list_add(&c->names, &all, *known);
  for (size_t i = 0; verb && i < verb->param_count; i++)
    sht_name_list_add(&c->names, &all, verb->params[i].name);
  for (size_t i = 0; i < count; i++) {
    if (!strcmp(keys[i], "parent") || sht_name_list_has(&all, keys[i])) continue;
    static const char *const later[] = {"with_tag", "as",   "where",  "loop",
                                        "ease",     "wait", "params", "returns"};
    bool not_yet = false;
    for (int k = 0; k < BAS_COUNT(later); k++) not_yet = not_yet || !strcmp(later[k], keys[i]);
    if (not_yet)
      report(c, SPFX_ERROR, "sheet.not-yet", at.object, "Remove it for now.", "Sheets can't use `%s` yet.",
             keys[i]);
    else
      report(c, SPFX_ERROR, "sheet.unknown-word", at.object, nearest_hint(c, &all, keys[i]),
             "%s has no setting `%s`.", what, shown(c, keys[i]));
  }
  BAS_ARRAY_FREE(c->a, &all);
}

static const char *const variable_keys[] = {"name", "type", "value", "show", NULL};

// Finds the word of a trigger, condition or action. NULL, reported, if there's none like that.
static const sht_verb *find_word(compiler *c, spfx_at at, spfx_sheet_role role, const char *key) {
  static const char *const names[] = {"trigger", "condition", "action"};
  const char *word = sht_field_text(&c->names, c->job->store, at, key), *hint = NULL;
  if (!word && spfx_doc_get(c->job->store, at, key)) word = "";
  if (!word && role == SPFX_SHEET_TRIGGER) return sht_find_verb(c->job->env, role, "");
  const sht_verb *verb = word && *word ? sht_find_verb(c->job->env, role, word) : NULL;
  if (verb) return verb;
  if (!word || !*word) {
    report(c, SPFX_ERROR, "sheet.unknown-word", at.object, NULL, "`%s` of a %s has to name what it is.", key,
           names[role]);
  } else if (sht_later_word(role, word, &hint)) {
    report(c, SPFX_ERROR, "sheet.not-yet", at.object, hint, "Sheets can't use `%s` yet.", word);
  } else {
    sht_name_list all = {0};
    sht_ops(c->job->env, role, &c->names, &all);
    report(c, SPFX_ERROR, "sheet.unknown-word", at.object, nearest_hint(c, &all, word),
           "There's no %s called `%s`.", names[role], shown(c, word));
    BAS_ARRAY_FREE(c->a, &all);
  }
  return NULL;
}

static bool waits(compiler *c, const id_list *actions) {
  for (size_t i = 0; i < actions->count; i++) {
    const char *op =
        sht_field_text(&c->names, c->job->store, (spfx_at){c->job->sheet, actions->items[i]}, "op");
    if (op && (!strcmp(op, "wait") || !strcmp(op, "wait_until"))) return true;
  }
  return false;
}

static busy_mode read_busy(compiler *c, const sheet_row *row) {
  static const char *const modes[] = {"ignore", "restart", "parallel"};
  if (!spfx_doc_get(c->job->store, row->at, "busy")) return BUSY_IGNORE;
  const char *word = sht_field_text(&c->names, c->job->store, row->at, "busy");
  for (int i = 0; word && i < BAS_COUNT(modes); i++)
    if (!strcmp(word, modes[i])) return (busy_mode)i;
  report(c, SPFX_ERROR, "sheet.unknown-word", row->at.object, "It can be `ignore`, `restart` or `parallel`.",
         "`busy` can't be `%s`.", word ? shown(c, word) : "that");
  return BUSY_IGNORE;
}

static sheet_row *read_row(compiler *c, spfx_id id, int depth) {
  sheet_row *row = BAS_ARENA_ARRAY(c->arena, sheet_row, 1);
  row->at = (spfx_at){c->job->sheet, id};
  spfx_id_format(id, row->id);
  id_list all = children_of(c, row->at);
  row->variables = of_kind(c, &all, "variable");
  row->conditions = of_kind(c, &all, "if");
  row->actions = of_kind(c, &all, "do");
  row->waits = waits(c, &row->actions);
  spfx_doc_get_bool(c->job->store, row->at, "once", &row->once);
  for (size_t i = 0; i < row->variables.count; i++) {
    const char *name =
        sht_field_text(&c->names, c->job->store, (spfx_at){c->job->sheet, row->variables.items[i]}, "name");
    if (name) sht_name_list_add(&c->names, &c->names.row_variables, name);
  }
  id_list inner = of_kind(c, &all, "row");
  if (inner.count && depth >= SHT_MAX_DEPTH) {
    report(c, SPFX_ERROR, "sheet.structure", id, "Move some of them out.",
           "Rows can't be more than %d deep inside each other.", SHT_MAX_DEPTH);
    return row;
  }
  row->rows = BAS_ARENA_ARRAY(c->arena, sheet_row *, inner.count);
  for (size_t i = 0; i < inner.count; i++)
    row->rows[row->row_count++] = read_row(c, inner.items[i], depth + 1);
  return row;
}

// Everything about a row that doesn't depend on where it stands. Its sentence is in c->origin by now.
static void check_row(compiler *c, sheet_row *row) {
  static const char *const known[] = {"on", "once", "busy", NULL};
  const sht_verb *verb = find_word(c, row->at, SPFX_SHEET_TRIGGER, "on");
  row->on = verb ? verb->op : SHT_OP_ALWAYS;
  row->busy = read_busy(c, row);
  if (verb) check_keys(c, row->at, "This row", known, &verb->verb);
}

// ---- The sentence of the row being compiled ----

static sct_line enter(compiler *c, spfx_at at) {
  sct_line before = c->origin;
  const char *label = sht_sentence(&c->names, c->job->env, c->job->store, at, true);
  c->origin = (sct_line){.row = at.object, .label = sht_cut(c->arena, label, SHT_MAX_LABEL)};
  return before;
}

static void put_comment(compiler *c, const sheet_row *row) {
  const char *text = sht_sentence(&c->names, c->job->env, c->job->store, row->at, false);
  put(c, (spfx_id){0}, "-- [%s] %s", row->id, sht_cut(c->arena, text, SHT_MAX_LABEL));
}

// ---- Conditions ----

static bool read_params(compiler *c, spfx_at at, const sht_verb *verb, sht_value values[SHT_MAX_PARAMS]) {
  bool ok = true;
  for (size_t i = 0; i < verb->verb.param_count; i++) {
    bool good = sht_read_param(&c->names, c->job->store, at, &verb->verb.params[i], &values[i]);
    ok = take_problem(c, at.object, good) && ok;
  }
  return ok;
}

// The code of a value in a place that binds this strongly.
static const char *held(compiler *c, const sht_value *value, int binds) {
  return value->priority <= binds ? bas_arena_printf(c->arena, "(%s)", value->code) : value->code;
}

// "self.entity:move(vector.create(1, 0))"
static const char *function_code(compiler *c, spfx_at at, const sht_verb *verb, const sht_value *values) {
  const char *code = verb->verb.op;
  if (verb->method) {
    const char *entity = sht_entity_code(&c->names, &values[0]);
    if (!take_problem(c, at.object, entity != NULL)) return NULL;
    code = bas_arena_printf(c->arena, "%s:%s", entity, verb->verb.op);
  }
  code = bas_arena_printf(c->arena, "%s(", code);
  for (size_t i = verb->method; i < verb->verb.param_count; i++) {
    const sht_value *value = &values[i];
    const char *cast = verb->params[i] == SPFX_KIND_ENTITY && value->type.maybe ? " :: Entity" : "";
    code = bas_arena_printf(c->arena, "%s%s%s%s", code, i > verb->method ? ", " : "",
                            *cast ? held(c, value, SHT_WORD_BINDS - 1) : value->code, cast);
  }
  return bas_arena_printf(c->arena, "%s)", code);
}

static void check_input(compiler *c, spfx_at at, const char *name) {
  if (c->job->others_unsure) return; // The project's settings may not be loaded.
  if (!c->actions_known) {
    c->actions_known = true;
    size_t count = spfx_store_documents(c->job->store, NULL, 0);
    spfx_id *documents = BAS_ARENA_ARRAY(c->arena, spfx_id, count);
    spfx_store_documents(c->job->store, documents, count);
    for (size_t i = 0; i < count; i++) {
      const char *type = spfx_store_type(c->job->store, documents[i]);
      if (!type || strcmp(type, "project")) continue;
      id_list all = children_of(c, (spfx_at){.doc = documents[i]});
      for (size_t k = 0; k < all.count; k++) {
        const char *action =
            sht_field_text(&c->names, c->job->store, (spfx_at){documents[i], all.items[k]}, "name");
        if (action) sht_name_list_add(&c->names, &c->input_actions, action);
      }
    }
  }
  if (!c->input_actions.count || sht_name_list_has(&c->input_actions, name)) return;
  const char *hint = nearest_hint(c, &c->input_actions, name);
  report(c, SPFX_WARNING, "sheet.unknown-input", at.object,
         hint ? hint : "Add it to the input actions of the project.", "The project has no input action `%s`.",
         shown(c, name));
}

// One condition as Luau that can stand beside `and`. NULL, reported, if anything is wrong.
static const char *condition_code(compiler *c, spfx_id id, bool alone) {
  static const char *const known[] = {"op", "not", NULL};
  spfx_at at = {c->job->sheet, id};
  const sht_verb *verb = find_word(c, at, SPFX_SHEET_CONDITION, "op");
  if (!verb) return NULL;
  check_keys(c, at, "This condition", known, &verb->verb);
  sht_value v[SHT_MAX_PARAMS];
  if (!read_params(c, at, verb, v)) return NULL;
  bool not = false;
  spfx_doc_get_bool(c->job->store, at, "not", &not);
  const char *code = NULL;
  int priority = SHT_WORD_BINDS;
  switch (verb->op) {
  case SHT_OP_COMPARE: {
    char is[3] = {v[1].code[1], v[1].code[2] == '"' ? 0 : v[1].code[2], 0};
    if (not && is[1] == '=' && (is[0] == '=' || is[0] == '~')) {
      is[0] = is[0] == '=' ? '~' : '=';
      not = false;
    }
    code = bas_arena_printf(c->arena, "%s %s %s", held(c, &v[0], SHT_COMPARE_BINDS), is,
                            held(c, &v[2], SHT_COMPARE_BINDS));
    priority = SHT_COMPARE_BINDS;
    break;
  }
  case SHT_OP_TEST:
    code = v[0].code;
    priority = v[0].priority;
    break;
  case SHT_OP_PRESSED:
  case SHT_OP_HELD:
  case SHT_OP_RELEASED: {
    const char *function = verb->op == SHT_OP_PRESSED ? "pressed"
                           : verb->op == SHT_OP_HELD  ? "held"
                                                      : "released";
    check_input(c, at, sht_field_text(&c->names, c->job->store, at, "action"));
    code = bas_arena_printf(c->arena, "input.%s(%s)", function, v[0].code);
    break;
  }
  case SHT_OP_HAS: {
    const char *entity = sht_entity_code(&c->names, &v[0]);
    if (!take_problem(c, id, entity != NULL)) return NULL;
    code = bas_arena_printf(c->arena, "%s:has(%s)", entity, v[1].code);
    break;
  }
  default: code = function_code(c, at, verb, v); break;
  }
  if (!code) return NULL;
  if (not) return bas_arena_printf(c->arena, priority < SHT_NOT_BINDS ? "not (%s)" : "not %s", code);
  return !alone && priority < SHT_AND_BINDS ? bas_arena_printf(c->arena, "(%s)", code) : code;
}

// "if a" and "    and b then", one line for each condition.
static void put_conditions(compiler *c, const sheet_row *row, const char *keyword) {
  for (size_t i = 0; i < row->conditions.count; i++) {
    bool last = i + 1 == row->conditions.count;
    const char *code = condition_code(c, row->conditions.items[i], row->conditions.count == 1);
    c->depth += i > 0;
    put(c, row->conditions.items[i], "%s %s%s", i ? "and" : keyword, code ? code : "false",
        last ? " then" : "");
    c->depth -= i > 0;
  }
}

// ---- Actions ----

// A value to store in a place of this type.
static const char *stored(compiler *c, const sht_value *target, const sht_value *value) {
  if (target->type.kind != SHT_ENTITY || target->type.maybe || !value->type.maybe) return value->code;
  // The world keeps "no entity" where the script has nothing.
  return bas_arena_printf(c->arena, "%s :: %s", held(c, value, SHT_WORD_BINDS - 1),
                          value->type.kind == SHT_NIL ? "any" : "Entity");
}

static const char *assignment(compiler *c, sht_op op, const sht_value *target, const sht_value *value) {
  const char *operator = op == SHT_OP_SUBTRACT ? "-" : target->type.kind == SHT_TEXT ? ".." : "+";
  if (target->owner) {
    const char *now = target->code, *next;
    if (op == SHT_OP_SET)
      next = value->code;
    else if (op == SHT_OP_TOGGLE)
      next = bas_arena_printf(c->arena, "not %s", now);
    else
      next = bas_arena_printf(c->arena, "%s %s %s", now, operator, held(c, value, SHT_ADD_BINDS));
    return bas_arena_printf(c->arena, "%s:set(\"%s\", %s)", target->owner, target->field, next);
  }
  if (op == SHT_OP_SET) return bas_arena_printf(c->arena, "%s = %s", target->code, stored(c, target, value));
  if (op == SHT_OP_TOGGLE) return bas_arena_printf(c->arena, "%s = not %s", target->code, target->code);
  return bas_arena_printf(c->arena, "%s %s= %s", target->code, operator, value->code);
}

static const sheet_row *find_row(sheet_row *const *rows, size_t count, spfx_id id) {
  for (size_t i = 0; i < count; i++) {
    if (rows[i]->at.object.value == id.value) return rows[i];
    const sheet_row *inner = find_row(rows[i]->rows, rows[i]->row_count, id);
    if (inner) return inner;
  }
  return NULL;
}

typedef struct sheet {
  sheet_row **rows;
  size_t row_count;
} sheet;

static void put_stop(compiler *c, const sheet *sheet, spfx_at at, bool last) {
  spfx_ref ref;
  bool ok = spfx_doc_get_ref(c->job->store, at, "row", &ref) && ref.depth == 1 && !ref.asset.value;
  const sheet_row *row = ok ? find_row(sheet->rows, sheet->row_count, ref.object[0]) : NULL;
  if (!row) {
    report(c, SPFX_ERROR, "sheet.value", at.object, "Choose a row of this sheet.",
           ok ? "The row to stop isn't in this sheet any more." : "`row` has to refer to a row.");
  } else if (!row->waits) {
    report(c, SPFX_ERROR, "sheet.value", at.object,
           "Only a row with `wait` or `wait_until` goes on for a while.",
           "The row to stop never waits, so there's nothing to stop.");
  } else if (row == c->inside) {
    // Anything after a `return` has to be outside its block.
    put(c, at.object, last ? "return" : "do return end");
  } else if (row->busy == BUSY_PARALLEL) {
    report(c, SPFX_ERROR, "sheet.value", at.object, "Give that row another `busy`, or let it stop itself.",
           "The row to stop can run several times at once, so it isn't clear which one is meant.");
  } else {
    put(c, at.object, "self:stop(\"%s\")", row->id);
  }
}

static void put_action(compiler *c, const sheet *sheet, spfx_id id, bool last) {
  static const char *const known[] = {"op", NULL};
  spfx_at at = {c->job->sheet, id};
  const sht_verb *verb = find_word(c, at, SPFX_SHEET_ACTION, "op");
  if (!verb) return;
  check_keys(c, at, "This action", known, &verb->verb);
  if (verb->op == SHT_OP_STOP) {
    put_stop(c, sheet, at, last);
    return;
  }
  sht_value v[SHT_MAX_PARAMS];
  if (!read_params(c, at, verb, v)) return;
  const char *code = NULL;
  switch (verb->op) {
  case SHT_OP_SET:
  case SHT_OP_ADD:
  case SHT_OP_SUBTRACT: code = assignment(c, verb->op, &v[0], &v[1]); break;
  case SHT_OP_TOGGLE: code = assignment(c, verb->op, &v[0], NULL); break;
  case SHT_OP_DESTROY:
    code = sht_entity_code(&c->names, &v[0]);
    if (!take_problem(c, id, code != NULL)) return;
    code = bas_arena_printf(c->arena, "%s:despawn()", code);
    break;
  case SHT_OP_WAIT: code = bas_arena_printf(c->arena, "wait(%s)", v[0].code ? v[0].code : ""); break;
  case SHT_OP_WAIT_UNTIL:
    code = bas_arena_printf(c->arena, "wait_until(function() return %s end)", v[0].code);
    break;
  case SHT_OP_LOG: code = bas_arena_printf(c->arena, "print(%s)", v[0].code); break;
  case SHT_OP_SCRIPT: code = v[0].code; break;
  default: code = function_code(c, at, verb, v); break;
  }
  if (code) put_statement(c, id, code);
}

// ---- Rows ----

static void put_rows(compiler *c, const sheet *sheet, sheet_row *const *rows, size_t count, bool top);

static void put_locals(compiler *c, const sheet_row *row) {
  int others = 0;
  for (const sht_variable *v = c->names.variables; v && v->local; v = v->next) others++;
  for (size_t i = 0; i < row->variables.count; i++) {
    spfx_at at = {c->job->sheet, row->variables.items[i]};
    sht_variable *variable = BAS_ARENA_ARRAY(c->arena, sht_variable, 1);
    const char *code;
    if (others + (int)i >= MAX_LOCALS) {
      report(c, SPFX_ERROR, "sheet.structure", at.object, "Make some of them variables of the sheet.",
             "A row can't use more than %d variables of its own.", MAX_LOCALS);
      return;
    }
    check_keys(c, at, "A variable", variable_keys, NULL);
    if (!take_problem(c, at.object, sht_read_variable(&c->names, c->job->store, at, variable, &code)))
      continue;
    bool twice = false;
    for (const sht_variable *v = c->names.variables; v; v = v->next)
      twice = twice || !strcmp(v->name, variable->name);
    if (twice)
      report(c, SPFX_ERROR, "sheet.name", at.object, "Rename or remove one of them.",
             "There are two variables called `%s` here.", variable->name);
    put(c, at.object, "local %s%s = %s", variable->name, variable->type.kind == SHT_ENTITY ? ": Entity" : "",
        code);
    variable->next = c->names.variables;
    c->names.variables = variable;
  }
}

static void put_body(compiler *c, const sheet *sheet, const sheet_row *row) {
  const sht_variable *variables = c->names.variables;
  const sheet_row *inside = c->inside;
  int depth = c->depth;
  const spfx_id none = {0};
  if (row->once) {
    put(c, none, "if not self.once_%s then", row->id);
    c->depth++;
    put(c, none, "self.once_%s = true", row->id);
  }
  if (row->waits) {
    if (row->busy == BUSY_RESTART) put(c, none, "self:stop(\"%s\")", row->id);
    if (row->busy == BUSY_PARALLEL)
      put(c, none, "self:run(function()");
    else
      put(c, none, "self:run_once(\"%s\", function()", row->id);
    c->depth++;
    c->inside = row;
  }
  // Without a block of their own the names would stay known to the rows below.
  bool has_block = row->once || row->waits || row->conditions.count || row->on == SHT_OP_ELSE;
  bool block = row->variables.count && !has_block;
  if (block) put(c, none, "do"), c->depth++;
  put_locals(c, row);
  for (size_t i = 0; i < row->actions.count; i++)
    put_action(c, sheet, row->actions.items[i],
               i + 1 == row->actions.count && !row->row_count && (has_block || block));
  put_rows(c, sheet, row->rows, row->row_count, false);
  if (block) c->depth--, put(c, none, "end");
  if (row->waits) c->depth--, put(c, none, "end)");
  if (row->once) c->depth--, put(c, none, "end");
  BAS_ASSERT(c->depth == depth, "every block of a row is closed");
  c->depth = depth;
  c->inside = inside;
  c->names.variables = variables;
}

// A row with the rows below it that say "otherwise". commented: the first one's sentence is already there.
static void put_chain(compiler *c, const sheet *sheet, sheet_row *const *rows, size_t count, bool commented) {
  const spfx_id none = {0};
  for (size_t i = 0; i < count; i++) {
    sct_line before = enter(c, rows[i]->at);
    if (i || !commented) put_comment(c, rows[i]);
    if (!rows[0]->conditions.count) {
      put_body(c, sheet, rows[i]);
    } else {
      if (rows[i]->conditions.count)
        put_conditions(c, rows[i], i ? "elseif" : "if");
      else
        put(c, none, "else");
      c->depth++;
      put_body(c, sheet, rows[i]);
      c->depth--;
      if (i + 1 == count) put(c, none, "end");
    }
    c->origin = before;
  }
}

static bool above_zero(const sht_value *value) {
  float number;
  if (value->type.kind != SHT_NUMBER || *value->code == '-') return false;
  // A form that only Luau has, such as 1e-3 with an underscore, is left to the running game.
  return !doc_value_floats(bas_str(value->code), &number, 1) || number > 0;
}

// A row that runs on an interval counts the time itself. It fires in the tick nearest to the right moment,
// and what is left over counts for the next time, so it neither drifts nor depends on the tick rate.
static void put_every(compiler *c, const sheet *sheet, sheet_row *const *rows, size_t count) {
  const spfx_id none = {0};
  const sheet_row *row = rows[0];
  sct_line before = enter(c, row->at);
  const sht_verb *verb = sht_find_verb(c->job->env, SPFX_SHEET_TRIGGER, "every");
  sht_value seconds;
  bool ok = sht_read_param(&c->names, c->job->store, row->at, &verb->verb.params[0], &seconds);
  if (!take_problem(c, row->at.object, ok)) {
    seconds.code = "0";
    seconds.priority = SHT_WORD_BINDS;
  } else if (seconds.constant && !above_zero(&seconds)) {
    report(c, SPFX_ERROR, "sheet.value", row->at.object, "For a row that always runs, leave out `on`.",
           "`seconds` has to be a number above 0.");
  }
  put_comment(c, row);
  put(c, none, "self.every_%s += dt", row->id);
  put(c, none, "if self.every_%s + dt / 2 >= %s then", row->id, held(c, &seconds, SHT_COMPARE_BINDS));
  c->depth++;
  put(c, none, "self.every_%s = math.min(self.every_%s - %s, dt)", row->id, row->id,
      held(c, &seconds, SHT_ADD_BINDS));
  sct_line here = c->origin;
  c->origin = before;
  put_chain(c, sheet, rows, count, true);
  c->origin = here;
  c->depth--;
  put(c, none, "end");
  c->origin = before;
}

// Checks where a row stands, and gives how many rows below it belong to it.
static size_t chain_length(compiler *c, sheet_row *const *rows, size_t count, bool top) {
  for (size_t i = 0; i < count; i++) {
    sct_line before = enter(c, rows[i]->at);
    check_row(c, rows[i]);
    bool otherwise = rows[i]->on == SHT_OP_ELSE;
    bool ends = i && !otherwise;
    if (!i && otherwise)
      report(c, SPFX_ERROR, "sheet.structure", rows[i]->at.object,
             "Put it right below the row it belongs to.", "There's no row above it that could have failed.");
    if (i && otherwise && !rows[i - 1]->conditions.count)
      report(c, SPFX_ERROR, "sheet.structure", rows[i]->at.object, "Add a condition to the row above.",
             "The row above has no conditions, so there's no otherwise.");
    if (!i && !top && !otherwise && rows[i]->on != SHT_OP_ALWAYS)
      report(c, SPFX_ERROR, "sheet.structure", rows[i]->at.object,
             "Remove its `on`, or move it out of the row.",
             "A row inside another one runs when that one does, so it can't have a trigger of its own.");
    c->origin = before;
    if (ends) return i;
  }
  return count;
}

static void put_rows(compiler *c, const sheet *sheet, sheet_row *const *rows, size_t count, bool top) {
  for (size_t i = 0; i < count;) {
    size_t length = chain_length(c, rows + i, count - i, top);
    if (top && rows[i]->on == SHT_OP_EVERY)
      put_every(c, sheet, rows + i, length);
    else
      put_chain(c, sheet, rows + i, length, false);
    i += length;
  }
}

// ---- The whole file ----

static bool read_variables(compiler *c, const id_list *variables, output *out) {
  c->out = out;
  c->depth = 1;
  if (variables->count > MAX_VARIABLES) {
    report(c, SPFX_ERROR, "sheet.structure", variables->items[MAX_VARIABLES], "Split the sheet in two.",
           "A sheet can have at most %d variables.", MAX_VARIABLES);
    return false;
  }
  for (size_t i = 0; i < variables->count; i++) {
    spfx_at at = {c->job->sheet, variables->items[i]};
    sht_variable *variable = BAS_ARENA_ARRAY(c->arena, sht_variable, 1);
    const char *code;
    sct_line before = enter(c, at);
    check_keys(c, at, "A variable", variable_keys, NULL);
    if (take_problem(c, at.object, sht_read_variable(&c->names, c->job->store, at, variable, &code))) {
      bool show = true, twice = false;
      spfx_doc_get_bool(c->job->store, at, "show", &show);
      for (const sht_variable *v = c->names.variables; v; v = v->next)
        twice = twice || !strcmp(v->name, variable->name);
      if (twice)
        report(c, SPFX_ERROR, "sheet.name", at.object, "Rename or remove one of them.",
               "There are two variables called `%s`.", variable->name);
      put(c, (spfx_id){0}, show ? "%s = %s," : "%s = spfx.hidden(%s),", variable->name, code);
      variable->next = c->names.variables;
      c->names.variables = variable;
    }
    c->origin = before;
  }
  return true;
}

// The fields that `once` and `every` need, in the order of the rows.
static void put_hidden_fields(compiler *c, sheet_row *const *rows, size_t count) {
  for (size_t i = 0; i < count; i++) {
    sct_line before = c->origin;
    c->origin = (sct_line){.row = rows[i]->at.object};
    if (rows[i]->on == SHT_OP_EVERY) put(c, (spfx_id){0}, "every_%s = spfx.hidden(0),", rows[i]->id);
    if (rows[i]->once) put(c, (spfx_id){0}, "once_%s = spfx.hidden(false),", rows[i]->id);
    c->origin = before;
    put_hidden_fields(c, rows[i]->rows, rows[i]->row_count);
  }
}

static void put_callback(compiler *c, const sheet *sheet, bool start, output *out) {
  sheet_row **rows = BAS_ARENA_ARRAY(c->arena, sheet_row *, sheet->row_count);
  size_t count = 0;
  bool take = false;
  for (size_t i = 0; i < sheet->row_count; i++) {
    const char *on = sht_field_text(&c->names, c->job->store, sheet->rows[i]->at, "on");
    // An "otherwise" goes where the row above it went.
    if (!i || !on || strcmp(on, "else")) take = (on && !strcmp(on, "start")) == start;
    if (take) rows[count++] = sheet->rows[i];
  }
  if (!count) return;
  const spfx_id none = {0};
  c->out = out;
  c->depth = 0;
  c->names.has_dt = !start;
  put(c, none, "%s", "");
  put(c, none, start ? "function Sheet.start(self: Self)" : "function Sheet.tick(self: Self, dt: number)");
  c->depth = 1;
  put_rows(c, sheet, rows, count, true);
  c->depth = 0;
  put(c, none, "end");
}

static void put_whole_file(compiler *c, const sheet *sheet, const id_list *variables, output *whole) {
  output fields = {0}, body = {0};
  const spfx_id none = {0};
  if (read_variables(c, variables, &fields)) {
    put_callback(c, sheet, true, &body);
    put_callback(c, sheet, false, &body);
  }
  c->out = &fields;
  c->depth = 1;
  put_hidden_fields(c, sheet->rows, sheet->row_count);
  for (int i = 0; i < c->names.needs.count; i++)
    put(c, none, "%s = spfx.need.%s,", c->names.needs.items[i], c->names.needs.items[i]);
  for (int i = 0; i < c->names.images.count; i++) put(c, none, "%s", c->names.images.items[i]);

  c->out = whole;
  c->depth = 0;
  char id[SPFX_ID_TEXT_SIZE];
  spfx_id_format(c->job->sheet, id);
  const char *slash = strrchr(c->job->path, '/'), *file = slash ? slash + 1 : c->job->path;
  put(c, none, "-- spfx:id %s", id);
  put(c, none, "--!strict");
  put(c, none, "-- Compiled from %s. Change the sheet; this file is rebuilt.",
      sht_quote(c->arena, bas_str(file), 0));
  put(c, none, "%s", "");
  put(c, none, fields.lines.count ? "local fields = spfx.fields({" : "local fields = spfx.fields({})");
  append(c, whole, &fields);
  if (fields.lines.count) put(c, none, "})");
  put(c, none, "type Self = typeof(fields)");
  put(c, none, "%s", "");
  put(c, none, "local Sheet = { fields = fields }");
  append(c, whole, &body);
  put(c, none, "%s", "");
  put(c, none, "return Sheet");
  if (whole->lines.count > (int)SPFX_SCRIPT_MAX_LINES || whole->text.count > (int)SCT_MAX_SOURCE)
    c->too_long = true;
  output_free(c, &fields);
  output_free(c, &body);
}

static bool check_document(compiler *c) {
  const char *type = spfx_store_type(c->job->store, c->job->sheet);
  if (!type || strcmp(type, "sheet")) {
    report(c, SPFX_ERROR, "sheet.unknown", (spfx_id){0}, NULL, "There's no event sheet with this ID.");
    return false;
  }
  spfx_doc_state state = spfx_store_state(c->job->store, c->job->sheet);
  if (state != SPFX_DOC_DAMAGED && state != SPFX_DOC_NEWER) return true;
  report(c, SPFX_ERROR, "sheet.unreadable", (spfx_id){0},
         state == SPFX_DOC_NEWER ? "Update the engine to use it."
                                 : "Repair the file, or bring back an older one.",
         state == SPFX_DOC_NEWER ? "This sheet was saved by a newer version of the engine."
                                 : "This sheet's file is damaged, so it can't be compiled.");
  return false;
}

// Generates the Luau of the job's sheet. False, reported, if anything is wrong.
static bool generate(compiler *c, output *whole) {
  if (!check_document(c)) return false;
  id_list all = children_of(c, (spfx_at){.doc = c->job->sheet});
  id_list variables = of_kind(c, &all, "variable"), rows = of_kind(c, &all, "row");
  for (int k = 0; k < 2; k++) {
    id_list loose = of_kind(c, &all, k ? "do" : "if");
    for (size_t i = 0; i < loose.count; i++)
      report(c, SPFX_ERROR, "sheet.structure", loose.items[i], "Move it into a row, or remove it.",
             "%s belongs to no row.", k ? "An action" : "A condition");
  }
  sheet sheet = {.rows = BAS_ARENA_ARRAY(c->arena, sheet_row *, rows.count)};
  for (size_t i = 0; i < rows.count; i++) sheet.rows[sheet.row_count++] = read_row(c, rows.items[i], 1);
  put_whole_file(c, &sheet, &variables, whole);
  if (c->too_long)
    report(c, SPFX_ERROR, "sheet.too-long", (spfx_id){0}, "Split it in two.", "This sheet is too long.");
  return !c->errors;
}

static void compiler_open(compiler *c, const sht_job *job, bas_arena *arena) {
  bas_arena_init(arena, job->env->allocator, 0);
  *c = (compiler){.job = job, .a = job->env->allocator, .arena = arena};
  sht_names_open(&c->names, job->env, job->store, job->sheet, arena);
  c->names.others_unsure = c->names.others_unsure || job->others_unsure;
}

static void compiler_close(compiler *c) {
  BAS_ARRAY_FREE(c->a, &c->input_actions);
  sht_names_free(&c->names);
  bas_arena_free(c->arena);
}

static bool give(const sht_job *job, const output *whole) {
  if (!spfx_script_env_set_file(job->env, job->sheet, job->path, whole->text.items,
                                (size_t)whole->text.count))
    return false;
  sct_env_set_lines(job->env, job->sheet, whole->lines.items, (size_t)whole->lines.count);
  return true;
}

// What Luau says about a generated line is about the row it came from.
typedef struct line_sink {
  const sht_job *job;
  const output *whole;
} line_sink;

static void report_line(void *user, const spfx_diag *diag) {
  const line_sink *sink = user;
  spfx_diag moved = *diag;
  const char *label = NULL;
  if (diag->line >= 1 && diag->line <= sink->whole->lines.count) {
    const sct_line *line = &sink->whole->lines.items[diag->line - 1];
    moved.object = line->block.value ? line->block : line->row;
    label = line->label;
  }
  moved.line = moved.column = 0;
  bas_report(sink->job->diag, moved, "%s%s%s", label ? label : "", label ? ": " : "", diag->message);
}

bool sht_compile(const sht_job *job, spfx_bytes *luau, spfx_bytes *payload) {
  *luau = *payload = (spfx_bytes){0};
  bas_arena arena;
  compiler c;
  compiler_open(&c, job, &arena);
  output whole = {0};
  if (generate(&c, &whole)) {
    line_sink sink = {job, &whole};
    const sct_build build = {
        .source = {job->sheet, job->path, {whole.text.items, (size_t)whole.text.count}},
        .names = sct_env_names(job->env, &arena),
        .allocator = c.a,
        .diag = {report_line, &sink},
        .strip = job->strip,
        .sheet = true,
        .lines = whole.lines.items,
        .line_count = (size_t)whole.lines.count,
    };
    *payload = sct_build_payload(&build);
    if (payload->len && !give(job, &whole)) {
      spfx_script_free(job->env, *payload);
      *payload = (spfx_bytes){0};
    }
  }
  if (payload->len) {
    void *copy = bas_alloc(c.a, (size_t)whole.text.count);
    memcpy(copy, whole.text.items, (size_t)whole.text.count);
    *luau = (spfx_bytes){copy, (size_t)whole.text.count};
  }
  output_free(&c, &whole);
  compiler_close(&c);
  return payload->len != 0;
}

bool spfx_sheet_compile(spfx_script_env *env, const spfx_store *store, spfx_id sheet, bool strip,
                        spfx_bytes *luau, spfx_bytes *payload) {
  const char *path = spfx_store_path(store, sheet);
  const sht_job job = {.env = env,
                       .store = store,
                       .sheet = sheet,
                       .path = path ? path : "",
                       .diag = env->diag,
                       .strip = strip};
  return sht_compile(&job, luau, payload);
}

static void ignore(void *user, const spfx_diag *diag) {
  (void)user;
  (void)diag;
}

bool sct_sheet_give(spfx_script_env *env, const spfx_store *store, spfx_id sheet) {
  const char *path = spfx_store_path(store, sheet);
  const sht_job job = {.env = env,
                       .store = store,
                       .sheet = sheet,
                       .path = path ? path : "",
                       .diag = {ignore, NULL},
                       .others_unsure = true};
  bas_arena arena;
  compiler c;
  compiler_open(&c, &job, &arena);
  output whole = {0};
  bool ok = path && generate(&c, &whole) && give(&job, &whole);
  if (!ok) spfx_script_env_set_file(env, sheet, NULL, NULL, 0);
  output_free(&c, &whole);
  compiler_close(&c);
  return ok;
}
