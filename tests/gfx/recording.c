#include "gfx/recording.h"

#include "test.h"

#include <SDL3/SDL_error.h>
#include <stdarg.h>
#include <stdlib.h>

typedef struct rec_object {
  int id;
  const char *kind;
  uint32_t bytes;
  uint8_t *memory; // Of a stream or a readback.
  bool mapped;
} rec_object;

#define PROMISE(cond) ((cond) ? (void)0 : test_fail(__FILE__, __LINE__, "gfx.c broke a promise: %s", #cond))

__attribute__((format(printf, 2, 3))) static void write_log(recording *r, const char *format, ...) {
  va_list args;
  va_start(args, format);
  int wrote = vsnprintf(r->log + r->log_used, sizeof r->log - r->log_used, format, args);
  va_end(args);
  if (wrote < 0 || r->log_used + (size_t)wrote >= sizeof r->log)
    test_fail(__FILE__, __LINE__, "The recording is full. Call recording_clear more often.");
  else
    r->log_used += (size_t)wrote;
}

static bool fails(const recording *r, const char *name) {
  if (!r->fail || strcmp(r->fail, name) != 0) return false;
  SDL_SetError("made to fail");
  return true;
}

static rec_object *object_new(recording *r, const char *kind, uint32_t bytes, uint32_t memory) {
  rec_object *o = calloc(1, sizeof *o);
  if (!o) abort();
  *o = (rec_object){.id = ++r->next_object, .kind = kind, .bytes = bytes};
  if (memory && !(o->memory = calloc(1, memory))) abort();
  r->live_objects++;
  return o;
}

static int id_of(const void *object) {
  return object ? ((const rec_object *)object)->id : 0;
}

static void object_free(recording *r, void *object, const char *kind) {
  rec_object *o = object;
  PROMISE(!r->in_pass);
  PROMISE(!strcmp(o->kind, kind));
  write_log(r, "%s_destroy #%d\n", kind, o->id);
  free(o->memory);
  free(o);
  r->live_objects--;
}

static void op_destroy(void *ctx) {
  recording *r = ctx;
  PROMISE(!r->in_frame);
  write_log(r, "destroy\n");
}

static void op_get_caps(void *ctx, gfx_caps *out) {
  *out = ((recording *)ctx)->caps;
}

static uint64_t op_window_flags(void *ctx) {
  (void)ctx;
  return 42;
}

static void *op_window_attach(void *ctx, SDL_Window *window, bool vsync) {
  recording *r = ctx;
  PROMISE(window && !r->in_pass && !r->lost);
  if (fails(r, "window_attach")) return NULL;
  rec_object *o = object_new(r, "window", 0, 0);
  write_log(r, "window_attach #%d%s\n", o->id, vsync ? " vsync" : "");
  return o;
}

static void op_window_detach(void *ctx, void *window) {
  object_free(ctx, window, "window");
}

static bool op_window_acquire(void *ctx, void *window, bool may_wait, gfx_window_image *out) {
  recording *r = ctx;
  PROMISE(r->in_frame && !r->in_pass);
  write_log(r, "window_acquire #%d%s\n", id_of(window), may_wait ? " may wait" : "");
  if (fails(r, "window_acquire") || r->minimised) return false;
  *out = (gfx_window_image){
      .texture = window, .width = r->window_width, .height = r->window_height, .format = GFX_BGRA8};
  return true;
}

static void *op_buffer_create(void *ctx, const gfx_buffer_desc *desc) {
  recording *r = ctx;
  PROMISE(!r->lost && desc->name && desc->bytes && desc->bytes % 4 == 0);
  if (fails(r, "buffer_create")) return NULL;
  rec_object *o = object_new(r, "buffer", desc->bytes, 0);
  write_log(r, "buffer_create #%d %s %u\n", o->id, desc->index ? "indices" : "vertices", desc->bytes);
  return o;
}

static void op_buffer_destroy(void *ctx, void *buffer) {
  object_free(ctx, buffer, "buffer");
}

static bool op_buffer_write(void *ctx, void *buffer, uint32_t offset, const void *data, uint32_t bytes) {
  recording *r = ctx;
  const rec_object *o = buffer;
  PROMISE(!r->in_pass && !r->lost && data && bytes);
  PROMISE(offset % 4 == 0 && offset + bytes <= o->bytes);
  if (fails(r, "buffer_write")) return false;
  write_log(r, "buffer_write #%d %u+%u\n", o->id, offset, bytes);
  return true;
}

static void *op_texture_create(void *ctx, const gfx_texture_desc *desc) {
  recording *r = ctx;
  PROMISE(!r->lost && desc->name && desc->width && desc->height && desc->format);
  if (fails(r, "texture_create")) return NULL;
  rec_object *o = object_new(r, "texture", 0, 0);
  write_log(r, "texture_create #%d %ux%ux%u format %d%s\n", o->id, desc->width, desc->height, desc->layers,
            (int)desc->format,
            desc->samples > 1 ? " target of samples"
            : desc->target    ? " target"
                              : "");
  return o;
}

static void op_texture_destroy(void *ctx, void *texture) {
  object_free(ctx, texture, "texture");
}

static bool op_texture_write(void *ctx, void *texture, const gfx_region *region, const void *pixels) {
  recording *r = ctx;
  PROMISE(!r->in_pass && !r->lost && pixels && region->width && region->height);
  if (fails(r, "texture_write")) return false;
  write_log(r, "texture_write #%d %u,%u %ux%u layer %u%s\n", id_of(texture), region->x, region->y,
            region->width, region->height, region->layer, region->discard ? " discard" : "");
  return true;
}

static void *op_shader_create(void *ctx, const gfx_shader_desc *desc) {
  recording *r = ctx;
  PROMISE(!r->lost && desc->name && desc->vertex.code);
  if (fails(r, "shader_create")) return NULL;
  rec_object *o = object_new(r, "shader", 0, 0);
  write_log(r, "shader_create #%d\n", o->id);
  return o;
}

static void op_shader_destroy(void *ctx, void *shader) {
  object_free(ctx, shader, "shader");
}

static void *op_pipeline_create(void *ctx, const gfx_pipeline_desc *desc, void *shader) {
  recording *r = ctx;
  PROMISE(!r->lost && desc->name && shader);
  if (fails(r, "pipeline_create")) return NULL;
  rec_object *o = object_new(r, "pipeline", 0, 0);
  write_log(r, "pipeline_create #%d shader #%d\n", o->id, id_of(shader));
  return o;
}

static void op_pipeline_destroy(void *ctx, void *pipeline) {
  object_free(ctx, pipeline, "pipeline");
}

static void *op_stream_create(void *ctx, uint32_t capacity, bool index) {
  recording *r = ctx;
  PROMISE(r->in_frame && !r->in_pass);
  if (fails(r, "stream_create")) return NULL;
  rec_object *o = object_new(r, "stream", capacity, capacity);
  write_log(r, "stream_create #%d %s %u\n", o->id, index ? "indices" : "vertices", capacity);
  return o;
}

static void op_stream_destroy(void *ctx, void *stream) {
  PROMISE(!((rec_object *)stream)->mapped);
  object_free(ctx, stream, "stream");
}

static void *op_stream_map(void *ctx, void *stream) {
  recording *r = ctx;
  rec_object *o = stream;
  PROMISE(r->in_frame && !r->in_pass && !o->mapped);
  if (fails(r, "stream_map")) return NULL;
  o->mapped = true;
  write_log(r, "stream_map #%d\n", o->id);
  return o->memory;
}

static uint32_t op_stream_flush(void *ctx, void *stream, uint32_t from, uint32_t to) {
  recording *r = ctx;
  rec_object *o = stream;
  PROMISE(r->in_frame && !r->in_pass && o->mapped);
  PROMISE(from < to && to <= o->bytes);
  o->mapped = false;
  write_log(r, "stream_flush #%d %u..%u\n", o->id, from, to);
  return to - from;
}

static bool op_frame_begin(void *ctx) {
  recording *r = ctx;
  PROMISE(!r->in_frame && !r->lost);
  write_log(r, "frame_begin\n");
  r->lost = fails(r, "frame_begin");
  r->in_frame = !r->lost;
  return r->in_frame;
}

static bool op_frame_end(void *ctx) {
  recording *r = ctx;
  PROMISE(r->in_frame && !r->in_pass);
  write_log(r, "frame_end\n");
  r->in_frame = false;
  r->lost = fails(r, "frame_end");
  return !r->lost;
}

static void op_pass_begin(void *ctx, const gfx_pass_desc *desc, void *color, void *depth, void *resolve) {
  recording *r = ctx;
  PROMISE(r->in_frame && !r->in_pass && (color || depth) && desc->name);
  write_log(r, "pass_begin color #%d depth #%d", id_of(color), id_of(depth));
  if (resolve) write_log(r, " resolve #%d", id_of(resolve));
  write_log(r, "\n");
  r->in_pass = true;
  r->width = r->height = 0;
}

static void op_pass_end(void *ctx) {
  recording *r = ctx;
  PROMISE(r->in_pass);
  write_log(r, "pass_end\n");
  r->in_pass = false;
}

static void op_viewport(void *ctx, int32_t x, int32_t y, uint32_t width, uint32_t height) {
  recording *r = ctx;
  PROMISE(r->in_pass && width && height);
  if (!r->width) { // The first call of a pass covers the whole target.
    PROMISE(!x && !y);
    r->width = width;
    r->height = height;
  }
  write_log(r, "viewport %d,%d %ux%u\n", x, y, width, height);
}

static void op_scissor(void *ctx, int32_t x, int32_t y, uint32_t width, uint32_t height) {
  recording *r = ctx;
  PROMISE(r->in_pass && x >= 0 && y >= 0 && width && height);
  PROMISE((uint32_t)x + width <= r->width && (uint32_t)y + height <= r->height);
  write_log(r, "scissor %d,%d %ux%u\n", x, y, width, height);
}

static void op_uniforms(void *ctx, uint32_t slot, const void *data, uint32_t bytes) {
  recording *r = ctx;
  PROMISE(r->in_frame && slot < SPFX_SHADER_UNIFORM_SLOTS && data);
  PROMISE(bytes && bytes <= SPFX_SHADER_MAX_UNIFORM_BYTES);
  write_log(r, "uniforms %u %u bytes\n", slot, bytes);
}

static void op_draw(void *ctx, const gfx_draw_state *s, uint32_t first_index, uint32_t index_count,
                    uint32_t instance_count) {
  recording *r = ctx;
  PROMISE(r->in_pass && s->pipeline && s->pipeline_desc && s->index_buffer);
  write_log(r, "draw %u+%u x%u", first_index, index_count, instance_count);
  if (s->dirty & GFX_DIRTY_PIPELINE) write_log(r, " pipeline #%d", id_of(s->pipeline));
  if (s->dirty & GFX_DIRTY_VERTICES)
    write_log(r, " vertices #%d+%u #%d+%u", id_of(s->vertex_buffer[0]), s->vertex_offset[0],
              id_of(s->vertex_buffer[1]), s->vertex_offset[1]);
  if (s->dirty & GFX_DIRTY_INDICES)
    write_log(r, " indices #%d+%u%s", id_of(s->index_buffer), s->index_offset,
              s->wide_indices ? " wide" : "");
  for (int stage = 0; stage < 2; stage++)
    for (int slot = 0; slot < (int)SPFX_SHADER_MAX_TEXTURES; slot++)
      if (s->texture_dirty[stage] >> slot & 1) {
        const gfx_bound_texture *t = &s->textures[stage][slot];
        write_log(r, " %c%d=#%d%s%s", stage == GFX_VERTEX ? 'v' : 'f', slot, id_of(t->texture),
                  t->sampler.linear ? " linear" : "", t->sampler.repeat ? " repeat" : "");
      }
  write_log(r, "\n");
}

static void *op_readback_request(void *ctx, void *texture, uint32_t width, uint32_t height) {
  recording *r = ctx;
  PROMISE(r->in_frame && !r->in_pass && width && height);
  if (fails(r, "readback_request")) return NULL;
  rec_object *o = object_new(r, "readback", 0, width * height * 4);
  write_log(r, "readback_request #%d of #%d\n", o->id, id_of(texture));
  return o;
}

static const uint8_t *op_readback_poll(void *ctx, void *readback) {
  const recording *r = ctx;
  return r->in_frame ? NULL : ((rec_object *)readback)->memory; // Arrives once the frame has ended.
}

static void op_readback_release(void *ctx, void *readback) {
  object_free(ctx, readback, "readback");
}

static void op_wait_idle(void *ctx) {
  recording *r = ctx;
  PROMISE(!r->in_frame && !r->lost);
  write_log(r, "wait_idle\n");
}

const gfx_ops recording_ops = {
    .destroy = op_destroy,
    .get_caps = op_get_caps,
    .window_flags = op_window_flags,
    .window_attach = op_window_attach,
    .window_detach = op_window_detach,
    .window_acquire = op_window_acquire,
    .buffer_create = op_buffer_create,
    .buffer_destroy = op_buffer_destroy,
    .buffer_write = op_buffer_write,
    .texture_create = op_texture_create,
    .texture_destroy = op_texture_destroy,
    .texture_write = op_texture_write,
    .shader_create = op_shader_create,
    .shader_destroy = op_shader_destroy,
    .pipeline_create = op_pipeline_create,
    .pipeline_destroy = op_pipeline_destroy,
    .stream_create = op_stream_create,
    .stream_destroy = op_stream_destroy,
    .stream_map = op_stream_map,
    .stream_flush = op_stream_flush,
    .frame_begin = op_frame_begin,
    .frame_end = op_frame_end,
    .pass_begin = op_pass_begin,
    .pass_end = op_pass_end,
    .viewport = op_viewport,
    .scissor = op_scissor,
    .uniforms = op_uniforms,
    .draw = op_draw,
    .readback_request = op_readback_request,
    .readback_poll = op_readback_poll,
    .readback_release = op_readback_release,
    .wait_idle = op_wait_idle,
};

static void *count_alloc(void *user, void *ptr, size_t old_size, size_t new_size) {
  (void)old_size;
  if (!new_size) {
    free(ptr);
    return NULL;
  }
  ((recording *)user)->allocations++;
  return realloc(ptr, new_size);
}

static void take_diag(void *user, const spfx_diag *diag) {
  recording *r = user;
  r->diag_count++;
  r->diag_hint = diag->hint != NULL;
  snprintf(r->diag_code, sizeof r->diag_code, "%s", diag->code);
  snprintf(r->diag_message, sizeof r->diag_message, "%s", diag->message);
}

void recording_init(recording *r) {
  *r = (recording){.window_width = 640,
                   .window_height = 480,
                   .caps = {.backend = GFX_SDL,
                            .shader_target = SPFX_SHADER_TARGET_GLSL410, // Every desktop build has it.
                            .max_texture_size = 4096,
                            .max_texture_layers = 256,
                            .hdr_target = true,
                            .samples = 4,
                            .device_name = "recording"}};
}

gfx_device *recording_start(recording *r) {
  r->gfx = gfx_create_with(
      &(gfx_desc){.backend = r->caps.backend, .allocator = {count_alloc, r}, .diag = {take_diag, r}},
      &recording_ops, r);
  recording_clear(r);
  return r->gfx;
}

gfx_device *recording_open(recording *r) {
  recording_init(r);
  return recording_start(r);
}

void recording_close(recording *r) {
  gfx_destroy(r->gfx);
  r->gfx = NULL;
  CHECK_INT(r->live_objects, 0);
}

void recording_clear(recording *r) {
  r->log[0] = 0;
  r->log_used = 0;
  r->diag_count = r->allocations = 0;
  r->diag_code[0] = r->diag_message[0] = 0;
  r->diag_hint = false;
}

int recording_count(const recording *r, const char *text) {
  int count = 0;
  for (const char *at = r->log; (at = strstr(at, text)); at += strlen(text)) count++;
  return count;
}
