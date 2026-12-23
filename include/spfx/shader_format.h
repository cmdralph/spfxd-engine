// The compiled shader container ("SPXS"), written by the shader cooker (tools/shader) and read by libspfx.
// Public only because tools use libspfx through public headers alone. Games never touch it.
//
// Little-endian, naturally aligned. Offsets count from the start of the container. Strings are NUL-terminated
// UTF-8 inside the string table. The reader treats every byte as hostile: offsets, counts, enum values and
// terminators are checked before use, unknown versions are refused and the parser is fuzzed.
//
// Trust: a player loads containers only from its own export. The editor and tools never load a container
// found in a project folder; they cook from source.
//
// Layout: header, variant table, stage table, parameter table, string table, code.
#ifndef SPFX_SHADER_FORMAT_H
#define SPFX_SHADER_FORMAT_H

#include <stdint.h>

#define SPFX_SHADER_MAGIC             0x53585053u // The bytes 'S', 'P', 'X', 'S'.
#define SPFX_SHADER_VERSION           1u
#define SPFX_SHADER_MAX_BYTES         (4u << 20)
#define SPFX_SHADER_MAX_UNIFORM_BYTES 4096u // SDL's Vulkan backend gives 4 KB per slot.
#define SPFX_SHADER_UNIFORM_SLOTS     4u
#define SPFX_SHADER_MAX_TEXTURES      16u // Per stage.
#define SPFX_SHADER_MAX_VARIANTS      16u
#define SPFX_SHADER_MAX_STAGES        128u
#define SPFX_SHADER_MAX_PARAMS        64u
#define SPFX_SHADER_NO_STAGE          0xFFFFu // A variant without a fragment stage (depth only).

// Binding slots. Shader authors never write a binding: the cooker assigns them and patches the SPIR-V. The
// names below are reserved and have fixed slots. A material's other images follow from SPFX_TEX_USER in the
// order they are declared; in engine and UI shaders other resources take the lowest free slots in that order.
#define SPFX_SLOT_FRAME    0u // ConstantBuffer spfx_frame
#define SPFX_SLOT_PASS     1u // ConstantBuffer spfx_pass
#define SPFX_SLOT_MATERIAL 2u // ConstantBuffer spfx_material
#define SPFX_SLOT_PARAMS   3u // ConstantBuffer spfx_params: the material author's struct
#define SPFX_TEX_ALBEDO    0u // Fragment: spfx_albedo
#define SPFX_TEX_NORMAL    1u // Fragment: spfx_normal
#define SPFX_TEX_LIGHTS    2u // Fragment: spfx_lights
#define SPFX_TEX_SHADOWS   3u // Fragment: spfx_shadows
#define SPFX_TEX_USER      4u // Fragment: the material author's images.
#define SPFX_VTEX_BONES    0u // Vertex: spfx_bones
// OpenGL drops binding numbers, so the cooker renames: uniform block "spfx_u<slot>", vertex sampler
// "spfx_v<slot>", fragment sampler "spfx_f<slot>", varying "spfx_io<location>".

typedef enum spfx_shader_target {
  SPFX_SHADER_TARGET_NONE = 0,
  SPFX_SHADER_TARGET_SPIRV,   // SPIR-V 1.0 for SDL GPU on Vulkan. Entry point "main".
  SPFX_SHADER_TARGET_MSL,     // Metal source for SDL GPU. Entry point "main0".
  SPFX_SHADER_TARGET_GLSL410, // OpenGL 4.1 core.
  SPFX_SHADER_TARGET_ESSL300  // OpenGL ES 3.0 and WebGL 2.
} spfx_shader_target;

typedef enum spfx_shader_stage_kind {
  SPFX_SHADER_STAGE_NONE = 0,
  SPFX_SHADER_STAGE_VERTEX,
  SPFX_SHADER_STAGE_FRAGMENT
} spfx_shader_stage_kind;

typedef enum spfx_shader_kind {
  SPFX_SHADER_KIND_ENGINE = 0, // A built-in pass.
  SPFX_SHADER_KIND_MATERIAL    // A surface function wrapped by the engine's templates.
} spfx_shader_kind;

// Which vertex layout feeds a variant. The layouts are fixed by the engine, so there is no attribute table.
typedef enum spfx_shader_geometry {
  SPFX_SHADER_GEOMETRY_CUSTOM = 0, // Engine shaders: composite, UI, tests.
  SPFX_SHADER_GEOMETRY_SPRITE,
  SPFX_SHADER_GEOMETRY_MESH,
  SPFX_SHADER_GEOMETRY_SKINNED
} spfx_shader_geometry;

typedef enum spfx_shader_pass {
  SPFX_SHADER_PASS_COLOR = 0, // 2D layers and the 3D scene share it.
  SPFX_SHADER_PASS_SHADOW     // Depth only.
} spfx_shader_pass;

#define SPFX_SHADER_VARIANT_CUTOUT 1u // The fragment stage discards below the cutout threshold.

typedef enum spfx_shader_texture_kind {
  SPFX_SHADER_TEXTURE_UNUSED = 0,
  SPFX_SHADER_TEXTURE_2D,
  SPFX_SHADER_TEXTURE_2D_ARRAY,
  SPFX_SHADER_TEXTURE_2D_SHADOW // A depth texture with a comparison sampler.
} spfx_shader_texture_kind;

typedef enum spfx_shader_param_type {
  SPFX_SHADER_PARAM_NONE = 0,
  SPFX_SHADER_PARAM_FLOAT,
  SPFX_SHADER_PARAM_FLOAT2,
  SPFX_SHADER_PARAM_FLOAT3,
  SPFX_SHADER_PARAM_FLOAT4,
  SPFX_SHADER_PARAM_INT,   // Also bool.
  SPFX_SHADER_PARAM_COLOR, // A float4: set in sRGB, stored linear.
  SPFX_SHADER_PARAM_IMAGE
} spfx_shader_param_type;

typedef struct spfx_shader_header { // 56 bytes.
  uint32_t magic;
  uint32_t version;
  uint32_t total_bytes;
  uint32_t kind; // spfx_shader_kind
  uint32_t variant_count, variant_offset;
  uint32_t stage_count, stage_offset;
  uint32_t param_count, param_offset;
  uint32_t string_bytes, string_offset;
  uint32_t params_block_bytes; // Size of spfx_params, or 0.
  uint32_t reserved;           // 0
} spfx_shader_header;

typedef struct spfx_shader_variant { // 8 bytes.
  uint8_t geometry;                  // spfx_shader_geometry
  uint8_t pass;                      // spfx_shader_pass
  uint8_t flags;                     // SPFX_SHADER_VARIANT_*
  uint8_t reserved;                  // 0
  uint16_t vertex;                   // Stage id.
  uint16_t fragment;                 // Stage id, or SPFX_SHADER_NO_STAGE.
} spfx_shader_variant;

// One stage in one language. Entries with the same id are the same stage in other languages.
typedef struct spfx_shader_stage { // 32 bytes.
  uint16_t id;
  uint8_t stage;                                   // spfx_shader_stage_kind
  uint8_t target;                                  // spfx_shader_target
  uint8_t uniform_count;                           // Highest used slot + 1.
  uint8_t texture_count;                           // Highest used slot + 1.
  uint16_t reserved;                               // 0
  uint8_t texture_kinds[SPFX_SHADER_MAX_TEXTURES]; // spfx_shader_texture_kind
  uint32_t code_offset;
  uint32_t code_bytes; // Source languages include the terminating zero.
} spfx_shader_stage;

typedef struct spfx_shader_param { // 32 bytes.
  uint32_t name;                   // Offset into the string table.
  uint16_t type;                   // spfx_shader_param_type
  uint16_t location;               // Byte offset in spfx_params, or the texture slot of an image.
  float value[4];                  // Default.
  float minimum, maximum;          // Inspector slider. Both 0 is unbounded.
} spfx_shader_param;

#endif
