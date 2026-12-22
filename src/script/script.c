// What spfx/script.h promises: life, fields and calls from C, and figures.
#include "script/script.h"

#include <stdio.h>

// ---- Life ----

spfx_scripts *spfx_scripts_create(spfx_world *world, const spfx_scripts_desc *given) {
  spfx_scripts_desc desc = given ? *given : (spfx_scripts_desc){0};
  spfx_allocator allocator = bas_allocator_or_default(desc.allocator);
  spfx_scripts *scripts = BAS_NEW(allocator, spfx_scripts);
  scripts->world = world;
  scripts->registry = spfx_world_registry(world);
  scripts->allocator = allocator;
  scripts->diag = desc.diag;
  scripts->host = desc.host;
  scripts->step_limit = desc.step_limit ? desc.step_limit : 10000000;
  scripts->time_limit_ms = desc.time_limit_ms ? desc.time_limit_ms : 1000;
  scripts->gc_budget_us = desc.gc_budget_us ? desc.gc_budget_us : 1000;
  scripts->limits.max_steps = scripts->step_limit;
  scripts->limits.max_ns = (uint64_t)scripts->time_limit_ms * 1000000;
  scripts->step = 1.0f / 60;
  uint64_t seed = desc.seed ? desc.seed : 1;
  scripts->random.tick = seed;
  scripts->random.frame = bas_hash(&seed, sizeof(seed), 1);
  scripts->random.load = bas_hash(&seed, sizeof(seed), 2);
  scripts->registry_epoch = wld_registry_layout_epoch(scripts->registry);

  bas_map_init(&scripts->atom_index, allocator);
  bas_map_init(&scripts->entity_refs.index, allocator);
  bas_map_init(&scripts->methods, allocator);
  bas_arena_init(&scripts->atom_names, allocator, 4096);
#define SCR_ATOM_MAKE(name) scr_atom(scripts, #name, sizeof(#name) - 1);
  SCR_ATOMS(SCR_ATOM_MAKE)
#undef SCR_ATOM_MAKE

  scr_heap_init(&scripts->heap, allocator, desc.memory_limit ? desc.memory_limit : (size_t)64 << 20);
  if (scr_vm_open(scripts)) return scripts;
  spfx_scripts_destroy(scripts);
  return NULL;
}

void spfx_scripts_destroy(spfx_scripts *scripts) {
  if (!scripts || scr_is_busy(scripts, "spfx_scripts_destroy")) return;
  spfx_allocator allocator = scripts->allocator;
  scr_repeats_flush(scripts, true);
  scr_vm_close(scripts);
  for (int i = 0; i < scripts->tasks.count; i++) BAS_DELETE(allocator, scripts->tasks.items[i]);
  BAS_ARRAY_FREE(allocator, &scripts->tasks);
  for (int i = 0; i < scripts->modules.count; i++) scr_module_free(scripts, scripts->modules.items[i]);
  BAS_ARRAY_FREE(allocator, &scripts->modules);
  scr_bind_close(scripts);
  bas_map_free(&scripts->atom_index);
  bas_arena_free(&scripts->atom_names);
  BAS_ARRAY_FREE(allocator, &scripts->atoms);
  bas_free(allocator, scripts->text, scripts->text_capacity);
  BAS_DELETE(allocator, scripts);
}

static int bind_functions(lua_State *L) {
  scr_bind_functions(L);
  return 0;
}

void scr_refresh(spfx_scripts *scripts) {
  scr_bind_check(scripts);
  if (spfx_registry_function(scripts->registry, scripts->function_count))
    scr_protect(scripts, bind_functions, NULL);
}

bool scr_is_busy(spfx_scripts *scripts, const char *what) {
  if (scripts->phase == SCR_IDLE && !scripts->depth) return false;
  spfx_diag diag = {.severity = SPFX_ERROR,
                    .code = "script.busy",
                    .hint = "Call it between ticks.",
                    .path = scripts->running.path};
  scr_report_plain(scripts, diag, "%s was called while scripts were running, so it did nothing.", what);
  return true;
}

// ---- Modules ----

spfx_type spfx_scripts_type(const spfx_scripts *scripts, spfx_id script) {
  const scr_module *module = scr_module_find(scripts, script);
  return module ? module->type : 0;
}

uint32_t spfx_scripts_restart(spfx_scripts *scripts, spfx_id script) {
  scr_module *module = scr_module_find(scripts, script);
  if (!module || scr_is_busy(scripts, "spfx_scripts_restart")) return 0;
  uint32_t count = 0;
  for (int i = 0; i < module->instances.count; i++) {
    scr_instance *instance = module->instances.items[i];
    if (scr_instance_gone(scripts, instance)) continue;
    scr_tasks_cancel(scripts, instance);
    if (instance->started)
      ((scr_base *)spfx_edit_at(scripts->world, instance->entity, module->type, NULL, 0))->started = false;
    instance->started = instance->warned = false;
    count++;
  }
  scr_tasks_sweep(scripts);
  return count;
}

void spfx_scripts_resume(spfx_scripts *scripts, spfx_id script) {
  scr_module *module = scr_module_find(scripts, script);
  if (module) module->stopped = false;
}

// ---- Fields ----

static const scr_prop *declared(const scr_module *module, const char *field) {
  const scr_prop *prop = module ? scr_binding_find(&module->code->binding, field) : NULL;
  return prop && prop->kind < SCR_KIND_OWNER ? prop : NULL;
}

bool spfx_script_get(spfx_scripts *scripts, spfx_entity entity, spfx_id script, const char *field,
                     spfx_script_value *out) {
  if (!scripts->depth) scr_bind_check(scripts);
  *out = (spfx_script_value){.kind = SPFX_KIND_NONE};
  const scr_module *module = scr_module_find(scripts, script);
  const scr_prop *prop = declared(module, field);
  const uint8_t *row = prop ? spfx_get(scripts->world, entity, module->type) : NULL;
  return row && scr_field_to_value(scripts, row + prop->offset, prop, out);
}

// Reports why a call from C did nothing, and returns false.
static bool refuse(spfx_scripts *scripts, const scr_module *module, spfx_entity entity, const char *code,
                   const char *what, const char *why) {
  spfx_diag diag = {.severity = SPFX_ERROR, .code = code, .entity = entity};
  if (module) diag.path = module->code->blob.path, diag.asset = module->script;
  scr_report_plain(scripts, diag, "`%s` on \"%s\": %s", what, spfx_entity_name(scripts->world, entity), why);
  return false;
}

static const char *why_missing(const spfx_scripts *scripts, const scr_module *module, spfx_entity entity) {
  if (!module) return "no script with this id is loaded.";
  if (!spfx_alive(scripts->world, entity)) return "the entity is gone.";
  return spfx_has(scripts->world, entity, module->type) ? NULL : "the entity does not have this script.";
}

bool spfx_script_set(spfx_scripts *scripts, spfx_entity entity, spfx_id script, const char *field,
                     const spfx_script_value *value) {
  static const char code[] = "script.set";
  if (!scripts->depth) scr_bind_check(scripts);
  const scr_module *module = scr_module_find(scripts, script);
  const char *why = why_missing(scripts, module, entity);
  if (why) return refuse(scripts, module, entity, code, field, why);
  const scr_prop *prop = declared(module, field);
  if (!prop) return refuse(scripts, module, entity, code, field, "the script does not declare this field.");
  // Checked in a copy, so that a refused value is no write.
  uint8_t bytes[SPFX_MAX_COMPONENT_SIZE];
  if (!scr_value_to_field(value, prop, bytes)) {
    char text[96];
    snprintf(text, sizeof(text), "the value does not fit; it takes %s.", scr_kind_text(prop));
    return refuse(scripts, module, entity, code, field, text);
  }
  uint8_t *row = spfx_edit_at(scripts->world, entity, module->type, NULL, 0);
  memcpy(row + prop->offset, bytes, prop->size);
  return true;
}

// ---- Calls ----

typedef struct call_work {
  scr_instance *instance;
  const char *method;
  const spfx_script_value *args;
  size_t count;
  scr_task *task; // NULL afterwards: there is no such method.
} call_work;

static int make_call(lua_State *L) {
  call_work *work = lua_tolightuserdata(L, 1);
  lua_getref(L, work->instance->module->code->exports_ref);
  if (lua_rawgetfield(L, -1, work->method) != LUA_TFUNCTION) return 0;
  lua_getref(L, work->instance->self_ref);
  for (size_t i = 0; i < work->count; i++) scr_push_value(scr_of(L), L, &work->args[i]);
  work->task = scr_task_make(L, work->instance, 1 + (int)work->count, 0, SCR_CALL_SEQUENCE);
  return 0;
}

bool spfx_script_call(spfx_scripts *scripts, spfx_entity entity, spfx_id script, const char *method,
                      const spfx_script_value *args, size_t count, spfx_script_value *result) {
  static const char code[] = "script.call";
  if (result) *result = (spfx_script_value){.kind = SPFX_KIND_NONE};
  if (!scripts->depth) scr_refresh(scripts);
  scr_module *module = scr_module_find(scripts, script);
  const char *why = why_missing(scripts, module, entity);
  if (!why && scripts->running.callback == SCR_CALL_LOAD) why = "a script file is still loading.";
  if (!why && module->stopped) why = "the script was stopped because it ran too long.";
  if (!why && count > 8) why = "a call takes at most 8 values.";
  if (why) return refuse(scripts, module, entity, code, method, why);
  scr_instance *instance = scr_instance_of(scripts, module, entity);
  if (!instance) return false; // Reported.
  scr_instance_start(scripts, instance);
  if (scr_instance_gone(scripts, instance) || module->stopped)
    return refuse(scripts, module, entity, code, method, "its `start` removed or stopped the script.");
  call_work work = {.instance = instance, .method = method, .args = args, .count = count};
  if (!scr_protect(scripts, make_call, &work)) return false;
  if (!work.task) return refuse(scripts, module, entity, code, method, "the script has no such function.");
  scr_outcome outcome = scr_task_run(scripts, work.task, NULL, 1 + (int)count);
  if (outcome == SCR_DONE) {
    if (result && lua_gettop(work.task->thread)) scr_to_value(scripts, work.task->thread, 1, result);
    scr_task_finish(scripts, work.task);
  }
  return outcome != SCR_FAILED;
}

// ---- Figures ----

void spfx_scripts_get_stats(const spfx_scripts *scripts, spfx_scripts_stats *out) {
  *out = scripts->stats;
  out->heap_bytes = scripts->heap.used;
  out->heap_peak_bytes = scripts->heap.peak;
  out->modules = (uint32_t)scripts->modules.count;
  for (int i = 0; i < scripts->modules.count; i++) {
    const scr_module *module = scripts->modules.items[i];
    out->modules_stopped += module->stopped;
    out->instances += spfx_count(scripts->world, module->type);
  }
  for (int i = 0; i < scripts->tasks.count; i++) out->sequences += scripts->tasks.items[i]->instance != NULL;
}
