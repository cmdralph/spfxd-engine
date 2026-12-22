// Instances: one script on one entity. The world's rows decide which exist; this keeps what Luau needs for
// each, and notices rows that came, moved and went.
#include "script/script.h"

typedef struct inst_made {
  scr_module *module;
  spfx_entity entity;
  scr_self *self;
  int self_ref, state_ref, entity_ref;
} inst_made;

// Each reference is handed over at once, so that running out of memory halfway loses none.
static int make_values(lua_State *L) {
  inst_made *made = lua_tolightuserdata(L, 1);
  scr_self *self = lua_newuserdatataggedwithmetatable(L, sizeof(scr_self), SCR_TAG_SELF);
  *self = (scr_self){.entity = made->entity, .module = made->module};
  made->self_ref = lua_ref(L, -1);
  scr_push_entity(scr_of(L), L, made->entity);
  made->entity_ref = lua_ref(L, -1);
  scr_push_state(L, made->module->code);
  made->state_ref = lua_ref(L, -1);
  made->self = self;
  return 0;
}

static void drop_refs(spfx_scripts *scripts, int self_ref, int state_ref, int entity_ref) {
  if (self_ref != LUA_NOREF) lua_unref(scripts->L, self_ref);
  if (state_ref != LUA_NOREF) lua_unref(scripts->L, state_ref);
  if (entity_ref != LUA_NOREF) lua_unref(scripts->L, entity_ref);
}

static scr_instance *make_instance(spfx_scripts *scripts, scr_module *module, spfx_entity entity) {
  inst_made made = {.module = module,
                    .entity = entity,
                    .self_ref = LUA_NOREF,
                    .state_ref = LUA_NOREF,
                    .entity_ref = LUA_NOREF};
  if (!scr_protect(scripts, make_values, &made)) {
    drop_refs(scripts, made.self_ref, made.state_ref, made.entity_ref);
    return NULL;
  }
  scr_instance *instance = BAS_NEW(scripts->allocator, scr_instance);
  *instance = (scr_instance){.entity = entity,
                             .module = module,
                             .self = made.self,
                             .self_ref = made.self_ref,
                             .state_ref = made.state_ref,
                             .entity_ref = made.entity_ref,
                             .rows = UINT32_MAX};
  made.self->instance = instance;
  // Another virtual machine ran it before this one, as when the scripts of a world are made again.
  const scr_base *row = spfx_get(scripts->world, entity, module->type);
  if (row && row->started)
    ((scr_base *)spfx_edit_at(scripts->world, entity, module->type, NULL, 0))->started = false;
  bas_map_set(&module->by_entity, entity.id, (uint64_t)(uintptr_t)instance);
  return instance;
}

static void drop_instance(spfx_scripts *scripts, scr_instance *instance) {
  scr_tasks_cancel(scripts, instance);
  instance->self->instance = NULL; // A script may still hold it.
  drop_refs(scripts, instance->self_ref, instance->state_ref, instance->entity_ref);
  bas_map_remove(&instance->module->by_entity, instance->entity.id);
  BAS_DELETE(scripts->allocator, instance);
}

typedef struct inst_state {
  const scr_code *code;
  int ref;
} inst_state;

static int make_state(lua_State *L) {
  inst_state *state = lua_tolightuserdata(L, 1);
  scr_push_state(L, state->code);
  state->ref = lua_ref(L, -1);
  return 0;
}

// The script was taken off and put back, or the world was loaded over it: the same row, but a new beginning.
static void begin_anew(spfx_scripts *scripts, scr_instance *instance) {
  scr_tasks_cancel(scripts, instance);
  instance->started = instance->warned = instance->cut_short = false;
  inst_state state = {.code = instance->module->code, .ref = LUA_NOREF};
  if (!scr_protect(scripts, make_state, &state)) return;
  lua_unref(scripts->L, instance->state_ref);
  instance->state_ref = state.ref;
}

static scr_instance *lookup(const scr_module *module, spfx_entity entity) {
  uint64_t found = 0;
  bas_map_get(&module->by_entity, entity.id, &found);
  return (scr_instance *)(uintptr_t)found;
}

void scr_instances_sync(spfx_scripts *scripts, scr_module *module) {
  uint32_t stamp = ++scripts->sync;
  size_t size = module->code->binding.size;
  bool same = true;
  module->walk.count = 0;
  spfx_span span;
  for (uint32_t page = 0; spfx_page(scripts->world, module->type, page, &span); page++)
    for (uint32_t i = 0; i < span.count; i++) {
      if (span.skip[i] & WLD_ROW_REMOVED) continue;
      spfx_entity entity = span.entities[i];
      int at = module->walk.count;
      scr_instance *instance = at < module->instances.count ? module->instances.items[at] : NULL;
      if (!instance || instance->entity.id != entity.id) {
        same = false;
        instance = lookup(module, entity);
      }
      if (!instance) instance = make_instance(scripts, module, entity);
      if (!instance) continue;
      instance->row = (uint8_t *)(uintptr_t)span.data + i * size;
      instance->skip = &span.skip[i];
      instance->rows = scripts->rows ? scripts->rows : UINT32_MAX;
      instance->seen = stamp;
      if (instance->started && !((const scr_base *)instance->row)->started) begin_anew(scripts, instance);
      BAS_PUSH(scripts->allocator, &module->walk, instance);
    }
  module->synced = module->walk.count;
  if (same && module->walk.count == module->instances.count) return;
  for (int i = 0; i < module->instances.count; i++)
    if (module->instances.items[i]->seen != stamp) drop_instance(scripts, module->instances.items[i]);
  module->instances.count = 0;
  BAS_RESERVE(scripts->allocator, &module->instances, module->walk.count);
  if (module->walk.count)
    memcpy(module->instances.items, module->walk.items, sizeof(scr_instance *) * (size_t)module->walk.count);
  module->instances.count = module->walk.count;
}

const scr_base *scr_instance_row(const spfx_scripts *scripts, const scr_instance *instance) {
  if (scr_row_is_current(scripts, instance))
    return *instance->skip & WLD_ROW_REMOVED ? NULL : (const scr_base *)instance->row;
  return spfx_get(scripts->world, instance->entity, instance->module->type);
}

bool scr_instance_gone(const spfx_scripts *scripts, const scr_instance *instance) {
  const scr_base *row = scr_instance_row(scripts, instance);
  return !row || row->started != instance->started;
}

bool scr_instance_runs(const spfx_scripts *scripts, const scr_instance *instance) {
  const scr_base *row = scr_instance_row(scripts, instance);
  return row && row->started == instance->started && !row->disabled && !instance->module->stopped &&
         spfx_active(scripts->world, instance->entity);
}

scr_instance *scr_instance_of(spfx_scripts *scripts, scr_module *module, spfx_entity entity) {
  const scr_base *row = spfx_get(scripts->world, entity, module->type);
  if (!row) return NULL;
  scr_instance *instance = lookup(module, entity);
  if (!instance) {
    instance = make_instance(scripts, module, entity);
    if (instance)
      BAS_PUSH(scripts->allocator, &module->instances, instance); // The next sync finds its row and place.
  } else if (instance->started && !row->started) {
    begin_anew(scripts, instance);
  }
  return instance;
}

void scr_add_needs(spfx_scripts *scripts, const scr_module *module, spfx_entity entity) {
  const scr_blob *blob = &module->code->blob;
  if (!blob->need_count) return;
  spfx_author previous = spfx_author_begin(
      scripts->world,
      (spfx_author){.kind = SPFX_AUTHOR_SCRIPT, .path = blob->path, .object = module->script});
  for (uint32_t i = 0; i < blob->need_count; i++) {
    spfx_type type = spfx_type_named(scripts->world, scr_blob_need(blob, i));
    if (type && !spfx_has(scripts->world, entity, type))
      spfx_add_at(scripts->world, entity, type, NULL, NULL, 0);
  }
  spfx_author_end(scripts->world, previous);
}

typedef struct inst_start {
  scr_instance *instance;
  scr_task *task;
} inst_start;

static int make_start(lua_State *L) {
  inst_start *start = lua_tolightuserdata(L, 1);
  lua_getref(L, start->instance->module->code->start_ref);
  lua_getref(L, start->instance->self_ref);
  start->task = scr_task_make(L, start->instance, 1, 0, SCR_CALL_START);
  return 0;
}

void scr_instance_start(spfx_scripts *scripts, scr_instance *instance) {
  if (instance->started) return;
  scr_module *module = instance->module;
  scr_add_needs(scripts, module, instance->entity);
  // Before it runs, so that a `start` that fails is not run again every tick.
  ((scr_base *)spfx_edit_at(scripts->world, instance->entity, module->type, NULL, 0))->started = true;
  instance->started = true;
  if (module->code->start_ref == LUA_NOREF) return;
  inst_start start = {.instance = instance};
  if (scr_protect(scripts, make_start, &start) && scr_task_run(scripts, start.task, NULL, 1) == SCR_DONE)
    scr_task_finish(scripts, start.task);
}

uint32_t scr_instances_restart(spfx_scripts *scripts, scr_module *module, bool only_cut_short) {
  uint32_t count = 0;
  for (int i = 0; i < module->instances.count; i++) {
    scr_instance *instance = module->instances.items[i];
    if ((only_cut_short && !instance->cut_short) || scr_instance_gone(scripts, instance)) continue;
    scr_tasks_cancel(scripts, instance);
    if (instance->started)
      ((scr_base *)spfx_edit_at(scripts->world, instance->entity, module->type, NULL, 0))->started = false;
    instance->started = instance->warned = instance->cut_short = false;
    count++;
  }
  return count;
}
