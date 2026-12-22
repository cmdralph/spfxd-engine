// Wuffs does the decoding. The walk over each file's parts here comes first, because Wuffs stops as soon as
// it has every pixel and so accepts some files that are cut short.
#include "import/image.h"

#include "base/base.h"

#include <SDL3/SDL_stdinc.h>
#include <stdio.h>
#include <wuffs.h>

typedef enum imp_kind { IMP_PNG, IMP_JPEG } imp_kind;

// The file being read and where to complain about it.
typedef struct imp_source {
  const uint8_t *data;
  size_t size;
  const char *path, *name;
  spfx_diag_sink diag;
} imp_source;

typedef struct imp_header {
  imp_kind kind;
  uint32_t width, height;
  uint32_t bits_per_pixel; // As stored in a PNG.
  bool has_alpha;
} imp_header;

// ---- Diagnostics
// -------------------------------------------------------------------------------------------

// Reports "<file name> <problem>." and returns false.
static bool refuse(const imp_source *s, const char *code, const char *hint, const char *format, ...)
    SPFX_PRINTF(4, 5);
static bool refuse(const imp_source *s, const char *code, const char *hint, const char *format, ...) {
  char problem[256];
  va_list args;
  va_start(args, format);
  vsnprintf(problem, sizeof(problem), format, args);
  va_end(args);
  spfx_diag diag = {.severity = SPFX_ERROR, .code = code, .hint = hint, .path = s->path};
  bas_report(s->diag, diag, "%s %s.", s->name, problem);
  return false;
}

static bool ends_early(const imp_source *s) {
  return refuse(s, "import.image-truncated", "Export it again.", "ends too early");
}

static bool damaged(const imp_source *s) {
  return refuse(s, "import.image-damaged", "Export it again.", "is damaged");
}

static bool too_little_data(const imp_source *s) {
  return refuse(s, "import.image-damaged", "Export it again.",
                "is damaged: it holds too little picture data for its size");
}

static bool unsupported_variant(const imp_source *s, const char *problem) {
  return refuse(s, "import.image-unsupported-variant", "Save it as an ordinary 8-bit RGB PNG or JPEG.", "%s",
                problem);
}

static imp_source source_of(spfx_bytes file, const char *path, spfx_diag_sink diag) {
  const char *name = path && path[0] ? path : "The picture";
  for (const char *c = name; *c; c++)
    if ((*c == '/' || *c == '\\') && c[1]) name = c + 1;
  return (imp_source){file.ptr, file.len, path, name, diag};
}

static bool size_allowed(const imp_source *s, uint32_t width, uint32_t height) {
  if (!width || !height)
    return refuse(s, "import.image-empty", "Export it again.",
                  "is %u by %u pixels, so there is nothing in it", width, height);
  if (width > IMP_IMAGE_MAX_SIDE || height > IMP_IMAGE_MAX_SIDE)
    return refuse(s, "import.image-too-large", "Make it smaller and export it again.",
                  "is %u by %u pixels, more than the %d allowed on a side", width, height,
                  IMP_IMAGE_MAX_SIDE);
  return true;
}

// ---- Recognising the format
// --------------------------------------------------------------------------------

static uint32_t be16(const uint8_t *p) {
  return (uint32_t)p[0] << 8 | p[1];
}

static uint32_t be32(const uint8_t *p) {
  return be16(p) << 16 | be16(p + 2);
}

static bool has_at(const imp_source *s, size_t at, const char *magic, size_t length) {
  return s->size >= at + length && memcmp(s->data + at, magic, length) == 0;
}

// TGA has no signature, so this checks that the fields of its header make sense together.
static bool looks_like_tga(const imp_source *s) {
  const uint8_t *p = s->data;
  if (s->size < 18 || p[1] > 1) return false;
  bool mapped = p[2] == 1 || p[2] == 9;
  bool direct = p[2] == 2 || p[2] == 3 || p[2] == 10 || p[2] == 11;
  if (p[1] ? !mapped : !direct) return false;
  if (!p[1] && (p[3] | p[4] | p[5] | p[6] | p[7])) return false;
  uint8_t depth = p[16];
  return (p[12] | p[13]) && (p[14] | p[15]) &&
         (depth == 8 || depth == 15 || depth == 16 || depth == 24 || depth == 32);
}

static const char *other_format(const imp_source *s) {
  if (has_at(s, 0, "GIF87a", 6) || has_at(s, 0, "GIF89a", 6)) return "a GIF";
  if (has_at(s, 0, "RIFF", 4) && has_at(s, 8, "WEBP", 4)) return "a WebP";
  if (has_at(s, 0, "BM", 2) && has_at(s, 6, "\0\0\0\0", 4)) return "a BMP";
  if (has_at(s, 0, "8BPS", 4)) return "a Photoshop (PSD)";
  if (has_at(s, 0, "II*\0", 4) || has_at(s, 0, "MM\0*", 4)) return "a TIFF";
  if (has_at(s, 4, "ftypheic", 8) || has_at(s, 4, "ftypheix", 8) || has_at(s, 4, "ftypmif1", 8))
    return "a HEIC";
  if (has_at(s, 4, "ftypavif", 8)) return "an AVIF";
  if (looks_like_tga(s)) return "a TGA";
  return NULL;
}

static bool identify(const imp_source *s, imp_kind *kind) {
  static const uint8_t png[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
  static const uint8_t jpeg[3] = {0xff, 0xd8, 0xff};
  if (!s->size) return refuse(s, "import.image-empty", "Export it again.", "is empty");
  // A file that stops inside a signature is a cut-short picture, not some other format.
  if (memcmp(s->data, png, BAS_MIN(s->size, sizeof(png))) == 0) {
    *kind = IMP_PNG;
    return s->size >= sizeof(png) || ends_early(s);
  }
  if (memcmp(s->data, jpeg, BAS_MIN(s->size, sizeof(jpeg))) == 0) {
    *kind = IMP_JPEG;
    return s->size >= sizeof(jpeg) || ends_early(s);
  }
  const char *other = other_format(s);
  if (other)
    return refuse(s, "import.image-unsupported-format", "Save it as a PNG or JPEG.",
                  "is %s file, which can't be imported", other);
  return refuse(s, "import.image-unsupported-format", "Save it as a PNG or JPEG.",
                "isn't a PNG or JPEG file");
}

// ---- PNG
// ---------------------------------------------------------------------------------------------------

// Steps over one chunk: length, type, data and checksum. False means the file ends inside it.
static bool png_chunk(const imp_source *s, size_t *at, const uint8_t **chunk, uint32_t *length) {
  size_t left = s->size - *at;
  if (left < 12) return false;
  *chunk = s->data + *at;
  *length = be32(*chunk);
  if (*length > left - 12) return false;
  *at += 12 + (size_t)*length;
  return true;
}

static bool png_checksum_ok(const uint8_t *chunk, uint32_t length) {
  return SDL_crc32(0, chunk + 4, 4 + (size_t)length) == be32(chunk + 8 + length);
}

static bool png_header(const imp_source *s, imp_header *h) {
  const uint8_t *p = s->data;
  if (s->size < 33) return ends_early(s);
  if (be32(p + 8) != 13 || memcmp(p + 12, "IHDR", 4) != 0 || !png_checksum_ok(p + 8, 13)) return damaged(s);
  h->width = be32(p + 16);
  h->height = be32(p + 20);
  if (!size_allowed(s, h->width, h->height)) return false;

  uint32_t depth = p[24], colour = p[25];
  bool low = depth == 1 || depth == 2 || depth == 4, high = depth == 8 || depth == 16;
  uint32_t channels = 0;
  if (colour == 0 && (low || high)) channels = 1;
  if (colour == 2 && high) channels = 3;
  if (colour == 3 && (low || depth == 8)) channels = 1;
  if (colour == 4 && high) channels = 2;
  if (colour == 6 && high) channels = 4;
  if (!channels || p[26] || p[27] || p[28] > 1) return damaged(s);
  h->bits_per_pixel = channels * depth;

  // Grey, RGB and palette pictures are transparent only with a tRNS chunk, which comes before the pixels.
  h->has_alpha = colour == 4 || colour == 6;
  size_t at = 33;
  while (!h->has_alpha) {
    const uint8_t *chunk;
    uint32_t length;
    if (s->size - at >= 8 && memcmp(s->data + at + 4, "IDAT", 4) == 0) break;
    if (!png_chunk(s, &at, &chunk, &length)) return ends_early(s);
    if (memcmp(chunk + 4, "IEND", 4) == 0) return damaged(s);
    h->has_alpha = memcmp(chunk + 4, "tRNS", 4) == 0;
  }
  return true;
}

// Every chunk must be there up to the end marker, and those that change pixels must match their checksums.
static bool png_complete(const imp_source *s, const imp_header *h) {
  size_t at = 8;
  uint64_t compressed = 0;
  for (;;) {
    const uint8_t *chunk;
    uint32_t length;
    if (!png_chunk(s, &at, &chunk, &length)) return ends_early(s);
    const uint8_t *type = chunk + 4;
    bool critical = !(type[0] & 0x20);
    if ((critical || memcmp(type, "tRNS", 4) == 0) && !png_checksum_ok(chunk, length)) return damaged(s);
    if (memcmp(type, "IDAT", 4) == 0) compressed += length;
    if (memcmp(type, "IEND", 4) == 0) break;
  }
  // Deflate never packs better than 1032 to 1, so a tiny file can't make us set aside a huge picture.
  uint64_t stored = ((uint64_t)h->width * h->bits_per_pixel + 7) / 8 * h->height;
  return compressed * 1032 >= stored || too_little_data(s);
}

// ---- JPEG
// --------------------------------------------------------------------------------------------------

typedef struct imp_segment {
  uint8_t marker;
  const uint8_t *data; // NULL for a marker that stands alone.
  size_t size;
} imp_segment;

static bool jpeg_segment(const imp_source *s, size_t *at, imp_segment *out) {
  const uint8_t *p = s->data;
  size_t i = *at;
  if (i >= s->size) return ends_early(s);
  if (p[i] != 0xff) return damaged(s);
  while (i < s->size && p[i] == 0xff) i++;
  if (i >= s->size) return ends_early(s);
  *out = (imp_segment){.marker = p[i++]};
  if (out->marker == 0xd9 || out->marker == 0x01 || (out->marker >= 0xd0 && out->marker <= 0xd7)) {
    *at = i;
    return true;
  }
  if (out->marker == 0x00 || out->marker == 0xd8) return damaged(s);
  if (s->size - i < 2) return ends_early(s);
  size_t length = be16(p + i);
  if (length < 2) return damaged(s);
  if (length > s->size - i) return ends_early(s);
  out->data = p + i + 2;
  out->size = length - 2;
  *at = i + length;
  return true;
}

// The compressed data after a scan header runs to the next marker other than a restart.
static bool jpeg_skip_scan(const imp_source *s, size_t *at) {
  for (size_t i = *at; i + 1 < s->size; i++) {
    uint8_t next = s->data[i + 1];
    if (s->data[i] == 0xff && next != 0x00 && next != 0xff && !(next >= 0xd0 && next <= 0xd7)) {
      *at = i;
      return true;
    }
  }
  return ends_early(s);
}

static bool jpeg_header(const imp_source *s, imp_header *h) {
  size_t at = 2;
  imp_segment seg;
  for (;;) {
    if (!jpeg_segment(s, &at, &seg)) return false;
    if (seg.marker == 0xda || seg.marker == 0xd9) return damaged(s); // The picture's size never came.
    uint8_t m = seg.marker;
    if (m >= 0xc0 && m <= 0xcf && m != 0xc4 && m != 0xc8 && m != 0xcc) break;
  }
  if (seg.marker > 0xc2) return unsupported_variant(s, "uses a rare kind of JPEG compression");
  if (seg.size < 6) return damaged(s);
  if (seg.data[0] != 8) return unsupported_variant(s, "stores more than 8 bits per channel");
  h->height = be16(seg.data + 1);
  h->width = be16(seg.data + 3);
  if (!size_allowed(s, h->width, h->height)) return false;
  uint32_t components = seg.data[5];
  if (components == 4) return unsupported_variant(s, "uses CMYK colour");
  if ((components != 1 && components != 3) || seg.size < 6 + 3 * (size_t)components) return damaged(s);
  return true;
}

static bool jpeg_complete(const imp_source *s, const imp_header *h) {
  size_t at = 2;
  bool scanned = false;
  for (;;) {
    imp_segment seg;
    if (!jpeg_segment(s, &at, &seg)) return false;
    if (seg.marker == 0xd9) break;
    if (seg.marker == 0xda) {
      scanned = true;
      if (!jpeg_skip_scan(s, &at)) return false;
    }
  }
  if (!scanned) return damaged(s);
  // Each 8 by 8 block takes at least one bit, which bounds what a tiny file can make us set aside.
  uint64_t blocks = (uint64_t)((h->width + 7) / 8) * ((h->height + 7) / 8);
  return s->size >= blocks / 8 || too_little_data(s);
}

// ---- Decoding
// ----------------------------------------------------------------------------------------------

static bool read_header(const imp_source *s, imp_header *h) {
  *h = (imp_header){0};
  if (!identify(s, &h->kind)) return false;
  return h->kind == IMP_PNG ? png_header(s, h) : jpeg_header(s, h);
}

static wuffs_base__status start_decoder(imp_kind kind, void *memory, size_t size,
                                        wuffs_base__image_decoder **out) {
  if (kind == IMP_PNG) {
    wuffs_png__decoder *png = memory;
    wuffs_base__status status =
        wuffs_png__decoder__initialize(png, size, WUFFS_VERSION, WUFFS_INITIALIZE__ALREADY_ZEROED);
    *out = wuffs_png__decoder__upcast_as__wuffs_base__image_decoder(png);
    // Only the still picture is wanted from an animated PNG.
    if (wuffs_base__status__is_ok(&status))
      wuffs_base__image_decoder__set_quirk(*out, WUFFS_BASE__QUIRK_IGNORE_ANIMATION, 1);
    return status;
  }
  wuffs_jpeg__decoder *jpeg = memory;
  wuffs_base__status status =
      wuffs_jpeg__decoder__initialize(jpeg, size, WUFFS_VERSION, WUFFS_INITIALIZE__ALREADY_ZEROED);
  *out = wuffs_jpeg__decoder__upcast_as__wuffs_base__image_decoder(jpeg);
  return status;
}

// Fills width * height * 4 bytes. The header and the file's parts have been checked already.
static wuffs_base__status decode_bgra(const imp_source *s, const imp_header *h, spfx_allocator a,
                                      wuffs_base__image_decoder *decoder, uint8_t *pixels) {
  // Wuffs only reads from its source, though its buffer type isn't const.
  wuffs_base__io_buffer src = wuffs_base__ptr_u8__reader((uint8_t *)(uintptr_t)s->data, s->size, true);
  wuffs_base__image_config config = {0};
  wuffs_base__status status = wuffs_base__image_decoder__decode_image_config(decoder, &config, &src);
  if (!wuffs_base__status__is_ok(&status)) return status;
  if (wuffs_base__pixel_config__width(&config.pixcfg) != h->width ||
      wuffs_base__pixel_config__height(&config.pixcfg) != h->height)
    return wuffs_base__make_status("#the header changed between reads");

  // BGRA, because it is the one layout every PNG and JPEG source format converts to.
  wuffs_base__pixel_config__set(&config.pixcfg, WUFFS_BASE__PIXEL_FORMAT__BGRA_NONPREMUL,
                                WUFFS_BASE__PIXEL_SUBSAMPLING__NONE, h->width, h->height);
  wuffs_base__pixel_buffer buffer = {0};
  size_t pixel_bytes = (size_t)h->width * h->height * 4;
  status = wuffs_base__pixel_buffer__set_from_slice(&buffer, &config.pixcfg,
                                                    wuffs_base__make_slice_u8(pixels, pixel_bytes));
  if (!wuffs_base__status__is_ok(&status)) return status;

  size_t work_bytes = (size_t)wuffs_base__image_decoder__workbuf_len(decoder).max_incl;
  uint8_t *work = bas_alloc_zero(a, work_bytes);
  status = wuffs_base__image_decoder__decode_frame(decoder, &buffer, &src, WUFFS_BASE__PIXEL_BLEND__SRC,
                                                   wuffs_base__make_slice_u8(work, work_bytes), NULL);
  bas_free(a, work, work_bytes);
  return status;
}

bool imp_image_info_read(spfx_bytes file, const char *path, spfx_diag_sink diag, imp_image_info *out) {
  *out = (imp_image_info){0};
  imp_source s = source_of(file, path, diag);
  imp_header h;
  if (!read_header(&s, &h)) return false;
  *out = (imp_image_info){(int)h.width, (int)h.height, h.has_alpha};
  return true;
}

bool imp_image_decode(spfx_bytes file, const char *path, spfx_allocator a, spfx_diag_sink diag,
                      imp_image *out) {
  *out = (imp_image){0};
  imp_source s = source_of(file, path, diag);
  imp_header h;
  if (!read_header(&s, &h)) return false;
  if (!(h.kind == IMP_PNG ? png_complete(&s, &h) : jpeg_complete(&s, &h))) return false;

  a = bas_allocator_or_default(a);
  size_t decoder_bytes = h.kind == IMP_PNG ? sizeof__wuffs_png__decoder() : sizeof__wuffs_jpeg__decoder();
  void *memory = bas_alloc_zero(a, decoder_bytes);
  size_t pixel_bytes = (size_t)h.width * h.height * 4;
  uint8_t *pixels = bas_alloc_zero(a, pixel_bytes);

  wuffs_base__image_decoder *decoder;
  wuffs_base__status status = start_decoder(h.kind, memory, decoder_bytes, &decoder);
  if (wuffs_base__status__is_ok(&status)) status = decode_bgra(&s, &h, a, decoder, pixels);
  bas_free(a, memory, decoder_bytes);

  if (!wuffs_base__status__is_ok(&status)) {
    bas_free(a, pixels, pixel_bytes);
    if (strstr(status.repr, "unsupported"))
      return unsupported_variant(&s, "uses a feature that isn't supported");
    return damaged(&s);
  }
  for (size_t i = 0; i < pixel_bytes; i += 4) {
    uint8_t blue = pixels[i];
    pixels[i] = pixels[i + 2];
    pixels[i + 2] = blue;
  }
  *out = (imp_image){(int)h.width, (int)h.height, pixels};
  return true;
}

void imp_image_free(spfx_allocator a, imp_image *image) {
  bas_free(bas_allocator_or_default(a), image->pixels, (size_t)image->width * (size_t)image->height * 4);
  *image = (imp_image){0};
}
