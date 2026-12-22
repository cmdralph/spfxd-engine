// glTF and GLB files become mesh, material and texture payloads. cgltf reads the container, but it trusts
// more of the file's numbers than it may, so everything it will read through is checked here first.
#include "import/model.h"
#include "import/image.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

// Far above any real model, and low enough that no sum or product of them wraps.
#define MOST_OFFSET  (1u << 30)
#define MOST_COUNT   (1u << 26)
#define MOST_STRIDE  (1u << 16)
#define MOST_BUFFERS 1024u
#define MOST_READ    (1u << 26) // Index values in the file, all primitives together.
#define MOST_DEPTH   256
#define MOST_NAME    40 // Of a part, leaving room for its folder and a number to tell twins apart.
#define PATH_SIZE    1024

static void report(const imp_model *m, spfx_severity severity, const char *code, const char *hint,
                   const char *format, va_list args) SPFX_PRINTF(5, 0);
static void report(const imp_model *m, spfx_severity severity, const char *code, const char *hint,
                   const char *format, va_list args) {
  char problem[512];
  vsnprintf(problem, sizeof(problem), format, args);
  spfx_diag diag = {.severity = severity, .code = code, .hint = hint, .path = m->path, .asset = m->asset};
  if (m->subject[0])
    bas_report(m->io->diag, diag, "In %s, the %s %s.", m->path, m->subject, problem);
  else
    bas_report(m->io->diag, diag, "%s %s.", m->path, problem);
}

bool imp_model_fail(const imp_model *m, const char *code, const char *hint, const char *format, ...) {
  va_list args;
  va_start(args, format);
  report(m, SPFX_ERROR, code, hint, format, args);
  va_end(args);
  return false;
}

void imp_model_warn(const imp_model *m, const char *code, const char *hint, const char *format, ...) {
  va_list args;
  va_start(args, format);
  report(m, SPFX_WARNING, code, hint, format, args);
  va_end(args);
}

bool imp_model_damaged(const imp_model *m, const char *what) {
  return imp_model_fail(m, "import.model-damaged", "Export it again.", "is damaged: %s", what);
}

bool imp_model_too_large(const imp_model *m, const char *what) {
  return imp_model_fail(m, "import.model-too-large", "Split it into smaller models or simplify it.",
                        "has too %s", what);
}

bool imp_model_reserve(imp_model *m, uint64_t bytes) {
  if (bytes > IMP_MODEL_MAX_MEMORY - m->memory) {
    m->subject[0] = 0;
    return imp_model_too_large(m, "many or too large pictures and shapes");
  }
  m->memory += bytes;
  return true;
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

static bool outside(const imp_model *m, const char *uri) {
  return imp_model_fail(m, "import.model-outside", "Keep its files in the project, next to it.",
                        "names a file outside the project: \"%.200s\"", uri);
}

static cgltf_result read_file(const struct cgltf_memory_options *memory,
                              const struct cgltf_file_options *file, const char *path, cgltf_size *size,
                              void **data) {
  (void)memory;
  const imp_model *m = file->user_data;
  char clean[PATH_SIZE];
  if (!inside_project(path, clean)) {
    outside(m, path);
    return cgltf_result_io_error;
  }
  size_t length = 0;
  const void *bytes = m->io->read(m->io->user, clean, &length);
  if (!bytes) {
    imp_model_fail(m, "import.model-missing-file", "Copy it next to the model.",
                   "needs \"%s\", which is not there", clean);
    return cgltf_result_file_not_found;
  }
  if (length < *size) {
    imp_model_fail(m, "import.model-damaged", "Export it again.", "needs more bytes than \"%s\" holds",
                   clean);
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

static bool check_lists(const imp_model *m) {
  const cgltf_data *d = m->data;
  static const char *const KNOWN[] = {"KHR_mesh_quantization", "KHR_materials_unlit",
                                      "KHR_materials_emissive_strength"};
  for (size_t i = 0; i < d->extensions_required_count; i++) {
    bool known = false;
    for (int k = 0; k < BAS_COUNT(KNOWN); k++) known |= !strcmp(d->extensions_required[i], KNOWN[k]);
    if (!known)
      return imp_model_fail(m, "import.model-unsupported", "Export it without that option.",
                            "needs %.100s, which this engine cannot read", d->extensions_required[i]);
  }
  if (d->buffers_count > MOST_BUFFERS) return imp_model_too_large(m, "many buffers");
  if (d->nodes_count > IMP_MODEL_MAX_NODES) return imp_model_too_large(m, "many objects");
  if (d->meshes_count > IMP_MODEL_MAX_MESHES) return imp_model_too_large(m, "many meshes");
  if (d->materials_count > IMP_MODEL_MAX_MATERIALS) return imp_model_too_large(m, "many materials");
  if (d->images_count > IMP_MODEL_MAX_IMAGES) return imp_model_too_large(m, "many pictures");
  for (size_t i = 0; i < d->buffers_count; i++) {
    const char *uri = d->buffers[i].uri;
    if (d->buffers[i].size > MOST_OFFSET) return imp_model_too_large(m, "much data");
    if (uri && strncmp(uri, "data:", 5) && (uri[0] == '/' || strstr(uri, "://"))) return outside(m, uri);
  }
  return true;
}

static bool check_views(const imp_model *m) {
  const cgltf_data *d = m->data;
  for (size_t i = 0; i < d->buffers_count; i++)
    if (!d->buffers[i].data || (uintptr_t)d->buffers[i].data % 4)
      return imp_model_damaged(m, "part of its data is missing or misaligned");
  for (size_t i = 0; i < d->buffer_views_count; i++) {
    const cgltf_buffer_view *v = &d->buffer_views[i];
    if (v->has_meshopt_compression) return imp_model_damaged(m, "it holds compressed data");
    if (!v->buffer || v->offset > MOST_OFFSET || v->size > MOST_OFFSET || v->stride > MOST_STRIDE ||
        v->offset + v->size > v->buffer->size)
      return imp_model_damaged(m, "a block of data lies outside its buffer");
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

static bool check_accessors(const imp_model *m) {
  for (size_t i = 0; i < m->data->accessors_count; i++) {
    const cgltf_accessor *a = &m->data->accessors[i];
    size_t component = cgltf_component_size(a->component_type);
    size_t element = cgltf_calc_size(a->type, a->component_type);
    if (!a->count || a->count > MOST_COUNT || a->offset > MOST_OFFSET || a->stride > MOST_STRIDE ||
        !component || !element)
      return imp_model_damaged(m, "a list of values has an impossible size");
    if (a->buffer_view && !fits(a->buffer_view, a->offset, a->stride, a->count, element, component))
      return imp_model_damaged(m, "a list of values lies outside its data");
    if (!a->is_sparse) continue;
    const cgltf_accessor_sparse *s = &a->sparse;
    size_t index = cgltf_component_size(s->indices_component_type);
    if (!s->count || s->count > a->count ||
        !fits(s->indices_buffer_view, s->indices_byte_offset, index, s->count, index, index) ||
        !fits(s->values_buffer_view, s->values_byte_offset, element, s->count, element, component))
      return imp_model_damaged(m, "a list of changed values lies outside its data");
  }
  return true;
}

// Bounds the work of cgltf_validate and of baking, both of which a small file could otherwise make endless.
static bool check_work(const imp_model *m) {
  size_t primitives = 0;
  uint64_t indices = 0;
  for (size_t i = 0; i < m->data->meshes_count; i++) {
    const cgltf_mesh *mesh = &m->data->meshes[i];
    primitives += mesh->primitives_count;
    if (primitives > IMP_MODEL_MAX_PRIMITIVES) return imp_model_too_large(m, "many pieces");
    for (size_t p = 0; p < mesh->primitives_count; p++) {
      const cgltf_accessor *a = mesh->primitives[p].indices;
      if (a) indices += a->count;
      if (indices > MOST_READ) return imp_model_too_large(m, "many triangles");
    }
  }
  for (size_t i = 0; i < m->data->nodes_count; i++) {
    int depth = 0;
    for (const cgltf_node *n = m->data->nodes[i].parent; n; n = n->parent)
      if (++depth > MOST_DEPTH)
        return imp_model_damaged(m, "its objects are nested too deeply or in a circle");
  }
  return true;
}

static bool open_file(imp_model *m, spfx_bytes file) {
  if (file.len > IMP_MODEL_MAX_FILE) return imp_model_too_large(m, "much data");
  m->options.file = (struct cgltf_file_options){read_file, release_file, m};
  cgltf_result result = cgltf_parse(&m->options, file.ptr, file.len, &m->data);
  if (result != cgltf_result_success)
    return imp_model_fail(m, "import.model-damaged", "Export it again as glTF 2.0 (.glb).",
                          "is not a glTF 2.0 file, or it is damaged");
  if (!check_lists(m)) return false;
  if (cgltf_load_buffers(&m->options, m->data, m->path) != cgltf_result_success)
    return imp_model_damaged(m, "its data cannot be read");
  if (!check_views(m) || !check_accessors(m) || !check_work(m)) return false;
  if (cgltf_validate(m->data) != cgltf_result_success)
    return imp_model_damaged(m, "its contents do not agree");
  return true;
}

// ---- Names ----

// "mesh/Body" from the file's own name for a thing, so it stays the same when other things change. Repeated
// names get ".2", ".3" in the order of the file. Also remembers the thing for messages.
void imp_model_part_name(imp_model *m, const char *folder, const char *kind, const char *raw, size_t index,
                         char out[IMP_MODEL_PART_SIZE]) {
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
  snprintf(out, IMP_MODEL_PART_SIZE, "%s/%s", folder, name);
  uint64_t base = bas_hash_str(bas_str(out)) | 1, next = 2;
  bas_map_get(&m->twins, base, &next);
  while (bas_map_get(&m->names, bas_hash_str(bas_str(out)) | 1, NULL))
    snprintf(out, IMP_MODEL_PART_SIZE, "%s/%s.%u", folder, name, (unsigned)next++);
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
static void picture_flags(imp_model *m, uint32_t *flags) {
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
static bool linked_picture(imp_model *m, const char *uri, spfx_id *out) {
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
    return imp_model_fail(m, "import.model-missing-file", "Copy the picture into the project.",
                          "needs the picture \"%s\", which is not in the project", clean);
  return true;
}

// Finds the bytes of a picture that is stored in the model, or the asset of one that isn't.
static bool find_picture(imp_model *m, size_t index, spfx_bytes *out) {
  const cgltf_image *image = &m->data->images[index];
  snprintf(m->subject, sizeof(m->subject), "picture %zu", index);
  *out = (spfx_bytes){0};
  if (image->buffer_view) {
    const cgltf_buffer_view *v = image->buffer_view;
    *out = (spfx_bytes){(const uint8_t *)v->buffer->data + v->offset, v->size};
    return true;
  }
  if (!image->uri) return imp_model_damaged(m, "it has no data");
  if (strncmp(image->uri, "data:", 5)) return linked_picture(m, image->uri, &m->image_ids[index]);
  const char *comma = strchr(image->uri, ',');
  if (!comma || comma - image->uri < 7 || strncmp(comma - 7, ";base64", 7))
    return imp_model_damaged(m, "it is not stored as base64");
  size_t length = strlen(comma + 1);
  while (length && comma[length] == '=') length--;
  size_t size = length / 4 * 3 + (length % 4 ? length % 4 - 1 : 0);
  void *bytes = NULL;
  if (!size || cgltf_load_buffer_base64(&m->options, size, comma + 1, &bytes) != cgltf_result_success)
    return imp_model_damaged(m, "its data cannot be read");
  void *copy = bas_arena_alloc(&m->arena, size);
  memcpy(copy, bytes, size);
  free(bytes); // cgltf allocates from the C heap.
  *out = (spfx_bytes){copy, size};
  return true;
}

typedef struct picture {
  spfx_bytes bytes; // None: it is an asset of its own.
  uint32_t flags;
  size_t same; // The first picture with the same bytes and flags, which may be itself.
} picture;

// Finds every picture and adds what they need to the model's memory, which their first bytes tell.
static bool plan_pictures(imp_model *m, picture *pictures) {
  size_t count = m->data->images_count;
  uint32_t *flags = BAS_ARENA_ARRAY(&m->arena, uint32_t, count + 1);
  picture_flags(m, flags);
  for (size_t i = 0; i < count; i++) {
    picture *p = &pictures[i];
    *p = (picture){.flags = flags[i], .same = i};
    if (!find_picture(m, i, &p->bytes)) return false;
    if (!p->bytes.ptr) continue;
    for (size_t k = 0; k < i && p->same == i; k++)
      if (pictures[k].bytes.ptr == p->bytes.ptr && pictures[k].bytes.len == p->bytes.len &&
          pictures[k].flags == p->flags)
        p->same = k;
    if (p->same != i) continue;
    imp_image_info info;
    if (!imp_image_info_read(p->bytes, m->path, m->io->diag, &info)) return false;
    if (!imp_model_reserve(m, (uint64_t)info.width * info.height * 4)) return false;
  }
  return true;
}

static bool cook_picture(imp_model *m, size_t index, const picture *p) {
  char part[IMP_MODEL_PART_SIZE];
  // Also for one that is left out, so that the others keep their names.
  imp_model_part_name(m, "image", "image", m->data->images[index].name, index, part);
  if (p->same != index) {
    m->image_ids[index] = m->image_ids[p->same];
    return true;
  }
  spfx_bytes payload;
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  if (!imp_texture_cook(p->bytes, m->path, p->flags, heap, m->io->diag, &payload)) return false;
  bool sent = m->io->emit(m->io->user, part, SPFX_BLOB_TEXTURE, SPFX_TEXTURE_LAYOUT, payload);
  bas_free(heap, (void *)(uintptr_t)payload.ptr, payload.len);
  m->image_ids[index] = imp_part_id(m->asset, part);
  return sent;
}

static bool cook_pictures(imp_model *m) {
  size_t count = m->data->images_count;
  m->image_ids = BAS_ARENA_ARRAY(&m->arena, spfx_id, count + 1);
  picture *pictures = BAS_ARENA_ARRAY(&m->arena, picture, count + 1);
  if (!plan_pictures(m, pictures)) return false;
  for (size_t i = 0; i < count; i++)
    if (pictures[i].bytes.ptr && !cook_picture(m, i, &pictures[i])) return false;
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

static spfx_material_payload material_of(const imp_model *m, const cgltf_material *in, bool *limited) {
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

static bool cook_materials(imp_model *m) {
  size_t count = m->data->materials_count;
  m->material_ids = BAS_ARENA_ARRAY(&m->arena, spfx_id, count + 1); // The last one stays zero: none.
  for (size_t i = 0; i < count; i++) {
    char part[IMP_MODEL_PART_SIZE];
    imp_model_part_name(m, "material", "material", m->data->materials[i].name, i, part);
    bool limited = false;
    spfx_material_payload payload = material_of(m, &m->data->materials[i], &limited);
    if (limited)
      imp_model_warn(m, "import.model-material-range", "Correct the material and export again.",
                     "has values outside what is possible, which were brought into range");
    if (payload.image.value) m->io->needs(m->io->user, payload.image);
    if (!m->io->emit(m->io->user, part, SPFX_BLOB_MATERIAL, SPFX_MATERIAL_LAYOUT,
                     (spfx_bytes){&payload, sizeof(payload)}))
      return false;
    m->material_ids[i] = imp_part_id(m->asset, part);
  }
  return true;
}

// ---- The whole file ----

bool imp_model_cook(spfx_bytes file, const char *path, spfx_id asset, float scale, const imp_model_io *io) {
  imp_model m = {.io = io, .path = path, .asset = asset, .scale = scale};
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  bas_arena_init(&m.arena, heap, 0);
  bas_map_init(&m.names, heap);
  bas_map_init(&m.twins, heap);
  bool good = open_file(&m, file) && imp_model_plan_meshes(&m) && cook_pictures(&m) && cook_materials(&m) &&
              imp_model_cook_meshes(&m);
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
    .name = "model", .version = 2, .extensions = "glb,gltf", .cook = cook_model};
