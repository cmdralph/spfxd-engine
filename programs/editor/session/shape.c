// Where things are on the screen, and which one is under the pointer.
#include "internal.h"

#include <stdlib.h>

#include <spfx/camera.h>
#include <spfx/light.h>
#include <spfx/mesh.h>
#include <spfx/sprite.h>

static spfx_vec3 column(const spfx_mat4 *m, int c) {
  return SPFX_VEC3(m->m[c * 4], m->m[c * 4 + 1], m->m[c * 4 + 2]);
}

static float share(float v, float limit) { // Of a picture, in whole pixels.
  return v > 0 ? floorf(spfx_min(v, limit) + 0.5f) : 0;
}

// Half a sprite's size in the world, by the rules of the renderer.
static spfx_vec2 half_size(ses_session *ses, const spfx_sprite *s) {
  spfx_vec2 size = s->size;
  float w = 1, h = 1;
  const ses_size *image = ses_size_of(ses, s->image.id);
  if (image->kind == SES_SIZE_IMAGE) {
    float iw = (float)image->width, ih = (float)image->height;
    float right = iw - spfx_min(share(s->region.x, iw), iw - 1);
    float down = ih - spfx_min(share(s->region.y, ih), ih - 1);
    w = share(s->region.w, right);
    h = share(s->region.h, down);
    if (w == 0) w = right;
    if (h == 0) h = down;
  }
  bool known = image->kind == SES_SIZE_IMAGE;
  if (size.x == 0 && size.y == 0)
    size = known ? SPFX_VEC2(w / ses->pixels_per_unit, h / ses->pixels_per_unit) : SPFX_VEC2(1, 1);
  else if (size.x == 0)
    size.x = size.y * w / h;
  else if (size.y == 0)
    size.y = size.x * h / w;
  return spfx_vec2_scale(size, 0.5f);
}

static void sprite_body(ses_session *ses, const spfx_sprite *s, const spfx_mat4 *m, const ses_lens *lens,
                        ses_body *out) {
  spfx_vec3 x = column(m, 0), y = column(m, 1);
  out->axes = 2;
  out->layer = s->mode == SPFX_SPRITE_MODE_LAYER;
  out->layer_number = s->layer;
  out->order = s->order;
  if (!out->layer && s->billboard != SPFX_SPRITE_BILLBOARD_NONE) {
    bool upright = s->billboard == SPFX_SPRITE_BILLBOARD_UPRIGHT;
    spfx_vec3 level = spfx_vec3_normalize(SPFX_VEC3(lens->right.x, 0, lens->right.z));
    x = spfx_vec3_scale(upright ? level : lens->right, spfx_vec3_length(x));
    y = spfx_vec3_scale(upright ? SPFX_VEC3(0, 1, 0) : lens->up, spfx_vec3_length(y));
  }
  out->centre = spfx_vec3_add(
      column(m, 3), spfx_vec3_add(spfx_vec3_scale(x, s->offset.x), spfx_vec3_scale(y, s->offset.y)));
  spfx_vec2 half = half_size(ses, s);
  out->half[0] = spfx_vec3_scale(x, half.x);
  out->half[1] = spfx_vec3_scale(y, half.y);
}

void ses_body_from(ses_session *ses, const spfx_sprite *sprite, spfx_id mesh, const spfx_mat4 *m,
                   const ses_lens *lens, ses_body *out) {
  *out = (ses_body){.centre = column(m, 3)};
  if (sprite) {
    sprite_body(ses, sprite, m, lens, out);
    return;
  }
  const ses_size *size = mesh.value ? ses_size_of(ses, mesh) : NULL;
  if (!size || size->kind != SES_SIZE_MESH) return;
  spfx_vec3 middle = spfx_vec3_lerp(size->min, size->max, 0.5f);
  spfx_vec3 half = spfx_vec3_scale(spfx_vec3_sub(size->max, size->min), 0.5f);
  out->axes = 3;
  out->centre = spfx_mat4_transform_point(m, middle);
  out->half[0] = spfx_vec3_scale(column(m, 0), half.x);
  out->half[1] = spfx_vec3_scale(column(m, 1), half.y);
  out->half[2] = spfx_vec3_scale(column(m, 2), half.z);
}

void ses_body_as_on(ses_session *ses, spfx_world *world, spfx_entity entity, const ses_lens *lens,
                    ses_body *out) {
  spfx_mat4 m = spfx_render_matrix(world, entity);
  const spfx_sprite *sprite = spfx_sprite_get(world, entity);
  const spfx_mesh *mesh = spfx_mesh_get(world, entity);
  if (sprite && sprite->hidden) sprite = NULL;
  ses_body_from(ses, sprite, mesh && !mesh->hidden ? mesh->mesh.id : (spfx_id){0}, &m, lens, out);
}

bool ses_body_of(ses_session *ses, spfx_world *world, spfx_entity entity, const ses_lens *lens,
                 ses_body *out) {
  if (!spfx_active(world, entity)) return false;
  ses_body_as_on(ses, world, entity, lens, out);
  return true;
}

// The body of `entity`, which is `root` or lies below it, as it is when `root` is on: something switched off
// is shown with what would be seen if it were not. Zero for `root`: as things are.
static bool body_under(ses_session *ses, spfx_world *world, spfx_entity entity, spfx_entity root,
                       const ses_lens *lens, ses_body *out) {
  if (!root.id || spfx_active(world, root)) return ses_body_of(ses, world, entity, lens, out);
  for (spfx_entity e = entity; e.id && e.id != root.id; e = spfx_parent(world, e))
    if (ses_off_itself(ses, world, e)) return false;
  ses_body_as_on(ses, world, entity, lens, out);
  return true;
}

// The mark of something switched off. Only what is off itself has one, whatever it is, so that it can still
// be chosen in the view. A sprite, a model or a group has it in the middle of the outline it gets when
// selected, or, with no outline in sight, in the middle of everything below it.
static bool marked_off(ses_session *ses, spfx_world *world, spfx_entity entity, ses_kind kind,
                       ses_body *out) {
  if (kind == SES_KIND_ENVIRONMENT || !ses_off_itself(ses, world, entity)) return false;
  spfx_mat4 m = spfx_render_matrix(world, entity);
  *out = (ses_body){.centre = column(&m, 3)};
  if (kind == SES_KIND_LIGHT || kind == SES_KIND_CAMERA) return true;
  ses_lens lens = ses_lens_edit(ses);
  ses_box box = {0};
  ses_bounds(ses, entity, &lens, &box);
  if (box.any) *out = (ses_body){.centre = spfx_vec3_lerp(box.min, box.max, 0.5f), .layer = box.layers};
  ses_outline_shape shape;
  if (!ses_shape(ses, entity, &lens, &shape)) return true;
  // A mark is a place in the world: the one that falls on that pixel, as far away as the thing.
  ses_lens layers = ses_lens_of_layers(&lens);
  const ses_lens *through = out->layer ? &layers : &lens;
  const spfx_rect b = shape.bounds;
  spfx_vec3 origin, direction;
  ses_lens_ray(through, (spfx_vec2){b.x + b.w / 2, b.y + b.h / 2}, &origin, &direction);
  float along = spfx_vec3_dot(direction, through->forward);
  if (fabsf(along) < 1e-6f) return true;
  float t = spfx_vec3_dot(spfx_vec3_sub(out->centre, origin), through->forward) / along;
  if (!through->flat && t <= 0) t = 1; // Behind the eye: any distance in front falls on the same pixel.
  out->centre = spfx_vec3_add(origin, spfx_vec3_scale(direction, t));
  return true;
}

bool ses_marked(ses_session *ses, spfx_world *world, spfx_entity entity, ses_body *out) {
  if (world == ses->edit && entity.id == ses->view.camera.id) return false;
  ses_kind kind = ses_kind_of(ses, entity);
  // In a game, things that show nothing are nobody's business, except for the lights and cameras.
  bool running = ses_running(ses);
  if (!spfx_active(world, entity)) return !running && marked_off(ses, world, entity, kind, out);
  bool lost = !running && ses_model_gone(ses, world, entity);
  if (kind != SES_KIND_LIGHT && kind != SES_KIND_CAMERA && !lost && (running || kind != SES_KIND_EMPTY))
    return false;
  spfx_mat4 m = spfx_render_matrix(world, entity);
  *out = (ses_body){.centre = column(&m, 3)};
  return true;
}

bool ses_model_gone(ses_session *ses, const spfx_world *world, spfx_entity entity) {
  const spfx_mesh *mesh = spfx_mesh_get((spfx_world *)world, entity);
  if (!mesh || mesh->hidden || !mesh->mesh.id.value || ses_kind_of(ses, entity) != SES_KIND_MESH)
    return false;
  const ses_size *size = ses_size_of(ses, mesh->mesh.id);
  return size->kind != SES_SIZE_MESH && (size->answered || ses_asset_gone(ses, mesh->mesh.id));
}

// Whether there is a picture or a model to see, or will be once its file has been read.
static bool shows_itself(ses_session *ses, spfx_world *world, spfx_entity entity) {
  if (!spfx_active(world, entity)) return false;
  const spfx_sprite *sprite = spfx_sprite_get(world, entity);
  if (sprite && !sprite->hidden) return true;
  const spfx_mesh *mesh = spfx_mesh_get(world, entity);
  return mesh && !mesh->hidden && mesh->mesh.id.value && !ses_model_gone(ses, world, entity);
}

bool ses_seen_inside(ses_session *ses, spfx_world *world, spfx_entity entity) {
  if (ses_kind_of(ses, entity) != SES_KIND_LIGHT) return false;
  for (spfx_entity e = spfx_first_child(world, entity); e.id; e = spfx_next_sibling(world, e))
    if (shows_itself(ses, world, e)) return true;
  return false;
}

// ---- Picking ----

static bool in_view(const ses_session *ses, spfx_vec2 pixel) {
  spfx_rect r = ses->view.rect;
  return pixel.x >= r.x && pixel.y >= r.y && pixel.x < r.x + r.w && pixel.y < r.y + r.h;
}

typedef struct hit {
  spfx_entity entity;
  bool front; // A layer in front of the 3D world.
  bool world; // In the 3D world: `distance` decides. Else a layer behind it.
  int32_t layer, order;
  uint32_t sequence;
  float distance;
  spfx_vec3 point; // Where it was hit.
} hit;

static bool nearer(const hit *a, const hit *b) {
  int rank_a = a->front ? 2 : a->world ? 1 : 0, rank_b = b->front ? 2 : b->world ? 1 : 0;
  if (rank_a != rank_b) return rank_a > rank_b;
  if (a->world && a->distance != b->distance) return a->distance < b->distance;
  if (a->layer != b->layer) return a->layer > b->layer;
  if (a->order != b->order) return a->order > b->order;
  return a->sequence > b->sequence;
}

// Whether a ray meets a flat body, whose sides reach `slop` further.
static bool meets_flat(const ses_body *body, spfx_vec3 origin, spfx_vec3 direction, float slop, float *t) {
  spfx_vec3 normal = spfx_vec3_cross(body->half[0], body->half[1]);
  float area = spfx_vec3_dot(normal, normal), across = spfx_vec3_dot(direction, normal);
  if (!(area > 0) || fabsf(across) < 1e-6f * sqrtf(area)) return false;
  spfx_vec3 to = spfx_vec3_sub(body->centre, origin);
  *t = spfx_vec3_dot(to, normal) / across;
  spfx_vec3 d = spfx_vec3_sub(spfx_vec3_scale(direction, *t), to);
  // Along each side, for sides that need not be at right angles to each other.
  float a = spfx_vec3_dot(spfx_vec3_cross(d, body->half[1]), normal) / area;
  float b = spfx_vec3_dot(spfx_vec3_cross(body->half[0], d), normal) / area;
  float more_a = slop / spfx_max(spfx_vec3_length(body->half[0]), 1e-9f);
  float more_b = slop / spfx_max(spfx_vec3_length(body->half[1]), 1e-9f);
  return fabsf(a) <= 1 + more_a && fabsf(b) <= 1 + more_b;
}

static bool meets_solid(const ses_body *body, spfx_vec3 origin, spfx_vec3 direction, float slop, float *t) {
  spfx_mat4 box = {{0}}, inverse;
  for (int i = 0; i < 3; i++) {
    float length = spfx_vec3_length(body->half[i]);
    // A flat model still has a side to hit, and slop makes thin ones thicker.
    spfx_vec3 side = spfx_vec3_scale(body->half[i], length > 0 ? 1 + slop / length : 0);
    box.m[i * 4] = side.x;
    box.m[i * 4 + 1] = side.y;
    box.m[i * 4 + 2] = side.z;
  }
  for (int i = 0; i < 3; i++) {
    spfx_vec3 side = column(&box, i);
    if (spfx_vec3_length(side) > 0) continue;
    spfx_vec3 other = spfx_vec3_cross(column(&box, (i + 1) % 3), column(&box, (i + 2) % 3));
    side = spfx_vec3_scale(spfx_vec3_normalize(other), 1e-3f + slop);
    box.m[i * 4] = side.x;
    box.m[i * 4 + 1] = side.y;
    box.m[i * 4 + 2] = side.z;
  }
  box.m[12] = body->centre.x;
  box.m[13] = body->centre.y;
  box.m[14] = body->centre.z;
  box.m[15] = 1;
  if (!spfx_mat4_inverse(&box, &inverse)) return false;
  spfx_vec3 o = spfx_mat4_transform_point(&inverse, origin);
  spfx_vec3 d = spfx_mat4_transform_vector(&inverse, direction);
  const float from[3] = {o.x, o.y, o.z}, along[3] = {d.x, d.y, d.z};
  float enter = -INFINITY, leave = INFINITY;
  for (int i = 0; i < 3; i++) {
    if (fabsf(along[i]) < 1e-12f) {
      if (fabsf(from[i]) > 1) return false;
      continue;
    }
    float t0 = (-1 - from[i]) / along[i], t1 = (1 - from[i]) / along[i];
    enter = spfx_max(enter, spfx_min(t0, t1));
    leave = spfx_min(leave, spfx_max(t0, t1));
  }
  if (enter > leave) return false;
  *t = enter;
  return leave > 0;
}

static bool hits(ses_session *ses, const ses_body *body, const ses_lens *lens, const ses_lens *layers,
                 spfx_vec2 pixel, float slop, float *distance, spfx_vec3 *point) {
  const ses_lens *through = body->layer ? layers : lens;
  spfx_vec3 origin, direction;
  ses_lens_ray(through, pixel, &origin, &direction);
  *point = body->centre;
  if (!body->axes) {
    spfx_vec2 at;
    float reach = ses->view.feel.marker_size * ses->view.scale * 0.5f;
    // A mark whose middle is outside the view isn't drawn.
    if (!ses_lens_to_pixel(through, body->centre, &at) || !in_view(ses, at)) return false;
    *distance = spfx_vec3_distance(origin, body->centre);
    return fabsf(at.x - pixel.x) <= reach && fabsf(at.y - pixel.y) <= reach;
  }
  ses_body flat = *body;
  if (body->layer) { // Layers are drawn without depth, so a turned sprite is hit where its shadow falls.
    flat.centre.z = flat.half[0].z = flat.half[1].z = 0;
    float t;
    *point = SPFX_VEC3(origin.x, origin.y, body->centre.z);
    return meets_flat(&flat, SPFX_VEC3(origin.x, origin.y, 1), direction, slop, &t);
  }
  slop /= ses_lens_scale(lens, body->centre);
  bool met = body->axes == 2 ? meets_flat(body, origin, direction, slop, distance)
                             : meets_solid(body, origin, direction, slop, distance);
  *point = spfx_vec3_add(origin, spfx_vec3_scale(direction, *distance));
  return met && (lens->flat || *distance > 0);
}

typedef struct search {
  ses_session *ses;
  spfx_world *world;
  const ses_lens *lens, *layers;
  spfx_vec2 pixel;
  float slop; // Pixels.
  hit best;
} search;

static void try_type(search *s, spfx_type type) {
  spfx_span span;
  for (uint32_t page = 0; spfx_page(s->world, type, page, &span); page++)
    for (uint32_t i = 0; i < span.count; i++) {
      spfx_entity e = span.entities[i];
      ses_body body;
      if (span.skip[i] || e.id == s->ses->view.camera.id || !ses_body_of(s->ses, s->world, e, s->lens, &body))
        continue;
      if (!body.axes) continue;
      hit h = {.entity = e,
               .front = body.layer && body.layer_number >= 0,
               .world = !body.layer,
               .layer = body.layer_number,
               .order = body.order};
      float slop = body.layer ? s->slop / ses_lens_scale(s->layers, body.centre) : s->slop;
      if (!hits(s->ses, &body, s->lens, s->layers, s->pixel, slop, &h.distance, &h.point)) continue;
      h.sequence = spfx_tree_order(s->world, e);
      if (!s->best.entity.id || nearer(&h, &s->best)) s->best = h;
    }
}

// `drawn`: only marks with an icon.
static void try_marks(search *s, spfx_entity parent, bool drawn) {
  for (spfx_entity e = spfx_first_child(s->world, parent); e.id; e = spfx_next_sibling(s->world, e)) {
    ses_body body;
    hit h = {.entity = e, .world = true};
    if (ses_marked(s->ses, s->world, e, &body) && !(drawn && ses_seen_inside(s->ses, s->world, e)) &&
        hits(s->ses, &body, s->lens, s->layers, s->pixel, 0, &h.distance, &h.point)) {
      h.sequence = spfx_tree_order(s->world, e);
      if (!s->best.entity.id || nearer(&h, &s->best)) s->best = h;
    }
    try_marks(s, e, drawn);
  }
}

spfx_entity ses_pick(ses_session *ses, spfx_vec2 pixel, spfx_vec3 *point) {
  spfx_world *world = ses_world(ses);
  if (!world || !in_view(ses, pixel)) return (spfx_entity){0};
  ses_lens lens = ses_lens_now(ses), layers = ses_lens_of_layers(&lens);
  search s = {.ses = ses, .world = world, .lens = &lens, .layers = &layers, .pixel = pixel};
  // Icons are drawn over the scene, so they are in front for the pointer too. What has a mark but no icon
  // comes last, and in a running game nothing has one.
  if (!ses_running(ses)) try_marks(&s, (spfx_entity){0}, true);
  // Exactly under the pointer first, then almost.
  for (int pass = 0; pass < 2 && !s.best.entity.id; pass++) {
    s.slop = pass == 1 ? ses->view.feel.pick_slop * ses->view.scale : 0;
    try_type(&s, SPFX_TYPE_SPRITE);
    try_type(&s, SPFX_TYPE_MESH);
  }
  if (!s.best.entity.id) try_marks(&s, (spfx_entity){0}, false);
  if (point) *point = s.best.point;
  return s.best.entity;
}

bool ses_front_at(ses_session *ses, spfx_vec2 pixel, spfx_vec3 *point, bool *layer) {
  if (!ses->edit) return false;
  ses_lens lens = ses_lens_edit(ses), layers = ses_lens_of_layers(&lens);
  search s = {.ses = ses, .world = ses->edit, .lens = &lens, .layers = &layers, .pixel = pixel};
  try_type(&s, SPFX_TYPE_SPRITE);
  try_type(&s, SPFX_TYPE_MESH);
  *point = s.best.point;
  *layer = !s.best.world;
  return s.best.entity.id != 0;
}

// ---- Outlines ----

#define SAME 0.01f // Pixels. Corners this close are one, and one this close to a line lies on it.

static void rect_shape(ses_outline_shape *out, float x0, float y0, float x1, float y1) {
  out->bounds = (spfx_rect){x0, y0, x1 - x0, y1 - y0};
  out->corner[0] = SPFX_VEC2(x0, y0);
  out->corner[1] = SPFX_VEC2(x1, y0);
  out->corner[2] = SPFX_VEC2(x1, y1);
  out->corner[3] = SPFX_VEC2(x0, y1);
}

static void points_from_corners(ses_outline_shape *out) {
  out->point_count = 4;
  for (int i = 0; i < 4; i++) out->point[i] = (ses_outline_point){out->corner[i], false};
}

// What is left of a sprite or model before the eye, or in the view, as the corners of each of its sides.
static int seen_spots(const ses_body *body, const ses_lens *lens, bool in_view,
                      ses_spot out[6 * SES_MOST_SPOTS]) {
  int count = 0;
  for (int k = 0; k < (body->axes == 3 ? 3 : 1); k++) // The two sides of a model that face along each axis.
    for (int side = -1; side <= (body->axes == 3 ? 1 : -1); side += 2) {
      spfx_vec3 centre = body->centre;
      if (body->axes == 3) centre = spfx_vec3_add(centre, spfx_vec3_scale(body->half[k], (float)side));
      spfx_vec3 a = body->half[body->axes == 3 ? (k + 1) % 3 : 0];
      spfx_vec3 b = body->half[body->axes == 3 ? (k + 2) % 3 : 1];
      spfx_vec3 sum = spfx_vec3_add(a, b), difference = spfx_vec3_sub(a, b);
      spfx_vec3 corners[4] = {spfx_vec3_add(centre, sum), spfx_vec3_add(centre, difference),
                              spfx_vec3_sub(centre, sum), spfx_vec3_sub(centre, difference)};
      count += ses_lens_cut(lens, corners, 4, in_view, out + count);
    }
  return count;
}

// The box in pixels around them. False: nothing is seen, and what only touches the edge of the view isn't.
static bool spots_bounds(const ses_spot *spots, int count, spfx_rect *out) {
  if (!count) return false;
  spfx_vec2 least = spots[0].at, most = least;
  for (int i = 1; i < count; i++) {
    least = SPFX_VEC2(spfx_min(least.x, spots[i].at.x), spfx_min(least.y, spots[i].at.y));
    most = SPFX_VEC2(spfx_max(most.x, spots[i].at.x), spfx_max(most.y, spots[i].at.y));
  }
  *out = (spfx_rect){least.x, least.y, most.x - least.x, most.y - least.y};
  return out->w > 0 || out->h > 0;
}

static int by_place(const void *a, const void *b) {
  spfx_vec2 p = ((const ses_spot *)a)->at, q = ((const ses_spot *)b)->at;
  if (p.x != q.x) return p.x < q.x ? -1 : 1;
  return (p.y > q.y) - (p.y < q.y);
}

// Whether the way from `a` over `b` to `c` turns right on the screen, by more than nothing.
static bool turns(spfx_vec2 a, spfx_vec2 b, spfx_vec2 c) {
  float x = c.x - a.x, y = c.y - a.y;
  return (b.x - a.x) * y - (b.y - a.y) * x > SAME * sqrtf(x * x + y * y);
}

// The line around ses->spots, like a rubber band. Sorts and merges them.
static void points_around(ses_session *ses, int count, ses_outline_shape *out) {
  ses_spot *spots = ses->spots, *band = ses->band;
  int kept = 0;
  for (int i = 0; i < count; i++) { // The sides of a box share their corners.
    int k = 0;
    while (k < kept &&
           (fabsf(spots[k].at.x - spots[i].at.x) > SAME || fabsf(spots[k].at.y - spots[i].at.y) > SAME))
      k++;
    if (k < kept)
      spots[k].edges |= spots[i].edges;
    else
      spots[kept++] = spots[i];
  }
  count = kept;
  qsort(spots, (size_t)count, sizeof(*spots), by_place);
  int size = 0;
  for (int half = 0, first = 0; half < 2; half++) { // Above from left to right, and below back again.
    for (int i = 0; i < count; i++) {
      ses_spot next = spots[half ? count - 1 - i : i];
      while (size >= first + 2 && !turns(band[size - 2].at, band[size - 1].at, next.at)) size--;
      band[size++] = next;
    }
    if (size > 1) size--; // The last one of this half is the first of the other.
    first = size;
  }
  out->point_count = 0;
  for (int i = 0; i < size && i < SES_OUTLINE_POINTS; i++, out->point_count++)
    out->point[i] = (ses_outline_point){band[i].at, (band[i].edges & band[(i + 1) % size].edges) != 0};
}

// `whole`: also what lies outside the view.
static bool shape_of(ses_session *ses, const ses_body *body, const ses_lens *lens, bool whole,
                     ses_outline_shape *out) {
  ses_lens layers = ses_lens_of_layers(lens);
  const ses_lens *through = body->layer ? &layers : lens;
  bool deep = body->axes && !through->flat, seen = false;
  spfx_rect box = {0};
  if (deep) {
    int count = seen_spots(body, through, !whole, ses->spots);
    seen = spots_bounds(ses->spots, count, &box);
    out->point_count = 0;
    if (seen) points_around(ses, count, out);
  }
  // A model may reach behind the eye, like the ground one stands on. It is always outlined by what is seen of
  // it, so that nothing jumps when a corner passes the eye.
  if (body->axes == 3 && deep) {
    if (seen) rect_shape(out, box.x, box.y, box.x + box.w, box.y + box.h);
    return seen;
  }
  float x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY;
  static const int around[4][2] = {{-1, 1}, {1, 1}, {1, -1}, {-1, -1}};
  int corners = body->axes == 3 ? 8 : body->axes == 2 ? 4 : 1;
  for (int i = 0; i < corners; i++) {
    spfx_vec3 p = body->centre;
    if (body->axes) {
      p = spfx_vec3_add(p, spfx_vec3_scale(body->half[0], (float)around[i & 3][0]));
      p = spfx_vec3_add(p, spfx_vec3_scale(body->half[1], (float)around[i & 3][1]));
      if (body->axes == 3) p = spfx_vec3_add(p, spfx_vec3_scale(body->half[2], i < 4 ? 1 : -1));
    }
    spfx_vec2 at;
    if (!ses_lens_to_pixel(through, p, &at)) {
      // A sprite lying flat can reach there too, and what is left may not have four corners.
      if (seen) rect_shape(out, box.x, box.y, box.x + box.w, box.y + box.h);
      return seen;
    }
    if (body->axes == 2) out->corner[i] = at;
    x0 = spfx_min(x0, at.x);
    y0 = spfx_min(y0, at.y);
    x1 = spfx_max(x1, at.x);
    y1 = spfx_max(y1, at.y);
  }
  if (!body->axes) {
    float reach = ses->view.feel.marker_size * ses->view.scale * 0.5f;
    rect_shape(out, x0 - reach, y0 - reach, x1 + reach, y1 + reach);
  } else if (body->axes == 3) {
    rect_shape(out, x0, y0, x1, y1);
  } else {
    out->bounds = (spfx_rect){x0, y0, x1 - x0, y1 - y0};
  }
  if (!deep) points_from_corners(out);
  return true;
}

bool ses_body_shape(ses_session *ses, const ses_body *body, const ses_lens *lens, ses_outline_shape *out) {
  return shape_of(ses, body, lens, false, out);
}

typedef struct areas { // The sum of each picture's and model's. The box around a group may be far larger.
  spfx_rect part;
  float all, inside; // The second is what of it lies in `part`.
} areas;

// `whole`: see shape_of(). NULL: only what lies in the view.
static bool shape_and_area(ses_session *ses, const ses_body *body, const ses_lens *lens, areas *whole,
                           ses_outline_shape *out) {
  if (!shape_of(ses, body, lens, whole != NULL, out)) return false;
  if (whole) {
    whole->all += ses_area(out, NULL);
    whole->inside += ses_area(out, &whole->part);
  }
  return true;
}

// Joins the outlines of everything below an entity that is seen. `looks` tells whether there is anything to
// see, even if none of it is in the view now.
static bool shape_below(ses_session *ses, spfx_world *world, spfx_entity entity, spfx_entity root,
                        const ses_lens *lens, areas *whole, bool any, bool *looks, ses_outline_shape *out) {
  for (spfx_entity c = spfx_first_child(world, entity); c.id; c = spfx_next_sibling(world, c)) {
    ses_body body;
    ses_outline_shape one;
    bool shows = body_under(ses, world, c, root, lens, &body) && body.axes;
    *looks |= shows;
    if (shows && shape_and_area(ses, &body, lens, whole, &one)) {
      spfx_rect a = any ? out->bounds : one.bounds, b = one.bounds;
      rect_shape(out, spfx_min(a.x, b.x), spfx_min(a.y, b.y), spfx_max(a.x + a.w, b.x + b.w),
                 spfx_max(a.y + a.h, b.y + b.h));
      points_from_corners(out);
      any = true;
    }
    any = shape_below(ses, world, c, root, lens, whole, any, looks, out);
  }
  return any;
}

static bool shape_with_all(ses_session *ses, spfx_entity entity, const ses_lens *lens, areas *whole,
                           ses_outline_shape *out) {
  spfx_world *world = ses_world(ses);
  ses_body body;
  *out = (ses_outline_shape){0};
  // While editing, what is switched off has the outline it has when on. A running game shows what is there.
  if (!world || !spfx_alive(world, entity) || (ses_running(ses) && !spfx_active(world, entity))) return false;
  body_under(ses, world, entity, entity, lens, &body);
  if (body.axes) return shape_and_area(ses, &body, lens, whole, out);
  bool looks = false;
  if (shape_below(ses, world, entity, entity, lens, whole, false, &looks, out)) return true;
  // The surroundings are everywhere, so lines around their place would say something wrong.
  if (looks || ses_kind_of(ses, entity) == SES_KIND_ENVIRONMENT) return false;
  return shape_and_area(ses, &body, lens, whole, out);
}

bool ses_shape(ses_session *ses, spfx_entity entity, const ses_lens *lens, ses_outline_shape *out) {
  return shape_with_all(ses, entity, lens, NULL, out);
}

bool ses_measure_one(ses_session *ses, spfx_entity entity, const ses_lens *lens, spfx_rect part,
                     ses_measure *out) {
  ses_outline_shape shape;
  areas of = {.part = part};
  if (!shape_with_all(ses, entity, lens, &of, &shape)) return false;
  *out = (ses_measure){.bounds = shape.bounds, .area = of.all, .inside = of.inside};
  return true;
}

static void widen(ses_extent *of, const ses_extent *by) {
  if (!by->any) return;
  if (!of->any) *of = *by;
  const spfx_vec3 a = of->min, b = of->max, lo = by->min, hi = by->max;
  of->min = SPFX_VEC3(spfx_min(a.x, lo.x), spfx_min(a.y, lo.y), spfx_min(a.z, lo.z));
  of->max = SPFX_VEC3(spfx_max(b.x, hi.x), spfx_max(b.y, hi.y), spfx_max(b.z, hi.z));
}

static void sum_up(ses_box *box) {
  ses_extent all = box->bodies;
  widen(&all, &box->flats);
  box->any = all.any;
  box->layers = box->flats.any && !box->bodies.any;
  box->min = all.min;
  box->max = all.max;
}

void ses_box_add(ses_box *box, const ses_body *body) {
  spfx_vec3 r = {0};
  for (int k = 0; k < body->axes; k++)
    r = spfx_vec3_add(r, SPFX_VEC3(fabsf(body->half[k].x), fabsf(body->half[k].y), fabsf(body->half[k].z)));
  const ses_extent one = {true, spfx_vec3_sub(body->centre, r), spfx_vec3_add(body->centre, r)};
  widen(body->layer ? &box->flats : &box->bodies, &one);
  sum_up(box);
}

static void add_below(ses_session *ses, spfx_entity entity, spfx_entity root, const ses_lens *lens,
                      bool places, ses_box *box) {
  ses_body body;
  if (body_under(ses, ses->edit, entity, root, lens, &body) && (body.axes != 0) != places)
    ses_box_add(box, &body);
  for (spfx_entity c = spfx_first_child(ses->edit, entity); c.id; c = spfx_next_sibling(ses->edit, c))
    if (c.id != ses->view.camera.id) add_below(ses, c, root, lens, places, box);
}

void ses_bounds(ses_session *ses, spfx_entity entity, const ses_lens *lens, ses_box *box) {
  ses_box own = {0};
  // Lights, cameras and empty things count only if there's nothing to see.
  for (int places = 0; places < 2 && !own.any; places++) {
    if (entity.id) {
      add_below(ses, entity, entity, lens, places, &own);
      continue;
    }
    for (spfx_entity e = spfx_first_child(ses->edit, entity); e.id; e = spfx_next_sibling(ses->edit, e))
      if (e.id != ses->view.camera.id) add_below(ses, e, (spfx_entity){0}, lens, places, &own);
  }
  if (!own.any) return;
  widen(&box->bodies, &own.bodies);
  widen(&box->flats, &own.flats);
  sum_up(box);
}

// ---- What was moved ----

static uint64_t mixed_in(uint64_t hash, const void *bytes, size_t size) { // FNV-1a.
  for (size_t i = 0; i < size; i++) hash = (hash ^ ((const uint8_t *)bytes)[i]) * 0x100000001b3u;
  return hash;
}

static void add_places(ses_session *ses, spfx_entity entity, spfx_entity root, uint64_t *hash) {
  // Seen from the front, so that a picture that turns to the camera is no other one from elsewhere.
  static const ses_lens front = {.right = {1, 0, 0}, .up = {0, 1, 0}, .forward = {0, 0, -1}, .flat = true};
  ses_body body;
  if (body_under(ses, ses->edit, entity, root, &front, &body)) {
    *hash = mixed_in(*hash, &body.centre, sizeof(body.centre));
    *hash = mixed_in(*hash, body.half, (size_t)body.axes * sizeof(body.half[0]));
  }
  for (spfx_entity c = spfx_first_child(ses->edit, entity); c.id; c = spfx_next_sibling(ses->edit, c))
    if (c.id != ses->view.camera.id) add_places(ses, c, root, hash);
}

uint64_t ses_place_key(ses_session *ses, const ses_item *item) {
  size_t count = 1;
  const ses_item *items = item ? item : ses_chosen(ses, &count);
  uint64_t key = 0;
  for (size_t i = 0; ses->edit && i < count; i++) {
    const spfx_entity entity = spfx_find_stable(ses->edit, ses_stable(ses, items[i].id));
    if (!entity.id || ses_nowhere(ses, items[i])) continue;
    uint64_t hash = 0xcbf29ce484222325u;
    add_places(ses, entity, entity, &hash);
    key += hash; // In whatever order they were chosen.
  }
  return key;
}

static bool outline_of(ses_session *ses, ses_item item, bool selected, const ses_lens *lens,
                       ses_outline_shape *out) {
  if (!ses_shape(ses, ses_entity(ses, item), lens, out)) return false;
  out->item = item;
  out->selected = selected;
  out->hovered = ses_same(item, ses_hovered(ses));
  out->off = !spfx_active(ses_world(ses), ses_entity(ses, item));
  return true;
}

size_t ses_view_shapes(ses_session *ses, ses_outline_shape *out, size_t max) {
  size_t chosen, count = 0;
  ses_item *items = ses_chosen(ses, &chosen);
  ses_item hovered = ses_hovered(ses);
  ses_lens lens = ses_lens_now(ses);
  for (size_t i = 0; i <= chosen; i++) {
    bool extra = i == chosen; // The hovered one, unless it is selected and was among them.
    ses_outline_shape shape;
    if (extra && (!ses_entity(ses, hovered).id || ses_selected(ses, hovered))) break;
    if (!outline_of(ses, extra ? hovered : items[i], !extra, &lens, &shape)) continue;
    if (count < max) out[count] = shape;
    count++;
  }
  return count;
}

bool ses_view_shape(ses_session *ses, ses_item item, ses_outline_shape *out) {
  if (ses->game.state == SES_STARTING || ses->game.state == SES_PLAYING) return false;
  ses_lens lens = ses_lens_now(ses);
  spfx_rect r = ses->view.rect, b;
  if (!ses_entity(ses, item).id || !outline_of(ses, item, ses_selected(ses, item), &lens, out)) return false;
  b = out->bounds;
  return b.x < r.x + r.w && b.y < r.y + r.h && b.x + b.w > r.x && b.y + b.h > r.y;
}

typedef struct marking {
  ses_session *ses;
  ses_lens lens;
  ses_marker *out;
  size_t max, count;
} marking;

static void add_markers(marking *m, spfx_entity parent) {
  spfx_world *world = m->ses->edit;
  for (spfx_entity e = spfx_first_child(world, parent); e.id; e = spfx_next_sibling(world, e)) {
    ses_body body;
    spfx_vec2 p;
    bool marked = ses_marked(m->ses, world, e, &body);
    ses_lens lens = marked && body.layer ? ses_lens_of_layers(&m->lens) : m->lens;
    if (marked && ses_lens_to_pixel(&lens, body.centre, &p) && in_view(m->ses, p)) {
      if (m->count < m->max)
        m->out[m->count] = (ses_marker){.item = ses_item_of(m->ses, e),
                                        .kind = ses_kind_of(m->ses, e),
                                        .pixel = p,
                                        .active = spfx_active(world, e),
                                        .seen_inside = ses_seen_inside(m->ses, world, e),
                                        .missing = ses_model_gone(m->ses, world, e),
                                        .off = ses_off_itself(m->ses, world, e)};
      m->count++;
    }
    add_markers(m, e);
  }
}

size_t ses_view_markers(ses_session *ses, ses_marker *out, size_t max) {
  if (!ses->edit || ses_running(ses)) return 0;
  marking m = {.ses = ses, .lens = ses_lens_edit(ses), .out = out, .max = max};
  add_markers(&m, (spfx_entity){0});
  return m.count;
}

// ---- Everything in the view ----

typedef struct sighting {
  ses_session *ses;
  ses_lens lens, layers;
  ses_thing_shape *out;
  size_t max, count;
} sighting;

static void add_things(sighting *s, spfx_entity parent) {
  spfx_world *world = s->ses->edit;
  const spfx_rect r = s->ses->view.rect;
  for (spfx_entity e = spfx_first_child(world, parent); e.id; e = spfx_next_sibling(world, e)) {
    ses_body body;
    spfx_rect b = {0};
    int spots = 0;
    if (ses_body_of(s->ses, world, e, &s->lens, &body) && body.axes)
      spots = seen_spots(&body, body.layer ? &s->layers : &s->lens, false, s->ses->spots);
    if (spots_bounds(s->ses->spots, spots, &b) && b.x < r.x + r.w && b.y < r.y + r.h && b.x + b.w > r.x &&
        b.y + b.h > r.y) {
      if (s->count < s->max) s->out[s->count] = (ses_thing_shape){ses_item_of(s->ses, e), b};
      s->count++;
    }
    add_things(s, e);
  }
}

size_t ses_view_things(ses_session *ses, ses_thing_shape *out, size_t max) {
  if (!ses->edit || ses_running(ses)) return 0;
  sighting s = {.ses = ses, .lens = ses_lens_edit(ses), .out = out, .max = max};
  s.layers = ses_lens_of_layers(&s.lens);
  add_things(&s, (spfx_entity){0});
  return s.count;
}
