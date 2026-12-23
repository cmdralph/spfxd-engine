#include "base/base.h"

#include <stdio.h>

spfx_str bas_str(const char *text) {
  return (spfx_str){text ? text : "", text ? strlen(text) : 0};
}

bool bas_str_eq(spfx_str a, spfx_str b) {
  return a.len == b.len && (a.len == 0 || !memcmp(a.ptr, b.ptr, a.len));
}

// Length of the valid sequence at p, or 0 if the bytes there aren't valid UTF-8.
static int utf8_decode(const unsigned char *p, size_t left, uint32_t *out) {
  static const uint32_t smallest[5] = {0, 0, 0x80, 0x800, 0x10000};
  if (p[0] < 0x80) {
    *out = p[0];
    return 1;
  }
  int len = p[0] >= 0xf0 ? 4 : p[0] >= 0xe0 ? 3 : p[0] >= 0xc2 ? 2 : 0;
  if (!len || p[0] > 0xf4 || left < (size_t)len) return 0;
  uint32_t cp = p[0] & (0x7fu >> len);
  for (int i = 1; i < len; i++) {
    if ((p[i] & 0xc0) != 0x80) return 0;
    cp = cp << 6 | (p[i] & 0x3f);
  }
  if (cp < smallest[len] || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return 0;
  *out = cp;
  return len;
}

uint32_t bas_utf8_next(spfx_str text, size_t *offset) {
  if (*offset >= text.len) return 0;
  uint32_t cp;
  int len = utf8_decode((const unsigned char *)text.ptr + *offset, text.len - *offset, &cp);
  *offset += len ? (size_t)len : 1;
  // A real NUL inside text would read as its end.
  return len && cp ? cp : 0xfffd;
}

int bas_utf8_encode(uint32_t cp, char out[4]) {
  if (cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) cp = 0xfffd;
  if (cp < 0x80) {
    out[0] = (char)cp;
    return 1;
  }
  int len = cp < 0x800 ? 2 : cp < 0x10000 ? 3 : 4;
  for (int i = len - 1; i > 0; i--, cp >>= 6) out[i] = (char)(0x80 | (cp & 0x3f));
  out[0] = (char)((0xf00u >> len & 0xf0) | cp);
  return len;
}

bool bas_utf8_valid(spfx_str text) {
  uint32_t cp;
  for (size_t i = 0; i < text.len;) {
    int len = utf8_decode((const unsigned char *)text.ptr + i, text.len - i, &cp);
    if (!len) return false;
    i += (size_t)len;
  }
  return true;
}

// ---- Hashing ----

static uint64_t mix(uint64_t a, uint64_t b) {
  __uint128_t r = (__uint128_t)a * b;
  return (uint64_t)r ^ (uint64_t)(r >> 64);
}

static uint64_t read_le(const unsigned char *p, size_t n) {
  uint64_t v = 0;
  for (size_t i = 0; i < n; i++) v |= (uint64_t)p[i] << (8 * i);
  return v;
}

uint64_t bas_hash_u64(uint64_t v) {
  return mix(v ^ 0x9e3779b97f4a7c15u, 0xd6e8feb86659fd93u);
}

uint64_t bas_hash(const void *data, size_t size, uint64_t seed) {
  const unsigned char *p = data;
  uint64_t h = seed ^ 0x2d358dccaa6c78a5u;
  size_t left = size;
  for (; left > 16; p += 16, left -= 16) h = mix(read_le(p, 8) ^ 0x8bb84b93962eacc9u, read_le(p + 8, 8) ^ h);
  uint64_t a = left > 8 ? read_le(p, 8) : read_le(p, left);
  uint64_t b = left > 8 ? read_le(p + 8, left - 8) : 0;
  return mix(mix(a ^ 0x4b33a62ed433d4a3u, b ^ h), 0x9e3779b97f4a7c15u ^ (uint64_t)size);
}

// ---- Diagnostics ----

static void print_diag(const spfx_diag *d) {
  static const char *const names[] = {"Error", "Warning", "Note"};
  if (d->path && d->line)
    fprintf(stderr, "%s:%d: ", d->path, d->line);
  else if (d->path)
    fprintf(stderr, "%s: ", d->path);
  fprintf(stderr, "%s: %s\n", names[d->severity <= SPFX_NOTE ? d->severity : SPFX_ERROR], d->message);
  if (d->hint) fprintf(stderr, "  %s\n", d->hint);
}

// Ends a message that was cut before its last character, if the cut went through one.
static void drop_part_of_a_character(char *message, size_t length) {
  size_t at = length;
  while (at > 0 && length - at < 3 && ((unsigned char)message[at - 1] & 0xc0) == 0x80) at--;
  if (!at) return;
  unsigned char lead = (unsigned char)message[at - 1];
  size_t whole = lead >= 0xf0 ? 4 : lead >= 0xe0 ? 3 : lead >= 0xc0 ? 2 : 1;
  if (whole > length - at + 1) message[at - 1] = 0;
}

void bas_report(spfx_diag_sink sink, spfx_diag diag, const char *format, ...) {
  char message[1024];
  va_list args;
  va_start(args, format);
  int length = vsnprintf(message, sizeof(message), format, args);
  va_end(args);
  if (length >= (int)sizeof(message)) drop_part_of_a_character(message, sizeof(message) - 1);
  diag.message = message;
  if (sink.fn)
    sink.fn(sink.user, &diag);
  else
    print_diag(&diag);
}
