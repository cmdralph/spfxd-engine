#include "view_editor/rules.h"

#include <math.h>
#include <string.h>

sight see_at(desk *d, const ses_item *item, const ses_pose *pose) {
  sight s = {.free = look_free_pixels(d->look)};
  ses_measure m = {0};
  s.placed = ses_view_measure(d->ses, item, pose, look_scene_pixels(d->look), s.free, &m) && m.area > 0;
  s.behind = m.behind;
  if (s.placed) s.bounds = m.bounds, s.area = m.area, s.inside = m.inside;
  return s;
}

sight see(desk *d, const ses_item *item) {
  const ses_pose pose = ses_view_pose(d->ses);
  return see_at(d, item, &pose);
}

sight see_named(desk *d, const char *name) {
  const ses_item item = desk_item(d, name);
  return see(d, &item);
}

float measured(sight s) {
  if (!s.placed) return 0;
  const spfx_rect b = s.bounds, free = s.free;
  const float x = fmaxf(b.x, free.x), y = fmaxf(b.y, free.y);
  const float w = fminf(b.x + b.w, free.x + free.w) - x, h = fminf(b.y + b.h, free.y + free.h) - y;
  bool filled = w > 0 && h > 0 && s.inside >= w * h / 2; // Of something long, half of what fits into it.
  const float along = filled ? 2 * w * h / (fminf(b.w, free.w) * fminf(b.h, free.h)) : 0;
  return fmaxf(along, fmaxf(2 * s.inside / s.area, 8 * s.inside / (free.w * free.h)));
}

bool contained(sight s, float slack) {
  return s.placed && s.bounds.x >= s.free.x - slack && s.bounds.y >= s.free.y - slack &&
         s.bounds.x + s.bounds.w <= s.free.x + s.free.w + slack &&
         s.bounds.y + s.bounds.h <= s.free.y + s.free.h + slack;
}

bool whole(sight s) {
  return contained(s, 2 + 0.01f * fmaxf(s.bounds.w, s.bounds.h)) && s.inside >= 0.98f * s.area;
}

bool quite_whole(sight s) {
  return contained(s, 0.5f) && whole(s);
}

float part_of_bounds(sight s) {
  const float w = fminf(s.bounds.x + s.bounds.w, s.free.x + s.free.w) - fmaxf(s.bounds.x, s.free.x);
  const float h = fminf(s.bounds.y + s.bounds.h, s.free.y + s.free.h) - fmaxf(s.bounds.y, s.free.y);
  return w > 0 && h > 0 ? w * h / (fminf(s.bounds.w, s.free.w) * fminf(s.bounds.h, s.free.h)) : 0;
}

static bool high_enough(sight s) {
  const float slack = 2 + spfx_max(s.bounds.w, s.bounds.h) / 100;
  return s.bounds.y >= s.free.y - slack && s.bounds.y + s.bounds.h <= s.free.y + s.free.h + slack;
}

bool cut_above_or_below(sight s, sight before) {
  return high_enough(before) && !high_enough(s);
}

bool shows_as_much(sight s, sight before) {
  return s.placed && before.placed && (before.behind || !s.behind) &&
         s.inside / s.area >= before.inside / before.area - 2e-3f &&
         part_of_bounds(s) >= part_of_bounds(before) - 2e-3f;
}

bool fills_the_scene(desk *d, sight s) {
  const spfx_rect r = look_scene_pixels(d->look), b = s.bounds;
  return b.x <= r.x && b.y <= r.y && b.x + b.w >= r.x + r.w && b.y + b.h >= r.y + r.h;
}

float against_free(sight s) {
  return fmaxf(s.bounds.w / s.free.w, s.bounds.h / s.free.h);
}

bool is_deep(desk *d) {
  return ses_view_get_mode(d->ses) == SES_VIEW_3D;
}

ses_box box_in_scene(desk *d, const ses_item *item) {
  const ses_lens lens = lens_to_be(d);
  ses_item items[8];
  const size_t count = item ? 1 : ses_selection(d->ses, items, LOOK_COUNT(items));
  ses_box box = {0};
  for (size_t i = 0; i < count && i < LOOK_COUNT(items); i++)
    ses_bounds(d->ses, item ? item->entity : items[i].entity, &lens, &box);
  return box;
}

bool same_box(const ses_box *a, const ses_box *b) {
  return a->any == b->any && spfx_vec3_distance(a->min, b->min) + spfx_vec3_distance(a->max, b->max) < 1e-4f;
}

bool is_mixed(desk *d) {
  if (!is_deep(d)) return false;
  const ses_box box = box_in_scene(d, NULL);
  return box.bodies.any && box.flats.any;
}

bool is_apart(desk *d) {
  if (!is_mixed(d)) return false;
  const ses_pose close =
      ses_view_framed(d->ses, NULL, ses_view_pose(d->ses), look_free_pixels(d->look), true);
  return !whole(see_at(d, NULL, &close));
}

bool shows_the_last(desk *d) {
  size_t count = ses_selection(d->ses, NULL, 0);
  ses_item items[8];
  if (count > LOOK_COUNT(items)) count = LOOK_COUNT(items);
  ses_selection(d->ses, items, count);
  while (count && ses_nowhere(d->ses, items[count - 1])) count--;
  return count && measured(see(d, &items[count - 1])) >= 0.9f;
}

float stretch(desk *d) {
  const ses_pose pose = ses_view_pose(d->ses);
  return is_deep(d) ? pose.distance : d->look->scene.w / pose.zoom;
}

float stretch_to_be(desk *d) {
  const look *l = d->look;
  if (!l->slide.on) return stretch(d);
  return is_deep(d) ? l->slide.to.pose.distance : l->slide.to.width / l->slide.to.pose.zoom;
}

float clamped(desk *d, float across) {
  if (is_deep(d)) return across;
  const ses_feel *feel = ses_view_feel(d->ses);
  return fminf(fmaxf(across, d->look->scene.w / feel->zoom_max), d->look->scene.w / feel->zoom_min);
}

bool same_lens(const ses_lens *a, const ses_lens *b) {
  return spfx_vec3_distance(a->position, b->position) <= a->height * 1e-4f &&
         spfx_vec3_distance(a->forward, b->forward) <= 1e-4f &&
         fabsf(b->height - a->height) <= a->height * 1e-4f;
}

bool needed_the_room(desk *d, const ses_item *item, float grown) {
  const sight s = see(d, item);
  if (is_apart(d)) return true;
  if (is_deep(d) && s.placed) { // What of it is nearer to the camera grows by more, so only a try can tell.
    ses_pose nearer = ses_view_pose(d->ses);
    const float distance = nearer.distance /= grown;
    nearer = ses_view_framed(d->ses, item, nearer, look_free_pixels(d->look), false);
    if (nearer.distance > distance * 1.01f || !whole(see_at(d, item, &nearer))) return true;
  }
  return s.placed && against_free(s) <= 1.02f && against_free(s) * grown >= (is_deep(d) ? 0.75f : 0.85f);
}

bool fits_from_nearer(desk *d, float times) {
  const ses_pose is = ses_view_pose(d->ses);
  ses_pose nearer = is;
  nearer.distance /= times;
  nearer = ses_view_framed(d->ses, NULL, nearer, look_free_pixels(d->look), false);
  if (nearer.distance > is.distance / times * 1.01f || !whole(see_at(d, NULL, &nearer))) return false;
  ses_item items[16];
  const size_t count = ses_selection(d->ses, items, 16);
  for (size_t i = 0; i < count && i < 16; i++) {
    const sight s = see_at(d, &items[i], &nearer);
    if (s.placed && fmaxf(s.bounds.w, s.bounds.h) < 40) return false;
  }
  return count > 0;
}

anchor anchor_at(desk *d, spfx_vec3 point, bool layer) {
  ses_lens lens = lens_to_be(d);
  if (layer) lens = ses_lens_of_layers(&lens);
  anchor a = {.layer = layer, .point = point};
  a.ok = ses_lens_to_pixel(&lens, point, &a.at);
  a.scale = ses_lens_scale(&lens, point);
  return a;
}

spfx_vec2 centre_of(sight s) {
  return (spfx_vec2){s.bounds.x + s.bounds.w / 2, s.bounds.y + s.bounds.h / 2};
}

anchor anchor_of(desk *d, const ses_item *item) {
  const sight s = see(d, item);
  const ses_box box = box_in_scene(d, item);
  anchor a = {0};
  if (s.placed && box.any && !(box.bodies.any && box.flats.any) && against_free(s) <= 1.02f) {
    a = anchor_at(d, spfx_vec3_lerp(box.min, box.max, 0.5f), box.layers);
    a.at = centre_of(s);
  }
  a.sight = s;
  return a;
}

// ---- How sure the walk is ----

tri band(float value, float low, float high, edge e, unsigned *why) {
  if (value < low) return NO;
  if (value > high) return YES;
  *why |= 1u << e;
  return MAYBE;
}

tri is_large(sight s, unsigned *why) {
  if (!s.placed) return NO;
  const tri huge = band(against_free(s), 1.8f, 2.2f, EDGE_LARGE, why);
  const tri sparse = NOT(band(s.area / (s.bounds.w * s.bounds.h), 1.0f / 8, 1.0f / 4, EDGE_LARGE, why));
  return BOTH(band(against_free(s), 0.98f, 1.02f, EDGE_FITS, why), ONE_OF(huge, sparse));
}

tri is_large_when_shown(desk *d, unsigned *why) {
  const ses_pose now = ses_view_pose(d->ses);
  const ses_pose shown = ses_view_framed(d->ses, NULL, now, look_free_pixels(d->look), false);
  const sight there = see_at(d, NULL, &shown);
  if (!is_deep(d) || (measured(there) >= 1.1f && !there.behind)) return is_large(there, why);
  *why |= 1u << EDGE_LARGE;
  return MAYBE;
}

bool has_sheet(desk *d) {
  return d->look->way == LOOK_CANVAS && d->look->sides.sheet;
}

// Whether a person can click the thing there: it, one of its parts, or for "Grass" a piece of soil is in the
// free part, under no card, and lights up.
static bool reachable(desk *d, const char *name, spfx_vec2 at) {
  const spfx_rect f = look_free_pixels(d->look);
  spfx_rect c = {0};
  if (at.x < f.x + 2 || at.y < f.y + 2 || at.x > f.x + f.w - 2 || at.y > f.y + f.h - 2) return false;
  if (desk_has(d, "card") && desk_find(d, "card", &c) && at.x >= c.x - 2 && at.y >= c.y - 2 &&
      at.x <= c.x + c.w + 2 && at.y <= c.y + c.h + 2)
    return false;
  if (look_sign_at(d->look, at)) return false; // Like the list, a sign brings its thing into view.
  desk_move(d, at.x, at.y);
  desk_frames(d, 1);
  const spfx_entity hit = ses_hovered(d->ses).entity;
  const char *found = "";
  for (size_t i = 1; hit.id && i < d->look->node_count; i++)
    if (d->look->nodes[i].row.item.entity.id == hit.id) found = d->look->nodes[i].row.name;
  if (!strcmp(name, "Grass")) return !strncmp(found, name, 5);
  return *found && (!strcmp(found, name) || !strcmp(desk_parent(d, found), name));
}

bool point_on(walk *w, const char *name, spfx_vec2 *out) {
  desk *d = &w->d;
  desk_frames(d, 30); // A person clicks what stands still.
  const bool soil = !strcmp(name, "Grass");
  const sight s = see_named(d, soil ? "Fox" : name);
  if (!s.placed) return false;
  if (soil) {
    *out = (spfx_vec2){s.bounds.x + s.bounds.w / 2, s.bounds.y + s.bounds.h + 25};
    return reachable(d, name, *out);
  }
  const float x = fmaxf(s.bounds.x, s.free.x), y = fmaxf(s.bounds.y, s.free.y);
  const float wide = fminf(s.bounds.x + s.bounds.w, s.free.x + s.free.w) - x;
  const float h = fminf(s.bounds.y + s.bounds.h, s.free.y + s.free.h) - y;
  for (int tries = 0; wide > 0 && h > 0 && tries < 12; tries++) {
    *out = (spfx_vec2){x + wide * (float)(1 + draw(w, 9)) / 10, y + h * (float)(1 + draw(w, 9)) / 10};
    if (reachable(d, name, *out)) return true;
  }
  return false;
}
