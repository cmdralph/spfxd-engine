// The icons' shapes, and drawing them at any size.
//
// A shape is written in points on a 16-point square, +Y down:
//   M x y            starts a line                  L x y   goes on straight
//   C ax ay bx by x y goes on as a cubic curve      Z       closes it
//   O x y r          circle                         A x y r from to   part of one, degrees, clockwise rising
//   R x y w h r      rectangle with round corners   D x y r           filled dot
//   F                fills the next path as well as stroking it
#include "ui/icons.h"

#include <math.h>
#include <string.h>

#define GRID         16.0f
#define STROKE       1.5f
#define MAX_SEGMENTS 256
#define CURVE_STEPS  12
#define ARC_STEPS    48 // For a whole circle.

static const char *const shapes[SPFX_UI_ICON_COUNT] = {
    [SPFX_UI_ICON_CHECK] = "M3.5 8.5L6.5 11.5L12.5 4.75",
    [SPFX_UI_ICON_DASH] = "M4 8L12 8",
    [SPFX_UI_ICON_DOT] = "D8 8 3",
    [SPFX_UI_ICON_PLUS] = "M8 3L8 13M3 8L13 8",
    [SPFX_UI_ICON_CLOSE] = "M4 4L12 12M12 4L4 12",
    [SPFX_UI_ICON_CHEVRON_RIGHT] = "M6.25 4L10.25 8L6.25 12",
    [SPFX_UI_ICON_CHEVRON_DOWN] = "M4 6.25L8 10.25L12 6.25",
    [SPFX_UI_ICON_PLAY] = "FM5.25 3.75L12.25 8L5.25 12.25Z",
    [SPFX_UI_ICON_PAUSE] = "FM4.75 4L5.75 4L5.75 12L4.75 12ZFM10.25 4L11.25 4L11.25 12L10.25 12Z",
    [SPFX_UI_ICON_STOP] = "FM4.5 4.5L11.5 4.5L11.5 11.5L4.5 11.5Z",
    [SPFX_UI_ICON_STEP] = "FM4 4.25L9 8L4 11.75ZM12.25 3.75L12.25 12.25",
    [SPFX_UI_ICON_RESTART] = "M13 3L13 6.5L9.5 6.5A8 8 5.22 -16.7 -335",
    [SPFX_UI_ICON_UNDO] = "M6 3.5L3 6.5L6 9.5M3 6.5L9.5 6.5A9.5 9.5 3 -90 90M9.5 12.5L6.5 12.5",
    [SPFX_UI_ICON_REDO] = "M10 3.5L13 6.5L10 9.5M13 6.5L6.5 6.5A6.5 9.5 3 -90 -270M6.5 12.5L9.5 12.5",
    [SPFX_UI_ICON_SEARCH] = "O7 7 4.25M10.25 10.25L13.25 13.25",
    [SPFX_UI_ICON_EXPORT] = "M8 2.5L8 9.75M5 5.5L8 2.5L11 5.5M2.75 9.5L2.75 13.25L13.25 13.25L13.25 9.5",
    [SPFX_UI_ICON_IMPORT] = "M8 2.5L8 9.75M5 6.75L8 9.75L11 6.75M2.75 9.5L2.75 13.25L13.25 13.25L13.25 9.5",
    [SPFX_UI_ICON_DUPLICATE] = "R5.75 5.75 7.5 7.5 1.5M3.75 10.25C3.1 10.25 2.75 9.9 2.75 9.25L2.75 4.25"
                               "C2.75 3.3 3.3 2.75 4.25 2.75L9.25 2.75C9.9 2.75 10.25 3.1 10.25 3.75",
    [SPFX_UI_ICON_TRASH] = "M2.75 4.5L13.25 4.5M6 4.5L6 2.5L10 2.5L10 4.5M4 4.5L4.6 13.25L11.4 13.25L12 4.5",
    [SPFX_UI_ICON_RENAME] = "M3 13L3.75 10L10.75 3L13 5.25L6 12.25Z",
    [SPFX_UI_ICON_MORE] = "D4 8 1.1D8 8 1.1D12 8 1.1",
    [SPFX_UI_ICON_PIN] = "M5.25 2.75L10.75 2.75M6.25 2.75L6 6.75L4 9.5L12 9.5L10 6.75L9.75 2.75M8 9.5L8 13.5",
    [SPFX_UI_ICON_OUTSIDE] = "M9.5 2.75L13.25 2.75L13.25 6.5M13.25 2.75L7.75 8.25"
                             "M6.5 3.75L2.75 3.75L2.75 13.25L12.25 13.25L12.25 9.5",
    [SPFX_UI_ICON_EYE] = "M1.75 8C3.75 4.6 6 3.75 8 3.75C10 3.75 12.25 4.6 14.25 8"
                         "C12.25 11.4 10 12.25 8 12.25C6 12.25 3.75 11.4 1.75 8ZD8 8 1.75",
    [SPFX_UI_ICON_EYE_OFF] = "M1.75 8C3.75 4.6 6 3.75 8 3.75C10 3.75 12.25 4.6 14.25 8"
                             "C12.25 11.4 10 12.25 8 12.25C6 12.25 3.75 11.4 1.75 8ZM3 13L13 3",
    [SPFX_UI_ICON_LOCK] = "R3.25 7.25 9.5 6 1.25M5.5 7.25L5.5 5A8 5 2.5 180 360M10.5 5L10.5 7.25",
    [SPFX_UI_ICON_POINTER] = "M4 2.75L4 13L6.9 10.2L11.4 10.2Z",
    [SPFX_UI_ICON_MOVE] = "M8 2L8 14M2 8L14 8M6.25 3.75L8 2L9.75 3.75M6.25 12.25L8 14L9.75 12.25"
                          "M3.75 6.25L2 8L3.75 9.75M12.25 6.25L14 8L12.25 9.75",
    [SPFX_UI_ICON_ROTATE] = "A8 9 5.25 -185 -20M13.4 3.9L13 7.2L9.7 6.8D8 9.5 1.4",
    [SPFX_UI_ICON_SCALE] = "R2.75 8.75 4.5 4.5 0.75M8.75 7.25L13.25 2.75M9.5 2.75L13.25 2.75L13.25 6.5",
    [SPFX_UI_ICON_GRID] = "R2.75 2.75 10.5 10.5 1M8 2.75L8 13.25M2.75 8L13.25 8",
    [SPFX_UI_ICON_SNAP] = "M3 3L3 7.75A8 7.75 5 180 0M13 7.75L13 3M6 3L6 7.75A8 7.75 2 180 0M10 7.75L10 3"
                          "M3 3L6 3M10 3L13 3M3 5.75L6 5.75M10 5.75L13 5.75",
    [SPFX_UI_ICON_FRAME] = "M2.75 5.5L2.75 2.75L5.5 2.75M10.5 2.75L13.25 2.75L13.25 5.5"
                           "M13.25 10.5L13.25 13.25L10.5 13.25M5.5 13.25L2.75 13.25L2.75 10.5D8 8 1.75",
    [SPFX_UI_ICON_OUTLINE] = "M2.75 4L13.25 4M6 8L13.25 8M6 12L13.25 12",
    [SPFX_UI_ICON_PROBLEM] = "M8 2.25L14.25 13.25L1.75 13.25ZM8 6.25L8 8.75D8 11 0.9",
    [SPFX_UI_ICON_INFO] = "O8 8 5.75M8 7.75L8 11D8 5.25 0.9",
    [SPFX_UI_ICON_HISTORY] = "O8 8 5.75M8 4.75L8 8L10.25 9.5",
    [SPFX_UI_ICON_EMPTY] = "O8 8 3.25",
    [SPFX_UI_ICON_IMAGE] = "R2 3 12 10 1.25M2.5 11.5L6.25 8L9 10.5L10.75 9L13.5 11.25D5.5 6 1",
    [SPFX_UI_ICON_MESH] = "M8 2L13 4.75L13 11.25L8 14L3 11.25L3 4.75ZM3 4.75L8 7.75L13 4.75M8 7.75L8 14",
    [SPFX_UI_ICON_LIGHT] = "O8 8 2.5M8 1.75L8 3M8 13L8 14.25M1.75 8L3 8M13 8L14.25 8M3.6 3.6L4.5 4.5"
                           "M11.5 11.5L12.4 12.4M12.4 3.6L11.5 4.5M4.5 11.5L3.6 12.4",
    [SPFX_UI_ICON_CAMERA] = "R1.75 4.25 8.5 7.5 1.25M10.25 7.25L14.25 4.75L14.25 11.25L10.25 8.75",
    [SPFX_UI_ICON_ENVIRONMENT] = "M2 10.5L14 10.5M4.5 13.25L11.5 13.25A8 10.5 3.5 180 360M8 2.75L8 4.25"
                                 "M2.9 5.4L3.9 6.4M13.1 5.4L12.1 6.4",
    [SPFX_UI_ICON_GROUP] = "M8 2.75L14 6.25L8 9.75L2 6.25ZM2 9.75L8 13.25L14 9.75",
    [SPFX_UI_ICON_SCENE] = "R2 2.75 12 10.5 1.25M2 9.75L14 9.75",
    [SPFX_UI_ICON_SCRIPT] = "M5 4.25L1.75 8L5 11.75M11 4.25L14.25 8L11 11.75M9.25 3.25L6.75 12.75",
    [SPFX_UI_ICON_SHEET] = "R2 2.75 12 10.5 1.25M2 6.25L14 6.25M2 9.75L14 9.75",
    [SPFX_UI_ICON_MATERIAL] = "O8 8 5.75A8 8 2.75 180 270",
    [SPFX_UI_ICON_SOUND] = "M2 6.25L4.5 6.25L7.75 3.25L7.75 12.75L4.5 9.75L2 9.75ZA8 8 4.25 -50 50",
    [SPFX_UI_ICON_FONT] = "M3.25 4.75L3.25 3L12.75 3L12.75 4.75M8 3L8 13M6.25 13L9.75 13",
    [SPFX_UI_ICON_FILE] =
        "M8.75 2.25L3.75 2.25L3.75 13.75L12.25 13.75L12.25 5.75ZM8.75 2.25L8.75 5.75L12.25 5.75",
    [SPFX_UI_ICON_FOLDER] = "M2 12.75L2 3.25L6.25 3.25L7.75 5L14 5L14 12.75Z",
};

typedef struct segment {
  float ax, ay, bx, by;
} segment;

typedef struct tracer {
  float scale, half; // Pixels per point, half the stroke in pixels.
  float x, y;        // Where the path is, in points.
  float start_x, start_y;
  segment segments[MAX_SEGMENTS];
  int count;
  bool full; // Something was left out.
} tracer;

// Whole pixels and at most a quarter of one more, or a line drags a grey shadow along its side. Never thinner
// than a pixel, which would only make it fade.
static float stroke_width(int px) {
  float width = STROKE * (float)px / GRID, whole = floorf(width), rest = width - whole;
  return BAS_MAX(rest < 0.75f ? whole + BAS_MIN(rest, 0.25f) : whole + 1, 1.0f);
}

// Moves a stroke's middle so that one of its edges falls between two pixels: a straight line is then sharp on
// that side at any size. It's the same shift for equal coordinates, so lines that meet still meet.
static float fit(const tracer *t, float points) {
  return roundf(points * t->scale - t->half) + t->half;
}

static void segment_add(tracer *t, float ax, float ay, float bx, float by) {
  if (t->count < MAX_SEGMENTS)
    t->segments[t->count++] = (segment){ax, ay, bx, by};
  else
    t->full = true;
}

static void line_to(tracer *t, float x, float y) {
  segment_add(t, fit(t, t->x), fit(t, t->y), fit(t, x), fit(t, y));
  t->x = x;
  t->y = y;
}

static void curve_to(tracer *t, const float *v) {
  float p[8] = {t->x, t->y, v[0], v[1], v[2], v[3], v[4], v[5]};
  for (int i = 0; i < 8; i++) p[i] = fit(t, p[i]);
  float x = p[0], y = p[1];
  for (int i = 1; i <= CURVE_STEPS; i++) {
    float s = (float)i / CURVE_STEPS, r = 1 - s;
    float a = r * r * r, b = 3 * r * r * s, c = 3 * r * s * s, d = s * s * s;
    float nx = a * p[0] + b * p[2] + c * p[4] + d * p[6], ny = a * p[1] + b * p[3] + c * p[5] + d * p[7];
    segment_add(t, x, y, nx, ny);
    x = nx;
    y = ny;
  }
  t->x = v[4];
  t->y = v[5];
}

static void arc(tracer *t, float cx, float cy, float r, float from, float to) {
  // Fitting the four extremes keeps a circle round and its sides as sharp as a line.
  float left = fit(t, cx - r), right = fit(t, cx + r), top = fit(t, cy - r), bottom = fit(t, cy + r);
  float mx = (left + right) / 2, my = (top + bottom) / 2, rx = (right - left) / 2, ry = (bottom - top) / 2;
  int steps = BAS_MAX((int)ceilf(fabsf(to - from) / 360 * ARC_STEPS), 1);
  float turn = 3.14159265f / 180, x = 0, y = 0;
  for (int i = 0; i <= steps; i++) {
    float angle = (from + (to - from) * (float)i / (float)steps) * turn;
    float nx = mx + cosf(angle) * rx, ny = my + sinf(angle) * ry;
    if (i) segment_add(t, x, y, nx, ny);
    x = nx;
    y = ny;
  }
}

static void round_rect(tracer *t, float x, float y, float w, float h, float r) {
  float k = r * 0.4477f, x1 = x + w, y1 = y + h; // How far a curve's handles stay from the corner.
  t->x = x + r;
  t->y = y;
  line_to(t, x1 - r, y);
  curve_to(t, (float[]){x1 - k, y, x1, y + k, x1, y + r});
  line_to(t, x1, y1 - r);
  curve_to(t, (float[]){x1, y1 - k, x1 - k, y1, x1 - r, y1});
  line_to(t, x + r, y1);
  curve_to(t, (float[]){x + k, y1, x, y1 - k, x, y1 - r});
  line_to(t, x, y + r);
  curve_to(t, (float[]){x, y + k, x + k, y, x + r, y});
}

static float distance(const segment *s, float x, float y) {
  float dx = s->bx - s->ax, dy = s->by - s->ay, px = x - s->ax, py = y - s->ay;
  float length = dx * dx + dy * dy;
  float along = length > 0 ? BAS_MIN(BAS_MAX((px * dx + py * dy) / length, 0.0f), 1.0f) : 0;
  return hypotf(px - along * dx, py - along * dy);
}

static bool inside(const tracer *t, int first, float x, float y) {
  bool in = false;
  for (int i = first; i < t->count; i++) {
    const segment *s = &t->segments[i];
    if ((s->ay > y) != (s->by > y) && x < s->ax + (y - s->ay) / (s->by - s->ay) * (s->bx - s->ax)) in = !in;
  }
  return in;
}

// Adds the segments from `first` on to the picture, where the strongest coverage wins, so that joints and
// crossings stay as clean as the lines.
static void ink(const tracer *t, int first, bool fill, int px, uint8_t *coverage) {
  for (int row = 0; row < px; row++) {
    for (int column = 0; column < px; column++) {
      float x = (float)column + 0.5f, y = (float)row + 0.5f, nearest = 1e9f;
      for (int i = first; i < t->count; i++) nearest = BAS_MIN(nearest, distance(&t->segments[i], x, y));
      float cover = t->half + 0.5f - nearest;
      if (fill && inside(t, first, x, y)) cover = 1;
      cover = BAS_MIN(BAS_MAX(cover, 0.0f), 1.0f);
      uint8_t *out = &coverage[row * px + column];
      *out = BAS_MAX(*out, (uint8_t)(cover * 255 + 0.5f));
    }
  }
}

static void dot(const tracer *t, const float *v, int px, uint8_t *coverage) {
  float cx = fit(t, v[0]), cy = fit(t, v[1]); // Like the lines it stands in one row with.
  for (int row = 0; row < px; row++) {
    for (int column = 0; column < px; column++) {
      float from = hypotf((float)column + 0.5f - cx, (float)row + 0.5f - cy);
      float cover = BAS_MIN(BAS_MAX(v[2] * t->scale + 0.5f - from, 0.0f), 1.0f);
      uint8_t *out = &coverage[row * px + column];
      *out = BAS_MAX(*out, (uint8_t)(cover * 255 + 0.5f));
    }
  }
}

// strtof would read "1.5" as 1 where the system writes decimals with a comma.
static const char *numbers(const char *at, float *out, int count) {
  for (int i = 0; i < count; i++) {
    while (*at == ' ') at++;
    float sign = 1, value = 0, place = 1;
    if (*at == '-') {
      sign = -1;
      at++;
    }
    for (; *at >= '0' && *at <= '9'; at++) value = value * 10 + (float)(*at - '0');
    if (*at == '.')
      for (at++; *at >= '0' && *at <= '9'; at++) value += (float)(*at - '0') * (place /= 10);
    out[i] = sign * value;
  }
  return at;
}

bool ui_icon_coverage(spfx_ui_icon icon, int px, uint8_t *coverage) {
  if (px < 1 || px > UI_ICON_MAX_PX) return false;
  memset(coverage, 0, (size_t)px * (size_t)px);
  if ((unsigned)icon >= SPFX_UI_ICON_COUNT || !shapes[icon]) return false;
  tracer t = {.scale = (float)px / GRID, .half = stroke_width(px) / 2};
  bool fill = false;
  float v[6];
  for (const char *at = shapes[icon]; *at;) {
    switch (*at++) {
    case 'F': fill = true; break;
    case 'M':
      at = numbers(at, v, 2);
      t.x = t.start_x = v[0];
      t.y = t.start_y = v[1];
      break;
    case 'L':
      at = numbers(at, v, 2);
      line_to(&t, v[0], v[1]);
      break;
    case 'C':
      at = numbers(at, v, 6);
      curve_to(&t, v);
      break;
    case 'Z':
      line_to(&t, t.start_x, t.start_y);
      if (fill) { // Filled alone, or the other lines would count as its outline.
        ink(&t, 0, true, px, coverage);
        t.count = 0;
        fill = false;
      }
      break;
    case 'O':
      at = numbers(at, v, 3);
      arc(&t, v[0], v[1], v[2], 0, 360);
      break;
    case 'A':
      at = numbers(at, v, 5);
      arc(&t, v[0], v[1], v[2], v[3], v[4]);
      break;
    case 'R':
      at = numbers(at, v, 5);
      round_rect(&t, v[0], v[1], v[2], v[3], v[4]);
      break;
    case 'D':
      at = numbers(at, v, 3);
      dot(&t, v, px, coverage);
      break;
    default: return false;
    }
  }
  ink(&t, 0, false, px, coverage);
  return !t.full;
}
