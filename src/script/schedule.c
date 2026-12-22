// One tick and one frame: which scripts run, in what order, and what happens when one fails.
#include "script/script.h"

#include "script/dispatch_code.h"

#include <math.h>

#define FAILURES_MAX 100 // Of one callback in one tick, before the rest is left out.

// ---- One entry into Luau for all instances of a script ----

static bool is_due(const scr_instance *instance) {
  const scr_base *row = (const scr_base *)instance->row;
  return !*instance->skip && row->started && !row->disabled && instance->started;
}

static void batch_get(lua_State *L, void *data, int atom, uint16_t *slot, int tag) {
  (void)atom;
  (void)slot;
  (void)tag;
  scr_batch *batch = data;
  spfx_scripts *scripts = scr_of(L);
  // The instance before went over its limit and caught the error. The next one must not start.
  if (scripts->limits.tripped) scr_raise(L, "script.too-long", NULL, "This ran too long.");
  while (batch->next < batch->end && !batch->module->stopped) {
    scr_instance *instance = batch->module->instances.items[batch->next++];
    if (!is_due(instance)) continue;
    batch->current = instance;
    scripts->running.entity = instance->entity;
    scr_restart_steps(scripts);
    lua_getref(L, instance->self_ref);
    return;
  }
  lua_pushnil(L);
}

void scr_dispatch_open(lua_State *L) {
  static const scr_access access = {.type = "Batch", .get = batch_get};
  spfx_scripts *scripts = scr_of(L);
  if (luau_load(L, "=dispatch", (const char *)scr_dispatch_code, sizeof(scr_dispatch_code), 0)) lua_error(L);
  lua_call(L, 0, 1);
  scripts->dispatch_ref = lua_ref(L, -1);
  lua_pop(L, 1);
  scr_make_metatable(L, SCR_TAG_BATCH, &access);
  scripts->batch = lua_newuserdatataggedwithmetatable(L, sizeof(scr_batch), SCR_TAG_BATCH);
  *scripts->batch = (scr_batch){0};
  scripts->batch_ref = lua_ref(L, -1);
  lua_pop(L, 1);
}

void scr_dispatch(spfx_scripts *scripts, scr_module *module, scr_callback callback, float dt) {
  scr_code *code = module->code;
  int function = callback == SCR_CALL_TICK ? code->tick_ref : code->frame_ref;
  if (function == LUA_NOREF || module->stopped || !module->instances.count) return;
  scr_batch *batch = scripts->batch;
  *batch = (scr_batch){.module = module, .end = module->instances.count};
  for (int failures = 0; failures < FAILURES_MAX; failures++) {
    if (!scripts->dispatch_thread)
      scr_thread_reset(scripts, &scripts->dispatch_thread, &scripts->dispatch_thread_ref);
    lua_State *thread = scripts->dispatch_thread;
    if (!thread) return; // Reported.
    lua_setmemcat(thread, module->memory_category);
    lua_getref(thread, scripts->dispatch_ref);
    lua_getref(thread, scripts->batch_ref);
    lua_getref(thread, function);
    lua_pushnumber(thread, (double)dt);
    scr_running who = {.module = module, .path = code->blob.path, .callback = callback};
    batch->current = NULL;
    if (scr_resume(scripts, thread, NULL, 3, &who) == LUA_OK) return;
    if (batch->current) who.entity = batch->current->entity;
    scr_report_error(scripts, thread, &who);
    scr_thread_reset(scripts, &scripts->dispatch_thread, &scripts->dispatch_thread_ref);
    if (module->stopped) return;
  }
  if (batch->next >= batch->end) return;
  spfx_diag diag = {.severity = SPFX_WARNING,
                    .code = "script.many-failures",
                    .path = code->blob.path,
                    .asset = module->script};
  scr_report_plain(scripts, diag,
                   "`%s` of %s failed %d times at once, so it was left out for the other objects.",
                   callback == SCR_CALL_TICK ? "tick" : "frame", scr_module_name(module), FAILURES_MAX);
}

// ---- Ticks and frames ----

static bool begin(spfx_scripts *scripts, scr_phase phase, const char *what) {
  if (scr_is_busy(scripts, what)) return false;
  scr_refresh(scripts);
  scripts->phase = phase;
  if (++scripts->rows_counter == UINT32_MAX) scripts->rows_counter = 1; // That one marks rows never seen.
  scripts->rows = scripts->rows_counter;
  return true;
}

static uint32_t finish(spfx_scripts *scripts, uint64_t start) {
  scr_tasks_sweep(scripts);
  scripts->rows = 0;
  scripts->phase = SCR_IDLE;
  return (uint32_t)((scr_now_ns(scripts) - start) / 1000);
}

static void start_new(spfx_scripts *scripts, scr_module *module) {
  int count = module->instances.count;
  for (int i = 0; i < count && !module->stopped; i++) {
    scr_instance *instance = module->instances.items[i];
    const scr_base *row = (const scr_base *)instance->row;
    if (!instance->started && !*instance->skip && !row->disabled) scr_instance_start(scripts, instance);
  }
}

void spfx_scripts_tick(spfx_scripts *scripts, float dt) {
  uint64_t start = scr_now_ns(scripts);
  if (!begin(scripts, SCR_TICKING, "spfx_scripts_tick")) return;
  scripts->step = dt > 0 && isfinite(dt) ? dt : 1.0f / 60;
  scripts->tick++;
  for (int i = 0; i < scripts->modules.count; i++) scr_instances_sync(scripts, scripts->modules.items[i]);
  for (int i = 0; i < scripts->modules.count; i++) start_new(scripts, scripts->modules.items[i]);
  scr_tasks_wake(scripts);
  for (int i = 0; i < scripts->modules.count; i++)
    scr_dispatch(scripts, scripts->modules.items[i], SCR_CALL_TICK, scripts->step);
  scripts->stats.tick_us = finish(scripts, start);
  scr_bind_sweep(scripts);
  scr_repeats_flush(scripts, false);
}

void spfx_scripts_frame(spfx_scripts *scripts, float dt) {
  uint64_t start = scr_now_ns(scripts);
  if (!begin(scripts, SCR_FRAMING, "spfx_scripts_frame")) return;
  for (int i = 0; i < scripts->modules.count; i++) {
    scr_module *module = scripts->modules.items[i];
    if (module->code->frame_ref == LUA_NOREF) continue;
    scr_instances_sync(scripts, module);
    scr_dispatch(scripts, module, SCR_CALL_FRAME, isfinite(dt) ? dt : 0);
  }
  scripts->stats.frame_us = finish(scripts, start);
  scr_vm_collect(scripts);
}
