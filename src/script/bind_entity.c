// The entity as scripts see it: its transform, name, tree, components and the variables of its scripts.
#include "script/script.h"

#include <stdio.h>

static const scr_prop prop_vector[] = {{.kind = SPFX_KIND_VEC3, .size = 12, .name = "position"},
                                       {.kind = SPFX_KIND_VEC3, .size = 12, .name = "rotation"},
                                       {.kind = SPFX_KIND_VEC3, .size = 12, .name = "scale"}};
static const scr_prop prop_number[] = {{.kind = SPFX_KIND_F32, .size = 4, .name = "x"},
                                       {.kind = SPFX_KIND_F32, .size = 4, .name = "y"},
                                       {.kind = SPFX_KIND_F32, .size = 4, .name = "z"},
                                       {.kind = SPFX_KIND_F32, .size = 4, .name = "angle"}};

void scr_report_dead(spfx_scripts *scripts, lua_State *L, spfx_entity entity, const char *what) {
  if (entity.id)
    scr_report(scripts, L, SPFX_ERROR, "script.dead-entity",
               "Check `entity.alive` first, above all after a wait.",
               "You used `%s` of an entity that is gone.", what);
  else
    scr_report(scripts, L, SPFX_ERROR, "script.no-entity",
               "Choose one in the inspector, or check `entity.alive` first.",
               "You used `%s` of an entity field that is empty.", what);
}

// "Coin", or a description if it has no name.
static const char *name_of(const spfx_scripts *scripts, spfx_entity entity) {
  const char *name = spfx_entity_name(scripts->world, entity);
  return *name ? name : "this entity";
}

static spfx_type type_of_atom(spfx_scripts *scripts, int atom) {
  while (scripts->atom_types.count <= atom) BAS_PUSH(scripts->allocator, &scripts->atom_types, 0);
  spfx_type type = scripts->atom_types.items[atom];
  if (!type) {
    type = spfx_registry_find(scripts->registry, scr_atom_name(scripts, atom));
    scripts->atom_types.items[atom] = type;
  }
  return type;
}

// ---- Properties ----

// Where in the transform a property lies. False if it is no part of it.
static bool in_transform(int atom, uint32_t *offset, const scr_prop **prop) {
  switch (atom) {
  case SCR_ATOM_position:
    *offset = offsetof(spfx_transform, position);
    *prop = &prop_vector[0];
    return true;
  case SCR_ATOM_rotation:
    *offset = offsetof(spfx_transform, rotation);
    *prop = &prop_vector[1];
    return true;
  case SCR_ATOM_scale:
    *offset = offsetof(spfx_transform, scale);
    *prop = &prop_vector[2];
    return true;
  case SCR_ATOM_x:
    *offset = offsetof(spfx_transform, position.x);
    *prop = &prop_number[0];
    return true;
  case SCR_ATOM_y:
    *offset = offsetof(spfx_transform, position.y);
    *prop = &prop_number[1];
    return true;
  case SCR_ATOM_z:
    *offset = offsetof(spfx_transform, position.z);
    *prop = &prop_number[2];
    return true;
  case SCR_ATOM_angle:
    *offset = offsetof(spfx_transform, rotation.z);
    *prop = &prop_number[3];
    return true;
  default: return false;
  }
}

static _Noreturn void no_property(lua_State *L, const char *name) {
  scr_raise(L, "script.unknown-field",
            "Check the spelling. A variable of a script is read with `entity:get`.",
            "Entities have no property or component `%.64s`.", name);
}

static int entity_call(lua_State *L, void *data, int atom, uint16_t *slot, int tag);

// `local hurt = entity.hurt`, to be called with an entity later.
static int call_function_value(lua_State *L) {
  scr_entity *entity = lua_touserdatatagged(L, 1, SCR_TAG_ENTITY);
  if (!entity)
    scr_raise(L, "script.argument", "Call it with a colon.", "The first value has to be an entity.");
  uint16_t slot = 0;
  return entity_call(L, entity, lua_tointeger(L, lua_upvalueindex(1)), &slot, SCR_TAG_ENTITY);
}

static void get_component(spfx_scripts *scripts, lua_State *L, spfx_entity entity, int atom) {
  const char *name = scr_atom_name(scripts, atom);
  // A function hides a component of the same name, as in the type definitions the editor checks with.
  if (scr_is_member(atom) || bas_map_get(&scripts->methods, (uint64_t)atom + 1, NULL)) {
    lua_pushinteger(L, atom);
    lua_pushcclosure(L, call_function_value, name, 1);
    return;
  }
  spfx_type type = type_of_atom(scripts, atom);
  scr_binding *binding = type && type != SPFX_TYPE_TRANSFORM ? scr_binding_of(scripts, type) : NULL;
  if (!binding) no_property(L, name);
  if (!binding->size)
    scr_raise(L, "script.tag", NULL, "`%.64s` is a tag. Use `entity:has(\"%.64s\")`.", name, name);
  if (spfx_get(scripts->world, entity, type)) {
    if (scr_ref_find(&binding->refs, entity) == LUA_NOREF) scr_binding_anchor(L, binding);
    scr_push_component(scripts, L, binding, entity);
    return;
  }
  if (!spfx_alive(scripts->world, entity)) scr_report_dead(scripts, L, entity, name);
  lua_pushnil(L);
}

static void entity_get(lua_State *L, void *data, int atom, uint16_t *slot, int tag) {
  (void)slot;
  (void)tag;
  spfx_scripts *scripts = scr_of(L);
  spfx_entity entity = ((const scr_entity *)data)->entity;
  const scr_prop *prop;
  uint32_t offset;
  if (in_transform(atom, &offset, &prop)) {
    const uint8_t *transform = (const uint8_t *)spfx_transform_get(scripts->world, entity);
    if (transform) {
      scr_push_field(scripts, L, transform + offset, prop);
      return;
    }
    scr_report_dead(scripts, L, entity, prop->name);
    scr_push_zero(scripts, L, prop);
    return;
  }
  switch (atom) {
  case SCR_ATOM_alive: lua_pushboolean(L, spfx_alive(scripts->world, entity)); return;
  case SCR_ATOM_active: lua_pushboolean(L, spfx_active(scripts->world, entity)); return;
  case SCR_ATOM_name:
    if (!spfx_alive(scripts->world, entity)) scr_report_dead(scripts, L, entity, "name");
    lua_pushstring(L, spfx_entity_name(scripts->world, entity));
    return;
  case SCR_ATOM_parent: {
    spfx_entity parent = spfx_parent(scripts->world, entity);
    if (!parent.id && !spfx_alive(scripts->world, entity)) scr_report_dead(scripts, L, entity, "parent");
    if (parent.id)
      scr_push_entity(scripts, L, parent);
    else
      lua_pushnil(L);
    return;
  }
  default: get_component(scripts, L, entity, atom); return;
  }
}

static void entity_set(lua_State *L, void *data, int atom, uint16_t *slot, int tag) {
  (void)slot;
  (void)tag;
  spfx_scripts *scripts = scr_of(L);
  spfx_entity entity = ((const scr_entity *)data)->entity;
  const scr_prop *prop;
  uint32_t offset;
  if (in_transform(atom, &offset, &prop)) {
    float value[3];
    scr_check_field(scripts, L, 3, prop, value);
    if (!spfx_transform_get(scripts->world, entity)) {
      scr_report_dead(scripts, L, entity, prop->name);
      return;
    }
    uint8_t *transform = (uint8_t *)spfx_transform_edit_at(scripts->world, entity, NULL, 0);
    memcpy(transform + offset, value, prop->size);
    return;
  }
  const char *name = scr_atom_name(scripts, atom);
  if (atom != SCR_ATOM_active && atom != SCR_ATOM_name) {
    if (atom == SCR_ATOM_alive || atom == SCR_ATOM_parent || type_of_atom(scripts, atom))
      scr_raise(L, "script.read-only", atom == SCR_ATOM_alive ? "Use `entity:despawn()`." : NULL,
                "`entity.%.64s` can't be set.", name);
    no_property(L, name);
  }
  static const scr_prop prop_active = {.kind = SPFX_KIND_BOOL, .size = 1, .name = "active"};
  uint8_t on = 0;
  if (atom == SCR_ATOM_active) scr_check_not_in_frame(L, "", name);
  if (atom == SCR_ATOM_active) scr_check_field(scripts, L, 3, &prop_active, &on);
  if (atom == SCR_ATOM_name && lua_type(L, 3) != LUA_TSTRING)
    scr_raise(L, "script.wrong-type", "Use `tostring`.", "`name` is a text.");
  if (!spfx_alive(scripts->world, entity)) {
    scr_report_dead(scripts, L, entity, name);
    return;
  }
  spfx_author previous = scr_author_here(scripts, L);
  if (atom == SCR_ATOM_active)
    spfx_set_active_at(scripts->world, entity, on != 0, NULL, 0);
  else
    spfx_set_name_at(scripts->world, entity, lua_tostring(L, 3), NULL, 0);
  spfx_author_end(scripts->world, previous);
}

// ---- Functions ----

static const char *check_name(lua_State *L, int index, const char *function) {
  size_t len;
  if (lua_type(L, index) != LUA_TSTRING)
    scr_raise(L, "script.argument", NULL, "`entity:%s` needs a name in quotes.", function);
  const char *name = lua_tolstring(L, index, &len);
  if (!len || memchr(name, 0, len))
    scr_raise(L, "script.argument", NULL, "`entity:%s` got an empty name.", function);
  return name;
}

// Reads { field = value } into a copy of the component. Nothing in the world changes if one is wrong.
static void check_fields(spfx_scripts *scripts, lua_State *L, int index, const scr_binding *binding,
                         uint8_t *bytes) {
  lua_pushnil(L);
  while (lua_next(L, index)) {
    const scr_prop *prop =
        lua_type(L, -2) == LUA_TSTRING ? scr_binding_find(binding, lua_tostring(L, -2)) : NULL;
    if (!prop)
      scr_raise(L, "script.unknown-field", "Check the spelling.", "`%s` has no field `%.64s`.", binding->name,
                lua_type(L, -2) == LUA_TSTRING ? lua_tostring(L, -2) : "that is no text");
    scr_check_field(scripts, L, lua_gettop(L), prop, bytes + prop->offset);
    lua_pop(L, 1);
  }
}

// Not inlined, because its large buffer would be on the stack in every call of a function of an entity.
__attribute__((noinline)) static int entity_add(lua_State *L, spfx_scripts *scripts, spfx_entity entity) {
  const char *name = check_name(L, 2, "add");
  spfx_type type = spfx_type_named(scripts->world, name);
  bool fields = !lua_isnoneornil(L, 3);
  if (fields) luaL_checktype(L, 3, LUA_TTABLE);
  if (type == SPFX_TYPE_TRANSFORM) return 0;
  if (strchr(name, ':')) // Those are the names of script types.
    scr_raise(L, "script.argument", NULL, "\"%.64s\" can't be the name of a tag.", name);
  const scr_binding *binding = type ? scr_binding_of(scripts, type) : NULL;
  _Alignas(16) uint8_t bytes[SPFX_MAX_COMPONENT_SIZE];
  bool write = fields && binding && binding->size;
  if (fields && !write) {
    lua_pushnil(L);
    if (lua_next(L, 3))
      scr_raise(L, "script.tag", "Check the spelling of the component.",
                "\"%.64s\" is not a component, so it can't have fields.", name);
  }
  if (write) {
    const void *from = spfx_get(scripts->world, entity, type);
    if (!from) from = spfx_registry_type(scripts->registry, type)->defaults;
    if (from)
      memcpy(bytes, from, binding->size);
    else
      memset(bytes, 0, binding->size);
    check_fields(scripts, L, 3, binding, bytes);
  }
  spfx_author previous = scr_author_here(scripts, L);
  if (!type) type = spfx_tag(scripts->world, name);
  if (type) {
    spfx_add_at(scripts->world, entity, type, NULL, NULL, 0);
    if (write) memcpy(spfx_edit_at(scripts->world, entity, type, NULL, 0), bytes, binding->size);
  }
  spfx_author_end(scripts->world, previous);
  return 0;
}

static int entity_children(lua_State *L, spfx_scripts *scripts, spfx_entity entity) {
  int count = 0;
  for (spfx_entity e = spfx_first_child(scripts->world, entity); e.id;
       e = spfx_next_sibling(scripts->world, e))
    count++;
  lua_createtable(L, count, 0);
  int at = 1;
  for (spfx_entity e = spfx_first_child(scripts->world, entity); e.id;
       e = spfx_next_sibling(scripts->world, e)) {
    scr_push_entity(scripts, L, e);
    lua_rawseti(L, -2, at++);
  }
  return 1;
}

// The first script on the entity, in run order, that declares this variable.
static const scr_prop *find_variable(lua_State *L, spfx_scripts *scripts, spfx_entity entity,
                                     const char *name, spfx_type *type) {
  for (int i = 0; i < scripts->modules.count; i++) {
    const scr_module *module = scripts->modules.items[i];
    if (!spfx_has(scripts->world, entity, module->type)) continue;
    const scr_prop *prop = scr_binding_find(&module->code->binding, name);
    if (!prop || prop->kind >= SCR_KIND_OWNER) continue;
    *type = module->type;
    return prop;
  }
  scr_raise(L, "script.unknown-variable", "Check the spelling, and that the script is on the entity.",
            "No script on \"%s\" has a variable `%.64s`.", name_of(scripts, entity), name);
}

static int entity_variable(lua_State *L, spfx_scripts *scripts, spfx_entity entity, bool write) {
  spfx_type type;
  const scr_prop *prop = find_variable(L, scripts, entity, check_name(L, 2, write ? "set" : "get"), &type);
  if (write) {
    uint8_t *row = spfx_edit_at(scripts->world, entity, type, NULL, 0);
    scr_check_field(scripts, L, 3, prop, row + prop->offset);
    return 0;
  }
  scr_push_field(scripts, L, (const uint8_t *)spfx_get(scripts->world, entity, type) + prop->offset, prop);
  return 1;
}

static int entity_despawn(lua_State *L, spfx_scripts *scripts, spfx_entity entity) {
  spfx_author previous = scr_author_here(scripts, L);
  spfx_despawn_at(scripts->world, entity, NULL, 0);
  spfx_author_end(scripts->world, previous);
  return 0;
}

static int entity_teleport(lua_State *L, spfx_scripts *scripts, spfx_entity entity) {
  spfx_vec3 position;
  scr_check_field(scripts, L, 2, &prop_vector[0], &position);
  spfx_author previous = scr_author_here(scripts, L);
  spfx_teleport_at(scripts->world, entity, position, NULL, 0);
  spfx_author_end(scripts->world, previous);
  return 0;
}

static int call_method(lua_State *L, spfx_scripts *scripts, spfx_entity entity, int atom) {
  if (atom == SCR_ATOM_add || atom == SCR_ATOM_remove || atom == SCR_ATOM_despawn ||
      atom == SCR_ATOM_teleport)
    scr_check_not_in_frame(L, "", scr_atom_name(scripts, atom));
  switch (atom) {
  case SCR_ATOM_add: return entity_add(L, scripts, entity);
  case SCR_ATOM_despawn: return entity_despawn(L, scripts, entity);
  case SCR_ATOM_children: return entity_children(L, scripts, entity);
  case SCR_ATOM_teleport: return entity_teleport(L, scripts, entity);
  case SCR_ATOM_get: return entity_variable(L, scripts, entity, false);
  case SCR_ATOM_set: return entity_variable(L, scripts, entity, true);
  case SCR_ATOM_remove: {
    spfx_type type = spfx_type_named(scripts->world, check_name(L, 2, "remove"));
    if (type == SPFX_TYPE_TRANSFORM)
      scr_raise(L, "script.argument", NULL, "Every entity has a transform. It can't be removed.");
    if (!type) return 0;
    spfx_author previous = scr_author_here(scripts, L);
    spfx_remove_at(scripts->world, entity, type, NULL, 0);
    spfx_author_end(scripts->world, previous);
    return 0;
  }
  case SCR_ATOM_find: {
    spfx_entity found = spfx_find(scripts->world, entity, check_name(L, 2, "find"));
    if (found.id)
      scr_push_entity(scripts, L, found);
    else
      lua_pushnil(L);
    return 1;
  }
  default: { // world_position
    spfx_vec3 p = spfx_world_position(scripts->world, entity);
    lua_pushvector(L, p.x, p.y, p.z);
    return 1;
  }
  }
}

static int entity_call(lua_State *L, void *data, int atom, uint16_t *slot, int tag) {
  (void)slot;
  (void)tag;
  spfx_scripts *scripts = scr_of(L);
  spfx_entity entity = ((const scr_entity *)data)->entity;
  scr_check_world(L);
  uint64_t function;
  if (bas_map_get(&scripts->methods, (uint64_t)atom + 1, &function))
    return scr_call_function(L, (uint32_t)function, 1);
  if (atom < SCR_ATOM_has || atom > SCR_ATOM_set)
    scr_raise(L, "script.unknown-method", "Check the spelling.", "Entities have no function `%.64s`.",
              scr_atom_name(scripts, atom));
  if (atom == SCR_ATOM_has) { // Asking about an entity that is gone is a fair question.
    lua_pushboolean(
        L, spfx_has(scripts->world, entity, spfx_type_named(scripts->world, check_name(L, 2, "has"))));
    return 1;
  }
  if (spfx_alive(scripts->world, entity)) return call_method(L, scripts, entity, atom);
  if (atom == SCR_ATOM_despawn) return 0;
  scr_report_dead(scripts, L, entity, scr_atom_name(scripts, atom));
  if (atom == SCR_ATOM_children)
    lua_newtable(L);
  else if (atom == SCR_ATOM_world_position)
    lua_pushvector(L, 0, 0, 0);
  else
    lua_pushnil(L);
  return 1;
}

static int entity_text(lua_State *L) {
  const scr_entity *entity = lua_touserdatatagged(L, 1, SCR_TAG_ENTITY);
  spfx_scripts *scripts = scr_of(L);
  if (!entity || !entity->entity.id)
    lua_pushliteral(L, "no entity");
  else if (!spfx_alive(scripts->world, entity->entity))
    lua_pushliteral(L, "a despawned entity");
  else
    lua_pushstring(L, name_of(scripts, entity->entity));
  return 1;
}

void scr_entity_open(lua_State *L) {
  static const scr_access access = {.type = "Entity",
                                    .get = entity_get,
                                    .set = entity_set,
                                    .call = entity_call,
                                    .text = entity_text,
                                    .equal = true};
  scr_make_metatable(L, SCR_TAG_ENTITY, &access);
  scr_entity *none = lua_newuserdatataggedwithmetatable(L, sizeof(scr_entity), SCR_TAG_ENTITY);
  none->entity = (spfx_entity){0};
  scr_of(L)->none_ref = lua_ref(L, -1);
  lua_pop(L, 1);
}
