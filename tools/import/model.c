// glTF and GLB files become mesh, material and texture payloads. cgltf reads the container, but it trusts
// more of the file's numbers than it may, so everything it will read through is checked here first.
#include "import/import.h"

#include <cgltf.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

// Far above any real model, and low enough that no sum or product of them wraps.
#define MOST_OFFSET     (1u << 30)
#define MOST_COUNT      (1u << 26)
#define MOST_STRIDE     (1u << 16)
#define MOST_BUFFERS    1024u
#define MOST_PRIMITIVES 16384u     // In the file, and again in one baked mesh.
#define MOST_READ       (1u << 26) // Index values in the file, all primitives together.
#define MOST_DEPTH      256
#define MOST_NAME       40 // Of a part, leaving room for its folder and a number to tell twins apart.
#define PART_SIZE       64
#define PATH_SIZE       1024

typedef struct model {
  const imp_model_io *io;
  const char *path;
  spfx_id asset;
  float scale;
  bas_arena arena;
  cgltf_options options;
  cgltf_data *data;
  spfx_id *image_ids, *material_ids;
  bas_map names, twins; // Part names taken, and the next number for a name that repeats.
  char subject[96];     // What is being cooked, such as mesh "Body"; empty for the file as a whole.
  bool warned_shapes;
} model;

static void report(const model *m, spfx_severity severity, const char *code, const char *hint,
                   const char *format, va_list args) SPFX_PRINTF(5, 0);
static void report(const model *m, spfx_severity severity, const char *code, const char *hint,
                   const char *format, va_list args) {
  char problem[512];
  vsnprintf(problem, sizeof(problem), format, args);
  spfx_diag diag = {.severity = severity, .code = code, .hint = hint, .path = m->path, .asset = m->asset};
  if (m->subject[0])
    bas_report(m->io->diag, diag, "In %s, the %s %s.", m->path, m->subject, problem);
  else
    bas_report(m->io->diag, diag, "%s %s.", m->path, problem);
}

static bool fail(const model *m, const char *code, const char *hint, const char *format, ...)
    SPFX_PRINTF(4, 5);
static bool fail(const model *m, const char *code, const char *hint, const char *format, ...) {
  va_list args;
  va_start(args, format);
  report(m, SPFX_ERROR, code, hint, format, args);
  va_end(args);
  return false;
}

static void warn(const model *m, const char *code, const char *hint, const char *format, ...)
    SPFX_PRINTF(4, 5);
static void warn(const model *m, const char *code, const char *hint, const char *format, ...) {
  va_list args;
  va_start(args, format);
  report(m, SPFX_WARNING, code, hint, format, args);
  va_end(args);
}

static bool damaged(const model *m, const char *what) {
  return fail(m, "import.model-damaged", "Export it again.", "is damaged: %s", what);
}

static bool too_large(const model *m, const char *what) {
  return fail(m, "import.model-too-large", "Split it into smaller models or simplify it.", "has too %s",
              what);
}

// ---- Files ----

// A URI from the file, joined with the model's folder, as a path inside the project. False if it would leave
// the project.
static bool inside_project(const char *joined, char out[PATH_SIZE]) {
  size_t length = 0;
  if (joined[0] == '/') return false;
  for (const char *at = joined; *at;) {
    size_t n = strcspn(at, "/");
    for (size_t i = 0; i < n; i++)
      if ((unsigned char)at[i] < 32 || at[i] == '\\' || at[i] == ':') return false;
    if (n == 2 && at[0] == '.' && at[1] == '.') {
      if (!length) return false;
      while (length && out[--length] != '/') {
      }
    } else if (n && !(n == 1 && at[0] == '.')) {
      if (length + n + 2 > PATH_SIZE) return false;
      if (length) out[length++] = '/';
      memcpy(out + length, at, n);
      length += n;
    }
    at += n + (at[n] == '/');
  }
  out[length] = 0;
  return length > 0;
}

static bool outside(const model *m, const char *uri) {
  return fail(m, "import.model-outside", "Keep its files in the project, next to it.",
              "names a file outside the project: \"%.200s\"", uri);
}

static cgltf_result read_file(const struct cgltf_memory_options *memory,
                              const struct cgltf_file_options *file, const char *path, cgltf_size *size,
                              void **data) {
  (void)memory;
  const model *m = file->user_data;
  char clean[PATH_SIZE];
  if (!inside_project(path, clean)) {
    outside(m, path);
    return cgltf_result_io_error;
  }
  size_t length = 0;
  const void *bytes = m->io->read(m->io->user, clean, &length);
  if (!bytes) {
    fail(m, "import.model-missing-file", "Copy it next to the model.", "needs \"%s\", which is not there",
         clean);
    return cgltf_result_file_not_found;
  }
  if (length < *size) {
    fail(m, "import.model-damaged", "Export it again.", "needs more bytes than \"%s\" holds", clean);
    return cgltf_result_data_too_short;
  }
  *data = (void *)(uintptr_t)bytes; // cgltf only reads it.
  *size = length;
  return cgltf_result_success;
}

// The bytes belong to the import.
static void release_file(const struct cgltf_memory_options *memory, const struct cgltf_file_options *file,
                         void *data) {
  (void)memory;
  (void)file;
  (void)data;
}

// ---- Checking ----

static bool check_lists(const model *m) {
  const cgltf_data *d = m->data;
  static const char *const KNOWN[] = {"KHR_mesh_quantization", "KHR_materials_unlit",
                                      "KHR_materials_emissive_strength"};
  for (size_t i = 0; i < d->extensions_required_count; i++) {
    bool known = false;
    for (int k = 0; k < BAS_COUNT(KNOWN); k++) known |= !strcmp(d->extensions_required[i], KNOWN[k]);
    if (!known)
      return fail(m, "import.model-unsupported", "Export it without that option.",
                  "needs %.100s, which this engine cannot read", d->extensions_required[i]);
  }
  if (d->buffers_count > MOST_BUFFERS) return too_large(m, "many buffers");
  if (d->nodes_count > IMP_MODEL_MAX_NODES) return too_large(m, "many objects");
  if (d->meshes_count > IMP_MODEL_MAX_MESHES) return too_large(m, "many meshes");
  if (d->materials_count > IMP_MODEL_MAX_MATERIALS) return too_large(m, "many materials");
  if (d->images_count > IMP_MODEL_MAX_IMAGES) return too_large(m, "many pictures");
  for (size_t i = 0; i < d->buffers_count; i++) {
    const char *uri = d->buffers[i].uri;
    if (d->buffers[i].size > MOST_OFFSET) return too_large(m, "much data");
    if (uri && strncmp(uri, "data:", 5) && (uri[0] == '/' || strstr(uri, "://"))) return outside(m, uri);
  }
  return true;
}

static bool check_views(const model *m) {
  const cgltf_data *d = m->data;
  for (size_t i = 0; i < d->buffers_count; i++)
    if (!d->buffers[i].data || (uintptr_t)d->buffers[i].data % 4)
      return damaged(m, "part of its data is missing or misaligned");
  for (size_t i = 0; i < d->buffer_views_count; i++) {
    const cgltf_buffer_view *v = &d->buffer_views[i];
    if (v->has_meshopt_compression) return damaged(m, "it holds compressed data");
    if (!v->buffer || v->offset > MOST_OFFSET || v->size > MOST_OFFSET || v->stride > MOST_STRIDE ||
        v->offset + v->size > v->buffer->size)
      return damaged(m, "a block of data lies outside its buffer");
  }
  return true;
}

// Whether `count` elements fit the view and can be read where they lie without misaligned access.
static bool fits(const cgltf_buffer_view *view, size_t offset, size_t stride, size_t count, size_t element,
                 size_t component) {
  return view && component && element && offset <= MOST_OFFSET &&
         (uint64_t)offset + (uint64_t)stride * (count - 1) + element <= view->size &&
         (view->offset + offset) % component == 0 && stride % component == 0;
}

static bool check_accessors(const model *m) {
  for (size_t i = 0; i < m->data->accessors_count; i++) {
    const cgltf_accessor *a = &m->data->accessors[i];
    size_t component = cgltf_component_size(a->component_type);
    size_t element = cgltf_calc_size(a->type, a->component_type);
    if (!a->count || a->count > MOST_COUNT || a->offset > MOST_OFFSET || a->stride > MOST_STRIDE ||
        !component || !element)
      return damaged(m, "a list of values has an impossible size");
    if (a->buffer_view && !fits(a->buffer_view, a->offset, a->stride, a->count, element, component))
      return damaged(m, "a list of values lies outside its data");
    if (!a->is_sparse) continue;
    const cgltf_accessor_sparse *s = &a->sparse;
    size_t index = cgltf_component_size(s->indices_component_type);
    if (!s->count || s->count > a->count ||
        !fits(s->indices_buffer_view, s->indices_byte_offset, index, s->count, index, index) ||
        !fits(s->values_buffer_view, s->values_byte_offset, element, s->count, element, component))
      return damaged(m, "a list of changed values lies outside its data");
  }
  return true;
}

// Bounds the work of cgltf_validate and of baking, both of which a small file could otherwise make endless.
static bool check_work(const model *m) {
  size_t primitives = 0;
  uint64_t indices = 0;
  for (size_t i = 0; i < m->data->meshes_count; i++) {
    const cgltf_mesh *mesh = &m->data->meshes[i];
    primitives += mesh->primitives_count;
    if (primitives > MOST_PRIMITIVES) return too_large(m, "many pieces");
    for (size_t p = 0; p < mesh->primitives_count; p++) {
      const cgltf_accessor *a = mesh->primitives[p].indices;
      if (a) indices += a->count;
      if (indices > MOST_READ) return too_large(m, "many triangles");
    }
  }
  for (size_t i = 0; i < m->data->nodes_count; i++) {
    int depth = 0;
    for (const cgltf_node *n = m->data->nodes[i].parent; n; n = n->parent)
      if (++depth > MOST_DEPTH) return damaged(m, "its objects are nested too deeply or in a circle");
  }
  return true;
}

static bool open_file(model *m, spfx_bytes file) {
  if (file.len > IMP_MODEL_MAX_FILE) return too_large(m, "much data");
  m->options.file = (struct cgltf_file_options){read_file, release_file, m};
  cgltf_result result = cgltf_parse(&m->options, file.ptr, file.len, &m->data);
  if (result != cgltf_result_success)
    return fail(m, "import.model-damaged", "Export it again as glTF 2.0 (.glb).",
                "is not a glTF 2.0 file, or it is damaged");
  if (!check_lists(m)) return false;
  if (cgltf_load_buffers(&m->options, m->data, m->path) != cgltf_result_success)
    return damaged(m, "its data cannot be read");
  if (!check_views(m) || !check_accessors(m) || !check_work(m)) return false;
  if (cgltf_validate(m->data) != cgltf_result_success) return damaged(m, "its contents do not agree");
  return true;
}

// ---- Names ----

// "mesh/Body" from the file's own name for a thing, so it stays the same when other things change. Repeated
// names get ".2", ".3" in the order of the file. Also remembers the thing for messages.
static void part_name(model *m, const char *folder, const char *kind, const char *raw, size_t index,
                      char out[PART_SIZE]) {
  char name[MOST_NAME + 1];
  size_t length = 0;
  if (raw && raw[0]) {
    char *decoded = bas_arena_strdup(&m->arena, bas_str(raw));
    cgltf_decode_string(decoded);
    spfx_str text = bas_str(decoded);
    for (size_t at = 0; at < text.len && length < MOST_NAME;) {
      uint32_t c = bas_utf8_next(text, &at);
      bool plain = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' ||
                   c == '.' || c == '-' || c == '/';
      name[length++] = plain ? (char)c : '_';
    }
  }
  name[length] = 0;
  if (!length) snprintf(name, sizeof(name), "%s%zu", kind, index);
  snprintf(out, PART_SIZE, "%s/%s", folder, name);
  uint64_t base = bas_hash_str(bas_str(out)) | 1, next = 2;
  bas_map_get(&m->twins, base, &next);
  while (bas_map_get(&m->names, bas_hash_str(bas_str(out)) | 1, NULL))
    snprintf(out, PART_SIZE, "%s/%s.%u", folder, name, (unsigned)next++);
  bas_map_set(&m->twins, base, next);
  bas_map_set(&m->names, bas_hash_str(bas_str(out)) | 1, 1);
  snprintf(m->subject, sizeof(m->subject), "%s \"%s\"", kind, strchr(out, '/') + 1);
}

// ---- Pictures and materials ----

static uint32_t sampler_flags(const cgltf_sampler *s) {
  if (!s) return SPFX_TEXTURE_REPEAT; // glTF's default.
  uint32_t flags = s->mag_filter == cgltf_filter_type_nearest ? SPFX_TEXTURE_SHARP : 0;
  if (s->wrap_s != cgltf_wrap_mode_clamp_to_edge || s->wrap_t != cgltf_wrap_mode_clamp_to_edge)
    flags |= SPFX_TEXTURE_REPEAT;
  return flags;
}

// Sampling comes from the first texture that shows each picture. A picture used only for numbers, such as a
// bump map, is not a colour.
static void picture_flags(model *m, uint32_t *flags) {
  const cgltf_data *d = m->data;
  uint8_t *seen = bas_arena_alloc_zero(&m->arena, d->images_count + 1);
  uint8_t *use = bas_arena_alloc_zero(&m->arena, d->images_count + 1); // 1: colour, 2: numbers.
  for (size_t i = 0; i < d->textures_count; i++) {
    const cgltf_texture *t = &d->textures[i];
    if (!t->image) continue;
    size_t at = (size_t)(t->image - d->images);
    if (!seen[at]) flags[at] = sampler_flags(t->sampler);
    seen[at] = 1;
  }
  for (size_t i = 0; i < d->materials_count; i++) {
    const cgltf_material *mat = &d->materials[i];
    const cgltf_texture *textures[] = {mat->pbr_metallic_roughness.base_color_texture.texture,
                                       mat->emissive_texture.texture,
                                       mat->pbr_metallic_roughness.metallic_roughness_texture.texture,
                                       mat->normal_texture.texture, mat->occlusion_texture.texture};
    for (int k = 0; k < BAS_COUNT(textures); k++)
      if (textures[k] && textures[k]->image) use[textures[k]->image - d->images] |= k < 2 ? 1 : 2;
  }
  for (size_t i = 0; i < d->images_count; i++)
    if (use[i] == 2) flags[i] |= SPFX_TEXTURE_LINEAR;
}

// A picture kept in another file is the project's own image asset, with its own import settings.
static bool linked_picture(model *m, const char *uri, spfx_id *out) {
  if (uri[0] == '/' || strstr(uri, "://")) return outside(m, uri);
  const char *slash = strrchr(m->path, '/');
  int folder = slash ? (int)(slash - m->path) + 1 : 0;
  char *decoded = bas_arena_strdup(&m->arena, bas_str(uri));
  cgltf_decode_uri(decoded);
  char clean[PATH_SIZE];
  if (!inside_project(bas_arena_printf(&m->arena, "%.*s%s", folder, m->path, decoded), clean))
    return outside(m, uri);
  *out = m->io->find(m->io->user, clean);
  if (!out->value)
    return fail(m, "import.model-missing-file", "Copy the picture into the project.",
                "needs the picture \"%s\", which is not in the project", clean);
  return true;
}

static bool emit_picture(model *m, size_t index, spfx_bytes bytes, uint32_t flags) {
  char part[PART_SIZE];
  part_name(m, "image", "image", m->data->images[index].name, index, part);
  spfx_bytes payload;
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  if (!imp_texture_cook(bytes, m->path, flags, heap, m->io->diag, &payload)) return false;
  bool sent = m->io->emit(m->io->user, part, SPFX_BLOB_TEXTURE, SPFX_TEXTURE_LAYOUT, payload);
  bas_free(heap, (void *)(uintptr_t)payload.ptr, payload.len);
  m->image_ids[index] = imp_part_id(m->asset, part);
  return sent;
}

static bool cook_picture(model *m, size_t index, uint32_t flags) {
  const cgltf_image *image = &m->data->images[index];
  snprintf(m->subject, sizeof(m->subject), "picture %zu", index);
  if (image->buffer_view) {
    const cgltf_buffer_view *v = image->buffer_view;
    const uint8_t *at = (const uint8_t *)v->buffer->data + v->offset;
    return emit_picture(m, index, (spfx_bytes){at, v->size}, flags);
  }
  if (!image->uri) return damaged(m, "it has no data");
  if (strncmp(image->uri, "data:", 5)) return linked_picture(m, image->uri, &m->image_ids[index]);
  const char *comma = strchr(image->uri, ',');
  if (!comma || comma - image->uri < 7 || strncmp(comma - 7, ";base64", 7))
    return damaged(m, "it is not stored as base64");
  size_t length = strlen(comma + 1);
  while (length && comma[length] == '=') length--;
  size_t size = length / 4 * 3 + (length % 4 ? length % 4 - 1 : 0);
  void *bytes = NULL;
  if (!size || cgltf_load_buffer_base64(&m->options, size, comma + 1, &bytes) != cgltf_result_success)
    return damaged(m, "its data cannot be read");
  bool good = emit_picture(m, index, (spfx_bytes){bytes, size}, flags);
  free(bytes); // cgltf allocates from the C heap.
  return good;
}

static bool cook_pictures(model *m) {
  size_t count = m->data->images_count;
  m->image_ids = BAS_ARENA_ARRAY(&m->arena, spfx_id, count + 1);
  uint32_t *flags = BAS_ARENA_ARRAY(&m->arena, uint32_t, count + 1);
  picture_flags(m, flags);
  for (size_t i = 0; i < count; i++)
    if (!cook_picture(m, i, flags[i])) return false;
  return true;
}

// glTF gives colour factors in linear light; the engine keeps colours as a colour picker shows them.
static float encoded(float linear) {
  if (!(linear > 0) || !isfinite(linear)) return 0;
  if (linear == 1) return 1; // Exactly, so that white stays white.
  return linear <= 0.0031308f ? linear * 12.92f : 1.055f * powf(linear, 1 / 2.4f) - 0.055f;
}

// A number that must lie from 0 to 1, noting when it had to be brought there.
static float fraction(float value, float otherwise, bool *limited) {
  if (value >= 0 && value <= 1) return value;
  *limited = true;
  return value > 1 ? 1 : value < 0 ? 0 : otherwise;
}

static spfx_material_payload material_of(const model *m, const cgltf_material *in, bool *limited) {
  spfx_material_payload out = {
      .color = {1, 1, 1, 1}, .emissive = {0, 0, 0, 1}, .roughness = 1, .metallic = 1};
  const cgltf_texture *base = NULL;
  if (in->has_pbr_metallic_roughness) {
    const cgltf_pbr_metallic_roughness *pbr = &in->pbr_metallic_roughness;
    const float *c = pbr->base_color_factor;
    out.color = (spfx_color){encoded(fraction(c[0], 1, limited)), encoded(fraction(c[1], 1, limited)),
                             encoded(fraction(c[2], 1, limited)), fraction(c[3], 1, limited)};
    out.roughness = fraction(pbr->roughness_factor, 1, limited);
    out.metallic = fraction(pbr->metallic_factor, 1, limited);
    base = pbr->base_color_texture.texture;
  }
  float strength = in->has_emissive_strength ? in->emissive_strength.emissive_strength : 1;
  float *emissive[3] = {&out.emissive.r, &out.emissive.g, &out.emissive.b};
  for (int i = 0; i < 3; i++) {
    float light = in->emissive_factor[i] * strength; // May be brighter than 1.
    *limited |= !(light >= 0) || !isfinite(light);
    *emissive[i] = encoded(light);
  }
  if (in->double_sided) out.flags |= SPFX_MATERIAL_DOUBLE_SIDED;
  // See-through materials are cut out: the renderer does not blend meshes.
  if (in->alpha_mode != cgltf_alpha_mode_opaque) out.flags |= SPFX_MATERIAL_CUTOUT;
  if (base && base->image) out.image = m->image_ids[base->image - m->data->images];
  return out;
}

static bool cook_materials(model *m) {
  size_t count = m->data->materials_count;
  m->material_ids = BAS_ARENA_ARRAY(&m->arena, spfx_id, count + 1); // The last one stays zero: none.
  for (size_t i = 0; i < count; i++) {
    char part[PART_SIZE];
    part_name(m, "material", "material", m->data->materials[i].name, i, part);
    bool limited = false;
    spfx_material_payload payload = material_of(m, &m->data->materials[i], &limited);
    if (limited)
      warn(m, "import.model-material-range", "Correct the material and export again.",
           "has values outside what is possible, which were brought into range");
    if (payload.image.value) m->io->needs(m->io->user, payload.image);
    if (!m->io->emit(m->io->user, part, SPFX_BLOB_MATERIAL, SPFX_MATERIAL_LAYOUT,
                     (spfx_bytes){&payload, sizeof(payload)}))
      return false;
    m->material_ids[i] = imp_part_id(m->asset, part);
  }
  return true;
}

// ---- Meshes ----

// What one primitive adds to a baked mesh.
typedef struct piece {
  const cgltf_accessor *position, *normal, *uv, *indices;
  size_t material, triangles, vertices; // material == materials_count: none.
} piece;

typedef struct baking {
  spfx_mesh_part parts[SPFX_MESH_MAX_PARTS];
  uint32_t *cursor; // [material] The next free index of its part.
  uint32_t *slot;   // [material] Its part + 1, or zero.
  uint32_t part_count, pieces;
  uint64_t vertices, indices;
  uint8_t *vertex_at, *index_at;
  uint32_t next_vertex;
  bool wide;
  float min[3], max[3];
} baking;

// Where one object puts its mesh: the matrix, and the one that turns normals with it.
typedef struct placement {
  float m[16], normal[9];
  bool mirrored;
} placement;

static void cross(const float *a, const float *b, float *out) {
  out[0] = a[1] * b[2] - a[2] * b[1];
  out[1] = a[2] * b[0] - a[0] * b[2];
  out[2] = a[0] * b[1] - a[1] * b[0];
}

static placement place(const cgltf_node *node) {
  placement p = {.m = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
  // A skinned mesh is placed by its skeleton, which is not read: it keeps the pose it was made in.
  if (!node->skin) cgltf_node_transform_world(node, p.m);
  cross(p.m + 4, p.m + 8, p.normal);
  cross(p.m + 8, p.m, p.normal + 3);
  cross(p.m, p.m + 4, p.normal + 6);
  p.mirrored = p.m[0] * p.normal[0] + p.m[1] * p.normal[1] + p.m[2] * p.normal[2] < 0;
  if (p.mirrored)
    for (int i = 0; i < 9; i++) p.normal[i] = -p.normal[i];
  return p;
}

// Fills `out` for a primitive that has triangles. 0: nothing to draw; -1: refused.
static int piece_of(model *m, const cgltf_primitive *prim, piece *out) {
  *out = (piece){.indices = prim->indices, .material = m->data->materials_count};
  if (prim->type != cgltf_primitive_type_triangles && prim->type != cgltf_primitive_type_triangle_strip &&
      prim->type != cgltf_primitive_type_triangle_fan) {
    if (!m->warned_shapes)
      warn(m, "import.model-lines", "Turn them into triangles if they should show.",
           "holds points or lines, which are left out");
    m->warned_shapes = true;
    return 0;
  }
  int uv_set = 0;
  if (prim->material) {
    out->material = (size_t)(prim->material - m->data->materials);
    uv_set = prim->material->pbr_metallic_roughness.base_color_texture.texcoord;
  }
  out->position = cgltf_find_accessor(prim, cgltf_attribute_type_position, 0);
  out->normal = cgltf_find_accessor(prim, cgltf_attribute_type_normal, 0);
  out->uv = cgltf_find_accessor(prim, cgltf_attribute_type_texcoord, uv_set);
  if (!out->position || out->position->type != cgltf_type_vec3 ||
      (out->normal && out->normal->type != cgltf_type_vec3) ||
      (out->uv && out->uv->type != cgltf_type_vec2) || (out->indices && out->indices->is_sparse)) {
    damaged(m, "its points or triangles are stored in an impossible way");
    return -1;
  }
  size_t corners = out->indices ? out->indices->count : out->position->count;
  bool list = prim->type == cgltf_primitive_type_triangles;
  out->triangles = list ? corners / 3 : corners >= 3 ? corners - 2 : 0;
  // Without normals every triangle is flat, so it needs corners of its own.
  out->vertices = out->normal ? out->position->count : out->triangles * 3;
  return out->triangles ? 1 : 0;
}

static bool count_piece(model *m, baking *b, const piece *p) {
  if (++b->pieces > MOST_PRIMITIVES) return too_large(m, "many pieces");
  b->vertices += p->vertices;
  b->indices += (uint64_t)p->triangles * 3;
  if (b->vertices > IMP_MODEL_MAX_VERTICES || b->indices > IMP_MODEL_MAX_INDICES)
    return too_large(m, "many triangles");
  if (!b->slot[p->material]) {
    if (b->part_count == SPFX_MESH_MAX_PARTS) return too_large(m, "many materials in one mesh");
    b->parts[b->part_count] = (spfx_mesh_part){.material = m->material_ids[p->material]};
    b->slot[p->material] = ++b->part_count;
  }
  b->parts[b->slot[p->material] - 1].index_count += (uint32_t)(p->triangles * 3);
  return true;
}

// The three corners of triangle t, as numbers of the primitive's points.
static bool corners_of(const cgltf_primitive *prim, const piece *p, size_t t, bool mirrored, size_t out[3]) {
  if (prim->type == cgltf_primitive_type_triangle_strip) {
    out[0] = t, out[1] = t + 1 + t % 2, out[2] = t + 2 - t % 2;
  } else if (prim->type == cgltf_primitive_type_triangle_fan) {
    out[0] = t + 1, out[1] = t + 2, out[2] = 0;
  } else {
    out[0] = t * 3, out[1] = t * 3 + 1, out[2] = t * 3 + 2;
  }
  for (int i = 0; i < 3; i++) {
    if (p->indices) out[i] = cgltf_accessor_read_index(p->indices, out[i]);
    if (out[i] >= p->position->count) return false;
  }
  if (mirrored) { // Keeps the front face in front.
    size_t swap = out[1];
    out[1] = out[2], out[2] = swap;
  }
  return true;
}

static bool vertex_of(const model *m, const placement *at, const piece *p, size_t index,
                      spfx_mesh_vertex *out, float normal[3]) {
  float v[3] = {0}, n[3] = {0, 1, 0}, uv[2] = {0};
  *out = (spfx_mesh_vertex){0};
  if (!cgltf_accessor_read_float(p->position, index, v, 3) ||
      (p->normal && !cgltf_accessor_read_float(p->normal, index, n, 3)) ||
      (p->uv && !cgltf_accessor_read_float(p->uv, index, uv, 2)))
    return false;
  for (int i = 0; i < 3; i++) {
    out->position[i] =
        (at->m[i] * v[0] + at->m[4 + i] * v[1] + at->m[8 + i] * v[2] + at->m[12 + i]) * m->scale;
    normal[i] = at->normal[i] * n[0] + at->normal[3 + i] * n[1] + at->normal[6 + i] * n[2];
    if (!isfinite(out->position[i])) return false;
  }
  out->uv[0] = uv[0], out->uv[1] = uv[1];
  return isfinite(uv[0]) && isfinite(uv[1]);
}

static bool bad_point(const model *m) {
  return fail(m, "import.model-point", "Look for objects scaled to infinity and export again.",
              "has a point that is not a number");
}

static void put_vertex(baking *b, uint32_t index, spfx_mesh_vertex *v, const float normal[3]) {
  float length = sqrtf(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]);
  bool usable = length > 1e-20f && isfinite(length);
  for (int i = 0; i < 3; i++)
    v->normal[i] = usable ? (int8_t)lroundf(normal[i] / length * 127) : i == 1 ? 127 : 0;
  memcpy(b->vertex_at + (size_t)index * sizeof(*v), v, sizeof(*v));
  for (int i = 0; i < 3; i++) {
    b->min[i] = fminf(b->min[i], v->position[i]);
    b->max[i] = fmaxf(b->max[i], v->position[i]);
  }
}

static void put_index(baking *b, uint32_t at, uint32_t value) {
  uint16_t narrow = (uint16_t)value;
  if (b->wide)
    memcpy(b->index_at + (size_t)at * 4, &value, 4);
  else
    memcpy(b->index_at + (size_t)at * 2, &narrow, 2);
}

static bool write_piece(model *m, baking *b, const placement *at, const cgltf_primitive *prim,
                        const piece *p) {
  uint32_t first = b->next_vertex, *cursor = &b->cursor[p->material];
  b->next_vertex += (uint32_t)p->vertices;
  spfx_mesh_vertex v;
  float normal[3];
  for (size_t i = 0; p->normal && i < p->position->count; i++) {
    if (!vertex_of(m, at, p, i, &v, normal)) return bad_point(m);
    put_vertex(b, first + (uint32_t)i, &v, normal);
  }
  for (size_t t = 0; t < p->triangles; t++) {
    size_t corner[3];
    if (!corners_of(prim, p, t, at->mirrored, corner))
      return damaged(m, "a triangle uses a point that does not exist");
    if (p->normal) {
      for (int i = 0; i < 3; i++) put_index(b, (*cursor)++, first + (uint32_t)corner[i]);
      continue;
    }
    spfx_mesh_vertex flat[3];
    for (int i = 0; i < 3; i++)
      if (!vertex_of(m, at, p, corner[i], &flat[i], normal)) return bad_point(m);
    float u[3], w[3];
    for (int i = 0; i < 3; i++) {
      u[i] = flat[1].position[i] - flat[0].position[i];
      w[i] = flat[2].position[i] - flat[0].position[i];
    }
    cross(u, w, normal);
    for (int i = 0; i < 3; i++) {
      uint32_t index = first + (uint32_t)(t * 3) + (uint32_t)i;
      put_vertex(b, index, &flat[i], normal);
      put_index(b, (*cursor)++, index);
    }
  }
  return true;
}

// Visits every drawable primitive of the objects, counting them and then writing them.
static bool bake_pass(model *m, baking *b, const cgltf_node *const *nodes, size_t count, bool write) {
  size_t visited = 0;
  for (size_t n = 0; n < count; n++) {
    const cgltf_mesh *mesh = nodes[n]->mesh;
    placement at = write ? place(nodes[n]) : (placement){0};
    // Bounds the walk even over meshes that draw nothing.
    visited += mesh->primitives_count + 1;
    if (visited > (size_t)MOST_PRIMITIVES + IMP_MODEL_MAX_NODES) return too_large(m, "many pieces");
    for (size_t i = 0; i < mesh->primitives_count; i++) {
      piece p;
      int drawn = piece_of(m, &mesh->primitives[i], &p);
      if (drawn < 0) return false;
      if (!drawn) continue;
      if (write ? !write_piece(m, b, &at, &mesh->primitives[i], &p) : !count_piece(m, b, &p)) return false;
    }
  }
  return true;
}

// Writes the payload of the objects' meshes as they stand in the model, one part per material. *drawn is
// false, and nothing is sent, if they hold no triangles.
static bool bake(model *m, const char *part, const cgltf_node *const *nodes, size_t count, bool *drawn) {
  size_t materials = m->data->materials_count + 1;
  bas_arena_mark mark = bas_arena_save(&m->arena);
  baking b = {.cursor = BAS_ARENA_ARRAY(&m->arena, uint32_t, materials),
              .slot = BAS_ARENA_ARRAY(&m->arena, uint32_t, materials),
              .min = {INFINITY, INFINITY, INFINITY},
              .max = {-INFINITY, -INFINITY, -INFINITY}};
  bool good = bake_pass(m, &b, nodes, count, false);
  *drawn = good && b.part_count;
  if (!*drawn) {
    bas_arena_restore(&m->arena, mark);
    return good;
  }
  b.wide = b.vertices > 65536;
  spfx_mesh_payload head = {.vertex_count = (uint32_t)b.vertices,
                            .index_count = (uint32_t)b.indices,
                            .part_count = b.part_count,
                            .parts_offset = sizeof(head)};
  head.vertices_offset = head.parts_offset + b.part_count * (uint32_t)sizeof(spfx_mesh_part);
  head.indices_offset = head.vertices_offset + head.vertex_count * (uint32_t)sizeof(spfx_mesh_vertex);
  size_t size = head.indices_offset + (size_t)head.index_count * (b.wide ? 4 : 2);
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  uint8_t *payload = bas_alloc_zero(heap, size);
  b.vertex_at = payload + head.vertices_offset;
  b.index_at = payload + head.indices_offset;
  uint32_t next = 0;
  for (uint32_t i = 0; i < b.part_count; i++) {
    b.parts[i].first_index = next;
    next += b.parts[i].index_count;
  }
  for (size_t i = 0; i < materials; i++)
    if (b.slot[i]) b.cursor[i] = b.parts[b.slot[i] - 1].first_index;
  good = bake_pass(m, &b, nodes, count, true);
  if (good) {
    memcpy(head.min, b.min, sizeof(head.min));
    memcpy(head.max, b.max, sizeof(head.max));
    memcpy(payload, &head, sizeof(head));
    memcpy(payload + head.parts_offset, b.parts, b.part_count * sizeof(spfx_mesh_part));
    for (uint32_t i = 0; i < b.part_count; i++)
      if (b.parts[i].material.value) m->io->needs(m->io->user, b.parts[i].material);
    good = m->io->emit(m->io->user, part, SPFX_BLOB_MESH, SPFX_MESH_LAYOUT, (spfx_bytes){payload, size});
  }
  bas_free(heap, payload, size);
  bas_arena_restore(&m->arena, mark);
  return good;
}

// The objects of the file's scene that show a mesh, in file order.
static size_t shown_nodes(model *m, const cgltf_node **out) {
  const cgltf_data *d = m->data;
  const cgltf_scene *scene = d->scene ? d->scene : d->scenes_count ? &d->scenes[0] : NULL;
  uint8_t *root = bas_arena_alloc_zero(&m->arena, d->nodes_count + 1);
  for (size_t i = 0; scene && i < scene->nodes_count; i++) root[scene->nodes[i] - d->nodes] = 1;
  size_t count = 0;
  for (size_t i = 0; i < d->nodes_count; i++) {
    const cgltf_node *top = &d->nodes[i];
    while (top->parent) top = top->parent;
    if (d->nodes[i].mesh && (!scene || root[top - d->nodes])) out[count++] = &d->nodes[i];
  }
  return count;
}

static bool cook_meshes(model *m) {
  const cgltf_data *d = m->data;
  const cgltf_node **shown = BAS_ARENA_ARRAY(&m->arena, const cgltf_node *, d->nodes_count + 1);
  const cgltf_node **grouped = BAS_ARENA_ARRAY(&m->arena, const cgltf_node *, d->nodes_count + 1);
  size_t *start = BAS_ARENA_ARRAY(&m->arena, size_t, d->meshes_count + 2);
  size_t count = shown_nodes(m, shown);
  for (size_t i = 0; i < count; i++) start[shown[i]->mesh - d->meshes + 2]++;
  for (size_t i = 2; i < d->meshes_count + 2; i++) start[i] += start[i - 1];
  for (size_t i = 0; i < count; i++) grouped[start[shown[i]->mesh - d->meshes + 1]++] = shown[i];

  bool any = false, drawn = false;
  for (size_t i = 0; i < d->meshes_count; i++) {
    size_t objects = start[i + 1] - start[i];
    if (!objects) continue;
    const char *name = d->meshes[i].name ? d->meshes[i].name : grouped[start[i]]->name;
    char part[PART_SIZE];
    part_name(m, "mesh", "mesh", name, i, part);
    if (!bake(m, part, grouped + start[i], objects, &drawn)) return false;
    if (!drawn)
      warn(m, "import.model-no-triangles", "Remove it, or give it faces.",
           "has no triangles, so it is left out");
    any |= drawn;
  }
  m->subject[0] = 0;
  if (!any)
    return fail(m, "import.model-empty", "Export a model that holds at least one mesh.",
                "has nothing to draw");
  return bake(m, NULL, shown, count, &drawn);
}

bool imp_model_cook(spfx_bytes file, const char *path, spfx_id asset, float scale, const imp_model_io *io) {
  model m = {.io = io, .path = path, .asset = asset, .scale = scale};
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  bas_arena_init(&m.arena, heap, 0);
  bas_map_init(&m.names, heap);
  bas_map_init(&m.twins, heap);
  bool good = open_file(&m, file) && cook_pictures(&m) && cook_materials(&m) && cook_meshes(&m);
  cgltf_free(m.data);
  bas_map_free(&m.names);
  bas_map_free(&m.twins);
  bas_arena_free(&m.arena);
  return good;
}

// ---- The importer ----

static const void *import_read(void *user, const char *path, size_t *size) {
  return spfx_import_read(user, path, size);
}
static spfx_id import_find(void *user, const char *path) {
  return spfx_import_find(user, path);
}
static void import_needs(void *user, spfx_id asset) {
  spfx_import_needs(user, asset);
}
static bool import_emit(void *user, const char *part, spfx_blob_type type, uint64_t layout,
                        spfx_bytes payload) {
  return spfx_import_emit(user, part, type, layout, payload.ptr, payload.len);
}

static float sidecar_scale(spfx_import *io) {
  const char *text = spfx_import_setting(io, "scale");
  if (!text) return 1;
  double scale = 0;
  toml_result_t parsed;
  toml_datum_t value;
  if (imp_value_parse(text, &parsed, &value)) {
    if (!imp_value_number(value, &scale)) scale = 0;
    toml_free(parsed);
  }
  if (scale >= 1e-6 && scale <= 1e6) return (float)scale;
  spfx_import_report(io, &(spfx_diag){.severity = SPFX_WARNING,
                                      .code = "import.model-scale",
                                      .message = "\"scale\" must be a number between 0.000001 and 1000000, "
                                                 "so the model keeps its size.",
                                      .path = spfx_import_path(io)});
  return 1;
}

static bool cook_model(spfx_import *io, void *user) {
  (void)user;
  size_t size = 0;
  const void *source = spfx_import_source(io, &size);
  imp_model_io out = {.user = io,
                      .read = import_read,
                      .find = import_find,
                      .needs = import_needs,
                      .emit = import_emit,
                      .diag = imp_import_sink(io)};
  float scale = sidecar_scale(io);
  return imp_model_cook((spfx_bytes){source, size}, spfx_import_path(io), spfx_import_asset(io), scale, &out);
}

const spfx_importer imp_model_importer = {
    .name = "model", .version = 1, .extensions = "glb,gltf", .cook = cook_model};
