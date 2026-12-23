#include "support.h"

static const uint8_t *pixel(const uint8_t *rgba, uint32_t width, uint32_t x, uint32_t y) {
  return rgba + ((size_t)y * width + x) * 4;
}

static void set(uint8_t *rgba, uint32_t width, uint32_t x, uint32_t y, const uint8_t color[4]) {
  memcpy(rgba + ((size_t)y * width + x) * 4, color, 4);
}

static const uint8_t RED[4] = {200, 10, 20, 255}, BLUE[4] = {5, 30, 220, 128};

TEST(bleed_gives_every_clear_pixel_the_nearest_colour) {
  uint8_t rgba[9 * 7 * 4] = {0};
  set(rgba, 9, 0, 3, RED);
  set(rgba, 9, 8, 3, BLUE);
  imp_bleed(rgba, 9, 7, bas_allocator_or_default((spfx_allocator){0}));
  for (uint32_t y = 0; y < 7; y++) {
    for (uint32_t x = 0; x < 9; x++) {
      const uint8_t *p = pixel(rgba, 9, x, y);
      bool original = y == 3 && (x == 0 || x == 8);
      CHECK_INT(p[3], original ? (x == 0 ? 255 : 128) : 0);
      // Columns 0 to 3 are nearer the red one, 5 to 8 the blue one; 4 is as near to both.
      if (x < 4) CHECK(!memcmp(p, RED, 3));
      if (x > 4) CHECK(!memcmp(p, BLUE, 3));
      if (x == 4) CHECK(!memcmp(p, RED, 3) || !memcmp(p, BLUE, 3));
    }
  }
}

TEST(bleed_reaches_every_direction) {
  uint8_t rgba[5 * 5 * 4] = {0};
  set(rgba, 5, 2, 2, RED);
  imp_bleed(rgba, 5, 5, bas_allocator_or_default((spfx_allocator){0}));
  for (uint32_t i = 0; i < 25; i++) CHECK(!memcmp(rgba + i * 4, RED, 3));
}

TEST(bleed_leaves_a_picture_without_both_kinds_alone) {
  uint8_t clear[4 * 2 * 4], before[sizeof(clear)];
  for (size_t i = 0; i < sizeof(clear); i++) clear[i] = i % 4 == 3 ? 0 : (uint8_t)i;
  memcpy(before, clear, sizeof(clear));
  imp_bleed(clear, 4, 2, bas_allocator_or_default((spfx_allocator){0}));
  CHECK(!memcmp(clear, before, sizeof(clear)));
  for (size_t i = 3; i < sizeof(clear); i += 4) clear[i] = 1;
  memcpy(before, clear, sizeof(clear));
  imp_bleed(clear, 4, 2, bas_allocator_or_default((spfx_allocator){0}));
  CHECK(!memcmp(clear, before, sizeof(clear)));
}

static bool cook(const uint8_t *rgba, uint32_t width, uint32_t height, uint32_t flags, spfx_bytes *out,
                 reports *r) {
  bytes png = png_make(width, height, rgba);
  bool good = imp_texture_cook((spfx_bytes){png.ptr, png.size}, "art/a.png", flags, (spfx_allocator){0},
                               report_sink(r), out);
  free(png.ptr);
  return good;
}

static void release(spfx_bytes b) {
  bas_free(bas_allocator_or_default((spfx_allocator){0}), (void *)(uintptr_t)b.ptr, b.len);
}

TEST(a_picture_becomes_a_texture_the_loader_takes) {
  uint8_t rgba[3 * 2 * 4] = {0};
  set(rgba, 3, 0, 0, RED);
  set(rgba, 3, 2, 1, BLUE);
  spfx_bytes out;
  reports r = {0};
  CHECK(cook(rgba, 3, 2, SPFX_TEXTURE_SHARP, &out, &r));
  CHECK_INT(r.count, 0);
  CHECK_INT(out.len, sizeof(spfx_texture_payload) + sizeof(rgba));
  spfx_texture_payload head;
  memcpy(&head, out.ptr, sizeof(head));
  CHECK_INT(head.width, 3);
  CHECK_INT(head.height, 2);
  CHECK_INT(head.flags, SPFX_TEXTURE_SHARP);
  CHECK_INT(head.zero, 0);
  const uint8_t *pixels = (const uint8_t *)out.ptr + sizeof(head);
  CHECK(!memcmp(pixel(pixels, 3, 0, 0), RED, 4));
  CHECK(!memcmp(pixel(pixels, 3, 2, 1), BLUE, 4));
  CHECK(!memcmp(pixel(pixels, 3, 1, 0), RED, 3)); // Bled.
  CHECK_INT(pixel(pixels, 3, 1, 0)[3], 0);

  record *sent = record_new();
  sent->io.emit(sent, NULL, SPFX_BLOB_TEXTURE, SPFX_TEXTURE_LAYOUT, out);
  loaded *l = loaded_new(sent);
  const ast_image *image = ast_get_image(l->assets, MODEL_ASSET);
  ast_update(l->assets, true);
  CHECK_INT(image->state, AST_READY);
  CHECK_INT(image->width, 3);
  CHECK_INT(image->height, 2);
  CHECK_INT(l->reports.count, 0);
  loaded_free(l);
  record_free(sent);
  release(out);
}

TEST(data_pictures_keep_the_colour_under_clear_pixels) {
  uint8_t rgba[2 * 1 * 4] = {9, 8, 7, 255, 1, 2, 3, 0};
  spfx_bytes out;
  reports r = {0};
  CHECK(cook(rgba, 2, 1, SPFX_TEXTURE_LINEAR, &out, &r));
  CHECK(!memcmp((const uint8_t *)out.ptr + sizeof(spfx_texture_payload), rgba, sizeof(rgba)));
  release(out);
}

TEST(a_damaged_picture_is_refused_and_explained) {
  uint8_t rgba[4 * 4 * 4] = {0};
  bytes png = png_make(4, 4, rgba);
  for (size_t cut = 0; cut < png.size - 12; cut += 7) {
    spfx_bytes out = {png.ptr, 1};
    reports r = {0};
    CHECK(!imp_texture_cook((spfx_bytes){png.ptr, cut}, "art/a.png", 0, (spfx_allocator){0}, report_sink(&r),
                            &out));
    CHECK(!out.ptr && !out.len);
    CHECK(r.errors >= 1);
    CHECK(strstr(r.message, "a.png"));
  }
  free(png.ptr);
}
