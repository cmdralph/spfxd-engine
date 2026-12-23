// Loading new files and new versions of running ones as one step. Everything that can fail happens first, on
// the side; then all of it is switched over by changes that cannot fail.
#include "script/field_id.h"
#include "script/script.h"

#include <stdio.h>

// A declared field that existed before, and what its default was then.
typedef struct load_follow {
  const spfx_field_info *now;    // In the rows as they are.
  const spfx_field_info *then;   // In the old version.
  const spfx_field_info *wanted; // In the new version.
} load_follow;

typedef struct load_item {
  scr_code *code;
  scr_module *module;    // NULL: a new file.
  BAS_ARRAY(int) states; // Per instance: its new state table, if the state fields differ.
  BAS_ARRAY(load_follow) follows;
  BAS_ARRAY(bool) untouched; // Per row and follow: the game never changed the value.
  uint32_t added, removed, reset;
  uint8_t category;
  char removed_names[256], locals[256];
  char renamed_names[256]; // Variables of a sheet: "`coins` is now `gold`".
} load_item;

// ---- Fields ----

static const spfx_field_info *field_named(const spfx_type_info *type, const char *name) {
  for (uint32_t i = 0; i < type->field_count; i++)
    if (!strcmp(type->fields[i].name, name)) return &type->fields[i];
  return NULL;
}

// The field of `type` that `wanted` continues: by name, else by the old name it gives, as the world does it.
static const spfx_field_info *find_source(const spfx_type_info *type, const spfx_type_info *wanted_type,
                                          const spfx_field_info *wanted) {
  const spfx_field_info *found = field_named(type, wanted->name);
  if (!found && wanted->was && !field_named(wanted_type, wanted->was[0]))
    found = field_named(type, wanted->was[0]);
  return found;
}

// The id of the sheet variable a field is, as the compiler of sheets wrote it, or NULL.
static const char *variable_id(const spfx_field_info *field) {
  for (const char *const *was = field->was; was && *was; was++)
    if (!strncmp(*was, SCR_FIELD_ID_PREFIX, sizeof(SCR_FIELD_ID_PREFIX) - 1)) return *was;
  return NULL;
}

// A variable of a sheet that has another name now gets the earlier one too, so that its values follow it as
// those of a field declared with spfx.was do. The names go into the new version, which outlives the old one.
static void carry_renames(load_item *item) {
  const spfx_type_info *then = &item->module->code->type, *wanted = &item->code->type;
  for (uint32_t i = 0; i < wanted->field_count; i++) {
    const spfx_field_info *field = &wanted->fields[i];
    const char *id = variable_id(field);
    if (!id || field_named(then, field->name)) continue;
    for (uint32_t k = 0; k < then->field_count; k++) {
      const spfx_field_info *old = &then->fields[k];
      const char *other = variable_id(old);
      if (!other || strcmp(other, id) || field_named(wanted, old->name)) continue;
      const char **was = BAS_ARENA_ARRAY(&item->code->memory, const char *, 3);
      was[0] = bas_arena_strdup(&item->code->memory, bas_str(old->name));
      was[1] = id;
      ((spfx_field_info *)field)->was = was; // The type is this version's own, not yet given to anyone.
      size_t len = strlen(item->renamed_names);
      if (len + strlen(old->name) + strlen(field->name) + 16 <= sizeof(item->renamed_names))
        snprintf(item->renamed_names + len, sizeof(item->renamed_names) - len, "%s`%s` is now `%s`",
                 len ? ", " : "", old->name, field->name);
    }
  }
}

static const char *choice_name(const spfx_field_info *field, uint8_t value) {
  for (uint32_t i = 0; i < field->value_count; i++)
    if (field->values[i].value == value) return field->values[i].name;
  return "";
}

static bool holds_default(const load_follow *f, const uint8_t *row, const uint8_t *old_defaults) {
  const uint8_t *value = row + f->now->offset, *was = old_defaults + f->then->offset;
  if (f->now->kind != f->then->kind || f->now->size != f->then->size) return false;
  if (f->now->kind == SPFX_KIND_ENUM) return !strcmp(choice_name(f->now, *value), choice_name(f->then, *was));
  return !memcmp(value, was, f->now->size);
}

static void compare_fields(spfx_scripts *scripts, load_item *item) {
  const spfx_type_info *now = spfx_registry_type(scripts->registry, item->module->type);
  const spfx_type_info *then = &item->module->code->type, *wanted = &item->code->type;
  for (uint32_t i = 0; i < wanted->field_count; i++) {
    const spfx_field_info *field = &wanted->fields[i];
    load_follow f = {find_source(now, wanted, field), find_source(then, wanted, field), field};
    if (!f.then) item->added++;
    if (f.now && f.then) BAS_PUSH(scripts->allocator, &item->follows, f);
  }
  for (uint32_t i = 0; i < then->field_count; i++) {
    const spfx_field_info *old = &then->fields[i];
    bool kept = false;
    for (uint32_t k = 0; k < wanted->field_count && !kept; k++)
      kept = find_source(then, wanted, &wanted->fields[k]) == old;
    if (kept) continue;
    item->removed++;
    size_t len = strlen(item->removed_names);
    if (len + strlen(old->name) + 5 <= sizeof(item->removed_names))
      snprintf(item->removed_names + len, sizeof(item->removed_names) - len, "%s`%s`", len ? ", " : "",
               old->name);
  }
}

// Notes which values are still what the old version gave them, and how many the world will not be able to
// keep.
static void compare_values(spfx_scripts *scripts, load_item *item) {
  const spfx_type_info *now = spfx_registry_type(scripts->registry, item->module->type);
  const uint8_t *defaults = item->module->code->type.defaults;
  wld_plan *plan = wld_plan_make(scripts->allocator, now, &item->code->type);
  uint8_t *scratch = bas_alloc(scripts->allocator, item->code->type.size);
  spfx_span span;
  for (uint32_t page = 0; spfx_page(scripts->world, item->module->type, page, &span); page++)
    for (uint32_t i = 0; i < span.count; i++) {
      const uint8_t *row = (const uint8_t *)span.data + (size_t)i * now->size;
      for (int f = 0; f < item->follows.count; f++)
        BAS_PUSH(scripts->allocator, &item->untouched, holds_default(&item->follows.items[f], row, defaults));
      wld_convert_report report = {0};
      wld_plan_apply(plan, row, scratch, &report);
      if (!(span.skip[i] & WLD_ROW_REMOVED)) item->reset += report.lost;
    }
  bas_free(scripts->allocator, scratch, item->code->type.size);
  wld_plan_free(plan);
}

// Gives values the game never changed the default they have now. Rows are where they were.
static uint32_t follow_defaults(spfx_scripts *scripts, const load_item *item) {
  uint32_t applied = 0;
  int at = 0;
  const scr_module *module = item->module;
  const uint8_t *defaults = item->code->type.defaults;
  spfx_author author = {.kind = SPFX_AUTHOR_SCRIPT, .path = item->code->blob.path, .object = module->script};
  spfx_author previous = spfx_author_begin(scripts->world, author);
  spfx_span span;
  for (uint32_t page = 0; spfx_page(scripts->world, module->type, page, &span); page++)
    for (uint32_t i = 0; i < span.count; i++)
      for (int f = 0; f < item->follows.count; f++) {
        const spfx_field_info *field = item->follows.items[f].wanted;
        const uint8_t *value = (const uint8_t *)span.data + (size_t)i * item->code->type.size + field->offset;
        if (!item->untouched.items[at++] || (span.skip[i] & WLD_ROW_REMOVED)) continue;
        if (!memcmp(value, defaults + field->offset, field->size)) continue;
        uint8_t *row = spfx_edit_at(scripts->world, span.entities[i], module->type, NULL, 0);
        memcpy(row + field->offset, defaults + field->offset, field->size);
        applied++;
      }
  spfx_author_end(scripts->world, previous);
  return applied;
}

// ---- State ----

static bool same_state(const scr_code *a, const scr_code *b) {
  if (a->state_count != b->state_count) return false;
  for (uint32_t i = 0; i < a->binding.prop_count; i++) {
    const scr_prop *prop = &a->binding.props[i];
    if (prop->kind != SCR_KIND_STATE) continue;
    const scr_prop *other = scr_binding_find(&b->binding, prop->name);
    if (!other || other->kind != SCR_KIND_STATE || other->state != prop->state) return false;
  }
  return true;
}

typedef struct load_state {
  const scr_code *from, *to;
  int old_ref, ref;
} load_state;

static int carry_state(lua_State *L) {
  load_state *s = lua_tolightuserdata(L, 1);
  scr_push_state(L, s->to);
  lua_getref(L, s->old_ref);
  for (uint32_t i = 0; i < s->to->binding.prop_count; i++) {
    const scr_prop *prop = &s->to->binding.props[i];
    if (prop->kind != SCR_KIND_STATE) continue;
    const scr_prop *old = scr_binding_find(&s->from->binding, prop->name);
    if (!old || old->kind != SCR_KIND_STATE) continue;
    lua_rawgeti(L, -1, (int)old->state + 1);
    lua_rawseti(L, -3, (int)prop->state + 1);
  }
  lua_pop(L, 1);
  s->ref = lua_ref(L, -1);
  return 0;
}

static bool prepare_state(spfx_scripts *scripts, load_item *item) {
  const scr_module *module = item->module;
  if (same_state(module->code, item->code)) return true;
  for (int i = 0; i < module->instances.count; i++) {
    load_state s = {module->code, item->code, module->instances.items[i]->state_ref, LUA_NOREF};
    if (!scr_protect(scripts, carry_state, &s)) return false;
    BAS_PUSH(scripts->allocator, &item->states, s.ref);
  }
  return true;
}

static int find_locals(lua_State *L) {
  load_item *item = lua_tolightuserdata(L, 1);
  scr_changed_locals(L, item->module->code, item->locals, sizeof(item->locals));
  return 0;
}

// ---- The transaction ----

static uint8_t next_category(const spfx_scripts *scripts, size_t batch_index) {
  size_t number = (size_t)scripts->modules.count + batch_index;
  return (uint8_t)(1 + number % (LUA_MEMORY_CATEGORIES - 1)); // 0 is the engine's.
}

static bool prepare(spfx_scripts *scripts, const spfx_bytes *payloads, load_item *items, size_t count) {
  for (size_t i = 0; i < count; i++) {
    load_item *item = &items[i];
    scr_blob blob;
    if (!scr_blob_open(payloads[i], scripts->diag, &blob)) return false;
    item->module = scr_module_find(scripts, blob.info.script);
    for (size_t k = 0; k < i; k++) {
      if (items[k].code->blob.info.script.value != blob.info.script.value) continue;
      spfx_diag diag = {
          .severity = SPFX_ERROR, .code = "script.twice", .path = blob.path, .asset = blob.info.script};
      scr_report_plain(scripts, diag, "This script was given twice in one load.");
      return false;
    }
    item->category = item->module ? item->module->memory_category : next_category(scripts, i);
    item->code = scr_code_load(scripts, payloads[i], item->category);
    if (!item->code) return false;
  }
  for (size_t i = 0; i < count; i++) {
    load_item *item = &items[i];
    if (!item->module) continue;
    carry_renames(item);
    compare_fields(scripts, item);
    compare_values(scripts, item);
    if (!prepare_state(scripts, item) || !scr_protect(scripts, find_locals, item)) return false;
  }
  return true;
}

static bool declare(spfx_scripts *scripts, const load_item *items, size_t count) {
  spfx_type_info *types = BAS_NEW_ARRAY(scripts->allocator, spfx_type_info, count);
  for (size_t i = 0; i < count; i++) types[i] = items[i].code->type;
  spfx_schema schema = {.types = types, .type_count = (uint32_t)count};
  bool ok = spfx_registry_add(scripts->registry, &schema);
  BAS_FREE_ARRAY(scripts->allocator, types, count);
  return ok;
}

static bool runs_before(const scr_module *a, const scr_module *b) {
  const scr_blob *x = &a->code->blob, *y = &b->code->blob;
  bool x_sheet = x->flags & SPFX_SCRIPT_IS_SHEET, y_sheet = y->flags & SPFX_SCRIPT_IS_SHEET;
  if (x_sheet != y_sheet) return x_sheet;
  if (x->info.order != y->info.order) return x->info.order < y->info.order;
  return a->script.value < b->script.value;
}

static void sort_modules(spfx_scripts *scripts) {
  scr_module **items = scripts->modules.items;
  for (int i = 1; i < scripts->modules.count; i++) {
    scr_module *module = items[i];
    int at = i;
    for (; at && runs_before(module, items[at - 1]); at--) items[at] = items[at - 1];
    items[at] = module;
  }
}

static void switch_code(spfx_scripts *scripts, load_item *item) {
  scr_module *module = item->module;
  if (!module) {
    module = item->module = BAS_NEW(scripts->allocator, scr_module);
    module->scripts = scripts;
    module->script = item->code->blob.info.script;
    module->memory_category = item->category;
    bas_map_init(&module->by_entity, scripts->allocator);
    BAS_PUSH(scripts->allocator, &scripts->modules, module);
  }
  module->type = spfx_registry_find(scripts->registry, item->code->type.name);
  item->code->next = module->code;
  module->code = item->code;
  module->stopped = false;
  for (int i = 0; i < item->states.count; i++) {
    scr_instance *instance = module->instances.items[i];
    lua_unref(scripts->L, instance->state_ref);
    instance->state_ref = item->states.items[i];
  }
  item->states.count = 0; // They have an owner now.
}

static uint32_t old_sequences(const spfx_scripts *scripts, const scr_module *module) {
  uint32_t count = 0;
  for (int i = 0; i < scripts->tasks.count; i++) {
    const scr_task *task = scripts->tasks.items[i];
    count += task->instance && task->module == module && task->code != module->code;
  }
  return count;
}

static const char *plural(uint32_t count) {
  return count == 1 ? "" : "s";
}

static void tell(spfx_scripts *scripts, const load_item *item, uint32_t instances, uint32_t started,
                 uint32_t old) {
  const scr_module *module = item->module;
  spfx_diag diag = {.severity = SPFX_NOTE, .path = module->code->blob.path, .asset = module->script};
  const char *name = scr_module_name(module);
  if (item->removed && instances) {
    diag.code = "script.field-removed";
    bool sheet = module->code->blob.flags & SPFX_SCRIPT_IS_SHEET;
    if (item->added)
      diag.hint = sheet ? "To keep what objects have, rename the variable instead of removing it and adding "
                          "another one."
                        : "If you renamed it, write `new_name = spfx.was(\"old_name\", value)`.";
    scr_report_plain(scripts, diag, "%s has no %s any more. What %u object%s had there is gone.", name,
                     item->removed_names, instances, plural(instances));
  }
  if (*item->renamed_names) {
    diag.code = "script.field-renamed";
    diag.hint = "A scene that has a value under the old name doesn't pass it on. Set it there again.";
    scr_report_plain(scripts, diag, "In %s, %s. Objects that are running keep their values.", name,
                     item->renamed_names);
  }
  if (started && module->code->start_ref != LUA_NOREF) {
    diag.code = "script.start-not-run";
    diag.hint = "Restart the script if you changed `start`.";
    scr_report_plain(scripts, diag, "`start` of %s was not run again on the %u object%s that already had it.",
                     name, started, plural(started));
  }
  if (old) {
    diag.code = "script.old-sequences";
    diag.hint = "Restart the script to use the new code there too.";
    scr_report_plain(scripts, diag, "%u sequence%s of %s will finish with the old code.", old, plural(old),
                     name);
  }
  if (*item->locals) {
    diag.severity = SPFX_WARNING;
    diag.code = "script.locals-reset";
    diag.hint = "To keep a value, declare it in `spfx.fields`; `spfx.state` holds tables too.";
    scr_report_plain(scripts, diag,
                     "%s in %s went back to what the file says, because the file was loaded again.",
                     item->locals, name);
  }
}

static void complete(spfx_scripts *scripts, load_item *item, spfx_script_report *report) {
  scr_module *module = item->module;
  report->modules++;
  if (!item->code->next) return;
  uint32_t started = 0, instances = spfx_count(scripts->world, module->type);
  uint32_t applied = follow_defaults(scripts, item);
  scr_instances_restart(scripts, module, true); // Their `start` never got to its end.
  for (int i = 0; i < module->instances.count; i++) {
    const scr_instance *instance = module->instances.items[i];
    if (!instance->started || scr_instance_gone(scripts, instance)) continue;
    scr_add_needs(scripts, module, instance->entity);
    started++;
  }
  uint32_t old = old_sequences(scripts, module);
  report->instances += instances;
  report->fields_added += item->added;
  report->fields_removed += item->removed;
  report->fields_reset += item->reset;
  report->defaults_applied += applied;
  report->sequences_on_old_code += old;
  tell(scripts, item, instances, started, old);
  scr_code_release(scripts, module);
}

bool spfx_scripts_load(spfx_scripts *scripts, const spfx_bytes *payloads, size_t count,
                       spfx_script_report *report) {
  spfx_script_report done = {0};
  if (report) *report = done;
  if (scr_is_busy(scripts, "spfx_scripts_load")) return false;
  scr_refresh(scripts);
  scripts->phase = SCR_LOADING;
  load_item *items = BAS_NEW_ARRAY(scripts->allocator, load_item, count);
  done.ok = prepare(scripts, payloads, items, count) && (!count || declare(scripts, items, count));
  if (done.ok) {
    for (size_t i = 0; i < count; i++) switch_code(scripts, &items[i]);
    sort_modules(scripts);
    scr_bind_check(scripts);
    for (size_t i = 0; i < count; i++) complete(scripts, &items[i], &done);
  }
  for (size_t i = 0; i < count; i++) {
    load_item *item = &items[i];
    for (int k = 0; k < item->states.count; k++) lua_unref(scripts->L, item->states.items[k]);
    if (item->code && !done.ok) scr_code_free(scripts, item->code);
    BAS_ARRAY_FREE(scripts->allocator, &item->states);
    BAS_ARRAY_FREE(scripts->allocator, &item->follows);
    BAS_ARRAY_FREE(scripts->allocator, &item->untouched);
  }
  BAS_FREE_ARRAY(scripts->allocator, items, count);
  scripts->phase = SCR_IDLE;
  if (report && done.ok) *report = done;
  return done.ok;
}
