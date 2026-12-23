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

// Of the picture or model itself, turned as it is. The box around a group, or around the Fox with the light
// it carries, is wider than what one sees.
static bool corners_and_lens(desk *d, spfx_vec3 corner[8], ses_lens *lens) {
  ses_box box;
  if (!box_and_lens(d, &box, lens)) return false;
  const ses_lens edit = lens_to_be(d);
  ses_item item;
  ses_body body = {0};
  ses_selection(d->ses, &item, 1);
  ses_body_as_on(d->ses, d->ses->edit, item.entity, &edit, &body);
  for (int i = 0; i < 8; i++) {
    corner[i] = (spfx_vec3){i & 1 ? box.max.x : box.min.x, i & 2 ? box.max.y : box.min.y,
                            i & 4 ? box.max.z : box.min.z};
    if (!body.axes) continue;
    corner[i] = body.centre;
    for (int k = 0; k < body.axes; k++)
      corner[i] = spfx_vec3_add(corner[i], spfx_vec3_scale(body.half[k], i >> k & 1 ? 1 : -1));
  }
  return true;
}

static bool corners_in_points(desk *d, spfx_vec2 at[8]) {
  ses_lens lens;
  spfx_vec3 corner[8];
  if (!corners_and_lens(d, corner, &lens)) return false;
  float k = look_pixels_per_point(d->look);
  for (int i = 0; i < 8; i++) {
    if (!ses_lens_to_pixel(&lens, corner[i], &at[i])) return false;
    at[i] = (spfx_vec2){at[i].x / k, at[i].y / k};
  }
  return true;
}

static spfx_rect around(const spfx_vec2 at[8]) {
  float x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY;
  for (int i = 0; i < 8; i++) {
    x0 = fminf(x0, at[i].x);
    y0 = fminf(y0, at[i].y);
    x1 = fmaxf(x1, at[i].x);
    y1 = fmaxf(y1, at[i].y);
  }
  return (spfx_rect){x0, y0, x1 - x0, y1 - y0};
}

bool whole_rect(desk *d, spfx_rect *out) {
  spfx_vec2 at[8];
  if (!corners_in_points(d, at)) return false;
  *out = around(at);
  return true;
}

// Whoever stands within the corners sees some of them at both hands, whichever one he looks at.
static bool within(const spfx_vec2 at[8], float x, float y) {
  for (int i = 0; i < 8; i++) {
    bool one_hand = true;
    for (int k = 0; one_hand && k < 8; k++)
      one_hand = (at[i].x - x) * (at[k].y - y) - (at[i].y - y) * (at[k].x - x) >= 0;
    if (one_hand) return false;
  }
  return true;
}

// The area between the corners, as far as it lies in a rectangle.
static float covered(const spfx_vec2 at[8], spfx_rect r) {
  enum { ACROSS = 48 };
  int hits = 0;
  for (int i = 0; i < ACROSS * ACROSS; i++)
    hits += within(at, r.x + r.w * ((float)(i % ACROSS) + 0.5f) / ACROSS,
                   r.y + r.h * ((float)(i / ACROSS) + 0.5f) / ACROSS);
  return r.w * r.h * (float)hits / (ACROSS * ACROSS);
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
  spfx_vec2 at[8];
  const spfx_rect s = free ? *free : d->look->scene;
  if (!corners_in_points(d, at)) return free ? 8 * filled(d, s) : 0;
  spfx_rect r = around(at);
  float all = covered(at, r);
  bool line = r.w < 1 || r.h < 1 || all <= 0; // A picture seen from its edge.
  r.w = fmaxf(r.w, 1);
  r.h = fmaxf(r.h, 1);
  const float x = fmaxf(r.x, s.x), y = fmaxf(r.y, s.y);
  const spfx_rect both = {x, y, fminf(r.x + r.w, s.x + s.w) - x, fminf(r.y + r.h, s.y + s.h) - y};
  if (!(both.w > 0 && both.h > 0)) return 0;
  float part = line ? both.w * both.h : covered(at, both);
  if (line) all = r.w * r.h;
  return free ? fmaxf(2 * part / all, 8 * part / (s.w * s.h)) : part / all;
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

void check_in_view(desk *d, float least, const char *when) {
  float part = part_in_view(d, NULL);
  if (part < least)
    test_fail(__FILE__, __LINE__, "%s: %.0f %% of %s is in view", when, (double)(100 * part), desk_chosen(d));
}

static void put_nearer(desk *d, float points) {
  spfx_rect r = {0}, s = d->look->scene;
  CHECK(whole_rect(d, &r));
  float k = look_pixels_per_point(d->look), by = (s.x + s.w - points - r.x - r.w) * k;
  ses_box box = {0};
  ses_lens lens = ses_lens_edit(d->ses);
  ses_bounds(d->ses, desk_item(d, desk_chosen(d)).entity, &lens, &box);
  if (box.layers) lens = ses_lens_of_layers(&lens);
  float metres = by / ses_lens_scale(&lens, spfx_vec3_lerp(box.min, box.max, 0.5f));
  ses_pose pose = ses_view_pose(d->ses);
  pose.center.x -= metres;
  pose.focus = spfx_vec3_sub(pose.focus, spfx_vec3_scale(lens.right, metres));
  if (r.y < s.y || r.y + r.h > s.y + s.h) // And halfway up, if it was cut off above or below.
    pose = ses_view_shifted(d->ses, NULL, pose, (spfx_vec2){0, (s.y + s.h / 2 - r.y - r.h / 2) * k});
  ses_view_set_pose(d->ses, pose);
  desk_frames(d, 2);
}

void put_at_the_right(desk *d, float points) { // From near, a model gets another shape on the way.
  for (int i = 0; i < 4; i++) put_nearer(d, points);
}

bool open_with(desk *d, const char *name, bool deep, const char *thing) {
  if (!desk_open_sized(d, name, LOOK_CANVAS, 1440, 900)) return false;
  if (deep) desk_do(d, LOOK_DO_MODE);
  desk_select(d, thing);
  desk_frames(d, 4);
  return true;
}

void look_straight(desk *d) {
  ses_pose pose = ses_view_pose(d->ses);
  pose.yaw = 0;
  pose.pitch = -5;
  ses_view_set_pose(d->ses, pose);
}

void press(desk *d, look_do what) {
  look_ask(d->look, what, 0);
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_frames(d, 40);
}

void choose_in_list(desk *d, const char *name) {
  d->look->wanted = desk_item(d, name);
  press(d, LOOK_DO_CHOOSE);
}
