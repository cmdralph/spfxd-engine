// Feeds arbitrary bytes to the picture importer. Beyond not crashing, a failure must be explained, and a
// picture that decodes must agree with what the header promised.
#include "import/image.h"

#include <stddef.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

static void count_report(void *user, const spfx_diag *diag) {
  if (diag->code && diag->message && diag->message[0]) ++*(int *)user;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  spfx_bytes file = {data, size};
  int reports = 0;
  spfx_diag_sink sink = {count_report, &reports};

  imp_image_info info;
  bool described = imp_image_info_read(file, "fuzz", sink, &info);
  if (described != (reports == 0)) __builtin_trap();

  reports = 0;
  imp_image image;
  if (imp_image_decode(file, "fuzz", (spfx_allocator){0}, sink, &image)) {
    if (!described || image.width != info.width || image.height != info.height || reports) __builtin_trap();
    // Reading every byte lets the sanitizer see a picture smaller than it claims.
    volatile uint8_t seen = 0;
    for (size_t i = 0; i < (size_t)image.width * (size_t)image.height * 4; i++) seen ^= image.pixels[i];
    imp_image_free((spfx_allocator){0}, &image);
  } else if (!reports || image.pixels) {
    __builtin_trap();
  }
  return 0;
}
