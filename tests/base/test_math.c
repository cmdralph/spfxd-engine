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
