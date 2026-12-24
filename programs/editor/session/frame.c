// Where the editor's camera has to stand to show something: brought close, moved into the part of the view
// that is free, or in the same place when a flat view gets depth and loses it.
#include "internal.h"

#include <spfx/camera.h>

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

// Around a thing, or the selection. Unlike above, no selection is nothing.
static ses_box box_about(ses_session *ses, const ses_item *item) {
  size_t count = 1;
  const ses_item *items = item ? item : ses_chosen(ses, &count);
  return count && ses->edit ? box_of(ses, items, count) : (ses_box){0};
}

void ses_camera_orbit_begin(ses_session *ses) {
  const ses_box box = box_about(ses, NULL);
  ses->view.pivot = box.any ? spfx_vec3_lerp(box.min, box.max, 0.5f) : ses->view.pose.focus;
}

// ---- Where things are on the screen ----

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

static spfx_vec3 centre_of(const ses_extent *e) {
  return spfx_vec3_lerp(e->min, e->max, 0.5f);
}

// Where a box is on the screen, each kind through its own lens. False if some of it is behind the camera.
static bool seen_together(const ses_lens *lens, const ses_box *box, spfx_rect *out) {
  const ses_lens layers = lens->flat ? *lens : ses_lens_of_layers(lens);
  spfx_rect a, b;
  if (!box->any) return false;
  if (box->bodies.any && !seen_at(lens, &box->bodies, &a)) return false;
  if (box->flats.any && !seen_at(&layers, &box->flats, &b)) return false;
  if (!box->flats.any) b = a;
  if (!box->bodies.any) a = b;
  float x = spfx_min(a.x, b.x), y = spfx_min(a.y, b.y);
  *out = (spfx_rect){x, y, spfx_max(a.x + a.w, b.x + b.w) - x, spfx_max(a.y + a.h, b.y + b.h) - y};
  return true;
}

// Only the pictures in layers of it, or only the models, whichever take more room.
static ses_box larger_kind(const ses_box *box) {
  const ses_extent *a = &box->bodies, *b = &box->flats;
  bool flats = b->any && (!a->any || spfx_vec3_distance(b->min, b->max) > spfx_vec3_distance(a->min, a->max));
  const ses_extent *of = flats ? b : a;
  ses_box out = {.any = of->any, .layers = flats, .min = of->min, .max = of->max};
  *(flats ? &out.flats : &out.bodies) = *of;
  return out;
}

bool ses_view_measure(ses_session *ses, const ses_item *item, const ses_pose *pose, spfx_rect view,
                      spfx_rect part, ses_measure *out) {
  if (!ses->edit || ses_playing(ses)) return false;
  ses_feel_check(&ses->view.feel);
  ses_lens lens = ses_lens_in(ses, pose, view);
  size_t count = 1;
  const ses_item *items = item ? item : ses_chosen(ses, &count);
  *out = (ses_measure){0};
  ses->view.measured += count;
  bool any = false;
  for (size_t i = 0; i < count; i++) {
    ses_measure one;
    const bool seen = ses_measure_one(ses, ses_entity(ses, items[i]), &lens, part, &one);
    out->behind |= one.behind;
    if (!seen) continue;
    spfx_rect r = one.bounds, a = any ? out->bounds : r;
    float x = spfx_min(a.x, r.x), y = spfx_min(a.y, r.y);
    out->bounds = (spfx_rect){x, y, spfx_max(a.x + a.w, r.x + r.w) - x, spfx_max(a.y + a.h, r.y + r.h) - y};
    out->area += one.area;
    out->inside += one.inside;
    any = true;
  }
  return any;
}

uint64_t ses_view_measured(const ses_session *ses) {
  return ses->view.measured;
}

// ---- Moving things on the screen ----

// What is at `at` is shown this many pixels further right and down.
static void shift(ses_pose *pose, const ses_lens *lens, spfx_vec3 at, spfx_vec2 pixels) {
  float unit = 1 / ses_lens_scale(lens, at);
  pose->center = SPFX_VEC2(pose->center.x - pixels.x * unit, pose->center.y + pixels.y * unit);
  pose->focus = spfx_vec3_add(pose->focus, spfx_vec3_add(spfx_vec3_scale(lens->right, -pixels.x * unit),
                                                         spfx_vec3_scale(lens->up, pixels.y * unit)));
}

ses_pose ses_view_shifted(ses_session *ses, const ses_item *item, ses_pose pose, spfx_vec2 pixels) {
  const ses_box box = box_about(ses, item);
  if (!box.any) return pose;
  ses_lens lens = ses_lens_at(ses, &pose);
  if (box.layers) lens = ses_lens_of_layers(&lens);
  spfx_vec3 at = spfx_vec3_lerp(box.min, box.max, 0.5f);
  // Layers and models have no middle in common, and what lies behind the camera has none on the screen.
  spfx_vec2 seen;
  if ((box.bodies.any && box.flats.any) || !ses_lens_to_pixel(&lens, at, &seen)) at = pose.focus;
  shift(&pose, &lens, at, pixels);
  return pose;
}

// Several steps to one place. What stands nearer than the point that a step is measured by, or lies flat
// while the camera is turned, moves by more or less than was asked, so each step goes by what the last did.
typedef struct steps {
  int taken;
  spfx_vec2 gain, asked, last;
} steps;

static float learnt(float gain, float asked, float moved) {
  if (fabsf(asked) < 1 || !(asked * moved > 0)) return gain; // Too little to tell.
  return spfx_clamp(asked / moved, 0.02f, 50);
}

// What to ask for so that what is at `at` moves by `left`.
static spfx_vec2 next_step(steps *s, spfx_vec2 at, spfx_vec2 left) {
  if (!s->taken++) s->gain = SPFX_VEC2(1, 1);
  s->gain.x = learnt(s->gain.x, s->asked.x, at.x - s->last.x);
  s->gain.y = learnt(s->gain.y, s->asked.y, at.y - s->last.y);
  s->last = at;
  s->asked = SPFX_VEC2(left.x * s->gain.x, left.y * s->gain.y);
  return s->asked;
}

// How far a stretch has to move to lie within another. If it is too long, its middle goes to the other's
// middle: that of the thing, which from near isn't halfway between its ends.
static float shift_into(float at, float size, float middle, float free_at, float free_size) {
  if (size > free_size) return free_at + free_size * 0.5f - middle;
  if (at < free_at) return free_at - at;
  return at + size > free_at + free_size ? free_at + free_size - (at + size) : 0;
}

static spfx_vec2 way_into(spfx_rect seen, spfx_vec2 middle, spfx_rect room) {
  return SPFX_VEC2(shift_into(seen.x, seen.w, middle.x, room.x, room.w),
                   shift_into(seen.y, seen.h, middle.y, room.y, room.h));
}

// Moves the view until pictures in layers and models together lie in the room: in its middle, or by the
// shortest way. False if they can't, being larger or partly behind the camera.
static bool settle(const ses_session *ses, const ses_box *box, spfx_rect room, bool centred, ses_pose *pose) {
  const spfx_vec2 middle = middle_of(room);
  steps s = {0};
  for (;;) {
    const ses_lens lens = ses_lens_at(ses, pose);
    spfx_rect seen;
    if (!seen_together(&lens, box, &seen)) return false;
    const spfx_vec2 at = middle_of(seen);
    spfx_vec2 left = centred ? spfx_vec2_sub(middle, at) : way_into(seen, at, room);
    if (fabsf(left.x) + fabsf(left.y) < 0.1f || s.taken == 24) {
      left = way_into(seen, at, room);
      return seen.w <= room.w + 0.5f && seen.h <= room.h + 0.5f && fabsf(left.x) + fabsf(left.y) < 1;
    }
    shift(pose, &lens, pose->focus, next_step(&s, at, left));
  }
}

// ---- Bringing things into view ----

// 2D layers in a 3D view look down -Z from wherever the camera is, so it goes above their middle.
static void frame_layers(ses_session *ses, ses_pose *to, const ses_box *box, spfx_rect room, spfx_vec2 off,
                         bool zoom) {
  const ses_view *v = &ses->view;
  ses_lens turned = ses_lens_at(ses, to), lens = ses_lens_of_layers(&turned);
  spfx_vec3 size = spfx_vec3_sub(box->max, box->min), middle = spfx_vec3_lerp(box->min, box->max, 0.5f);
  if (zoom) {
    float w = fabsf(lens.right.x) * size.x + fabsf(lens.right.y) * size.y;
    float h = fabsf(lens.up.x) * size.x + fabsf(lens.up.y) * size.y;
    float least = 1 / ses_pixels_per_unit(ses, spfx_min(v->feel.frame_zoom, v->feel.zoom_max));
    float unit = spfx_max(least, spfx_max(w / spfx_max(room.w, 1), h / spfx_max(room.h, 1)));
    to->distance =
        spfx_clamp(unit * lens.rect.h / (2 * ses_tan_half(ses)), v->feel.distance_min, v->feel.distance_max);
    turned = ses_lens_at(ses, to);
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

static ses_pose framed(ses_session *ses, const ses_pose *from, spfx_rect free, bool zoom, const ses_box *box);

// The free part for what has no room with the usual margin. A hair less, so that nothing is cut off by
// rounding.
static spfx_rect tight(spfx_rect free) {
  return (spfx_rect){free.x + 1, free.y + 1, spfx_max(free.w - 2, 1), spfx_max(free.h - 2, 1)};
}

// Both kinds in the middle of the room from this distance to the models. The nearer they are, compared with
// the point that the camera looks at, the less the two kinds lie apart. False if they don't fit into the
// room.
typedef struct fitting {
  const ses_box *box;
  spfx_rect room;
  float nearer; // 1: they are at that point.
} fitting;

static bool fit_from(const ses_session *ses, float distance, const fitting *f, ses_pose *to) {
  to->distance = spfx_min(distance / f->nearer, ses->view.feel.distance_max);
  const ses_lens lens = ses_lens_at(ses, to);
  to->focus = spfx_vec3_add(centre_of(&f->box->bodies),
                            spfx_vec3_scale(lens.forward, to->distance - to->distance * f->nearer));
  return settle(ses, f->box, f->room, true, to);
}

// First with the usual margin, then without it, and then with the models nearer to the camera than they would
// be by themselves. False if they have no room together in any of these ways.
static bool find_room(const ses_session *ses, float distance, spfx_rect free, fitting *f, ses_pose *to) {
  enum { WAYS = 5 };
  static const float nearer[WAYS] = {1, 1, 0.85f, 0.7f, 0.55f};
  const ses_pose from = *to;
  for (int i = 0; i < WAYS; i++) {
    if (i) f->room = tight(free);
    f->nearer = nearer[i];
    *to = from;
    if (fit_from(ses, distance, f, to)) return true;
  }
  return false;
}

static bool is_a_dot(const ses_session *ses, const ses_pose *pose, const ses_box *box) {
  ses_lens lens = ses_lens_at(ses, pose);
  if (box->layers) lens = ses_lens_of_layers(&lens);
  spfx_rect seen;
  return seen_together(&lens, box, &seen) &&
         spfx_max(seen.w, seen.h) < ses->view.feel.frame_least * ses->view.scale;
}

// Models and 2D layers together. On the screen they lie apart by the same way from any distance, so the
// nearest one from which both fit has to be found. Where that would make dots of them, only the larger kind
// is shown.
static ses_pose frame_mixed(ses_session *ses, const ses_pose *from, spfx_rect free, const ses_box *box,
                            spfx_rect room) {
  const ses_feel *feel = &ses->view.feel;
  const float most = 4; // Times the distance that would do for all of it in one place.
  const ses_extent all = {true, box->min, box->max};
  const ses_box together = {.any = true, .min = all.min, .max = all.max, .bodies = all};
  const ses_box one = larger_kind(box);
  const ses_pose larger = framed(ses, from, free, true, &one);
  ses_pose to = larger;
  float near = spfx_max(larger.distance * 0.25f, feel->distance_min);
  float far = spfx_min(framed(ses, from, free, true, &together).distance * most, feel->distance_max);
  // Layers look the same from behind, so there they move against the models.
  const ses_lens lens = ses_lens_at(ses, &to), layers = ses_lens_of_layers(&lens);
  bool alike = spfx_vec3_dot(lens.right, layers.right) > 0.3f;
  fitting f = {.box = box, .room = room};
  if (!alike || !find_room(ses, far, free, &f, &to)) return larger;
  for (int i = 0; i < 16; i++) {
    float between = sqrtf(near * far);
    if (fit_from(ses, between, &f, &to))
      far = between;
    else
      near = between;
  }
  fit_from(ses, far, &f, &to);
  return is_a_dot(ses, &to, &one) ? larger : to;
}

// The same without another zoom, by the shortest way if there is one. Or else from the front of the models,
// and only as much further away as both need. If they have no room even so, the larger kind is shown.
static ses_pose move_mixed(ses_session *ses, const ses_pose *from, spfx_rect free, const ses_box *box,
                           spfx_rect room) {
  ses_pose to = *from;
  fitting f = {.box = box, .room = room};
  if (settle(ses, box, room, false, &to)) return to;
  to = *from;
  if (find_room(ses, from->distance, free, &f, &to)) return to;
  const ses_box one = larger_kind(box);
  return framed(ses, from, free, false, &one);
}

static ses_pose framed(ses_session *ses, const ses_pose *from, spfx_rect free, bool zoom,
                       const ses_box *box) {
  spfx_vec3 min = box->min, max = box->max;
  const ses_view *v = &ses->view;
  const bool mixed = v->mode == SES_VIEW_3D && box->bodies.any && box->flats.any;
  ses_pose to = *from;
  float margin = v->feel.frame_margin * v->scale;
  margin = spfx_min(margin, spfx_min(free.w, free.h) * 0.25f);
  spfx_rect room = {free.x + margin, free.y + margin, free.w - 2 * margin, free.h - 2 * margin};
  spfx_vec3 middle = spfx_vec3_lerp(min, max, 0.5f);
  spfx_vec2 off = spfx_vec2_sub(middle_of(room), middle_of(v->rect));
  if (!zoom) {
    ses_lens lens = ses_lens_at(ses, from);
    if (box->layers) lens = ses_lens_of_layers(&lens);
    spfx_rect seen;
    spfx_vec2 at;
    bool visible = seen_together(&lens, box, &seen) && ses_lens_to_pixel(&lens, middle, &at);
    bool inside = visible && seen.x >= free.x && seen.y >= free.y && seen.x + seen.w <= free.x + free.w &&
                  seen.y + seen.h <= free.y + free.h;
    if (inside) return to;
    if (mixed) return move_mixed(ses, from, free, box, room);
    if (visible) {
      shift(&to, &lens, middle, way_into(seen, at, room));
      return to;
    }
  }
  if (v->mode == SES_VIEW_2D) {
    float w = max.x - min.x, h = max.y - min.y, most = spfx_min(v->feel.frame_zoom, v->feel.zoom_max);
    if (zoom) {
      float one = ses_pixels_per_unit(ses, 1);
      float fit = spfx_min(w > 0 ? room.w / (w * one) : most, h > 0 ? room.h / (h * one) : most);
      to.zoom = spfx_clamp(fit, v->feel.zoom_min, spfx_max(most, v->feel.zoom_min));
    }
    float unit = 1 / ses_pixels_per_unit(ses, to.zoom);
    to.center = SPFX_VEC2(middle.x - off.x * unit, middle.y + off.y * unit);
    return to;
  }
  if (mixed) return frame_mixed(ses, from, free, box, room);
  if (box->layers) {
    frame_layers(ses, &to, box, room, off, zoom);
    return to;
  }
  if (zoom) {
    float radius = spfx_max(spfx_vec3_distance(min, max) * 0.5f, 0.5f);
    float part = spfx_max(spfx_min(room.w, room.h), 1) / ses_usable(v->rect).h; // Of the height that is free.
    to.distance = spfx_clamp(radius / (sinf(atanf(ses_tan_half(ses) * part))), v->feel.distance_min,
                             v->feel.distance_max);
  }
  ses_lens lens = ses_lens_at(ses, &to);
  float unit = 2 * to.distance * ses_tan_half(ses) / lens.rect.h;
  to.focus = spfx_vec3_add(middle, spfx_vec3_add(spfx_vec3_scale(lens.right, -off.x * unit),
                                                 spfx_vec3_scale(lens.up, off.y * unit)));
  if (!zoom && stands_in(ses_lens_at(ses, &to).position, box)) return framed(ses, from, free, true, box);
  return to;
}

// What the camera shows of a window of the project's shape, as large as fits into a part of the view.
static bool frame_camera(ses_session *ses, spfx_rect free, ses_pose *to) {
  const ses_view *v = &ses->view;
  ses_lens game;
  if (!ses_lens_of_camera(ses->edit, ses_game_camera(ses->edit, v->camera), ses_usable(free), &game))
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
  spfx_vec2 off = spfx_vec2_sub(middle_of(free), middle_of(v->rect));
  if (!(unit > 0) || !isfinite(unit) || !isfinite(spfx_vec3_length(focus))) return false;
  if (v->mode == SES_VIEW_2D) {
    to->zoom = spfx_clamp(1 / (unit * ses_pixels_per_unit(ses, 1)), v->feel.zoom_min, v->feel.zoom_max);
    unit = 1 / ses_pixels_per_unit(ses, to->zoom);
    to->center = SPFX_VEC2(focus.x - off.x * unit, focus.y + off.y * unit);
    return true;
  }
  // Straight up or down, the top of the picture says which way it is turned.
  bool upright = fabsf(game.forward.y) > 0.999f;
  spfx_vec3 ahead = upright ? spfx_vec3_scale(game.up, game.forward.y < 0 ? 1.0f : -1.0f) : game.forward;
  to->yaw = atan2f(-ahead.x, -ahead.z) * SPFX_RAD_TO_DEG;
  to->pitch =
      spfx_clamp(asinf(spfx_clamp(game.forward.y, -1, 1)) * SPFX_RAD_TO_DEG, -SES_STEEPEST, SES_STEEPEST);
  to->distance = spfx_clamp(unit * ses_usable(v->rect).h / (2 * ses_tan_half(ses)), v->feel.distance_min,
                            v->feel.distance_max);
  ses_lens lens = ses_lens_at(ses, to);
  unit = lens.height / lens.rect.h;
  to->focus = spfx_vec3_add(focus, spfx_vec3_add(spfx_vec3_scale(lens.right, -off.x * unit),
                                                 spfx_vec3_scale(lens.up, off.y * unit)));
  return true;
}

// The part of the view that something is to be shown in. False: there is nothing to show it in.
static bool free_part(const ses_session *ses, spfx_rect *free) {
  if (!ses->edit || ses_playing(ses)) return false;
  if (!(free->w >= 1) || !(free->h >= 1)) *free = ses->view.rect;
  return free->w >= 1 && free->h >= 1;
}

ses_pose ses_view_framed(ses_session *ses, const ses_item *item, ses_pose pose, spfx_rect free, bool zoom) {
  if (!free_part(ses, &free)) return pose;
  ses_feel_check(&ses->view.feel);
  const ses_box box = box_about(ses, item);
  return box.any ? framed(ses, &pose, free, zoom, &box) : pose;
}

void ses_view_frame(ses_session *ses, spfx_rect free, bool zoom, float seconds) {
  if (!free_part(ses, &free)) return;
  size_t count;
  ses_item *items = ses_chosen(ses, &count);
  const ses_box box = box_of(ses, items, count);
  const ses_pose from = ses_view_pose(ses);
  if (box.any) ses_view_go(ses, framed(ses, &from, free, zoom, &box), seconds);
}

void ses_view_frame_camera(ses_session *ses, spfx_rect free, float seconds) {
  if (!free_part(ses, &free)) return;
  ses_pose to = ses->view.pose;
  if (!frame_camera(ses, free, &to)) {
    ses_box box = box_of(ses, NULL, 0);
    if (!box.any) return;
    to = framed(ses, &to, free, true, &box);
  }
  ses_view_go(ses, to, seconds);
}

// ---- Between flat and depth ----

typedef struct anchor { // A point that keeps its place when the view turns, and how large things are there.
  bool layer;           // It belongs to a picture in a 2D layer.
  spfx_vec3 at;
  spfx_vec2 pixel;
  float scale; // Pixels for each world unit.
} anchor;

static ses_lens lens_for(ses_session *ses, const ses_pose *pose, bool layer) {
  const ses_lens lens = ses_lens_at(ses, pose);
  return layer ? ses_lens_of_layers(&lens) : lens;
}

static anchor anchor_in_the_middle(ses_session *ses) {
  const ses_pose *pose = &ses->view.pose;
  anchor a = {.pixel = middle_of(ses_usable(ses->view.rect))};
  if (!ses_front_at(ses, a.pixel, &a.at, &a.layer)) { // Nothing is there, so it goes by what else there is.
    a.layer = box_of(ses, NULL, 0).layers;
    const spfx_vec3 eye = ses_lens_at(ses, pose).position;
    a.at = ses->view.mode == SES_VIEW_3D && !a.layer ? pose->focus : SPFX_VEC3(eye.x, eye.y, 0);
  }
  const ses_lens lens = lens_for(ses, pose, a.layer);
  a.scale = ses_lens_scale(&lens, a.at);
  return a;
}

// Of something, or of the larger kind in it. False if its middle is behind the camera.
static bool anchor_of(ses_session *ses, const ses_box *box, anchor *out) {
  const ses_box one = larger_kind(box);
  if (!one.any) return false;
  *out = (anchor){.layer = one.layers, .at = spfx_vec3_lerp(one.min, one.max, 0.5f)};
  const ses_lens lens = lens_for(ses, &ses->view.pose, one.layers);
  out->scale = ses_lens_scale(&lens, out->at);
  return ses_lens_to_pixel(&lens, out->at, &out->pixel);
}

// In the other mode, with the point where it was.
static void turn_about(ses_session *ses, ses_view_mode mode, const anchor *a) {
  ses_view *v = &ses->view;
  const spfx_rect r = ses_usable(v->rect);
  const spfx_vec2 off = spfx_vec2_sub(a->pixel, middle_of(r));
  ses_pose to = v->pose;
  v->mode = mode;
  if (mode == SES_VIEW_2D) {
    to.zoom = spfx_clamp(a->scale / ses_pixels_per_unit(ses, 1), v->feel.zoom_min, v->feel.zoom_max);
    float unit = 1 / ses_pixels_per_unit(ses, to.zoom);
    to.center = SPFX_VEC2(a->at.x - off.x * unit, a->at.y + off.y * unit);
  } else {
    to.distance =
        spfx_clamp(r.h / (2 * ses_tan_half(ses) * a->scale), v->feel.distance_min, v->feel.distance_max);
    const ses_lens turned = ses_lens_at(ses, &to), lens = lens_for(ses, &to, a->layer);
    float unit = turned.height / r.h;
    // The pictures in layers are seen from where the camera is, and all else from where it looks at.
    spfx_vec3 middle = spfx_vec3_add(a->at, spfx_vec3_add(spfx_vec3_scale(lens.right, -off.x * unit),
                                                          spfx_vec3_scale(lens.up, off.y * unit)));
    if (a->layer) {
      middle = spfx_vec3_add(middle, spfx_vec3_scale(turned.forward, to.distance));
      middle.z = 0;
    }
    to.focus = middle;
  }
  if (isfinite(spfx_vec3_length(to.focus)) && isfinite(to.center.x) && isfinite(to.center.y)) v->pose = to;
}

static bool may_turn(ses_session *ses, ses_view_mode mode) {
  if (ses->view.mode == mode || ses_playing(ses)) return false;
  ses_settle(ses);
  ses_camera_stop(ses);
  return true;
}

void ses_view_set_mode(ses_session *ses, ses_view_mode mode) {
  if (!may_turn(ses, mode)) return;
  const anchor a = anchor_in_the_middle(ses);
  turn_about(ses, mode, &a);
}

void ses_view_turn(ses_session *ses, ses_view_mode mode, const ses_item *item) {
  if (!may_turn(ses, mode)) return;
  const ses_box box = box_about(ses, item);
  ses_pose *pose = &ses->view.pose;
  anchor a;
  if (!anchor_of(ses, &box, &a)) a = anchor_in_the_middle(ses);
  const spfx_rect view = ses->view.rect;
  const ses_lens before = ses_lens_at(ses, pose);
  ses_measure was, is;
  spfx_rect all;
  bool exact = seen_together(&before, &box, &all) && ses_view_measure(ses, item, pose, view, view, &was);
  turn_about(ses, mode, &a);
  // From near, or turned, the middle of what is seen of it isn't where the middle of its box is.
  steps s = {0};
  while (exact && s.taken < 8) {
    const ses_lens turned = ses_lens_at(ses, pose), lens = lens_for(ses, pose, a.layer);
    if (!seen_together(&turned, &box, &all) || !ses_view_measure(ses, item, pose, view, view, &is)) return;
    const spfx_vec2 at = middle_of(is.bounds), left = spfx_vec2_sub(middle_of(was.bounds), at);
    if (fabsf(left.x) + fabsf(left.y) < 0.1f) return;
    shift(pose, &lens, a.at, next_step(&s, at, left));
  }
}
