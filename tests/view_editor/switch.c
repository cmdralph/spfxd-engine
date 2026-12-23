#include "view_editor/switch.h"

#include <math.h>
#include <stdio.h>

spfx_rect card_at(desk *d) {
  spfx_rect r = {0};
  CHECK(desk_find(d, "card", &r));
  return r;
}

seen seen_now(desk *d) {
  const look *l = d->look;
  seen s = {.lens = ses_lens_edit(d->ses), .zoom = ses_view_zoom(d->ses)};
  if (l->way == LOOK_CANVAS && l->chosen_count && !l->sides.sheet && !l->sides.right) s.card = card_at(d);
  return s;
}

void switch_to(desk *d, look_way way) {
  look_set_way(d->look, way);
  desk_frames(d, 40);
}

ses_lens lens_to_be(desk *d) {
  const ses_view now = d->ses->view;
  ses_view_set_pose(d->ses, ses_view_pose(d->ses));
  ses_lens lens = ses_lens_edit(d->ses);
  d->ses->view = now;
  return lens;
}

static bool box_and_lens(desk *d, ses_box *box, ses_lens *lens) {
  *lens = lens_to_be(d);
  *box = (ses_box){0};
  ses_item item;
  if (ses_selection(d->ses, &item, 1) != 1 || ses_nowhere(d->ses, item)) return false;
  ses_bounds(d->ses, item.entity, lens, box);
  if (box->layers) *lens = ses_lens_of_layers(lens);
  return box->any;
}

bool whole_rect(desk *d, spfx_rect *out) {
  ses_lens lens;
  ses_box box;
  if (!box_and_lens(d, &box, &lens)) return false;
  float k = look_pixels_per_point(d->look), x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY;
  for (int i = 0; i < 8; i++) {
    spfx_vec2 at;
    spfx_vec3 corner = {i & 1 ? box.max.x : box.min.x, i & 2 ? box.max.y : box.min.y,
                        i & 4 ? box.max.z : box.min.z};
    if (!ses_lens_to_pixel(&lens, corner, &at)) return false;
    x0 = fminf(x0, at.x / k);
    y0 = fminf(y0, at.y / k);
    x1 = fmaxf(x1, at.x / k);
    y1 = fmaxf(y1, at.y / k);
  }
  *out = (spfx_rect){x0, y0, x1 - x0, y1 - y0};
  return true;
}

static bool meets(spfx_vec3 from, spfx_vec3 way, const ses_box *box) {
  const float at[3] = {from.x, from.y, from.z}, to[3] = {way.x, way.y, way.z};
  const float low[3] = {box->min.x, box->min.y, box->min.z}, high[3] = {box->max.x, box->max.y, box->max.z};
  float first = 0, last = INFINITY;
  for (int i = 0; i < 3; i++) {
    float a = (low[i] - at[i]) / to[i], b = (high[i] - at[i]) / to[i];
    first = fmaxf(first, fminf(a, b));
    last = fminf(last, fmaxf(a, b));
  }
  return first <= last;
}

// How much of a part of the scene the box fills. Also right where the box reaches behind the camera.
static float filled(desk *d, spfx_rect part) {
  ses_lens lens;
  ses_box box;
  if (!box_and_lens(d, &box, &lens)) return 0;
  enum { ACROSS = 24 };
  int hits = 0;
  float k = look_pixels_per_point(d->look);
  for (int i = 0; i < ACROSS * ACROSS; i++) {
    spfx_vec3 from, way;
    float x = ((float)(i % ACROSS) + 0.5f) / ACROSS, y = ((float)(i / ACROSS) + 0.5f) / ACROSS;
    ses_lens_ray(&lens, SPFX_VEC2((part.x + part.w * x) * k, (part.y + part.h * y) * k), &from, &way);
    hits += meets(from, way, &box);
  }
  return (float)hits / (ACROSS * ACROSS);
}

float part_in_view(desk *d, const spfx_rect *free) {
  spfx_rect r, s = free ? *free : d->look->scene;
  if (!whole_rect(d, &r)) return free ? 8 * filled(d, s) : 0;
  r.w = fmaxf(r.w, 1);
  r.h = fmaxf(r.h, 1);
  float w = fminf(r.x + r.w, s.x + s.w) - fmaxf(r.x, s.x), h = fminf(r.y + r.h, s.y + s.h) - fmaxf(r.y, s.y);
  if (!(w > 0 && h > 0)) return 0;
  return free ? fmaxf(2 * w * h / (r.w * r.h), 8 * w * h / (s.w * s.h)) : w * h / (r.w * r.h);
}

bool touches_it(desk *d) {
  spfx_rect card = card_at(d), thing = {0};
  CHECK(look_chosen_rect(d->look, &thing));
  return card.x < thing.x + thing.w + 8 && thing.x < card.x + card.w + 8 && card.y < thing.y + thing.h + 8 &&
         thing.y < card.y + card.h + 8;
}

float middle_of(desk *d) {
  return ses_lens_edit(d->ses).position.x;
}

bool check_same_view(desk *d, const seen *before, const char *what) {
  seen now = seen_now(d);
  const ses_lens *a = &before->lens, *b = &now.lens;
  float away = spfx_vec3_distance(a->position, b->position),
        turned = spfx_vec3_distance(a->forward, b->forward);
  if (away > a->height * 1e-4f || turned > 1e-5f || fabsf(b->height - a->height) > a->height * 1e-4f) {
    test_fail(__FILE__, __LINE__, "%s, %s: the view moved by %.3f m, and shows %.3f m instead of %.3f",
              desk_way_names[d->look->way], what, (double)away, (double)b->height, (double)a->height);
    return false;
  }
  if (fabsf(now.card.x - before->card.x) + fabsf(now.card.y - before->card.y) > 0.5f) {
    test_fail(__FILE__, __LINE__, "%s, %s: the card went from %.0f, %.0f to %.0f, %.0f",
              desk_way_names[d->look->way], what, (double)before->card.x, (double)before->card.y,
              (double)now.card.x, (double)now.card.y);
    return false;
  }
  return true;
}

bool check_round_trips(desk *d, const char *what) {
  seen before = seen_now(d);
  look_way way = d->look->way;
  for (int by = 1; by < LOOK_WAYS; by++) {
    char how[128];
    look_way other = (look_way)((way + by) % LOOK_WAYS);
    snprintf(how, sizeof(how), "%s, back from %s", what, desk_way_names[other]);
    switch_to(d, other);
    switch_to(d, way);
    if (!check_same_view(d, &before, how)) return false;
  }
  return true;
}
