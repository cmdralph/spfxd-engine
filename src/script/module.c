// Files: one checked payload, run once in globals of its own, and what it left behind.
#include "script/script.h"

#include <stdio.h>

#define STATE_DEPTH    16  // Tables within tables in the value of spfx.state.
#define SNAPSHOT_TABLE 256 // Entries of a file's own table that are compared on reload.

typedef struct load_work {
  scr_code *code;
  lua_State *thread;
  int thread_ref;
  uint8_t category;
  bool refused;              // Luau did not accept the bytecode; its message is on the thread.
  BAS_ARRAY(scr_prop) extra; // entity, state and need properties. The names are Luau's.
} load_work;

// ---- The properties of self ----

// "scripts/player.luau" -> "player"
static void name_of_path(const char *path, char out[SPFX_SCRIPT_MAX_NAME + 1]) {
  const char *slash = strrchr(path, '/'), *start = slash ? slash + 1 : path;
  size_t len = BAS_MIN(strcspn(start, "."), SPFX_SCRIPT_MAX_NAME);
  memcpy(out, start, len);
  out[len] = 0;
}

static void bind_self(spfx_scripts *scripts, scr_code *code, const spfx_type_info *type,
                      const scr_prop *extra, uint32_t extra_count) {
  uint32_t base = spfx_registry_type(scripts->registry, SPFX_TYPE_SCRIPT)->field_count;
  char name[SPFX_SCRIPT_MAX_NAME + 1];
  name_of_path(code->blob.path, name);
  spfx_type_info own = *type;
  own.name = name;
  own.fields += base; // The engine's own fields are not the script's to change.
  own.field_count -= base;
  scr_binding_init(scripts, &code->binding, &own, extra_count);
  for (uint32_t i = 0; i < extra_count; i++) {
    scr_prop *prop = scr_binding_add(&code->binding, extra[i].name, extra[i].kind);
    prop->state = extra[i].state;
    prop->need = extra[i].need;
  }
  scr_binding_index(&code->binding);
}

void scr_code_relayout(spfx_scripts *scripts, scr_code *code, const spfx_type_info *type) {
  scr_binding old = code->binding;
  uint32_t first = old.prop_count;
  while (first && old.props[first - 1].kind >= SCR_KIND_OWNER) first--; // They were added last.
  bind_self(scripts, code, type, old.props + first, old.prop_count - first);
  scr_binding_free(&old);
}

// ---- State ----

// Replaces the table on top of the stack by a copy of its own, tables within it included.
static void copy_table(lua_State *L, int depth) {
  if (depth > STATE_DEPTH)
    scr_raise(L, "script.state-too-deep", "Tables may not contain themselves here.",
              "The value given to `spfx.state` has more than %d tables inside each other.", STATE_DEPTH);
  luaL_checkstack(L, 6, NULL);
  int from = lua_gettop(L);
  lua_newtable(L);
  for (int at = 0; (at = lua_rawiter(L, from, at)) >= 0;) {
    if (lua_istable(L, -1)) copy_table(L, depth + 1);
    lua_rawset(L, from + 1);
  }
  if (lua_getmetatable(L, from)) lua_setmetatable(L, from + 1);
  lua_remove(L, from);
}

void scr_push_state(lua_State *L, const scr_code *code) {
  lua_createtable(L, (int)code->state_count, 0);
  if (!code->state_count) return;
  lua_getref(L, code->state_ref);
  for (int i = 1; i <= (int)code->state_count; i++) {
    lua_rawgeti(L, -1, i);
    if (lua_istable(L, -1)) copy_table(L, 1);
    lua_rawseti(L, -3, i);
  }
  lua_pop(L, 1);
}

// ---- The file's own locals ----
//
// Loading a file again makes its locals anew, and what the game had put in them is gone. To say so, their
// values are noted after loading and compared before the next load.

enum { SNAP_FUNCTION = 1, SNAP_INDEX, SNAP_VALUE, SNAP_COPY, SNAP_SIZE = 4 };

// Pushes a flat copy of the table at `index`, or false if it is no table or a large one.
static void push_flat_copy(lua_State *L, int index) {
  if (!lua_istable(L, index)) {
    lua_pushboolean(L, false);
    return;
  }
  lua_newtable(L);
  int copy = lua_gettop(L), count = 0;
  for (int at = 0; (at = lua_rawiter(L, index, at)) >= 0;) {
    if (count++ >= SNAPSHOT_TABLE) {
      lua_settop(L, copy - 1);
      lua_pushboolean(L, false);
      return;
    }
    lua_rawset(L, copy);
  }
}

static bool same_entries(lua_State *L, int table, int copy) {
  int left = 0;
  for (int at = 0; (at = lua_rawiter(L, copy, at)) >= 0; lua_pop(L, 2)) left++;
  for (int at = 0; (at = lua_rawiter(L, table, at)) >= 0;) {
    lua_pushvalue(L, -2);
    lua_rawget(L, copy);
    bool same = left-- > 0 && lua_rawequal(L, -1, -2);
    lua_pop(L, 3);
    if (!same) return false;
  }
  return left == 0;
}

// Adds the function on top of the stack to the queue unless it was there before. Takes it.
static void enqueue(lua_State *L, int queue, int seen) {
  lua_pushvalue(L, -1);
  lua_rawget(L, seen);
  bool known = !lua_isnil(L, -1);
  lua_pop(L, 1);
  if (known || lua_iscfunction(L, -1)) {
    lua_pop(L, 1);
    return;
  }
  lua_pushvalue(L, -1);
  lua_pushboolean(L, true);
  lua_rawset(L, seen);
  lua_rawseti(L, queue, lua_objlen(L, queue) + 1);
}

// Pushes the notes about every local that the functions of the exported table can reach.
static void push_snapshot(lua_State *L, int exports) {
  luaL_checkstack(L, 12, NULL);
  lua_newtable(L);
  int notes = lua_gettop(L), queue = notes + 1, seen = notes + 2, next = 0;
  lua_newtable(L);
  lua_newtable(L);
  for (int at = 0; (at = lua_rawiter(L, exports, at)) >= 0;) {
    if (lua_isfunction(L, -1))
      enqueue(L, queue, seen);
    else
      lua_pop(L, 1);
    lua_pop(L, 1);
  }
  for (int i = 1; i <= lua_objlen(L, queue); i++) {
    lua_rawgeti(L, queue, i);
    int function = lua_gettop(L);
    const char *name;
    for (int n = 1; (name = lua_getupvalue(L, function, n)); n++) {
      if (lua_isfunction(L, -1)) {
        enqueue(L, queue, seen);
        continue;
      }
      if (*name) { // A release build has no names, and nobody to tell.
        push_flat_copy(L, function + 1);
        lua_rawseti(L, notes, next + SNAP_COPY);
        lua_pushvalue(L, -1);
        lua_rawseti(L, notes, next + SNAP_VALUE);
        lua_pushvalue(L, function);
        lua_rawseti(L, notes, next + SNAP_FUNCTION);
        lua_pushinteger(L, n);
        lua_rawseti(L, notes, next + SNAP_INDEX);
        next += SNAP_SIZE;
      }
      lua_pop(L, 1);
    }
    lua_pop(L, 1);
  }
  lua_settop(L, notes);
}

static void add_name(char *out, size_t size, const char *name) {
  char quoted[80];
  snprintf(quoted, sizeof(quoted), "`%.64s`", name);
  size_t len = strlen(out);
  if (!strstr(out, quoted) && len + strlen(quoted) + 3 <= size)
    snprintf(out + len, size - len, "%s%s", len ? ", " : "", quoted);
}

void scr_changed_locals(lua_State *L, const scr_code *code, char *out, size_t size) {
  *out = 0;
  luaL_checkstack(L, 12, NULL);
  lua_getref(L, code->snapshot_ref);
  int notes = lua_gettop(L);
  for (int at = 0;; at += SNAP_SIZE) {
    lua_rawgeti(L, notes, at + SNAP_FUNCTION);
    if (!lua_isfunction(L, -1)) break;
    lua_rawgeti(L, notes, at + SNAP_INDEX);
    const char *name = lua_getupvalue(L, notes + 1, (int)lua_tointeger(L, notes + 2));
    lua_rawgeti(L, notes, at + SNAP_VALUE);
    lua_rawgeti(L, notes, at + SNAP_COPY);
    bool same = lua_rawequal(L, notes + 3, notes + 4) != 0;
    if (same && lua_istable(L, notes + 5)) same = same_entries(L, notes + 3, notes + 5);
    if (!same && name) add_name(out, size, name);
    lua_settop(L, notes);
  }
  lua_settop(L, notes - 1);
}

// ---- Loading ----

static int load_chunk(lua_State *L) {
  load_work *work = lua_tolightuserdata(L, 1);
  scr_code *code = work->code;
  lua_State *thread = lua_newthread(L);
  work->thread_ref = lua_ref(L, -1);
  work->thread = thread;
  lua_setmemcat(thread, work->category);
  luaL_sandboxthread(thread);
  code->env = lua_topointer(thread, LUA_GLOBALSINDEX);
  lua_pushvalue(thread, LUA_GLOBALSINDEX);
  code->env_ref = lua_ref(thread, -1);
  lua_pop(thread, 1);
  char name[LUA_IDSIZE + 1];
  snprintf(name, sizeof(name), "=%s", code->blob.path);
  work->refused = luau_load(thread, name, (const char *)code->blob.code.ptr, code->blob.code.len, 0) != 0;
  if (work->refused && !strcmp(lua_tostring(thread, -1), "not enough memory")) {
    scr_of(L)->collector.after_oom = true;
    lua_xmove(thread, L, 1);
    lua_error(L);
  }
  return 0;
}

static int function_ref(lua_State *L, int exports, const char *name) {
  int ref = LUA_NOREF;
  int type = lua_rawgetfield(L, exports, name);
  if (type == LUA_TFUNCTION)
    ref = lua_ref(L, -1);
  else if (type != LUA_TNIL)
    scr_raise(L, "script.bad-file", NULL, "`%s` has to be a function, because the engine calls it.", name);
  lua_pop(L, 1);
  return ref;
}

// The marker is on top of the stack.
static void read_marker(lua_State *L, load_work *work, const char *name, int state) {
  spfx_scripts *scripts = scr_of(L);
  if (lua_rawgetfield(L, -1, "need") != LUA_TSTRING) {
    lua_pop(L, 1);
    scr_prop prop = {.kind = SCR_KIND_STATE, .name = name, .state = work->code->state_count++};
    BAS_PUSH(scripts->allocator, &work->extra, prop);
    lua_rawgeti(L, -1, 1);
    lua_rawseti(L, state, (int)work->code->state_count);
    return;
  }
  const char *component = lua_tostring(L, -1);
  spfx_type type = spfx_registry_find(scripts->registry, component);
  scr_binding *binding = type ? scr_binding_of(scripts, type) : NULL;
  if (!binding || !binding->size)
    scr_raise(L, "script.unknown-component", "Check the spelling.",
              "`spfx.need.%.64s`: there is no component of that name.", component);
  scr_prop prop = {.kind = SCR_KIND_NEED, .name = name, .need = binding};
  BAS_PUSH(scripts->allocator, &work->extra, prop);
  scr_binding_anchor(L, binding);
  lua_pop(L, 1);
}

// Takes what the file returned: its functions, and the declarations that live in Luau.
static int read_exports(lua_State *L) {
  load_work *work = lua_tolightuserdata(L, 1);
  scr_code *code = work->code;
  if (lua_gettop(work->thread) != 1 || !lua_istable(work->thread, 1))
    scr_raise(L, "script.bad-file", "End it with `return Player`, the table your functions are in.",
              "A script has to return one table.");
  lua_xmove(work->thread, L, 1);
  int exports = lua_gettop(L);
  code->exports_ref = lua_ref(L, exports);
  code->start_ref = function_ref(L, exports, "start");
  code->tick_ref = function_ref(L, exports, "tick");
  code->frame_ref = function_ref(L, exports, "frame");

  lua_newtable(L);
  int state = lua_gettop(L);
  int type = lua_rawgetfield(L, exports, "fields");
  if (type == LUA_TTABLE) {
    int fields = lua_gettop(L);
    for (int at = 0; (at = lua_rawiter(L, fields, at)) >= 0; lua_settop(L, fields))
      if (lua_type(L, -2) == LUA_TSTRING && scr_is_marker(L, lua_gettop(L)))
        read_marker(L, work, lua_tostring(L, -2), state);
  } else if (type != LUA_TNIL) {
    scr_raise(L, "script.bad-file", "Write `Player.fields = spfx.fields { ... }`.",
              "`fields` has to be a table.");
  }
  lua_settop(L, state);
  code->state_ref = lua_ref(L, -1);
  scr_push_state(L, code); // Copied once here, so that later only memory can stop it.
  lua_settop(L, exports);
  push_snapshot(L, exports);
  code->snapshot_ref = lua_ref(L, -1);
  return 0;
}

static int keep_names(lua_State *L) {
  scr_binding_anchor(L, lua_tolightuserdata(L, 1));
  return 0;
}

static bool check_parts(spfx_scripts *scripts, const scr_code *code) {
  const scr_blob *blob = &code->blob;
  spfx_diag diag = {.severity = SPFX_ERROR, .path = blob->path, .asset = blob->info.script};
  if (blob->require_count) {
    diag.code = "script.not-available";
    scr_report_plain(scripts, diag, "`require` is not available yet.");
    return false;
  }
  for (uint32_t i = 0; i < blob->need_count; i++) {
    const char *name = scr_blob_need(blob, i);
    spfx_type type = spfx_registry_find(scripts->registry, name);
    if (type && spfx_registry_type(scripts->registry, type)->size) continue;
    diag.code = "script.unknown-component";
    diag.hint = "Check the spelling.";
    scr_report_plain(scripts, diag, "`spfx.need.%s`: there is no component of that name.", name);
    return false;
  }
  return true;
}

static bool run_file(spfx_scripts *scripts, load_work *work) {
  scr_code *code = work->code;
  scripts->resolving = true;
  bool ok = scr_protect(scripts, load_chunk, work);
  scripts->resolving = false;
  if (!ok) return false;
  if (work->refused) {
    const char *why = lua_tostring(work->thread, -1);
    spfx_diag diag = {.severity = SPFX_ERROR,
                      .code = "script.bad-code",
                      .hint = "Build the project again.",
                      .path = code->blob.path,
                      .asset = code->blob.info.script};
    scr_report_plain(scripts, diag, "The compiled script can't be used: %.300s", why ? why : "it is damaged");
    return false;
  }
  scr_running who = {.path = code->blob.path, .callback = SCR_CALL_LOAD};
  if (scr_resume(scripts, work->thread, NULL, 0, &who) != LUA_OK) {
    scr_report_error(scripts, work->thread, &who);
    return false;
  }
  scr_prop owner = {.kind = SCR_KIND_OWNER, .name = "entity"};
  BAS_PUSH(scripts->allocator, &work->extra, owner);
  if (!scr_protect(scripts, read_exports, work)) return false;
  code->type = scr_describe_type(&code->memory, scripts->registry, &code->blob);
  bind_self(scripts, code, &code->type, work->extra.items, (uint32_t)work->extra.count);
  return scr_protect(scripts, keep_names, &code->binding);
}

scr_code *scr_code_load(spfx_scripts *scripts, spfx_bytes payload, uint8_t memory_category) {
  scr_code *code = BAS_NEW(scripts->allocator, scr_code);
  code->exports_ref = code->start_ref = code->tick_ref = code->frame_ref = LUA_NOREF;
  code->env_ref = code->state_ref = code->snapshot_ref = LUA_NOREF;
  bas_arena_init(&code->memory, scripts->allocator, 4096);
  code->size = payload.len;
  code->bytes = bas_alloc(scripts->allocator, payload.len + 1);
  if (payload.len) memcpy(code->bytes, payload.ptr, payload.len);
  load_work work = {.code = code, .thread_ref = LUA_NOREF, .category = memory_category};
  bool ok = scr_blob_open((spfx_bytes){code->bytes, code->size}, scripts->diag, &code->blob) &&
            check_parts(scripts, code);
  if (ok) {
    scr_running before = scripts->running;
    scripts->running = (scr_running){.path = code->blob.path, .callback = SCR_CALL_LOAD};
    scripts->loading = code;
    ok = run_file(scripts, &work);
    scripts->loading = NULL;
    scripts->running = before;
  }
  if (work.thread_ref != LUA_NOREF) lua_unref(scripts->L, work.thread_ref);
  BAS_ARRAY_FREE(scripts->allocator, &work.extra);
  if (ok) return code;
  scr_code_free(scripts, code);
  return NULL;
}

// ---- Life ----

void scr_code_free(spfx_scripts *scripts, scr_code *code) {
  const int refs[] = {code->exports_ref, code->start_ref, code->tick_ref,    code->frame_ref,
                      code->env_ref,     code->state_ref, code->snapshot_ref};
  for (int i = 0; scripts->L && i < BAS_COUNT(refs); i++)
    if (refs[i] != LUA_NOREF) lua_unref(scripts->L, refs[i]);
  scr_binding_free(&code->binding);
  bas_arena_free(&code->memory);
  bas_free(scripts->allocator, code->bytes, code->size + 1);
  BAS_DELETE(scripts->allocator, code);
}

void scr_code_release(spfx_scripts *scripts, scr_module *module) {
  for (scr_code **at = &module->code->next; *at;) {
    scr_code *old = *at;
    if (old->tasks) {
      at = &old->next;
      continue;
    }
    *at = old->next;
    scr_code_free(scripts, old);
  }
}

void scr_module_free(spfx_scripts *scripts, scr_module *module) {
  for (int i = 0; i < module->instances.count; i++)
    BAS_DELETE(scripts->allocator, module->instances.items[i]);
  BAS_ARRAY_FREE(scripts->allocator, &module->instances);
  BAS_ARRAY_FREE(scripts->allocator, &module->walk);
  bas_map_free(&module->by_entity);
  for (scr_code *code = module->code, *next; code; code = next) {
    next = code->next;
    scr_code_free(scripts, code);
  }
  BAS_DELETE(scripts->allocator, module);
}

scr_module *scr_module_find(const spfx_scripts *scripts, spfx_id script) {
  for (int i = 0; i < scripts->modules.count; i++)
    if (scripts->modules.items[i]->script.value == script.value) return scripts->modules.items[i];
  return NULL;
}

const char *scr_module_name(const scr_module *module) {
  return module->code->binding.name;
}
