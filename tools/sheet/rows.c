// Reads the rows of a sheet from its document, and refuses what can't be one. Also how every mistake in a
// sheet is reported: with the sentence of its row in front.
#include "sheet/compiler.h"

#define MAX_REPORTS 100 // Of one sheet.

// ---- Problems ----

void sht_report(sht_compiler *c, spfx_severity severity, const char *code, spfx_id object, const char *hint,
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
bool sht_take_problem(sht_compiler *c, spfx_id object, bool ok) {
  if (c->names.problem)
    sht_report(c, ok ? SPFX_WARNING : SPFX_ERROR, "sheet.value", object, c->names.hint, "%s",
               c->names.problem);
  c->names.problem = c->names.hint = NULL;
  return ok;
}

const char *sht_nearest_hint(sht_compiler *c, const sht_name_list *list, const char *word) {
  const char *near = sht_nearest(list, word);
  return near ? bas_arena_printf(c->arena, "Did you mean `%s`?", near) : NULL;
}

const char *sht_shown(sht_compiler *c, const char *text) {
  return sht_cut(c->arena, sht_quote(c->arena, bas_str(text), 0), 60);
}

// ---- Reading the rows ----

sht_id_list sht_children(sht_compiler *c, spfx_at at) {
  sht_id_list list = {.count = spfx_doc_children(c->job->store, at, NULL, 0)};
  list.items = BAS_ARENA_ARRAY(c->arena, spfx_id, list.count);
  spfx_doc_children(c->job->store, at, list.items, list.count);
  return list;
}

sht_id_list sht_of_kind(sht_compiler *c, const sht_id_list *all, const char *wanted) {
  sht_id_list list = {.items = BAS_ARENA_ARRAY(c->arena, spfx_id, all->count)};
  for (size_t i = 0; i < all->count; i++) {
    const char *kind = spfx_doc_kind(c->job->store, (spfx_at){c->job->sheet, all->items[i]});
    if (kind && !strcmp(kind, wanted)) list.items[list.count++] = all->items[i];
  }
  return list;
}

// Refuses a part nobody would act on: one of an unknown kind, and one inside something that takes none.
void sht_check_parts(sht_compiler *c, const sht_id_list *all) {
  static const struct {
    const char *kind, *inside;
  } kinds[] = {{"row", NULL}, {"variable", "a variable"}, {"if", "a condition"}, {"do", "an action"}};
  for (size_t i = 0; i < all->count; i++) {
    spfx_at at = {c->job->sheet, all->items[i]};
    const char *kind = spfx_doc_kind(c->job->store, at);
    int k = 0;
    while (kind && k < BAS_COUNT(kinds) && strcmp(kinds[k].kind, kind)) k++;
    if (!kind || k == BAS_COUNT(kinds)) {
      sht_report(c, SPFX_ERROR, "sheet.structure", at.object, "Remove it.",
                 "There's no part of a sheet called `%s`.", kind ? sht_shown(c, kind) : "");
      continue;
    }
    if (!kinds[k].inside) continue;
    sht_id_list inner = sht_children(c, at);
    for (size_t n = 0; n < inner.count; n++)
      sht_report(c, SPFX_ERROR, "sheet.structure", inner.items[n], "Move it into a row, or remove it.",
                 "Something is inside %s, which can't have parts of its own.", kinds[k].inside);
  }
}

// Refuses a setting nobody would act on: a sheet that ignores part of a row does something else than it says.
void sht_check_keys(sht_compiler *c, spfx_at at, const char *what, const char *const *known,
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
      sht_report(c, SPFX_ERROR, "sheet.not-yet", at.object, "Remove it for now.",
                 "Sheets can't use `%s` yet.", keys[i]);
    else
      sht_report(c, SPFX_ERROR, "sheet.unknown-word", at.object, sht_nearest_hint(c, &all, keys[i]),
                 "%s has no setting `%s`.", what, sht_shown(c, keys[i]));
  }
  BAS_ARRAY_FREE(c->a, &all);
}

const char *const sht_variable_keys[] = {"name", "type", "value", "show", NULL};

// Finds the word of a trigger, condition or action. NULL, reported, if there's none like that.
const sht_verb *sht_find_word(sht_compiler *c, spfx_at at, spfx_sheet_role role, const char *key) {
  static const char *const names[] = {"trigger", "condition", "action"};
  const char *word = sht_field_text(&c->names, c->job->store, at, key), *hint = NULL;
  if (!word && spfx_doc_get(c->job->store, at, key)) word = "";
  if (!word && role == SPFX_SHEET_TRIGGER) return sht_find_verb(c->job->env, role, "");
  const sht_verb *verb = word && *word ? sht_find_verb(c->job->env, role, word) : NULL;
  if (verb) return verb;
  if (!word || !*word) {
    sht_report(c, SPFX_ERROR, "sheet.unknown-word", at.object, NULL, "`%s` of a %s has to name what it is.",
               key, names[role]);
  } else if (sht_later_word(role, word, &hint)) {
    sht_report(c, SPFX_ERROR, "sheet.not-yet", at.object, hint, "Sheets can't use `%s` yet.", word);
  } else {
    sht_name_list all = {0};
    sht_ops(c->job->env, role, &c->names, &all);
    sht_report(c, SPFX_ERROR, "sheet.unknown-word", at.object, sht_nearest_hint(c, &all, word),
               "There's no %s called `%s`.", names[role], sht_shown(c, word));
    BAS_ARRAY_FREE(c->a, &all);
  }
  return NULL;
}

static bool waits(sht_compiler *c, const sht_id_list *actions) {
  for (size_t i = 0; i < actions->count; i++) {
    const char *op =
        sht_field_text(&c->names, c->job->store, (spfx_at){c->job->sheet, actions->items[i]}, "op");
    if (op && (!strcmp(op, "wait") || !strcmp(op, "wait_until"))) return true;
  }
  return false;
}

// `ignore` if nothing is said, and -1 for a word that isn't one.
static int busy_of(sht_compiler *c, const sht_row *row) {
  static const char *const modes[] = {"ignore", "restart", "parallel"};
  if (!spfx_doc_get(c->job->store, row->at, "busy")) return SHT_BUSY_IGNORE;
  const char *word = sht_field_text(&c->names, c->job->store, row->at, "busy");
  for (int i = 0; word && i < BAS_COUNT(modes); i++)
    if (!strcmp(word, modes[i])) return i;
  return -1;
}

sht_row *sht_read_row(sht_compiler *c, spfx_id id, int depth) {
  sht_row *row = BAS_ARENA_ARRAY(c->arena, sht_row, 1);
  row->at = (spfx_at){c->job->sheet, id};
  spfx_id_format(id, row->id);
  sht_id_list all = sht_children(c, row->at);
  sht_check_parts(c, &all);
  row->variables = sht_of_kind(c, &all, "variable");
  row->conditions = sht_of_kind(c, &all, "if");
  row->actions = sht_of_kind(c, &all, "do");
  row->waits = waits(c, &row->actions);
  // Known from the start: a row may stop one that is checked later.
  int busy = busy_of(c, row);
  row->busy = busy < 0 ? SHT_BUSY_IGNORE : (sht_busy)busy;
  spfx_doc_get_bool(c->job->store, row->at, "once", &row->once);
  for (size_t i = 0; i < row->variables.count; i++) {
    const char *name =
        sht_field_text(&c->names, c->job->store, (spfx_at){c->job->sheet, row->variables.items[i]}, "name");
    if (name) sht_name_list_add(&c->names, &c->names.row_variables, name);
  }
  sht_id_list inner = sht_of_kind(c, &all, "row");
  if (inner.count && depth >= SHT_MAX_DEPTH) {
    sht_report(c, SPFX_ERROR, "sheet.structure", id, "Move some of them out.",
               "Rows can't be more than %d deep inside each other.", SHT_MAX_DEPTH);
    return row;
  }
  row->rows = BAS_ARENA_ARRAY(c->arena, sht_row *, inner.count);
  for (size_t i = 0; i < inner.count; i++)
    row->rows[row->row_count++] = sht_read_row(c, inner.items[i], depth + 1);
  return row;
}

// Everything about a row that doesn't depend on where it stands. Its sentence is in c->origin by now.
void sht_check_row(sht_compiler *c, sht_row *row) {
  static const char *const known[] = {"on", "once", "busy", NULL};
  const sht_verb *verb = sht_find_word(c, row->at, SPFX_SHEET_TRIGGER, "on");
  row->on = verb ? verb->op : SHT_OP_ALWAYS;
  if (busy_of(c, row) < 0) {
    const char *word = sht_field_text(&c->names, c->job->store, row->at, "busy");
    sht_report(c, SPFX_ERROR, "sheet.unknown-word", row->at.object,
               "It can be `ignore`, `restart` or `parallel`.", "`busy` can't be `%s`.",
               word ? sht_shown(c, word) : "that");
  }
  if (verb) sht_check_keys(c, row->at, "This row", known, &verb->verb);
}

sct_line sht_enter(sht_compiler *c, spfx_at at) {
  sct_line before = c->origin;
  const char *label = sht_sentence(&c->names, c->job->env, c->job->store, at, true);
  c->origin = (sct_line){.row = at.object, .label = sht_cut(c->arena, label, SHT_MAX_LABEL)};
  return before;
}

bool sht_check_document(sht_compiler *c) {
  const char *type = spfx_store_type(c->job->store, c->job->sheet);
  if (!type || strcmp(type, "sheet")) {
    sht_report(c, SPFX_ERROR, "sheet.unknown", (spfx_id){0}, NULL, "There's no event sheet with this ID.");
    return false;
  }
  spfx_doc_state state = spfx_store_state(c->job->store, c->job->sheet);
  if (state != SPFX_DOC_DAMAGED && state != SPFX_DOC_NEWER) return true;
  sht_report(c, SPFX_ERROR, "sheet.unreadable", (spfx_id){0},
             state == SPFX_DOC_NEWER ? "Update the engine to use it."
                                     : "Repair the file, or bring back an older one.",
             state == SPFX_DOC_NEWER ? "This sheet was saved by a newer version of the engine."
                                     : "This sheet's file is damaged, so it can't be compiled.");
  return false;
}
