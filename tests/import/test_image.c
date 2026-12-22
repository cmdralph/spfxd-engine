#include "test.h"

#include "base/base.h"
#include "import/image.h"

#include <SDL3/SDL.h>

// ---- Helpers
// -----------------------------------------------------------------------------------------------

typedef struct seen {
  int count;
  char code[64], message[256], hint[128], path[128];
} seen;

static void remember(void *user, const spfx_diag *d) {
  seen *s = user;
  s->count++;
  SDL_strlcpy(s->code, d->code, sizeof(s->code));
  SDL_strlcpy(s->message, d->message, sizeof(s->message));
  SDL_strlcpy(s->hint, d->hint ? d->hint : "", sizeof(s->hint));
  SDL_strlcpy(s->path, d->path ? d->path : "", sizeof(s->path));
}

typedef struct heap {
  int allocations;
  size_t live;
} heap;

static void *counting(void *user, void *ptr, size_t old_size, size_t new_size) {
  heap *h = user;
  h->live = h->live - old_size + new_size;
  if (!new_size) {
    SDL_free(ptr);
    return NULL;
  }
  h->allocations++;
  return SDL_realloc(ptr, new_size);
}

typedef struct file {
  uint8_t *data;
  size_t size;
} file;

static file load(const char *name) {
  char path[256];
  SDL_snprintf(path, sizeof(path), "tests/data/images/%s", name);
  file f = {0};
  f.data = SDL_LoadFile(path, &f.size);
  if (!f.data) test_fail(__FILE__, __LINE__, "%s can't be read: %s", path, SDL_GetError());
  return f;
}

// An exact-size copy, so the address sanitizer catches any read past the end.
static bool decode_bytes(const uint8_t *data, size_t size, seen *s, heap *h, imp_image *out) {
  uint8_t *copy = SDL_malloc(size ? size : 1);
  if (size) memcpy(copy, data, size);
  bool ok = imp_image_decode((spfx_bytes){copy, size}, "art/hero.png", (spfx_allocator){counting, h},
                             (spfx_diag_sink){remember, s}, out);
  SDL_free(copy);
  return ok;
}

// Decoding must fail with this code, give nothing back and keep no memory.
static void refused_at(int line, const uint8_t *data, size_t size, const char *code) {
  seen s = {0};
  heap h = {0};
  imp_image image = {1, 1, NULL};
  bool ok = decode_bytes(data, size, &s, &h, &image);
  if (ok || s.count != 1 || strcmp(s.code, code) != 0 || image.pixels || image.width || h.live)
    test_fail(__FILE__, line, "expected %s for %zu bytes, got ok=%d, %d reports, \"%s\" (%s), %zu bytes kept",
              code, size, ok, s.count, s.code, s.message, h.live);
}
#define REFUSED(data, size, code) refused_at(__LINE__, data, size, code)

static void put32(uint8_t *at, uint32_t value) {
  for (int i = 0; i < 4; i++) at[i] = (uint8_t)(value >> (24 - 8 * i));
}

static uint32_t get32(const uint8_t *at) {
  return (uint32_t)at[0] << 24 | (uint32_t)at[1] << 16 | (uint32_t)at[2] << 8 | at[3];
}

// The offset of a PNG chunk's length field.
static size_t chunk_at(const file *f, const char *type) {
  for (size_t at = 8; at + 12 <= f->size; at += 12 + get32(f->data + at))
    if (memcmp(f->data + at + 4, type, 4) == 0) return at;
  test_fail(__FILE__, __LINE__, "there is no %s chunk", type);
  return 8;
}

static void fix_checksum(file *f, const char *type) {
  size_t at = chunk_at(f, type);
  uint32_t length = get32(f->data + at);
  put32(f->data + at + 8 + length, SDL_crc32(0, f->data + at + 4, 4 + (size_t)length));
}

// The offset of a JPEG marker's 0xff, looking only at the segments before the first scan.
static size_t marker_at(const file *f, uint8_t marker) {
  for (size_t at = 2; at + 4 <= f->size; at += 2 + ((size_t)f->data[at + 2] << 8 | f->data[at + 3])) {
    if (f->data[at + 1] == marker) return at;
    if (f->data[at + 1] == 0xda) break;
  }
  test_fail(__FILE__, __LINE__, "there is no marker %02x", marker);
  return 2;
}

// ---- PNG, pixel for pixel
// ----------------------------------------------------------------------------------

#define PNG_W 9
#define PNG_H 7

// The sample formula of the script that made the files.
static uint32_t sample(int x, int y, int c, int depth) {
  if (depth == 16) return (uint32_t)(x * 7919 + y * 3571 + c * 12345) & 0xffff;
  if (depth == 8) return (uint32_t)(x * 37 + y * 53 + c * 89) & 0xff;
  return (uint32_t)(x + y * 3 + c) % (1u << depth);
}

// 16 bits keep their high byte, and fewer than 8 are stretched over the whole range.
static uint8_t to8(uint32_t value, int depth) {
  return (uint8_t)(depth == 16 ? value >> 8 : value * 255 / ((1u << depth) - 1));
}

enum { GREY = 0, RGB = 2, PALETTE = 3, GREY_ALPHA = 4, RGBA = 6 };
enum { PLAIN, KEYED, FADED }; // Keyed: the colour at (2, 1) is transparent. Faded: palette alpha.

static void expected_pixel(int x, int y, int colour, int depth, int extra, uint8_t out[4]) {
  out[3] = 255;
  if (colour == PALETTE) {
    uint32_t i = sample(x, y, 0, depth);
    out[0] = (uint8_t)(i * 16);
    out[1] = (uint8_t)(255 - i * 16);
    out[2] = (uint8_t)(i * 7);
    if (extra == FADED && i < 4) out[3] = (uint8_t)(i * 50);
    return;
  }
  bool grey = colour == GREY || colour == GREY_ALPHA;
  for (int c = 0; c < 3; c++) out[c] = to8(sample(x, y, grey ? 0 : c, depth), depth);
  if (colour == GREY_ALPHA) out[3] = to8(sample(x, y, 1, depth), depth);
  if (colour == RGBA) out[3] = to8(sample(x, y, 3, depth), depth);
  if (extra != KEYED) return;
  bool key = true;
  for (int c = 0; c < (grey ? 1 : 3); c++) key = key && sample(x, y, c, depth) == sample(2, 1, c, depth);
  // Wuffs gives a colour-keyed pixel as transparent black.
  if (key) memset(out, 0, 4);
}

static void check_png(const char *name, int colour, int depth, int extra) {
  file f = load(name);
  if (!f.data) return;
  seen s = {0};
  heap h = {0};
  imp_image image = {0};
  if (!decode_bytes(f.data, f.size, &s, &h, &image)) {
    test_fail(__FILE__, __LINE__, "%s didn't decode: %s", name, s.message);
  } else {
    CHECK_INT(image.width, PNG_W);
    CHECK_INT(image.height, PNG_H);
    CHECK_INT(s.count, 0);
    CHECK_INT(h.live, PNG_W * PNG_H * 4);
    int wrong = 0;
    for (int y = 0; y < PNG_H; y++)
      for (int x = 0; x < PNG_W; x++) {
        uint8_t want[4];
        expected_pixel(x, y, colour, depth, extra, want);
        const uint8_t *got = image.pixels + (y * PNG_W + x) * 4;
        if (memcmp(got, want, 4) != 0 && !wrong++)
          test_fail(__FILE__, __LINE__, "%s at %d,%d is %d %d %d %d, expected %d %d %d %d", name, x, y,
                    got[0], got[1], got[2], got[3], want[0], want[1], want[2], want[3]);
      }
  }
  imp_image_free((spfx_allocator){counting, &h}, &image);
  CHECK(!image.pixels);
  CHECK_INT(h.live, 0);

  imp_image_info info;
  CHECK(imp_image_info_read((spfx_bytes){f.data, f.size}, name, (spfx_diag_sink){remember, &s}, &info));
  CHECK_INT(info.width, PNG_W);
  CHECK_INT(info.height, PNG_H);
  CHECK_INT(info.has_alpha, colour == GREY_ALPHA || colour == RGBA || extra != PLAIN);
  SDL_free(f.data);
}

TEST(png_grey) {
  check_png("grey1.png", GREY, 1, PLAIN);
  check_png("grey2.png", GREY, 2, PLAIN);
  check_png("grey4.png", GREY, 4, PLAIN);
  check_png("grey8.png", GREY, 8, PLAIN);
  check_png("grey16.png", GREY, 16, PLAIN);
  check_png("grey_alpha8.png", GREY_ALPHA, 8, PLAIN);
  check_png("grey_alpha16.png", GREY_ALPHA, 16, PLAIN);
}

TEST(png_rgb) {
  check_png("rgb8.png", RGB, 8, PLAIN);
  check_png("rgb16.png", RGB, 16, PLAIN);
  check_png("rgba8.png", RGBA, 8, PLAIN);
  check_png("rgba16.png", RGBA, 16, PLAIN);
}

TEST(png_palette) {
  check_png("palette1.png", PALETTE, 1, PLAIN);
  check_png("palette2.png", PALETTE, 2, PLAIN);
  check_png("palette4.png", PALETTE, 4, PLAIN);
  check_png("palette8.png", PALETTE, 8, PLAIN);
  check_png("palette4_alpha.png", PALETTE, 4, FADED);
}

TEST(png_colour_key) {
  check_png("grey4_key.png", GREY, 4, KEYED);
  check_png("grey16_key.png", GREY, 16, KEYED);
  check_png("rgb8_key.png", RGB, 8, KEYED);
  check_png("rgb16_key.png", RGB, 16, KEYED);
}

TEST(png_interlaced) {
  check_png("rgba8_interlaced.png", RGBA, 8, PLAIN);
  check_png("rgb16_interlaced.png", RGB, 16, PLAIN);
  check_png("palette1_interlaced.png", PALETTE, 1, PLAIN);
}

// ---- JPEG
// --------------------------------------------------------------------------------------------------

#define JPG_W 24
#define JPG_H 17

static bool decode_file(const char *name, imp_image *image) {
  file f = load(name);
  seen s = {0};
  imp_image_info info = {0};
  bool ok = f.data &&
            imp_image_info_read((spfx_bytes){f.data, f.size}, name, (spfx_diag_sink){remember, &s}, &info) &&
            imp_image_decode((spfx_bytes){f.data, f.size}, name, (spfx_allocator){0},
                             (spfx_diag_sink){remember, &s}, image);
  if (!ok) test_fail(__FILE__, __LINE__, "%s didn't decode: %s", name, s.message);
  SDL_free(f.data);
  if (!ok) return false;
  CHECK(!info.has_alpha);
  CHECK_INT(info.width, JPG_W);
  CHECK_INT(info.height, JPG_H);
  CHECK_INT(image->width, JPG_W);
  CHECK_INT(image->height, JPG_H);
  return image->width == JPG_W && image->height == JPG_H;
}

// The pictures were made from the gradient red = 10x, green = 14y, blue = 128, so lossy coding stays close.
static int furthest_from_gradient(const imp_image *image, bool grey) {
  int furthest = 0;
  for (int y = 0; y < JPG_H; y++)
    for (int x = 0; x < JPG_W; x++) {
      const uint8_t *got = image->pixels + (y * JPG_W + x) * 4;
      int want[3] = {x * 10, y * 14, 128};
      if (grey) want[0] = want[1] = want[2] = (299 * want[0] + 587 * want[1] + 114 * want[2] + 500) / 1000;
      for (int c = 0; c < 3; c++) furthest = BAS_MAX(furthest, SDL_abs(got[c] - want[c]));
      CHECK_INT(got[3], 255);
    }
  return furthest;
}

TEST(jpeg_baseline_and_progressive) {
  imp_image baseline = {0}, progressive = {0};
  if (decode_file("baseline.jpg", &baseline) && decode_file("progressive.jpg", &progressive)) {
    // Colour is stored at half size, so libjpeg's djpeg is off by 10 here too.
    CHECK(furthest_from_gradient(&baseline, false) <= 10);
    CHECK(furthest_from_gradient(&progressive, false) <= 10);
    // Both hold the same coefficients, only in a different order.
    CHECK(memcmp(baseline.pixels, progressive.pixels, JPG_W * JPG_H * 4) == 0);
  }
  imp_image_free((spfx_allocator){0}, &baseline);
  imp_image_free((spfx_allocator){0}, &progressive);
}

TEST(jpeg_grey) {
  imp_image image = {0};
  if (decode_file("grey.jpg", &image)) {
    CHECK(furthest_from_gradient(&image, true) <= 2);
    for (int i = 0; i < JPG_W * JPG_H * 4; i += 4)
      CHECK(image.pixels[i] == image.pixels[i + 1] && image.pixels[i] == image.pixels[i + 2]);
  }
  imp_image_free((spfx_allocator){0}, &image);
  imp_image_free((spfx_allocator){0}, &image); // Freeing an empty picture does nothing.
}

// ---- Bad files
// ---------------------------------------------------------------------------------------------

static const char *const all_files[] = {
    "grey1.png",
    "grey2.png",
    "grey4.png",
    "grey8.png",
    "grey16.png",
    "grey_alpha8.png",
    "grey_alpha16.png",
    "rgb8.png",
    "rgb16.png",
    "rgba8.png",
    "rgba16.png",
    "palette1.png",
    "palette2.png",
    "palette4.png",
    "palette8.png",
    "palette4_alpha.png",
    "grey4_key.png",
    "grey16_key.png",
    "rgb8_key.png",
    "rgb16_key.png",
    "rgba8_interlaced.png",
    "rgb16_interlaced.png",
    "palette1_interlaced.png",
    "baseline.jpg",
    "progressive.jpg",
    "grey.jpg",
    "orient1.jpg",
    "orient6.jpg",
};

TEST(truncated_at_every_length) {
  for (int i = 0; i < BAS_COUNT(all_files); i++) {
    file f = load(all_files[i]);
    for (size_t cut = 0; f.data && cut < f.size; cut++) {
      seen s = {0};
      heap h = {0};
      imp_image image;
      bool ok = decode_bytes(f.data, cut, &s, &h, &image);
      const char *code = cut ? "import.image-truncated" : "import.image-empty";
      if (ok || strcmp(s.code, code) != 0 || h.allocations) {
        test_fail(__FILE__, __LINE__, "%s cut to %zu bytes: ok=%d, \"%s\", %d allocations", all_files[i], cut,
                  ok, s.code, h.allocations);
        imp_image_free((spfx_allocator){counting, &h}, &image);
        break;
      }
    }
    SDL_free(f.data);
  }
}

TEST(truncated_is_explained) {
  file f = load("rgba8.png");
  seen s = {0};
  heap h = {0};
  imp_image image;
  CHECK(!decode_bytes(f.data, f.size - 1, &s, &h, &image));
  CHECK_STR(s.message, "hero.png ends too early.");
  CHECK_STR(s.hint, "Export it again.");
  CHECK_STR(s.path, "art/hero.png");

  // With no path the message still reads as a sentence.
  imp_image_info info;
  CHECK(!imp_image_info_read((spfx_bytes){f.data, 20}, NULL, (spfx_diag_sink){remember, &s}, &info));
  CHECK_STR(s.message, "The picture ends too early.");
  CHECK_INT(info.width, 0);
  SDL_free(f.data);
}

TEST(bytes_after_the_end_are_ignored) {
  const char *names[] = {"rgba8.png", "baseline.jpg"};
  for (int i = 0; i < BAS_COUNT(names); i++) {
    file f = load(names[i]);
    f.data = SDL_realloc(f.data, f.size + 16);
    memset(f.data + f.size, 0xab, 16);
    seen s = {0};
    heap h = {0};
    imp_image image;
    CHECK(decode_bytes(f.data, f.size + 16, &s, &h, &image));
    imp_image_free((spfx_allocator){counting, &h}, &image);
    SDL_free(f.data);
  }
}

TEST(damaged_png) {
  file f = load("rgba8.png");
  size_t idat = chunk_at(&f, "IDAT");
  f.data[idat + 12] ^= 0x55;
  REFUSED(f.data, f.size, "import.image-damaged"); // The checksum no longer matches.
  fix_checksum(&f, "IDAT");
  REFUSED(f.data, f.size, "import.image-damaged"); // Now only the decoder can tell.
  SDL_free(f.data);

  // One more row than the data holds: a decoder could give back most of a picture.
  f = load("rgba8.png");
  put32(f.data + 20, PNG_H + 1);
  fix_checksum(&f, "IHDR");
  REFUSED(f.data, f.size, "import.image-damaged");
  // One row fewer than it holds.
  put32(f.data + 20, PNG_H - 1);
  fix_checksum(&f, "IHDR");
  REFUSED(f.data, f.size, "import.image-damaged");
  f.data[24] = 7; // No such bit depth.
  fix_checksum(&f, "IHDR");
  REFUSED(f.data, f.size, "import.image-damaged");
  f.data[29] ^= 1; // A wrong header checksum.
  REFUSED(f.data, f.size, "import.image-damaged");
  SDL_free(f.data);

  f = load("palette4_alpha.png");
  f.data[chunk_at(&f, "tRNS") + 9] ^= 1;
  REFUSED(f.data, f.size, "import.image-damaged");
  SDL_free(f.data);

  f = load("palette4.png");
  memcpy(f.data + chunk_at(&f, "PLTE") + 4, "abCd", 4); // A palette picture without its palette.
  REFUSED(f.data, f.size, "import.image-damaged");
  SDL_free(f.data);
}

TEST(damaged_jpeg) {
  file f = load("baseline.jpg");
  size_t tables = marker_at(&f, 0xdb);
  f.data[tables + 1] = 0xe5; // The first quantization table becomes an unknown application segment.
  REFUSED(f.data, f.size, "import.image-damaged");
  f.data[tables] = 0; // No marker where one must be.
  REFUSED(f.data, f.size, "import.image-damaged");
  SDL_free(f.data);

  static const uint8_t no_frame[] = {0xff, 0xd8, 0xff, 0xd9}; // Ends before saying how big it is.
  REFUSED(no_frame, sizeof(no_frame), "import.image-damaged");
  static const uint8_t no_scan[] = {0xff, 0xd8, 0xff, 0xc0, 0, 11, 8, 0, 8, 0, 8, 1, 1, 0x11, 0, 0xff, 0xd9};
  REFUSED(no_scan, sizeof(no_scan), "import.image-damaged");
}

TEST(other_formats_are_named) {
  static const struct {
    const char *bytes;
    size_t size;
    const char *message;
  } cases[] = {
#define OTHER(bytes, what) {bytes, sizeof(bytes) - 1, "hero.png is " what " file, which can't be imported."}
      OTHER("GIF89a\1\0\1\0", "a GIF"),
      OTHER("RIFF\x10\0\0\0WEBPVP8 ", "a WebP"),
      OTHER("BM\x3a\0\0\0\0\0\0\0\x36\0\0\0", "a BMP"),
      OTHER("8BPS\0\1\0\0\0\0", "a Photoshop (PSD)"),
      OTHER("\0\0\2\0\0\0\0\0\0\0\0\0\x10\0\x10\0\x20\x08", "a TGA"),
      OTHER("\0\1\1\0\0\0\1\x18\0\0\0\0\x10\0\x10\0\x08\0", "a TGA"),
      OTHER("II*\0\x08\0\0\0", "a TIFF"),
      OTHER("\0\0\0\x18"
            "ftypheic",
            "a HEIC"),
      OTHER("\0\0\0\x18"
            "ftypavif",
            "an AVIF"),
#undef OTHER
      {"just some text", 14, "hero.png isn't a PNG or JPEG file."},
      {"\x89PNG\n\x1a\n\0", 8, "hero.png isn't a PNG or JPEG file."},
  };
  for (int i = 0; i < BAS_COUNT(cases); i++) {
    seen s = {0};
    heap h = {0};
    imp_image image;
    CHECK(!decode_bytes((const uint8_t *)cases[i].bytes, cases[i].size, &s, &h, &image));
    CHECK_STR(s.code, "import.image-unsupported-format");
    CHECK_STR(s.message, cases[i].message);
    CHECK_STR(s.hint, "Save it as a PNG or JPEG.");
    CHECK_INT(h.allocations, 0);
  }
}

TEST(unsupported_jpeg_kinds) {
  uint8_t jpeg[] = {0xff, 0xd8, 0xff, 0xc0, 0,    20, 8, 0,    8, 0, 8,    4,
                    1,    0x11, 0,    2,    0x11, 0,  3, 0x11, 0, 4, 0x11, 0};
  REFUSED(jpeg, sizeof(jpeg), "import.image-unsupported-variant"); // CMYK.
  jpeg[11] = 3;
  jpeg[6] = 12; // Bits per channel.
  REFUSED(jpeg, sizeof(jpeg), "import.image-unsupported-variant");
  jpeg[6] = 8;
  jpeg[3] = 0xc3; // Lossless.
  REFUSED(jpeg, sizeof(jpeg), "import.image-unsupported-variant");
  jpeg[3] = 0xc0;
  jpeg[11] = 2;
  REFUSED(jpeg, sizeof(jpeg), "import.image-damaged");
}

// The header passes our own checks and only the decoder knows it can't do this.
TEST(jpeg_feature_the_decoder_lacks) {
  file f = load("baseline.jpg");
  size_t frame = marker_at(&f, 0xc0);
  f.data[frame + 11] = 0x31; // Sampling factors of 3 and 2 don't divide evenly.
  f.data[frame + 14] = 0x21;
  REFUSED(f.data, f.size, "import.image-unsupported-variant");
  SDL_free(f.data);
}

TEST(animated_png_gives_its_still_picture) {
  file f = load("rgba8.png");
  size_t at = chunk_at(&f, "IDAT");
  uint8_t animation[20] = {0, 0, 0, 8, 'a', 'c', 'T', 'L', 0, 0, 0, 1}; // One frame, looping for ever.
  put32(animation + 16, SDL_crc32(0, animation + 4, 12));
  f.data = SDL_realloc(f.data, f.size + sizeof(animation));
  memmove(f.data + at + sizeof(animation), f.data + at, f.size - at);
  memcpy(f.data + at, animation, sizeof(animation));
  seen s = {0};
  heap h = {0};
  imp_image image = {0};
  CHECK(decode_bytes(f.data, f.size + sizeof(animation), &s, &h, &image));
  uint8_t want[4];
  expected_pixel(8, 6, RGBA, 8, PLAIN, want);
  CHECK(image.pixels && memcmp(image.pixels + (6 * PNG_W + 8) * 4, want, 4) == 0);
  imp_image_free((spfx_allocator){counting, &h}, &image);
  SDL_free(f.data);
}

TEST(sizes_are_checked_before_allocating) {
  file f = load("rgba8.png");
  static const struct {
    uint32_t width, height;
    const char *code;
  } cases[] = {
      {0, PNG_H, "import.image-empty"},
      {PNG_W, 0, "import.image-empty"},
      {IMP_IMAGE_MAX_SIDE + 1, 1, "import.image-too-large"},
      {1, IMP_IMAGE_MAX_SIDE + 1, "import.image-too-large"},
      {0xffffffffu, 0xffffffffu, "import.image-too-large"},
      // Within both limits, but the file is far too small to hold it.
      {8000, 8000, "import.image-damaged"},
      {IMP_IMAGE_MAX_SIDE, IMP_IMAGE_MAX_SIDE, "import.image-too-large"},
  };
  for (int i = 0; i < BAS_COUNT(cases); i++) {
    put32(f.data + 16, cases[i].width);
    put32(f.data + 20, cases[i].height);
    fix_checksum(&f, "IHDR");
    seen s = {0};
    heap h = {0};
    imp_image image;
    CHECK(!decode_bytes(f.data, f.size, &s, &h, &image));
    CHECK_STR(s.code, cases[i].code);
    CHECK_INT(h.allocations, 0);
  }
  // The header alone is fine at the limit.
  seen s = {0};
  imp_image_info info;
  CHECK(imp_image_info_read((spfx_bytes){f.data, f.size}, "big.png", (spfx_diag_sink){remember, &s}, &info));
  CHECK_INT(info.width, IMP_IMAGE_MAX_SIDE);
  SDL_free(f.data);

  f = load("baseline.jpg");
  size_t frame = marker_at(&f, 0xc0);
  uint8_t *height = f.data + frame + 5, *width = f.data + frame + 7;
  height[0] = 0x4e, height[1] = 0x20; // 20000
  REFUSED(f.data, f.size, "import.image-too-large");
  height[0] = 0, height[1] = 0;
  REFUSED(f.data, f.size, "import.image-empty");
  height[0] = width[0] = 0x1f, height[1] = width[1] = 0x40; // 8000 by 8000
  REFUSED(f.data, f.size, "import.image-damaged");
  height[0] = width[0] = 0x40, height[1] = width[1] = 0; // 16384 by 16384
  REFUSED(f.data, f.size, "import.image-too-large");
  SDL_free(f.data);
}

// ---- Memory limit
// ------------------------------------------------------------------------------------------

TEST(decoding_memory_is_capped) {
  file f = load("rgba16.png");
  put32(f.data + 16, IMP_IMAGE_MAX_SIDE);
  put32(f.data + 20, IMP_IMAGE_MAX_SIDE);
  fix_checksum(&f, "IHDR");
  seen s = {0};
  heap h = {0};
  imp_image image;
  CHECK(!decode_bytes(f.data, f.size, &s, &h, &image));
  CHECK_STR(s.code, "import.image-too-large");
  CHECK_STR(s.message, "hero.png is 16384 by 16384 pixels and would need 3.01 GiB of memory to open, more "
                       "than the 1.25 GiB allowed.");
  CHECK_STR(s.hint, "Make it smaller and export it again.");
  CHECK_INT(h.allocations, 0);

  // 16-bit RGBA takes 12 bytes a pixel while decoding, so the limit falls near 10570 pixels square.
  static const struct {
    uint32_t side;
    const char *code;
  } edge[] = {{10500, "import.image-damaged"}, {10600, "import.image-too-large"}};
  for (int i = 0; i < BAS_COUNT(edge); i++) {
    put32(f.data + 16, edge[i].side);
    put32(f.data + 20, edge[i].side);
    fix_checksum(&f, "IHDR");
    REFUSED(f.data, f.size, edge[i].code);
  }
  SDL_free(f.data);

  // Turning a photo needs a second picture: 13000 square grey fits upright but not turned.
  static const char *const names[] = {"orient1.jpg", "orient6.jpg"};
  static const char *const codes[] = {"import.image-damaged", "import.image-too-large"};
  for (int i = 0; i < 2; i++) {
    f = load(names[i]);
    size_t frame = marker_at(&f, 0xc0);
    f.data[frame + 5] = f.data[frame + 7] = 13000 >> 8;
    f.data[frame + 6] = f.data[frame + 8] = 13000 & 255;
    f.data[frame + 9] = 1; // Grey keeps the working space small.
    REFUSED(f.data, f.size, codes[i]);
    SDL_free(f.data);
  }
}

// ---- Exif orientation
// --------------------------------------------------------------------------------------

// The stored picture is 32 by 16, in four flat quarters: red, green, blue and white in reading order.
static const uint8_t quarter_colours[4][3] = {{220, 40, 40}, {40, 200, 40}, {40, 40, 220}, {240, 240, 240}};

// Which stored quarter each shown quarter holds, in reading order, for orientations 1 to 8.
static const int shown_quarters[8][4] = {{0, 1, 2, 3}, {1, 0, 3, 2}, {3, 2, 1, 0}, {2, 3, 0, 1},
                                         {0, 2, 1, 3}, {2, 0, 3, 1}, {3, 1, 2, 0}, {1, 3, 0, 2}};

// Checks that a file shows the quarters as this orientation should, both decoded and described.
static void check_turned(int line, const uint8_t *data, size_t size, int orientation) {
  seen s = {0};
  heap h = {0};
  imp_image image = {0};
  if (!decode_bytes(data, size, &s, &h, &image)) {
    test_fail(__FILE__, line, "didn't decode: %s", s.message);
    return;
  }
  int width = orientation >= 5 ? 16 : 32, height = orientation >= 5 ? 32 : 16;
  imp_image_info info = {0};
  bool told =
      imp_image_info_read((spfx_bytes){data, size}, "turned.jpg", (spfx_diag_sink){remember, &s}, &info);
  if (!told || info.width != width || info.height != height || image.width != width ||
      image.height != height) {
    test_fail(__FILE__, line, "orientation %d gave %d by %d, described as %d by %d", orientation, image.width,
              image.height, info.width, info.height);
  } else {
    int wrong = 0;
    for (int y = 0; y < height; y++)
      for (int x = 0; x < width; x++) {
        int quarter = (y >= height / 2) * 2 + (x >= width / 2);
        const uint8_t *want = quarter_colours[shown_quarters[orientation - 1][quarter]];
        const uint8_t *got = image.pixels + (y * width + x) * 4;
        bool near = got[3] == 255;
        for (int c = 0; c < 3; c++) near = near && SDL_abs(got[c] - want[c]) <= 2;
        if (!near && !wrong++)
          test_fail(__FILE__, line, "orientation %d at %d,%d is %d %d %d, expected %d %d %d", orientation, x,
                    y, got[0], got[1], got[2], want[0], want[1], want[2]);
      }
  }
  CHECK_INT(h.live, width * height * 4);
  imp_image_free((spfx_allocator){counting, &h}, &image);
  CHECK_INT(h.live, 0);
}

TEST(jpeg_orientation) {
  for (int orientation = 1; orientation <= 8; orientation++) {
    char name[32];
    SDL_snprintf(name, sizeof(name), "orient%d.jpg", orientation);
    file f = load(name);
    if (f.data) check_turned(__LINE__, f.data, f.size, orientation);
    SDL_free(f.data);
  }
}

// The base file with its Exif block replaced by one holding these TIFF bytes.
static file with_exif(const file *base, const uint8_t *tiff, size_t size) {
  size_t at = marker_at(base, 0xe1);
  size_t old = 2 + ((size_t)base->data[at + 2] << 8 | base->data[at + 3]);
  uint8_t head[10] = {0xff, 0xe1, (uint8_t)((size + 8) >> 8), (uint8_t)(size + 8), 'E', 'x', 'i', 'f', 0, 0};
  file f = {NULL, base->size - old + sizeof(head) + size};
  f.data = SDL_malloc(f.size);
  memcpy(f.data, base->data, at);
  memcpy(f.data + at, head, sizeof(head));
  if (size) memcpy(f.data + at + sizeof(head), tiff, size);
  memcpy(f.data + at + sizeof(head) + size, base->data + at + old, base->size - at - old);
  return f;
}

// A little-endian TIFF block that says orientation 6.
static const uint8_t turned_tiff[26] = {'I', 'I', 42, 0, 8, 0, 0, 0, 1, 0, 0x12, 0x01, 3,
                                        0,   1,   0,  0, 0, 6, 0, 0, 0, 0, 0,    0,    0};

static void check_exif(int line, const file *base, const uint8_t *tiff, size_t size, int orientation) {
  file f = with_exif(base, tiff, size);
  check_turned(line, f.data, f.size, orientation);
  SDL_free(f.data);
}

// The same, with one byte of the block changed.
static void check_changed(int line, const file *base, int at, uint8_t value, int orientation) {
  uint8_t tiff[sizeof(turned_tiff)];
  memcpy(tiff, turned_tiff, sizeof(tiff));
  tiff[at] = value;
  check_exif(line, base, tiff, sizeof(tiff), orientation);
}

TEST(damaged_exif_is_ignored) {
  file base = load("orient6.jpg");
  if (!base.data) return;

  // Cut at every length: the tag counts only once its whole entry is there.
  for (size_t size = 0; size <= sizeof(turned_tiff); size++)
    check_exif(__LINE__, &base, turned_tiff, size, size >= 22 ? 6 : 1);

  check_changed(__LINE__, &base, 4, 0, 1);   // The directory is at the start of the block,
  check_changed(__LINE__, &base, 4, 4, 1);   // or where its own offset is written,
  check_changed(__LINE__, &base, 7, 255, 1); // or far outside.
  check_changed(__LINE__, &base, 22, 8, 6);  // The next directory is this one again: it is never followed.
  check_changed(__LINE__, &base, 0, 'M', 1); // The byte order marks disagree.
  check_changed(__LINE__, &base, 2, 43, 1);  // Not TIFF.
  check_changed(__LINE__, &base, 12, 4, 1);  // Not a 16-bit number.
  check_changed(__LINE__, &base, 14, 2, 1);  // Two of them.
  check_changed(__LINE__, &base, 18, 0, 1);  // No such orientation.
  check_changed(__LINE__, &base, 18, 9, 1);

  // Many entries promised, none of them the orientation.
  uint8_t tiff[sizeof(turned_tiff)];
  memcpy(tiff, turned_tiff, sizeof(tiff));
  tiff[8] = tiff[9] = 255;
  tiff[10] = 0x13;
  check_exif(__LINE__, &base, tiff, sizeof(tiff), 1);

  // The header says one byte order and the numbers are written in the other, both ways round.
  memcpy(tiff, turned_tiff, sizeof(tiff));
  tiff[0] = tiff[1] = 'M';
  check_exif(__LINE__, &base, tiff, sizeof(tiff), 1);
  static const uint8_t swapped[26] = {'I', 'I', 0, 42, 0, 0, 0, 8, 0, 1, 0x01, 0x12, 0,
                                      3,   0,   0, 0,  1, 0, 6, 0, 0, 0, 0,    0,    0};
  check_exif(__LINE__, &base, swapped, sizeof(swapped), 1);
  SDL_free(base.data);
}
