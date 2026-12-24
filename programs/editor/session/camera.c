// The editor's own camera: panning, zooming, orbiting and bringing things into view.
#include "internal.h"

#include <spfx/app.h>
#include <spfx/camera.h>
#include <spfx/mesh.h>
#include <spfx/sprite.h>

#define FLAT_DISTANCE 500.0f // How far in front of everything the 2D camera stands.
#define STEEPEST      89.0f  // Degrees. Straight up or down has no "right way up".
#define START_YAW     30.0f
#define START_PITCH   (-25.0f)

// ---- Feel ----

static const ses_feel first_feel = {.drag_start = 4,
                                    .pick_slop = 4,
                                    .marker_size = 24,
                                    .axis_length = 72,
                                    .axis_reach = 8,
                                    .zoom_min = 0.05f,
                                    .zoom_max = 64,
                                    .distance_min = 0.05f,
                                    .distance_max = 5000,
                                    .wheel_zoom = 0.005f,
                                    .pinch_zoom = 1,
                                    .zoom_settle = 0.03f,
                                    .orbit_speed = 0.3f,
                                    .ground_pitch = 20,
                                    .field_of_view = 50,
                                    .frame_margin = 48,
                                    .frame_zoom = 4,
                                    .box_live = true};

static void within(float *v, float lo, float hi, float usual) {
  *v = isfinite(*v) ? spfx_clamp(*v, lo, hi) : usual;
}

void ses_feel_check(ses_feel *f) {
  const ses_feel *u = &first_feel;
  within(&f->drag_start, 0, 32, u->drag_start);
  within(&f->pick_slop, 0, 32, u->pick_slop);
  within(&f->marker_size, 0, 128, u->marker_size);
  within(&f->axis_length, 0, 512, u->axis_length);
  within(&f->axis_reach, 0, 64, u->axis_reach);
  within(&f->zoom_min, 0.001f, 1, u->zoom_min);
  within(&f->zoom_max, 1, 1024, u->zoom_max);
  within(&f->distance_min, 0.001f, 1, u->distance_min);
  within(&f->distance_max, 1, 100000, u->distance_max);
  within(&f->wheel_zoom, 0, 0.1f, u->wheel_zoom);
  within(&f->pinch_zoom, 0, 8, u->pinch_zoom);
  within(&f->zoom_settle, 0, 1, u->zoom_settle);
  within(&f->orbit_speed, 0, 4, u->orbit_speed);
  within(&f->ground_pitch, 0, 90, u->ground_pitch);
  within(&f->field_of_view, 10, 120, u->field_of_view);
  within(&f->frame_margin, 0, 512, u->frame_margin);
  within(&f->frame_zoom, 0.01f, 64, u->frame_zoom);
}

ses_feel *ses_view_feel(ses_session *ses) {
  return &ses->view.feel;
}

// ---- The lens ----

static float pixels_per_unit(const ses_session *ses, float zoom) {
  return ses->pixels_per_unit * zoom * ses->view.scale;
}

static float tan_half(const ses_session *ses) {
  return tanf(ses->view.feel.field_of_view * SPFX_DEG_TO_RAD * 0.5f);
}

static spfx_rect usable(spfx_rect r) {
  return r.w >= 1 && r.h >= 1 ? r : (spfx_rect){r.x, r.y, 1, 1};
}

static ses_lens lens_in(const ses_session *ses, const ses_pose *pose, spfx_rect rect) {
  const ses_view *v = &ses->view;
  ses_lens lens = {.right = {1, 0, 0},
                   .up = {0, 1, 0},
                   .forward = {0, 0, -1},
                   .field_of_view = v->feel.field_of_view,
                   .rect = usable(rect)};
  if (v->mode == SES_VIEW_2D) {
    lens.flat = true;
    lens.height = lens.rect.h / pixels_per_unit(ses, pose->zoom);
    lens.position = SPFX_VEC3(pose->center.x, pose->center.y, FLAT_DISTANCE);
    return lens;
  }
  spfx_quat turn = spfx_quat_from_euler(SPFX_VEC3(pose->pitch, pose->yaw, 0));
  lens.right = spfx_quat_rotate(turn, lens.right);
  lens.up = spfx_quat_rotate(turn, lens.up);
  lens.forward = spfx_quat_rotate(turn, lens.forward);
  lens.position = spfx_vec3_sub(pose->focus, spfx_vec3_scale(lens.forward, pose->distance));
  lens.height = 2 * pose->distance * tan_half(ses); // 2D layers are as large as what lies at the focus.
  return lens;
}

static ses_lens lens_of(const ses_session *ses, const ses_pose *pose) {
  return lens_in(ses, pose, ses->view.rect);
}

ses_lens ses_lens_edit(ses_session *ses) {
  ses_feel_check(&ses->view.feel);
  return lens_of(ses, &ses->view.pose);
}

ses_lens ses_lens_now(ses_session *ses) {
  ses_lens lens;
  spfx_world *world = ses_world(ses);
  if (ses_running(ses) &&
      ses_lens_of_camera(world, ses_game_camera(world, (spfx_entity){0}), usable(ses->view.rect), &lens))
    return lens;
  return ses_lens_edit(ses);
}

bool ses_view_compass(const ses_session *ses, spfx_vec3 out[3]) {
  if (!out || !ses->edit || ses_playing(ses) || ses->view.mode != SES_VIEW_3D) return false;
  ses_lens lens = lens_of(ses, &ses->view.pose);
  const spfx_vec3 axes[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
  for (int i = 0; i < 3; i++)
    out[i] = SPFX_VEC3(spfx_vec3_dot(axes[i], lens.right), spfx_vec3_dot(axes[i], lens.up),
                       -spfx_vec3_dot(axes[i], lens.forward));
  return true;
}

// ---- Moving it ----

void ses_camera_stop(ses_session *ses) {
  ses->view.zoom_left = 0;
  ses->view.moving = false;
  ses->view.shown = true;
}

void ses_camera_pan(ses_session *ses, spfx_vec2 pixels) {
  ses->view.moving = false;
  ses->view.shown = true;
  ses_lens lens = ses_lens_edit(ses);
  ses_pose *pose = &ses->view.pose;
  bool flat = ses->view.mode == SES_VIEW_2D;
  float unit = 1.0f / ses_lens_scale(&lens, flat ? lens.position : pose->focus);
  spfx_vec3 by =
      spfx_vec3_add(spfx_vec3_scale(lens.right, -pixels.x * unit), spfx_vec3_scale(lens.up, pixels.y * unit));
  if (flat)
    pose->center = spfx_vec2_add(pose->center, SPFX_VEC2(by.x, by.y));
  else
    pose->focus = spfx_vec3_add(pose->focus, by);
}

void ses_camera_orbit(ses_session *ses, spfx_vec2 pixels) {
  ses->view.moving = false;
  ses->view.shown = true;
  float turn = ses->view.feel.orbit_speed / ses->view.scale;
  ses_pose *pose = &ses->view.pose;
  ses_lens before = ses_lens_edit(ses);
  spfx_vec3 off = spfx_vec3_sub(pose->focus, ses->view.pivot);
  float x = spfx_vec3_dot(off, before.right), y = spfx_vec3_dot(off, before.up);
  float z = spfx_vec3_dot(off, before.forward);
  pose->yaw = fmodf(pose->yaw - pixels.x * turn, 360.0f);
  pose->pitch = spfx_clamp(pose->pitch - pixels.y * turn, -STEEPEST, STEEPEST);
  // What it turns around stays at the same pixel, also when that isn't the middle of the view.
  ses_lens after = ses_lens_edit(ses);
  off = spfx_vec3_add(spfx_vec3_scale(after.right, x),
                      spfx_vec3_add(spfx_vec3_scale(after.up, y), spfx_vec3_scale(after.forward, z)));
  pose->focus = spfx_vec3_add(ses->view.pivot, off);
}

// How far a zoom by `factor` may go.
static float allowed(const ses_session *ses, float factor) {
  const ses_view *v = &ses->view;
  if (v->mode == SES_VIEW_2D)
    return spfx_clamp(v->pose.zoom * factor, v->feel.zoom_min, v->feel.zoom_max) / v->pose.zoom;
  return v->pose.distance / spfx_clamp(v->pose.distance / factor, v->feel.distance_min, v->feel.distance_max);
}

// Where a zoom ends that keeps what is under the pixel there.
static ses_pose zoomed(const ses_session *ses, float factor, spfx_vec2 pixel) {
  factor = allowed(ses, factor);
  ses_pose pose = ses->view.pose;
  ses_lens lens = lens_of(ses, &pose);
  if (ses->view.mode == SES_VIEW_2D) {
    float unit = 1.0f / pixels_per_unit(ses, pose.zoom);
    spfx_vec2 off = {(pixel.x - lens.rect.x - lens.rect.w * 0.5f) * unit,
                     -(pixel.y - lens.rect.y - lens.rect.h * 0.5f) * unit};
    pose.center = spfx_vec2_add(pose.center, spfx_vec2_scale(off, 1 - 1 / factor));
    pose.zoom *= factor;
    return pose;
  }
  spfx_vec3 under;
  if (!ses_lens_on_plane(&lens, pixel, pose.focus, lens.forward, &under)) under = pose.focus;
  pose.focus = spfx_vec3_lerp(under, pose.focus, 1 / factor);
  pose.distance /= factor;
  return pose;
}

// Asks for a zoom that glides there.
static void zoom_towards(ses_session *ses, float doublings, spfx_vec2 pixel) {
  ses_view *v = &ses->view;
  v->moving = false;
  v->shown = true;
  v->zoom_left = logf(allowed(ses, expf(v->zoom_left + doublings * logf(2))));
  v->zoom_at = pixel;
  if (v->feel.zoom_settle > 0) return;
  v->pose = zoomed(ses, expf(v->zoom_left), pixel);
  v->zoom_left = 0;
}

static ses_pose between(const ses_pose *a, const ses_pose *b, float t) {
  return (ses_pose){
      .center = {spfx_lerp(a->center.x, b->center.x, t), spfx_lerp(a->center.y, b->center.y, t)},
      .zoom = a->zoom * powf(b->zoom / a->zoom, t),
      .focus = spfx_vec3_lerp(a->focus, b->focus, t),
      .yaw = spfx_lerp(a->yaw, b->yaw, t),
      .pitch = spfx_lerp(a->pitch, b->pitch, t),
      .distance = a->distance * powf(b->distance / a->distance, t)};
}

void ses_camera_update(ses_session *ses, float dt) {
  ses_view *v = &ses->view;
  if (ses->app) {
    float scale = spfx_get_window(ses->app).scale;
    v->scale = scale > 0 ? scale : 1;
  }
  ses_feel_check(&v->feel);
  if (!(dt > 0)) return;
  // Both go by the time that has passed, so they end in the same place however often this is called.
  if (v->zoom_left != 0) {
    float step =
        v->feel.zoom_settle > 0 ? v->zoom_left * (1 - exp2f(-dt / v->feel.zoom_settle)) : v->zoom_left;
    if (fabsf(v->zoom_left - step) < 1e-4f) step = v->zoom_left;
    v->pose = zoomed(ses, expf(step), v->zoom_at);
    v->zoom_left -= step;
  }
  if (v->moving) {
    v->move_time += dt;
    float t = spfx_min(v->move_time / v->move_seconds, 1);
    float left = 1 - t;
    v->pose = t < 1 ? between(&v->from, &v->to, 1 - left * left * left) : v->to;
    v->moving = t < 1;
  }
}

// ---- Bringing things into view ----

bool ses_nowhere(const ses_session *ses, ses_item item) {
  spfx_entity entity = ses_entity(ses, item);
  return entity.id && ses_kind_of(ses, entity) == SES_KIND_ENVIRONMENT &&
         !spfx_first_child(ses_world(ses), entity).id;
}

// The world box around those of the given things that have a place, or around everything there is to see.
static ses_box box_of(ses_session *ses, const ses_item *items, size_t count) {
  ses_lens lens = ses_lens_edit(ses);
  ses_box box = {0};
  if (!count) ses_bounds(ses, (spfx_entity){0}, &lens, &box);
  for (size_t i = 0; i < count; i++) {
    spfx_entity entity = spfx_find_stable(ses->edit, ses_stable(ses, items[i].id));
    if (entity.id && !ses_nowhere(ses, items[i])) ses_bounds(ses, entity, &lens, &box);
  }
  return box;
}

void ses_camera_orbit_begin(ses_session *ses) {
  size_t count;
  ses_item *items = ses_chosen(ses, &count);
  ses_box box = {0};
  if (count) box = box_of(ses, items, count);
  ses->view.pivot = box.any ? spfx_vec3_lerp(box.min, box.max, 0.5f) : ses->view.pose.focus;
}

static bool seen_at(const ses_lens *lens, const ses_extent *box, spfx_rect *out) {
  float x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY;
  for (int i = 0; i < 8; i++) {
    spfx_vec2 p;
    spfx_vec3 corner = {i & 1 ? box->max.x : box->min.x, i & 2 ? box->max.y : box->min.y,
                        i & 4 ? box->max.z : box->min.z};
    if (!ses_lens_to_pixel(lens, corner, &p)) return false;
    x0 = spfx_min(x0, p.x);
    y0 = spfx_min(y0, p.y);
    x1 = spfx_max(x1, p.x);
    y1 = spfx_max(y1, p.y);
  }
  *out = (spfx_rect){x0, y0, x1 - x0, y1 - y0};
  return true;
}

static spfx_vec2 middle_of(spfx_rect r) {
  return SPFX_VEC2(r.x + r.w * 0.5f, r.y + r.h * 0.5f);
}

// Where a box is on the screen, each kind through its own lens. False if some of it is behind the camera.
static bool seen_together(const ses_lens *lens, const ses_box *box, spfx_rect *out) {
  const ses_lens layers = lens->flat ? *lens : ses_lens_of_layers(lens);
  spfx_rect a, b;
  if (box->bodies.any && !seen_at(lens, &box->bodies, &a)) return false;
  if (box->flats.any && !seen_at(&layers, &box->flats, &b)) return false;
  if (!box->flats.any) b = a;
  if (!box->bodies.any) a = b;
  float x = spfx_min(a.x, b.x), y = spfx_min(a.y, b.y);
  *out = (spfx_rect){x, y, spfx_max(a.x + a.w, b.x + b.w) - x, spfx_max(a.y + a.h, b.y + b.h) - y};
  return box->any;
}

// What is at `at` is shown this many pixels further right and down.
static void shift(ses_pose *pose, const ses_lens *lens, spfx_vec3 at, spfx_vec2 pixels) {
  float unit = 1 / ses_lens_scale(lens, at);
  pose->center = SPFX_VEC2(pose->center.x - pixels.x * unit, pose->center.y + pixels.y * unit);
  pose->focus = spfx_vec3_add(pose->focus, spfx_vec3_add(spfx_vec3_scale(lens->right, -pixels.x * unit),
                                                         spfx_vec3_scale(lens->up, pixels.y * unit)));
}

ses_pose ses_view_shifted(ses_session *ses, const ses_item *item, ses_pose pose, spfx_vec2 pixels) {
  size_t count = 1;
  const ses_item *items = item ? item : ses_chosen(ses, &count);
  ses_box box = {0};
  if (count && ses->edit) box = box_of(ses, items, count);
  if (!box.any) return pose;
  ses_lens lens = lens_of(ses, &pose);
  if (box.layers) lens = ses_lens_of_layers(&lens);
  shift(&pose, &lens, spfx_vec3_lerp(box.min, box.max, 0.5f), pixels);
  return pose;
}

bool ses_view_measure(ses_session *ses, const ses_item *item, const ses_pose *pose, spfx_rect view,
                      spfx_rect part, ses_measure *out) {
  if (!ses->edit || ses_playing(ses)) return false;
  ses_feel_check(&ses->view.feel);
  ses_lens lens = lens_in(ses, pose, view);
  size_t count = 1;
  const ses_item *items = item ? item : ses_chosen(ses, &count);
  *out = (ses_measure){0};
  bool any = false;
  for (size_t i = 0; i < count; i++) {
    ses_measure one;
    if (!ses_measure_one(ses, ses_entity(ses, items[i]), &lens, part, &one)) continue;
    spfx_rect r = one.bounds, a = any ? out->bounds : r;
    float x = spfx_min(a.x, r.x), y = spfx_min(a.y, r.y);
    out->bounds = (spfx_rect){x, y, spfx_max(a.x + a.w, r.x + r.w) - x, spfx_max(a.y + a.h, r.y + r.h) - y};
    out->area += one.area;
    out->inside += one.inside;
    any = true;
  }
  return any;
}

// How far a stretch has to move to lie within another. If it is too long, its middle goes to the other's
// middle: that of the thing, which from near isn't halfway between its ends.
static float shift_into(float at, float size, float middle, float free_at, float free_size) {
  if (size > free_size) return free_at + free_size * 0.5f - middle;
  if (at < free_at) return free_at - at;
  return at + size > free_at + free_size ? free_at + free_size - (at + size) : 0;
}

// 2D layers in a 3D view look down -Z from wherever the camera is, so it goes above their middle.
static void frame_layers(ses_session *ses, ses_pose *to, const ses_box *box, spfx_rect room, spfx_vec2 off,
                         bool zoom) {
  const ses_view *v = &ses->view;
  ses_lens turned = lens_of(ses, to), lens = ses_lens_of_layers(&turned);
  spfx_vec3 size = spfx_vec3_sub(box->max, box->min), middle = spfx_vec3_lerp(box->min, box->max, 0.5f);
  if (zoom) {
    float w = fabsf(lens.right.x) * size.x + fabsf(lens.right.y) * size.y;
    float h = fabsf(lens.up.x) * size.x + fabsf(lens.up.y) * size.y;
    float least = 1 / pixels_per_unit(ses, spfx_min(v->feel.frame_zoom, v->feel.zoom_max));
    float unit = spfx_max(least, spfx_max(w / spfx_max(room.w, 1), h / spfx_max(room.h, 1)));
    to->distance =
        spfx_clamp(unit * lens.rect.h / (2 * tan_half(ses)), v->feel.distance_min, v->feel.distance_max);
    turned = lens_of(ses, to);
    lens = ses_lens_of_layers(&turned);
  }
  float unit = lens.height / lens.rect.h;
  spfx_vec3 by = spfx_vec3_sub(middle, lens.position);
  by = spfx_vec3_add(by, spfx_vec3_scale(lens.right, -off.x * unit));
  by = spfx_vec3_add(by, spfx_vec3_scale(lens.up, off.y * unit));
  to->focus.x += by.x;
  to->focus.y += by.y;
}

// Or so near one of its sides that nothing else would be in view.
static bool stands_in(spfx_vec3 eye, const ses_box *box) {
  spfx_vec3 from = spfx_vec3_sub(eye, spfx_vec3_lerp(box->min, box->max, 0.5f));
  spfx_vec3 size = spfx_vec3_sub(box->max, box->min);
  const float more = 0.55f, near = 0.1f; // Of its size, and metres.
  return fabsf(from.x) < size.x * more + near && fabsf(from.y) < size.y * more + near &&
         fabsf(from.z) < size.z * more + near;
}

static ses_pose framed(ses_session *ses, spfx_rect free, bool zoom, const ses_box *box);

// Brings both kinds to the middle of the room from this distance. False if they don't fit into it.
static bool fit_from(const ses_session *ses, float distance, const ses_box *box, spfx_rect room,
                     ses_pose *to) {
  const spfx_vec2 middle = middle_of(room);
  to->distance = distance;
  to->focus = spfx_vec3_lerp(box->min, box->max, 0.5f);
  spfx_rect seen;
  // A step moves the two kinds by different ways, so it leaves a part of itself.
  for (int i = 0; i < 16; i++) {
    ses_lens lens = lens_of(ses, to);
    if (!seen_together(&lens, box, &seen)) return false;
    const spfx_vec2 at = middle_of(seen);
    shift(to, &lens, to->focus, SPFX_VEC2(middle.x - at.x, middle.y - at.y));
  }
  return seen.w <= room.w && seen.h <= room.h;
}

// Models and 2D layers together. On the screen they lie apart by the same way from any distance, so the
// nearest one from which both fit has to be found. Where that would make dots of them, only the larger kind
// is shown.
static ses_pose frame_mixed(ses_session *ses, spfx_rect free, const ses_box *box, spfx_rect room) {
  const ses_feel *feel = &ses->view.feel;
  const float most = 4; // Times the distance that would do for all of it in one place.
  const ses_extent all = {true, box->min, box->max};
  const float a = spfx_vec3_distance(box->bodies.min, box->bodies.max);
  const float b = spfx_vec3_distance(box->flats.min, box->flats.max);
  const ses_box together = {.any = true, .min = all.min, .max = all.max, .bodies = all};
  const ses_box bodies = {.any = true, .min = box->bodies.min, .max = box->bodies.max, .bodies = box->bodies};
  const ses_box flats = {
      .any = true, .layers = true, .min = box->flats.min, .max = box->flats.max, .flats = box->flats};
  const ses_pose larger = framed(ses, free, true, b > a ? &flats : &bodies);
  ses_pose to = larger;
  float near = spfx_max(larger.distance * 0.25f, feel->distance_min);
  float far = spfx_min(framed(ses, free, true, &together).distance * most, feel->distance_max);
  // Layers look the same from behind, so there they move against the models.
  const ses_lens lens = lens_of(ses, &to), layers = ses_lens_of_layers(&lens);
  bool alike = spfx_vec3_dot(lens.right, layers.right) > 0.3f;
  if (!alike || !fit_from(ses, far, box, room, &to)) return larger;
  for (int i = 0; i < 16; i++) {
    float between = sqrtf(near * far);
    if (fit_from(ses, between, box, room, &to))
      far = between;
    else
      near = between;
  }
  fit_from(ses, far, box, room, &to);
  return to;
}

static ses_pose framed(ses_session *ses, spfx_rect free, bool zoom, const ses_box *box) {
  spfx_vec3 min = box->min, max = box->max;
  const ses_view *v = &ses->view;
  const bool mixed = v->mode == SES_VIEW_3D && box->bodies.any && box->flats.any;
  ses_pose to = v->pose;
  float margin = v->feel.frame_margin * v->scale;
  margin = spfx_min(margin, spfx_min(free.w, free.h) * 0.25f);
  spfx_rect room = {free.x + margin, free.y + margin, free.w - 2 * margin, free.h - 2 * margin};
  spfx_vec3 middle = spfx_vec3_lerp(min, max, 0.5f);
  spfx_vec2 off = {room.x + room.w * 0.5f - (v->rect.x + v->rect.w * 0.5f),
                   room.y + room.h * 0.5f - (v->rect.y + v->rect.h * 0.5f)};
  if (!zoom) {
    ses_lens lens = ses_lens_edit(ses);
    if (box->layers) lens = ses_lens_of_layers(&lens);
    spfx_rect seen;
    spfx_vec2 at;
    bool visible = seen_together(&lens, box, &seen) && ses_lens_to_pixel(&lens, middle, &at);
    if (mixed) at = middle_of(seen);
    bool inside = visible && seen.x >= free.x && seen.y >= free.y && seen.x + seen.w <= free.x + free.w &&
                  seen.y + seen.h <= free.y + free.h;
    if (inside) return to;
    if (visible) {
      shift(&to, &lens, middle,
            SPFX_VEC2(shift_into(seen.x, seen.w, at.x, room.x, room.w),
                      shift_into(seen.y, seen.h, at.y, room.y, room.h)));
      return to;
    }
  }
  if (v->mode == SES_VIEW_2D) {
    float w = max.x - min.x, h = max.y - min.y, most = spfx_min(v->feel.frame_zoom, v->feel.zoom_max);
    if (zoom) {
      float one = pixels_per_unit(ses, 1);
      float fit = spfx_min(w > 0 ? room.w / (w * one) : most, h > 0 ? room.h / (h * one) : most);
      to.zoom = spfx_clamp(fit, v->feel.zoom_min, spfx_max(most, v->feel.zoom_min));
    }
    float unit = 1 / pixels_per_unit(ses, to.zoom);
    to.center = SPFX_VEC2(middle.x - off.x * unit, middle.y + off.y * unit);
    return to;
  }
  if (mixed) return frame_mixed(ses, free, box, room);
  if (box->layers) {
    frame_layers(ses, &to, box, room, off, zoom);
    return to;
  }
  if (zoom) {
    float radius = spfx_max(spfx_vec3_distance(min, max) * 0.5f, 0.5f);
    float part = spfx_max(spfx_min(room.w, room.h), 1) / usable(v->rect).h; // Of the height that is free.
    to.distance =
        spfx_clamp(radius / (sinf(atanf(tan_half(ses) * part))), v->feel.distance_min, v->feel.distance_max);
  }
  ses_lens lens = lens_of(ses, &to);
  float unit = 2 * to.distance * tan_half(ses) / lens.rect.h;
  to.focus = spfx_vec3_add(middle, spfx_vec3_add(spfx_vec3_scale(lens.right, -off.x * unit),
                                                 spfx_vec3_scale(lens.up, off.y * unit)));
  if (!zoom && stands_in(lens_of(ses, &to).position, box)) return framed(ses, free, true, box);
  return to;
}

// What the camera shows of a window of the project's shape, as large as fits into a part of the view.
static bool frame_camera(ses_session *ses, spfx_rect free, ses_pose *to) {
  const ses_view *v = &ses->view;
  ses_lens game;
  if (!ses_lens_of_camera(ses->edit, ses_game_camera(ses->edit, v->camera), usable(free), &game))
    return false;
  // A view with depth is measured where the scene is: at the plane of 2D, or around the middle of everything.
  float depth = 10;
  ses_box box = box_of(ses, NULL, 0);
  if (v->mode == SES_VIEW_2D && game.forward.z < -1e-3f && game.position.z > 0) {
    depth = -game.position.z / game.forward.z;
  } else if (box.any) {
    spfx_vec3 away = spfx_vec3_sub(spfx_vec3_lerp(box.min, box.max, 0.5f), game.position);
    float along = spfx_vec3_dot(away, game.forward);
    if (along > v->feel.distance_min) depth = along;
  }
  spfx_vec3 focus = spfx_vec3_add(game.position, spfx_vec3_scale(game.forward, depth));
  float height = game.flat ? game.height : 2 * depth * tanf(game.field_of_view * SPFX_DEG_TO_RAD * 0.5f);
  float width = height * ses->window_shape;
  float unit = spfx_max(width / free.w, height / free.h); // World units for each pixel.
  spfx_vec2 off = {free.x + free.w * 0.5f - (v->rect.x + v->rect.w * 0.5f),
                   free.y + free.h * 0.5f - (v->rect.y + v->rect.h * 0.5f)};
  if (!(unit > 0) || !isfinite(unit) || !isfinite(spfx_vec3_length(focus))) return false;
  if (v->mode == SES_VIEW_2D) {
    to->zoom = spfx_clamp(1 / (unit * pixels_per_unit(ses, 1)), v->feel.zoom_min, v->feel.zoom_max);
    unit = 1 / pixels_per_unit(ses, to->zoom);
    to->center = SPFX_VEC2(focus.x - off.x * unit, focus.y + off.y * unit);
    return true;
  }
  // Straight up or down, the top of the picture says which way it is turned.
  bool upright = fabsf(game.forward.y) > 0.999f;
  spfx_vec3 ahead = upright ? spfx_vec3_scale(game.up, game.forward.y < 0 ? 1.0f : -1.0f) : game.forward;
  to->yaw = atan2f(-ahead.x, -ahead.z) * SPFX_RAD_TO_DEG;
  to->pitch = spfx_clamp(asinf(spfx_clamp(game.forward.y, -1, 1)) * SPFX_RAD_TO_DEG, -STEEPEST, STEEPEST);
  to->distance =
      spfx_clamp(unit * usable(v->rect).h / (2 * tan_half(ses)), v->feel.distance_min, v->feel.distance_max);
  ses_lens lens = lens_of(ses, to);
  unit = lens.height / lens.rect.h;
  to->focus = spfx_vec3_add(focus, spfx_vec3_add(spfx_vec3_scale(lens.right, -off.x * unit),
                                                 spfx_vec3_scale(lens.up, off.y * unit)));
  return true;
}

static void go_to(ses_session *ses, ses_pose to, float seconds) {
  ses_camera_stop(ses);
  ses_view *v = &ses->view;
  if (!(seconds > 0)) {
    v->pose = to;
    return;
  }
  v->from = v->pose;
  v->to = to;
  v->move_time = 0;
  v->move_seconds = seconds;
  v->moving = memcmp(&v->from, &v->to, sizeof(ses_pose)) != 0;
}

// The part of the view that something is to be shown in. False: there is nothing to show it in.
static bool free_part(const ses_session *ses, spfx_rect *free) {
  if (!ses->edit || ses_playing(ses)) return false;
  if (!(free->w >= 1) || !(free->h >= 1)) *free = ses->view.rect;
  return free->w >= 1 && free->h >= 1;
}

void ses_view_frame(ses_session *ses, spfx_rect free, bool zoom, float seconds) {
  if (!free_part(ses, &free)) return;
  size_t count;
  ses_item *items = ses_chosen(ses, &count);
  ses_box box = box_of(ses, items, count);
  if (box.any) go_to(ses, framed(ses, free, zoom, &box), seconds);
}

void ses_view_frame_camera(ses_session *ses, spfx_rect free, float seconds) {
  if (!free_part(ses, &free)) return;
  ses_pose to = ses->view.pose;
  if (!frame_camera(ses, free, &to)) {
    ses_box box = box_of(ses, NULL, 0);
    if (!box.any) return;
    to = framed(ses, free, true, &box);
  }
  go_to(ses, to, seconds);
}

ses_pose ses_view_pose(const ses_session *ses) {
  const ses_view *v = &ses->view;
  return v->moving ? v->to : v->zoom_left != 0 ? zoomed(ses, expf(v->zoom_left), v->zoom_at) : v->pose;
}

ses_pose ses_view_pose_now(const ses_session *ses) {
  return ses->view.pose;
}

void ses_view_set_pose(ses_session *ses, ses_pose pose) {
  if (ses_playing(ses)) return;
  const ses_feel *feel = &ses->view.feel;
  pose.zoom = spfx_clamp(pose.zoom, feel->zoom_min, feel->zoom_max);
  pose.distance = spfx_clamp(pose.distance, feel->distance_min, feel->distance_max);
  go_to(ses, pose, 0);
}

// ---- Modes, zoom and grid ----

// A scene opens in 3D if its camera has depth, or if it has models and no sprites.
static ses_view_mode mode_of(ses_session *ses) {
  spfx_entity camera = ses_game_camera(ses->edit, ses->view.camera);
  if (camera.id)
    return spfx_camera_get(ses->edit, camera)->projection == SPFX_PROJECTION_PERSPECTIVE ? SES_VIEW_3D
                                                                                         : SES_VIEW_2D;
  return spfx_count(ses->edit, SPFX_TYPE_MESH) && !spfx_count(ses->edit, SPFX_TYPE_SPRITE) ? SES_VIEW_3D
                                                                                           : SES_VIEW_2D;
}

void ses_camera_reset(ses_session *ses) {
  ses_view *v = &ses->view;
  if (!(v->scale > 0)) v->scale = 1;
  if (!(v->feel.zoom_max > 0)) v->feel = first_feel;
  v->pose = (ses_pose){.zoom = 1, .distance = 10, .yaw = START_YAW, .pitch = START_PITCH};
  v->camera = (spfx_entity){0};
  v->mode = mode_of(ses);
  v->moving = false;
  v->zoom_left = 0;
  if (!(v->last_snap > 0)) v->last_snap = 1;
  v->shown = false;
  v->looked = false;
  v->seeking = false;
}

// The first look at a scene is that of its camera. What it shows may still be loading, so this is tried again
// until all sizes are known or the person begins to work: moves the camera, presses into the view or changes
// something.
static void first_look(ses_session *ses) {
  ses_view *v = &ses->view;
  if (v->shown || ses_playing(ses)) return;
  // Framed anew after a change, what is being moved would move the frame, and run from the hand.
  if (v->looked && (spfx_doc_step_open(ses->store) || spfx_store_dirty(ses->store, ses->scene))) {
    v->shown = true;
    return;
  }
  ses_view_frame_camera(ses, v->rect, 0);
  if (v->seeking) ses_view_frame(ses, v->rect, false, 0);
  v->looked = v->rect.w >= 1 && v->rect.h >= 1;
  v->shown = !ses->waiting && v->looked;
}

void ses_view_set_rect(ses_session *ses, spfx_rect r) {
  // To whole pixels, as the renderer does it, so that outlines sit exactly on what is drawn.
  float x = floorf(r.x + 0.5f), y = floorf(r.y + 0.5f);
  spfx_rect rect = {x, y, floorf(r.x + r.w + 0.5f) - x, floorf(r.y + r.h + 0.5f) - y};
  if (!isfinite(rect.x) || !isfinite(rect.y) || !isfinite(rect.w) || !isfinite(rect.h)) return;
  ses->view.rect = rect;
  first_look(ses);
}

ses_view_mode ses_view_get_mode(const ses_session *ses) {
  return ses->view.mode;
}

void ses_view_set_mode(ses_session *ses, ses_view_mode mode) {
  ses_view *v = &ses->view;
  if (v->mode == mode || ses_playing(ses)) return;
  ses_settle(ses);
  ses_camera_stop(ses);
  ses_pose *pose = &v->pose;
  // What was in the middle stays there, at the same size. With depth the pictures in layers lie flat before
  // the camera itself, and all else around the point it looks at.
  const spfx_rect r = usable(v->rect);
  float pixels = r.h / (2 * tan_half(ses));
  bool layer = ses_layer_at(ses, SPFX_VEC2(r.x + r.w * 0.5f, r.y + r.h * 0.5f));
  if (mode == SES_VIEW_3D) {
    pose->focus = SPFX_VEC3(pose->center.x, pose->center.y, 0);
    pose->distance =
        spfx_clamp(pixels / pixels_per_unit(ses, pose->zoom), v->feel.distance_min, v->feel.distance_max);
    v->mode = mode;
    spfx_vec3 eye = lens_of(ses, pose).position;
    if (layer) pose->focus = SPFX_VEC3(2 * pose->focus.x - eye.x, 2 * pose->focus.y - eye.y, 0);
  } else {
    spfx_vec3 eye = lens_of(ses, pose).position;
    pose->center = layer ? SPFX_VEC2(eye.x, eye.y) : SPFX_VEC2(pose->focus.x, pose->focus.y);
    pose->zoom =
        spfx_clamp(pixels / pose->distance / pixels_per_unit(ses, 1), v->feel.zoom_min, v->feel.zoom_max);
    v->mode = mode;
  }
}

float ses_view_zoom(const ses_session *ses) {
  const ses_view *v = &ses->view;
  if (v->mode == SES_VIEW_2D) return v->pose.zoom;
  return usable(v->rect).h / (2 * tan_half(ses) * v->pose.distance) / pixels_per_unit(ses, 1);
}

void ses_view_set_zoom(ses_session *ses, float zoom) {
  if (!isfinite(zoom) || !(zoom > 0) || ses_playing(ses)) return;
  ses_camera_stop(ses);
  spfx_rect r = ses->view.rect;
  ses->view.pose = zoomed(ses, zoom / ses_view_zoom(ses), SPFX_VEC2(r.x + r.w * 0.5f, r.y + r.h * 0.5f));
}

void ses_view_set_grid(ses_session *ses, bool on, spfx_color color) {
  ses->view.grid = on;
  ses->view.grid_color = color;
}

float ses_view_snap(const ses_session *ses) {
  return ses->view.snap;
}

void ses_view_set_snap(ses_session *ses, float snap) {
  ses->view.snap = isfinite(snap) && snap > 0 ? snap : 0;
  if (ses->view.snap > 0) ses->view.last_snap = snap;
}

void ses_view_scroll(ses_session *ses, const ses_pointer *pointer, spfx_vec2 delta, float pinch) {
  if (ses_playing(ses) || !isfinite(delta.x) || !isfinite(delta.y) || !isfinite(pinch)) return;
  const ses_feel *feel = &ses->view.feel;
  if (pinch > -0.9f && pinch != 0) { // The fingers are already smooth, so nothing glides.
    ses->view.moving = false;
    ses->view.shown = true;
    ses->view.pose = zoomed(ses, powf(1 + pinch, feel->pinch_zoom), pointer->position);
  }
  if (delta.x == 0 && delta.y == 0) return;
  if (ses->view.mode == SES_VIEW_2D && pointer->shift && delta.x == 0) delta = SPFX_VEC2(delta.y, 0);
  bool zoom = ses->view.mode == SES_VIEW_2D ? pointer->command : !pointer->shift;
  if (zoom)
    zoom_towards(ses, delta.y * feel->wheel_zoom, pointer->position);
  else
    ses_camera_pan(ses, spfx_vec2_scale(delta, ses->view.scale));
}

// ---- Drawing ----

void ses_view_draw(ses_session *ses) {
  if (!ses->app) return;
  // Until the game is there, the scene stays as it was seen, so nothing flashes.
  if (ses_running(ses)) {
    spfx_render_view(ses->app, &(spfx_view_desc){.rect = ses->view.rect});
    return;
  }
  if (!ses->edit || ses->view.rect.w < 1 || ses->view.rect.h < 1) return;
  ses_view *v = &ses->view;
  if (!spfx_alive(ses->edit, v->camera)) {
    v->camera = spfx_spawn(ses->edit, NULL);
    spfx_camera_add(ses->edit, v->camera, NULL);
  }
  ses_lens lens = ses_lens_edit(ses);
  spfx_transform place = {.position = lens.position,
                          .rotation =
                              lens.flat ? SPFX_VEC3(0, 0, 0) : SPFX_VEC3(v->pose.pitch, v->pose.yaw, 0),
                          .scale = {1, 1, 1}};
  float near_plane = lens.flat ? 0.1f : spfx_clamp(v->pose.distance * 0.01f, 0.001f, 0.1f);
  spfx_camera camera = {.projection = lens.flat ? SPFX_PROJECTION_ORTHOGRAPHIC : SPFX_PROJECTION_PERSPECTIVE,
                        .fov = lens.field_of_view,
                        .height = lens.height,
                        .near_plane = near_plane,
                        .far_plane = lens.flat ? 2 * FLAT_DISTANCE : spfx_max(1000, v->pose.distance * 20),
                        .priority = INT32_MIN,
                        .background = spfx_camera_get(ses->edit, v->camera)->background};
  // The scene is shown on the background its own camera gives it.
  spfx_entity own = ses_game_camera(ses->edit, v->camera);
  if (own.id) camera.background = spfx_camera_get(ses->edit, own)->background;
  if (memcmp(&place, spfx_transform_get(ses->edit, v->camera), sizeof(place)) != 0)
    *spfx_transform_edit(ses->edit, v->camera) = place;
  if (memcmp(&camera, spfx_camera_get(ses->edit, v->camera), sizeof(camera)) != 0)
    *spfx_camera_edit(ses->edit, v->camera) = camera;
  spfx_render_view(ses->app, &(spfx_view_desc){.world = ses->edit,
                                               .camera = v->camera,
                                               .rect = v->rect,
                                               .grid = v->grid ? v->grid_color : (spfx_color){0}});
}

bool ses_view_to_pixel(ses_session *ses, spfx_vec3 point, spfx_vec2 *out) {
  ses_lens lens = ses_lens_now(ses);
  return ses_lens_to_pixel(&lens, point, out);
}
