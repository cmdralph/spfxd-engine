#include <spfx/math.h>

spfx_quat spfx_quat_from_axis(spfx_vec3 axis, float degrees) {
  axis = spfx_vec3_normalize(axis);
  float half = degrees * SPFX_DEG_TO_RAD * 0.5f;
  float s = sinf(half);
  return (spfx_quat){axis.x * s, axis.y * s, axis.z * s, cosf(half)};
}

spfx_quat spfx_quat_from_euler(spfx_vec3 degrees) {
  spfx_quat x = spfx_quat_from_axis(SPFX_VEC3(1, 0, 0), degrees.x);
  spfx_quat y = spfx_quat_from_axis(SPFX_VEC3(0, 1, 0), degrees.y);
  spfx_quat z = spfx_quat_from_axis(SPFX_VEC3(0, 0, 1), degrees.z);
  return spfx_quat_mul(spfx_quat_mul(y, x), z);
}

spfx_vec3 spfx_quat_to_euler(spfx_quat q) {
  q = spfx_quat_normalize(q);
  // Entries of the rotation matrix Ry * Rx * Rz, by row and column.
  float m00 = 1.0f - 2.0f * (q.y * q.y + q.z * q.z), m01 = 2.0f * (q.x * q.y - q.w * q.z);
  float m02 = 2.0f * (q.x * q.z + q.w * q.y), m10 = 2.0f * (q.x * q.y + q.w * q.z);
  float m11 = 1.0f - 2.0f * (q.x * q.x + q.z * q.z), m12 = 2.0f * (q.y * q.z - q.w * q.x);
  float m20 = 2.0f * (q.x * q.z - q.w * q.y), m21 = 2.0f * (q.y * q.z + q.w * q.x);
  float m22 = 1.0f - 2.0f * (q.x * q.x + q.y * q.y);
  float cos_x = sqrtf(m10 * m10 + m11 * m11);
  spfx_vec3 r = {atan2f(-m12, cos_x), 0, 0};
  if (cos_x > 1e-5f) {
    r.y = atan2f(m02, m22);
    // Z from what is left once Y is undone. Near straight up, Y is only roughly known, and this makes up for
    // whatever it's off by.
    float s = sinf(r.y), c = cosf(r.y);
    r.z = atan2f(s * m21 - c * m01, c * m00 - s * m20);
  } else {
    r.y = atan2f(-m20, m00);
  }
  return spfx_vec3_scale(r, SPFX_RAD_TO_DEG);
}

spfx_quat spfx_quat_slerp(spfx_quat a, spfx_quat b, float t) {
  a = spfx_quat_normalize(a);
  b = spfx_quat_normalize(b);
  float d = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
  if (d < 0.0f) {
    b = (spfx_quat){-b.x, -b.y, -b.z, -b.w};
    d = -d;
  }
  float wa = 1.0f - t, wb = t;
  if (d < 0.9995f) {
    float angle = acosf(d), s = sinf(angle);
    wa = sinf((1.0f - t) * angle) / s;
    wb = sinf(t * angle) / s;
  }
  return spfx_quat_normalize(
      (spfx_quat){a.x * wa + b.x * wb, a.y * wa + b.y * wb, a.z * wa + b.z * wb, a.w * wa + b.w * wb});
}

spfx_mat4 spfx_mat4_identity(void) {
  return (spfx_mat4){{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
}

spfx_mat4 spfx_mat4_mul(const spfx_mat4 *a, const spfx_mat4 *b) {
  spfx_mat4 r;
  for (int c = 0; c < 4; c++)
    for (int row = 0; row < 4; row++)
      r.m[c * 4 + row] = a->m[row] * b->m[c * 4] + a->m[4 + row] * b->m[c * 4 + 1] +
                         a->m[8 + row] * b->m[c * 4 + 2] + a->m[12 + row] * b->m[c * 4 + 3];
  return r;
}

spfx_mat4 spfx_mat4_from_trs(spfx_vec3 t, spfx_quat q, spfx_vec3 s) {
  q = spfx_quat_normalize(q);
  float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
  float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
  float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
  return (spfx_mat4){{
      (1 - 2 * (yy + zz)) * s.x,
      2 * (xy + wz) * s.x,
      2 * (xz - wy) * s.x,
      0,
      2 * (xy - wz) * s.y,
      (1 - 2 * (xx + zz)) * s.y,
      2 * (yz + wx) * s.y,
      0,
      2 * (xz + wy) * s.z,
      2 * (yz - wx) * s.z,
      (1 - 2 * (xx + yy)) * s.z,
      0,
      t.x,
      t.y,
      t.z,
      1,
  }};
}

// spfx_vec3_length overflows from about 1e19 on, and a scale may be larger.
static float long_length(spfx_vec3 v) {
  return (float)sqrt((double)v.x * (double)v.x + (double)v.y * (double)v.y + (double)v.z * (double)v.z);
}

static spfx_quat quat_from_axes(spfx_vec3 x, spfx_vec3 y, spfx_vec3 z) {
  spfx_quat q;
  float trace = x.x + y.y + z.z;
  if (trace > 0.0f) {
    float s = sqrtf(trace + 1.0f) * 2.0f;
    q = (spfx_quat){(y.z - z.y) / s, (z.x - x.z) / s, (x.y - y.x) / s, 0.25f * s};
  } else if (x.x > y.y && x.x > z.z) {
    float s = sqrtf(1.0f + x.x - y.y - z.z) * 2.0f;
    q = (spfx_quat){0.25f * s, (y.x + x.y) / s, (z.x + x.z) / s, (y.z - z.y) / s};
  } else if (y.y > z.z) {
    float s = sqrtf(1.0f + y.y - x.x - z.z) * 2.0f;
    q = (spfx_quat){(y.x + x.y) / s, 0.25f * s, (z.y + y.z) / s, (z.x - x.z) / s};
  } else {
    float s = sqrtf(1.0f + z.z - x.x - y.y) * 2.0f;
    q = (spfx_quat){(z.x + x.z) / s, (z.y + y.z) / s, 0.25f * s, (x.y - y.x) / s};
  }
  return spfx_quat_normalize(q);
}

void spfx_mat4_to_trs(const spfx_mat4 *m, spfx_vec3 *translation, spfx_quat *rotation, spfx_vec3 *scale) {
  spfx_vec3 x = {m->m[0], m->m[1], m->m[2]}, y = {m->m[4], m->m[5], m->m[6]},
            z = {m->m[8], m->m[9], m->m[10]};
  spfx_vec3 s = {long_length(x), long_length(y), long_length(z)};
  // Of the directions alone, because products of large axes don't fit in a float.
  spfx_vec3 ux = spfx_vec3_scale(x, s.x > 0.0f ? 1.0f / s.x : 0.0f);
  spfx_vec3 uy = spfx_vec3_scale(y, s.y > 0.0f ? 1.0f / s.y : 0.0f);
  spfx_vec3 uz = spfx_vec3_scale(z, s.z > 0.0f ? 1.0f / s.z : 0.0f);
  if (spfx_vec3_dot(spfx_vec3_cross(ux, uy), uz) < 0.0f) s.x = -s.x;
  if (translation) *translation = SPFX_VEC3(m->m[12], m->m[13], m->m[14]);
  if (scale) *scale = s;
  if (!rotation) return;
  *rotation = (spfx_quat){0, 0, 0, 1};
  if (s.x != 0.0f && s.y != 0.0f && s.z != 0.0f)
    *rotation =
        quat_from_axes(spfx_vec3_scale(x, 1 / s.x), spfx_vec3_scale(y, 1 / s.y), spfx_vec3_scale(z, 1 / s.z));
}

bool spfx_mat4_inverse(const spfx_mat4 *in, spfx_mat4 *out) {
  // In double: products of four large or small floats don't fit in a float, though the inverse may.
  double m[16];
  for (int i = 0; i < 16; i++) m[i] = (double)in->m[i];
  // Pairwise products of the two left and the two right columns.
  double a0 = m[0] * m[5] - m[1] * m[4], a1 = m[0] * m[6] - m[2] * m[4], a2 = m[0] * m[7] - m[3] * m[4];
  double a3 = m[1] * m[6] - m[2] * m[5], a4 = m[1] * m[7] - m[3] * m[5], a5 = m[2] * m[7] - m[3] * m[6];
  double b0 = m[8] * m[13] - m[9] * m[12], b1 = m[8] * m[14] - m[10] * m[12],
         b2 = m[8] * m[15] - m[11] * m[12];
  double b3 = m[9] * m[14] - m[10] * m[13], b4 = m[9] * m[15] - m[11] * m[13],
         b5 = m[10] * m[15] - m[11] * m[14];
  double det = a0 * b5 - a1 * b4 + a2 * b3 + a3 * b2 - a4 * b1 + a5 * b0;
  double d = 1.0 / det;
  double r[16] = {
      (m[5] * b5 - m[6] * b4 + m[7] * b3) * d,     (-m[1] * b5 + m[2] * b4 - m[3] * b3) * d,
      (m[13] * a5 - m[14] * a4 + m[15] * a3) * d,  (-m[9] * a5 + m[10] * a4 - m[11] * a3) * d,
      (-m[4] * b5 + m[6] * b2 - m[7] * b1) * d,    (m[0] * b5 - m[2] * b2 + m[3] * b1) * d,
      (-m[12] * a5 + m[14] * a2 - m[15] * a1) * d, (m[8] * a5 - m[10] * a2 + m[11] * a1) * d,
      (m[4] * b4 - m[5] * b2 + m[7] * b0) * d,     (-m[0] * b4 + m[1] * b2 - m[3] * b0) * d,
      (m[12] * a4 - m[13] * a2 + m[15] * a0) * d,  (-m[8] * a4 + m[9] * a2 - m[11] * a0) * d,
      (-m[4] * b3 + m[5] * b1 - m[6] * b0) * d,    (m[0] * b3 - m[1] * b1 + m[2] * b0) * d,
      (-m[12] * a3 + m[13] * a1 - m[14] * a0) * d, (m[8] * a3 - m[9] * a1 + m[10] * a0) * d,
  };
  bool usable = det != 0.0 && isfinite(det);
  spfx_mat4 result;
  for (int i = 0; i < 16; i++) {
    result.m[i] = (float)r[i];
    usable = usable && isfinite(result.m[i]);
  }
  *out = usable ? result : spfx_mat4_identity();
  return usable;
}

spfx_vec3 spfx_mat4_transform_point(const spfx_mat4 *m, spfx_vec3 p) {
  return spfx_vec3_add(spfx_mat4_transform_vector(m, p), SPFX_VEC3(m->m[12], m->m[13], m->m[14]));
}

spfx_vec3 spfx_mat4_transform_vector(const spfx_mat4 *m, spfx_vec3 v) {
  return SPFX_VEC3(m->m[0] * v.x + m->m[4] * v.y + m->m[8] * v.z,
                   m->m[1] * v.x + m->m[5] * v.y + m->m[9] * v.z,
                   m->m[2] * v.x + m->m[6] * v.y + m->m[10] * v.z);
}

spfx_mat4 spfx_mat4_perspective(float fov, float aspect, float near_z, float far_z) {
  float f = 1.0f / tanf(fov * SPFX_DEG_TO_RAD * 0.5f), range = near_z - far_z;
  return (spfx_mat4){
      {f / aspect, 0, 0, 0, 0, f, 0, 0, 0, 0, far_z / range, -1, 0, 0, near_z * far_z / range, 0}};
}

spfx_mat4 spfx_mat4_orthographic(float l, float r, float b, float t, float n, float f) {
  return (spfx_mat4){{2 / (r - l), 0, 0, 0, 0, 2 / (t - b), 0, 0, 0, 0, 1 / (n - f), 0, (l + r) / (l - r),
                      (b + t) / (b - t), n / (n - f), 1}};
}
