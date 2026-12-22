// The payloads of cooked images, meshes, materials and project settings (spfx/blob.h). Tools write them, the
// assets and app modules read them.
//
// Little-endian. Offsets count from the start of the payload. Everything is hostile input: every size,
// offset, count, enum and string is checked before use, and records are read with memcpy.
#ifndef SPFX_ASSET_FORMAT_H
#define SPFX_ASSET_FORMAT_H

#include <spfx/base.h>
#include <spfx/mesh_format.h>

#ifdef __cplusplus
extern "C" {
#endif

// spfx_blob_header.layout of each payload: a runtime with another value refuses the blob.
#define SPFX_TEXTURE_LAYOUT  0x0000000100000001ull
#define SPFX_MESH_LAYOUT     0x0000000200000001ull
#define SPFX_MATERIAL_LAYOUT 0x0000000300000001ull
#define SPFX_SETTINGS_LAYOUT 0x0000000400000001ull
#define SPFX_SCENE_LAYOUT    0x0000000500000001ull // the payload is what spfx_cook returns

// ---- Images ----

#define SPFX_TEXTURE_MAX_SIDE 16384u

enum {
  SPFX_TEXTURE_SHARP = 1 << 0,  // Pixel art: sampled without blur when a sprite says "automatic".
  SPFX_TEXTURE_LINEAR = 1 << 1, // Numbers rather than colours: no sRGB decoding.
  SPFX_TEXTURE_REPEAT = 1 << 2
};

// Then width * height * 4 bytes: RGBA8, straight alpha, top row first, no gaps. Colour has been bled into
// fully transparent pixels.
typedef struct spfx_texture_payload {
  uint32_t width, height;
  uint32_t flags;
  uint32_t zero;
} spfx_texture_payload;

// ---- Meshes ----

#define SPFX_MESH_MAX_PARTS 256u

// Vertices are spfx_mesh_vertex. Indices are 16-bit if there are at most 65,536 vertices, else 32-bit.
typedef struct spfx_mesh_payload {
  uint32_t vertex_count, index_count, part_count, zero;
  uint32_t parts_offset, vertices_offset, indices_offset, zero2;
  float min[3], max[3];
} spfx_mesh_payload;

typedef struct spfx_mesh_part { // One material's triangles.
  uint32_t first_index, index_count;
  spfx_id material; // Zero: the default one.
} spfx_mesh_part;

// ---- Materials ----

enum {
  SPFX_MATERIAL_DOUBLE_SIDED = 1 << 0,
  SPFX_MATERIAL_CUTOUT = 1 << 1 // Pixels under half opacity are left out.
};

typedef struct spfx_material_payload {
  spfx_id image; // Zero: none.
  spfx_color color, emissive;
  float roughness, metallic;
  uint32_t flags, zero;
} spfx_material_payload;

// ---- Project settings ----

#define SPFX_SETTINGS_MAX_ACTIONS  1024u
#define SPFX_SETTINGS_MAX_BINDINGS 8192u

// Strings are offsets into the string table, which starts with a NUL so that 0 is "".
typedef struct spfx_settings_payload {
  uint32_t name; // String.
  uint32_t window_width, window_height;
  uint32_t tick_rate; // Ticks per second.
  float pixels_per_unit;
  uint32_t zero;
  spfx_id start_scene;
  uint32_t action_count, actions_offset;
  uint32_t binding_count, bindings_offset;
  uint32_t strings_size, strings_offset;
} spfx_settings_payload;

typedef struct spfx_settings_action {
  uint32_t name; // String.
  uint32_t first_binding, binding_count, zero;
} spfx_settings_action;

typedef enum spfx_binding_kind {
  SPFX_BIND_NONE = 0,
  SPFX_BIND_KEY,        // spfx_key
  SPFX_BIND_BUTTON,     // spfx_button
  SPFX_BIND_PAD_BUTTON, // spfx_pad_button
  SPFX_BIND_PAD_AXIS    // spfx_pad_axis, in the direction of `sign`
} spfx_binding_kind;

typedef struct spfx_settings_binding {
  uint8_t kind; // spfx_binding_kind
  int8_t sign;  // PAD_AXIS: 1 or -1. Else 0.
  uint16_t code;
} spfx_settings_binding;

SPFX_STATIC_ASSERT(sizeof(spfx_texture_payload) == 16, "spfx_texture_payload layout");
SPFX_STATIC_ASSERT(sizeof(spfx_mesh_payload) == 56, "spfx_mesh_payload layout");
SPFX_STATIC_ASSERT(sizeof(spfx_mesh_part) == 16, "spfx_mesh_part layout");
SPFX_STATIC_ASSERT(sizeof(spfx_material_payload) == 56, "spfx_material_payload layout");
SPFX_STATIC_ASSERT(sizeof(spfx_settings_payload) == 56, "spfx_settings_payload layout");
SPFX_STATIC_ASSERT(sizeof(spfx_settings_action) == 16, "spfx_settings_action layout");
SPFX_STATIC_ASSERT(sizeof(spfx_settings_binding) == 4, "spfx_settings_binding layout");

#ifdef __cplusplus
}
#endif
#endif
