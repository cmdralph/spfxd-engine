// Library functions that could run for minutes without a safepoint, wrapped so that they cannot, and those
// that would make two runs differ.
//
// Luau calls the interrupt at loops and calls, and once per recursion in its pattern matcher. In between, a
// few functions do work that grows with the product of two sizes a script chooses. Those refuse sizes no game
// needs, and while they run the clock is read at every safepoint.
#include "script/script.h"

#include <math.h>
#include <stdio.h>

#define LIB_MAX_MATCH  ((double)(1u << 28)) // Text length times pattern length.
#define LIB_MAX_SEARCH ((double)(1u << 30)) // The same without a pattern: a plain comparison of bytes.
#define LIB_MAX_MOVE   ((double)(1u << 24))
#define LIB_HEAVY      ((double)(1u << 16))

// Calls the wrapped function, the closure's upvalue, with the arguments given.
static int call_original(lua_State *L, bool heavy) {
  spfx_scripts *scripts = scr_of(L);
  if (heavy && !scripts->limits.tripped) {
    // An error leaves this raised. That only means more looks at the clock until the callback ends.
    scripts->limits.heavy++;
    scripts->limits.next_check = scripts->limits.steps;
  }
  lua_pushvalue(L, lua_upvalueindex(1));
  lua_insert(L, 1);
  lua_call(L, lua_gettop(L) - 1, LUA_MULTRET);
  if (heavy && scripts->limits.heavy) scripts->limits.heavy--;
  return lua_gettop(L);
}

static _Noreturn void refuse_text(lua_State *L) {
  scr_raise(L, "script.too-much-text", "Search shorter pieces of the text, or use a shorter pattern.",
            "This search is too large: the text and what to look for are both long.");
}

static bool has_slow_part(const char *pattern, size_t len) {
  return memchr(pattern, '[', len) || memchr(pattern, '%', len);
}

static int safe_match(lua_State *L) {
  size_t text_len = 0, pattern_len = 0;
  const char *pattern = NULL;
  if (lua_isstring(L, 1)) lua_tolstring(L, 1, &text_len);
  if (lua_isstring(L, 2)) pattern = lua_tolstring(L, 2, &pattern_len);
  double work = (double)text_len * (double)pattern_len;
  bool slow = pattern && has_slow_part(pattern, pattern_len);
  if (work > (slow ? LIB_MAX_MATCH : LIB_MAX_SEARCH)) refuse_text(L);
  return call_original(L, work > LIB_HEAVY);
}

static int safe_repeat(lua_State *L) {
  // Repeating nothing a billion times takes a second and gives nothing.
  if (lua_isstring(L, 1) && !lua_objlen(L, 1) && lua_isnumber(L, 2)) {
    lua_pushliteral(L, "");
    return 1;
  }
  return call_original(L, true);
}

// With a function to compare, every comparison is a call and so a safepoint. Without one, sorting many long
// texts that start alike compares the same bytes over and over.
static int safe_sort(lua_State *L) {
  int count = lua_istable(L, 1) ? lua_objlen(L, 1) : 0;
  if (lua_isnoneornil(L, 2) && count > 1) {
    lua_rawgeti(L, 1, 1);
    bool texts = lua_type(L, -1) == LUA_TSTRING;
    lua_pop(L, 1);
    size_t longest = 0;
    for (int i = 1; texts && i <= count; i++) {
      if (lua_rawgeti(L, 1, i) == LUA_TSTRING) longest = BAS_MAX(longest, (size_t)lua_objlen(L, -1));
      lua_pop(L, 1);
    }
    if ((double)count * log2(count) * (double)longest > LIB_MAX_SEARCH)
      scr_raise(L, "script.too-much-text", "Sort shorter keys, such as names or numbers.",
                "This table is too large to sort by such long texts.");
  }
  return call_original(L, true);
}

static int safe_move(lua_State *L) {
  if (lua_isnumber(L, 2) && lua_isnumber(L, 3) && lua_tonumber(L, 3) - lua_tonumber(L, 2) > LIB_MAX_MOVE)
    scr_raise(L, "script.too-much", "Check the first and last position.",
              "table.move was asked to move more than 16 million values.");
  return call_original(L, true);
}

// ---- Random numbers ----

static uint64_t *stream_of(spfx_scripts *scripts) {
  if (scripts->running.callback == SCR_CALL_LOAD) return &scripts->random.load;
  return scripts->phase == SCR_FRAMING ? &scripts->random.frame : &scripts->random.tick;
}

static uint64_t next_random(uint64_t *state) { // splitmix64
  uint64_t z = *state += 0x9e3779b97f4a7c15u;
  z = (z ^ z >> 30) * 0xbf58476d1ce4e5b9u;
  z = (z ^ z >> 27) * 0x94d049bb133111ebu;
  return z ^ z >> 31;
}

static int random_number(lua_State *L) {
  int count = lua_gettop(L);
  double low = 1, high = 0;
  if (count == 1) high = luaL_checknumber(L, 1);
  if (count >= 2) low = luaL_checknumber(L, 1), high = luaL_checknumber(L, 2);
  low = trunc(low);
  high = trunc(high);
  if (count && !(low <= high && low >= -9007199254740992.0 && high <= 9007199254740992.0))
    scr_raise(L, "script.bad-range", "Write the smaller number first.",
              "math.random needs two numbers with the smaller one first.");
  uint64_t bits = next_random(stream_of(scr_of(L)));
  if (count)
    lua_pushnumber(L, low + (double)(bits % ((uint64_t)(high - low) + 1)));
  else
    lua_pushnumber(L, (double)(bits >> 11) * 0x1p-53);
  return 1;
}

// ---- Print ----

static int print(lua_State *L) {
  int count = lua_gettop(L);
  luaL_Strbuf text;
  luaL_buffinit(L, &text);
  for (int i = 1; i <= count; i++) {
    if (i > 1) luaL_addchar(&text, ' ');
    luaL_addvalueany(&text, i);
  }
  luaL_pushresult(&text);
  spfx_scripts *scripts = scr_of(L);
  scr_site site = scr_site_here(scripts, L);
  spfx_diag diag = {.severity = SPFX_NOTE,
                    .code = "script.print",
                    .path = site.path,
                    .asset = site.asset,
                    .object = site.object,
                    .entity = scripts->running.entity,
                    .line = site.line};
  bas_report(scripts->diag, diag, "%s", lua_tostring(L, -1));
  return 0;
}

// ---- Opening ----

static void wrap(lua_State *L, const char *library, const char *name, lua_CFunction wrapper) {
  lua_getglobal(L, library);
  lua_getfield(L, -1, name);
  lua_pushcclosure(L, wrapper, name, 1);
  lua_setfield(L, -2, name);
  lua_pop(L, 1);
}

static void take_out(lua_State *L, const char *library, const char *name) {
  lua_getglobal(L, library);
  lua_pushnil(L);
  lua_setfield(L, -2, name);
  lua_pop(L, 1);
}

void scr_library_open(lua_State *L) {
  static const char *const matching[] = {"find", "match", "gmatch", "gsub", "split"};
  for (int i = 0; i < BAS_COUNT(matching); i++) wrap(L, "string", matching[i], safe_match);
  wrap(L, "string", "rep", safe_repeat);
  wrap(L, "table", "sort", safe_sort);
  wrap(L, "table", "move", safe_move);
  wrap(L, "math", "random", random_number);
  take_out(L, "math", "randomseed");   // The project sets the seed.
  take_out(L, "coroutine", "finally"); // It would run script code while a sequence is being cancelled.
  lua_pushcfunction(L, print, "print");
  lua_setglobal(L, "print");
}
