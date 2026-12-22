#include "base/base.h"
#include "test.h"

#include <spfx/math.h>

static void check_vec3(spfx_vec3 a, float x, float y, float z, float tolerance, int line) {
  if (fabsf(a.x - x) > tolerance || fabsf(a.y - y) > tolerance || fabsf(a.z - z) > tolerance)
    test_fail(__FILE__, line, "got (%g, %g, %g), expected (%g, %g, %g)", (double)a.x, (double)a.y,
              (double)a.z, (double)x, (double)y, (double)z);
}
#define CHECK_VEC3(a, x, y, z) check_vec3((a), (x), (y), (z), 1e-4f, __LINE__)

TEST(quarter_turns_go_counter_clockwise) {
  CHECK_VEC3(spfx_quat_rotate(spfx_quat_from_axis(SPFX_VEC3(0, 0, 1), 90), SPFX_VEC3(1, 0, 0)), 0, 1, 0);
  CHECK_VEC3(spfx_quat_rotate(spfx_quat_from_axis(SPFX_VEC3(0, 1, 0), 90), SPFX_VEC3(0, 0, -1)), -1, 0, 0);
  CHECK_VEC3(spfx_quat_rotate((spfx_quat){0, 0, 0, 1}, SPFX_VEC3(1, 2, 3)), 1, 2, 3);
}

TEST(euler_angles_round_trip) {
  for (int x = -80; x <= 80; x += 20)
    for (int y = -170; y <= 170; y += 34)
      for (int z = -170; z <= 170; z += 34) {
        spfx_vec3 e = spfx_quat_to_euler(spfx_quat_from_euler(SPFX_VEC3((float)x, (float)y, (float)z)));
        check_vec3(e, (float)x, (float)y, (float)z, 0.02f, __LINE__);
      }
}

TEST(looking_straight_up_keeps_the_same_rotation) {
  for (int side = -1; side <= 1; side += 2) {
    spfx_quat q = spfx_quat_from_euler(SPFX_VEC3(90.0f * (float)side, 40, 25));
    spfx_quat back = spfx_quat_from_euler(spfx_quat_to_euler(q));
    spfx_vec3 a = spfx_quat_rotate(q, SPFX_VEC3(1, 2, 3)), b = spfx_quat_rotate(back, SPFX_VEC3(1, 2, 3));
    check_vec3(a, b.x, b.y, b.z, 5e-3f, __LINE__);
  }
}

TEST(a_zeroed_rotation_is_no_rotation_in_a_product) {
  spfx_quat turn = spfx_quat_from_axis(SPFX_VEC3(0, 1, 0), 90);
  spfx_quat facing = {0};
  facing = spfx_quat_mul(turn, facing);
  CHECK_VEC3(spfx_quat_rotate(facing, SPFX_VEC3(1, 0, 0)), 0, 0, -1);
  spfx_quat other = spfx_quat_mul((spfx_quat){0}, turn);
  CHECK_VEC3(spfx_quat_rotate(other, SPFX_VEC3(1, 0, 0)), 0, 0, -1);
  CHECK_VEC3(spfx_quat_rotate(spfx_quat_mul((spfx_quat){0}, (spfx_quat){0}), SPFX_VEC3(1, 2, 3)), 1, 2, 3);
}

// The angle between two rotations, in degrees.
static double apart(spfx_quat a, spfx_quat b) {
  double dot = (double)a.x * (double)b.x + (double)a.y * (double)b.y + (double)a.z * (double)b.z +
               (double)a.w * (double)b.w;
  double same = fabs(dot) > 1 ? 1 : fabs(dot);
  // By the vector part of one times the inverse of the other, which stays exact for small angles.
  spfx_quat d = spfx_quat_mul(a, (spfx_quat){-b.x, -b.y, -b.z, b.w});
  double sine = sqrt((double)d.x * (double)d.x + (double)d.y * (double)d.y + (double)d.z * (double)d.z);
  return 2 * atan2(sine, same) * (double)SPFX_RAD_TO_DEG;
}

TEST(angles_keep_the_rotation_close_to_straight_up_and_down) {
  double worst = 0;
  for (int side = -1; side <= 1; side += 2)
    for (int step = 0; step <= 200; step++) {
      float x = (float)side * (89.0f + (float)step * 0.005f);
      for (int y = -180; y <= 180; y += 45)
        for (int z = -180; z <= 180; z += 45) {
          spfx_quat q = spfx_quat_from_euler(SPFX_VEC3(x, (float)y, (float)z));
          double off = apart(q, spfx_quat_from_euler(spfx_quat_to_euler(q)));
          if (off > worst) worst = off;
        }
    }
  CHECK_NEAR(worst, 0, 0.01);
  // Well short of straight up, the roll is still there.
  spfx_vec3 e = spfx_quat_to_euler(spfx_quat_from_euler(SPFX_VEC3(89.8f, 30, 20)));
  check_vec3(e, 89.8f, 30, 20, 0.05f, __LINE__);
  // Straight up there is no telling them apart, and Z is 0.
  e = spfx_quat_to_euler(spfx_quat_from_euler(SPFX_VEC3(90, 40, 25)));
  CHECK_NEAR(e.z, 0, 0);
}

TEST(very_large_matrices_invert_or_say_no) {
  static const float scales[] = {1e12f, 1e13f, 1e20f, 1e30f};
  for (int i = 0; i < BAS_COUNT(scales); i++) {
    float s = scales[i];
    spfx_mat4 m = spfx_mat4_from_trs(SPFX_VEC3(s, 0, 0), (spfx_quat){0}, SPFX_VEC3(s, s, s)), inv;
    CHECK(spfx_mat4_inverse(&m, &inv));
    CHECK_NEAR((double)inv.m[0] * (double)s, 1, 1e-5);
    CHECK_NEAR(inv.m[12], -1, 1e-5);
    CHECK_NEAR(inv.m[15], 1, 1e-5);
  }
  // No float holds the inverse of this one, and the rest aren't numbers: the identity, and false.
  float bad[] = {1e-39f, INFINITY, NAN};
  for (int i = 0; i < 3; i++) {
    spfx_mat4 m = spfx_mat4_from_trs(SPFX_VEC3(0, 0, 0), (spfx_quat){0}, SPFX_VEC3(1, 1, 1)), inv;
    m.m[0] = bad[i];
    CHECK(!spfx_mat4_inverse(&m, &inv));
    CHECK_NEAR(inv.m[0], 1, 0);
    CHECK_NEAR(inv.m[15], 1, 0);
  }
}

TEST(matrices_with_large_scales_split_back) {
  spfx_quat q = spfx_quat_from_euler(SPFX_VEC3(20, 130, -50));
  spfx_mat4 m = spfx_mat4_from_trs(SPFX_VEC3(4, 5, 6), q, SPFX_VEC3(1e20f, 2e20f, 3e20f));
  spfx_vec3 s;
  spfx_quat r;
  spfx_mat4_to_trs(&m, NULL, &r, &s);
  CHECK_NEAR(s.x / 1e20f, 1, 1e-5);
  CHECK_NEAR(s.z / 1e20f, 3, 1e-5);
  spfx_vec3 a = spfx_quat_rotate(q, SPFX_VEC3(1, 2, 3)), b = spfx_quat_rotate(r, SPFX_VEC3(1, 2, 3));
  CHECK_VEC3(b, a.x, a.y, a.z);
}

TEST(matrix_splits_back_into_parts) {
  spfx_quat q = spfx_quat_from_euler(SPFX_VEC3(20, 130, -50));
  spfx_mat4 m = spfx_mat4_from_trs(SPFX_VEC3(4, 5, 6), q, SPFX_VEC3(-2, 3, 0.5f));
  spfx_vec3 t, s;
  spfx_quat r;
  spfx_mat4_to_trs(&m, &t, &r, &s);
  CHECK_VEC3(t, 4, 5, 6);
  CHECK_VEC3(s, -2, 3, 0.5f);
  spfx_vec3 a = spfx_quat_rotate(q, SPFX_VEC3(1, 2, 3)), b = spfx_quat_rotate(r, SPFX_VEC3(1, 2, 3));
  CHECK_VEC3(b, a.x, a.y, a.z);
}

TEST(inverse_undoes_and_reports_flat_matrices) {
  spfx_mat4 m = spfx_mat4_from_trs(SPFX_VEC3(4, -5, 6), spfx_quat_from_euler(SPFX_VEC3(20, 130, -50)),
                                   SPFX_VEC3(2, 3, 4));
  spfx_mat4 inv, one;
  CHECK(spfx_mat4_inverse(&m, &inv));
  one = spfx_mat4_mul(&m, &inv);
  for (int i = 0; i < 16; i++) CHECK_NEAR(one.m[i], i % 5 == 0, 1e-5);
  spfx_mat4 flat = spfx_mat4_from_trs(SPFX_VEC3(0, 0, 0), (spfx_quat){0}, SPFX_VEC3(1, 0, 1));
  CHECK(!spfx_mat4_inverse(&flat, &inv));
}

TEST(projections_map_near_to_zero_and_far_to_one) {
  spfx_mat4 p[2] = {spfx_mat4_perspective(60, 1.5f, 0.1f, 100),
                    spfx_mat4_orthographic(-4, 4, -3, 3, 0.1f, 100)};
  for (int i = 0; i < 2; i++) {
    for (int far_side = 0; far_side < 2; far_side++) {
      float z = far_side ? -100.0f : -0.1f;
      float depth = p[i].m[10] * z + p[i].m[14], w = p[i].m[11] * z + p[i].m[15];
      CHECK_NEAR(depth / w, far_side, 1e-4);
    }
  }
  CHECK_VEC3(spfx_mat4_transform_point(&p[1], SPFX_VEC3(4, 3, -0.1f)), 1, 1, 0);
}

TEST(approach_never_overshoots) {
  CHECK_NEAR(spfx_approach(0, 10, 3), 3, 0);
  CHECK_NEAR(spfx_approach(9, 10, 3), 10, 0);
  CHECK_NEAR(spfx_approach(1, -1, 5), -1, 0);
}
