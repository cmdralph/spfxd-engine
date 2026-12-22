// Small vector, rotation and matrix helpers. Angles are degrees.
#ifndef SPFX_MATH_H
#define SPFX_MATH_H

#include <math.h>
#include <spfx/base.h>

#define SPFX_DEG_TO_RAD 0.017453292519943295f
#define SPFX_RAD_TO_DEG 57.29577951308232f

#define SPFX_VEC2(x, y)    ((spfx_vec2){(x), (y)})
#define SPFX_VEC3(x, y, z) ((spfx_vec3){(x), (y), (z)})

static inline float spfx_min(float a, float b) {
  return a < b ? a : b;
}
static inline float spfx_max(float a, float b) {
  return a > b ? a : b;
}
static inline float spfx_clamp(float v, float lo, float hi) {
  return v < lo ? lo : v > hi ? hi : v;
}
static inline float spfx_lerp(float a, float b, float t) {
  return a + (b - a) * t;
}

// Moves a towards b by at most step, without overshooting.
static inline float spfx_approach(float a, float b, float step) {
  return a < b ? spfx_min(a + step, b) : spfx_max(a - step, b);
}

static inline spfx_vec2 spfx_vec2_add(spfx_vec2 a, spfx_vec2 b) {
  return SPFX_VEC2(a.x + b.x, a.y + b.y);
}
static inline spfx_vec2 spfx_vec2_sub(spfx_vec2 a, spfx_vec2 b) {
  return SPFX_VEC2(a.x - b.x, a.y - b.y);
}
static inline spfx_vec2 spfx_vec2_scale(spfx_vec2 a, float s) {
  return SPFX_VEC2(a.x * s, a.y * s);
}
static inline float spfx_vec2_dot(spfx_vec2 a, spfx_vec2 b) {
  return a.x * b.x + a.y * b.y;
}
static inline float spfx_vec2_length(spfx_vec2 a) {
  return sqrtf(spfx_vec2_dot(a, a));
}

// The same direction with length 1. A zero vector stays zero.
static inline spfx_vec2 spfx_vec2_normalize(spfx_vec2 a) {
  float len = spfx_vec2_length(a);
  return len > 0.0f ? spfx_vec2_scale(a, 1.0f / len) : a;
}

static inline spfx_vec3 spfx_vec3_add(spfx_vec3 a, spfx_vec3 b) {
  return SPFX_VEC3(a.x + b.x, a.y + b.y, a.z + b.z);
}
static inline spfx_vec3 spfx_vec3_sub(spfx_vec3 a, spfx_vec3 b) {
  return SPFX_VEC3(a.x - b.x, a.y - b.y, a.z - b.z);
}
static inline spfx_vec3 spfx_vec3_mul(spfx_vec3 a, spfx_vec3 b) {
  return SPFX_VEC3(a.x * b.x, a.y * b.y, a.z * b.z);
}
static inline spfx_vec3 spfx_vec3_scale(spfx_vec3 a, float s) {
  return SPFX_VEC3(a.x * s, a.y * s, a.z * s);
}
static inline float spfx_vec3_dot(spfx_vec3 a, spfx_vec3 b) {
  return a.x * b.x + a.y * b.y + a.z * b.z;
}
static inline float spfx_vec3_length(spfx_vec3 a) {
  return sqrtf(spfx_vec3_dot(a, a));
}
static inline float spfx_vec3_distance(spfx_vec3 a, spfx_vec3 b) {
  return spfx_vec3_length(spfx_vec3_sub(a, b));
}
static inline spfx_vec3 spfx_vec3_cross(spfx_vec3 a, spfx_vec3 b) {
  return SPFX_VEC3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
static inline spfx_vec3 spfx_vec3_lerp(spfx_vec3 a, spfx_vec3 b, float t) {
  return SPFX_VEC3(spfx_lerp(a.x, b.x, t), spfx_lerp(a.y, b.y, t), spfx_lerp(a.z, b.z, t));
}

// The same direction with length 1. A zero vector stays zero.
static inline spfx_vec3 spfx_vec3_normalize(spfx_vec3 a) {
  float len = spfx_vec3_length(a);
  return len > 0.0f ? spfx_vec3_scale(a, 1.0f / len) : a;
}

// Turns the all-zero rotation into "no rotation" and gives anything else length 1.
static inline spfx_quat spfx_quat_normalize(spfx_quat q) {
  float len = sqrtf(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
  if (!(len > 0.0f)) return (spfx_quat){0, 0, 0, 1};
  return (spfx_quat){q.x / len, q.y / len, q.z / len, q.w / len};
}

// The rotation that applies b first and then a.
static inline spfx_quat spfx_quat_mul(spfx_quat a, spfx_quat b) {
  // All zeroes is "no rotation", not something that erases the other one.
  if (a.x == 0.0f && a.y == 0.0f && a.z == 0.0f && a.w == 0.0f) return b;
  if (b.x == 0.0f && b.y == 0.0f && b.z == 0.0f && b.w == 0.0f) return a;
  return (spfx_quat){
      a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
      a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

static inline spfx_vec3 spfx_quat_rotate(spfx_quat q, spfx_vec3 v) {
  spfx_vec3 u = {q.x, q.y, q.z};
  spfx_vec3 t = spfx_vec3_scale(spfx_vec3_cross(u, v), 2.0f);
  return spfx_vec3_add(v, spfx_vec3_add(spfx_vec3_scale(t, q.w), spfx_vec3_cross(u, t)));
}

// A turn of some degrees around an axis, counter-clockwise when the axis points at you.
SPFX_API spfx_quat spfx_quat_from_axis(spfx_vec3 axis, float degrees);

// The rotation for angles as the inspector shows them: around Y first, then X, then Z, each on the axes the
// previous turn left behind.
SPFX_API spfx_quat spfx_quat_from_euler(spfx_vec3 degrees);

// The angles spfx_quat_from_euler would need. X stays within -90 to 90; where that leaves Y and Z ambiguous
// (looking straight up or down), Z is 0.
SPFX_API spfx_vec3 spfx_quat_to_euler(spfx_quat q);

// The shortest smooth blend between two rotations.
SPFX_API spfx_quat spfx_quat_slerp(spfx_quat a, spfx_quat b, float t);

SPFX_API spfx_mat4 spfx_mat4_identity(void);
SPFX_API spfx_mat4 spfx_mat4_mul(const spfx_mat4 *a, const spfx_mat4 *b);
SPFX_API spfx_mat4 spfx_mat4_from_trs(spfx_vec3 translation, spfx_quat rotation, spfx_vec3 scale);

// Splits a matrix into translation, rotation and scale. Shear is lost. Mirroring shows up as a negative X
// scale.
SPFX_API void spfx_mat4_to_trs(const spfx_mat4 *m, spfx_vec3 *translation, spfx_quat *rotation,
                               spfx_vec3 *scale);

// The inverse. A matrix that has none gives the identity and returns false.
SPFX_API bool spfx_mat4_inverse(const spfx_mat4 *m, spfx_mat4 *out);

SPFX_API spfx_vec3 spfx_mat4_transform_point(const spfx_mat4 *m, spfx_vec3 p);
SPFX_API spfx_vec3 spfx_mat4_transform_vector(const spfx_mat4 *m, spfx_vec3 v);

// Projections with depth from 0 (near) to 1 (far), looking down -Z.
SPFX_API spfx_mat4 spfx_mat4_perspective(float vertical_fov_degrees, float aspect, float near_z, float far_z);
SPFX_API spfx_mat4 spfx_mat4_orthographic(float left, float right, float bottom, float top, float near_z,
                                          float far_z);

#endif
