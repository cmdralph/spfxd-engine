// What the painter puts on the screen, pixel by pixel, on every graphics backend of this machine. The lists
// are written by hand, so nothing here depends on the theme.
#include "canvas.h"

#define SIDE 64

static const uint8_t red[4] = {200, 40, 20, 255}, blue[4] = {10, 60, 220, 255};

typedef struct sheet {
  canvas c;
  ui_painter painter;
  ui_quad quads[300];
  ui_cmd cmds[4];
  uint32_t quad_count, cmd_count;
  gfx_texture pictures[2]; // spfx_texture ids 1 (sRGB) and 2 (not). Id 3 is never loaded.
} sheet;

static ui_image_info find_picture(void *user, spfx_texture texture) {
  const sheet *s = user;
  if (texture.id != 1 && texture.id != 2) return (ui_image_info){0};
  return (ui_image_info){s->pictures[texture.id - 1], 16, 16, texture.id == 1};
}

static bool sheet_open(sheet *s, const char *backend) {
  *s = (sheet){0};
  if (!canvas_open(&s->c, backend, SIDE, SIDE)) return false;
  s->painter = ui_painter_gfx(s->c.gfx, (spfx_allocator){0}, find_picture, s);
  CHECK(s->painter.draw != NULL);
  return s->painter.draw != NULL;
}

static ui_quad *add(sheet *s, ui_quad_kind kind, float x0, float y0, float x1, float y1,
                    const uint8_t color[4]) {
  ui_quad *q = &s->quads[s->quad_count++];
  *q = (ui_quad){.rect = {x0, y0, x1, y1}, .clip = {0, 0, SIDE, SIDE}, .kind = (uint8_t)kind};
  memcpy(q->color, color, 4);
  memcpy(q->color2, color, 4);
  return q;
}

// Draws the list over nothing, or over what is there.
static void draw_over(sheet *s, bool clear) {
  if (!s->cmd_count) s->cmds[s->cmd_count++] = (ui_cmd){.count = s->quad_count};
  ui_draw_list list = {.quads = s->quads,
                       .quad_count = s->quad_count,
                       .cmds = s->cmds,
                       .cmd_count = s->cmd_count,
                       .width = SIDE,
                       .height = SIDE,
                       .text_weight = 0.5f};
  CHECK(gfx_frame_begin(s->c.gfx));
  s->painter.draw(s->painter.user, &list, s->c.target, clear);
  canvas_read(&s->c);
}

static void sheet_close(sheet *s) {
  s->painter.destroy(s->painter.user);
  for (int i = 0; i < 2; i++) gfx_texture_destroy(s->c.gfx, s->pictures[i]);
  canvas_close(&s->c);
}

#define CHECK_PIXEL(s, x, y, r, g, b, a) check_pixel(__LINE__, s, x, y, (const uint8_t[4]){r, g, b, a}, 1)
#define CHECK_COLOR(s, x, y, color)      check_pixel(__LINE__, s, x, y, color, 0)

static void check_pixel(int line, const sheet *s, int x, int y, const uint8_t want[4], int tolerance) {
  const uint8_t *got = canvas_at(&s->c, x, y);
  for (int i = 0; i < 4; i++)
    if (abs(got[i] - want[i]) > tolerance) {
      test_fail(__FILE__, line, "The pixel at %d, %d is %d %d %d %d, expected %d %d %d %d", x, y, got[0],
                got[1], got[2], got[3], want[0], want[1], want[2], want[3]);
      return;
    }
}

static const uint8_t nothing[4] = {0};

static void boxes(const char *backend) {
  sheet s;
  if (!sheet_open(&s, backend)) return;
  // Two boxes that share an edge, the first with a border two pixels wide.
  ui_quad *q = add(&s, UI_QUAD_BOX, 4, 4, 20, 20, red);
  q->border = 2 * 4;
  memcpy(q->border_color, blue, 4);
  add(&s, UI_QUAD_BOX, 20, 4, 30, 20, red);
  // Cut off by its clip on every side.
  q = add(&s, UI_QUAD_BOX, 30, 30, 60, 60, blue);
  memcpy(q->clip, (uint16_t[4]){40, 41, 50, 52}, sizeof(q->clip));
  // A line under it only.
  q = add(&s, UI_QUAD_BOX, 4, 30, 20, 40, red);
  q->border = 3 * 4;
  q->shape = SPFX_UI_EDGE_BOTTOM;
  memcpy(q->border_color, blue, 4);
  draw_over(&s, true);

  CHECK_COLOR(&s, 3, 10, nothing);
  CHECK_COLOR(&s, 4, 10, blue);
  CHECK_COLOR(&s, 5, 10, blue);
  CHECK_COLOR(&s, 6, 10, red);
  CHECK_COLOR(&s, 17, 10, red);
  CHECK_COLOR(&s, 18, 10, blue);
  CHECK_COLOR(&s, 19, 10, blue);
  CHECK_COLOR(&s, 20, 10, red); // No gap to its neighbour.
  CHECK_COLOR(&s, 10, 3, nothing);
  CHECK_COLOR(&s, 10, 4, blue);
  CHECK_COLOR(&s, 10, 19, blue);
  CHECK_COLOR(&s, 10, 20, nothing);
  CHECK_COLOR(&s, 4, 4, blue); // Square corners are whole.
  CHECK_COLOR(&s, 29, 19, red);

  CHECK_COLOR(&s, 39, 45, nothing);
  CHECK_COLOR(&s, 40, 41, blue);
  CHECK_COLOR(&s, 49, 51, blue);
  CHECK_COLOR(&s, 50, 45, nothing);
  CHECK_COLOR(&s, 45, 40, nothing);
  CHECK_COLOR(&s, 45, 52, nothing);

  CHECK_COLOR(&s, 4, 30, red);
  CHECK_COLOR(&s, 19, 36, red);
  CHECK_COLOR(&s, 4, 37, blue);
  CHECK_COLOR(&s, 19, 39, blue);
  sheet_close(&s);
}

static void corners(const char *backend) {
  sheet s;
  if (!sheet_open(&s, backend)) return;
  ui_quad *q = add(&s, UI_QUAD_BOX, 8, 8, 40, 40, red);
  memcpy(q->radius, (float[4]){8, 0, 16, 0}, sizeof(q->radius)); // Top left and bottom right.
  draw_over(&s, true);
  CHECK_COLOR(&s, 8, 8, nothing);
  CHECK_COLOR(&s, 39, 8, red);
  CHECK_COLOR(&s, 8, 39, red);
  CHECK_COLOR(&s, 39, 39, nothing);
  CHECK_COLOR(&s, 36, 36, nothing); // Only the larger radius reaches here.
  CHECK_COLOR(&s, 11, 11, red);
  CHECK_COLOR(&s, 16, 8, red); // The edge between the corners is sharp.
  CHECK_COLOR(&s, 20, 7, nothing);
  // A quarter circle covers pi / 4 of its square, so its soft pixels add up to that.
  double covered = 0;
  int soft = 0;
  for (int y = 24; y < 40; y++)
    for (int x = 24; x < 40; x++) {
      int a = canvas_at(&s.c, x, y)[3];
      covered += a / 255.0;
      soft += a > 0 && a < 255;
    }
  CHECK_NEAR(covered, 16 * 16 * 0.785398, 1.0);
  CHECK(soft > 10 && soft < 40);
  sheet_close(&s);
}

static void blending(const char *backend) {
  sheet s;
  if (!sheet_open(&s, backend)) return;
  add(&s, UI_QUAD_BOX, 0, 0, SIDE, SIDE, (const uint8_t[4]){100, 200, 50, 255});
  draw_over(&s, true);
  s.quad_count = s.cmd_count = 0;
  add(&s, UI_QUAD_BOX, 0, 0, 32, 32, (const uint8_t[4]){200, 0, 250, 128});
  ui_quad *q = add(&s, UI_QUAD_BOX, 0, 40, 40, 44, (const uint8_t[4]){0, 0, 0, 255});
  memcpy(q->color2, (const uint8_t[4]){255, 255, 255, 255}, 4);
  q->softness = 1; // To the right.
  draw_over(&s, false);
  CHECK_PIXEL(&s, 50, 10, 100, 200, 50, 255);
  // Displayed values are mixed, not light: halfway between 100 and 200 is 150.
  CHECK_PIXEL(&s, 10, 10, 150, 100, 150, 255);
  CHECK_PIXEL(&s, 0, 41, 3, 3, 3, 255);
  CHECK_PIXEL(&s, 20, 41, 131, 131, 131, 255);
  CHECK_PIXEL(&s, 39, 43, 252, 252, 252, 255);
  sheet_close(&s);
}

static void glyphs(const char *backend) {
  sheet s;
  if (!sheet_open(&s, backend)) return;
  static uint8_t pixels[32 * 32];
  memset(pixels, 0, sizeof(pixels));
  const uint8_t coverage[4] = {64, 128, 192, 255};
  memcpy(&pixels[5 * 32 + 3], coverage, 4);
  txt_atlas atlas = {.pixels = pixels, .width = 32, .height = 32, .dirty_y = 5, .dirty_w = 4, .dirty_h = 1};
  const uint8_t white[4] = {255, 255, 255, 255};
  ui_quad *q = add(&s, UI_QUAD_GLYPH, 10, 10, 14, 11, white);
  memcpy(q->uv, (uint16_t[4]){3, 5, 7, 6}, sizeof(q->uv));
  q = add(&s, UI_QUAD_GLYPH, 10, 20, 14, 21, white); // An icon: the same without the extra weight.
  memcpy(q->uv, (uint16_t[4]){3, 5, 7, 6}, sizeof(q->uv));
  q->shape = 1;

  CHECK(gfx_frame_begin(s.c.gfx));
  s.painter.atlas(s.painter.user, &atlas);
  CHECK(gfx_frame_end(s.c.gfx));
  draw_over(&s, true);
  for (int i = 0; i < 4; i++) {
    double a = coverage[i] / 255.0, v = (a + a * (1 - a) * 0.5) * 255;
    CHECK_NEAR(canvas_at(&s.c, 10 + i, 10)[3], v, 1);
    CHECK_NEAR(canvas_at(&s.c, 10 + i, 20)[3], coverage[i], 1);
  }
  CHECK_COLOR(&s, 9, 10, nothing);
  CHECK_COLOR(&s, 14, 10, nothing);

  // Only rows that changed are sent again: what was written to row 5 meanwhile stays out of sight.
  memset(&pixels[5 * 32], 7, 32);
  memset(&pixels[9 * 32], 255, 32);
  atlas.dirty_y = 9;
  memcpy(s.quads[1].uv, (uint16_t[4]){3, 9, 7, 10}, sizeof(s.quads[1].uv));
  CHECK(gfx_frame_begin(s.c.gfx));
  s.painter.atlas(s.painter.user, &atlas);
  CHECK(gfx_frame_end(s.c.gfx));
  CHECK_INT(gfx_get_stats(s.c.gfx).uploaded_bytes, 32);
  draw_over(&s, true);
  CHECK_COLOR(&s, 13, 10, white);
  CHECK_COLOR(&s, 10, 20, white);

  // A larger atlas is sent whole.
  static uint8_t large[64 * 64];
  memset(large, 0, sizeof(large));
  memset(&large[40 * 64 + 50], 255, 4);
  atlas = (txt_atlas){.pixels = large, .width = 64, .height = 64, .dirty_w = 1, .dirty_h = 1};
  memcpy(s.quads[1].uv, (uint16_t[4]){50, 40, 54, 41}, sizeof(s.quads[1].uv));
  CHECK(gfx_frame_begin(s.c.gfx));
  s.painter.atlas(s.painter.user, &atlas);
  CHECK(gfx_frame_end(s.c.gfx));
  draw_over(&s, true);
  CHECK_COLOR(&s, 10, 20, white);
  CHECK_COLOR(&s, 13, 10, nothing);
  sheet_close(&s);
}

static gfx_texture make_picture(gfx_device *gfx, bool srgb, const uint8_t *pixels) {
  gfx_texture t = gfx_texture_create(gfx, &(gfx_texture_desc){.width = 16,
                                                              .height = 16,
                                                              .layers = 1,
                                                              .format = srgb ? GFX_RGBA8_SRGB : GFX_RGBA8,
                                                              .name = "picture"});
  CHECK(gfx_texture_write(gfx, t, &(gfx_region){.width = 16, .height = 16}, pixels, 16 * 16 * 4));
  return t;
}

static void pictures(const char *backend) {
  sheet s;
  if (!sheet_open(&s, backend)) return;
  uint8_t pixels[256][4];
  for (int i = 0; i < 256; i++) {
    const uint8_t texel[4] = {(uint8_t)i, (uint8_t)(255 - i), (uint8_t)(i * 7), 255};
    memcpy(pixels[i], texel, 4);
  }
  s.pictures[0] = make_picture(s.c.gfx, true, pixels[0]);
  s.pictures[1] = make_picture(s.c.gfx, false, pixels[0]);
  const uint8_t white[4] = {255, 255, 255, 255};
  const uint16_t all[4] = {0, 0, 65535, 65535};
  for (int i = 0; i < 3; i++) {
    float x = (float)i * 20;
    memcpy(add(&s, UI_QUAD_IMAGE, x, 0, x + 16, 16, white)->uv, all, sizeof(all));
    s.cmds[s.cmd_count++] = (ui_cmd){{(uint64_t)i + 1}, s.quad_count - 1, i == 2 ? 3 : 1};
  }
  // In the same call as a picture that isn't loaded.
  add(&s, UI_QUAD_BOX, 40, 40, 44, 44, red);
  add(&s, UI_QUAD_BOX, 44, 40, 48, 44, blue);
  draw_over(&s, true);
  int wrong = 0;
  for (int i = 0; i < 256; i++)
    for (int k = 0; k < 2; k++)
      wrong += memcmp(canvas_at(&s.c, i % 16 + k * 20, i / 16), pixels[i], 4) != 0;
  CHECK_INT(wrong, 0);
  CHECK_COLOR(&s, 45, 5, nothing);
  CHECK_COLOR(&s, 41, 41, red);
  CHECK_COLOR(&s, 45, 41, blue);
  sheet_close(&s);
}

static void soft_shapes(const char *backend) {
  sheet s;
  if (!sheet_open(&s, backend)) return;
  const uint8_t black[4] = {0, 0, 0, 255};
  // The shadow of a box at 20..44, moved down by 4.
  ui_quad *q = add(&s, UI_QUAD_SHADOW, 20, 24, 44, 48, black);
  q->softness = 12;
  q->border = 4;
  for (int i = 0; i < 4; i++) q->radius[i] = 4;
  add(&s, UI_QUAD_LINE, 1, 1, 13, 7, red)->softness = 2 * 4;
  memcpy(s.quads[1].radius, (float[4]){4, 4, 10, 4}, sizeof(s.quads[1].radius));
  draw_over(&s, true);
  CHECK_COLOR(&s, 32, 32, nothing); // A see-through box above it stays clean.
  CHECK_COLOR(&s, 32, 20, nothing);
  int last = 256;
  for (int y = 44; y < 60; y++) {
    int a = canvas_at(&s.c, 32, y)[3];
    CHECK(a <= last);
    last = a;
  }
  CHECK_NEAR(canvas_at(&s.c, 32, 47)[3], 128 + 6, 6); // Half as strong at its own edge.
  CHECK(last <= 6);
  for (int d = 0; d < 16; d++) // The same on the left and on the right.
    CHECK_NEAR(canvas_at(&s.c, 19 - d, 36)[3], canvas_at(&s.c, 44 + d, 36)[3], 1);

  CHECK_COLOR(&s, 7, 3, red);
  CHECK_COLOR(&s, 7, 4, red);
  CHECK_COLOR(&s, 7, 2, nothing);
  CHECK_COLOR(&s, 7, 5, nothing);
  CHECK_COLOR(&s, 12, 4, nothing);
  sheet_close(&s);
}

#define ON_EVERY_BACKEND(test, name)                                                                         \
  TEST(name##_with_sdl) {                                                                                    \
    test("sdl");                                                                                             \
  }                                                                                                          \
  TEST(name##_with_opengl) {                                                                                 \
    test("gl");                                                                                              \
  }                                                                                                          \
  TEST(name##_with_opengl_es) {                                                                              \
    test("gles");                                                                                            \
  }

ON_EVERY_BACKEND(boxes, boxes_and_borders_cover_whole_pixels)
ON_EVERY_BACKEND(corners, corners_are_round_and_smooth)
ON_EVERY_BACKEND(blending, see_through_colors_mix_as_they_are_displayed)
ON_EVERY_BACKEND(glyphs, glyphs_get_weight_and_new_ones_arrive)
ON_EVERY_BACKEND(pictures, pictures_keep_the_values_of_their_file)
ON_EVERY_BACKEND(soft_shapes, shadows_fall_off_and_lines_are_sharp)
