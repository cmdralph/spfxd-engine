// The unit grid: finds the plane under every pixel. The shader draws the lines.
#include "render/rnd_internal.h"

#define FINEST_POINTS 8.0  // Lines closer than this give way to every tenth one. As in shaders/grid.slang.
#define DEPTH_BIAS    1e-3 // Of the distance, so that a floor on the ground plane doesn't hide the grid.

// a * x + b * y + c, over normalized device coordinates or over pixels.
typedef struct linear {
  double x, y, c;
} linear;

// The same function of the pixels of the visible part, counted from its top left corner.
static linear over_pixels(linear f, const rnd_grid_view *v) {
  double x = 2.0 / v->width, y = -2.0 / v->height;
  return (linear){f.x * x, f.y * y, f.c + f.x * (v->skip_x * x - 1.0) + f.y * (v->skip_y * y + 1.0)};
}

static void write(float out[4], linear f, double w) {
  out[0] = (float)f.x;
  out[1] = (float)f.y;
  out[2] = (float)f.c;
  out[3] = (float)w;
}

typedef struct matrix {
  double m[16];
} matrix;

static matrix widen(const spfx_mat4 *in) {
  matrix out;
  for (int i = 0; i < 16; i++) out.m[i] = (double)in->m[i];
  return out;
}

// Looks straight at z = 0 with the matrix of the layers, so lines and sprites agree.
static bool make_flat(const rnd_grid_view *v, rnd_gpu_grid *out) {
  matrix wide = widen(&v->matrices->view_proj_2d);
  const double *m = wide.m;
  double a = m[0], b = m[4], c = m[1], d = m[5], det = a * d - b * c;
  if (!(fabs(det) > 0.0)) return false;
  linear u = {d / det, -b / det, (b * m[13] - d * m[12]) / det};
  linear w = {-c / det, a / det, (c * m[12] - a * m[13]) / det};
  u = over_pixels(u, v);
  w = over_pixels(w, v);

  // Counting in the narrowest lines on show, from a nearby one, keeps the numbers small wherever the camera
  // is.
  double point = fmax(hypot(u.x, u.y), hypot(w.x, w.y)) * v->scale;
  double spacing = 1.0;
  int tens = 0;
  while (spacing < point * FINEST_POINTS && tens < 9) {
    spacing *= 10.0;
    tens++;
  }
  double corner_u = remainder(u.c / spacing, 1000.0), corner_v = remainder(w.c / spacing, 1000.0);
  write(out->line_u, (linear){u.x / spacing, u.y / spacing, 0}, corner_u);
  write(out->line_v, (linear){w.x / spacing, w.y / spacing, 0}, corner_v);
  write(out->nearness, (linear){0, 0, 1}, 0);
  write(out->depth, (linear){0, 0, 0.5}, v->scale);
  out->more[0] = (float)tens;
  return true;
}

// Follows the ray of every pixel to y = 0.
static bool make_ground(const rnd_grid_view *v, rnd_gpu_grid *out) {
  matrix view = widen(&v->matrices->view), projected = widen(&v->matrices->view_proj);
  const double *m = view.m, *p = projected.m; // The view's rows are the camera's right, up and back.
  double eye_x = -(m[0] * m[12] + m[1] * m[13] + m[2] * m[14]);
  double eye_y = -(m[4] * m[12] + m[5] * m[13] + m[6] * m[14]);
  double eye_z = -(m[8] * m[12] + m[9] * m[13] + m[10] * m[14]);
  if (!(fabs(eye_y) > 1e-4)) return false; // Seen edge on.

  // A ray is right * x / scale_x + up * y / scale_y - back: one unit along the view axis.
  double scale_x = sqrt(p[0] * p[0] + p[4] * p[4] + p[8] * p[8]);
  double scale_y = sqrt(p[1] * p[1] + p[5] * p[5] + p[9] * p[9]);
  linear ray_x = {m[0] / scale_x, m[1] / scale_y, -m[2]};
  linear ray_y = {m[4] / scale_x, m[5] / scale_y, -m[6]};
  linear ray_z = {m[8] / scale_x, m[9] / scale_y, -m[10]};
  linear nearness = {-ray_y.x / eye_y, -ray_y.y / eye_y, -ray_y.c / eye_y};

  // Depth is far + near * nearness, both read off the projection.
  double third = p[2] * m[2] + p[6] * m[6] + p[10] * m[10];
  double by_nearness = p[14] - third * m[14], constant = -third;
  linear depth = over_pixels(nearness, v);
  double half_width = v->visible_width * 0.5, half_height = v->visible_height * 0.5;
  double k = by_nearness * (1.0 + DEPTH_BIAS);
  depth = (linear){depth.x * half_width * k, -depth.y * half_height * k,
                   constant + k * (depth.c + depth.x * half_width + depth.y * half_height)};

  // Past the horizon's fade nothing shows, so no line this far apart is ever drawn.
  double period = 1e6;
  while (period < fabs(eye_y) * 1e6 && period < 1e15) period *= 10.0;
  write(out->line_u, over_pixels(ray_x, v), remainder(eye_x, period));
  write(out->line_v, over_pixels(ray_z, v), remainder(eye_z, period));
  write(out->nearness, over_pixels(nearness, v), fabs(eye_y));
  write(out->depth, depth, v->scale);
  out->more[1] = by_nearness > 0.0 ? (float)(third / by_nearness) : 0.0f;
  return true;
}

bool rnd_grid_make(const rnd_grid_view *view, spfx_color color, bool flat, rnd_gpu_grid *out) {
  *out = (rnd_gpu_grid){.color = {color.r, color.g, color.b, color.a}};
  return color.a > 0.0f && (flat ? make_flat(view, out) : make_ground(view, out));
}
