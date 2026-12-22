// Values on their way between C and Luau: component fields, entities, colours, assets and spfx_script_value.
#include "script/script.h"

#include <math.h>
#include <stdio.h>

// ---- Colours ----

static uint32_t channel(float value) {
  return (uint32_t)lrintf((value > 0 ? BAS_MIN(value, 1.0f) : 0.0f) * 255.0f); // Not a number becomes 0.
}

void scr_push_color(lua_State *L, spfx_color c) {
  uint32_t packed = channel(c.r) << 24 | channel(c.g) << 16 | channel(c.b) << 8 | channel(c.a);
  lua_pushlightuserdatatagged(L, (void *)(uintptr_t)packed, SCR_LTAG_COLOR);
}

static bool to_color(lua_State *L, int index, spfx_color *out) {
  if (lua_lightuserdatatag(L, index) != SCR_LTAG_COLOR) return false;
  uint32_t packed = (uint32_t)(uintptr_t)lua_tolightuserdatatagged(L, index, SCR_LTAG_COLOR);
  float parts[4];
  for (int i = 0; i < 4; i++) parts[i] = (float)(packed >> (24 - 8 * i) & 255) / 255.0f;
  *out = (spfx_color){parts[0], parts[1], parts[2], parts[3]};
  return true;
}

// ---- Assets ----

// Index 0 is no asset.
static void push_asset(spfx_scripts *scripts, lua_State *L, spfx_id id, const char *kind) {
  int at = 0;
  if (id.value) {
    for (at = 1; at < scripts->assets.count; at++)
      if (scripts->assets.items[at].id.value == id.value && !strcmp(scripts->assets.items[at].kind, kind))
        break;
    if (at >= scripts->assets.count) {
      if (!scripts->assets.count) BAS_PUSH(scripts->allocator, &scripts->assets, (scr_asset){0});
      at = scripts->assets.count;
      scr_asset asset = {.id = id};
      snprintf(asset.kind, sizeof(asset.kind), "%s", kind);
      BAS_PUSH(scripts->allocator, &scripts->assets, asset);
    }
  }
  lua_pushlightuserdatatagged(L, (void *)(uintptr_t)at, SCR_LTAG_ASSET);
}

static const scr_asset *to_asset(const spfx_scripts *scripts, lua_State *L, int index) {
  static const scr_asset none = {0};
  if (lua_lightuserdatatag(L, index) != SCR_LTAG_ASSET) return NULL;
  uintptr_t at = (uintptr_t)lua_tolightuserdatatagged(L, index, SCR_LTAG_ASSET);
  return at && at < (uintptr_t)scripts->assets.count ? &scripts->assets.items[at] : &none;
}

// ---- Reading fields ----

static uint32_t enum_at(const void *at, uint32_t size) {
  uint32_t wide;
  if (size == 1) return *(const uint8_t *)at;
  memcpy(&wide, at, sizeof(wide));
  return wide;
}

static const char *enum_name(const scr_prop *prop, uint32_t value) {
  for (uint32_t i = 0; i < prop->value_count; i++)
    if (prop->values[i].value == value) return prop->values[i].name;
  return "";
}

static size_t text_length(const void *at, uint32_t size) {
  const char *end = memchr(at, 0, size);
  return end ? (size_t)(end - (const char *)at) : size;
}

void scr_push_field(spfx_scripts *scripts, lua_State *L, const void *at, const scr_prop *prop) {
  union {
    double f64;
    float f32;
    int32_t i32;
    uint32_t u32;
    float parts[4];
    spfx_color color;
    spfx_entity entity;
    spfx_id id;
  } v;
  switch (prop->kind) {
  case SPFX_KIND_F64:
    memcpy(&v.f64, at, 8);
    lua_pushnumber(L, v.f64);
    return;
  case SPFX_KIND_F32:
    memcpy(&v.f32, at, 4);
    lua_pushnumber(L, (double)v.f32);
    return;
  case SPFX_KIND_VEC3:
    memcpy(v.parts, at, 12);
    lua_pushvector(L, v.parts[0], v.parts[1], v.parts[2]);
    return;
  case SPFX_KIND_VEC2:
    memcpy(v.parts, at, 8);
    lua_pushvector(L, v.parts[0], v.parts[1], 0);
    return;
  case SPFX_KIND_BOOL: lua_pushboolean(L, *(const uint8_t *)at); return;
  case SPFX_KIND_I32:
    memcpy(&v.i32, at, 4);
    lua_pushnumber(L, v.i32);
    return;
  case SPFX_KIND_U32:
    memcpy(&v.u32, at, 4);
    lua_pushnumber(L, v.u32);
    return;
  case SPFX_KIND_COLOR:
    memcpy(&v.color, at, 16);
    scr_push_color(L, v.color);
    return;
  case SPFX_KIND_ENUM: lua_pushstring(L, enum_name(prop, enum_at(at, prop->size))); return;
  case SPFX_KIND_STRING: lua_pushlstring(L, at, text_length(at, prop->size)); return;
  case SPFX_KIND_ENTITY:
    memcpy(&v.entity, at, 8);
    scr_push_entity(scripts, L, v.entity);
    return;
  case SPFX_KIND_ASSET:
    memcpy(&v.id, at, 8);
    push_asset(scripts, L, v.id, prop->asset);
    return;
  default: lua_pushnil(L); return;
  }
}

void scr_push_zero(spfx_scripts *scripts, lua_State *L, const scr_prop *prop) {
  static const uint64_t zero[2] = {0};
  if (prop->kind == SPFX_KIND_STRING)
    lua_pushliteral(L, "");
  else if (prop->kind == SPFX_KIND_ENUM) // Every choice has a first one; an empty text would fit no type.
    lua_pushstring(L, prop->values[0].name);
  else
    scr_push_field(scripts, L, zero, prop);
}

// ---- Writing fields ----

const char *scr_kind_text(const scr_prop *prop) {
  switch (prop->kind) {
  case SPFX_KIND_BOOL: return "true or false";
  case SPFX_KIND_I32:
  case SPFX_KIND_U32: return "a whole number";
  case SPFX_KIND_F32:
  case SPFX_KIND_F64: return "a number";
  case SPFX_KIND_VEC2:
  case SPFX_KIND_VEC3: return "a vector";
  case SPFX_KIND_COLOR: return "a color";
  case SPFX_KIND_ENUM: return "one of its choices";
  case SPFX_KIND_STRING: return "a text";
  case SPFX_KIND_ENTITY: return "an entity or nil";
  case SPFX_KIND_ASSET: return "an asset or nil";
  default: return "another value";
  }
}

static const char *given_text(lua_State *L, int index) {
  switch (lua_type(L, index)) {
  case LUA_TNIL:
  case LUA_TNONE: return "nothing (nil)";
  case LUA_TNUMBER: return "a number";
  case LUA_TSTRING: return "a text";
  case LUA_TBOOLEAN: return "true or false";
  case LUA_TVECTOR: return "a vector";
  case LUA_TTABLE: return "a table";
  case LUA_TFUNCTION: return "a function";
  case LUA_TLIGHTUSERDATA: return lua_lightuserdatatag(L, index) == SCR_LTAG_COLOR ? "a color" : "an asset";
  case LUA_TUSERDATA: return lua_userdatatag(L, index) == SCR_TAG_ENTITY ? "an entity" : "a component";
  default: return "something else";
  }
}

static _Noreturn void wrong_kind(lua_State *L, int index, const scr_prop *prop) {
  scr_raise(L, "script.wrong-type", NULL, "`%s` is %s, but got %s.", prop->name, scr_kind_text(prop),
            given_text(L, index));
}

static _Noreturn void not_finite(lua_State *L, const scr_prop *prop) {
  scr_raise(L, "script.not-finite", "Look for a division by zero. `math.huge` can be kept with `spfx.state`.",
            "`%s` got a number that is infinite or not a number at all.", prop->name);
}

static void check_text(lua_State *L, int index, const scr_prop *prop, char *out) {
  size_t len;
  const char *text = lua_tolstring(L, index, &len);
  if (len >= prop->size)
    scr_raise(L, "script.text-too-long", "Shorten it, or give the field more room with `spfx.text`.",
              "`%s` holds at most %u bytes, and this text has %zu.", prop->name, prop->size - 1, len);
  if (memchr(text, 0, len) || !bas_utf8_valid((spfx_str){text, len}))
    scr_raise(L, "script.bad-text", NULL, "`%s` got bytes that are not text.", prop->name);
  memset(out, 0, prop->size);
  memcpy(out, text, len);
}

static void check_choice(lua_State *L, int index, const scr_prop *prop, void *out) {
  const char *text = lua_tostring(L, index);
  for (uint32_t i = 0; i < prop->value_count; i++) {
    if (strcmp(prop->values[i].name, text) != 0) continue;
    if (prop->size == 1)
      *(uint8_t *)out = (uint8_t)prop->values[i].value;
    else
      memcpy(out, &prop->values[i].value, 4);
    return;
  }
  char all[256];
  size_t at = 0;
  all[0] = 0;
  for (uint32_t i = 0; i < prop->value_count && at < sizeof(all); i++)
    at += (size_t)snprintf(all + at, sizeof(all) - at, "%s\"%s\"", i ? ", " : "", prop->values[i].name);
  scr_raise(L, "script.bad-choice", NULL, "`%s` can't be \"%.60s\". It is one of %s%s.", prop->name, text,
            all, at >= sizeof(all) ? "..." : "");
}

void scr_check_field(spfx_scripts *scripts, lua_State *L, int index, const scr_prop *prop, void *out) {
  int type = lua_type(L, index);
  switch (prop->kind) {
  case SPFX_KIND_F64:
  case SPFX_KIND_F32: {
    if (type != LUA_TNUMBER) wrong_kind(L, index, prop);
    double number = lua_tonumber(L, index);
    float narrow = (float)number;
    if (prop->kind == SPFX_KIND_F32 ? !isfinite(narrow) : !isfinite(number)) not_finite(L, prop);
    if (prop->kind == SPFX_KIND_F32)
      memcpy(out, &narrow, 4);
    else
      memcpy(out, &number, 8);
    return;
  }
  case SPFX_KIND_I32:
  case SPFX_KIND_U32: {
    if (type != LUA_TNUMBER) wrong_kind(L, index, prop);
    double number = lua_tonumber(L, index);
    bool is_signed = prop->kind == SPFX_KIND_I32;
    double low = is_signed ? INT32_MIN : 0, high = is_signed ? INT32_MAX : UINT32_MAX;
    if (!(number >= low && number <= high))
      scr_raise(L, "script.out-of-range", NULL, "`%s` holds whole numbers from %.0f to %.0f, not %g.",
                prop->name, low, high, number);
    if (number != floor(number))
      scr_raise(L, "script.not-whole", "Use `math.floor` or `math.round`.",
                "`%s` is a whole number, but got %g.", prop->name, number);
    int32_t i = is_signed ? (int32_t)number : 0;
    uint32_t u = is_signed ? 0 : (uint32_t)number;
    memcpy(out, is_signed ? (void *)&i : (void *)&u, 4);
    return;
  }
  case SPFX_KIND_BOOL:
    if (type != LUA_TBOOLEAN) wrong_kind(L, index, prop);
    *(uint8_t *)out = lua_toboolean(L, index) != 0;
    return;
  case SPFX_KIND_VEC2:
  case SPFX_KIND_VEC3: {
    if (type != LUA_TVECTOR) wrong_kind(L, index, prop);
    const float *v = lua_tovector(L, index);
    if (!isfinite(v[0]) || !isfinite(v[1]) || !isfinite(v[2])) not_finite(L, prop);
    memcpy(out, v, prop->size);
    return;
  }
  case SPFX_KIND_COLOR: {
    spfx_color color;
    if (type != LUA_TLIGHTUSERDATA || !to_color(L, index, &color)) wrong_kind(L, index, prop);
    memcpy(out, &color, sizeof(color));
    return;
  }
  case SPFX_KIND_STRING:
    if (type != LUA_TSTRING) wrong_kind(L, index, prop);
    check_text(L, index, prop, out);
    return;
  case SPFX_KIND_ENUM:
    if (type != LUA_TSTRING) wrong_kind(L, index, prop);
    check_choice(L, index, prop, out);
    return;
  case SPFX_KIND_ENTITY: {
    spfx_entity entity = {0};
    const scr_entity *given = lua_touserdatatagged(L, index, SCR_TAG_ENTITY);
    if (!given && type != LUA_TNIL) wrong_kind(L, index, prop);
    if (given) entity = given->entity;
    memcpy(out, &entity, sizeof(entity));
    return;
  }
  case SPFX_KIND_ASSET: {
    const scr_asset *asset = type == LUA_TLIGHTUSERDATA ? to_asset(scripts, L, index) : NULL;
    if (!asset && type != LUA_TNIL) wrong_kind(L, index, prop);
    spfx_id id = asset ? asset->id : (spfx_id){0};
    if (id.value && asset->kind[0] && strcmp(asset->kind, prop->asset) != 0) // C gives no kind.
      scr_raise(L, "script.wrong-asset", NULL,
                "`%s` takes an asset of the kind \"%s\", but got one of \"%s\".", prop->name, prop->asset,
                asset->kind);
    memcpy(out, &id, sizeof(id));
    return;
  }
  default: wrong_kind(L, index, prop);
  }
}

// ---- spfx_script_value ----

void scr_push_value(spfx_scripts *scripts, lua_State *L, const spfx_script_value *value) {
  switch (value->kind) {
  case SPFX_KIND_BOOL: lua_pushboolean(L, value->as.boolean); return;
  case SPFX_KIND_I32:
  case SPFX_KIND_U32:
  case SPFX_KIND_F32:
  case SPFX_KIND_F64: lua_pushnumber(L, value->as.number); return;
  case SPFX_KIND_VEC2:
  case SPFX_KIND_VEC3: lua_pushvector(L, value->as.vector.x, value->as.vector.y, value->as.vector.z); return;
  case SPFX_KIND_COLOR: scr_push_color(L, value->as.color); return;
  case SPFX_KIND_ENTITY: scr_push_entity(scripts, L, value->as.entity); return;
  case SPFX_KIND_ASSET: push_asset(scripts, L, value->as.asset, ""); return;
  case SPFX_KIND_ENUM:
  case SPFX_KIND_STRING:
    lua_pushlstring(L, value->as.string.ptr ? value->as.string.ptr : "", value->as.string.len);
    return;
  default: lua_pushnil(L); return;
  }
}

static spfx_str keep_text(spfx_scripts *scripts, const char *text, size_t len) {
  if (len + 1 > scripts->text_capacity) {
    size_t capacity = BAS_MAX(len + 1, 256);
    bas_free(scripts->allocator, scripts->text, scripts->text_capacity);
    scripts->text = bas_alloc(scripts->allocator, capacity);
    scripts->text_capacity = capacity;
  }
  memcpy(scripts->text, text, len);
  scripts->text[len] = 0;
  return (spfx_str){scripts->text, len};
}

void scr_to_value(spfx_scripts *scripts, lua_State *L, int index, spfx_script_value *out) {
  *out = (spfx_script_value){.kind = SPFX_KIND_NONE};
  switch (lua_type(L, index)) {
  case LUA_TBOOLEAN:
    out->kind = SPFX_KIND_BOOL;
    out->as.boolean = lua_toboolean(L, index) != 0;
    return;
  case LUA_TNUMBER:
    out->kind = SPFX_KIND_F64;
    out->as.number = lua_tonumber(L, index);
    return;
  case LUA_TVECTOR: {
    const float *v = lua_tovector(L, index);
    out->kind = SPFX_KIND_VEC3;
    out->as.vector = (spfx_vec3){v[0], v[1], v[2]};
    return;
  }
  case LUA_TSTRING: {
    size_t len;
    const char *text = lua_tolstring(L, index, &len); // A string already, so nothing is made.
    out->kind = SPFX_KIND_STRING;
    out->as.string = keep_text(scripts, text, len);
    return;
  }
  case LUA_TLIGHTUSERDATA: {
    const scr_asset *asset = to_asset(scripts, L, index);
    if (to_color(L, index, &out->as.color)) {
      out->kind = SPFX_KIND_COLOR;
    } else if (asset) {
      out->kind = SPFX_KIND_ASSET;
      out->as.asset = asset->id;
    }
    return;
  }
  case LUA_TUSERDATA: {
    const scr_entity *entity = lua_touserdatatagged(L, index, SCR_TAG_ENTITY);
    if (!entity) return;
    out->kind = SPFX_KIND_ENTITY;
    out->as.entity = entity->entity;
    return;
  }
  default: return;
  }
}

bool scr_field_to_value(spfx_scripts *scripts, const void *at, const scr_prop *prop, spfx_script_value *out) {
  float parts[4] = {0};
  int32_t i;
  uint32_t u;
  *out = (spfx_script_value){.kind = SPFX_KIND_F64};
  switch (prop->kind) {
  case SPFX_KIND_F64: memcpy(&out->as.number, at, 8); return true;
  case SPFX_KIND_F32:
    memcpy(parts, at, 4);
    out->as.number = (double)parts[0];
    return true;
  case SPFX_KIND_I32:
    memcpy(&i, at, 4);
    out->as.number = i;
    return true;
  case SPFX_KIND_U32:
    memcpy(&u, at, 4);
    out->as.number = u;
    return true;
  case SPFX_KIND_BOOL:
    out->kind = SPFX_KIND_BOOL;
    out->as.boolean = *(const uint8_t *)at != 0;
    return true;
  case SPFX_KIND_VEC2:
  case SPFX_KIND_VEC3:
    memcpy(parts, at, prop->size);
    out->kind = SPFX_KIND_VEC3;
    out->as.vector = (spfx_vec3){parts[0], parts[1], parts[2]};
    return true;
  case SPFX_KIND_COLOR:
    out->kind = SPFX_KIND_COLOR;
    memcpy(&out->as.color, at, sizeof(out->as.color));
    return true;
  case SPFX_KIND_ENTITY:
    out->kind = SPFX_KIND_ENTITY;
    memcpy(&out->as.entity, at, sizeof(out->as.entity));
    return true;
  case SPFX_KIND_ASSET:
    out->kind = SPFX_KIND_ASSET;
    memcpy(&out->as.asset, at, sizeof(out->as.asset));
    return true;
  case SPFX_KIND_ENUM:
    out->kind = SPFX_KIND_ENUM;
    out->as.string = bas_str(enum_name(prop, enum_at(at, prop->size)));
    out->as.string = keep_text(scripts, out->as.string.ptr, out->as.string.len);
    return true;
  case SPFX_KIND_STRING:
    out->kind = SPFX_KIND_STRING;
    out->as.string = keep_text(scripts, at, text_length(at, prop->size));
    return true;
  default: *out = (spfx_script_value){.kind = SPFX_KIND_NONE}; return false;
  }
}

static bool is_number(spfx_kind kind) {
  return kind >= SPFX_KIND_I32 && kind <= SPFX_KIND_F64;
}

bool scr_value_to_field(const spfx_script_value *value, const scr_prop *prop, void *out) {
  double number = is_number(value->kind) ? value->as.number : 0;
  switch (prop->kind) {
  case SPFX_KIND_F64:
    if (!is_number(value->kind) || !isfinite(number)) return false;
    memcpy(out, &number, 8);
    return true;
  case SPFX_KIND_I32: {
    if (!is_number(value->kind) || !(number >= INT32_MIN && number <= INT32_MAX) || number != floor(number))
      return false;
    int32_t whole = (int32_t)number;
    memcpy(out, &whole, 4);
    return true;
  }
  case SPFX_KIND_BOOL:
    if (value->kind != SPFX_KIND_BOOL) return false;
    *(uint8_t *)out = value->as.boolean;
    return true;
  case SPFX_KIND_VEC3:
    if (value->kind != SPFX_KIND_VEC3 && value->kind != SPFX_KIND_VEC2) return false;
    if (!isfinite(value->as.vector.x) || !isfinite(value->as.vector.y) || !isfinite(value->as.vector.z))
      return false;
    memcpy(out, &value->as.vector, sizeof(spfx_vec3));
    return true;
  case SPFX_KIND_COLOR: {
    const float *parts = &value->as.color.r;
    if (value->kind != SPFX_KIND_COLOR) return false;
    for (int i = 0; i < 4; i++)
      if (!isfinite(parts[i])) return false;
    memcpy(out, &value->as.color, sizeof(spfx_color));
    return true;
  }
  case SPFX_KIND_ENTITY:
    if (value->kind != SPFX_KIND_ENTITY) return false;
    memcpy(out, &value->as.entity, sizeof(spfx_entity));
    return true;
  case SPFX_KIND_ASSET:
    if (value->kind != SPFX_KIND_ASSET) return false;
    memcpy(out, &value->as.asset, sizeof(spfx_id));
    return true;
  case SPFX_KIND_STRING:
  case SPFX_KIND_ENUM: {
    spfx_str text = value->as.string;
    if (value->kind != SPFX_KIND_STRING && value->kind != SPFX_KIND_ENUM) return false;
    if (text.len && (!text.ptr || memchr(text.ptr, 0, text.len) || !bas_utf8_valid(text))) return false;
    if (prop->kind == SPFX_KIND_STRING) {
      if (text.len >= prop->size) return false;
      memset(out, 0, prop->size);
      if (text.len) memcpy(out, text.ptr, text.len);
      return true;
    }
    for (uint32_t i = 0; i < prop->value_count; i++)
      if (bas_str_eq(bas_str(prop->values[i].name), text)) {
        *(uint8_t *)out = (uint8_t)prop->values[i].value;
        return true;
      }
    return false;
  }
  default: return false;
  }
}
