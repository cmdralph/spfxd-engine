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

#define NEAREST 0.01f // World units in front of the eye, where what reaches behind it is cut off.

// How far a point, given along the lens, lies on the seen side of one of the planes that bound the view.
static float inside(spfx_vec3 p, int plane, float wide, float high) {
  switch (plane) {
  case 0: return p.z - NEAREST;
  case 1: return p.z * wide - p.x;
  case 2: return p.z * wide + p.x;
  case 3: return p.z * high - p.y;
  default: return p.z * high + p.y;
  }
}

// To an edge of the view exactly, if it was cut off there, and which edge that is.
static float to_edges(float v, float lo, float hi, unsigned first, unsigned *edges) {
  if (v < lo + 0.01f) {
    *edges |= first;
    return lo;
  }
  if (v > hi - 0.01f) {
    *edges |= first << 1;
    return hi;
  }
  return v;
}

int ses_lens_cut(const ses_lens *lens, const spfx_vec3 *corners, int count, bool in_view,
                 ses_spot out[SES_MOST_SPOTS]) {
  const spfx_rect r = lens->rect;
  float high = half_height(lens), wide = high * r.w / r.h;
  spfx_vec3 shape[SES_MOST_SPOTS], cut[SES_MOST_SPOTS]; // Right, up and away from the eye.
  for (int i = 0; i < count; i++) {
    spfx_vec3 d = spfx_vec3_sub(corners[i], lens->position);
    shape[i] = SPFX_VEC3(spfx_vec3_dot(d, lens->right), spfx_vec3_dot(d, lens->up),
                         lens->flat ? 1.0f : spfx_vec3_dot(d, lens->forward));
  }
  for (int plane = lens->flat ? 1 : 0; plane < (in_view ? 5 : 1); plane++) {
    int kept = 0;
    for (int i = 0; i < count; i++) {
      spfx_vec3 from = shape[i], to = shape[(i + 1) % count];
      float a = inside(from, plane, wide, high), b = inside(to, plane, wide, high);
      if (a >= 0) cut[kept++] = from;
      if ((a >= 0) != (b >= 0)) cut[kept++] = spfx_vec3_lerp(from, to, a / (a - b));
    }
    count = kept;
    memcpy(shape, cut, (size_t)kept * sizeof(*cut));
  }
  spfx_vec2 c = middle(lens);
  int seen = 0;
  for (int i = 0; i < count; i++) {
    float scale = r.h * 0.5f / (high * shape[i].z);
    float x = c.x + shape[i].x * scale, y = c.y - shape[i].y * scale;
    if (!isfinite(x) || !isfinite(y)) continue;
    unsigned edges = !lens->flat && shape[i].z <= NEAREST * 1.001f ? 1 : 0;
    if (in_view) {
      x = to_edges(x, r.x, r.x + r.w, 2, &edges);
      y = to_edges(y, r.y, r.y + r.h, 8, &edges);
    }
    out[seen++] = (ses_spot){SPFX_VEC2(x, y), edges};
  }
  return seen;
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

// What of an outline lies on the far side of a line across the screen: x or y beyond `edge`, times `sign`.
static int cut_off(const spfx_vec2 *in, int count, bool x, float edge, float sign, spfx_vec2 *out) {
  int kept = 0;
  for (int i = 0; i < count; i++) {
    spfx_vec2 a = in[i], b = in[(i + 1) % count];
    float from = ((x ? a.x : a.y) - edge) * sign, to = ((x ? b.x : b.y) - edge) * sign;
    if (from >= 0) out[kept++] = a;
    if ((from >= 0) == (to >= 0)) continue;
    float way = from / (from - to);
    out[kept++] = SPFX_VEC2(a.x + (b.x - a.x) * way, a.y + (b.y - a.y) * way);
  }
  return kept;
}

float ses_area(const ses_outline_shape *shape, const spfx_rect *within) {
  // A cut adds one corner, or half as many as there are if rounding has bent the line. There are four.
  spfx_vec2 a[SES_OUTLINE_POINTS * 6], b[SES_OUTLINE_POINTS * 6];
  int count = (int)shape->point_count;
  for (int i = 0; i < count; i++) a[i] = shape->point[i].at;
  if (within) {
    count = cut_off(a, count, true, within->x, 1, b);
    count = cut_off(b, count, true, within->x + within->w, -1, a);
    count = cut_off(a, count, false, within->y, 1, b);
    count = cut_off(b, count, false, within->y + within->h, -1, a);
  }
  float twice = 0;
  for (int i = 1; i + 1 < count; i++) {
    spfx_vec2 p = spfx_vec2_sub(a[i], a[0]), q = spfx_vec2_sub(a[i + 1], a[0]);
    twice += p.x * q.y - p.y * q.x;
  }
  return fabsf(twice) * 0.5f;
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
