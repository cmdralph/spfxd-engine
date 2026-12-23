// Compares what a test drew with an approved picture.
#ifndef SPFX_IMAGE_COMPARE_H
#define SPFX_IMAGE_COMPARE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Compares RGBA8 pictures. The reference is tests/references/<name>.png. A pixel differs if any channel is
// off by more than tolerance; the check fails if more than max_different pixels differ or the sizes do not
// match. On failure, or when the reference is missing, writes <name>.actual.png, <name>.expected.png and
// <name>.difference.png (differences amplified) into the folder named by SPFX_TEST_OUTPUT and reports the
// paths, the count and the largest difference through test_fail. Never writes into tests/references.
void test_check_image(const char *file, int line, const char *name, const uint8_t *rgba, int width,
                      int height, int tolerance, int max_different);

// The same comparison without failing the test: false means no match, and message then says why.
bool test_compare_image(const char *name, const uint8_t *rgba, int width, int height, int tolerance,
                        int max_different, char *message, size_t message_size);

#define CHECK_IMAGE(name, rgba, w, h, tolerance, max_different)                                              \
  test_check_image(__FILE__, __LINE__, name, rgba, w, h, tolerance, max_different)

#endif
