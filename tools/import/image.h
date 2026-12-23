// Pictures from project files, which are treated as hostile: PNG and JPEG, always given as 8-bit RGBA.
#ifndef IMP_IMAGE_H
#define IMP_IMAGE_H

#include <spfx/base.h>

// RGBA8 with straight alpha, sRGB, top row first and no gaps between rows. A photo is already turned the way
// its Exif orientation says, and width and height are those of the turned picture.
typedef struct imp_image {
  int width, height;
  uint8_t *pixels;
} imp_image;

typedef struct imp_image_info {
  int width, height;
  bool has_alpha;
} imp_image_info;

#define IMP_IMAGE_MAX_SIDE 16384
// The most memory one decode may hold at once, working space and result together: 1.25 GiB.
#define IMP_IMAGE_MAX_MEMORY (1280ull * 1024 * 1024)

// Reads only the header, so it says nothing about the rest of the file. On failure it files a diagnostic,
// leaves out zeroed and returns false. path names the file in diagnostics and may be NULL.
bool imp_image_info_read(spfx_bytes file, const char *path, spfx_diag_sink diag, imp_image_info *out);

// Decodes the whole picture (the first one, for an animated PNG). A file that is cut short, damaged, too
// large (a side or the memory needed) or of another format files a diagnostic, leaves out zeroed and returns
// false. A zeroed allocator means the C heap. Free the result with imp_image_free and the same allocator.
bool imp_image_decode(spfx_bytes file, const char *path, spfx_allocator a, spfx_diag_sink diag,
                      imp_image *out);

// Frees the pixels and zeroes the struct. A zeroed image is fine and nothing happens.
void imp_image_free(spfx_allocator a, imp_image *image);

#endif
