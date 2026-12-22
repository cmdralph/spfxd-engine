// Reads compiled shaders (spfx/shader_format.h). Every byte is checked once when a container is opened; after
// that its tables can be trusted. Nothing is allocated.
#include "gfx/gfx.h"

_Static_assert(sizeof(spfx_shader_header) == 56, "container header layout");
_Static_assert(sizeof(spfx_shader_variant) == 8, "container variant layout");
_Static_assert(sizeof(spfx_shader_stage) == 32, "container stage layout");
_Static_assert(sizeof(spfx_shader_param) == 32, "container parameter layout");

static void read_at(const gfx_container *c, uint32_t offset, uint32_t index, void *out, size_t size) {
  memcpy(out, c->bytes + offset + (size_t)index * size, size);
}

static bool refuse(spfx_diag_sink diag, const char *what) {
  bas_report(
      diag,
      (spfx_diag){.code = "shader.damaged",
                  .hint = "Build the game or the engine again. If this is a download, it's incomplete."},
      "A compiled shader is damaged: %s.", what);
  return false;
}

// Whether `count` records lie behind the header, aligned and inside the container.
static bool table_fits(const spfx_shader_header *h, uint32_t offset, uint32_t count, size_t size) {
  return offset >= sizeof(*h) && offset % 4 == 0 && offset <= h->total_bytes &&
         (uint64_t)count * size <= h->total_bytes - offset;
}

static const char *check_header(const spfx_shader_header *h, size_t size) {
  if (h->total_bytes != size) return "its size isn't what it says";
  if (h->kind > SPFX_SHADER_KIND_MATERIAL || h->reserved) return "its header holds an unknown value";
  if (!h->variant_count || h->variant_count > SPFX_SHADER_MAX_VARIANTS || !h->stage_count ||
      h->stage_count > SPFX_SHADER_MAX_STAGES || h->param_count > SPFX_SHADER_MAX_PARAMS)
    return "it holds too many or too few parts";
  if (h->params_block_bytes > SPFX_SHADER_MAX_UNIFORM_BYTES || h->params_block_bytes % 16)
    return "its parameters have an impossible size";
  if (!table_fits(h, h->variant_offset, h->variant_count, sizeof(spfx_shader_variant)) ||
      !table_fits(h, h->stage_offset, h->stage_count, sizeof(spfx_shader_stage)) ||
      !table_fits(h, h->param_offset, h->param_count, sizeof(spfx_shader_param)) ||
      !table_fits(h, h->string_offset, h->string_bytes, 1))
    return "a table lies outside of it";
  return NULL;
}

static const char *check_stage(const gfx_container *c, const spfx_shader_header *h, uint32_t index) {
  spfx_shader_stage s, other;
  read_at(c, h->stage_offset, index, &s, sizeof(s));
  if (s.id == SPFX_SHADER_NO_STAGE || s.reserved ||
      (s.stage != SPFX_SHADER_STAGE_VERTEX && s.stage != SPFX_SHADER_STAGE_FRAGMENT) ||
      s.target == SPFX_SHADER_TARGET_NONE || s.target > SPFX_SHADER_TARGET_ESSL300)
    return "a stage holds an unknown value";
  if (s.uniform_count > SPFX_SHADER_UNIFORM_SLOTS || s.texture_count > SPFX_SHADER_MAX_TEXTURES)
    return "a stage uses too many slots";
  for (uint32_t i = 0; i < SPFX_SHADER_MAX_TEXTURES; i++)
    if (s.texture_kinds[i] > SPFX_SHADER_TEXTURE_2D_SHADOW ||
        (i >= s.texture_count && s.texture_kinds[i] != SPFX_SHADER_TEXTURE_UNUSED))
      return "a stage uses an unknown kind of image";
  if (s.texture_count && s.texture_kinds[s.texture_count - 1] == SPFX_SHADER_TEXTURE_UNUSED)
    return "a stage counts its images wrongly";
  for (uint32_t i = 0; i < index; i++) {
    read_at(c, h->stage_offset, i, &other, sizeof(other));
    if (other.id == s.id && (other.stage != s.stage || other.target == s.target))
      return "two stages contradict each other";
  }
  if (!s.code_bytes || !table_fits(h, s.code_offset, s.code_bytes, 1))
    return "a stage's code lies outside of it";
  if (s.target == SPFX_SHADER_TARGET_SPIRV) return s.code_bytes % 4 ? "a stage's code is cut off" : NULL;
  // Drivers read source up to the first zero, so there must be one, and only at the end.
  const uint8_t *code = c->bytes + s.code_offset;
  return memchr(code, 0, s.code_bytes) == code + s.code_bytes - 1 ? NULL : "a stage's code has no proper end";
}

static bool has_stage(const gfx_container *c, const spfx_shader_header *h, uint32_t id, uint32_t kind) {
  spfx_shader_stage s;
  for (uint32_t i = 0; i < h->stage_count; i++) {
    read_at(c, h->stage_offset, i, &s, sizeof(s));
    if (s.id == id && s.stage == kind) return true;
  }
  return false;
}

static const char *check_variant(const gfx_container *c, const spfx_shader_header *h, uint32_t index) {
  spfx_shader_variant v, other;
  read_at(c, h->variant_offset, index, &v, sizeof(v));
  if (v.geometry > SPFX_SHADER_GEOMETRY_SKINNED || v.pass > SPFX_SHADER_PASS_SHADOW ||
      (v.flags & ~SPFX_SHADER_VARIANT_CUTOUT) || v.reserved)
    return "a variant holds an unknown value";
  if (!has_stage(c, h, v.vertex, SPFX_SHADER_STAGE_VERTEX) ||
      (v.fragment != SPFX_SHADER_NO_STAGE && !has_stage(c, h, v.fragment, SPFX_SHADER_STAGE_FRAGMENT)))
    return "a variant names a stage that isn't there";
  for (uint32_t i = 0; i < index; i++) {
    read_at(c, h->variant_offset, i, &other, sizeof(other));
    if (other.geometry == v.geometry && other.pass == v.pass && other.flags == v.flags)
      return "it holds the same variant twice";
  }
  return NULL;
}

static bool is_finite(float f) {
  uint32_t bits;
  memcpy(&bits, &f, sizeof(bits));
  return (bits & 0x7F800000u) != 0x7F800000u;
}

static const char *check_param(const gfx_container *c, const spfx_shader_header *h, uint32_t index) {
  static const uint8_t bytes[] = {
      [SPFX_SHADER_PARAM_FLOAT] = 4,   [SPFX_SHADER_PARAM_FLOAT2] = 8, [SPFX_SHADER_PARAM_FLOAT3] = 12,
      [SPFX_SHADER_PARAM_FLOAT4] = 16, [SPFX_SHADER_PARAM_INT] = 4,    [SPFX_SHADER_PARAM_COLOR] = 16};
  spfx_shader_param p, other;
  read_at(c, h->param_offset, index, &p, sizeof(p));
  if (p.type == SPFX_SHADER_PARAM_NONE || p.type > SPFX_SHADER_PARAM_IMAGE)
    return "a parameter has no known type";
  if (p.type == SPFX_SHADER_PARAM_IMAGE
          ? p.location < SPFX_TEX_USER || p.location >= SPFX_SHADER_MAX_TEXTURES
          : p.location % 4 || (uint32_t)p.location + bytes[p.type] > h->params_block_bytes)
    return "a parameter lies outside its block";
  bool finite = is_finite(p.minimum) && is_finite(p.maximum) && p.minimum <= p.maximum;
  for (int i = 0; i < 4; i++) finite &= is_finite(p.value[i]);
  if (!finite) return "a parameter holds an impossible number";
  // The string table ends in a zero, so every name inside it ends too.
  const char *strings = (const char *)c->bytes + h->string_offset;
  if (p.name >= h->string_bytes || !strings[p.name] || !bas_utf8_valid(bas_str(strings + p.name)))
    return "a parameter has no proper name";
  for (uint32_t i = 0; i < index; i++) {
    read_at(c, h->param_offset, i, &other, sizeof(other));
    if (!strcmp(strings + other.name, strings + p.name)) return "two parameters have the same name";
  }
  return NULL;
}

bool gfx_container_open(const void *bytes, size_t size, spfx_diag_sink diag, gfx_container *out) {
  *out = (gfx_container){0};
  spfx_shader_header h;
  if (!bytes || size < sizeof(h)) return refuse(diag, "it's too short");
  if (size > SPFX_SHADER_MAX_BYTES) return refuse(diag, "it's too large");
  if ((uintptr_t)bytes % 4) return refuse(diag, "it isn't aligned in memory"); // SPIR-V is read as words.
  memcpy(&h, bytes, sizeof(h));
  if (h.magic != SPFX_SHADER_MAGIC) return refuse(diag, "it isn't a compiled shader at all");
  if (h.version != SPFX_SHADER_VERSION) {
    bas_report(diag,
               (spfx_diag){.code = "shader.version",
                           .hint = "Export the game again with this version of the engine."},
               "A compiled shader has format version %u, but this engine reads version %u.", h.version,
               SPFX_SHADER_VERSION);
    return false;
  }

  gfx_container c = {bytes, size};
  const char *problem = check_header(&h, size);
  if (!problem && h.string_bytes && c.bytes[h.string_offset + h.string_bytes - 1])
    problem = "its names have no end";
  for (uint32_t i = 0; !problem && i < h.stage_count; i++) problem = check_stage(&c, &h, i);
  for (uint32_t i = 0; !problem && i < h.variant_count; i++) problem = check_variant(&c, &h, i);
  for (uint32_t i = 0; !problem && i < h.param_count; i++) problem = check_param(&c, &h, i);
  if (problem) return refuse(diag, problem);
  *out = c;
  return true;
}

static bool find_code(const gfx_container *c, const spfx_shader_header *h, uint32_t id,
                      spfx_shader_target target, gfx_stage_code *out) {
  for (uint32_t i = 0; i < h->stage_count; i++) {
    spfx_shader_stage s;
    read_at(c, h->stage_offset, i, &s, sizeof(s));
    if (s.id != id || s.target != target) continue;
    *out = (gfx_stage_code){.code = c->bytes + s.code_offset,
                            .bytes = s.code_bytes,
                            .uniform_count = s.uniform_count,
                            .texture_count = s.texture_count};
    memcpy(out->texture_kinds, s.texture_kinds, sizeof(out->texture_kinds));
    return true;
  }
  return false;
}

bool gfx_container_variant(const gfx_container *container, spfx_shader_geometry geometry,
                           spfx_shader_pass pass, uint32_t flags, spfx_shader_target target,
                           gfx_shader_desc *out) {
  *out = (gfx_shader_desc){0};
  if (!container->bytes) return false;
  spfx_shader_header h;
  memcpy(&h, container->bytes, sizeof(h));
  for (uint32_t i = 0; i < h.variant_count; i++) {
    spfx_shader_variant v;
    read_at(container, h.variant_offset, i, &v, sizeof(v));
    if (v.geometry != geometry || v.pass != pass || v.flags != flags) continue;
    gfx_shader_desc found = {0};
    if (!find_code(container, &h, v.vertex, target, &found.vertex)) return false;
    if (v.fragment != SPFX_SHADER_NO_STAGE && !find_code(container, &h, v.fragment, target, &found.fragment))
      return false;
    *out = found;
    return true;
  }
  return false;
}
