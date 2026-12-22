#include "inspect/value.h"

#include <spfx/tools/inspect.h>

#include <math.h>
#include <stdio.h>

static const char LIVE[] = "live:";

static bool refuse(char *why, const char *text) {
  if (why) snprintf(why, INS_WHY_SIZE, "%s", text);
  return false;
}

void ins_color_round(float rgba[4]) {
  for (int i = 0; i < 4; i++) {
    float c = rgba[i] > 0 ? BAS_MIN(rgba[i], 1.0f) : 0; // NaN ends up as 0 too.
    rgba[i] = (float)(int)(c * 255.0f + 0.5f) / 255.0f;
  }
}

static int parts_of(spfx_kind kind) {
  return kind == SPFX_KIND_VEC2 ? 2 : kind == SPFX_KIND_VEC3 ? 3 : kind == SPFX_KIND_RECT ? 4 : 0;
}

// ---- Writing ----

static void add_text(doc_text *out, const char *text) {
  doc_text_add(out, bas_str(text));
}

// Numbers that no file can hold are still shown as what they are; reading refuses them.
static void add_float(doc_text *out, float value) {
  if (!doc_value_add_float(out, value)) add_text(out, isnan(value) ? "nan" : value < 0 ? "-inf" : "inf");
}

static void add_double(doc_text *out, double value) {
  if (!doc_value_add_double(out, value)) add_text(out, isnan(value) ? "nan" : value < 0 ? "-inf" : "inf");
}

// A C program can leave any bytes in a string field, and a file takes only UTF-8.
static void add_string(doc_text *out, const char *bytes, size_t capacity) {
  spfx_str text = {bytes, strnlen(bytes, capacity)};
  if (bas_utf8_valid(text)) {
    doc_value_add_string(out, text);
    return;
  }
  doc_text clean = {.allocator = out->allocator};
  for (size_t i = 0; i < text.len;) {
    size_t length = 1;
    while (length < 4 && i + length < text.len && ((unsigned char)text.ptr[i + length] & 0xc0) == 0x80)
      length++;
    spfx_str one = {text.ptr + i, length};
    bool good = bas_utf8_valid(one);
    doc_text_add(&clean, good ? one : SPFX_STR("\xef\xbf\xbd"));
    i += good ? length : 1;
  }
  doc_value_add_string(out, (spfx_str){clean.ptr, clean.len});
  doc_text_free(&clean);
}

static void add_element(const spfx_field_info *info, const unsigned char *at, ins_entity_id_fn entity_id,
                        void *user, doc_text *out) {
  char text[64];
  switch (info->kind) {
  case SPFX_KIND_BOOL: add_text(out, *at ? "true" : "false"); return;
  case SPFX_KIND_I32: {
    int32_t v;
    memcpy(&v, at, sizeof(v));
    doc_value_add_int(out, v);
    return;
  }
  case SPFX_KIND_U32: {
    uint32_t v;
    memcpy(&v, at, sizeof(v));
    doc_value_add_int(out, v);
    return;
  }
  case SPFX_KIND_F32: {
    float v;
    memcpy(&v, at, sizeof(v));
    add_float(out, v);
    return;
  }
  case SPFX_KIND_F64: {
    double v;
    memcpy(&v, at, sizeof(v));
    add_double(out, v);
    return;
  }
  case SPFX_KIND_VEC2:
  case SPFX_KIND_VEC3:
  case SPFX_KIND_RECT: {
    float v[4];
    int count = parts_of(info->kind);
    memcpy(v, at, (size_t)count * sizeof(float));
    add_text(out, "[");
    for (int i = 0; i < count; i++) {
      if (i) add_text(out, ", ");
      add_float(out, v[i]);
    }
    add_text(out, "]");
    return;
  }
  case SPFX_KIND_COLOR: {
    float v[4];
    memcpy(v, at, sizeof(v));
    ins_color_round(v);
    unsigned c[4];
    for (int i = 0; i < 4; i++) c[i] = (unsigned)(v[i] * 255.0f + 0.5f);
    if (c[3] == 255)
      snprintf(text, sizeof(text), "\"#%02x%02x%02x\"", c[0], c[1], c[2]);
    else
      snprintf(text, sizeof(text), "\"#%02x%02x%02x%02x\"", c[0], c[1], c[2], c[3]);
    add_text(out, text);
    return;
  }
  case SPFX_KIND_ENUM: {
    uint32_t v = 0;
    memcpy(&v, at, BAS_MIN(info->size, sizeof(v)));
    for (uint32_t i = 0; i < info->value_count; i++) {
      if (info->values[i].value == v) {
        doc_value_add_string(out, bas_str(info->values[i].name));
        return;
      }
    }
    doc_value_add_int(out, v);
    return;
  }
  case SPFX_KIND_STRING: add_string(out, (const char *)at, info->size); return;
  case SPFX_KIND_ENTITY: {
    spfx_entity v;
    memcpy(&v, at, sizeof(v));
    spfx_id id = {0};
    if (!v.id) {
      add_text(out, "\"\"");
    } else if (entity_id && entity_id(user, v, &id) && id.value) {
      char name[SPFX_ID_TEXT_SIZE];
      spfx_id_format(id, name);
      snprintf(text, sizeof(text), "\"#%s\"", name);
      add_text(out, text);
    } else {
      snprintf(text, sizeof(text), "\"%s%016llx\"", LIVE, (unsigned long long)v.id);
      add_text(out, text);
    }
    return;
  }
  case SPFX_KIND_ASSET: {
    spfx_id v;
    memcpy(&v, at, sizeof(v));
    char name[SPFX_ID_TEXT_SIZE];
    spfx_id_format(v, name);
    snprintf(text, sizeof(text), "\"%s%s\"", v.value ? "@" : "", name);
    add_text(out, text);
    return;
  }
  default: add_text(out, "\"\""); return;
  }
}

void ins_value_write(const spfx_field_info *info, const void *value, ins_entity_id_fn entity_id, void *user,
                     doc_text *out) {
  if (info->count <= 1) {
    add_element(info, value, entity_id, user, out);
    return;
  }
  add_text(out, "[");
  for (uint32_t i = 0; i < info->count; i++) {
    if (i) add_text(out, ", ");
    add_element(info, (const unsigned char *)value + (size_t)i * info->size, entity_id, user, out);
  }
  add_text(out, "]");
}

// ---- Reading ----

static bool number_of(toml_datum_t v, double *out) {
  if (v.type == TOML_INT64)
    *out = (double)v.u.int64;
  else if (v.type == TOML_FP64)
    *out = v.u.fp64;
  else
    return false;
  return true;
}

static bool read_float(toml_datum_t v, float *out) {
  double number;
  // Half a step above the largest one still rounds down to it.
  if (!number_of(v, &number) || !(fabs(number) < 0x1.ffffffp127)) return false;
  *out = (float)number;
  return true;
}

static bool read_color(spfx_str text, float out[4]) {
  if ((text.len != 7 && text.len != 9) || text.ptr[0] != '#') return false;
  unsigned c[4] = {0, 0, 0, 255};
  for (size_t i = 1; i < text.len; i++) {
    char d = text.ptr[i];
    int digit = d >= '0' && d <= '9'   ? d - '0'
                : d >= 'a' && d <= 'f' ? d - 'a' + 10
                : d >= 'A' && d <= 'F' ? d - 'A' + 10
                                       : -1;
    if (digit < 0) return false;
    unsigned *channel = &c[(i - 1) / 2];
    *channel = (i & 1) ? (unsigned)digit : *channel * 16 + (unsigned)digit;
  }
  for (int i = 0; i < 4; i++) out[i] = (float)c[i] / 255.0f;
  return true;
}

static bool same_name(const spfx_value_info *value, const char *name) {
  if (!strcmp(value->name, name)) return true;
  for (const char *const *was = value->was; was && *was; was++) {
    if (!strcmp(*was, name)) return true;
  }
  return false;
}

static bool hex_handle(const char *text, spfx_entity *out) {
  uint64_t value = 0;
  int i = 0;
  for (; i < 16; i++) {
    char d = text[i];
    int digit = d >= '0' && d <= '9' ? d - '0' : d >= 'a' && d <= 'f' ? d - 'a' + 10 : -1;
    if (digit < 0) return false;
    value = value << 4 | (uint64_t)digit;
  }
  if (text[i]) return false;
  out->id = value;
  return true;
}

static bool read_entity(const char *text, const ins_resolve *resolve, unsigned char *out, char *why) {
  spfx_entity entity = {0};
  if (text[0]) {
    spfx_ref ref;
    bool live = !strncmp(text, LIVE, sizeof(LIVE) - 1);
    if (live) {
      // A handle means something only to the program that wrote it, never to one reading files.
      if ((resolve && resolve->entity) || !hex_handle(text + sizeof(LIVE) - 1, &entity))
        return refuse(why, "must refer to an object, like \"#25b9ee0zbgj0 Player\"");
    } else if (!spfx_ref_parse(text, &ref) || ref.asset.value || ref.depth != 1) {
      return refuse(why, "must refer to an object, like \"#25b9ee0zbgj0 Player\"");
    } else if (!resolve || !resolve->entity || !resolve->entity(resolve->user, &ref, &entity)) {
      return refuse(why, "refers to something that isn't here");
    }
  }
  memcpy(out, &entity, sizeof(entity));
  return true;
}

static bool read_asset(const char *text, const ins_resolve *resolve, unsigned char *out, char *why) {
  spfx_id id = {0};
  if (text[0]) {
    spfx_ref ref;
    if (!spfx_ref_parse(text, &ref) || !ref.asset.value || ref.depth)
      return refuse(why, "must refer to an asset, like \"@7e6szaeavsnt art/hero.png\"");
    if (resolve && resolve->asset) {
      if (!resolve->asset(resolve->user, &ref, &id)) return refuse(why, "refers to a file that isn't here");
    } else {
      id = ref.part[0] ? spfx_id_derive_name(ref.asset, ref.part) : ref.asset;
    }
  }
  memcpy(out, &id, sizeof(id));
  return true;
}

static bool read_element(const spfx_field_info *info, toml_datum_t v, const ins_resolve *resolve,
                         unsigned char *out, char *why) {
  const char *text = v.type == TOML_STRING ? v.u.str.ptr : NULL;
  size_t length = text ? (size_t)v.u.str.len : 0;
  bool has_nul = length && memchr(text, 0, length);
  switch (info->kind) {
  case SPFX_KIND_BOOL:
    if (v.type != TOML_BOOLEAN) return refuse(why, "must be true or false");
    *out = v.u.boolean ? 1 : 0;
    return true;
  case SPFX_KIND_I32: {
    if (v.type != TOML_INT64 || v.u.int64 < INT32_MIN || v.u.int64 > INT32_MAX)
      return refuse(why, "must be a whole number");
    int32_t n = (int32_t)v.u.int64;
    memcpy(out, &n, sizeof(n));
    return true;
  }
  case SPFX_KIND_U32: {
    if (v.type != TOML_INT64 || v.u.int64 < 0 || v.u.int64 > (int64_t)UINT32_MAX)
      return refuse(why, "must be a whole number that is not negative");
    uint32_t n = (uint32_t)v.u.int64;
    memcpy(out, &n, sizeof(n));
    return true;
  }
  case SPFX_KIND_F32: {
    float n;
    if (!read_float(v, &n)) return refuse(why, "must be a finite number that is not too large");
    memcpy(out, &n, sizeof(n));
    return true;
  }
  case SPFX_KIND_F64: {
    double n;
    if (!number_of(v, &n) || !isfinite(n)) return refuse(why, "must be a finite number");
    memcpy(out, &n, sizeof(n));
    return true;
  }
  case SPFX_KIND_VEC2:
  case SPFX_KIND_VEC3:
  case SPFX_KIND_RECT: {
    static const char *const expected[] = {"must be 2 numbers, like [0.0, 0.0]",
                                           "must be 3 numbers, like [0.0, 0.0, 0.0]",
                                           "must be 4 numbers, like [0.0, 0.0, 0.0, 0.0]"};
    int count = parts_of(info->kind);
    float n[4];
    if (v.type != TOML_ARRAY || v.u.arr.size != count) return refuse(why, expected[count - 2]);
    for (int i = 0; i < count; i++) {
      if (!read_float(v.u.arr.elem[i], &n[i])) return refuse(why, expected[count - 2]);
    }
    memcpy(out, n, (size_t)count * sizeof(float));
    return true;
  }
  case SPFX_KIND_COLOR: {
    float n[4];
    if (!text || !read_color((spfx_str){text, length}, n))
      return refuse(why, "must be a color, like \"#ff8800\"");
    memcpy(out, n, sizeof(n));
    return true;
  }
  case SPFX_KIND_ENUM:
    for (uint32_t i = 0; text && !has_nul && i < info->value_count; i++) {
      if (same_name(&info->values[i], text)) {
        memcpy(out, &info->values[i].value, BAS_MIN(info->size, sizeof(uint32_t)));
        return true;
      }
    }
    return refuse(why, "is not one of the choices");
  case SPFX_KIND_STRING:
    if (!text || has_nul) return refuse(why, "must be a text in quotes");
    if (length >= info->size) return refuse(why, "is too long");
    memset(out, 0, info->size);
    memcpy(out, text, length);
    return true;
  case SPFX_KIND_ENTITY:
    if (!text || has_nul) return refuse(why, "must refer to an object, like \"#25b9ee0zbgj0 Player\"");
    return read_entity(text, resolve, out, why);
  case SPFX_KIND_ASSET:
    if (!text || has_nul) return refuse(why, "must refer to an asset, like \"@7e6szaeavsnt art/hero.png\"");
    return read_asset(text, resolve, out, why);
  default: return refuse(why, "can't be set");
  }
}

bool ins_value_read(const spfx_field_info *info, spfx_str text, const ins_resolve *resolve, void *out,
                    char why[INS_WHY_SIZE]) {
  size_t bytes = ins_field_bytes(info);
  if (!bytes || bytes > SPFX_MAX_COMPONENT_SIZE) return refuse(why, "can't be set");
  char parse_why[DOC_WHY_SIZE];
  toml_result_t parsed;
  if (!doc_value_parse(text, &parsed, parse_why)) return refuse(why, "is not a value");
  toml_datum_t v = doc_value_of(&parsed);

  unsigned char copy[SPFX_MAX_COMPONENT_SIZE];
  memcpy(copy, out, bytes);
  bool ok = true;
  if (info->count <= 1) {
    ok = read_element(info, v, resolve, copy, why);
  } else if (v.type != TOML_ARRAY || v.u.arr.size > (int)info->count) {
    ok = refuse(why, "must be a list in brackets, no longer than the field");
  } else {
    for (int i = 0; ok && i < v.u.arr.size; i++)
      ok = read_element(info, v.u.arr.elem[i], resolve, copy + (size_t)i * info->size, why);
  }
  if (ok) memcpy(out, copy, bytes);
  toml_free(parsed);
  return ok;
}

// ---- The public text form ----

size_t spfx_property_format(const spfx_property *property, const void *value, char *out, size_t size) {
  doc_text text = {.allocator = bas_allocator_or_default((spfx_allocator){0})};
  if (property && value) ins_value_write(property->info, value, NULL, NULL, &text);
  int length = snprintf(out, size, "%.*s", (int)text.len, text.len ? text.ptr : "");
  doc_text_free(&text);
  return length < 0 ? 0 : (size_t)length;
}

bool spfx_property_parse(const spfx_property *property, const char *text, void *value) {
  char why[INS_WHY_SIZE];
  return property && text && value && ins_value_read(property->info, bas_str(text), NULL, value, why);
}
