// Between pixels of the window and places in the world. The same arithmetic as the renderer's, but without an
// app, so that picking and dragging can be tested alone.
#include "internal.h"

#include <spfx/camera.h>

static float
half_height(const ses_lens *lens) { // Of what is seen, at a distance of one for a view with depth.
  return lens->flat ? lens->height * 0.5f : tanf(lens->field_of_view * SPFX_DEG_TO_RAD * 0.5f);
}

static spfx_vec2 middle(const ses_lens *lens) {
  return SPFX_VEC2(lens->rect.x + lens->rect.w * 0.5f, lens->rect.y + lens->rect.h * 0.5f);
}

bool ses_lens_to_pixel(const ses_lens *lens, spfx_vec3 point, spfx_vec2 *out) {
  spfx_vec3 d = spfx_vec3_sub(point, lens->position);
  float depth = lens->flat ? 1.0f : spfx_vec3_dot(d, lens->forward);
  if (!(depth > 1e-4f)) return false;
  float scale = lens->rect.h * 0.5f / (half_height(lens) * depth);
  spfx_vec2 c = middle(lens);
  *out = SPFX_VEC2(c.x + spfx_vec3_dot(d, lens->right) * scale, c.y - spfx_vec3_dot(d, lens->up) * scale);
  return isfinite(out->x) && isfinite(out->y);
}

void ses_lens_ray(const ses_lens *lens, spfx_vec2 pixel, spfx_vec3 *origin, spfx_vec3 *direction) {
  spfx_vec2 c = middle(lens);
  float unit = lens->rect.h > 0 ? half_height(lens) / (lens->rect.h * 0.5f) : 0;
  spfx_vec3 aside = spfx_vec3_add(spfx_vec3_scale(lens->right, (pixel.x - c.x) * unit),
                                  spfx_vec3_scale(lens->up, (c.y - pixel.y) * unit));
  *origin = lens->flat ? spfx_vec3_add(lens->position, aside) : lens->position;
  *direction = lens->flat ? lens->forward : spfx_vec3_normalize(spfx_vec3_add(lens->forward, aside));
}

bool ses_lens_on_plane(const ses_lens *lens, spfx_vec2 pixel, spfx_vec3 point, spfx_vec3 normal,
                       spfx_vec3 *out) {
  spfx_vec3 origin, direction;
  ses_lens_ray(lens, pixel, &origin, &direction);
  float across = spfx_vec3_dot(direction, normal);
  if (fabsf(across) < 1e-5f) return false;
  float t = spfx_vec3_dot(spfx_vec3_sub(point, origin), normal) / across;
  if (!isfinite(t) || (!lens->flat && t <= 0)) return false;
  *out = spfx_vec3_add(origin, spfx_vec3_scale(direction, t));
  return true;
}

float ses_lens_scale(const ses_lens *lens, spfx_vec3 at) {
  float depth =
      lens->flat ? 1.0f : spfx_max(spfx_vec3_dot(spfx_vec3_sub(at, lens->position), lens->forward), 1e-3f);
  return lens->rect.h * 0.5f / (half_height(lens) * depth);
}

ses_lens ses_lens_of_layers(const ses_lens *lens) {
  ses_lens out = *lens;
  spfx_vec3 up = SPFX_VEC3(lens->up.x, lens->up.y, 0);
  out.up = spfx_vec3_length(up) > 1e-3f ? spfx_vec3_normalize(up) : SPFX_VEC3(0, 1, 0);
  out.right = SPFX_VEC3(out.up.y, -out.up.x, 0);
  out.forward = SPFX_VEC3(0, 0, -1);
  out.position.z = 0;
  out.flat = true;
  return out;
}

spfx_entity ses_game_camera(spfx_world *world, spfx_entity but) {
  spfx_entity best = {0};
  int32_t priority = 0;
  spfx_camera_row row = {0};
  while (spfx_camera_next(world, &row)) {
    if (row.entity.id == but.id) continue;
    if (best.id && (row.camera->priority < priority ||
                    (row.camera->priority == priority &&
                     spfx_tree_order(world, row.entity) > spfx_tree_order(world, best))))
      continue;
    best = row.entity;
    priority = row.camera->priority;
  }
  return best;
}

bool ses_lens_of_camera(spfx_world *world, spfx_entity entity, spfx_rect rect, ses_lens *out) {
  const spfx_camera *camera = entity.id ? spfx_camera_get(world, entity) : NULL;
  if (!camera) return false;
  spfx_mat4 m = spfx_render_matrix(world, entity);
  spfx_vec3 back = spfx_vec3_normalize(SPFX_VEC3(m.m[8], m.m[9], m.m[10]));
  spfx_vec3 up = SPFX_VEC3(m.m[4], m.m[5], m.m[6]);
  if (spfx_vec3_length(back) == 0) back = SPFX_VEC3(0, 0, 1);
  up = spfx_vec3_sub(up, spfx_vec3_scale(back, spfx_vec3_dot(up, back)));
  if (spfx_vec3_length(up) < 1e-6f) {
    up = fabsf(back.y) < 0.9f ? SPFX_VEC3(0, 1, 0) : SPFX_VEC3(0, 0, -1);
    up = spfx_vec3_sub(up, spfx_vec3_scale(back, spfx_vec3_dot(up, back)));
  }
  up = spfx_vec3_normalize(up);
  *out = (ses_lens){.position = SPFX_VEC3(m.m[12], m.m[13], m.m[14]),
                    .right = spfx_vec3_cross(up, back),
                    .up = up,
                    .forward = spfx_vec3_scale(back, -1),
                    .flat = camera->projection == SPFX_PROJECTION_ORTHOGRAPHIC,
                    .height = camera->height > 0 ? camera->height : 10,
                    .field_of_view = camera->fov > 0 ? spfx_clamp(camera->fov, 1, 179) : 60,
                    .rect = rect};
  return true;
}
