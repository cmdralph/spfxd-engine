// Runs a shader through every step and writes the container.
#include "shader/cook.h"

typedef struct {
  spfx_allocator allocator;
  bas_arena arena;
  shd_reader reader;
  shd_sources sources;
} cook;

// Slang reads through here, so that every file is known and stays the same for all variants.
static bool read_file(void *user, const char *path, spfx_str *text) {
  cook *c = user;
  // Slang looks for a compiled module first. Such a file could hold anything, so there never is one.
  spfx_str p = bas_str(path), ending = SPFX_STR("-module");
  if (p.len >= ending.len && !memcmp(p.ptr + p.len - ending.len, ending.ptr, ending.len)) return false;
  for (int i = 0; i < c->sources.files.count; i++) {
    if (strcmp(c->sources.files.items[i].path, path) != 0) continue;
    *text = c->sources.files.items[i].text;
    return true;
  }
  if (!c->reader.read || !c->reader.read(c->reader.user, path, text)) return false;
  BAS_PUSH(c->allocator, &c->sources.files, (shd_source){bas_arena_strdup(&c->arena, p), *text});
  return true;
}

static bool same_members(const shd_resource *a, const shd_resource *b) {
  if (a->bytes != b->bytes || a->member_count != b->member_count) return false;
  for (int i = 0; i < a->member_count; i++)
    if (a->members[i].offset != b->members[i].offset || strcmp(a->members[i].name, b->members[i].name) != 0)
      return false;
  return true;
}

// Drivers refuse a pair of stages that disagree, but only once a game loads them.
static bool check_pair(const cook *c, const shd_unit *vertex, const shd_unit *fragment) {
  for (int i = 0; i < fragment->input_count; i++) {
    const shd_varying *in = &fragment->inputs[i], *out = NULL;
    for (int k = 0; k < vertex->output_count; k++)
      if (vertex->outputs[k].location == in->location) out = &vertex->outputs[k];
    if (out && out->locations == in->locations && out->scalar == in->scalar &&
        out->components == in->components)
      continue;
    shd_refuse(&c->sources, in->name, "Let the vertex stage return the struct that the fragment stage takes.",
               "The vertex stage doesn't provide \"%s\" the way the fragment stage reads it.", in->name);
    return false;
  }
  // Slang wraps a buffer's struct in another one if some other buffer of that stage holds the same struct.
  // OpenGL then sees two layouts under one name and doesn't link the stages.
  for (int i = 0; i < fragment->block_count; i++) {
    const shd_resource *block = &fragment->blocks[i];
    for (int k = 0; k < vertex->block_count; k++) {
      if (strcmp(vertex->blocks[k].name, block->name) != 0 || same_members(&vertex->blocks[k], block))
        continue;
      // Also what two modules get that each declare their own buffer of this name, one per stage.
      shd_refuse(&c->sources, block->name,
                 "Rename one if they are two buffers. Else give it a struct that no other constant buffer "
                 "has as a member.",
                 "OpenGL would see the constant buffer \"%s\" differently in the two stages.", block->name);
      return false;
    }
  }
  return true;
}

static bool compile_variant(cook *c, shd_slang *slang, const shd_cook_desc *desc, const shd_variant *variant,
                            shd_unit units[SHD_STAGE_COUNT]) {
  shd_macro cutout = {"SPFX_CUTOUT", "1"};
  shd_slang_desc d = {.path = desc->path,
                      .source = desc->source,
                      .entries = {SHD_VERTEX_ENTRY, SHD_FRAGMENT_ENTRY},
                      .macros = &cutout,
                      .macro_count = variant->flags & SPFX_SHADER_VARIANT_CUTOUT ? 1 : 0,
                      .reader = {read_file, c},
                      .diag = desc->diag};
  shd_slang_result result;
  if (!shd_slang_compile(slang, &d, &result)) return false;
  bool ok = true;
  for (int stage = 0; ok && stage < SHD_STAGE_COUNT; stage++) {
    shd_unit *u = &units[stage];
    size_t size = result.words[stage] * sizeof(uint32_t);
    *u = (shd_unit){.stage = (shd_stage)stage, .words = result.words[stage]};
    u->code = memcpy(bas_arena_alloc(&c->arena, size), result.code[stage], size);
    ok = shd_reflect(&c->arena, &c->sources, u);
  }
  shd_slang_result_free(slang, &result);
  return ok && check_pair(c, &units[SHD_VERTEX], &units[SHD_FRAGMENT]);
}

// ---- The container ----

typedef struct {
  spfx_shader_stage record;
  const void *code;
} stage_entry;

static spfx_shader_stage describe(const shd_unit *u, uint16_t id, spfx_shader_target target) {
  spfx_shader_stage s = {.id = id, .target = (uint8_t)target};
  s.stage = u->stage == SHD_VERTEX ? SPFX_SHADER_STAGE_VERTEX : SPFX_SHADER_STAGE_FRAGMENT;
  for (int i = 0; i < u->block_count; i++)
    s.uniform_count = (uint8_t)BAS_MAX(s.uniform_count, u->blocks[i].slot + 1);
  for (int i = 0; i < u->image_count; i++) {
    s.texture_count = (uint8_t)BAS_MAX(s.texture_count, u->images[i].slot + 1);
    s.texture_kinds[u->images[i].slot] = (uint8_t)u->images[i].kind;
  }
  return s;
}

// Makes every distinct stage once per language and tells which stage each unit became.
static bool make_stages(cook *c, uint32_t targets, const shd_unit *units, int unit_count, uint16_t *ids,
                        stage_entry *stages, int *stage_count) {
  uint16_t next_id = 0;
  for (int i = 0; i < unit_count; i++) {
    // Variants often share a stage: the cutout of a sprite has the vertex stage of the plain one.
    const shd_unit *u = &units[i];
    int same = 0;
    while (same < i && !(units[same].stage == u->stage && units[same].words == u->words &&
                         !memcmp(units[same].code, u->code, u->words * sizeof(uint32_t))))
      same++;
    if (same < i) {
      ids[i] = ids[same];
      continue;
    }
    ids[i] = next_id++;
    for (int t = SPFX_SHADER_TARGET_SPIRV; t <= SPFX_SHADER_TARGET_ESSL300; t++) {
      if (!(targets & (1u << t))) continue;
      stage_entry *e = &stages[(*stage_count)++];
      e->record = describe(u, ids[i], (spfx_shader_target)t);
      if (t == SPFX_SHADER_TARGET_SPIRV) {
        e->code = u->code;
        e->record.code_bytes = (uint32_t)(u->words * sizeof(uint32_t));
        continue;
      }
      const char *text = shd_cross(&c->arena, &c->sources, u, (spfx_shader_target)t);
      if (!text) return false;
      e->code = text;
      e->record.code_bytes = (uint32_t)(strlen(text) + 1);
    }
  }
  return true;
}

static bool write_container(cook *c, const shd_cook_desc *desc, const shd_unit *units, shd_cooked *out) {
  int unit_count = desc->variant_count * SHD_STAGE_COUNT, stage_count = 0;
  uint16_t *ids = BAS_ARENA_ARRAY(&c->arena, uint16_t, unit_count);
  stage_entry *stages = BAS_ARENA_ARRAY(&c->arena, stage_entry, unit_count * SPFX_SHADER_TARGET_ESSL300);
  if (!make_stages(c, desc->targets, units, unit_count, ids, stages, &stage_count)) return false;

  spfx_shader_header h = {.magic = SPFX_SHADER_MAGIC,
                          .version = SPFX_SHADER_VERSION,
                          .kind = SPFX_SHADER_KIND_ENGINE,
                          .variant_count = (uint32_t)desc->variant_count,
                          .variant_offset = sizeof(spfx_shader_header),
                          .stage_count = (uint32_t)stage_count};
  h.stage_offset = h.variant_offset + h.variant_count * (uint32_t)sizeof(spfx_shader_variant);
  h.param_offset = h.stage_offset + h.stage_count * (uint32_t)sizeof(spfx_shader_stage);
  h.string_offset = h.param_offset;
  size_t size = h.string_offset;
  for (int i = 0; i < stage_count; i++) {
    stages[i].record.code_offset = (uint32_t)size;
    size += ((size_t)stages[i].record.code_bytes + 3) & ~(size_t)3; // SPIR-V is made of 32-bit words.
    if (size > SPFX_SHADER_MAX_BYTES) {
      shd_refuse(&c->sources, SHD_FRAGMENT_ENTRY, "Give the shader less to do, or split it.",
                 "The compiled shader is larger than %u MB.", SPFX_SHADER_MAX_BYTES >> 20);
      return false;
    }
  }
  h.total_bytes = (uint32_t)size;

  out->size = size;
  out->bytes = bas_alloc_zero(c->allocator, size);
  memcpy(out->bytes, &h, sizeof(h));
  for (int i = 0; i < desc->variant_count; i++) {
    spfx_shader_variant v = {.geometry = (uint8_t)desc->variants[i].geometry,
                             .pass = (uint8_t)desc->variants[i].pass,
                             .flags = (uint8_t)desc->variants[i].flags,
                             .vertex = ids[i * SHD_STAGE_COUNT + SHD_VERTEX],
                             .fragment = ids[i * SHD_STAGE_COUNT + SHD_FRAGMENT]};
    memcpy(out->bytes + h.variant_offset + (size_t)i * sizeof(v), &v, sizeof(v));
  }
  for (int i = 0; i < stage_count; i++) {
    const spfx_shader_stage *s = &stages[i].record;
    memcpy(out->bytes + h.stage_offset + (size_t)i * sizeof(*s), s, sizeof(*s));
    memcpy(out->bytes + s->code_offset, stages[i].code, s->code_bytes);
  }
  return true;
}

bool shd_cook(shd_slang *slang, spfx_allocator a, const shd_cook_desc *desc, shd_cooked *out) {
  *out = (shd_cooked){0};
  a = bas_allocator_or_default(a);
  BAS_ASSERT(desc->variant_count > 0 && desc->variant_count <= (int)SPFX_SHADER_MAX_VARIANTS,
             "variant count");
  BAS_ASSERT(desc->targets && !(desc->targets & ~0x1Eu), "languages");
  cook c = {.allocator = a, .reader = desc->reader, .sources.diag = desc->diag};
  bas_arena_init(&c.arena, a, 0);
  BAS_PUSH(a, &c.sources.files, (shd_source){bas_arena_strdup(&c.arena, bas_str(desc->path)), desc->source});

  int unit_count = desc->variant_count * SHD_STAGE_COUNT;
  shd_unit *units = BAS_ARENA_ARRAY(&c.arena, shd_unit, unit_count);
  bool ok = true;
  for (int i = 0; ok && i < desc->variant_count; i++)
    ok = compile_variant(&c, slang, desc, &desc->variants[i], &units[i * SHD_STAGE_COUNT]);
  ok = ok && shd_bind(&c.arena, &c.sources, units, unit_count) && write_container(&c, desc, units, out);
  if (ok) {
    out->file_count = c.sources.files.count;
    out->files = BAS_NEW_ARRAY(a, char *, out->file_count);
    for (int i = 0; i < out->file_count; i++) {
      size_t size = strlen(c.sources.files.items[i].path) + 1;
      out->files[i] = memcpy(bas_alloc(a, size), c.sources.files.items[i].path, size);
    }
  }
  BAS_ARRAY_FREE(a, &c.sources.files);
  bas_arena_free(&c.arena);
  return ok;
}

void shd_cooked_free(spfx_allocator a, shd_cooked *cooked) {
  a = bas_allocator_or_default(a);
  bas_free(a, cooked->bytes, cooked->size);
  for (int i = 0; i < cooked->file_count; i++) bas_free(a, cooked->files[i], strlen(cooked->files[i]) + 1);
  bas_free(a, cooked->files, sizeof(char *) * (size_t)cooked->file_count);
  *cooked = (shd_cooked){0};
}
