// Frames, streams, passes, draws and readback of the OpenGL backend.
#include "gfx/gl_device.h"

#define UNIFORM_REGION (256u * 1024u) // Per buffer and frame. A frame that needs more takes another buffer.
#define SECOND_NS      1000000000u
#define PATIENCE       30 // Seconds until a GPU that finishes nothing counts as gone.

// ---- Frames ----

// Waits until the GPU has passed the fence, and deletes it.
static bool wait_for(gl_device *gl, GLsync *fence) {
  if (!*fence) return true;
  GLenum result = GL_TIMEOUT_EXPIRED;
  for (int i = 0; i < PATIENCE && result == GL_TIMEOUT_EXPIRED && !gfx_gl_check_lost(gl); i++)
    result = gl->api.ClientWaitSync(*fence, GL_SYNC_FLUSH_COMMANDS_BIT, SECOND_NS);
  gl->api.DeleteSync(*fence);
  *fence = NULL;
  if (result == GL_ALREADY_SIGNALED || result == GL_CONDITION_SATISFIED) return true;
  if (!gl->lost) SDL_SetError("the graphics card stopped answering");
  gl->lost = true;
  return false;
}

bool gfx_gl_frame_begin(void *ctx) {
  gl_device *gl = ctx;
  if (gl->lost || !gfx_gl_enter(gl) || gfx_gl_check_lost(gl)) return false;
  gl->frame = (gl->frame + 1) % GFX_FRAMES_IN_FLIGHT;
  if (!wait_for(gl, &gl->fences[gl->frame])) return false;
  gl->uniform_buffer = 0;
  gl->uniform_offset = 0;
  // Drawing with a block that has no buffer is an error in GL, so slots nobody set read zeros.
  for (GLuint slot = 0; slot < SPFX_SHADER_UNIFORM_SLOTS; slot++)
    gl->api.BindBufferRange(GL_UNIFORM_BUFFER, slot, gl->unset_uniforms, 0, SPFX_SHADER_MAX_UNIFORM_BYTES);
  gfx_gl_check(gl, "beginning a frame");
  return true;
}

bool gfx_gl_frame_end(void *ctx) {
  gl_device *gl = ctx;
  if (gl->lost || !gfx_gl_enter(gl)) return false;
  gfx_gl_present(gl);
  gl->framebuffer = 0;
  gl->api.BindFramebuffer(GL_FRAMEBUFFER, 0);
  gl->fences[gl->frame] = gl->api.FenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
  if (gl->fences[gl->frame])
    gl->api.Flush();
  else
    gl->api.Finish(); // Slower, and just as safe.
  gfx_gl_check(gl, "ending a frame");
  return !gfx_gl_check_lost(gl);
}

void gfx_gl_wait_idle(void *ctx) {
  gl_device *gl = ctx;
  if (gfx_gl_enter(gl)) gl->api.Finish();
}

// ---- Streams ----

void *gfx_gl_stream_map(void *ctx, void *stream) {
  gl_device *gl = ctx;
  gl_buffer *b = stream;
  if (!gfx_gl_enter(gl)) return NULL;
  // The frame's fence has shown that the GPU is done with this region, so the driver needn't wait or copy.
  gl->api.BindBuffer(GL_COPY_WRITE_BUFFER, b->name);
  void *memory =
      gl->api.MapBufferRange(GL_COPY_WRITE_BUFFER, (GLintptr)b->region * gl->frame, b->region,
                             GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT | GL_MAP_FLUSH_EXPLICIT_BIT);
  gfx_gl_check(gl, "opening a stream");
  if (!memory) SDL_SetError("the OpenGL driver can't open a buffer for writing");
  return memory;
}

uint32_t gfx_gl_stream_flush(void *ctx, void *stream, uint32_t from, uint32_t to) {
  gl_device *gl = ctx;
  gl_buffer *b = stream;
  if (!gfx_gl_enter(gl)) return 0;
  gl->api.BindBuffer(GL_COPY_WRITE_BUFFER, b->name);
  if (to > from) gl->api.FlushMappedBufferRange(GL_COPY_WRITE_BUFFER, from, to - from);
  // False means the content was lost, as after a change of display mode. The next frame writes it anew.
  gl->api.UnmapBuffer(GL_COPY_WRITE_BUFFER);
  gfx_gl_check(gl, "closing a stream");
  return to - from;
}

// Makes room for `size` bytes in this frame's uniform data. False if there is no buffer at all.
static bool reserve_uniforms(gl_device *gl, uint32_t size) {
  if (gl->uniform_buffer < gl->uniform_buffers.count && gl->uniform_offset + size <= UNIFORM_REGION)
    return true;
  int next = gl->uniform_buffers.count ? gl->uniform_buffer + 1 : 0;
  if (next == gl->uniform_buffers.count) {
    // Every slot is bound at its largest size, whatever was written: a shader may declare more than it gets,
    // and GL refuses to draw then. The extra bytes keep the last slot inside the buffer.
    size_t whole = (size_t)UNIFORM_REGION * GFX_FRAMES_IN_FLIGHT + SPFX_SHADER_MAX_UNIFORM_BYTES;
    GLuint name = gfx_gl_new_buffer(gl, whole, GL_STREAM_DRAW);
    if (name)
      BAS_PUSH(gl->allocator, &gl->uniform_buffers, name);
    else if (gl->uniform_buffers.count)
      next =
          gl->uniform_buffer; // Out of memory: overwriting this frame's first values beats drawing nothing.
    else
      return false;
  }
  gl->uniform_buffer = next;
  gl->uniform_offset = 0;
  return true;
}

void gfx_gl_uniforms(void *ctx, uint32_t slot, const void *data, uint32_t bytes) {
  gl_device *gl = ctx;
  gl_api *api = &gl->api;
  uint32_t mask = gl->uniform_alignment - 1; // A power of two on every driver.
  uint32_t size = (bytes + mask) & ~mask;
  if (!gfx_gl_enter(gl) || !reserve_uniforms(gl, size)) return;
  GLuint buffer = gl->uniform_buffers.items[gl->uniform_buffer];
  GLintptr offset = (GLintptr)UNIFORM_REGION * gl->frame + gl->uniform_offset;
  gl->uniform_offset += size;
  api->BindBuffer(GL_COPY_WRITE_BUFFER, buffer);
  void *memory =
      api->MapBufferRange(GL_COPY_WRITE_BUFFER, offset, bytes,
                          GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT | GL_MAP_INVALIDATE_RANGE_BIT);
  if (memory) {
    memcpy(memory, data, bytes);
    api->UnmapBuffer(GL_COPY_WRITE_BUFFER);
  } else {
    api->BufferSubData(GL_COPY_WRITE_BUFFER, offset, bytes, data);
  }
  api->BindBufferRange(GL_UNIFORM_BUFFER, slot, buffer, offset, SPFX_SHADER_MAX_UNIFORM_BYTES);
  gfx_gl_check(gl, "setting uniforms");
}

// ---- Passes ----

void gfx_gl_pass_begin(void *ctx, const gfx_pass_desc *desc, void *color, void *depth, void *resolve) {
  gl_device *gl = ctx;
  gl_api *api = &gl->api;
  gl_texture *c = color, *d = depth;
  if (!gfx_gl_enter(gl)) return;
  gl->framebuffer = c ? c->framebuffer : d->framebuffer;
  api->BindFramebuffer(GL_FRAMEBUFFER, gl->framebuffer);
  // A colour target keeps the depth texture of its last pass, because most targets always meet the same one.
  uint64_t wanted = d ? d->serial : 0;
  if (c && c->framebuffer_depth != wanted) {
    gfx_gl_attach(gl, GL_DEPTH_ATTACHMENT, d);
    c->framebuffer_depth = wanted;
  }
  if (gl->es) {
    GLenum unwanted[2];
    GLsizei count = 0;
    if (c && desc->color_load == GFX_LOAD_DISCARD) unwanted[count++] = GL_COLOR_ATTACHMENT0;
    if (d && desc->depth_load == GFX_LOAD_DISCARD) unwanted[count++] = GL_DEPTH_ATTACHMENT;
    if (count) api->InvalidateFramebuffer(GL_FRAMEBUFFER, count, unwanted);
  } else if (c && c->format == GFX_RGBA8_SRGB) {
    api->Enable(GL_FRAMEBUFFER_SRGB); // ES always encodes for such a target.
  } else {
    api->Disable(GL_FRAMEBUFFER_SRGB);
  }
  gl->drop_depth = d && !desc->keep_depth;
  gl->resolve = resolve;
  // Clears obey the scissor and the depth mask of whatever was drawn before.
  api->Disable(GL_SCISSOR_TEST);
  if (c && desc->color_load == GFX_LOAD_CLEAR) api->ClearBufferfv(GL_COLOR, 0, desc->clear_color);
  if (d && desc->depth_load == GFX_LOAD_CLEAR) {
    api->DepthMask(GL_TRUE);
    api->ClearBufferfv(GL_DEPTH, 0, &desc->clear_depth);
  }
  api->Enable(GL_SCISSOR_TEST);
  gfx_gl_check(gl, "beginning a pass");
}

// Averages the samples of the bound framebuffer into the texture that waits for them.
static void resolve_samples(gl_device *gl) {
  gl_api *api = &gl->api;
  const gl_texture *to = gl->resolve;
  GLint width = (GLint)to->width, height = (GLint)to->height;
  gl->resolve = NULL;
  api->Disable(GL_SCISSOR_TEST); // It would cut the copy too. The next pass turns it on again.
  api->BindFramebuffer(GL_DRAW_FRAMEBUFFER, to->framebuffer);
  api->BlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
  if (gl->es) {
    const GLenum color = GL_COLOR_ATTACHMENT0;
    api->InvalidateFramebuffer(GL_READ_FRAMEBUFFER, 1, &color);
  }
  api->BindFramebuffer(GL_DRAW_FRAMEBUFFER, gl->framebuffer);
}

void gfx_gl_pass_end(void *ctx) {
  gl_device *gl = ctx;
  if (!gfx_gl_enter(gl)) return;
  if (gl->es && gl->drop_depth) {
    const GLenum depth = GL_DEPTH_ATTACHMENT;
    gl->api.InvalidateFramebuffer(GL_FRAMEBUFFER, 1, &depth);
  }
  if (gl->resolve) resolve_samples(gl);
  gfx_gl_check(gl, "ending a pass");
}

void gfx_gl_viewport(void *ctx, int32_t x, int32_t y, uint32_t width, uint32_t height) {
  gl_device *gl = ctx;
  if (!gfx_gl_enter(gl)) return;
  gl->api.Viewport(x, y, (GLsizei)width, (GLsizei)height);
  gfx_gl_check(gl, "setting the viewport");
}

void gfx_gl_scissor(void *ctx, int32_t x, int32_t y, uint32_t width, uint32_t height) {
  gl_device *gl = ctx;
  if (!gfx_gl_enter(gl)) return;
  gl->api.Scissor(x, y, (GLsizei)width, (GLsizei)height);
  gfx_gl_check(gl, "setting the scissor");
}

// ---- Draws ----

typedef struct attribute_info {
  GLint size;
  GLenum type;
  bool normalized, integer;
} attribute_info;

static attribute_info attribute_of(uint8_t format) {
  switch ((gfx_vertex_format)format) {
  case GFX_FLOAT2: return (attribute_info){2, GL_FLOAT, false, false};
  case GFX_FLOAT3: return (attribute_info){3, GL_FLOAT, false, false};
  case GFX_FLOAT4: return (attribute_info){4, GL_FLOAT, false, false};
  case GFX_UBYTE4_NORM: return (attribute_info){4, GL_UNSIGNED_BYTE, true, false};
  // Contexts older than 4.2 may read a zero byte as 1/255 here. ES and everything newer read 0.
  case GFX_BYTE4_NORM: return (attribute_info){4, GL_BYTE, true, false};
  case GFX_USHORT2: return (attribute_info){2, GL_UNSIGNED_SHORT, false, true};
  case GFX_USHORT4: return (attribute_info){4, GL_UNSIGNED_SHORT, false, true};
  case GFX_UINT: return (attribute_info){1, GL_UNSIGNED_INT, false, true};
  case GFX_VERTEX_NONE: break;
  }
  return (attribute_info){4, GL_FLOAT, false, false};
}

static uint32_t next_bit(uint32_t *bits) {
  uint32_t index = (uint32_t)__builtin_ctz(*bits);
  *bits &= *bits - 1;
  return index;
}

static void apply_pipeline(gl_device *gl, const gl_pipeline *p) {
  gl_api *api = &gl->api;
  const gfx_pipeline_desc *desc = &p->desc;
  if (gl->program != p->shader->program) {
    gl->program = p->shader->program;
    api->UseProgram(gl->program);
  }
  if (desc->depth == GFX_DEPTH_OFF) {
    api->Disable(GL_DEPTH_TEST);
  } else {
    api->Enable(GL_DEPTH_TEST);
    api->DepthMask(desc->depth == GFX_DEPTH_TEST_WRITE);
  }
  if (desc->cull == GFX_CULL_NONE) {
    api->Disable(GL_CULL_FACE);
  } else {
    api->Enable(GL_CULL_FACE);
    api->CullFace(desc->cull == GFX_CULL_FRONT ? GL_FRONT : GL_BACK);
  }
  if (desc->alpha_to_coverage) {
    api->Enable(GL_SAMPLE_ALPHA_TO_COVERAGE);
    api->Enable(GL_BLEND);
    api->BlendFuncSeparate(GL_ONE, GL_ZERO, GL_ZERO, GL_ZERO);
  } else {
    api->Disable(GL_SAMPLE_ALPHA_TO_COVERAGE);
    if (desc->blend) {
      api->Enable(GL_BLEND);
      api->BlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    } else {
      api->Disable(GL_BLEND);
    }
  }
  uint32_t turn_on = p->attributes & ~gl->enabled_attributes;
  uint32_t turn_off = gl->enabled_attributes & ~p->attributes;
  while (turn_on) api->EnableVertexAttribArray(next_bit(&turn_on));
  while (turn_off) api->DisableVertexAttribArray(next_bit(&turn_off));
  gl->enabled_attributes = p->attributes;
}

static void apply_vertices(gl_device *gl, const gfx_draw_state *state) {
  gl_api *api = &gl->api;
  const gl_pipeline *p = state->pipeline;
  // With the same layout, often only the instances have moved on.
  bool moved[2] = {false, false};
  for (int i = 0; i < 2; i++) {
    const gl_buffer *b = state->vertex_buffer[i];
    if (!b) continue;
    size_t offset = (size_t)b->region * gl->frame + state->vertex_offset[i];
    moved[i] = (state->dirty & GFX_DIRTY_PIPELINE) || gl->vertices[i].buffer != b->name ||
               gl->vertices[i].offset != offset;
    gl->vertices[i].buffer = b->name;
    gl->vertices[i].offset = offset;
  }
  GLuint bound = 0;
  uint32_t locations = p->attributes;
  while (locations) {
    uint32_t location = next_bit(&locations);
    const gfx_attribute *a = &p->desc.attributes[location];
    if (!moved[a->buffer]) continue;
    if (bound != gl->vertices[a->buffer].buffer) {
      bound = gl->vertices[a->buffer].buffer;
      api->BindBuffer(GL_ARRAY_BUFFER, bound);
    }
    attribute_info info = attribute_of(a->format);
    const void *offset = (const void *)(uintptr_t)(gl->vertices[a->buffer].offset + a->offset);
    GLsizei stride = p->desc.stride[a->buffer];
    if (info.integer)
      api->VertexAttribIPointer(location, info.size, info.type, stride, offset);
    else
      api->VertexAttribPointer(location, info.size, info.type, info.normalized, stride, offset);
    api->VertexAttribDivisor(location, a->buffer);
  }
}

static void apply_textures(gl_device *gl, const gfx_draw_state *state, int stage) {
  const gl_pipeline *p = state->pipeline;
  uint32_t slots = state->texture_dirty[stage];
  while (slots) {
    uint32_t slot = next_bit(&slots);
    const gfx_bound_texture *bound = &state->textures[stage][slot];
    const gl_texture *t = bound->texture;
    uint8_t kind = p->shader->kinds[stage][slot];
    if (!t) t = gl->dummies[kind];
    GLuint unit = stage == GFX_VERTEX ? GL_VERTEX_UNITS + slot : slot;
    if (unit == 0) gl->first_unit[t->target == GL_TEXTURE_2D_ARRAY] = t->name;
    gl->api.ActiveTexture(GL_TEXTURE0 + unit);
    gl->api.BindTexture(t->target, t->name);
    // ES can't filter 32-bit floats, and a filtered data texture would mean nothing anyway.
    bool linear = bound->sampler.linear && t->format != GFX_RGBA32F;
    gl->api.BindSampler(unit, kind == SPFX_SHADER_TEXTURE_2D_SHADOW
                                  ? gl->shadow_sampler
                                  : gl->samplers[linear][bound->sampler.repeat]);
  }
}

void gfx_gl_draw(void *ctx, const gfx_draw_state *state, uint32_t first_index, uint32_t index_count,
                 uint32_t instance_count) {
  gl_device *gl = ctx;
  const gl_buffer *indices = state->index_buffer;
  if (!gfx_gl_enter(gl)) return;
  if (state->dirty & GFX_DIRTY_PIPELINE) apply_pipeline(gl, state->pipeline);
  if (state->dirty & GFX_DIRTY_VERTICES) apply_vertices(gl, state);
  if (state->dirty & GFX_DIRTY_INDICES) gl->api.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, indices->name);
  if (state->texture_dirty[GFX_VERTEX]) apply_textures(gl, state, GFX_VERTEX);
  if (state->texture_dirty[GFX_FRAGMENT]) apply_textures(gl, state, GFX_FRAGMENT);
  size_t offset = (size_t)indices->region * gl->frame + state->index_offset +
                  (size_t)first_index * (state->wide_indices ? 4u : 2u);
  gl->api.DrawElementsInstanced(GL_TRIANGLES, (GLsizei)index_count,
                                state->wide_indices ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT,
                                (const void *)(uintptr_t)offset, (GLsizei)instance_count);
  gfx_gl_check(gl, "drawing");
}

// ---- Readback ----

void *gfx_gl_readback_request(void *ctx, void *texture, uint32_t width, uint32_t height) {
  gl_device *gl = ctx;
  gl_api *api = &gl->api;
  size_t bytes = (size_t)width * height * 4;
  if (!gfx_gl_enter(gl)) return NULL;
  GLuint framebuffer = gfx_gl_texture_framebuffer(gl, texture);
  GLuint buffer = framebuffer ? gfx_gl_new_buffer(gl, bytes, GL_STREAM_READ) : 0;
  if (!buffer) return NULL;
  // The copy goes into a buffer, so nothing waits for the GPU here.
  api->BindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
  api->BindBuffer(GL_PIXEL_PACK_BUFFER, buffer);
  api->ReadPixels(0, 0, (GLsizei)width, (GLsizei)height, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  api->BindBuffer(GL_PIXEL_PACK_BUFFER, 0);
  api->BindFramebuffer(GL_READ_FRAMEBUFFER, gl->framebuffer);
  GLsync fence = api->FenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
  if (!gfx_gl_succeeded(gl) || !fence) {
    if (fence) api->DeleteSync(fence);
    api->DeleteBuffers(1, &buffer);
    return NULL;
  }
  gl_readback *r = BAS_NEW(gl->allocator, gl_readback);
  *r = (gl_readback){.buffer = buffer, .fence = fence, .bytes = bytes};
  return r;
}

const uint8_t *gfx_gl_readback_poll(void *ctx, void *readback) {
  gl_device *gl = ctx;
  gl_api *api = &gl->api;
  gl_readback *r = readback;
  if (r->pixels) return r->pixels;
  if (!gfx_gl_enter(gl)) return NULL;
  // The flush makes sure that asking again and again ends some day.
  GLenum state = api->ClientWaitSync(r->fence, GL_SYNC_FLUSH_COMMANDS_BIT, 0);
  if (state != GL_ALREADY_SIGNALED && state != GL_CONDITION_SATISFIED) return NULL;
  api->BindBuffer(GL_COPY_READ_BUFFER, r->buffer);
  const void *memory = api->MapBufferRange(GL_COPY_READ_BUFFER, 0, (GLsizeiptr)r->bytes, GL_MAP_READ_BIT);
  if (memory) {
    // A copy, because a mapping would end with the context.
    r->pixels = bas_alloc(gl->allocator, r->bytes);
    memcpy(r->pixels, memory, r->bytes);
    api->UnmapBuffer(GL_COPY_READ_BUFFER);
  }
  gfx_gl_check(gl, "reading pixels back");
  return r->pixels;
}

void gfx_gl_readback_release(void *ctx, void *readback) {
  gl_device *gl = ctx;
  gl_readback *r = readback;
  if (gfx_gl_enter(gl)) {
    gl->api.DeleteSync(r->fence);
    gl->api.DeleteBuffers(1, &r->buffer);
  }
  bas_free(gl->allocator, r->pixels, r->bytes);
  BAS_DELETE(gl->allocator, r);
}
