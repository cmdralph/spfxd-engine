#include "image_compare.h"
#include "test.h"

#include <SDL3/SDL.h>
#ifdef _WIN32
#include <direct.h>
#define change_folder _chdir
#else
#include <unistd.h>
#define change_folder chdir
#endif

// ---- The comparison helper
// ---------------------------------------------------------------------------------

#define CMP_W 4
#define CMP_H 3

static bool pixel_is(const char *folder, const char *file_name, int x, int y, int r, int g, int b, int a) {
  char path[1024];
  SDL_snprintf(path, sizeof(path), "%s/%s", folder, file_name);
  SDL_Surface *surface = SDL_LoadPNG(path);
  uint8_t got[4] = {0};
  bool read = surface && SDL_ReadSurfacePixel(surface, x, y, &got[0], &got[1], &got[2], &got[3]);
  SDL_DestroySurface(surface);
  return read && got[0] == r && got[1] == g && got[2] == b && got[3] == a;
}

// The helper looks for references under the working folder, so these tests move to a folder of their own.
TEST(image_comparison) {
  const char *output = SDL_getenv("SPFX_TEST_OUTPUT");
  CHECK(output != NULL);
  if (!output) return;
  char sandbox[1024], references[1100];
  SDL_snprintf(sandbox, sizeof(sandbox), "%s/image-compare-sandbox", output);
  SDL_snprintf(references, sizeof(references), "%s/tests/references", sandbox);
  CHECK(SDL_CreateDirectory(references));
  char *home = SDL_GetCurrentDirectory();
  CHECK(home && change_folder(sandbox) == 0);

  uint8_t pixels[CMP_W * CMP_H * 4];
  for (int i = 0; i < CMP_W * CMP_H * 4; i++) pixels[i] = (uint8_t)(40 + i * 3);
  SDL_Surface *surface = SDL_CreateSurfaceFrom(CMP_W, CMP_H, SDL_PIXELFORMAT_RGBA32, pixels, CMP_W * 4);
  CHECK(surface && SDL_SavePNG(surface, "tests/references/compare_sample.png"));
  SDL_DestroySurface(surface);
  size_t reference_size = 0;
  uint8_t *reference = SDL_LoadFile("tests/references/compare_sample.png", &reference_size);

  char message[4096] = "";
  CHECK_IMAGE("compare_sample", pixels, CMP_W, CMP_H, 0, 0);
  CHECK(test_compare_image("compare_sample", pixels, CMP_W, CMP_H, 0, 0, message, sizeof(message)));

  // Off by exactly the tolerance, and exactly as many pixels as allowed.
  pixels[0] += 5;
  pixels[4 * 5 + 3] -= 9;
  CHECK(test_compare_image("compare_sample", pixels, CMP_W, CMP_H, 9, 0, message, sizeof(message)));
  CHECK(test_compare_image("compare_sample", pixels, CMP_W, CMP_H, 4, 2, message, sizeof(message)));
  CHECK(test_compare_image("compare_sample", pixels, CMP_W, CMP_H, 5, 1, message, sizeof(message)));

  CHECK(!test_compare_image("compare_sample", pixels, CMP_W, CMP_H, 4, 1, message, sizeof(message)));
  CHECK(strstr(message, "Pixels off by more than 4: 2. Largest difference: 9."));
  CHECK(strstr(message, "compare_sample.actual.png"));
  CHECK(strstr(message, "compare_sample.expected.png"));
  CHECK(strstr(message, "compare_sample.difference.png"));
  CHECK(pixel_is(output, "compare_sample.actual.png", 0, 0, 45, 43, 46, 49));
  CHECK(pixel_is(output, "compare_sample.expected.png", 0, 0, 40, 43, 46, 49));
  CHECK(pixel_is(output, "compare_sample.difference.png", 0, 0, 40, 0, 0, 255));
  CHECK(pixel_is(output, "compare_sample.difference.png", 1, 1, 72, 72, 72, 255)); // Alpha shows as grey.
  CHECK(pixel_is(output, "compare_sample.difference.png", 2, 2, 0, 0, 0, 255));

  // A different size fails whatever is allowed.
  CHECK(!test_compare_image("compare_sample", pixels, CMP_W, CMP_H - 1, 255, 1000, message, sizeof(message)));
  CHECK(strstr(message, "the picture is 4 by 2 but the reference is 4 by 3"));
  CHECK(pixel_is(output, "compare_sample.difference.png", 0, 2, 255, 255, 255, 255));

  CHECK(!test_compare_image("compare_missing", pixels, CMP_W, CMP_H, 255, 1000, message, sizeof(message)));
  CHECK(strstr(message, "there is no reference tests/references/compare_missing.png"));
  CHECK(pixel_is(output, "compare_missing.actual.png", 0, 0, 45, 43, 46, 49));
  CHECK(pixel_is(output, "compare_missing.expected.png", 0, 0, 0, 0, 0, 0));
  CHECK(pixel_is(output, "compare_missing.difference.png", 0, 0, 255, 255, 255, 255));
  CHECK(!SDL_GetPathInfo("tests/references/compare_missing.png", NULL));

  CHECK(SDL_SaveFile("tests/references/compare_broken.png", "not a picture", 13));
  CHECK(!test_compare_image("compare_broken", pixels, CMP_W, CMP_H, 255, 1000, message, sizeof(message)));
  CHECK(strstr(message, "can't be read"));
  CHECK(!test_compare_image("compare_sample", NULL, CMP_W, CMP_H, 0, 0, message, sizeof(message)));

  // Failing never touches the reference.
  size_t after_size = 0;
  uint8_t *after = SDL_LoadFile("tests/references/compare_sample.png", &after_size);
  CHECK(reference && after && after_size == reference_size && memcmp(after, reference, after_size) == 0);
  SDL_free(after);
  SDL_free(reference);
  CHECK(home && change_folder(home) == 0);
  SDL_free(home);
}
