#include "gfx/gfx_internal.h"

static bool same_texture(gfx_texture a, gfx_texture b) {
  return a.id && a.id == b.id;
}

// ---- Passes ----

// A target of a pass, or NULL after a diagnostic.
static const gfx_texture_record *find_target(gfx_device *gfx, gfx_texture texture, bool depth) {
  const gfx_texture_record *t = gfx_record_find(gfx, GFX_KIND_TEXTURE, texture.id);
  if (!t || (t->desc.target && (t->desc.format == GFX_DEPTH) == depth)) return t;
  gfx_refuse(gfx, "gfx.pass-target", texture.id, "Create it as a target with the right format.",
             "%s can't be the %s target of a pass.", gfx_label(GFX_KIND_TEXTURE, t->base.name).text,
             depth ? "depth" : "colour");
  return NULL;
}

static uint32_t samples_of(const gfx_texture_record *t) {
  return BAS_MAX(t->desc.samples, 1u);
}

// Checks the rules for several samples per pixel. `size` is the colour target, or else the depth.
static bool samples_agree(gfx_device *gfx, const gfx_pass_desc *desc, const char *name,
                          const gfx_texture_record *color, const gfx_texture_record *depth,
                          const gfx_texture_record *resolve) {
  uint64_t subject = gfx_subject(name);
  if (color && depth && samples_of(color) != samples_of(depth))
    return gfx_refuse(gfx, "gfx.pass-samples", subject, "Make both with the same number of samples.",
                      "The pass \"%s\" has %u samples per pixel for colour, but %u for depth.", name,
                      samples_of(color), samples_of(depth));
  bool several = color && samples_of(color) > 1;
  if (several != (resolve != NULL))
    return gfx_refuse(
        gfx, "gfx.pass-resolve", subject, "Set resolve exactly when the colour target has several samples.",
        several ? "The pass \"%s\" has several samples per pixel, but nothing to resolve them into."
                : "The pass \"%s\" has no samples to resolve.",
        name);
  if (!several) return true;
  const gfx_texture_desc *from = &color->desc, *to = &resolve->desc;
  if (samples_of(resolve) > 1 || to->format != from->format || to->width != from->width ||
      to->height != from->height)
    return gfx_refuse(gfx, "gfx.pass-resolve", subject,
                      "Resolve into a target with one sample, and the same size and format.",
                      "%s can't receive the samples of the pass \"%s\".",
                      gfx_label(GFX_KIND_TEXTURE, resolve->base.name).text, name);
  if (desc->color_load == GFX_LOAD_KEEP)
    return gfx_refuse(gfx, "gfx.pass-resolve", subject, "Clear it, or draw everything in one pass.",
                      "The pass \"%s\" can't keep samples that were already resolved.", name);
  return true;
}

static bool pass_open(gfx_device *gfx, const gfx_pass_desc *desc, const char *name) {
  uint64_t subject = gfx_subject(name);
  if (!desc->color.id && !desc->depth.id)
    return gfx_refuse(gfx, "gfx.pass-empty", subject, "Give it a colour or a depth texture.",
                      "The pass \"%s\" has nothing to draw into.", name);
  const gfx_texture_record *color = NULL, *depth = NULL, *resolve = NULL;
  if (desc->color.id && !(color = find_target(gfx, desc->color, false))) return false;
  if (desc->depth.id && !(depth = find_target(gfx, desc->depth, true))) return false;
  if (desc->resolve.id && !(resolve = find_target(gfx, desc->resolve, false))) return false;
  const gfx_texture_desc *size = color ? &color->desc : &depth->desc;
  if (depth && (depth->desc.width != size->width || depth->desc.height != size->height))
    return gfx_refuse(gfx, "gfx.pass-size", subject, "Make both the same size.",
                      "The pass \"%s\" draws into %u x %u pixels with a depth texture of %u x %u.", name,
                      size->width, size->height, depth->desc.width, depth->desc.height);
  if (!samples_agree(gfx, desc, name, color, depth, resolve)) return false;
  gfx->color = desc->color;
  gfx->depth = desc->depth;
  gfx->resolve = desc->resolve;
  gfx->samples = samples_of(color ? color : depth);
  gfx->color_format = color ? color->desc.format : GFX_FORMAT_NONE;
  gfx->depth_format = depth ? depth->desc.format : GFX_FORMAT_NONE;
  gfx->width = size->width;
  gfx->height = size->height;
  gfx_streams_flush(gfx);
  gfx_pass_desc d = *desc;
  d.name = name;
  gfx->ops->pass_begin(gfx->ctx, &d, color ? color->base.object : NULL, depth ? depth->base.object : NULL,
                       resolve ? resolve->base.object : NULL);
  return true;
}

void gfx_pass_begin(gfx_device *gfx, const gfx_pass_desc *desc) {
  if (!gfx_usable(gfx)) return;
  const char *name = desc->name ? desc->name : "";
  if (!gfx->in_frame) {
    gfx_refuse(gfx, "gfx.no-frame", gfx_subject(name), "Call gfx_frame_begin first.",
               "The pass \"%s\" began outside a frame.", name);
    return;
  }
  if (gfx->pass != GFX_PASS_NONE) {
    gfx_refuse(gfx, "gfx.pass-nested", gfx_subject(name), "Call gfx_pass_end before the next pass.",
               "The pass \"%s\" began inside another pass.", name);
    return;
  }
  if (!pass_open(gfx, desc, name)) {
    gfx->pass = GFX_PASS_REFUSED;
    return;
  }
  gfx->pass = GFX_PASS_OPEN;
  gfx->counting.passes++;
  gfx->state = (gfx_draw_state){.dirty = GFX_DIRTY_PIPELINE | GFX_DIRTY_VERTICES | GFX_DIRTY_INDICES,
                                .texture_dirty = {UINT32_MAX, UINT32_MAX}};
  gfx->bound = gfx->refused = 0;
  const gfx_area whole = {0, 0, gfx->width, gfx->height};
  gfx->viewport = gfx->scissor = whole;
  gfx->viewport_empty = gfx->scissor_empty = false;
  gfx->ops->viewport(gfx->ctx, 0, 0, whole.width, whole.height);
  gfx->ops->scissor(gfx->ctx, 0, 0, whole.width, whole.height);
}

void gfx_pass_end(gfx_device *gfx) {
  if (!gfx_usable(gfx)) return;
  if (gfx->pass == GFX_PASS_NONE) {
    gfx_refuse(gfx, "gfx.no-pass", gfx_subject("end"), "Call gfx_pass_begin first.",
               "A pass ended that never began.");
    return;
  }
  if (gfx->pass == GFX_PASS_OPEN) gfx->ops->pass_end(gfx->ctx);
  gfx->pass = GFX_PASS_NONE;
  gfx->color = gfx->depth = gfx->resolve = (gfx_texture){0};
  gfx_doomed_destroy(gfx);
}

// Whether a call that belongs into a pass can go on.
static bool drawing(gfx_device *gfx, const char *call) {
  if (!gfx_usable(gfx) || gfx->pass == GFX_PASS_REFUSED) return false;
  if (gfx->pass == GFX_PASS_OPEN) return true;
  return gfx_refuse(gfx, "gfx.no-pass", gfx_subject(call), "Call gfx_pass_begin first.",
                    "%s was called outside a pass.", call);
}

static bool same_area(gfx_area a, gfx_area b) {
  return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
}

void gfx_viewport(gfx_device *gfx, int32_t x, int32_t y, uint32_t width, uint32_t height) {
  if (!drawing(gfx, "gfx_viewport")) return;
  gfx->viewport_empty = !width || !height;
  if (gfx->viewport_empty) return;
  // SDL ignores a viewport that leaves the target when it validates and accepts it when it does not, so the
  // same program would draw different pictures.
  if (x < 0 || y < 0 || x + (int64_t)width > gfx->width || y + (int64_t)height > gfx->height) {
    gfx->viewport_empty = true;
    gfx_refuse(
        gfx, "gfx.viewport", 0, "Keep it inside, and crop with the projection or the scissor.",
        "A viewport of %u x %u pixels at %d, %d leaves the target (%u x %u), so nothing is drawn in it.",
        width, height, x, y, gfx->width, gfx->height);
    return;
  }
  gfx_area area = {x, y, width, height};
  if (same_area(area, gfx->viewport)) return;
  gfx->viewport = area;
  gfx->ops->viewport(gfx->ctx, x, y, width, height);
}

void gfx_scissor(gfx_device *gfx, int32_t x, int32_t y, uint32_t width, uint32_t height) {
  if (!drawing(gfx, "gfx_scissor")) return;
  // Metal stops the program for a scissor that leaves the target, so it is clipped here for everyone.
  int64_t left = BAS_MAX(x, 0), top = BAS_MAX(y, 0);
  int64_t right = BAS_MIN(x + (int64_t)width, (int64_t)gfx->width);
  int64_t bottom = BAS_MIN(y + (int64_t)height, (int64_t)gfx->height);
  gfx->scissor_empty = right <= left || bottom <= top;
  if (gfx->scissor_empty) return;
  gfx_area area = {(int32_t)left, (int32_t)top, (uint32_t)(right - left), (uint32_t)(bottom - top)};
  if (same_area(area, gfx->scissor)) return;
  gfx->scissor = area;
  gfx->ops->scissor(gfx->ctx, area.x, area.y, area.width, area.height);
}

// ---- Bindings ----

// Leaves a binding empty after a mistake that was reported, so that draws are skipped without another report.
static void bind_refused(gfx_device *gfx, uint32_t bit) {
  gfx->bound &= ~bit;
  gfx->refused |= bit;
  if (bit == GFX_BIND_PIPELINE) gfx->state.pipeline = NULL;
  if (bit == GFX_BIND_INDICES) gfx->state.index_buffer = NULL;
  if (bit >= GFX_BIND_VERTICES) gfx->state.vertex_buffer[bit == GFX_BIND_VERTICES ? 0 : 1] = NULL;
}

static void bind_accepted(gfx_device *gfx, uint32_t bit) {
  gfx->bound |= bit;
  gfx->refused &= ~bit;
}

void gfx_set_pipeline(gfx_device *gfx, gfx_pipeline pipeline) {
  if (!drawing(gfx, "gfx_set_pipeline")) return;
  const gfx_pipeline_record *p = gfx_record_find(gfx, GFX_KIND_PIPELINE, pipeline.id);
  if (!p) {
    bind_refused(gfx, GFX_BIND_PIPELINE);
    return;
  }
  if (p->desc.color_format != gfx->color_format || p->desc.depth_format != gfx->depth_format ||
      BAS_MAX(p->desc.samples, 1u) != gfx->samples) {
    gfx_refuse(gfx, "gfx.pipeline-target", pipeline.id,
               "Create a pipeline for each combination of formats and samples.",
               "%s was made for other target formats or samples than this pass has.",
               gfx_label(GFX_KIND_PIPELINE, p->base.name).text);
    bind_refused(gfx, GFX_BIND_PIPELINE);
    return;
  }
  gfx_draw_state *s = &gfx->state;
  if (s->pipeline == p->base.object) return;
  s->pipeline = p->base.object;
  gfx->pipeline = (uint32_t)pipeline.id - 1;
  s->dirty |= GFX_DIRTY_PIPELINE | GFX_DIRTY_VERTICES;
  for (int stage = 0; stage < 2; stage++)
    for (uint32_t slot = 0; slot < SPFX_SHADER_MAX_TEXTURES; slot++)
      if (!s->textures[stage][slot].texture) s->texture_dirty[stage] |= 1u << slot;
  bind_accepted(gfx, GFX_BIND_PIPELINE);
}

// The buffer behind a slice, or NULL after a diagnostic. Every draw comes through here, so names are only put
// together for a message.
static const gfx_buffer_record *find_slice(gfx_device *gfx, gfx_slice slice, bool index, uint32_t alignment) {
  const gfx_buffer_record *b = gfx_record_find(gfx, GFX_KIND_BUFFER, slice.buffer.id);
  if (!b) return NULL;
  if (b->index != index) {
    gfx_refuse(gfx, "gfx.buffer-kind", slice.buffer.id, "Keep vertices and indices in separate buffers.",
               "%s holds %s, but was bound for %s.", gfx_label(GFX_KIND_BUFFER, b->base.name).text,
               b->index ? "indices" : "vertices", index ? "indices" : "vertices");
    return NULL;
  }
  if (slice.offset >= b->bytes || slice.offset % alignment) {
    gfx_refuse(gfx, "gfx.slice-offset", slice.buffer.id, "Check the offset of the slice.",
               "%s holds %u bytes and can't be bound at %u. The offset must be a multiple of %u.",
               gfx_label(GFX_KIND_BUFFER, b->base.name).text, b->bytes, slice.offset, alignment);
    return NULL;
  }
  return b;
}

void gfx_set_vertices(gfx_device *gfx, uint32_t buffer, gfx_slice slice) {
  if (!drawing(gfx, "gfx_set_vertices")) return;
  if (buffer > 1) {
    gfx_refuse(gfx, "gfx.vertex-buffer", buffer, "Use 0 for vertices and 1 for instances.",
               "There is no vertex buffer %u.", buffer);
    return;
  }
  const gfx_buffer_record *b = find_slice(gfx, slice, false, 4);
  if (!b) {
    bind_refused(gfx, GFX_BIND_VERTICES << buffer);
    return;
  }
  bind_accepted(gfx, GFX_BIND_VERTICES << buffer);
  gfx->vertex_bytes[buffer] = b->bytes - slice.offset;
  gfx_draw_state *s = &gfx->state;
  if (s->vertex_buffer[buffer] == b->base.object && s->vertex_offset[buffer] == slice.offset) return;
  s->vertex_buffer[buffer] = b->base.object;
  s->vertex_offset[buffer] = slice.offset;
  s->dirty |= GFX_DIRTY_VERTICES;
}

void gfx_set_indices(gfx_device *gfx, gfx_slice slice, bool wide) {
  if (!drawing(gfx, "gfx_set_indices")) return;
  const gfx_buffer_record *b = find_slice(gfx, slice, true, wide ? 4 : 2);
  if (!b) {
    bind_refused(gfx, GFX_BIND_INDICES);
    return;
  }
  bind_accepted(gfx, GFX_BIND_INDICES);
  gfx->index_bytes = b->bytes - slice.offset;
  gfx_draw_state *s = &gfx->state;
  if (s->index_buffer == b->base.object && s->index_offset == slice.offset && s->wide_indices == wide) return;
  s->index_buffer = b->base.object;
  s->index_offset = slice.offset;
  s->wide_indices = wide;
  s->dirty |= GFX_DIRTY_INDICES;
}

static void bind_texture(gfx_device *gfx, int stage, uint32_t slot, void *object, gfx_sampler sampler) {
  gfx_bound_texture *bound = &gfx->state.textures[stage][slot];
  if (bound->texture == object && bound->sampler.linear == sampler.linear &&
      bound->sampler.repeat == sampler.repeat)
    return;
  *bound = (gfx_bound_texture){object, sampler};
  gfx->state.texture_dirty[stage] |= 1u << slot;
}

void gfx_set_texture(gfx_device *gfx, gfx_stage stage, uint32_t slot, gfx_texture texture,
                     gfx_sampler sampler) {
  if (!drawing(gfx, "gfx_set_texture")) return;
  if (slot >= SPFX_SHADER_MAX_TEXTURES || (unsigned)stage > GFX_FRAGMENT) {
    gfx_refuse(gfx, "gfx.texture-slot", slot, "Use the slot the shader declares.",
               "There is no texture slot %u. The last one is %u.", slot, SPFX_SHADER_MAX_TEXTURES - 1);
    return;
  }
  const gfx_texture_record *t = gfx_record_find(gfx, GFX_KIND_TEXTURE, texture.id);
  void *object = t ? t->base.object : NULL;
  if (t && (same_texture(texture, gfx->color) || same_texture(texture, gfx->depth) ||
            same_texture(texture, gfx->resolve))) {
    gfx_refuse(gfx, "gfx.texture-feedback", t->window ? 1 : texture.id,
               "Draw into one texture and read from another.",
               "%s can't be read by the pass that draws into it.",
               t->window ? "A window's image" : gfx_label(GFX_KIND_TEXTURE, t->base.name).text);
    object = NULL;
  } else if (t && (t->window || t->desc.format == GFX_DEPTH || samples_of(t) > 1)) {
    gfx_refuse(gfx, "gfx.texture-unreadable", t->window ? 1 : texture.id, "Bind a colour texture.",
               "%s can only be drawn into, not read by a shader.",
               t->window ? "A window's image" : gfx_label(GFX_KIND_TEXTURE, t->base.name).text);
    object = NULL;
  }
  if (object && t->desc.format == GFX_RGBA32F) sampler.linear = false; // Few devices can filter it.
  if (object) gfx->texture_is_array[stage][slot] = t->desc.layers > 0;
  bind_texture(gfx, (int)stage, slot, object, sampler);
}

void gfx_set_uniforms(gfx_device *gfx, uint32_t slot, const void *data, uint32_t bytes) {
  if (!gfx_usable(gfx)) return;
  if (!gfx->in_frame) {
    gfx_refuse(gfx, "gfx.no-frame", gfx_subject("uniforms"), "Call gfx_frame_begin first.",
               "Uniforms were set outside a frame.");
    return;
  }
  if (slot >= SPFX_SHADER_UNIFORM_SLOTS) {
    gfx_refuse(gfx, "gfx.uniform-slot", slot, "Use a slot from 0 to 3.", "There is no uniform slot %u.",
               slot);
    return;
  }
  if (!bytes || bytes > SPFX_SHADER_MAX_UNIFORM_BYTES) {
    gfx_refuse(gfx, "gfx.uniform-size", slot, "Put larger data into an RGBA32F texture.",
               "Uniform slot %u can't take %u bytes. It holds 1 to %u.", slot, bytes,
               SPFX_SHADER_MAX_UNIFORM_BYTES);
    return;
  }
  gfx->ops->uniforms(gfx->ctx, slot, data, bytes);
}

void gfx_unbind(gfx_device *gfx, const void *object) {
  gfx_draw_state *s = &gfx->state;
  if (s->pipeline == object) {
    s->pipeline = NULL;
    gfx->bound &= ~GFX_BIND_PIPELINE;
  }
  if (s->index_buffer == object) {
    s->index_buffer = NULL;
    gfx->bound &= ~GFX_BIND_INDICES;
  }
  for (int i = 0; i < 2; i++) {
    if (s->vertex_buffer[i] != object) continue;
    s->vertex_buffer[i] = NULL;
    gfx->bound &= ~(GFX_BIND_VERTICES << i);
  }
  for (int stage = 0; stage < 2; stage++)
    for (uint32_t slot = 0; slot < SPFX_SHADER_MAX_TEXTURES; slot++)
      if (s->textures[stage][slot].texture == object) bind_texture(gfx, stage, slot, NULL, (gfx_sampler){0});
}

// ---- Draw ----

// Whether everything the pipeline reads is bound and long enough.
static bool draw_valid(gfx_device *gfx, const gfx_pipeline_record *p, uint32_t first_index,
                       uint32_t index_count, uint32_t instance_count) {
  uint32_t needed = GFX_BIND_PIPELINE | GFX_BIND_INDICES;
  if (p && p->reads[0]) needed |= GFX_BIND_VERTICES;
  if (p && p->reads[1]) needed |= GFX_BIND_VERTICES << 1;
  uint32_t missing = needed & ~gfx->bound;
  if (missing & gfx->refused) return false; // Reported when it was bound.
  const char *name = p ? p->base.name : NULL;
  uint64_t subject = p ? bas_slots_handle_at(&gfx->tables[GFX_KIND_PIPELINE].slots, gfx->pipeline) : 0;
  if (missing)
    return gfx_refuse(gfx, "gfx.draw-unset", subject * 16 + missing, "Bindings start empty in every pass.",
                      "Nothing was drawn, because no %s set.",
                      missing & GFX_BIND_PIPELINE   ? "pipeline is"
                      : missing & GFX_BIND_INDICES  ? "indices are"
                      : missing & GFX_BIND_VERTICES ? "vertices (buffer 0) are"
                                                    : "instances (buffer 1) are");
  if (index_count % 3)
    return gfx_refuse(gfx, "gfx.draw-triangles", subject, "Draw a multiple of 3 indices.",
                      "%s was asked to draw %u indices, which are not whole triangles.",
                      gfx_label(GFX_KIND_PIPELINE, name).text, index_count);
  uint64_t last_index = ((uint64_t)first_index + index_count) * (gfx->state.wide_indices ? 4 : 2);
  uint64_t instance_bytes = (uint64_t)instance_count * p->desc.stride[1];
  if (last_index > gfx->index_bytes || (p->reads[1] && instance_bytes > gfx->vertex_bytes[1]))
    return gfx_refuse(gfx, "gfx.draw-range", subject, "Check the counts and the slices that are bound.",
                      "%s was asked to draw more %s than the bound buffer holds.",
                      gfx_label(GFX_KIND_PIPELINE, name).text,
                      last_index > gfx->index_bytes ? "indices" : "instances");
  return true;
}

// Replaces textures of the wrong shape by the dummy: drivers stop the program or draw garbage for them.
static void check_texture_kinds(gfx_device *gfx, const gfx_pipeline_record *p) {
  for (int stage = 0; stage < 2; stage++) {
    for (uint32_t slot = 0; slot < p->textures.count[stage]; slot++) {
      const gfx_bound_texture *bound = &gfx->state.textures[stage][slot];
      uint8_t kind = p->textures.kinds[stage][slot];
      if (!bound->texture || kind == SPFX_SHADER_TEXTURE_UNUSED) continue;
      bool array = kind == SPFX_SHADER_TEXTURE_2D_ARRAY;
      if (gfx->texture_is_array[stage][slot] == array) continue;
      gfx_refuse(
          gfx, "gfx.texture-kind",
          bas_slots_handle_at(&gfx->tables[GFX_KIND_PIPELINE].slots, gfx->pipeline) * 32 +
              (uint64_t)stage * 16 + slot,
          "Create the texture with layers for a Sampler2DArray, and without for a Sampler2D.",
          "%s expects %s in texture slot %u, but got %s.", gfx_label(GFX_KIND_PIPELINE, p->base.name).text,
          array ? "layers" : "a texture without layers", slot, array ? "a texture without layers" : "layers");
      bind_texture(gfx, stage, slot, NULL, (gfx_sampler){0});
    }
  }
}

void gfx_draw(gfx_device *gfx, uint32_t first_index, uint32_t index_count, uint32_t instance_count) {
  if (!drawing(gfx, "gfx_draw") || !index_count || !instance_count) return;
  const gfx_pipeline_record *p =
      gfx->state.pipeline ? gfx_record_at(gfx, GFX_KIND_PIPELINE, gfx->pipeline) : NULL;
  if (!draw_valid(gfx, p, first_index, index_count, instance_count)) return;
  if (gfx->viewport_empty || gfx->scissor_empty) return;
  gfx_draw_state *s = &gfx->state;
  uint32_t later[2];
  for (int stage = 0; stage < 2; stage++) {
    // A gap below the count is not read, so its slot waits for a pipeline that does.
    uint32_t read = 0;
    for (uint32_t slot = 0; slot < p->textures.count[stage]; slot++)
      if (p->textures.kinds[stage][slot] != SPFX_SHADER_TEXTURE_UNUSED) read |= 1u << slot;
    later[stage] = s->texture_dirty[stage] & ~read;
  }
  if ((s->dirty & GFX_DIRTY_PIPELINE) || s->texture_dirty[0] != later[0] || s->texture_dirty[1] != later[1])
    check_texture_kinds(gfx, p);
  s->texture_dirty[0] &= ~later[0];
  s->texture_dirty[1] &= ~later[1];
  s->pipeline_desc = &p->desc;
  gfx->ops->draw(gfx->ctx, s, first_index, index_count, instance_count);
  s->dirty = 0;
  // Slots this pipeline does not read stay dirty for the next one that does.
  s->texture_dirty[0] = later[0];
  s->texture_dirty[1] = later[1];
  gfx->counting.draws++;
  gfx->counting.instances += instance_count;
}
