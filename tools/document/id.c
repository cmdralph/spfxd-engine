// IDs: 12 digits of a 32-letter alphabet, read as one number with the first digit highest. The first is
// always 0 to 9, so an ID can never be mistaken for a name.
#include "document/model.h"
#include "tools.h"

#define ID_DIGITS 12
#define ID_RANGE  ((uint64_t)10 << 55)

static const char alphabet[33] = "0123456789abcdefghjkmnpqrstvwxyz";

static spfx_id parse_id(const char *text, size_t len) {
  if (len != ID_DIGITS || text[0] < '0' || text[0] > '9') return (spfx_id){0};
  uint64_t value = 0;
  for (size_t i = 0; i < ID_DIGITS; i++) {
    const char *digit = text[i] ? strchr(alphabet, text[i]) : NULL;
    if (!digit) return (spfx_id){0};
    value = value << 5 | (uint64_t)(digit - alphabet);
  }
  return (spfx_id){value};
}

spfx_id spfx_id_parse(const char *text) {
  return text ? parse_id(text, strlen(text)) : (spfx_id){0};
}

void spfx_id_format(spfx_id id, char out[SPFX_ID_TEXT_SIZE]) {
  // Numbers outside the range, such as SPFX_DOC_FIRST, are no IDs either.
  int digits = id.value && id.value < ID_RANGE ? ID_DIGITS : 0;
  for (int i = 0; i < digits; i++) out[i] = alphabet[id.value >> (5 * (ID_DIGITS - 1 - i)) & 31];
  out[digits] = 0;
}

spfx_id doc_id_fold(uint64_t bits) {
  uint64_t value = bits % ID_RANGE;
  return (spfx_id){value ? value : 1};
}

static void put_u64(unsigned char *out, uint64_t value) {
  for (int i = 0; i < 8; i++) out[i] = (unsigned char)(value >> (8 * i));
}

static spfx_id id_of_hash(const void *data, size_t size) {
  tls_sha256 hash = tls_sha256_of(data, size);
  uint64_t bits = 0;
  for (int i = 0; i < 8; i++) bits |= (uint64_t)hash.bytes[i] << (8 * i);
  return doc_id_fold(bits);
}

// The first byte tells the two kinds apart, so a name of eight letters can't equal a child ID.
spfx_id spfx_id_derive(spfx_id base, spfx_id child) {
  unsigned char data[17] = {'i'};
  put_u64(data + 1, base.value);
  put_u64(data + 9, child.value);
  return id_of_hash(data, sizeof(data));
}

spfx_id spfx_id_derive_name(spfx_id base, const char *name) {
  // Hashing the name first keeps the input a fixed size however long the name is.
  spfx_str text = bas_str(name);
  tls_sha256 hash = tls_sha256_of(text.ptr, text.len);
  unsigned char data[9 + sizeof(hash.bytes)] = {'n'};
  put_u64(data + 1, base.value);
  memcpy(data + 9, hash.bytes, sizeof(hash.bytes));
  return id_of_hash(data, sizeof(data));
}

spfx_id doc_id_in_script(spfx_str text) {
  static const char mark[] = "spfx:id ";
  size_t at = text.len >= 3 && !memcmp(text.ptr, "\xef\xbb\xbf", 3) ? 3 : 0;
  while (at < text.len) {
    const char *line = text.ptr + at;
    const char *newline = memchr(line, '\n', text.len - at);
    size_t len = newline ? (size_t)(newline - line) : text.len - at;
    at += len + 1;
    while (len && (line[len - 1] == '\r' || line[len - 1] == ' ' || line[len - 1] == '\t')) len--;
    if (len < 2 || (memcmp(line, "--", 2) && memcmp(line, "//", 2)))
      break; // The first comment block is over.
    line += 2, len -= 2;
    while (len && (*line == ' ' || *line == '\t')) line++, len--;
    if (len > sizeof(mark) - 1 && !memcmp(line, mark, sizeof(mark) - 1)) {
      return parse_id(line + sizeof(mark) - 1, len - (sizeof(mark) - 1));
    }
  }
  return (spfx_id){0};
}
