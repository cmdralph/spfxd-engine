// The line around what is seen of a thing, or of all the things of a group.
#include "internal.h"

#include <stdlib.h>

#define SAME 0.01f // Pixels. Corners this close are one, and one this close to a line lies on it.

// What is left of a sprite or model before the eye, or in the view, as the corners of each of its sides.
int ses_spots_of(const ses_body *body, const ses_lens *lens, bool in_view, ses_spot out[6 * SES_MOST_SPOTS]) {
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
bool ses_spots_bounds(const ses_spot *spots, int count, spfx_rect *out) {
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
static int line_around(ses_session *ses, int count) {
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
  return size;
}

static void points_from(const ses_spot *band, int size, ses_outline_shape *out) {
  out->point_count = 0;
  for (int i = 0; i < size && i < SES_OUTLINE_POINTS; i++, out->point_count++)
    out->point[i] = (ses_outline_point){band[i].at, (band[i].edges & band[(i + 1) % size].edges) != 0};
}

void ses_points_around(ses_session *ses, int count, ses_outline_shape *out) {
  points_from(ses->band, line_around(ses, count), out);
}

// ---- Around several ----

static float cross(spfx_vec2 a, spfx_vec2 b) {
  return a.x * b.y - a.y * b.x;
}

static bool lies_in(const ses_band *band, spfx_vec2 p) {
  for (int i = 0; i < band->count; i++) {
    const spfx_vec2 a = band->at[i].at, side = spfx_vec2_sub(band->at[(i + 1) % band->count].at, a);
    if (cross(side, spfx_vec2_sub(p, a)) < -SAME * spfx_vec2_length(side)) return false;
  }
  return band->count > 2;
}

static unsigned edges_at(spfx_vec2 p, spfx_rect view) {
  return (p.x == view.x ? 2u : 0) | (p.x == view.x + view.w ? 4u : 0) | (p.y == view.y ? 8u : 0) |
         (p.y == view.y + view.h ? 16u : 0);
}

// Exactly on the edges of the view that both lie on, and not beside them by a rounding.
static void stay_on_edges(ses_spot *corner, const ses_spot *other) {
  const unsigned both = corner->edges & other->edges;
  if (both & (2u | 4u)) corner->at.x = other->at.x;
  if (both & (8u | 16u)) corner->at.y = other->at.y;
}

// Takes away the side that widens the line least if the two beside it go on until they meet.
static int without_a_side(ses_spot *band, int size) {
  int best = -1;
  float least = INFINITY;
  spfx_vec2 meet = {0};
  for (int i = 0; i < size; i++) {
    const ses_spot *a = &band[(i + size - 1) % size], *b = &band[i], *c = &band[(i + 1) % size],
                   *d = &band[(i + 2) % size];
    const spfx_vec2 in = spfx_vec2_sub(b->at, a->at), out = spfx_vec2_sub(d->at, c->at),
                    side = spfx_vec2_sub(c->at, b->at);
    const float turn = cross(in, out);
    if (turn <= 0 || (b->edges & c->edges)) continue;
    const spfx_vec2 at = spfx_vec2_add(b->at, spfx_vec2_scale(in, cross(side, out) / turn));
    const float more = fabsf(cross(side, spfx_vec2_sub(at, b->at)));
    if (more < least) best = i, least = more, meet = at;
  }
  if (best < 0) return size - 1; // Only of numbers that make no sense.
  const int next = (best + 1) % size;
  const unsigned before = band[(best + size - 1) % size].edges, after = band[(next + 1) % size].edges;
  ses_spot corner = {meet, (band[best].edges & before) | (band[next].edges & after)};
  stay_on_edges(&corner, &band[best]);
  stay_on_edges(&corner, &band[next]);
  band[best] = corner;
  for (int i = next; i + 1 < size; i++) band[i] = band[i + 1];
  return size - 1;
}

void ses_band_add(ses_session *ses, const ses_outline_shape *one, spfx_rect view, ses_band *to) {
  const int more = (int)one->point_count;
  bool wider = false;
  for (int i = 0; i < more; i++) wider = wider || !lies_in(to, one->point[i].at);
  if (!wider) return;
  ses_spot *spots = ses->spots;
  memcpy(spots, to->at, (size_t)to->count * sizeof(*spots));
  ses_spot *own = spots + to->count;
  for (int i = 0; i < more; i++) own[i] = (ses_spot){one->point[i].at, edges_at(one->point[i].at, view)};
  for (int i = 0; i < more; i++) { // Cut, and not by an edge of the view: then by the eye.
    ses_spot *a = &own[i], *b = &own[(i + 1) % more];
    if (one->point[i].cut && !(a->edges & b->edges)) a->edges |= 1, b->edges |= 1;
  }
  int size = line_around(ses, to->count + more);
  while (size > SES_BAND_POINTS) size = without_a_side(ses->band, size);
  memcpy(to->at, ses->band, (size_t)size * sizeof(*to->at));
  to->count = size;
}

void ses_band_shape(ses_band *band, ses_outline_shape *out) {
  while (band->count > SES_OUTLINE_POINTS) band->count = without_a_side(band->at, band->count);
  points_from(band->at, band->count, out);
}
