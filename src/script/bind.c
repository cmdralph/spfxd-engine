// Types as scripts see them. One implementation over the registry's descriptions serves engine, project and
// script types alike: a property is found by the atom of its name and read or written in the world's own row.
#include "script/script.h"

#include <stdio.h>

// ---- Bindings ----

static const char *copy_text(scr_binding *b, const char *text) {
  return text ? bas_arena_strdup(&b->memory, bas_str(text)) : NULL;
}

scr_prop *scr_binding_add(scr_binding *b, const char *name, int kind) {
  scr_prop *prop = &b->props[b->prop_count++];
  *prop = (scr_prop){
      .atom = scr_atom(b->scripts, name, strlen(name)), .kind = (uint8_t)kind, .name = copy_text(b, name)};
  return prop;
}

static int parts_of(spfx_kind kind) {
  return kind == SPFX_KIND_VEC2 ? 2 : kind == SPFX_KIND_VEC3 ? 3 : kind == SPFX_KIND_RECT ? 4 : 0;
}

static bool has_field(const spfx_type_info *info, const char *name) {
  for (uint32_t i = 0; i < info->field_count; i++)
    if (!strcmp(info->fields[i].name, name)) return true;
  return false;
}

// A type's own field always wins over a part made up here.
static void add_parts(scr_binding *b, const spfx_type_info *info, const spfx_field_info *field) {
  const char *letters = field->kind == SPFX_KIND_RECT ? "xywh" : "xyz";
  for (int i = 0; i < parts_of(field->kind); i++) {
    char name[260];
    snprintf(name, sizeof(name), "%s_%c", field->name, letters[i]);
    if (has_field(info, name)) continue;
    scr_prop *part = scr_binding_add(b, name, SPFX_KIND_F32);
    part->offset = field->offset + 4 * (uint32_t)i;
    part->size = 4;
  }
}

void scr_binding_init(spfx_scripts *scripts, scr_binding *b, const spfx_type_info *info, uint32_t extra) {
  bas_arena_init(&b->memory, scripts->allocator, 1024);
  b->scripts = scripts;
  b->type = info->id;
  b->size = info->size;
  b->name = copy_text(b, info->name);
  uint32_t room = extra;
  for (uint32_t i = 0; i < info->field_count; i++) room += 1 + (uint32_t)parts_of(info->fields[i].kind);
  b->props = BAS_ARENA_ARRAY(&b->memory, scr_prop, room);
  b->prop_count = 0;
  for (uint32_t i = 0; i < info->field_count; i++) {
    const spfx_field_info *field = &info->fields[i];
    if (field->count > 1) continue; // Scripts have no way to read an array yet.
    if (field->kind != SPFX_KIND_RECT) {
      scr_prop *prop = scr_binding_add(b, field->name, field->kind);
      prop->offset = field->offset;
      prop->size = field->size;
      prop->asset = copy_text(b, field->asset);
      prop->value_count = field->value_count;
      spfx_value_info *values = BAS_ARENA_ARRAY(&b->memory, spfx_value_info, field->value_count);
      for (uint32_t v = 0; v < field->value_count; v++)
        values[v] =
            (spfx_value_info){.name = copy_text(b, field->values[v].name), .value = field->values[v].value};
      prop->values = values;
    }
    add_parts(b, info, field);
  }
}

void scr_binding_index(scr_binding *b) {
  uint32_t capacity = 4;
  while (capacity < b->prop_count * 2) capacity *= 2;
  b->mask = capacity - 1;
  b->slots = BAS_ARENA_ARRAY(&b->memory, uint16_t, capacity);
  for (uint32_t i = 0; i < b->prop_count; i++) {
    uint32_t at = (uint32_t)b->props[i].atom & b->mask;
    while (b->slots[at]) at = (at + 1) & b->mask;
    b->slots[at] = (uint16_t)(i + 1);
  }
}

void scr_binding_free(scr_binding *b) {
  if (b->scripts) bas_arena_free(&b->memory);
  *b = (scr_binding){0};
}

// A text nobody holds is collected and made again on the next read. These are read every tick.
void scr_binding_anchor(lua_State *L, const scr_binding *b) {
  lua_getref(L, b->scripts->names_ref);
  for (uint32_t i = 0; i < b->prop_count; i++)
    for (uint32_t v = 0; v < b->props[i].value_count; v++) {
      lua_pushboolean(L, true);
      lua_rawsetfield(L, -2, b->props[i].values[v].name);
    }
  lua_pop(L, 1);
}

const scr_prop *scr_binding_find(const scr_binding *b, const char *name) {
  int atom = b->prop_count ? scr_atom_find(b->scripts, name, strlen(name)) : -1;
  return atom < 0 ? NULL : scr_binding_prop(b, atom);
}

scr_binding *scr_binding_of(spfx_scripts *scripts, spfx_type type) {
  if (type >= SPFX_MAX_TYPES) return NULL;
  if (scripts->binding_of[type]) return scripts->bindings.items[scripts->binding_of[type] - 1];
  const spfx_type_info *info = spfx_registry_type(scripts->registry, type);
  if (!info) return NULL;
  scr_binding *b = BAS_NEW(scripts->allocator, scr_binding);
  scr_binding_init(scripts, b, info, 0);
  scr_binding_index(b);
  bas_map_init(&b->refs.index, scripts->allocator);
  BAS_PUSH(scripts->allocator, &scripts->bindings, b);
  scripts->binding_of[type] = (uint16_t)scripts->bindings.count;
  return b;
}

// Types keep their name while ids and layouts may change, as when a C module is built again.
void scr_bind_check(spfx_scripts *scripts) {
  uint32_t epoch = wld_registry_layout_epoch(scripts->registry);
  if (epoch == scripts->registry_epoch) return;
  scripts->registry_epoch = epoch;
  memset(scripts->binding_of, 0, sizeof(scripts->binding_of));
  for (int i = 0; i < scripts->atom_types.count; i++) scripts->atom_types.items[i] = 0;
  for (int i = 0; i < scripts->bindings.count; i++) {
    scr_binding *b = scripts->bindings.items[i];
    spfx_type type = spfx_registry_find(scripts->registry, b->name);
    if (!type) continue; // Types never leave a registry.
    scr_ref_set refs = b->refs;
    bas_arena old = b->memory;
    scr_binding_init(scripts, b, spfx_registry_type(scripts->registry, type), 0);
    scr_binding_index(b);
    b->refs = refs;
    bas_arena_free(&old);
    scripts->binding_of[type] = (uint16_t)(i + 1);
  }
  for (int i = 0; i < scripts->modules.count; i++) {
    scr_module *module = scripts->modules.items[i];
    char name[SCR_TYPE_NAME_SIZE];
    scr_type_name(module->script, name);
    module->type = spfx_registry_find(scripts->registry, name);
    // The scripts of another world may have loaded a newer version of the file into the same registry.
    scr_code_relayout(scripts, module->code, spfx_registry_type(scripts->registry, module->type));
  }
}

// ---- Userdata of entities, each made once ----

int scr_ref_find(const scr_ref_set *set, spfx_entity entity) {
  uint64_t at = 0;
  return bas_map_get(&set->index, entity.id, &at) ? set->entries.items[at - 1].ref : LUA_NOREF;
}

void scr_ref_add(spfx_scripts *scripts, lua_State *L, scr_ref_set *set, spfx_entity entity) {
  int ref = lua_ref(L, -1);
  BAS_PUSH(scripts->allocator, &set->entries, (scr_ref_entry){entity, ref});
  bas_map_set(&set->index, entity.id, (uint64_t)set->entries.count);
}

void scr_ref_free(spfx_scripts *scripts, scr_ref_set *set) {
  BAS_ARRAY_FREE(scripts->allocator, &set->entries);
  bas_map_free(&set->index);
}

static void sweep(spfx_scripts *scripts, scr_ref_set *set) {
  for (int left = BAS_MIN(64, set->entries.count); left > 0 && set->entries.count; left--) {
    if (set->sweep >= set->entries.count) set->sweep = 0;
    scr_ref_entry *entry = &set->entries.items[set->sweep];
    if (spfx_alive(scripts->world, entry->entity)) {
      set->sweep++;
      continue;
    }
    lua_unref(scripts->L, entry->ref);
    bas_map_remove(&set->index, entry->entity.id);
    *entry = set->entries.items[--set->entries.count];
    if (set->sweep < set->entries.count) bas_map_set(&set->index, entry->entity.id, (uint64_t)set->sweep + 1);
  }
}

void scr_bind_sweep(spfx_scripts *scripts) {
  sweep(scripts, &scripts->entity_refs);
  for (int i = 0; i < scripts->bindings.count; i++) sweep(scripts, &scripts->bindings.items[i]->refs);
}

void scr_push_entity(spfx_scripts *scripts, lua_State *L, spfx_entity entity) {
  int ref = entity.id ? scr_ref_find(&scripts->entity_refs, entity) : scripts->none_ref;
  if (ref != LUA_NOREF) {
    lua_getref(L, ref);
    return;
  }
  scr_entity *made = lua_newuserdatataggedwithmetatable(L, sizeof(scr_entity), SCR_TAG_ENTITY);
  made->entity = entity;
  if (spfx_alive(scripts->world, entity)) scr_ref_add(scripts, L, &scripts->entity_refs, entity);
}

void scr_push_component(spfx_scripts *scripts, lua_State *L, scr_binding *binding, spfx_entity entity) {
  int ref = scr_ref_find(&binding->refs, entity);
  if (ref != LUA_NOREF) {
    lua_getref(L, ref);
    return;
  }
  scr_component *made = lua_newuserdatataggedwithmetatable(L, sizeof(scr_component), SCR_TAG_COMPONENT);
  *made = (scr_component){entity, binding};
  scr_ref_add(scripts, L, &binding->refs, entity);
}

// ---- Properties ----

static _Noreturn void no_field(lua_State *L, const char *owner, const char *name) {
  scr_raise(L, "script.unknown-field", "Check the spelling, or declare it in `spfx.fields`.",
            "`%.64s` has no field `%.64s`.", owner, name);
}

// Luau keeps `slot` with the instruction, so a property that was found once is found again at once.
static const scr_prop *find_prop(lua_State *L, const scr_binding *b, int atom, uint16_t *slot) {
  uint32_t guess = (uint32_t)*slot - 1;
  if (guess < b->prop_count && b->props[guess].atom == atom) return &b->props[guess];
  const scr_prop *prop = b->prop_count ? scr_binding_prop(b, atom) : NULL;
  if (!prop) no_field(L, b->name, scr_atom_name(b->scripts, atom));
  *slot = (uint16_t)(prop - b->props + 1);
  return prop;
}

static void report_missing(spfx_scripts *scripts, lua_State *L, spfx_entity entity, const scr_binding *b,
                           const char *field) {
  if (!spfx_alive(scripts->world, entity)) {
    scr_report_dead(scripts, L, entity, field);
    return;
  }
  scr_report(scripts, L, SPFX_ERROR, "script.no-component", "Check it first, as in `if entity.sprite then`.",
             "You used `%s` of `%s`, but \"%s\" does not have it any more.", field, b->name,
             spfx_entity_name(scripts->world, entity));
}

static const uint8_t *self_row(const spfx_scripts *scripts, const scr_self *self) {
  const scr_instance *instance = self->instance;
  if (instance && scr_row_is_current(scripts, instance) && !(*instance->skip & WLD_ROW_REMOVED))
    return instance->row;
  return spfx_get(scripts->world, self->entity, self->module->type);
}

static void self_get(lua_State *L, void *data, int atom, uint16_t *slot, int tag) {
  (void)tag;
  const scr_self *self = data;
  const scr_binding *b = &self->module->code->binding;
  spfx_scripts *scripts = b->scripts;
  const scr_prop *prop = find_prop(L, b, atom, slot);
  switch (prop->kind) {
  case SCR_KIND_OWNER:
    if (self->instance)
      lua_getref(L, self->instance->entity_ref);
    else
      scr_push_entity(scripts, L, self->entity);
    return;
  case SCR_KIND_STATE:
    if (!self->instance) {
      lua_pushnil(L);
      return;
    }
    lua_getref(L, self->instance->state_ref);
    lua_rawgeti(L, -1, (int)prop->state + 1);
    return;
  case SCR_KIND_NEED: scr_push_component(scripts, L, prop->need, self->entity); return;
  default: break;
  }
  const uint8_t *row = self_row(scripts, self);
  if (row) {
    scr_push_field(scripts, L, row + prop->offset, prop);
    return;
  }
  report_missing(scripts, L, self->entity, b, prop->name);
  scr_push_zero(scripts, L, prop);
}

static void self_set(lua_State *L, void *data, int atom, uint16_t *slot, int tag) {
  (void)tag;
  const scr_self *self = data;
  const scr_binding *b = &self->module->code->binding;
  spfx_scripts *scripts = b->scripts;
  const scr_prop *prop = find_prop(L, b, atom, slot);
  if (prop->kind == SCR_KIND_OWNER || prop->kind == SCR_KIND_NEED)
    scr_raise(L, "script.read-only", NULL, "`self.%s` can't be replaced.", prop->name);
  if (prop->kind == SCR_KIND_STATE) {
    if (!self->instance) return;
    lua_getref(L, self->instance->state_ref);
    lua_pushvalue(L, 3);
    lua_rawseti(L, -2, (int)prop->state + 1);
    return;
  }
  if (!self_row(scripts, self)) {
    report_missing(scripts, L, self->entity, b, prop->name);
    return;
  }
  uint8_t *row = spfx_edit_at(scripts->world, self->entity, self->module->type, NULL, 0);
  scr_check_field(scripts, L, 3, prop, row + prop->offset);
}

static int self_call(lua_State *L, void *data, int atom, uint16_t *slot, int tag) {
  (void)slot;
  (void)tag;
  switch (atom) {
  case SCR_ATOM_run: return scr_self_run(L);
  case SCR_ATOM_run_once: return scr_self_run_once(L);
  case SCR_ATOM_stop: return scr_self_stop(L);
  default: break;
  }
  const scr_self *self = data;
  const char *name = scr_atom_name(scr_of(L), atom);
  scr_raise(L, "script.unknown-method",
            "Functions of a script are called with a dot: `Player.hurt(self, 1)`.",
            "`self` has no function `%.64s`; `%s` may have one.", name, scr_module_name(self->module));
}

static void component_get(lua_State *L, void *data, int atom, uint16_t *slot, int tag) {
  (void)tag;
  const scr_component *component = data;
  const scr_binding *b = component->binding;
  const scr_prop *prop = find_prop(L, b, atom, slot);
  const uint8_t *row = spfx_get(b->scripts->world, component->entity, b->type);
  if (row) {
    scr_push_field(b->scripts, L, row + prop->offset, prop);
    return;
  }
  report_missing(b->scripts, L, component->entity, b, prop->name);
  scr_push_zero(b->scripts, L, prop);
}

static void component_set(lua_State *L, void *data, int atom, uint16_t *slot, int tag) {
  (void)tag;
  const scr_component *component = data;
  const scr_binding *b = component->binding;
  const scr_prop *prop = find_prop(L, b, atom, slot);
  if (!spfx_get(b->scripts->world, component->entity, b->type)) {
    report_missing(b->scripts, L, component->entity, b, prop->name);
    return;
  }
  uint8_t *row = spfx_edit_at(b->scripts->world, component->entity, b->type, NULL, 0);
  scr_check_field(b->scripts, L, 3, prop, row + prop->offset);
}

static int component_call(lua_State *L, void *data, int atom, uint16_t *slot, int tag) {
  (void)slot;
  (void)tag;
  const scr_component *component = data;
  scr_raise(L, "script.unknown-method", NULL, "`%s` has no function `%.64s`.", component->binding->name,
            scr_atom_name(scr_of(L), atom));
}

// ---- Metatables ----

// The same access by an ordinary metamethod, which Luau falls back to when a name is worked out at run time
// or one line has met values of several types. The upvalues are the function and the tag.
static void check_same_tag(lua_State *L) {
  int tag = (int)lua_tointeger(L, lua_upvalueindex(2));
  if (lua_userdatatag(L, 1) != tag)
    scr_raise(L, "script.wrong-type", NULL, "This value has no such property.");
}

static int key_atom(lua_State *L) {
  size_t len = 0;
  const char *name = lua_type(L, 2) == LUA_TSTRING ? lua_tolstring(L, 2, &len) : NULL;
  int atom = name ? scr_atom_find(scr_of(L), name, len) : -1;
  if (atom >= 0) return atom;
  scr_raise(L, "script.unknown-field", "Check the spelling.", "There is no property `%.64s`.",
            name ? name : luaL_typename(L, 2));
}

static int index_slow(lua_State *L) {
  const scr_access *access = lua_tolightuserdata(L, lua_upvalueindex(1));
  check_same_tag(L);
  uint16_t slot = 0;
  access->get(L, lua_touserdata(L, 1), key_atom(L), &slot, lua_userdatatag(L, 1));
  return 1;
}

static int newindex_slow(lua_State *L) {
  const scr_access *access = lua_tolightuserdata(L, lua_upvalueindex(1));
  check_same_tag(L);
  uint16_t slot = 0;
  access->set(L, lua_touserdata(L, 1), key_atom(L), &slot, lua_userdatatag(L, 1));
  return 0;
}

static int namecall_slow(lua_State *L) {
  const scr_access *access = lua_tolightuserdata(L, lua_upvalueindex(1));
  check_same_tag(L);
  int atom = -1;
  const char *name = lua_namecallatom(L, &atom);
  if (atom < 0)
    scr_raise(L, "script.unknown-method", "Check the spelling.", "There is no function `%.64s`.",
              name ? name : "?");
  uint16_t slot = 0;
  return access->call(L, lua_touserdata(L, 1), atom, &slot, lua_userdatatag(L, 1));
}

static int same_entity(lua_State *L) {
  const scr_entity *a = lua_touserdata(L, 1), *b = lua_touserdata(L, 2); // Each of the three starts with one.
  bool same = a == b;
  if (!same && a && b && lua_userdatatag(L, 1) == lua_userdatatag(L, 2)) {
    same = a->entity.id == b->entity.id;
    if (lua_userdatatag(L, 1) == SCR_TAG_COMPONENT)
      same = same && ((const scr_component *)a)->binding == ((const scr_component *)b)->binding;
    if (lua_userdatatag(L, 1) == SCR_TAG_SELF)
      same = same && ((const scr_self *)a)->module == ((const scr_self *)b)->module;
  }
  lua_pushboolean(L, same);
  return 1;
}

void scr_make_metatable(lua_State *L, int tag, const scr_access *access) {
  const struct {
    const char *name;
    lua_CFunction function;
  } functions[] = {{"__index", access->get ? index_slow : NULL},
                   {"__newindex", access->set ? newindex_slow : NULL},
                   {"__namecall", access->call ? namecall_slow : NULL},
                   {"__eq", access->equal ? same_entity : NULL},
                   {"__tostring", access->text}};
  lua_newtable(L);
  for (int i = 0; i < BAS_COUNT(functions); i++) {
    if (!functions[i].function) continue;
    lua_pushlightuserdata(L, (void *)(uintptr_t)access);
    lua_pushinteger(L, tag);
    lua_pushcclosure(L, functions[i].function, functions[i].name, 2);
    lua_setfield(L, -2, functions[i].name);
  }
  lua_pushstring(L, access->type);
  lua_setfield(L, -2, "__type");
  lua_pushliteral(L, "locked");
  lua_setfield(L, -2, "__metatable");
  lua_setreadonly(L, -1, true);
  lua_ref(L, -1); // Luau does not keep it alive itself.
  lua_setuserdatametatable(L, tag);
  lua_registeruserdatadirectaccess(L, tag, access->get, access->set, access->call);
}

void scr_check_world(lua_State *L) {
  if (scr_of(L)->running.callback == SCR_CALL_LOAD)
    scr_raise(L, "script.not-at-load", "Move this into `start`.",
              "The world can't be used here: this line runs while the file loads, before there is a scene.");
}

void scr_check_not_in_frame(lua_State *L, const char *prefix, const char *name) {
  if (scr_of(L)->phase == SCR_FRAMING)
    scr_raise(L, "script.not-in-frame", "Do it in `tick`, or in a sequence.",
              "`%s%s` can't be used in `frame`, which only changes how things look.", prefix, name);
}

void scr_bind_open(lua_State *L) {
  static const scr_access self = {
      .type = "Self", .get = self_get, .set = self_set, .call = self_call, .equal = true};
  static const scr_access component = {
      .type = "Component", .get = component_get, .set = component_set, .call = component_call, .equal = true};
  spfx_scripts *scripts = scr_of(L);
  lua_newtable(L);
  scripts->names_ref = lua_ref(L, -1);
  lua_pop(L, 1);
  scr_make_metatable(L, SCR_TAG_SELF, &self);
  scr_make_metatable(L, SCR_TAG_COMPONENT, &component);
  scr_entity_open(L);
  scr_world_open(L);
}

void scr_bind_close(spfx_scripts *scripts) {
  for (int i = 0; i < scripts->bindings.count; i++) {
    scr_binding *b = scripts->bindings.items[i];
    scr_ref_free(scripts, &b->refs);
    scr_binding_free(b);
    BAS_DELETE(scripts->allocator, b);
  }
  BAS_ARRAY_FREE(scripts->allocator, &scripts->bindings);
  BAS_ARRAY_FREE(scripts->allocator, &scripts->assets);
  BAS_ARRAY_FREE(scripts->allocator, &scripts->atom_types);
  scr_ref_free(scripts, &scripts->entity_refs);
  bas_map_free(&scripts->methods);
}

// ---- Schema functions ----

int scr_call_function(lua_State *L, uint32_t index, int first) {
  spfx_scripts *scripts = scr_of(L);
  scr_check_world(L);
  const spfx_function_info *info = spfx_registry_function(scripts->registry, index);
  if (info->result == SPFX_KIND_NONE) scr_check_not_in_frame(L, "", info->name); // An action, not a question.
  // The function may call scripts, and they this again, so large arguments don't lie on the stack.
  _Alignas(16) uint8_t few[256], result[16] = {0};
  uint8_t *args = few;
  if (info->size > sizeof(few)) {
    int last = first + (int)info->param_count - 1;
    luaL_checkstack(L, BAS_MAX(last - lua_gettop(L), 0) + 4, NULL);
    lua_settop(L, last); // One that is missing must not turn out to be this block.
    args = (uint8_t *)(((uintptr_t)lua_newuserdata(L, info->size + 15) + 15) & ~(uintptr_t)15);
  }
  memset(args, 0, info->size);
  for (uint32_t i = 0; i < info->param_count; i++) {
    const spfx_field_info *param = &info->params[i];
    scr_prop prop = {.kind = (uint8_t)param->kind,
                     .size = param->size,
                     .name = param->name,
                     .asset = param->asset,
                     .values = param->values,
                     .value_count = param->value_count};
    scr_check_field(scripts, L, first + (int)i, &prop, args + param->offset);
  }
  spfx_kind kind = info->result;
  spfx_author previous = scr_author_here(scripts, L);
  info->call(scripts->world, args, result);
  spfx_author_end(scripts->world, previous);
  if (kind == SPFX_KIND_NONE) return 0;
  scr_push_field(scripts, L, result, &(scr_prop){.kind = (uint8_t)kind, .asset = ""});
  return 1;
}

static int call_global(lua_State *L) {
  return scr_call_function(L, (uint32_t)lua_tointeger(L, lua_upvalueindex(1)), 1);
}

static bool can_bind(const spfx_function_info *info) {
  if (info->result == SPFX_KIND_ENUM || info->result == SPFX_KIND_STRING || info->result == SPFX_KIND_RECT)
    return false;
  for (uint32_t i = 0; i < info->param_count; i++)
    if (info->params[i].count > 1 || info->params[i].kind == SPFX_KIND_RECT) return false;
  return true;
}

void scr_bind_functions(lua_State *L) {
  spfx_scripts *scripts = scr_of(L);
  const spfx_function_info *info;
  int frozen = lua_getreadonly(L, LUA_GLOBALSINDEX);
  while ((info = spfx_registry_function(scripts->registry, scripts->function_count))) {
    uint32_t index = scripts->function_count;
    int16_t atom = scr_atom(scripts, info->name, strlen(info->name));
    if (can_bind(info) && atom >= 0) {
      if (info->param_count && info->params[0].kind == SPFX_KIND_ENTITY) {
        if (!scr_is_member(atom)) bas_map_set(&scripts->methods, (uint64_t)atom + 1, index);
      } else {
        bool taken = lua_getglobal(L, info->name) != LUA_TNIL;
        lua_pop(L, 1);
        if (!taken) {
          lua_pushinteger(L, (int)index);
          lua_pushcclosure(L, call_global, scr_atom_name(scripts, atom), 1);
          lua_setreadonly(L, LUA_GLOBALSINDEX, false);
          lua_setglobal(L, info->name); // If this raises, the table stays open until the next call ends well.
          lua_setreadonly(L, LUA_GLOBALSINDEX, frozen);
        }
      }
    }
    scripts->function_count++;
  }
}

spfx_author scr_author_here(spfx_scripts *scripts, lua_State *L) {
  scr_site site = scr_site_here(scripts, L);
  const scr_module *module = scripts->running.module;
  bool sheet = module && module->code->blob.flags & SPFX_SCRIPT_IS_SHEET;
  spfx_author author = {.kind = sheet ? SPFX_AUTHOR_SHEET : SPFX_AUTHOR_SCRIPT,
                        .path = site.path,
                        .line = site.line,
                        .object = site.object};
  return spfx_author_begin(scripts->world, author);
}
