// What the files of the shared graphics core know of each other. Backends don't include this.
//   gfx.c            device, windows, frames, streams, readback
//   gfx_resources.c  records and handles; buffers, textures, shaders, pipelines
//   gfx_draw.c       passes, bindings, draws
#ifndef GFX_INTERNAL_H
#define GFX_INTERNAL_H

#include "gfx/gfx_backend.h"

typedef enum gfx_kind {
  GFX_KIND_BUFFER,
  GFX_KIND_TEXTURE,
  GFX_KIND_SHADER,
  GFX_KIND_PIPELINE,
  GFX_KIND_READBACK,
  GFX_KIND_COUNT
} gfx_kind;

// Starts every record. The name outlives the resource until its slot is used again, so that a message about a
// dead handle can still name it.
typedef struct gfx_record {
  void *object;
  char *name; // NULL if it has none.
} gfx_record;

typedef struct gfx_buffer_record {
  gfx_record base;
  uint32_t bytes; // As asked for. The backend's buffer is rounded up to 4.
  bool index;
  bool stream;
} gfx_buffer_record;

typedef struct gfx_texture_record {
  gfx_record base;
  gfx_texture_desc desc;
  bool window;
} gfx_texture_record;

// What a draw checks about a shader's stages, indexed by gfx_stage.
typedef struct gfx_shader_textures {
  uint8_t count[2];
  uint8_t kinds[2][SPFX_SHADER_MAX_TEXTURES];
} gfx_shader_textures;

typedef struct gfx_shader_record {
  gfx_record base;
  bool has_fragment;
  gfx_shader_textures textures;
} gfx_shader_record;

typedef struct gfx_pipeline_record {
  gfx_record base;
  gfx_pipeline_desc desc;
  gfx_shader_textures textures; // A copy, because the shader may be destroyed first.
  bool reads[2];                // Which vertex buffers the attributes read.
} gfx_pipeline_record;

typedef struct gfx_readback_record {
  gfx_record base;
  uint32_t width, height;
} gfx_readback_record;

typedef struct gfx_table {
  bas_slots slots;
  uint8_t *items;
  int capacity;
  size_t item_size;
} gfx_table;

typedef struct gfx_window {
  SDL_Window *window;
  void *object;
  bool vsync;
  bool acquired;  // Asked for in this frame, with or without success.
  uint64_t image; // This frame's image, or zero.
} gfx_window;

typedef struct gfx_stream_state {
  void *object;
  uint64_t handle; // New in every frame, so a slice kept from an earlier one is dead.
  uint32_t capacity;
  uint32_t used, flushed;
  uint32_t outgrown; // Bytes this frame put into smaller streams before.
  uint8_t *mapped;   // NULL until written to, and again after a flush.
} gfx_stream_state;

typedef struct gfx_doomed {
  gfx_kind kind;
  void *object;
} gfx_doomed;

typedef struct gfx_retired {
  uint64_t handle;
  void *object;
} gfx_retired;

typedef enum gfx_pass_state {
  GFX_PASS_NONE = 0,
  GFX_PASS_OPEN,
  GFX_PASS_REFUSED // Began with a mistake, which was reported: everything until its end is skipped quietly.
} gfx_pass_state;

typedef struct gfx_area {
  int32_t x, y;
  uint32_t width, height;
} gfx_area;

#define GFX_BIND_PIPELINE 1u
#define GFX_BIND_INDICES  2u
#define GFX_BIND_VERTICES 4u // Shifted by the buffer number.

struct gfx_device {
  const gfx_ops *ops;
  void *ctx;
  spfx_allocator allocator;
  spfx_diag_sink diag;
  gfx_caps caps;
  uint64_t thread;
  bool lost, in_frame;
  gfx_table tables[GFX_KIND_COUNT];
  bas_map reported; // Hashes of the mistakes that were reported.
  BAS_ARRAY(gfx_window) windows;
  gfx_stream_state streams[2];    // Vertices and instances, indices.
  BAS_ARRAY(gfx_retired) retired; // Streams outgrown in this frame.
  BAS_ARRAY(gfx_doomed) doomed;   // Destroyed inside the open pass.
  gfx_stats counting, finished;

  // The open pass.
  gfx_pass_state pass;
  gfx_texture color, depth, resolve;
  gfx_format color_format, depth_format;
  uint32_t samples;
  uint32_t width, height;
  gfx_area viewport, scissor; // What the backend was last told.
  bool viewport_empty, scissor_empty;
  gfx_draw_state state;
  bool texture_is_array[2][SPFX_SHADER_MAX_TEXTURES]; // Shape of what is bound.
  uint32_t pipeline;                                  // Index of its record.
  uint32_t bound, refused;                            // GFX_BIND_*
  uint32_t vertex_bytes[2];                           // From the bound offset to the end of the buffer.
  uint32_t index_bytes;
};

typedef struct gfx_label_text {
  char text[96];
} gfx_label_text;

// False once the device is lost. The first line of every public call.
bool gfx_usable(const gfx_device *gfx);
// Files a diagnostic, once for each code and subject. Always returns false.
bool gfx_refuse(gfx_device *gfx, const char *code, uint64_t subject, const char *hint, const char *format,
                ...) SPFX_PRINTF(5, 6);
uint64_t gfx_subject(const char *name); // For what has no handle yet.
// Such as: The texture "hero"
gfx_label_text gfx_label(gfx_kind kind, const char *name);
// Why the backend's last call failed.
const char *gfx_reason(void);

void gfx_tables_init(gfx_device *gfx);
// Destroys every object that is still alive.
void gfx_tables_free(gfx_device *gfx);
// Returns a new record, cleared but for its object and name.
void *gfx_record_add(gfx_device *gfx, gfx_kind kind, void *object, const char *name, uint64_t *handle);
// NULL, after a diagnostic, if the handle is zero or dead. The pointer is valid until a record is added.
void *gfx_record_find(gfx_device *gfx, gfx_kind kind, uint64_t handle);
void *gfx_record_at(const gfx_device *gfx, gfx_kind kind, uint32_t index);
void gfx_record_remove(gfx_device *gfx, gfx_kind kind, uint64_t handle);
// Destroys a resource for the caller: ignores zero, reports a dead handle and waits for the end of a pass.
void gfx_resource_destroy(gfx_device *gfx, gfx_kind kind, uint64_t handle);

// Before a pass begins, and before the frame ends.
void gfx_streams_flush(gfx_device *gfx);
// Forgets a destroyed object that is bound in the open pass.
void gfx_unbind(gfx_device *gfx, const void *object);
// Destroys what was given up during the pass.
void gfx_doomed_destroy(gfx_device *gfx);

#endif
