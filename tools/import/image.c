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
  uint32_t width, height;  // As stored, before turning.
  uint32_t bits_per_pixel; // As stored in a PNG.
  uint32_t orientation;    // Exif's 1 to 8, where 1 is upright.
  uint64_t work_bytes;     // The working space Wuffs will ask for.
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
  // Every row with its filter byte.
  h->work_bytes = (((uint64_t)h->width * h->bits_per_pixel + 7) / 8 + 1) * h->height;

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

// ---- Exif orientation
// --------------------------------------------------------------------------------------

static uint32_t tiff16(const uint8_t *p, bool big) {
  return big ? be16(p) : (uint32_t)p[1] << 8 | p[0];
}

static uint32_t tiff32(const uint8_t *p, bool big) {
  return big ? be32(p) : tiff16(p + 2, big) << 16 | tiff16(p, big);
}

// The orientation tag in the first directory of a TIFF block. Anything that doesn't add up means upright,
// because bad metadata is no reason to refuse a good picture. No offset is followed twice, so none can loop.
static uint32_t exif_orientation(const uint8_t *tiff, size_t size) {
  if (size < 8) return 1;
  bool big = tiff[0] == 'M' && tiff[1] == 'M';
  if (!big && !(tiff[0] == 'I' && tiff[1] == 'I')) return 1;
  if (tiff16(tiff + 2, big) != 42) return 1;
  uint32_t directory = tiff32(tiff + 4, big);
  if (directory < 8 || directory > size - 2) return 1;
  uint32_t entries = tiff16(tiff + directory, big);
  for (uint32_t i = 0; i < entries; i++) {
    size_t entry = (size_t)directory + 2 + 12 * (size_t)i;
    if (entry + 12 > size) return 1;
    if (tiff16(tiff + entry, big) != 0x0112) continue;
    // One 16-bit number.
    if (tiff16(tiff + entry + 2, big) != 3 || tiff32(tiff + entry + 4, big) != 1) return 1;
    uint32_t value = tiff16(tiff + entry + 8, big);
    return value >= 1 && value <= 8 ? value : 1;
  }
  return 1;
}

// Turns and mirrors the stored pixels into the picture the orientation says to show.
static void orient(uint8_t *shown, const uint8_t *stored, uint32_t width, uint32_t height,
                   uint32_t orientation) {
  bool turned = orientation >= 5;
  bool mirror_x = orientation == 2 || orientation == 3 || orientation == 7 || orientation == 8;
  bool mirror_y = orientation == 3 || orientation == 4 || orientation == 6 || orientation == 7;
  uint32_t across = turned ? height : width, down = turned ? width : height;
  for (uint32_t y = 0; y < down; y++) {
    for (uint32_t x = 0; x < across; x++) {
      uint32_t from_x = turned ? y : x, from_y = turned ? x : y;
      if (mirror_x) from_x = width - 1 - from_x;
      if (mirror_y) from_y = height - 1 - from_y;
      memcpy(shown + ((size_t)y * across + x) * 4, stored + ((size_t)from_y * width + from_x) * 4, 4);
    }
  }
}

// ---- JPEG headers
// ------------------------------------------------------------------------------------------

// Each component is stored in whole blocks of its own, and a progressive file also keeps every coefficient
// in 16 bits until the last scan.
static bool jpeg_work_bytes(const imp_source *s, imp_header *h, const imp_segment *frame) {
  uint32_t components = frame->data[5];
  uint32_t across[3] = {1, 1, 1}, down[3] = {1, 1, 1}, most_across = 1, most_down = 1;
  // A grey picture's sampling factors mean nothing.
  for (uint32_t i = 0; components == 3 && i < 3; i++) {
    uint8_t sampling = frame->data[7 + 3 * i];
    across[i] = sampling >> 4;
    down[i] = sampling & 15;
    if (across[i] < 1 || across[i] > 4 || down[i] < 1 || down[i] > 4) return damaged(s);
    most_across = BAS_MAX(most_across, across[i]);
    most_down = BAS_MAX(most_down, down[i]);
  }
  uint64_t columns = (h->width + 8 * most_across - 1) / (8 * most_across);
  uint64_t rows = (h->height + 8 * most_down - 1) / (8 * most_down);
  uint64_t samples = 0;
  for (uint32_t i = 0; i < components; i++) samples += (8 * columns * across[i]) * (8 * rows * down[i]);
  h->work_bytes = frame->marker == 0xc2 ? samples * 3 : samples;
  return true;
}

static bool jpeg_header(const imp_source *s, imp_header *h) {
  size_t at = 2;
  imp_segment seg;
  bool seen_exif = false;
  for (;;) {
    if (!jpeg_segment(s, &at, &seg)) return false;
    if (seg.marker == 0xda || seg.marker == 0xd9) return damaged(s); // The picture's size never came.
    // Exif belongs at the start of the file, so only what comes before the frame header counts.
    if (seg.marker == 0xe1 && !seen_exif && seg.size >= 6 && memcmp(seg.data, "Exif\0\0", 6) == 0) {
      seen_exif = true;
      h->orientation = exif_orientation(seg.data + 6, seg.size - 6);
    }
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
  return jpeg_work_bytes(s, h, &seg);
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
  *h = (imp_header){.orientation = 1};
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

  uint64_t wanted = wuffs_base__image_decoder__workbuf_len(decoder).max_incl;
  // The memory limit was checked against the header's figure, so never set aside more than that.
  if (wanted > h->work_bytes) return wuffs_base__make_status("#more working space than the header implies");
  size_t work_bytes = (size_t)wanted;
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
  bool turned = h.orientation >= 5;
  *out =
      (imp_image_info){(int)(turned ? h.height : h.width), (int)(turned ? h.width : h.height), h.has_alpha};
  return true;
}

// The most held at once is the decoder, the pixels and the working space together, or, later, the stored and
// the turned picture side by side.
static bool memory_allowed(const imp_source *s, const imp_header *h, size_t decoder_bytes) {
  uint64_t pixels = (uint64_t)h->width * h->height * 4;
  uint64_t need = decoder_bytes + pixels + h->work_bytes;
  if (h->orientation != 1) need = BAS_MAX(need, 2 * pixels);
  if (need <= IMP_IMAGE_MAX_MEMORY) return true;
  // Hundredths of a GiB, rounded up so that the need never reads the same as the limit.
  uint64_t gib = 1024ull * 1024 * 1024, hundredths = (need * 100 + gib - 1) / gib;
  bool turned = h->orientation >= 5;
  return refuse(s, "import.image-too-large", "Make it smaller and export it again.",
                "is %u by %u pixels and would need %llu.%02llu GiB of memory to open, more than the 1.25 GiB "
                "allowed",
                turned ? h->height : h->width, turned ? h->width : h->height,
                (unsigned long long)(hundredths / 100), (unsigned long long)(hundredths % 100));
}

bool imp_image_decode(spfx_bytes file, const char *path, spfx_allocator a, spfx_diag_sink diag,
                      imp_image *out) {
  *out = (imp_image){0};
  imp_source s = source_of(file, path, diag);
  imp_header h;
  if (!read_header(&s, &h)) return false;
  size_t decoder_bytes = h.kind == IMP_PNG ? sizeof__wuffs_png__decoder() : sizeof__wuffs_jpeg__decoder();
  if (!memory_allowed(&s, &h, decoder_bytes)) return false;
  if (!(h.kind == IMP_PNG ? png_complete(&s, &h) : jpeg_complete(&s, &h))) return false;

  a = bas_allocator_or_default(a);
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
  if (h.orientation != 1) {
    uint8_t *shown = bas_alloc(a, pixel_bytes);
    orient(shown, pixels, h.width, h.height, h.orientation);
    bas_free(a, pixels, pixel_bytes);
    pixels = shown;
  }
  bool turned = h.orientation >= 5;
  *out = (imp_image){(int)(turned ? h.height : h.width), (int)(turned ? h.width : h.height), pixels};
  return true;
}

void imp_image_free(spfx_allocator a, imp_image *image) {
  bas_free(bas_allocator_or_default(a), image->pixels, (size_t)image->width * (size_t)image->height * 4);
  *image = (imp_image){0};
}
