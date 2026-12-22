// The globals: loops over entities, input, time, colours, and the markers a file declares its fields with.
#include "script/script.h"

#include <math.h>
#include <stdio.h>

// ---- Entities by tag or component ----

typedef struct each_loop {
  spfx_row row;
  spfx_type type;
  uint32_t entry;
} each_loop;

static spfx_type check_type(lua_State *L, const char *function) {
  scr_check_world(L);
  if (lua_type(L, 1) != LUA_TSTRING)
    scr_raise(L, "script.argument", NULL, "`%s` needs the name of a tag or component in quotes.", function);
  return spfx_type_named(scr_of(L)->world, lua_tostring(L, 1));
}

static int each_next(lua_State *L) {
  spfx_scripts *scripts = scr_of(L);
  each_loop *loop = lua_touserdata(L, lua_upvalueindex(1));
  // The world moves its rows between ticks.
  if (loop->entry != scripts->entry)
    scr_raise(L, "script.loop-over-wait", "Put the entities in a table first, then loop over the table.",
              "A loop with `each` can't go on after a wait.");
  if (!loop->type || !spfx_next(scripts->world, loop->type, &loop->row)) {
    loop->type = 0;
    return 0;
  }
  scr_push_entity(scripts, L, loop->row.entity);
  return 1;
}

static int each(lua_State *L) {
  spfx_type type = check_type(L, "each");
  each_loop *loop = lua_newuserdatatagged(L, sizeof(each_loop), SCR_TAG_EACH);
  *loop = (each_loop){.type = type, .entry = scr_of(L)->entry};
  lua_pushcclosure(L, each_next, "each", 1);
  return 1;
}

static int count(lua_State *L) {
  spfx_type type = check_type(L, "count");
  lua_pushnumber(L, type ? spfx_count(scr_of(L)->world, type) : 0);
  return 1;
}

static int nearest(lua_State *L) {
  spfx_scripts *scripts = scr_of(L);
  spfx_type type = check_type(L, "nearest");
  const float *to = luaL_checkvector(L, 2);
  double within = luaL_optnumber(L, 3, HUGE_VAL), best = within >= 0 ? within * within : -1;
  spfx_entity found = {0};
  for (spfx_row row = {0}; type && spfx_next(scripts->world, type, &row);) {
    spfx_vec3 p = spfx_world_position(scripts->world, row.entity);
    double x = (double)p.x - (double)to[0], y = (double)p.y - (double)to[1], z = (double)p.z - (double)to[2];
    double distance = x * x + y * y + z * z;
    if (!(distance < best || (!found.id && distance <= best))) continue; // Of two as close, the first.
    best = distance;
    found = row.entity;
  }
  if (found.id)
    scr_push_entity(scripts, L, found);
  else
    lua_pushnil(L);
  return 1;
}

// ---- Input ----

static void report_no_host(spfx_scripts *scripts, lua_State *L) {
  scr_report(scripts, L, SPFX_WARNING, "script.no-input", NULL, "`input` is not available here.");
}

static int input_action(lua_State *L, spfx_script_press press) {
  spfx_scripts *scripts = scr_of(L);
  scr_check_world(L);
  const char *name = luaL_checkstring(L, 1);
  if (!scripts->host.action) report_no_host(scripts, L);
  lua_pushboolean(L, scripts->host.action && scripts->host.action(scripts->host.user, name, press));
  return 1;
}
static int input_held(lua_State *L) {
  return input_action(L, SPFX_SCRIPT_HELD);
}
static int input_pressed(lua_State *L) {
  return input_action(L, SPFX_SCRIPT_PRESSED);
}
static int input_released(lua_State *L) {
  return input_action(L, SPFX_SCRIPT_RELEASED);
}
static int input_axis(lua_State *L) {
  spfx_scripts *scripts = scr_of(L);
  scr_check_world(L);
  const char *negative = luaL_checkstring(L, 1), *positive = luaL_checkstring(L, 2);
  if (!scripts->host.axis) report_no_host(scripts, L);
  lua_pushnumber(L,
                 scripts->host.axis ? (double)scripts->host.axis(scripts->host.user, negative, positive) : 0);
  return 1;
}

// ---- Time ----

static void time_get(lua_State *L, void *data, int atom, uint16_t *slot, int tag) {
  (void)data;
  (void)slot;
  (void)tag;
  spfx_scripts *scripts = scr_of(L);
  double tick = (double)spfx_world_tick(scripts->world), step = (double)scripts->step;
  // Luau would keep what it finds while loading and never ask again.
  if (scripts->resolving)
    lua_pushnil(L);
  else if (atom == SCR_ATOM_now)
    lua_pushnumber(L, tick * step);
  else if (atom == SCR_ATOM_tick)
    lua_pushnumber(L, tick);
  else if (atom == SCR_ATOM_step)
    lua_pushnumber(L, step);
  else
    scr_raise(L, "script.unknown-field", "It has `now`, `tick` and `step`.", "`time` has no field `%.64s`.",
              scr_atom_name(scripts, atom));
}

// ---- Colours and assets ----

static float check_channel(lua_State *L, int index) {
  double value = luaL_checknumber(L, index);
  if (!isfinite(value)) scr_raise(L, "script.not-finite", NULL, "A color got a number that is not finite.");
  return (float)value;
}

static int color_rgb(lua_State *L) {
  spfx_color c = {check_channel(L, 1), check_channel(L, 2), check_channel(L, 3), 1};
  if (!lua_isnoneornil(L, 4)) c.a = check_channel(L, 4);
  scr_push_color(L, c);
  return 1;
}

static int color_hex(lua_State *L) {
  size_t len, digits = 0;
  const char *text = luaL_checklstring(L, 1, &len);
  uint32_t value = 0;
  if (*text == '#') text++, len--;
  for (; digits < len && digits < 9; digits++) {
    char c = text[digits];
    uint32_t digit = c >= '0' && c <= '9'   ? (uint32_t)(c - '0')
                     : c >= 'a' && c <= 'f' ? (uint32_t)(c - 'a') + 10
                     : c >= 'A' && c <= 'F' ? (uint32_t)(c - 'A') + 10
                                            : 16;
    if (digit == 16) break;
    value = value << 4 | digit;
  }
  if (digits != len || (len != 6 && len != 8))
    scr_raise(L, "script.argument", NULL, "`color.hex` needs six or eight digits, like \"#ff8800\".");
  if (len == 6) value = value << 8 | 0xff;
  lua_pushlightuserdatatagged(L, (void *)(uintptr_t)value, SCR_LTAG_COLOR);
  return 1;
}

// Colours and assets share one metatable, because Luau has one for all light userdata.
static int light_index(lua_State *L) {
  const char *name = lua_type(L, 2) == LUA_TSTRING ? lua_tostring(L, 2) : "?";
  bool color = lua_lightuserdatatag(L, 1) == SCR_LTAG_COLOR;
  const char *channels = "abgr", *found = color && name[0] && !name[1] ? strchr(channels, name[0]) : NULL;
  if (!found)
    scr_raise(L, "script.unknown-field", color ? "It has `r`, `g`, `b` and `a`." : NULL,
              "%s has no field `%.64s`.", color ? "A color" : "An asset", name);
  uint32_t packed = (uint32_t)(uintptr_t)lua_tolightuserdatatagged(L, 1, SCR_LTAG_COLOR);
  lua_pushnumber(L, (packed >> (8 * (found - channels)) & 255) / 255.0);
  return 1;
}

static int light_newindex(lua_State *L) {
  scr_raise(L, "script.read-only", "Make a new one with `color.rgb`.", "A part of a color can't be changed.");
}

static int light_text(lua_State *L) {
  char text[16] = "an asset";
  if (lua_lightuserdatatag(L, 1) == SCR_LTAG_COLOR)
    snprintf(text, sizeof(text), "#%08x",
             (uint32_t)(uintptr_t)lua_tolightuserdatatagged(L, 1, SCR_LTAG_COLOR));
  lua_pushstring(L, text);
  return 1;
}

static void open_colors(lua_State *L) {
  static const luaL_Reg functions[] = {{"rgb", color_rgb}, {"hex", color_hex}, {NULL, NULL}};
  static const struct {
    const char *name;
    uint32_t value;
  } colors[] = {{"white", 0xffffffff},      {"black", 0x000000ff}, {"red", 0xff0000ff},
                {"green", 0x00ff00ff},      {"blue", 0x0000ffff},  {"yellow", 0xffff00ff},
                {"transparent", 0x00000000}};
  luaL_register(L, "color", functions);
  for (int i = 0; i < BAS_COUNT(colors); i++) {
    lua_pushlightuserdatatagged(L, (void *)(uintptr_t)colors[i].value, SCR_LTAG_COLOR);
    lua_setfield(L, -2, colors[i].name);
  }
  lua_pop(L, 1);
  lua_setlightuserdataname(L, SCR_LTAG_COLOR, "Color");
  lua_setlightuserdataname(L, SCR_LTAG_ASSET, "Asset");
  static const luaL_Reg events[] = {
      {"__index", light_index}, {"__newindex", light_newindex}, {"__tostring", light_text}, {NULL, NULL}};
  lua_pushlightuserdatatagged(L, NULL, SCR_LTAG_COLOR);
  lua_newtable(L);
  luaL_register(L, NULL, events);
  lua_pushliteral(L, "locked");
  lua_setfield(L, -2, "__metatable");
  lua_setreadonly(L, -1, true);
  lua_setmetatable(L, -2);
  lua_pop(L, 1);
}

// ---- Declaring fields ----
//
// The tools read the declaration from the syntax tree, so at run time most markers only pass their value on.
// `state` and `need` leave a mark, because their fields live here and not in the world.

static int first_value(lua_State *L) {
  luaL_checkany(L, 1);
  lua_settop(L, 1);
  return 1;
}

static int second_value(lua_State *L) { // was("old_name", value)
  luaL_checkany(L, 2);
  lua_settop(L, 2);
  return 1;
}

static int no_entity(lua_State *L) {
  scr_push_entity(scr_of(L), L, (spfx_entity){0});
  return 1;
}

static int no_image(lua_State *L) {
  lua_pushlightuserdatatagged(L, NULL, SCR_LTAG_ASSET);
  return 1;
}

static int fields(lua_State *L) {
  luaL_checktype(L, 1, LUA_TTABLE);
  lua_settop(L, 1);
  scr_code *loading = scr_of(L)->loading;
  if (!loading) return 1;
  if (loading->fields_ref != LUA_NOREF)
    scr_raise(L, "script.bad-file", "Put all fields into one table.",
              "`spfx.fields` can be used once in a file.");
  loading->fields_ref = lua_ref(L, 1);
  return 1;
}

static int state(lua_State *L) {
  lua_settop(L, 1); // No value at all is nil.
  lua_createtable(L, 1, 0);
  lua_pushvalue(L, 1);
  lua_rawseti(L, -2, 1);
  lua_getref(L, scr_of(L)->marker_ref);
  lua_setmetatable(L, -2);
  return 1;
}

static int need(lua_State *L) {
  const char *name = luaL_checkstring(L, 2);
  lua_createtable(L, 0, 1);
  lua_pushstring(L, name);
  lua_setfield(L, -2, "need");
  lua_getref(L, scr_of(L)->marker_ref);
  lua_setmetatable(L, -2);
  return 1;
}

bool scr_is_marker(lua_State *L, int index) {
  if (!lua_istable(L, index) || !lua_getmetatable(L, index)) return false;
  lua_getref(L, scr_of(L)->marker_ref);
  bool same = lua_rawequal(L, -1, -2);
  lua_pop(L, 2);
  return same;
}

static int not_yet(lua_State *L) {
  scr_raise(L, "script.not-available", NULL, "`spfx.%s` is not available yet.",
            lua_tostring(L, lua_upvalueindex(1)));
}

static void open_declarations(lua_State *L) {
  static const luaL_Reg functions[] = {
      {"fields", fields},       {"range", first_value},  {"int", first_value},  {"text", first_value},
      {"choice", first_value},  {"hidden", first_value}, {"entity", no_entity}, {"image", no_image},
      {"unsaved", first_value}, {"was", second_value},   {"state", state},      {NULL, NULL}};
  static const char *const later[] = {"sound", "prefab", "synced"};
  lua_newtable(L);
  lua_pushliteral(L, "locked");
  lua_setfield(L, -2, "__metatable");
  lua_setreadonly(L, -1, true);
  scr_of(L)->marker_ref = lua_ref(L, -1);
  lua_pop(L, 1);

  luaL_register(L, "spfx", functions);
  for (int i = 0; i < BAS_COUNT(later); i++) {
    lua_pushstring(L, later[i]);
    lua_pushcclosure(L, not_yet, later[i], 1);
    lua_setfield(L, -2, later[i]);
  }
  lua_newtable(L); // spfx.need.<component>
  lua_newtable(L);
  lua_pushcfunction(L, need, "need");
  lua_setfield(L, -2, "__index");
  lua_setreadonly(L, -1, true);
  lua_setmetatable(L, -2);
  lua_setreadonly(L, -1, true);
  lua_setfield(L, -2, "need");
  lua_pop(L, 1);
}

// ---- Opening ----

void scr_world_open(lua_State *L) {
  static const luaL_Reg inputs[] = {{"held", input_held},
                                    {"pressed", input_pressed},
                                    {"released", input_released},
                                    {"axis", input_axis},
                                    {NULL, NULL}};
  static const luaL_Reg globals[] = {{"each", each}, {"count", count}, {"nearest", nearest}};
  static const scr_access time = {.type = "Time", .get = time_get};
  for (int i = 0; i < BAS_COUNT(globals); i++) {
    lua_pushcfunction(L, globals[i].func, globals[i].name);
    lua_setglobal(L, globals[i].name);
  }
  luaL_register(L, "input", inputs);
  lua_pop(L, 1);
  scr_make_metatable(L, SCR_TAG_TIME, &time);
  lua_newuserdatataggedwithmetatable(L, 1, SCR_TAG_TIME);
  lua_setglobal(L, "time");
  open_colors(L);
  open_declarations(L);
}
