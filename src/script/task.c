// Sequences: functions that can wait. Each belongs to one instance and ends with it.
#include "script/script.h"

#include <math.h>
#include <stdio.h>

#define TASK_MANY 100u // Sequences of one instance before a warning.

// ---- Waiting ----

static scr_task *check_wait(lua_State *L, const char *function) {
  spfx_scripts *scripts = scr_of(L);
  const scr_running *running = &scripts->running;
  scr_check_world(L);
  const char *hint = "Start a sequence: `self:run(function() ... end)`.";
  if (running->callback == SCR_CALL_TICK || running->callback == SCR_CALL_FRAME ||
      scripts->phase == SCR_FRAMING)
    scr_raise(L, "script.wait", scripts->phase == SCR_FRAMING ? "Do it in `tick`, or in a sequence." : hint,
              "`%s` can't be used in `%s`.", function, scripts->phase == SCR_FRAMING ? "frame" : "tick");
  if (!running->task)
    scr_raise(L, "script.wait", NULL, "`%s` can't be used in the function given to `wait_until`.", function);
  if (running->thread != L) scr_raise(L, "script.wait", hint, "`%s` can't be used in a coroutine.", function);
  if (!lua_isyieldable(L))
    scr_raise(L, "script.wait", hint, "`%s` can't be used in a function that a library calls.", function);
  return running->task;
}

static int wait(lua_State *L) {
  spfx_scripts *scripts = scr_of(L);
  scr_task *task = check_wait(L, "wait");
  double seconds = luaL_optnumber(L, 1, 0);
  if (!(seconds >= 0)) scr_raise(L, "script.argument", NULL, "`wait` needs a number of seconds, 0 or more.");
  // A tick is stored with rounding, so a hair above a whole number of ticks is that number.
  double ticks = ceil(seconds / (double)scripts->step - 1e-4);
  task->ticks = ticks < 1 ? 1 : ticks < UINT32_MAX ? (uint32_t)ticks : UINT32_MAX;
  task->since = scripts->tick;
  task->wait = SCR_WAIT_TICKS;
  return lua_yield(L, 0);
}

static int wait_until(lua_State *L) {
  scr_task *task = check_wait(L, "wait_until");
  if (!lua_isfunction(L, 1))
    scr_raise(L, "script.argument", "Write `wait_until(function() return self.ready end)`.",
              "`wait_until` needs a function.");
  lua_pushvalue(L, 1);
  lua_call(L, 0, 1);
  if (lua_toboolean(L, -1)) return 0;
  task->until_ref = lua_ref(L, 1);
  task->since = scr_of(L)->tick;
  task->wait = SCR_WAIT_UNTIL;
  return lua_yield(L, 0);
}

void scr_task_open(lua_State *L) {
  lua_pushcfunction(L, wait, "wait");
  lua_setglobal(L, "wait");
  lua_pushcfunction(L, wait_until, "wait_until");
  lua_setglobal(L, "wait_until");
}

// ---- Life ----

scr_task *scr_task_make(lua_State *L, scr_instance *instance, int args, uint64_t name,
                        scr_callback callback) {
  spfx_scripts *scripts = scr_of(L);
  lua_State *thread = lua_newthread(L);
  int ref = lua_ref(L, -1);
  lua_pop(L, 1);
  lua_setmemcat(thread, instance->module->memory_category);
  lua_xmove(L, thread, args + 1);
  scr_task *task = BAS_NEW(scripts->allocator, scr_task);
  *task = (scr_task){.instance = instance,
                     .module = instance->module,
                     .code = instance->module->code,
                     .entity = instance->entity,
                     .thread = thread,
                     .thread_ref = ref,
                     .until_ref = LUA_NOREF,
                     .name = name,
                     .callback = (uint8_t)callback};
  task->code->tasks++;
  instance->tasks++;
  BAS_PUSH(scripts->allocator, &scripts->tasks, task);
  return task;
}

// It begins now, or never will.
static void unqueue(scr_task *task) {
  if (task->queued) task->module->queued--;
  task->queued = false;
}

// The task has no owner any more. If it is running, it ends at its next wait.
static void let_go(scr_task *task) {
  if (task->instance) task->instance->tasks--;
  task->instance = NULL;
}

void scr_task_finish(spfx_scripts *scripts, scr_task *task) {
  let_go(task);
  if (!task->thread) return;
  unqueue(task);
  task->code->tasks--;
  task->thread = NULL;
  lua_unref(scripts->L, task->thread_ref);
  if (task->until_ref != LUA_NOREF) lua_unref(scripts->L, task->until_ref);
}

static void refuse_to_run(spfx_scripts *scripts, scr_task *task, lua_State *from) {
  scr_report(scripts, from ? from : scripts->running.thread, SPFX_ERROR, "script.recursion",
             "Look for scripts and functions that call each other without end, and give them a case in which "
             "they stop.",
             "\"%s\" was not run, because too many scripts are already running inside one another.",
             scr_module_name(task->module));
  if (task->callback == SCR_CALL_START) task->instance->cut_short = true;
  scr_task_finish(scripts, task);
}

scr_outcome scr_task_run(spfx_scripts *scripts, scr_task *task, lua_State *from, int args) {
  if (!scr_has_room(scripts)) {
    refuse_to_run(scripts, task, from);
    return SCR_FAILED;
  }
  scr_running who = {.module = task->module,
                     .path = task->code->blob.path,
                     .entity = task->entity,
                     .callback = (scr_callback)task->callback,
                     .task = task};
  unqueue(task);
  task->wait = SCR_WAIT_NONE;
  task->running = true;
  int status = scr_resume(scripts, task->thread, from, args, &who);
  task->running = false;
  if (status == LUA_OK) return SCR_DONE;
  if (status == LUA_YIELD && !task->instance) { // Cancelled from inside.
    scr_task_finish(scripts, task);
    return SCR_FAILED;
  }
  if (status == LUA_YIELD && task->wait != SCR_WAIT_NONE) return SCR_WAITING;
  scr_report_error(scripts, task->thread, &who);
  if (task->callback == SCR_CALL_START && scripts->limits.tripped && task->instance)
    task->instance->cut_short = true;
  scr_task_finish(scripts, task);
  return SCR_FAILED;
}

void scr_tasks_cancel(spfx_scripts *scripts, scr_instance *instance) {
  for (int i = 0; i < scripts->tasks.count && instance->tasks; i++) {
    scr_task *task = scripts->tasks.items[i];
    if (task->instance != instance) continue;
    if (task->running)
      let_go(task);
    else
      scr_task_finish(scripts, task);
  }
}

void scr_tasks_sweep(spfx_scripts *scripts) {
  int kept = 0;
  for (int i = 0; i < scripts->tasks.count; i++) {
    scr_task *task = scripts->tasks.items[i];
    if (task->thread)
      scripts->tasks.items[kept++] = task;
    else
      BAS_DELETE(scripts->allocator, task);
  }
  bool some = kept != scripts->tasks.count;
  scripts->tasks.count = kept;
  for (int i = 0; some && i < scripts->modules.count; i++)
    scr_code_release(scripts, scripts->modules.items[i]);
}

void scr_tasks_flooded(spfx_scripts *scripts, scr_module *module) {
  module->stopped = true;
  for (int i = 0; i < scripts->tasks.count; i++) {
    scr_task *task = scripts->tasks.items[i];
    if (task->module == module && task->queued) scr_task_finish(scripts, task);
  }
  spfx_diag diag = {.severity = SPFX_ERROR,
                    .code = "script.memory",
                    .hint = "Let each link of a chain begin at most one more, or give the chain an end. Save "
                            "the file to start the script again.",
                    .path = module->code->blob.path,
                    .asset = module->script};
  scr_report_plain(scripts, diag,
                   "Chains of `self:run` filled the script memory, so \"%s\" was stopped.",
                   scr_module_name(module));
  spfx_script_error event = {.entity = scripts->running.entity, .source = {module->script}};
  snprintf(event.message, sizeof(event.message), "Chains of `self:run` filled the script memory.");
  spfx_script_error_send(scripts->world, &event);
}

// ---- Waking ----

typedef enum task_test { TEST_FAILED, TEST_NOT_YET, TEST_TRUE } task_test;

static task_test test_until(spfx_scripts *scripts, const scr_task *task) {
  if (!scripts->test_thread) scr_thread_reset(scripts, &scripts->test_thread, &scripts->test_thread_ref);
  lua_State *thread = scripts->test_thread;
  if (!thread) return TEST_FAILED;
  scr_running who = {.module = task->module,
                     .path = task->code->blob.path,
                     .entity = task->entity,
                     .callback = SCR_CALL_SEQUENCE};
  lua_setmemcat(thread, task->module->memory_category);
  lua_getref(thread, task->until_ref);
  int status = scr_resume(scripts, thread, NULL, 0, &who);
  if (status == LUA_OK) {
    bool yes = lua_gettop(thread) && lua_toboolean(thread, 1);
    lua_settop(thread, 0);
    return yes ? TEST_TRUE : TEST_NOT_YET;
  }
  scr_report_error(scripts, thread, &who);
  scr_thread_reset(scripts, &scripts->test_thread, &scripts->test_thread_ref);
  return TEST_FAILED;
}

void scr_tasks_wake(spfx_scripts *scripts) {
  int count = scripts->tasks.count; // Those begun from here on wait for the next tick.
  for (int i = 0; i < count; i++) {
    scr_task *task = scripts->tasks.items[i];
    if (!task->instance || task->wait == SCR_WAIT_NONE || task->since == scripts->tick) continue;
    if (!scr_instance_runs(scripts, task->instance)) continue;
    if (task->wait == SCR_WAIT_TICKS && --task->ticks) continue;
    if (task->wait == SCR_WAIT_UNTIL) {
      task_test test = test_until(scripts, task);
      if (test == TEST_NOT_YET) continue;
      if (test == TEST_FAILED || !task->instance) {
        scr_task_finish(scripts, task);
        continue;
      }
      lua_unref(scripts->L, task->until_ref);
      task->until_ref = LUA_NOREF;
    }
    if (scr_task_run(scripts, task, NULL, 0) == SCR_DONE) scr_task_finish(scripts, task);
  }
}

// ---- The functions of self ----

// The instance to act on, or NULL after reporting that the script is gone from its entity.
static scr_instance *check_self(lua_State *L, const char *function, bool starts) {
  spfx_scripts *scripts = scr_of(L);
  const scr_self *self = lua_touserdatatagged(L, 1, SCR_TAG_SELF);
  if (starts) scr_check_not_in_frame(L, "self:", function);
  if (self->instance && !scr_instance_gone(scripts, self->instance)) return self->instance;
  if (starts)
    scr_report(scripts, L, SPFX_ERROR, "script.gone", "Check `self.entity.alive` first.",
               "`self:%s` was used after the entity or the script on it was removed. Nothing was started.",
               function);
  return NULL;
}

static uint64_t check_task_name(lua_State *L, const char *function) {
  size_t len;
  if (lua_type(L, 2) != LUA_TSTRING)
    scr_raise(L, "script.argument", NULL, "`self:%s` needs a name in quotes first.", function);
  const char *name = lua_tolstring(L, 2, &len);
  return bas_hash(name, len, 1) | 1;
}

static int start(lua_State *L, scr_instance *instance, int function, uint64_t name) {
  spfx_scripts *scripts = scr_of(L);
  if (!lua_isfunction(L, function))
    scr_raise(L, "script.argument", "Write `self:run(function() ... end)`.", "`self:%s` needs a function.",
              name ? "run_once" : "run");
  // A script stopped on the way out of a chain begins nothing more.
  if (!instance || instance->module->stopped) return 0;
  lua_settop(L, function);
  if (instance->tasks >= TASK_MANY && !instance->warned) {
    instance->warned = true;
    scr_report(scripts, L, SPFX_WARNING, "script.many-sequences", "Did you mean `self:run_once`?",
               "\"%s\" has more than %u sequences running at once.",
               spfx_entity_name(scripts->world, instance->entity), TASK_MANY);
  }
  scr_task *task = scr_task_make(L, instance, 0, name, SCR_CALL_SEQUENCE);
  if (!scr_has_room(scripts)) {
    // Nobody needs its result at once, so it begins at the next tick, as if it had waited until then.
    task->wait = SCR_WAIT_TICKS;
    task->ticks = 1;
    task->since = scripts->tick;
    task->queued = true;
    task->module->queued++;
    return 0;
  }
  if (scr_task_run(scripts, task, L, 0) == SCR_DONE) scr_task_finish(scripts, task);
  return 0;
}

int scr_self_run(lua_State *L) {
  return start(L, check_self(L, "run", true), 2, 0);
}

int scr_self_run_once(lua_State *L) {
  scr_instance *instance = check_self(L, "run_once", true);
  uint64_t name = check_task_name(L, "run_once");
  const spfx_scripts *scripts = scr_of(L);
  for (int i = 0; instance && i < scripts->tasks.count; i++)
    if (scripts->tasks.items[i]->instance == instance && scripts->tasks.items[i]->name == name) return 0;
  return start(L, instance, 3, name);
}

int scr_self_stop(lua_State *L) {
  spfx_scripts *scripts = scr_of(L);
  scr_instance *instance = check_self(L, "stop", false);
  uint64_t name = check_task_name(L, "stop");
  for (int i = 0; instance && i < scripts->tasks.count; i++) {
    scr_task *task = scripts->tasks.items[i];
    if (task->instance != instance || task->name != name) continue;
    if (task->running)
      let_go(task);
    else
      scr_task_finish(scripts, task);
  }
  return 0;
}
