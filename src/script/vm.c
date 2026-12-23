// The Luau state: how it is made, the one way into it, its limits and its garbage collection.
#include "script/script.h"

#include <SDL3/SDL_timer.h>

#include <stdio.h>

#define VM_CHECK_EVERY 16u // Safepoints between looks at the clock.
#define VM_CYCLE_FROM  ((size_t)4 << 20)

uint64_t scr_now_ns(const spfx_scripts *scripts) {
  return SDL_GetTicksNS() + scripts->clock_offset_ns;
}

// ---- Atoms ----

static bool is_identifier(const char *name, size_t len) {
  if (!len || len > SPFX_SCRIPT_MAX_NAME + 2 || (name[0] >= '0' && name[0] <= '9')) return false; // + "_x"
  for (size_t i = 0; i < len; i++) {
    char c = name[i];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'))
      return false;
  }
  return true;
}

static uint64_t atom_key(const char *name, size_t len) {
  uint64_t key = bas_hash(name, len, 0);
  return key ? key : 1;
}

int16_t scr_atom_find(const spfx_scripts *scripts, const char *name, size_t len) {
  uint64_t found = 0;
  if (!bas_map_get(&scripts->atom_index, atom_key(name, len), &found)) return -1;
  const char *text = scripts->atoms.items[found - 1];
  return strlen(text) == len && !memcmp(text, name, len) ? (int16_t)(found - 1) : -1;
}

int16_t scr_atom(spfx_scripts *scripts, const char *name, size_t len) {
  uint64_t key = atom_key(name, len);
  if (!is_identifier(name, len)) return -1;
  if (bas_map_get(&scripts->atom_index, key, NULL)) return scr_atom_find(scripts, name, len);
  if (scripts->atoms.count > INT16_MAX) return -1;
  const char *text = bas_arena_strdup(&scripts->atom_names, (spfx_str){name, len});
  BAS_PUSH(scripts->allocator, &scripts->atoms, text);
  bas_map_set(&scripts->atom_index, key, (uint64_t)scripts->atoms.count);
  return (int16_t)(scripts->atoms.count - 1);
}

const char *scr_atom_name(const spfx_scripts *scripts, int atom) {
  return atom >= 0 && atom < scripts->atoms.count ? scripts->atoms.items[atom] : "?";
}

static int16_t on_atom(lua_State *L, const char *text, size_t len) {
  return scr_atom(scr_of(L), text, len);
}

// ---- Limits ----

// Luau stops at 200 calls of its own from C, but counts from the thread that called, not from the coroutine
// it is in, and knows nothing of our functions and the program's in between. So the stack itself is measured.
// Beyond this limit come at most 200 KB that Luau takes before the next safepoint, and what one function of
// ours needs: 512 KB are enough for all of it.
#define VM_STACK_MAX ((size_t)128 << 10)

// The stack grows down on every system there is an engine for. The address of a local would not do: the
// address sanitizer may keep locals elsewhere.
static bool stack_is_deep(const spfx_scripts *scripts) {
  uintptr_t here = (uintptr_t)__builtin_frame_address(0), from = scripts->limits.stack_from;
  return here < from && from - here > VM_STACK_MAX;
}

bool scr_has_room(const spfx_scripts *scripts) {
  return !scripts->depth || (scripts->depth < SCR_MAX_NESTED && !stack_is_deep(scripts));
}

static bool heap_is_tight(const spfx_scripts *scripts) {
  return scripts->heap.used > scripts->heap.limit / 4 * 3;
}

static void recover_memory(spfx_scripts *scripts, lua_State *L);

static void check_limits(spfx_scripts *scripts, lua_State *L) {
  scr_limits *m = &scripts->limits;
  if (scripts->heap.over && !m->tripped) {
    recover_memory(scripts, L);
    if (scripts->heap.used > scripts->heap.limit) {
      scripts->heap.over = scripts->collector.after_oom = true; // If this is caught, it all begins again.
      lua_checkstack(L, 4);
      // In a link that another one began, with more than one waiting, the chain branches: it would go on
      // filling what this frees. A call or a sequence of its own only fails, whatever waits beside it.
      scr_module *module = scripts->running.module;
      if (scripts->running.task && scripts->depth > 1 && !module->stopped && module->queued > 1)
        scr_tasks_flooded(scripts, module);
      scr_raise_memory(L);
    }
  }
  if (!m->tripped) {
    if (!scripts->collector.automatic && heap_is_tight(scripts)) {
      // Only sets a number, so it is safe here. The next allocation starts to collect.
      scripts->collector.automatic = true;
      lua_gc(L, LUA_GCRESTART, 0);
    }
    uint64_t now = scr_now_ns(scripts);
    if (!m->started_ns) m->started_ns = now;
    if (m->steps > m->max_steps) {
      m->tripped = SCR_TRIP_STEPS;
    } else if (now - m->started_ns > m->max_ns) {
      m->tripped = SCR_TRIP_TIME;
    } else {
      uint64_t next = m->steps + (m->heavy ? 1 : VM_CHECK_EVERY);
      m->next_check = BAS_MIN(next, m->max_steps + 1);
      return;
    }
    m->next_check = 0;
    m->heavy = 0;
    m->where = scr_site_here(scripts, L);
  }
  lua_checkstack(L, 4);
  scr_raise(L, "script.too-long", NULL, "This ran too long.");
}

static void on_interrupt(lua_State *L, int gc) {
  if (gc >= 0) return; // Inside the collector nothing may be raised.
  spfx_scripts *scripts = scr_of(L);
  bool deep = stack_is_deep(scripts);
  if ((++scripts->limits.steps < scripts->limits.next_check && !deep) || !scripts->depth) return;
  if (deep && !scripts->limits.tripped) {
    lua_checkstack(L, 4);
    luaL_error(L, "C stack overflow"); // As Luau says it, so that it is told in the same words.
  }
  check_limits(scripts, L);
}

void scr_restart_steps(spfx_scripts *scripts) {
  // The clock is read at the first check, not here: most callbacks are far too short to need it.
  scripts->limits.steps = scripts->limits.started_ns = 0;
  scripts->limits.next_check =
      scripts->heap.over ? 0 : BAS_MIN(VM_CHECK_EVERY, scripts->limits.max_steps + 1);
  scripts->limits.tripped = SCR_TRIP_NONE;
  scripts->limits.heavy = 0;
}

// ---- Entry ----

bool scr_protect(spfx_scripts *scripts, lua_CFunction fn, void *ud) {
  lua_State *L = scripts->L;
  int top = lua_gettop(L);
  scripts->heap.reserve_open++;
  int status = lua_cpcall(L, fn, ud);
  scripts->heap.reserve_open--;
  if (status == LUA_OK) return true;
  if (status == LUA_ERRMEM) scripts->collector.after_oom = true;
  scr_report_error(scripts, L, &scripts->running);
  lua_settop(L, top);
  return false;
}

static int collect_all(lua_State *L) {
  lua_gc(L, LUA_GCCOLLECT, 0);
  return 0;
}

static void after_collection(spfx_scripts *scripts) {
  scr_collector *c = &scripts->collector;
  size_t used = scripts->heap.used, limit = scripts->heap.limit;
  c->in_cycle = false;
  c->automatic = heap_is_tight(scripts);
  // When most of the heap is in use for good, collecting everything every frame would help nobody.
  c->next_at =
      c->automatic ? used + (limit - BAS_MIN(used, limit)) / 2 : BAS_MAX(used + used / 2, VM_CYCLE_FROM);
  lua_gc(scripts->L, c->automatic ? LUA_GCRESTART : LUA_GCSTOP, 0);
}

// L is the state that is running, or the main one.
static void recover_memory(spfx_scripts *scripts, lua_State *L) {
  scripts->collector.after_oom = scripts->heap.over = false;
  scripts->heap.reserve_open++;
  int top = lua_gettop(L);
  if (lua_checkstack(L, 4) && lua_cpcall(L, collect_all, NULL) != LUA_OK) lua_settop(L, top);
  scripts->heap.reserve_open--;
  after_collection(scripts);
}

int scr_resume(spfx_scripts *scripts, lua_State *thread, lua_State *from, int args, const scr_running *who) {
  if (!scripts->depth) {
    if (scripts->collector.after_oom || scripts->heap.over) recover_memory(scripts, scripts->L);
    scr_restart_steps(scripts);
    scripts->limits.stack_from = (uintptr_t)__builtin_frame_address(0);
    scripts->entry++;
  }
  scr_running before = scripts->running;
  scripts->running = *who;
  scripts->running.thread = thread;
  scripts->depth++;
  bool sheet = who->module && who->module->code->blob.flags & SPFX_SCRIPT_IS_SHEET;
  spfx_author author = {.kind = sheet ? SPFX_AUTHOR_SHEET : SPFX_AUTHOR_SCRIPT, .path = who->path};
  spfx_author previous = spfx_author_begin(scripts->world, author);
  int status = lua_resume(thread, from ? from : before.thread, args);
  spfx_author_end(scripts->world, previous);
  scripts->depth--;
  scripts->running = before;
  if (status == LUA_ERRMEM) scripts->collector.after_oom = true;
  // A script that caught the limit's error and then returned has still gone over it.
  if (scripts->limits.tripped && (status == LUA_OK || status == LUA_YIELD)) status = LUA_ERRRUN;
  return status;
}

// ---- Threads ----

static int reset_thread(lua_State *L) {
  lua_resetthread(lua_tolightuserdata(L, 1));
  return 0;
}

typedef struct vm_new_thread {
  lua_State *thread;
  int ref;
} vm_new_thread;

static int new_thread(lua_State *L) {
  vm_new_thread *out = lua_tolightuserdata(L, 1);
  lua_State *thread = lua_newthread(L);
  out->ref = lua_ref(L, -1);
  out->thread = thread;
  return 0;
}

void scr_thread_reset(spfx_scripts *scripts, lua_State **thread, int *ref) {
  if (*thread) {
    if (lua_isthreadreset(*thread)) return;
    if (scr_protect(scripts, reset_thread, *thread)) return;
    lua_unref(scripts->L, *ref);
  }
  vm_new_thread made = {NULL, LUA_NOREF};
  if (!scr_protect(scripts, new_thread, &made)) made = (vm_new_thread){NULL, LUA_NOREF};
  *thread = made.thread;
  *ref = made.ref;
}

// ---- Garbage collection ----

static int collect_some(lua_State *L) {
  spfx_scripts *scripts = scr_of(L);
  uint64_t budget = (uint64_t)scripts->gc_budget_us * 1000, start = scr_now_ns(scripts);
  do {
    scripts->collector.in_cycle = true;
    if (lua_gc(L, LUA_GCSTEP, 0)) {
      after_collection(scripts);
      return 0;
    }
  } while (scr_now_ns(scripts) - start < budget);
  lua_gc(L, LUA_GCSTOP, 0);
  return 0;
}

static void warn_tight(spfx_scripts *scripts) {
  const scr_module *most = NULL;
  size_t held = 0;
  for (int i = 0; i < scripts->modules.count; i++) {
    size_t bytes = lua_totalbytes(scripts->L, scripts->modules.items[i]->memory_category);
    if (bytes > held) held = bytes, most = scripts->modules.items[i];
  }
  if (!most) return;
  spfx_diag diag = {.severity = SPFX_WARNING,
                    .code = "script.memory-low",
                    .hint = "Look for a table that only grows, or text put together in a loop.",
                    .path = most->code->blob.path,
                    .asset = most->script};
  scr_report_plain(scripts, diag,
                   "Scripts nearly used up their %.0f MB of memory. \"%s\" holds the most, %.1f MB.",
                   (double)scripts->heap.limit / (1 << 20), scr_module_name(most), (double)held / (1 << 20));
}

void scr_vm_collect(spfx_scripts *scripts) {
  scr_collector *c = &scripts->collector;
  uint64_t start = scr_now_ns(scripts);
  if (scripts->heap.over || (c->automatic && (scripts->heap.used >= c->next_at || !heap_is_tight(scripts)))) {
    scripts->stats.gc_over_budget++;
    recover_memory(scripts, scripts->L);
    if (heap_is_tight(scripts)) warn_tight(scripts); // Garbage is no reason to worry anyone.
  } else if (!c->automatic && (c->in_cycle || scripts->heap.used >= c->next_at)) {
    scripts->heap.reserve_open++;
    int top = lua_gettop(scripts->L);
    if (lua_cpcall(scripts->L, collect_some, NULL) != LUA_OK) {
      lua_settop(scripts->L, top);
      c->after_oom = true;
    }
    scripts->heap.reserve_open--;
  }
  scripts->stats.gc_us = (uint32_t)((scr_now_ns(scripts) - start) / 1000);
}

// ---- Life ----

static void on_panic(lua_State *L, int status) {
  (void)L;
  (void)status;
  bas_assert_failed("lua_resume or lua_cpcall", "A script error had nowhere to go.", __FILE__, __LINE__);
}

static int open_state(lua_State *L) {
  static const struct {
    const char *name;
    lua_CFunction open;
  } libraries[] = {{"", luaopen_base},
                   {LUA_COLIBNAME, luaopen_coroutine},
                   {LUA_TABLIBNAME, luaopen_table},
                   {LUA_STRLIBNAME, luaopen_string},
                   {LUA_MATHLIBNAME, luaopen_math},
                   {LUA_BITLIBNAME, luaopen_bit32},
                   {LUA_UTF8LIBNAME, luaopen_utf8},
                   {LUA_BUFFERLIBNAME, luaopen_buffer},
                   {LUA_VECLIBNAME, luaopen_vector}};
  for (int i = 0; i < BAS_COUNT(libraries); i++) {
    lua_pushcfunction(L, libraries[i].open, NULL);
    lua_pushstring(L, libraries[i].name);
    lua_call(L, 1, 0);
  }
  static const char *const removed[] = {"getfenv", "setfenv", "newproxy", "gcinfo", "collectgarbage"};
  for (int i = 0; i < BAS_COUNT(removed); i++) {
    lua_pushnil(L);
    lua_setglobal(L, removed[i]);
  }
  // Addresses differ between runs, and nothing in a script needs them.
  lua_setpointerencodekey(L, 0, 0, 0, 0);
  scr_library_open(L);
  scr_bind_open(L);
  scr_task_open(L);
  scr_dispatch_open(L);
  scr_bind_functions(L);
  luaL_sandbox(L);
  return 0;
}

bool scr_vm_open(spfx_scripts *scripts) {
  lua_State *L = scripts->L = lua_newstate(scr_heap_alloc, &scripts->heap);
  if (!L) {
    scr_report_plain(scripts, (spfx_diag){.severity = SPFX_ERROR, .code = "script.memory"},
                     "Scripts could not start: there is no memory for them.");
    return false;
  }
  lua_Callbacks *callbacks = lua_callbacks(L);
  callbacks->userdata = scripts;
  callbacks->useratom = on_atom;
  callbacks->interrupt = on_interrupt;
  callbacks->panic = on_panic;
  lua_gc(L, LUA_GCSTOP, 0);
  lua_gc(L, LUA_GCSETGOAL, 130);
  lua_gc(L, LUA_GCSETSTEPMUL, 400);
  lua_gc(L, LUA_GCSETSTEPSIZE, 4);
  scripts->collector.next_at = VM_CYCLE_FROM;
  return scr_protect(scripts, open_state, NULL);
}

void scr_vm_close(spfx_scripts *scripts) {
  if (scripts->L) lua_close(scripts->L);
  scripts->L = NULL;
  scr_heap_free(&scripts->heap);
}
