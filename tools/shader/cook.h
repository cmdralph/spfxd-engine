// Turns one Slang shader into a container (spfx/shader_format.h) with every variant in every language asked
// for.
//
//   source -> Slang (SPIR-V per stage) -> shd_reflect (rules, resources) -> shd_bind (slots, patched into the
//   SPIR-V) -> shd_cross (Metal and OpenGL source) -> container
//
// The same input gives the same bytes on every machine: nothing in a container depends on a path, a time or
// an address.
#ifndef SHD_COOK_H
#define SHD_COOK_H

#include <spfx/shader_format.h>

#include "shader/slang.h"

// Every shader names its entry points like this.
#define SHD_VERTEX_ENTRY   "vertex_main"
#define SHD_FRAGMENT_ENTRY "fragment_main"

typedef struct shd_variant {
  spfx_shader_geometry geometry;
  spfx_shader_pass pass;
  uint32_t flags; // SPFX_SHADER_VARIANT_*. CUTOUT compiles the shader with the macro SPFX_CUTOUT set to 1.
} shd_variant;

typedef struct shd_cook_desc {
  const char *path; // Shown in messages; imports are looked up beside it.
  spfx_str source;
  const shd_variant *variants;
  int variant_count;
  uint32_t targets;  // One bit per language: 1u << SPFX_SHADER_TARGET_*.
  shd_reader reader; // Its text must stay valid until the cook ends.
  spfx_diag_sink diag;
} shd_cook_desc;

typedef struct shd_cooked {
  uint8_t *bytes;
  size_t size;
  char **files; // The shader and every file it read, for hot reload.
  int file_count;
} shd_cooked;

// Cooks one shader. On failure, reports what's wrong at the author's line and leaves the result empty.
bool shd_cook(shd_slang *slang, spfx_allocator a, const shd_cook_desc *desc, shd_cooked *out);
void shd_cooked_free(spfx_allocator a, shd_cooked *cooked);

// ---- The steps, separate so that they can be tested alone ----

// The files of one shader, for pointing at the line that is to blame. The first is the shader itself.
typedef struct shd_source {
  char *path;
  spfx_str text;
} shd_source;

typedef struct shd_sources {
  BAS_ARRAY(shd_source) files;
  spfx_diag_sink diag;
} shd_sources;

// Reports an error at the first of `words` found in the sources, which are identifiers separated by spaces or
// dots. A word that ends in * matches every identifier that starts like it.
void shd_refuse(const shd_sources *sources, const char *words, const char *hint, const char *format, ...)
    SPFX_PRINTF(4, 5);

typedef enum shd_scalar { SHD_FLOAT = 0, SHD_INT, SHD_UINT } shd_scalar;

// A vertex attribute, a value passed between the stages, or a colour output.
typedef struct shd_varying {
  const char *name;
  uint32_t location;
  uint32_t locations; // More than one for arrays and matrices.
  shd_scalar scalar;
  uint32_t components;
} shd_varying;

typedef struct shd_member {
  const char *name;
  uint32_t offset;
} shd_member;

// A constant buffer or an image with its sampler.
typedef struct shd_resource {
  const char *name;
  uint32_t declared_set, declared_binding; // Slang numbers resources in the order they are declared.
  uint32_t set_word, binding_word;         // Where the SPIR-V holds these numbers.
  uint32_t slot;                           // Set by shd_bind.
  uint32_t bytes;                          // Constant buffers.
  shd_member *members;                     // Constant buffers.
  int member_count;
  spfx_shader_texture_kind kind; // Images.
} shd_resource;

// One stage of one variant. All memory belongs to the arena given to shd_reflect.
typedef struct shd_unit {
  shd_stage stage;
  uint32_t *code;
  size_t words;
  shd_resource *blocks, *images;
  int block_count, image_count;
  shd_varying *inputs, *outputs;
  int input_count, output_count;
} shd_unit;

// Reads what a stage uses and refuses what some graphics system can't do. `unit` comes with its stage and
// code.
bool shd_reflect(bas_arena *arena, const shd_sources *sources, shd_unit *unit);
// Gives every resource its slot and writes SDL's set and binding numbers into the code. A resource has the
// same slot in all units: constant buffers across stages, images within a stage. One that no unit uses takes
// none.
bool shd_bind(bas_arena *arena, const shd_sources *sources, shd_unit *units, int count);
// Translates a bound unit to source code. Returns NULL and reports why if that fails.
const char *shd_cross(bas_arena *arena, const shd_sources *sources, const shd_unit *unit,
                      spfx_shader_target target);

#endif
