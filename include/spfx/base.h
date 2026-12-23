// Types every part of the engine shares: numbers, colours, handles, memory and diagnostics.
#ifndef SPFX_BASE_H
#define SPFX_BASE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__GNUC__) || defined(__clang__)
#define SPFX_API          __attribute__((visibility("default")))
#define SPFX_PRINTF(f, a) __attribute__((format(printf, f, a)))
#else
#define SPFX_API
#define SPFX_PRINTF(f, a)
#endif

#ifdef __cplusplus
#define SPFX_STATIC_ASSERT(condition, message) static_assert(condition, message)
#else
#define SPFX_STATIC_ASSERT(condition, message) _Static_assert(condition, message)
#endif

#define SPFX_VERSION_MAJOR 0
#define SPFX_VERSION_MINOR 1
#define SPFX_VERSION_PATCH 0

typedef struct spfx_vec2 {
  float x, y;
} spfx_vec2;
typedef struct spfx_vec3 {
  float x, y, z;
} spfx_vec3;
typedef struct spfx_vec4 {
  float x, y, z, w;
} spfx_vec4;

// A rotation. All zeroes counts as "no rotation", so zeroed structs are valid.
typedef struct spfx_quat {
  float x, y, z, w;
} spfx_quat;

// Column-major: m[column * 4 + row]. Transforms a column vector, so a * b applies b first.
typedef struct spfx_mat4 {
  float m[16];
} spfx_mat4;

// A rectangle from its lowest corner. In the world +Y is up, in windows and images +Y is down.
typedef struct spfx_rect {
  float x, y, w, h;
} spfx_rect;

// An sRGB colour with straight alpha, as a colour picker shows it, from 0 to 1.
typedef struct spfx_color {
  float r, g, b, a;
} spfx_color;

// An opaque colour from a hexadecimal number: SPFX_RGB(0xff8800).
#define SPFX_RGB(hex)                                                                                        \
  ((spfx_color){(float)(((hex) >> 16) & 0xff) / 255.0f, (float)(((hex) >> 8) & 0xff) / 255.0f,               \
                (float)((hex) & 0xff) / 255.0f, 1.0f})

// Text that needn't end in a NUL. Always UTF-8.
typedef struct spfx_str {
  const char *ptr;
  size_t len;
} spfx_str;
#define SPFX_STR(literal) ((spfx_str){"" literal, sizeof(literal) - 1})

typedef struct spfx_bytes {
  const void *ptr;
  size_t len;
} spfx_bytes;

// The permanent name of an asset or of an object inside a project file. It survives moves and renames.
typedef struct spfx_id {
  uint64_t value;
} spfx_id;

// A thing in a world. Zero is no entity. A handle to a destroyed entity never points at a newer one.
typedef struct spfx_entity {
  uint64_t id;
} spfx_entity;

// A picture the graphics card holds. Zero is none.
typedef struct spfx_texture {
  uint64_t id;
} spfx_texture;

// Where memory comes from. Called with ptr NULL to allocate, new_size 0 to free, and both to resize. Blocks
// are aligned to 16 bytes. Returning NULL for a non-zero new_size means out of memory.
typedef struct spfx_allocator {
  void *(*fn)(void *user, void *ptr, size_t old_size, size_t new_size);
  void *user;
} spfx_allocator;

typedef enum spfx_severity { SPFX_ERROR = 0, SPFX_WARNING, SPFX_NOTE } spfx_severity;

// One problem, told in plain English together with where it is and what to do about it. The strings are valid
// only during the call that delivers it.
typedef struct spfx_diag {
  spfx_severity severity;
  const char *code;    // Stable name for searches and tests, such as "script.unknown-field".
  const char *message; // What went wrong, in one sentence.
  const char *hint;    // What to do about it, or NULL.
  const char *path;    // The project file responsible, or NULL.
  spfx_id asset;       // The asset responsible, or none.
  spfx_id object;      // The object in that asset: an entity, a sheet row. Or none.
  spfx_entity entity;  // The running entity, or none.
  int line, column;    // Counted from 1. Zero when there is no line.
} spfx_diag;

typedef struct spfx_diag_sink {
  void (*fn)(void *user, const spfx_diag *diag);
  void *user;
} spfx_diag_sink;

#ifdef __cplusplus
}
#endif
#endif
