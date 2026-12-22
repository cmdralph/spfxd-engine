// Where graphemes and words begin and end.
#include "text/txt_internal.h"

#include <graphemebreak.h>
#include <wordbreak.h>

#define WINDOW 256 // Code points looked at together. Must exceed TXT_CLUSTER_MAX.

bool txt_is_newline(uint32_t c) {
  return (c >= 0x0a && c <= 0x0d) || c == 0x85 || c == 0x2028 || c == 0x2029;
}

bool txt_is_space(uint32_t c) {
  return c == ' ' || c == '\t' || c == 0xa0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200a) || c == 0x202f ||
         c == 0x205f || c == 0x3000;
}

bool txt_is_ignorable(uint32_t c) {
  if (c < 0xad) return false;
  return c == 0xad || c == 0x034f || c == 0x061c || c == 0x115f || c == 0x1160 || c == 0x17b4 ||
         c == 0x17b5 || (c >= 0x180b && c <= 0x180f) || (c >= 0x200b && c <= 0x200f) ||
         (c >= 0x2028 && c <= 0x202e) || (c >= 0x2060 && c <= 0x206f) || c == 0x3164 ||
         (c >= 0xfe00 && c <= 0xfe0f) || c == 0xfeff || c == 0xffa0 || (c >= 0xfff0 && c <= 0xfff8) ||
         (c >= 0x1bca0 && c <= 0x1bca3) || (c >= 0x1d173 && c <= 0x1d17a) || (c >= 0xe0000 && c <= 0xe0fff);
}

const char *txt_direction_control(uint32_t c) {
  static const char *const embeddings[] = {"LRE", "RLE", "PDF", "LRO", "RLO"};
  static const char *const isolates[] = {"LRI", "RLI", "FSI", "PDI"};
  if (c >= 0x202a && c <= 0x202e) return embeddings[c - 0x202a];
  if (c >= 0x2066 && c <= 0x2069) return isolates[c - 0x2066];
  return c == 0x200e ? "LRM" : c == 0x200f ? "RLM" : c == 0x061c ? "ALM" : NULL;
}

// ---- Graphemes ----

// Marks boundaries from one known boundary on and returns how many code points are settled: the last grapheme
// isn't if more text follows. Every caller goes through here, so all agree on where a long cluster is split.
static int mark_window(const uint32_t *cp, int count, bool more, uint8_t *ends) {
  char breaks[WINDOW];
  set_graphemebreaks_utf32(cp, (size_t)count, NULL, breaks);
  int start = 0;
  for (int i = 0; i < count; i++) {
    bool natural = breaks[i] == GRAPHEMEBREAK_BREAK && !(more && i + 1 == count);
    bool forced = !natural && i + 1 - start == TXT_CLUSTER_MAX;
    ends[i] = natural || forced;
    if (ends[i]) start = i + 1;
    if (forced) break; // What follows depends on where its cluster starts, so look again from here.
  }
  return start;
}

void txt_mark_graphemes(const uint32_t *cp, int count, uint8_t *ends) {
  for (int at = 0; at < count;) {
    int left = count - at;
    at += mark_window(cp + at, BAS_MIN(left, WINDOW), left > WINDOW, ends + at);
  }
}

// There's always a boundary between two ASCII characters, except inside CR LF.
static size_t known_boundary(spfx_str text, size_t offset) {
  for (size_t i = offset; i > 0; i--) {
    if (i == text.len) continue;
    unsigned char a = (unsigned char)text.ptr[i - 1], b = (unsigned char)text.ptr[i];
    if (a < 0x80 && b < 0x80 && !(a == '\r' && b == '\n')) return i;
  }
  return 0;
}

// The last boundary at or before the offset, and the first after it. At the end of the text both are the end.
static void boundaries_around(spfx_str text, size_t offset, size_t *before, size_t *after) {
  if (offset >= text.len) {
    *before = *after = text.len;
    return;
  }
  size_t at = known_boundary(text, offset);
  *before = at;
  for (;;) {
    uint32_t cp[WINDOW];
    size_t next[WINDOW]; // Offset after each code point.
    uint8_t ends[WINDOW] = {0};
    int count = 0;
    size_t read = at;
    while (count < WINDOW && read < text.len) {
      cp[count] = bas_utf8_next(text, &read);
      next[count++] = read;
    }
    int settled = mark_window(cp, count, read < text.len, ends);
    for (int i = 0; i < settled; i++) {
      if (!ends[i]) continue;
      if (next[i] > offset) {
        *after = next[i];
        return;
      }
      *before = at = next[i];
    }
  }
}

size_t txt_grapheme_next(spfx_str text, size_t offset) {
  size_t before, after;
  boundaries_around(text, offset, &before, &after);
  return after;
}

size_t txt_grapheme_prev(spfx_str text, size_t offset) {
  offset = BAS_MIN(offset, text.len);
  if (!offset) return 0;
  size_t before, after;
  boundaries_around(text, offset - 1, &before, &after);
  return before;
}

size_t txt_fit_bytes(spfx_str text, size_t capacity) {
  size_t before, after;
  boundaries_around(text, capacity, &before, &after);
  return before;
}

// ---- Words ----

static bool is_word_character(uint32_t c) {
  switch (hb_unicode_general_category(hb_unicode_funcs_get_default(), c)) {
  case HB_UNICODE_GENERAL_CATEGORY_LOWERCASE_LETTER:
  case HB_UNICODE_GENERAL_CATEGORY_MODIFIER_LETTER:
  case HB_UNICODE_GENERAL_CATEGORY_OTHER_LETTER:
  case HB_UNICODE_GENERAL_CATEGORY_TITLECASE_LETTER:
  case HB_UNICODE_GENERAL_CATEGORY_UPPERCASE_LETTER:
  case HB_UNICODE_GENERAL_CATEGORY_DECIMAL_NUMBER:
  case HB_UNICODE_GENERAL_CATEGORY_LETTER_NUMBER:
  case HB_UNICODE_GENERAL_CATEGORY_OTHER_NUMBER: return true;
  default: return false;
  }
}

void txt_mark_words(const uint32_t *cp, int count, char *scratch, const uint8_t *grapheme_ends,
                    uint8_t *marks) {
  if (count <= 0) return;
  memset(marks, 0, (size_t)count);
  set_wordbreaks_utf32(cp, (size_t)count, NULL, scratch);
  bool word = false;
  for (int i = 0, start = 0; i < count; i++) {
    word = word || is_word_character(cp[i]);
    if (!grapheme_ends[i] || (scratch[i] != WORDBREAK_BREAK && i + 1 < count)) continue;
    if (word) {
      marks[start] |= TXT_WORD_START;
      marks[i] |= TXT_WORD_END;
    }
    start = i + 1;
    word = false;
  }
}

void txt_word_at(spfx_str text, size_t offset, size_t *start, size_t *end) {
  enum { BACK = 2048, COUNT = 3072 };
  *start = *end = 0;
  if (!text.len) return;
  // At the end of the text, the last word.
  offset = offset >= text.len ? txt_grapheme_prev(text, text.len) : offset;

  // Go back to where a word surely starts: at an ASCII character next to an ASCII space. Text with no such
  // place nearby is cut at a grapheme.
  size_t from = offset;
  for (; from > 0 && offset - from < BACK; from--) {
    char a = text.ptr[from - 1], b = text.ptr[from];
    if (a == '\n' || (!((a | b) & 0x80) && (a == ' ') != (b == ' '))) break;
  }
  size_t after;
  boundaries_around(text, from, &from, &after);

  uint32_t cp[COUNT];
  uint32_t next[COUNT];
  uint8_t ends[COUNT];
  char breaks[COUNT];
  int count = 0;
  for (size_t read = from; count < COUNT && read < text.len;) {
    cp[count] = bas_utf8_next(text, &read);
    next[count++] = (uint32_t)(read - from);
  }
  txt_mark_graphemes(cp, count, ends);
  set_wordbreaks_utf32(cp, (size_t)count, NULL, breaks);
  *start = *end = from;
  for (int i = 0; i < count; i++) {
    if (!ends[i]) continue;
    *end = from + next[i];
    if (breaks[i] != WORDBREAK_BREAK) continue;
    if (*end > offset) return;
    *start = *end;
  }
}
