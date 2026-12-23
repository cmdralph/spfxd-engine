// Reads what a compiled stage uses, enforces the rules that keep a shader working on every graphics system,
// and assigns binding slots.
#include "shader/cook.h"

#include <spirv_cross_c.h>
#include <stdio.h>
#include <stdlib.h>

// ---- Pointing at the author's line ----

static bool is_word(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

static bool word_matches(spfx_str word, const char *words) {
  while (*words) {
    size_t n = strcspn(words, " .");
    bool prefix = n && words[n - 1] == '*';
    size_t len = prefix ? n - 1 : n;
    if (len && (prefix ? word.len >= len : word.len == len) && !memcmp(word.ptr, words, len)) return true;
    words += n;
    if (*words) words++;
  }
  return false;
}

typedef struct {
  const char *path;
  int line, column;
} place;

// Comments and strings don't count. With `outermost`, only words outside every brace do: declarations of
// resources are there, while a struct may well have a member of the same name.
static bool find_word(const shd_source *file, const char *words, bool outermost, place *out) {
  const char *s = file->text.ptr;
  size_t n = file->text.len, line_start = 0;
  int line = 1, depth = 0;
  for (size_t i = 0; i < n;) {
    char c = s[i], next = i + 1 < n ? s[i + 1] : 0;
    if (c == '\n') {
      line++;
      line_start = ++i;
    } else if (c == '/' && next == '/') {
      while (i < n && s[i] != '\n') i++;
    } else if (c == '/' && next == '*') {
      for (i += 2; i < n && !(s[i] == '*' && i + 1 < n && s[i + 1] == '/'); i++) {
        if (s[i] != '\n') continue;
        line++;
        line_start = i + 1;
      }
      i = BAS_MIN(i + 2, n);
    } else if (c == '"') {
      for (i++; i < n && s[i] != '"' && s[i] != '\n'; i++)
        if (s[i] == '\\' && i + 1 < n && s[i + 1] != '\n') i++;
      if (i < n && s[i] == '"') i++;
    } else if (is_word(c)) {
      size_t start = i;
      while (i < n && is_word(s[i])) i++;
      if ((!outermost || !depth) && word_matches((spfx_str){s + start, i - start}, words)) {
        *out = (place){file->path, line, (int)(start - line_start) + 1};
        return true;
      }
    } else {
      depth += (c == '{') - (c == '}');
      i++;
    }
  }
  return false;
}

void shd_refuse(const shd_sources *sources, const char *words, const char *hint, const char *format, ...) {
  char message[900];
  va_list args;
  va_start(args, format);
  vsnprintf(message, sizeof(message), format, args);
  va_end(args);
  place at = {.path = sources->files.count ? sources->files.items[0].path : NULL};
  bool found = false;
  for (int outermost = 1; outermost >= 0 && !found; outermost--)
    for (int i = 0; i < sources->files.count && !found; i++)
      found = find_word(&sources->files.items[i], words, outermost, &at);
  bas_report(
      sources->diag,
      (spfx_diag){
          .code = "shader.refused", .hint = hint, .path = at.path, .line = at.line, .column = at.column},
      "%s", message);
}

// ---- Rules on the code ----

typedef enum { RULE_BUILTIN, RULE_OP, RULE_CAPABILITY } rule_kind;

static const char id_hint[] = "Put the number into the vertex or instance data instead.";
static const char gather_text[] = "Texture gather doesn't exist in OpenGL ES 3.0";
static const char gather_hint[] = "Take the samples one by one with Sample or Load.";
static const char wide_hint[] = "Use float, int or uint.";

// Checked in this order, because one mistake can leave several traces and the first names it best.
static const struct {
  rule_kind kind;
  uint32_t value;
  const char *words, *message, *hint;
} rules[] = {
    {RULE_BUILTIN, SpvBuiltInVertexIndex, "SV_VertexID", "Shaders can't read the vertex number", id_hint},
    {RULE_BUILTIN, SpvBuiltInInstanceIndex, "SV_InstanceID", "Shaders can't read the instance number",
     id_hint},
    {RULE_OP, SpvOpImageGather, "Gather*", gather_text, gather_hint},
    {RULE_OP, SpvOpImageDrefGather, "Gather*", gather_text, gather_hint},
    {RULE_OP, SpvOpImageSampleDrefExplicitLod, "SampleCmpLevel* SampleCmpGrad",
     "Comparing at a chosen mip level doesn't exist in OpenGL ES 3.0", "Use SampleCmp."},
    {RULE_OP, SpvOpImageQueryLevels, "GetDimensions", "Shaders can't ask how many mip levels an image has",
     "Use the form of GetDimensions that only gives the size."},
    {RULE_OP, SpvOpImageQueryLod, "CalculateLevelOfDetail*",
     "Shaders can't ask which mip level would be sampled", "Compute it from ddx and ddy."},
    {RULE_CAPABILITY, SpvCapabilityFloat16, "half* float16_t*", "Shaders can't use 16-bit numbers",
     wide_hint},
    {RULE_CAPABILITY, SpvCapabilityInt16, "int16_t* uint16_t*", "Shaders can't use 16-bit numbers",
     wide_hint},
    {RULE_CAPABILITY, SpvCapabilityInt8, "int8_t* uint8_t*", "Shaders can't use 8-bit numbers", wide_hint},
    {RULE_CAPABILITY, SpvCapabilityFloat64, "double* float64_t*", "Shaders can't use 64-bit numbers",
     wide_hint},
    {RULE_CAPABILITY, SpvCapabilityInt64, "int64_t* uint64_t*", "Shaders can't use 64-bit numbers",
     wide_hint},
    {RULE_CAPABILITY, SpvCapabilityDerivativeControl, "ddx_fine ddx_coarse ddy_fine ddy_coarse fwidth_*",
     "Fine and coarse derivatives don't exist in OpenGL ES 3.0", "Use ddx, ddy or fwidth."},
};

static bool builtin_allowed(uint32_t b) {
  return b == SpvBuiltInPosition || b == SpvBuiltInFragCoord || b == SpvBuiltInFrontFacing ||
         b == SpvBuiltInFragDepth;
}

static bool capability_allowed(uint32_t c) {
  return c == SpvCapabilityMatrix || c == SpvCapabilityShader || c == SpvCapabilityImageQuery;
}

// Steps through the instructions. A length that makes no sense ends the walk.
static bool next_op(const shd_unit *u, size_t *at, const uint32_t **words, uint32_t *op, uint32_t *length) {
  if (*at >= u->words) return false;
  *words = u->code + *at;
  *op = (*words)[0] & 0xFFFFu;
  *length = (*words)[0] >> 16;
  if (!*length || *length > u->words - *at) return false;
  *at += *length;
  return true;
}

// What an instruction uses of one kind of thing, if anything.
static bool uses(const uint32_t *w, uint32_t op, uint32_t length, rule_kind kind, uint32_t *value) {
  if (kind == RULE_OP) {
    *value = op;
    return true;
  }
  if (kind == RULE_CAPABILITY) {
    if (op != SpvOpCapability || length < 2) return false;
    *value = w[1];
    return true;
  }
  uint32_t at = op == SpvOpMemberDecorate ? 3 : 2;
  if ((op != SpvOpMemberDecorate && op != SpvOpDecorate) || length < at + 2) return false;
  *value = w[at + 1];
  return w[at] == SpvDecorationBuiltIn;
}

static bool check_rules(const shd_sources *sources, const shd_unit *u) {
  const uint32_t *w;
  uint32_t op, length, value;
  for (int i = 0; i < BAS_COUNT(rules); i++) {
    for (size_t at = 5; next_op(u, &at, &w, &op, &length);) {
      if (!uses(w, op, length, rules[i].kind, &value) || value != rules[i].value) continue;
      shd_refuse(sources, rules[i].words, rules[i].hint, "%s.", rules[i].message);
      return false;
    }
  }
  return true;
}

// Whatever the rules above don't name. Runs last, because it can't tell which line is to blame.
static bool check_rest(const shd_sources *sources, const shd_unit *u) {
  const uint32_t *w;
  uint32_t op, length, value;
  static const char hint[] = "Shaders may use what OpenGL ES 3.0 offers.";
  for (size_t at = 5; next_op(u, &at, &w, &op, &length);) {
    if (uses(w, op, length, RULE_BUILTIN, &value) && !builtin_allowed(value)) {
      shd_refuse(sources, "", hint,
                 "The shader uses a system value that isn't available everywhere (SPIR-V built-in %u).",
                 value);
      return false;
    }
    if (uses(w, op, length, RULE_CAPABILITY, &value) && !capability_allowed(value)) {
      shd_refuse(sources, "", hint,
                 "The shader uses a feature that isn't available everywhere (SPIR-V capability %u).", value);
      return false;
    }
  }
  return true;
}

// ---- Reflection ----

typedef struct {
  bas_arena *arena;
  const shd_sources *sources;
  spvc_compiler compiler;
  spvc_resources resources;
  shd_unit *unit;
} reader;

static const char *keep(reader *r, const char *text) {
  return bas_arena_strdup(r->arena, bas_str(text));
}

static int list(reader *r, spvc_resource_type type, const spvc_reflected_resource **items) {
  size_t count = 0;
  if (spvc_resources_get_resource_list_for_type(r->resources, type, items, &count) != SPVC_SUCCESS) return 0;
  return (int)count;
}

static bool check_types(reader *r) {
  static const struct {
    spvc_resource_type type;
    const char *what, *hint;
  } refused[] = {
      {SPVC_RESOURCE_TYPE_STORAGE_BUFFER, "a storage buffer",
       "Put the data into a ConstantBuffer, or into an image read with Load."},
      {SPVC_RESOURCE_TYPE_STORAGE_IMAGE, "an image that shaders write to", "Render into the image instead."},
      {SPVC_RESOURCE_TYPE_SEPARATE_IMAGE, "an image without its sampler", "Declare it as Sampler2D."},
      {SPVC_RESOURCE_TYPE_SEPARATE_SAMPLERS, "a sampler without its image",
       "Declare the image as Sampler2D and drop the sampler."},
      {SPVC_RESOURCE_TYPE_PUSH_CONSTANT, "a push constant", "Put the value into a ConstantBuffer."},
      {SPVC_RESOURCE_TYPE_SUBPASS_INPUT, "a subpass input", "Declare it as Sampler2D."},
      {SPVC_RESOURCE_TYPE_ACCELERATION_STRUCTURE, "ray tracing data", NULL},
      {SPVC_RESOURCE_TYPE_ATOMIC_COUNTER, "an atomic counter", NULL},
      {SPVC_RESOURCE_TYPE_GL_PLAIN_UNIFORM, "a loose uniform", "Put the value into a ConstantBuffer."},
  };
  bool ok = true;
  for (int i = 0; i < BAS_COUNT(refused); i++) {
    const spvc_reflected_resource *items;
    int count = list(r, refused[i].type, &items);
    for (int k = 0; k < count; k++) {
      const char *name = spvc_compiler_get_name(r->compiler, items[k].id);
      if (!strcmp(name, "entryPointParams")) { // Slang's own name for uniform parameters of an entry point.
        const char *value = spvc_compiler_get_member_name(r->compiler, items[k].base_type_id, 0);
        shd_refuse(r->sources, value, "Put it into a ConstantBuffer.",
                   "\"%s\" is a uniform parameter of the entry point.", value);
      } else {
        shd_refuse(r->sources, name, refused[i].hint, "\"%s\" is %s, which shaders can't use here.", name,
                   refused[i].what);
      }
      ok = false;
    }
  }
  return ok;
}

static bool read_place(reader *r, const spvc_reflected_resource *item, shd_resource *out) {
  out->declared_set = spvc_compiler_get_decoration(r->compiler, item->id, SpvDecorationDescriptorSet);
  out->declared_binding = spvc_compiler_get_decoration(r->compiler, item->id, SpvDecorationBinding);
  unsigned set = 0, binding = 0;
  if (!spvc_compiler_get_binary_offset_for_decoration(r->compiler, item->id, SpvDecorationDescriptorSet,
                                                      &set) ||
      !spvc_compiler_get_binary_offset_for_decoration(r->compiler, item->id, SpvDecorationBinding,
                                                      &binding) ||
      set >= r->unit->words || binding >= r->unit->words) {
    shd_refuse(r->sources, out->name, NULL, "The compiler gave \"%s\" no binding.", out->name);
    return false;
  }
  out->set_word = set;
  out->binding_word = binding;
  return true;
}

static bool is_array(reader *r, const spvc_reflected_resource *item) {
  return spvc_type_get_num_array_dimensions(spvc_compiler_get_type_handle(r->compiler, item->type_id)) > 0;
}

static bool read_block(reader *r, const spvc_reflected_resource *item, shd_resource *out) {
  spvc_type type = spvc_compiler_get_type_handle(r->compiler, item->base_type_id);
  out->name = keep(r, spvc_compiler_get_name(r->compiler, item->id));
  int count = (int)spvc_type_get_num_member_types(type);
  out->members = BAS_ARENA_ARRAY(r->arena, shd_member, count);
  out->member_count = count;
  for (int i = 0; i < count; i++) {
    unsigned offset = 0;
    spvc_compiler_type_struct_member_offset(r->compiler, type, (unsigned)i, &offset);
    out->members[i].name =
        keep(r, spvc_compiler_get_member_name(r->compiler, item->base_type_id, (unsigned)i));
    out->members[i].offset = offset;
  }
  // Slang gathers uniforms outside a ConstantBuffer in a block of its own.
  if (count && !strcmp(out->name, "globalParams") &&
      !strncmp(spvc_compiler_get_name(r->compiler, item->base_type_id), "GlobalParams", 12)) {
    shd_refuse(r->sources, out->members[0].name, "Move it into a ConstantBuffer.",
               "\"%s\" is a uniform outside a ConstantBuffer.", out->members[0].name);
    return false;
  }
  if (is_array(r, item)) {
    shd_refuse(r->sources, out->name, "Declare them one by one, or put an array inside the buffer.",
               "\"%s\" is an array of constant buffers.", out->name);
    return false;
  }
  size_t bytes = 0;
  spvc_compiler_get_declared_struct_size(r->compiler, type, &bytes);
  if (!bytes || bytes > SPFX_SHADER_MAX_UNIFORM_BYTES) {
    shd_refuse(r->sources, out->name, "Put large tables into an image and read them with Load.",
               "The constant buffer \"%s\" has %zu bytes. The most is %u.", out->name, bytes,
               SPFX_SHADER_MAX_UNIFORM_BYTES);
    return false;
  }
  out->bytes = (uint32_t)bytes;
  return read_place(r, item, out);
}

static bool read_image(reader *r, const spvc_reflected_resource *item, shd_resource *out) {
  spvc_type type = spvc_compiler_get_type_handle(r->compiler, item->base_type_id);
  out->name = keep(r, spvc_compiler_get_name(r->compiler, item->id));
  if (is_array(r, item)) {
    shd_refuse(r->sources, out->name, "Use a Sampler2DArray.", "\"%s\" is an array of images.", out->name);
    return false;
  }
  spvc_type sampled = spvc_compiler_get_type_handle(r->compiler, spvc_type_get_image_sampled_type(type));
  if (spvc_type_get_basetype(sampled) != SPVC_BASETYPE_FP32) {
    shd_refuse(r->sources, out->name, "Declare it as Sampler2D and convert what Load returns.",
               "The image \"%s\" holds whole numbers. Images are always read as float.", out->name);
    return false;
  }
  bool arrayed = spvc_type_get_image_arrayed(type), shadow = spvc_type_get_image_is_depth(type);
  if (spvc_type_get_image_dimension(type) != SpvDim2D || spvc_type_get_image_multisampled(type) ||
      (arrayed && shadow)) {
    shd_refuse(r->sources, out->name, "Images are Sampler2D, Sampler2DArray or Sampler2DShadow.",
               "The image \"%s\" has a shape that shaders can't use here.", out->name);
    return false;
  }
  out->kind = shadow    ? SPFX_SHADER_TEXTURE_2D_SHADOW
              : arrayed ? SPFX_SHADER_TEXTURE_2D_ARRAY
                        : SPFX_SHADER_TEXTURE_2D;
  return read_place(r, item, out);
}

typedef bool (*read_fn)(reader *r, const spvc_reflected_resource *item, shd_resource *out);

static bool read_resources(reader *r, spvc_resource_type type, read_fn read, shd_resource **out,
                           int *out_count) {
  const spvc_reflected_resource *items;
  int count = list(r, type, &items);
  *out = BAS_ARENA_ARRAY(r->arena, shd_resource, count);
  *out_count = count;
  bool ok = true;
  for (int i = 0; i < count; i++) ok &= read(r, &items[i], &(*out)[i]);
  return ok;
}

static bool read_varyings(reader *r, spvc_resource_type type, uint32_t limit, const char *what,
                          shd_varying **out, int *out_count) {
  const spvc_reflected_resource *items;
  int count = list(r, type, &items);
  *out = BAS_ARENA_ARRAY(r->arena, shd_varying, count);
  *out_count = count;
  for (int i = 0; i < count; i++) {
    shd_varying *v = &(*out)[i];
    spvc_type t = spvc_compiler_get_type_handle(r->compiler, items[i].type_id);
    // "v.texel" and "entryPointParam_vertex_main.texel" are both the author's "texel".
    const char *name = spvc_compiler_get_name(r->compiler, items[i].id), *dot = strrchr(name, '.');
    v->name = keep(r, dot ? dot + 1 : name);
    v->location = spvc_compiler_get_decoration(r->compiler, items[i].id, SpvDecorationLocation);
    v->locations = spvc_type_get_columns(t);
    for (unsigned d = 0; d < spvc_type_get_num_array_dimensions(t); d++)
      v->locations *= BAS_MIN(spvc_type_get_array_dimension(t, d), 64u);
    v->components = spvc_type_get_vector_size(t);
    spvc_basetype base = spvc_type_get_basetype(t);
    v->scalar = base == SPVC_BASETYPE_INT32 ? SHD_INT : base == SPVC_BASETYPE_UINT32 ? SHD_UINT : SHD_FLOAT;
    if (base != SPVC_BASETYPE_INT32 && base != SPVC_BASETYPE_UINT32 && base != SPVC_BASETYPE_FP32) {
      shd_refuse(r->sources, v->name, wide_hint, "\"%s\" has a type that can't enter or leave a stage.",
                 v->name);
      return false;
    }
    if (v->location >= limit || v->locations > limit - v->location) {
      shd_refuse(r->sources, v->name, NULL, "\"%s\" is one too many: a shader has at most %u %s.", v->name,
                 limit, what);
      return false;
    }
  }
  return true;
}

static bool reflect(reader *r) {
  shd_unit *u = r->unit;
  bool vertex = u->stage == SHD_VERTEX;
  static const char between[] = "values between its stages";
  return check_types(r) &&
         read_resources(r, SPVC_RESOURCE_TYPE_UNIFORM_BUFFER, read_block, &u->blocks, &u->block_count) &&
         read_resources(r, SPVC_RESOURCE_TYPE_SAMPLED_IMAGE, read_image, &u->images, &u->image_count) &&
         read_varyings(r, SPVC_RESOURCE_TYPE_STAGE_INPUT, vertex ? 16 : 15,
                       vertex ? "vertex attributes" : between, &u->inputs, &u->input_count) &&
         read_varyings(r, SPVC_RESOURCE_TYPE_STAGE_OUTPUT, vertex ? 15 : 1,
                       vertex ? between : "colour output", &u->outputs, &u->output_count);
}

bool shd_reflect(bas_arena *arena, const shd_sources *sources, shd_unit *unit) {
  if (!check_rules(sources, unit)) return false;
  reader r = {.arena = arena, .sources = sources, .unit = unit};
  spvc_context context = NULL;
  spvc_parsed_ir ir;
  bool ok = false;
  if (spvc_context_create(&context) == SPVC_SUCCESS &&
      spvc_context_parse_spirv(context, unit->code, unit->words, &ir) == SPVC_SUCCESS &&
      spvc_context_create_compiler(context, SPVC_BACKEND_NONE, ir, SPVC_CAPTURE_MODE_TAKE_OWNERSHIP,
                                   &r.compiler) == SPVC_SUCCESS &&
      spvc_compiler_create_shader_resources(r.compiler, &r.resources) == SPVC_SUCCESS)
    ok = reflect(&r);
  else
    shd_refuse(sources, "", NULL, "The compiled shader can't be read: %s.",
               context ? spvc_context_get_last_error_string(context) : "out of memory");
  if (context) spvc_context_destroy(context);
  return ok && check_rest(sources, unit);
}

// ---- Slots ----

typedef enum { USE_UNIFORM, USE_VERTEX_IMAGE, USE_FRAGMENT_IMAGE, USE_COUNT } slot_use;

static const struct {
  slot_use use;
  const char *name;
  uint32_t slot;
} reserved[] = {
    {USE_UNIFORM, "spfx_frame", SPFX_SLOT_FRAME},
    {USE_UNIFORM, "spfx_pass", SPFX_SLOT_PASS},
    {USE_UNIFORM, "spfx_material", SPFX_SLOT_MATERIAL},
    {USE_UNIFORM, "spfx_params", SPFX_SLOT_PARAMS},
    {USE_VERTEX_IMAGE, "spfx_bones", SPFX_VTEX_BONES},
    {USE_FRAGMENT_IMAGE, "spfx_albedo", SPFX_TEX_ALBEDO},
    {USE_FRAGMENT_IMAGE, "spfx_normal", SPFX_TEX_NORMAL},
    {USE_FRAGMENT_IMAGE, "spfx_lights", SPFX_TEX_LIGHTS},
    {USE_FRAGMENT_IMAGE, "spfx_shadows", SPFX_TEX_SHADOWS},
};

static int compare_declared(const void *a, const void *b) {
  const shd_resource *x = *(shd_resource *const *)a, *y = *(shd_resource *const *)b;
  if (x->declared_set != y->declared_set) return x->declared_set < y->declared_set ? -1 : 1;
  if (x->declared_binding != y->declared_binding) return x->declared_binding < y->declared_binding ? -1 : 1;
  return strcmp(x->name, y->name);
}

static shd_resource *resources_of(const shd_unit *u, slot_use use, int *count) {
  bool wanted = use == USE_UNIFORM || (use == USE_VERTEX_IMAGE) == (u->stage == SHD_VERTEX);
  *count = !wanted ? 0 : use == USE_UNIFORM ? u->block_count : u->image_count;
  return use == USE_UNIFORM ? u->blocks : u->images;
}

static bool assign(bas_arena *arena, const shd_sources *sources, shd_unit *units, int count, slot_use use) {
  int total = 0, n, unique = 0;
  for (int i = 0; i < count; i++) {
    resources_of(&units[i], use, &n);
    total += n;
  }
  if (!total) return true;
  shd_resource **named = BAS_ARENA_ARRAY(arena, shd_resource *, total); // The first of each name.
  for (int i = 0; i < count; i++) {
    shd_resource *items = resources_of(&units[i], use, &n);
    for (int k = 0; k < n; k++) {
      // Within one stage, two of a name are two resources, from two modules or namespaces. Between stages and
      // variants the name is what makes them one.
      for (int m = 0; m < k; m++) {
        if (strcmp(items[m].name, items[k].name) != 0) continue;
        shd_refuse(sources, items[k].name,
                   "Rename one of them, also when they come from different modules or namespaces.",
                   "Two %s of one stage are both called \"%s\".",
                   use == USE_UNIFORM ? "constant buffers" : "images", items[k].name);
        return false;
      }
      int j = 0;
      while (j < unique && strcmp(named[j]->name, items[k].name) != 0) j++;
      if (j == unique) named[unique++] = &items[k];
    }
  }
  qsort(named, (size_t)unique, sizeof(named[0]), compare_declared);

  uint32_t limit = use == USE_UNIFORM ? SPFX_SHADER_UNIFORM_SLOTS : SPFX_SHADER_MAX_TEXTURES, taken = 0;
  for (int i = 0; i < unique; i++) {
    named[i]->slot = UINT32_MAX;
    for (int k = 0; k < BAS_COUNT(reserved); k++) {
      if (reserved[k].use != use || strcmp(reserved[k].name, named[i]->name) != 0) continue;
      named[i]->slot = reserved[k].slot;
      taken |= 1u << reserved[k].slot;
    }
  }
  for (int i = 0; i < unique; i++) {
    if (named[i]->slot != UINT32_MAX) continue;
    uint32_t slot = 0;
    while (slot < limit && (taken & (1u << slot))) slot++;
    if (slot == limit) {
      shd_refuse(sources, named[i]->name, NULL, "\"%s\" is one too many: a shader has at most %u %s.",
                 named[i]->name, limit, use == USE_UNIFORM ? "constant buffers" : "images per stage");
      return false;
    }
    named[i]->slot = slot;
    taken |= 1u << slot;
  }

  for (int i = 0; i < count; i++) {
    shd_resource *items = resources_of(&units[i], use, &n);
    uint32_t set = (units[i].stage == SHD_VERTEX ? 0u : 2u) + (use == USE_UNIFORM ? 1u : 0u);
    for (int k = 0; k < n; k++) {
      int j = 0;
      while (strcmp(named[j]->name, items[k].name) != 0) j++;
      items[k].slot = named[j]->slot;
      units[i].code[items[k].set_word] = set;
      units[i].code[items[k].binding_word] = items[k].slot;
    }
  }
  return true;
}

bool shd_bind(bas_arena *arena, const shd_sources *sources, shd_unit *units, int count) {
  for (int use = 0; use < USE_COUNT; use++)
    if (!assign(arena, sources, units, count, (slot_use)use)) return false;
  return true;
}
