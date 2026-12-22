#include "gfx/gfx_internal.h"

#include <stdio.h>

#define MAX_STRIDE 2048u // What every Vulkan and OpenGL driver allows.

static const char *const kind_names[GFX_KIND_COUNT] = {"buffer", "texture", "shader", "pipeline", "readback"};

// ---- Records ----

gfx_label_text gfx_label(gfx_kind kind, const char *name) {
  gfx_label_text label;
  if (!name || !name[0]) {
    snprintf(label.text, sizeof label.text, "A %s without a name", kind_names[kind]);
    return label;
  }
  size_t length = strlen(name);
  if (length > 64) {
    length = 64;
    while (length && ((unsigned char)name[length] & 0xC0) == 0x80) length--; // Not inside a character.
  }
  snprintf(label.text, sizeof label.text, "The %s \"%.*s\"", kind_names[kind], (int)length, name);
  return label;
}

void gfx_tables_init(gfx_device *gfx) {
  static const size_t sizes[GFX_KIND_COUNT] = {sizeof(gfx_buffer_record), sizeof(gfx_texture_record),
                                               sizeof(gfx_shader_record), sizeof(gfx_pipeline_record),
                                               sizeof(gfx_readback_record)};
  for (int i = 0; i < GFX_KIND_COUNT; i++) {
    bas_slots_init(&gfx->tables[i].slots, gfx->allocator);
    gfx->tables[i].item_size = sizes[i];
  }
}

static void name_free(gfx_device *gfx, gfx_record *record) {
  if (record->name) bas_free(gfx->allocator, record->name, strlen(record->name) + 1);
  record->name = NULL;
}

void *gfx_record_at(const gfx_device *gfx, gfx_kind kind, uint32_t index) {
  return gfx->tables[kind].items + gfx->tables[kind].item_size * index;
}

void *gfx_record_add(gfx_device *gfx, gfx_kind kind, void *object, const char *name, uint64_t *handle) {
  gfx_table *table = &gfx->tables[kind];
  uint32_t index;
  *handle = bas_slots_add(&table->slots, &index);
  if ((int)index >= table->capacity) {
    size_t old = (size_t)table->capacity;
    table->items =
        bas_array_grow(gfx->allocator, table->items, &table->capacity, (int)index + 1, table->item_size);
    memset(table->items + table->item_size * old, 0, table->item_size * ((size_t)table->capacity - old));
  }
  gfx_record *record = gfx_record_at(gfx, kind, index);
  name_free(gfx, record);
  memset(record, 0, table->item_size);
  record->object = object;
  if (name[0]) {
    size_t size = strlen(name) + 1;
    record->name = bas_alloc(gfx->allocator, size);
    memcpy(record->name, name, size);
  }
  return record;
}

// The record a dead handle had, if nothing has used its slot since.
static const gfx_record *last_record(const gfx_device *gfx, gfx_kind kind, uint64_t handle) {
  const bas_slots *slots = &gfx->tables[kind].slots;
  uint32_t index = (uint32_t)handle - 1, generation = (uint32_t)(handle >> 32);
  bool known = (uint32_t)handle && index < slots->used && slots->generations[index] == generation + 1;
  return known ? gfx_record_at(gfx, kind, index) : NULL;
}

void *gfx_record_find(gfx_device *gfx, gfx_kind kind, uint64_t handle) {
  uint32_t index;
  if (bas_slots_find(&gfx->tables[kind].slots, handle, &index)) return gfx_record_at(gfx, kind, index);
  if (!handle) {
    gfx_refuse(gfx, "gfx.no-handle", (uint64_t)kind, "Check that creating it succeeded.",
               "A %s is needed here, but none was given.", kind_names[kind]);
    return NULL;
  }
  const gfx_record *last = last_record(gfx, kind, handle);
  bool stream = last && kind == GFX_KIND_BUFFER && ((const gfx_buffer_record *)last)->stream;
  bool window = last && kind == GFX_KIND_TEXTURE && ((const gfx_texture_record *)last)->window;
  if (stream || window)
    gfx_refuse(gfx, "gfx.old-frame", (uint64_t)kind, "Ask for it again in every frame.",
               "%s was used after its frame ended.", stream ? "Streamed geometry" : "A window's image");
  else
    gfx_refuse(gfx, "gfx.dead-handle", bas_hash_u64(handle) + (uint64_t)kind,
               "Stop using a handle once it is destroyed.", "%s was used after it was destroyed.",
               gfx_label(kind, last ? last->name : NULL).text);
  return NULL;
}

void gfx_record_remove(gfx_device *gfx, gfx_kind kind, uint64_t handle) {
  uint32_t index;
  if (!bas_slots_find(&gfx->tables[kind].slots, handle, &index)) return;
  gfx_record *record = gfx_record_at(gfx, kind, index);
  record->object = NULL;
  bas_slots_remove(&gfx->tables[kind].slots, handle);
}

static void object_destroy(gfx_device *gfx, gfx_kind kind, void *object) {
  switch (kind) {
  case GFX_KIND_BUFFER: gfx->ops->buffer_destroy(gfx->ctx, object); break;
  case GFX_KIND_TEXTURE: gfx->ops->texture_destroy(gfx->ctx, object); break;
  case GFX_KIND_SHADER: gfx->ops->shader_destroy(gfx->ctx, object); break;
  case GFX_KIND_PIPELINE: gfx->ops->pipeline_destroy(gfx->ctx, object); break;
  case GFX_KIND_READBACK: gfx->ops->readback_release(gfx->ctx, object); break;
  case GFX_KIND_COUNT: break;
  }
}

void gfx_doomed_destroy(gfx_device *gfx) {
  for (int i = 0; i < gfx->doomed.count; i++)
    object_destroy(gfx, gfx->doomed.items[i].kind, gfx->doomed.items[i].object);
  gfx->doomed.count = 0;
}

void gfx_resource_destroy(gfx_device *gfx, gfx_kind kind, uint64_t handle) {
  if (!gfx_usable(gfx) || !handle) return;
  gfx_record *record = gfx_record_find(gfx, kind, handle);
  if (!record) return;
  bool stream = kind == GFX_KIND_BUFFER && ((gfx_buffer_record *)record)->stream;
  bool window = kind == GFX_KIND_TEXTURE && ((gfx_texture_record *)record)->window;
  if (stream || window) {
    gfx_refuse(gfx, "gfx.not-yours", (uint64_t)kind, "Leave it alone: it goes away when the frame ends.",
               "%s can't be destroyed.", stream ? "Streamed geometry" : "A window's image");
    return;
  }
  void *object = record->object;
  gfx_record_remove(gfx, kind, handle);
  if (gfx->pass == GFX_PASS_NONE) {
    object_destroy(gfx, kind, object);
    return;
  }
  gfx_unbind(gfx, object);
  BAS_PUSH(gfx->allocator, &gfx->doomed, (gfx_doomed){kind, object});
}

void gfx_tables_free(gfx_device *gfx) {
  // Pipelines before the shaders they were made from.
  static const gfx_kind order[GFX_KIND_COUNT] = {GFX_KIND_READBACK, GFX_KIND_PIPELINE, GFX_KIND_SHADER,
                                                 GFX_KIND_TEXTURE, GFX_KIND_BUFFER};
  for (int k = 0; k < GFX_KIND_COUNT; k++) {
    gfx_table *table = &gfx->tables[order[k]];
    for (uint32_t i = 0; i < table->slots.used; i++) {
      gfx_record *record = gfx_record_at(gfx, order[k], i);
      if (record->object) object_destroy(gfx, order[k], record->object);
      name_free(gfx, record);
    }
    bas_free(gfx->allocator, table->items, table->item_size * (size_t)table->capacity);
    bas_slots_free(&table->slots);
  }
}

// ---- Buffers ----

static const char *name_or_empty(const char *name) {
  return name ? name : "";
}

static bool write_allowed(gfx_device *gfx, gfx_kind kind, const gfx_record *record, uint64_t handle) {
  if (gfx->pass == GFX_PASS_NONE) return true;
  return gfx_refuse(gfx, "gfx.write-in-pass", handle + (uint64_t)kind, "Write before the pass begins.",
                    "%s can't be written inside a pass.", gfx_label(kind, record->name).text);
}

gfx_buffer gfx_buffer_create(gfx_device *gfx, const gfx_buffer_desc *desc) {
  const gfx_buffer none = {0};
  if (!gfx_usable(gfx)) return none;
  gfx_buffer_desc d = *desc;
  d.name = name_or_empty(desc->name);
  gfx_label_text label = gfx_label(GFX_KIND_BUFFER, d.name);
  uint64_t subject = gfx_subject(d.name);
  if (!d.bytes || d.bytes > UINT32_MAX - 3) {
    gfx_refuse(gfx, "gfx.buffer-size", subject, "Ask for at least one byte and less than 4 GB.",
               "%s can't have a size of %u bytes.", label.text, d.bytes);
    return none;
  }
  d.bytes = (d.bytes + 3) & ~3u;
  void *object = gfx->ops->buffer_create(gfx->ctx, &d);
  if (!object) {
    gfx_refuse(gfx, "gfx.buffer-failed", subject, "Close other programs that use the graphics card.",
               "%s (%u bytes) could not be made: %s.", label.text, d.bytes, gfx_reason());
    return none;
  }
  gfx_buffer buffer;
  gfx_buffer_record *record = gfx_record_add(gfx, GFX_KIND_BUFFER, object, d.name, &buffer.id);
  record->bytes = desc->bytes;
  record->index = d.index;
  return buffer;
}

void gfx_buffer_destroy(gfx_device *gfx, gfx_buffer buffer) {
  gfx_resource_destroy(gfx, GFX_KIND_BUFFER, buffer.id);
}

bool gfx_buffer_write(gfx_device *gfx, gfx_buffer buffer, uint32_t offset, const void *data, uint32_t bytes) {
  if (!gfx_usable(gfx)) return false;
  const gfx_buffer_record *record = gfx_record_find(gfx, GFX_KIND_BUFFER, buffer.id);
  if (!record) return false;
  if (record->stream)
    return gfx_refuse(gfx, "gfx.stream-write", 0, "Fill the memory gfx_stream returned.",
                      "Streamed geometry can't be written with gfx_buffer_write.");
  if (!write_allowed(gfx, GFX_KIND_BUFFER, &record->base, buffer.id)) return false;
  gfx_label_text label = gfx_label(GFX_KIND_BUFFER, record->base.name);
  if (offset > record->bytes || bytes > record->bytes - offset)
    return gfx_refuse(gfx, "gfx.write-range", buffer.id, "Make the buffer larger, or write less.",
                      "%s holds %u bytes, so %u bytes can't be written at %u.", label.text, record->bytes,
                      bytes, offset);
  if (offset % 4 || (bytes % 4 && offset + bytes != record->bytes))
    return gfx_refuse(gfx, "gfx.write-alignment", buffer.id, "Pad the data to a multiple of 4 bytes.",
                      "%s can only be written in steps of 4 bytes, not %u bytes at %u.", label.text, bytes,
                      offset);
  if (!bytes) return true;
  if (!gfx->ops->buffer_write(gfx->ctx, record->base.object, offset, data, bytes))
    return gfx_refuse(gfx, "gfx.write-failed", buffer.id, "Close other programs that use the graphics card.",
                      "%s could not be written: %s.", label.text, gfx_reason());
  gfx->counting.uploaded_bytes += bytes;
  return true;
}

// ---- Textures ----

static uint32_t pixel_bytes(gfx_format format) {
  switch (format) {
  case GFX_RGBA8:
  case GFX_RGBA8_SRGB:
  case GFX_BGRA8: return 4;
  case GFX_R8: return 1;
  case GFX_RGBA16F: return 8;
  case GFX_RGBA32F: return 16;
  case GFX_FORMAT_NONE:
  case GFX_DEPTH: break;
  }
  return 0;
}

static bool samples_valid(gfx_device *gfx, gfx_kind kind, const char *name, uint32_t samples,
                          gfx_format format) {
  if (samples <= 1) return true;
  gfx_label_text label = gfx_label(kind, name);
  if (samples != gfx->caps.samples)
    return gfx_refuse(gfx, "gfx.samples", gfx_subject(name), "Use the number in caps.samples.",
                      "%s can't have %u samples per pixel: this graphics card draws with %u.", label.text,
                      samples, gfx->caps.samples);
  if (format == GFX_RGBA8 || format == GFX_RGBA16F || format == GFX_DEPTH) return true;
  return gfx_refuse(gfx, "gfx.samples", gfx_subject(name), "Use RGBA8, RGBA16F or DEPTH.",
                    "%s has a format that can't have several samples per pixel.", label.text);
}

static bool texture_desc_valid(gfx_device *gfx, const gfx_texture_desc *d) {
  gfx_label_text label = gfx_label(GFX_KIND_TEXTURE, d->name);
  uint64_t subject = gfx_subject(d->name);
  uint32_t size = gfx->caps.max_texture_size, layers = gfx->caps.max_texture_layers;
  if (!d->width || !d->height || d->width > size || d->height > size)
    return gfx_refuse(gfx, "gfx.texture-size", subject, "Use a smaller picture, or split it.",
                      "%s can't be %u x %u pixels: this graphics card allows 1 to %u.", label.text, d->width,
                      d->height, size);
  if (d->layers > layers)
    return gfx_refuse(gfx, "gfx.texture-layers", subject, "Spread the layers over several textures.",
                      "%s can't have %u layers: this graphics card allows %u.", label.text, d->layers,
                      layers);
  switch (d->format) {
  case GFX_RGBA8:
  case GFX_RGBA8_SRGB:
  case GFX_R8:
  case GFX_RGBA16F:
  case GFX_RGBA32F:
  case GFX_DEPTH: break;
  case GFX_FORMAT_NONE:
  case GFX_BGRA8:
  default:
    return gfx_refuse(gfx, "gfx.texture-format", subject, "Pick a format such as GFX_RGBA8.",
                      "%s has a format that textures can't be made with.", label.text);
  }
  if (d->format == GFX_DEPTH && !d->target)
    return gfx_refuse(gfx, "gfx.texture-target", subject, "Set target.",
                      "%s holds depth, so it has to be a target.", label.text);
  if (d->samples > 1 && !d->target)
    return gfx_refuse(gfx, "gfx.texture-target", subject, "Set target.",
                      "%s has several samples per pixel, so it has to be a target.", label.text);
  if (!d->target) return true;
  if (d->layers || d->format == GFX_RGBA32F)
    return gfx_refuse(gfx, "gfx.texture-target", subject, "Use a texture without layers, for example RGBA8.",
                      "%s can't be rendered into, because it %s.", label.text,
                      d->layers ? "has layers" : "is a data texture");
  if (d->format == GFX_RGBA16F && !gfx->caps.hdr_target)
    return gfx_refuse(gfx, "gfx.texture-target", subject, "Use GFX_RGBA8_SRGB when caps.hdr_target is false.",
                      "%s can't be rendered into: this graphics card can't draw into RGBA16F.", label.text);
  return samples_valid(gfx, GFX_KIND_TEXTURE, d->name, d->samples, d->format);
}

gfx_texture gfx_texture_create(gfx_device *gfx, const gfx_texture_desc *desc) {
  const gfx_texture none = {0};
  if (!gfx_usable(gfx)) return none;
  gfx_texture_desc d = *desc;
  d.name = name_or_empty(desc->name);
  if (!texture_desc_valid(gfx, &d)) return none;
  void *object = gfx->ops->texture_create(gfx->ctx, &d);
  if (!object) {
    gfx_refuse(gfx, "gfx.texture-failed", gfx_subject(d.name),
               "Use smaller pictures, or close other programs that use the graphics card.",
               "%s (%u x %u) could not be made: %s.", gfx_label(GFX_KIND_TEXTURE, d.name).text, d.width,
               d.height, gfx_reason());
    return none;
  }
  gfx_texture texture;
  gfx_texture_record *record = gfx_record_add(gfx, GFX_KIND_TEXTURE, object, d.name, &texture.id);
  record->desc = d;
  record->desc.name = record->base.name;
  return texture;
}

void gfx_texture_destroy(gfx_device *gfx, gfx_texture texture) {
  gfx_resource_destroy(gfx, GFX_KIND_TEXTURE, texture.id);
}

bool gfx_texture_write(gfx_device *gfx, gfx_texture texture, const gfx_region *region, const void *pixels,
                       size_t bytes) {
  if (!gfx_usable(gfx)) return false;
  const gfx_texture_record *record = gfx_record_find(gfx, GFX_KIND_TEXTURE, texture.id);
  if (!record || !write_allowed(gfx, GFX_KIND_TEXTURE, &record->base, texture.id)) return false;
  gfx_label_text label = gfx_label(GFX_KIND_TEXTURE, record->base.name);
  const gfx_texture_desc *d = &record->desc;
  if (record->window || d->format == GFX_DEPTH || d->samples > 1)
    return gfx_refuse(gfx, "gfx.write-target", texture.id, "Draw into it instead.",
                      "%s can't be written, only drawn into.",
                      record->window ? "A window's image" : label.text);
  gfx_region r = region ? *region : (gfx_region){0};
  if (r.x < d->width && !r.width) r.width = d->width - r.x;
  if (r.y < d->height && !r.height) r.height = d->height - r.y;
  if (r.x >= d->width || r.y >= d->height || r.width > d->width - r.x || r.height > d->height - r.y ||
      r.layer >= BAS_MAX(d->layers, 1u))
    return gfx_refuse(
        gfx, "gfx.write-range", texture.id, "Keep the region inside the texture.",
        "%s is %u x %u with %u layers, so %u x %u pixels can't be written at %u, %u in layer %u.", label.text,
        d->width, d->height, BAS_MAX(d->layers, 1u), r.width, r.height, r.x, r.y, r.layer);
  uint64_t expected = (uint64_t)r.width * r.height * pixel_bytes(d->format);
  if (bytes != expected)
    return gfx_refuse(gfx, "gfx.write-size", texture.id, "Pass tightly packed rows.",
                      "%s needs %llu bytes for %u x %u pixels, but %llu were given.", label.text,
                      (unsigned long long)expected, r.width, r.height, (unsigned long long)bytes);
  if (!gfx->ops->texture_write(gfx->ctx, record->base.object, &r, pixels))
    return gfx_refuse(gfx, "gfx.write-failed", texture.id, "Close other programs that use the graphics card.",
                      "%s could not be written: %s.", label.text, gfx_reason());
  gfx->counting.uploaded_bytes += bytes;
  return true;
}

bool gfx_texture_info(gfx_device *gfx, gfx_texture texture, gfx_texture_desc *out) {
  *out = (gfx_texture_desc){0};
  if (!gfx_usable(gfx)) return false;
  const gfx_texture_record *record = gfx_record_find(gfx, GFX_KIND_TEXTURE, texture.id);
  if (!record) return false;
  *out = record->desc;
  return true;
}

// ---- Shaders ----

static bool stage_valid(gfx_device *gfx, const gfx_stage_code *stage, const char *stage_name,
                        const char *name) {
  gfx_label_text label = gfx_label(GFX_KIND_SHADER, name);
  uint64_t subject = gfx_subject(name);
  if (!stage->code || !stage->bytes)
    return gfx_refuse(gfx, "gfx.shader-code", subject, "Cook the shader for this device's language.",
                      "%s has no %s code.", label.text, stage_name);
  if (stage->uniform_count > SPFX_SHADER_UNIFORM_SLOTS || stage->texture_count > SPFX_SHADER_MAX_TEXTURES)
    return gfx_refuse(gfx, "gfx.shader-slots", subject, "Use fewer constant buffers or textures.",
                      "%s uses %u constant buffers and %u textures in its %s stage. At most %u and %u fit.",
                      label.text, stage->uniform_count, stage->texture_count, stage_name,
                      SPFX_SHADER_UNIFORM_SLOTS, SPFX_SHADER_MAX_TEXTURES);
  for (int i = 0; i < stage->texture_count; i++)
    if (stage->texture_kinds[i] > SPFX_SHADER_TEXTURE_2D_ARRAY)
      return gfx_refuse(gfx, "gfx.shader-texture", subject, "Declare it as Sampler2D or Sampler2DArray.",
                        "%s declares a texture in slot %d that can't be bound.", label.text, i);
  return true;
}

gfx_shader gfx_shader_create(gfx_device *gfx, const gfx_shader_desc *desc) {
  const gfx_shader none = {0};
  if (!gfx_usable(gfx)) return none;
  gfx_shader_desc d = *desc;
  d.name = name_or_empty(desc->name);
  if (!stage_valid(gfx, &d.vertex, "vertex", d.name)) return none;
  if (d.fragment.code && !stage_valid(gfx, &d.fragment, "fragment", d.name)) return none;
  void *object = gfx->ops->shader_create(gfx->ctx, &d);
  if (!object) {
    gfx_refuse(gfx, "gfx.shader-failed", gfx_subject(d.name), "Update the graphics driver.",
               "%s was not accepted by the graphics driver: %s.", gfx_label(GFX_KIND_SHADER, d.name).text,
               gfx_reason());
    return none;
  }
  gfx_shader shader;
  gfx_shader_record *record = gfx_record_add(gfx, GFX_KIND_SHADER, object, d.name, &shader.id);
  record->has_fragment = d.fragment.code != NULL;
  record->textures.count[GFX_VERTEX] = d.vertex.texture_count;
  memcpy(record->textures.kinds[GFX_VERTEX], d.vertex.texture_kinds, SPFX_SHADER_MAX_TEXTURES);
  if (record->has_fragment) {
    record->textures.count[GFX_FRAGMENT] = d.fragment.texture_count;
    memcpy(record->textures.kinds[GFX_FRAGMENT], d.fragment.texture_kinds, SPFX_SHADER_MAX_TEXTURES);
  }
  return shader;
}

void gfx_shader_destroy(gfx_device *gfx, gfx_shader shader) {
  gfx_resource_destroy(gfx, GFX_KIND_SHADER, shader.id);
}

// ---- Pipelines ----

static uint32_t attribute_bytes(uint8_t format) {
  switch ((gfx_vertex_format)format) {
  case GFX_FLOAT2: return 8;
  case GFX_FLOAT3: return 12;
  case GFX_FLOAT4: return 16;
  case GFX_UBYTE4_NORM:
  case GFX_BYTE4_NORM:
  case GFX_USHORT2:
  case GFX_UINT: return 4;
  case GFX_USHORT4: return 8;
  case GFX_VERTEX_NONE: break;
  }
  return 0;
}

static bool layout_valid(gfx_device *gfx, const gfx_pipeline_desc *d, bool reads[2]) {
  gfx_label_text label = gfx_label(GFX_KIND_PIPELINE, d->name);
  uint64_t subject = gfx_subject(d->name);
  for (int i = 0; i < 2; i++)
    if (d->stride[i] % 4 || d->stride[i] > MAX_STRIDE)
      return gfx_refuse(gfx, "gfx.pipeline-stride", subject, "Pad the struct to a multiple of 4 bytes.",
                        "%s has a stride of %u bytes. It must be a multiple of 4 and at most %u.", label.text,
                        d->stride[i], MAX_STRIDE);
  for (int i = 0; i < (int)GFX_ATTRIBUTES; i++) {
    const gfx_attribute *a = &d->attributes[i];
    if (a->format == GFX_VERTEX_NONE) continue;
    uint32_t bytes = attribute_bytes(a->format);
    if (!bytes || a->buffer > 1)
      return gfx_refuse(gfx, "gfx.pipeline-attribute", subject, "Use a gfx_vertex_format and buffer 0 or 1.",
                        "%s has an unknown format or buffer for vertex attribute %d.", label.text, i);
    if (a->offset % 4 || a->offset + bytes > d->stride[a->buffer])
      return gfx_refuse(gfx, "gfx.pipeline-attribute", subject,
                        "Take offset and stride from the same struct.",
                        "%s reads vertex attribute %d at %u, outside its stride of %u bytes or not at a "
                        "multiple of 4.",
                        label.text, i, a->offset, d->stride[a->buffer]);
    reads[a->buffer] = true;
  }
  return true;
}

static bool target_formats_valid(gfx_device *gfx, const gfx_pipeline_desc *d, bool has_fragment) {
  gfx_label_text label = gfx_label(GFX_KIND_PIPELINE, d->name);
  uint64_t subject = gfx_subject(d->name);
  bool color_ok = d->color_format == GFX_RGBA8 || d->color_format == GFX_RGBA8_SRGB ||
                  d->color_format == GFX_BGRA8 || d->color_format == GFX_R8 ||
                  (d->color_format == GFX_RGBA16F && gfx->caps.hdr_target);
  bool depth_ok = d->depth_format == GFX_DEPTH;
  if ((d->color_format && !color_ok) || (d->depth_format && !depth_ok) ||
      (!d->color_format && !d->depth_format))
    return gfx_refuse(gfx, "gfx.pipeline-format", subject,
                      "Give it the formats of the textures it draws into.",
                      "%s has target formats that can't be drawn into.", label.text);
  if (d->color_format && !has_fragment)
    return gfx_refuse(gfx, "gfx.pipeline-stage", subject, "Leave color_format empty for a depth only pass.",
                      "%s draws colour, but its shader has no fragment stage.", label.text);
  if (d->depth != GFX_DEPTH_OFF && !d->depth_format)
    return gfx_refuse(gfx, "gfx.pipeline-depth", subject, "Set depth_format, or turn the depth test off.",
                      "%s tests depth, but has no depth target.", label.text);
  if (d->alpha_to_coverage && (d->samples <= 1 || !d->color_format || d->blend))
    return gfx_refuse(gfx, "gfx.pipeline-coverage", subject,
                      "Give it samples and a colour target, and don't blend.",
                      "%s can't turn alpha into coverage.", label.text);
  return samples_valid(gfx, GFX_KIND_PIPELINE, d->name, d->samples,
                       d->color_format ? d->color_format : d->depth_format);
}

gfx_pipeline gfx_pipeline_create(gfx_device *gfx, const gfx_pipeline_desc *desc) {
  const gfx_pipeline none = {0};
  if (!gfx_usable(gfx)) return none;
  const gfx_shader_record *shader = gfx_record_find(gfx, GFX_KIND_SHADER, desc->shader.id);
  if (!shader) return none;
  gfx_pipeline_desc d = *desc;
  d.name = name_or_empty(desc->name);
  bool reads[2] = {false, false};
  if (!layout_valid(gfx, &d, reads) || !target_formats_valid(gfx, &d, shader->has_fragment)) return none;
  void *object = gfx->ops->pipeline_create(gfx->ctx, &d, shader->base.object);
  if (!object) {
    gfx_refuse(gfx, "gfx.pipeline-failed", gfx_subject(d.name), "Update the graphics driver.",
               "%s could not be made: %s.", gfx_label(GFX_KIND_PIPELINE, d.name).text, gfx_reason());
    return none;
  }
  gfx_pipeline pipeline;
  gfx_pipeline_record *record = gfx_record_add(gfx, GFX_KIND_PIPELINE, object, d.name, &pipeline.id);
  record->desc = d;
  record->desc.name = name_or_empty(record->base.name);
  record->textures = shader->textures;
  record->reads[0] = reads[0];
  record->reads[1] = reads[1];
  gfx->counting.pipelines_created++;
  return pipeline;
}

void gfx_pipeline_destroy(gfx_device *gfx, gfx_pipeline pipeline) {
  gfx_resource_destroy(gfx, GFX_KIND_PIPELINE, pipeline.id);
}
