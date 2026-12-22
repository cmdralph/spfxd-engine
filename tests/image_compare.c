// Reads and writes pictures with SDL, not the importer, so tests don't depend on the code they test.
#include "image_compare.h"

#include "test.h"

#include <SDL3/SDL.h>

typedef struct picture {
  int width, height;
  uint8_t *pixels; // Tightly packed RGBA8, from SDL_malloc.
} picture;

static bool load_picture(const char *path, picture *out) {
  SDL_Surface *file = SDL_LoadPNG(path);
  SDL_Surface *rgba = file ? SDL_ConvertSurface(file, SDL_PIXELFORMAT_RGBA32) : NULL;
  SDL_DestroySurface(file);
  if (!rgba) return false;
  size_t row = (size_t)rgba->w * 4;
  *out = (picture){rgba->w, rgba->h, SDL_malloc(row * (size_t)rgba->h)};
  for (int y = 0; out->pixels && y < rgba->h; y++)
    SDL_memcpy(out->pixels + row * (size_t)y, (const uint8_t *)rgba->pixels + (size_t)rgba->pitch * (size_t)y,
               row);
  SDL_DestroySurface(rgba);
  return out->pixels != NULL;
}

static bool save_picture(const char *path, const uint8_t *pixels, int width, int height) {
  SDL_Surface *surface =
      SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_RGBA32, (void *)(uintptr_t)pixels, width * 4);
  bool saved = surface && SDL_SavePNG(surface, path);
  SDL_DestroySurface(surface);
  return saved;
}

bool test_compare_image(const char *name, const uint8_t *rgba, int width, int height, int tolerance,
                        int max_different, char *message, size_t message_size) {
  if (!rgba || width <= 0 || height <= 0) {
    SDL_snprintf(message, message_size, "%s: there is no picture to compare (%d by %d).", name, width,
                 height);
    return false;
  }
  char reference[1024];
  SDL_snprintf(reference, sizeof(reference), "tests/references/%s.png", name);
  picture expected = {0};
  bool exists = SDL_GetPathInfo(reference, NULL);
  bool loaded = exists && load_picture(reference, &expected);

  int across = SDL_max(width, expected.width), down = SDL_max(height, expected.height);
  size_t canvas = (size_t)across * (size_t)down * 4;
  uint8_t *difference = SDL_malloc(canvas);
  long different = 0;
  int largest = 0;
  for (int y = 0; difference && y < down; y++) {
    for (int x = 0; x < across; x++) {
      // A pixel that only one of the two pictures has is as different as can be.
      int by_channel[4] = {255, 255, 255, 255};
      if (x < width && y < height && x < expected.width && y < expected.height) {
        const uint8_t *a = rgba + ((size_t)y * (size_t)width + (size_t)x) * 4;
        const uint8_t *e = expected.pixels + ((size_t)y * (size_t)expected.width + (size_t)x) * 4;
        for (int c = 0; c < 4; c++) by_channel[c] = SDL_abs(a[c] - e[c]);
      }
      int worst = 0;
      uint8_t *out = difference + ((size_t)y * (size_t)across + (size_t)x) * 4;
      for (int c = 0; c < 4; c++) worst = SDL_max(worst, by_channel[c]);
      // Amplified so that a difference of one can be seen, with alpha differences showing as grey.
      for (int c = 0; c < 3; c++) out[c] = (uint8_t)SDL_min(255, SDL_max(by_channel[c], by_channel[3]) * 8);
      out[3] = 255;
      if (worst > tolerance) different++;
      largest = SDL_max(largest, worst);
    }
  }

  bool same_size = loaded && expected.width == width && expected.height == height;
  if (difference && same_size && different <= max_different) {
    SDL_free(difference);
    SDL_free(expected.pixels);
    return true;
  }

  char why[1200];
  if (!exists)
    SDL_snprintf(why, sizeof(why), "there is no reference %s", reference);
  else if (!loaded)
    SDL_snprintf(why, sizeof(why), "the reference %s can't be read: %s", reference, SDL_GetError());
  else if (!same_size)
    SDL_snprintf(why, sizeof(why), "the picture is %d by %d but the reference is %d by %d", width, height,
                 expected.width, expected.height);
  else
    SDL_snprintf(why, sizeof(why), "too many pixels differ (%d may)", max_different);
  int used =
      SDL_snprintf(message, message_size, "%s: %s. Pixels off by more than %d: %ld. Largest difference: %d.",
                   name, why, tolerance, different, largest);

  const char *folder = SDL_getenv("SPFX_TEST_OUTPUT");
  size_t at = SDL_min((size_t)SDL_max(used, 0), message_size);
  if (!folder || !folder[0]) {
    SDL_snprintf(message + at, message_size - at,
                 " SPFX_TEST_OUTPUT isn't set, so no pictures were written.");
  } else {
    SDL_CreateDirectory(folder);
    char actual_path[1024], expected_path[1024], difference_path[1024];
    SDL_snprintf(actual_path, sizeof(actual_path), "%s/%s.actual.png", folder, name);
    SDL_snprintf(expected_path, sizeof(expected_path), "%s/%s.expected.png", folder, name);
    SDL_snprintf(difference_path, sizeof(difference_path), "%s/%s.difference.png", folder, name);
    // Without a readable reference the expected picture is blank, so no file from an earlier run stays.
    uint8_t *blank = loaded ? NULL : SDL_calloc((size_t)width * (size_t)height, 4);
    bool saved = save_picture(actual_path, rgba, width, height);
    saved &= loaded ? save_picture(expected_path, expected.pixels, expected.width, expected.height)
                    : blank && save_picture(expected_path, blank, width, height);
    saved &= difference && save_picture(difference_path, difference, across, down);
    SDL_free(blank);
    if (saved)
      SDL_snprintf(message + at, message_size - at, "\n  actual:     %s\n  expected:   %s\n  difference: %s",
                   actual_path, expected_path, difference_path);
    else
      SDL_snprintf(message + at, message_size - at, " The pictures couldn't be written to %s: %s", folder,
                   SDL_GetError());
  }
  SDL_free(difference);
  SDL_free(expected.pixels);
  return false;
}

void test_check_image(const char *file, int line, const char *name, const uint8_t *rgba, int width,
                      int height, int tolerance, int max_different) {
  char message[4096];
  if (!test_compare_image(name, rgba, width, height, tolerance, max_different, message, sizeof(message)))
    test_fail(file, line, "%s", message);
}
