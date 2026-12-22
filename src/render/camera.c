#include "render/render.h"

// Limits that keep every matrix finite whatever the scene says.
#define MAX_POSITION 1e9f
#define MIN_LENGTH   1e-4f
#define MAX_LENGTH   1e7f
#define MAX_FAR      1e9f

// A camera with every default applied, as a rigid frame: scale and shear from parents would distort
// distances, and a mirrored frame would reverse the winding of everything seen.
typedef struct view_frame {
  spfx_vec3 right, up, back, position;
  float fov, height, near_plane, far_plane;
  bool orthographic;
} view_frame;

static float positive_or(float value, float fallback, float lo, float hi) {
  return isfinite(value) && value > 0.0f ? spfx_clamp(value, lo, hi) : fallback;
}

static float coordinate(float value) {
  return isfinite(value) ? spfx_clamp(value, -MAX_POSITION, MAX_POSITION) : 0.0f;
}

// Length 1, or `fallback` for a vector without a usable direction. Huge parts are scaled down first, so
// squaring them cannot overflow.
static spfx_vec3 direction_or(spfx_vec3 v, spfx_vec3 fallback) {
  float largest = spfx_max(fabsf(v.x), spfx_max(fabsf(v.y), fabsf(v.z)));
  if (!isfinite(v.x) || !isfinite(v.y) || !isfinite(v.z) || !(largest > 1e-18f)) return fallback;
  return spfx_vec3_normalize(spfx_vec3_scale(v, 1.0f / largest));
}

// `v` without its part along the unit vector `axis`.
static spfx_vec3 across(spfx_vec3 v, spfx_vec3 axis) {
  return spfx_vec3_sub(v, spfx_vec3_scale(axis, spfx_vec3_dot(v, axis)));
}

static view_frame resolve(const rnd_camera *camera) {
  const float *m = camera->world_from_camera.m;
  view_frame f;
  f.back = direction_or(SPFX_VEC3(m[8], m[9], m[10]), SPFX_VEC3(0, 0, 1));
  spfx_vec3 up = across(direction_or(SPFX_VEC3(m[4], m[5], m[6]), SPFX_VEC3(0, 1, 0)), f.back);
  if (spfx_vec3_length(up) < 1e-3f) // Up lies along the view axis: take a world axis that does not.
    up = across(fabsf(f.back.y) < 0.9f ? SPFX_VEC3(0, 1, 0) : SPFX_VEC3(0, 0, -1), f.back);
  f.up = spfx_vec3_normalize(up);
  f.right = spfx_vec3_cross(f.up, f.back);
  f.position = SPFX_VEC3(coordinate(m[12]), coordinate(m[13]), coordinate(m[14]));
  f.fov = positive_or(camera->fov_y_degrees, 60.0f, 1.0f, 179.0f);
  f.height = positive_or(camera->ortho_height, 10.0f, MIN_LENGTH, MAX_LENGTH);
  f.near_plane = positive_or(camera->near_plane, 0.1f, MIN_LENGTH, MAX_LENGTH);
  f.far_plane = positive_or(camera->far_plane, 1000.0f, MIN_LENGTH, MAX_FAR);
  if (!(f.far_plane > f.near_plane * 1.001f)) f.far_plane = f.near_plane * 2.0f + 1000.0f;
  f.orthographic = camera->orthographic;
  return f;
}

static float aspect_of(uint32_t width, uint32_t height) {
  return (float)(width ? width : 1) / (float)(height ? height : 1);
}

// The matrix that takes world points into the frame with these axes and origin.
static spfx_mat4 view_matrix(spfx_vec3 right, spfx_vec3 up, spfx_vec3 back, spfx_vec3 origin) {
  return (spfx_mat4){{right.x, up.x, back.x, 0, right.y, up.y, back.y, 0, right.z, up.z, back.z, 0,
                      -spfx_vec3_dot(right, origin), -spfx_vec3_dot(up, origin), -spfx_vec3_dot(back, origin),
                      1}};
}

// The 2D view looks down -Z whatever the camera does, keeping only the roll of its up vector in the XY
// plane.
static spfx_mat4 view_matrix_2d(const view_frame *f) {
  spfx_vec3 up = SPFX_VEC3(f->up.x, f->up.y, 0);
  float length = spfx_vec3_length(up);
  up = length > 1e-3f ? spfx_vec3_scale(up, 1.0f / length) : SPFX_VEC3(0, 1, 0);
  spfx_vec3 right = SPFX_VEC3(up.y, -up.x, 0);
  return view_matrix(right, up, SPFX_VEC3(0, 0, 1), SPFX_VEC3(f->position.x, f->position.y, 0));
}

void rnd_camera_build(const rnd_camera *camera, uint32_t width, uint32_t height, rnd_matrices *out) {
  view_frame f = resolve(camera);
  float aspect = aspect_of(width, height);
  out->view = view_matrix(f.right, f.up, f.back, f.position);

  // Near and far are passed the wrong way round on purpose: that reverses the depth, 1 near and 0 far.
  spfx_mat4 projection, inverse;
  if (f.orthographic) {
    float half_height = f.height * 0.5f, half_width = half_height * aspect;
    projection =
        spfx_mat4_orthographic(-half_width, half_width, -half_height, half_height, f.far_plane, f.near_plane);
    inverse = (spfx_mat4){{half_width, 0, 0, 0, 0, half_height, 0, 0, 0, 0, 1.0f / projection.m[10], 0, 0, 0,
                           -projection.m[14] / projection.m[10], 1}};
  } else {
    projection = spfx_mat4_perspective(f.fov, aspect, f.far_plane, f.near_plane);
    inverse = (spfx_mat4){{1.0f / projection.m[0], 0, 0, 0, 0, 1.0f / projection.m[5], 0, 0, 0, 0, 0,
                           1.0f / projection.m[14], 0, 0, -1, projection.m[10] / projection.m[14]}};
  }
  out->view_proj = spfx_mat4_mul(&projection, &out->view);

  // Inverting the two parts separately keeps the precision a general inverse would lose.
  spfx_mat4 world_from_view = {{f.right.x, f.right.y, f.right.z, 0, f.up.x, f.up.y, f.up.z, 0, f.back.x,
                                f.back.y, f.back.z, 0, f.position.x, f.position.y, f.position.z, 1}};
  out->inverse_view_proj = spfx_mat4_mul(&world_from_view, &inverse);

  spfx_mat4 flat = view_matrix_2d(&f);
  float scale_y = 2.0f / f.height, scale_x = scale_y / aspect;
  spfx_mat4 projection_2d = {{scale_x, 0, 0, 0, 0, scale_y, 0, 0, 0, 0, 0, 0, 0, 0, 0.5f, 1}};
  out->view_proj_2d = spfx_mat4_mul(&projection_2d, &flat);
}

void rnd_cluster_grid_make(const rnd_camera *camera, uint32_t width, uint32_t height, bool flat,
                           rnd_cluster_grid *out) {
  view_frame f = resolve(camera);
  float aspect = aspect_of(width, height);
  bool orthographic = flat || f.orthographic;
  float scale_y = orthographic ? 2.0f / f.height : 1.0f / tanf(f.fov * SPFX_DEG_TO_RAD * 0.5f);
  *out = (rnd_cluster_grid){
      .view = flat ? view_matrix_2d(&f) : view_matrix(f.right, f.up, f.back, f.position),
      .proj_x = scale_y / aspect,
      .proj_y = scale_y,
      .near_plane = f.near_plane,
      .far_plane = f.far_plane,
      .slices = orthographic ? 1 : RND_CLUSTERS_Z,
      .orthographic = orthographic,
      .flat = flat,
  };
}

// A perspective view divides by the distance, so its bottom row is not (0, 0, 0, 1).
static bool is_perspective(const rnd_matrices *m) {
  return m->view_proj.m[3] != 0.0f || m->view_proj.m[7] != 0.0f || m->view_proj.m[11] != 0.0f;
}

bool rnd_camera_project(const rnd_matrices *m, uint32_t width, uint32_t height, spfx_vec3 world,
                        spfx_vec2 *pixel) {
  float view_z = m->view.m[2] * world.x + m->view.m[6] * world.y + m->view.m[10] * world.z + m->view.m[14];
  if (is_perspective(m) ? !(view_z < 0.0f) : !(view_z <= 0.0f)) return false;
  const float *p = m->view_proj.m;
  float x = p[0] * world.x + p[4] * world.y + p[8] * world.z + p[12];
  float y = p[1] * world.x + p[5] * world.y + p[9] * world.z + p[13];
  float w = p[3] * world.x + p[7] * world.y + p[11] * world.z + p[15];
  if (!(w > 0.0f)) return false;
  spfx_vec2 at = {(x / w * 0.5f + 0.5f) * (float)(width ? width : 1),
                  (0.5f - y / w * 0.5f) * (float)(height ? height : 1)};
  if (!isfinite(at.x) || !isfinite(at.y)) return false;
  *pixel = at;
  return true;
}

void rnd_camera_ray(const rnd_matrices *m, uint32_t width, uint32_t height, spfx_vec2 pixel,
                    spfx_vec3 *origin, spfx_vec3 *direction) {
  float x = pixel.x / (float)(width ? width : 1) * 2.0f - 1.0f;
  float y = 1.0f - pixel.y / (float)(height ? height : 1) * 2.0f;
  x = isfinite(x) ? spfx_clamp(x, -1e6f, 1e6f) : 0.0f;
  y = isfinite(y) ? spfx_clamp(y, -1e6f, 1e6f) : 0.0f;

  // Depth 1 is the near plane.
  const float *i = m->inverse_view_proj.m;
  float w = i[3] * x + i[7] * y + i[11] + i[15];
  *origin = spfx_vec3_scale(SPFX_VEC3(i[0] * x + i[4] * y + i[8] + i[12], i[1] * x + i[5] * y + i[9] + i[13],
                                      i[2] * x + i[6] * y + i[10] + i[14]),
                            1.0f / w);

  const float *v = m->view.m;
  spfx_vec3 right = {v[0], v[4], v[8]}, up = {v[1], v[5], v[9]};
  spfx_vec3 forward = {-v[2], -v[6], -v[10]};
  if (!is_perspective(m)) {
    *direction = forward;
    return;
  }
  // Built from the axes, not as origin minus eye: far from the world's origin that difference is mostly
  // rounding.
  const float *p = m->view_proj.m;
  float scale_x = spfx_vec3_length(SPFX_VEC3(p[0], p[4], p[8]));
  float scale_y = spfx_vec3_length(SPFX_VEC3(p[1], p[5], p[9]));
  spfx_vec3 toward = spfx_vec3_add(
      forward, spfx_vec3_add(spfx_vec3_scale(right, x / scale_x), spfx_vec3_scale(up, y / scale_y)));
  *direction = spfx_vec3_normalize(toward);
}
