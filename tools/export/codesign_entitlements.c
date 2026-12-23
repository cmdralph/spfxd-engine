// Entitlements arrive as property list text. macOS checks them in a binary form called DER, where every value
// is a type byte, a length and its contents.
#include "export/macho_sign.h"

#include <stdlib.h>

enum {
  MAX_TEXT_SIZE = 1 << 20,
  MAX_DEPTH = 12, // Apple refuses deeper ones too.

  DER_BOOLEAN = 0x01,
  DER_INTEGER = 0x02,
  DER_STRING = 0x0c,
  DER_LIST = 0x30,       // Also one key with its value.
  DER_DICTIONARY = 0xb0, // Apple's own.
  DER_ENTITLEMENTS = 0x70,
};

typedef struct reader {
  spfx_str text;
  size_t at;
  bas_arena *arena;
  spfx_diag_sink diag;
  uint64_t exec_flags;
} reader;

typedef struct pair {
  spfx_bytes key, der;
} pair;

typedef BAS_ARRAY(pair) pair_list;

static bool fail(const reader *r, const char *problem) {
  int line = 1;
  for (size_t i = 0; i < r->at; i++) line += r->text.ptr[i] == '\n';
  bas_report(
      r->diag,
      (spfx_diag){.code = "export.sign-bad-entitlements",
                  .line = line,
                  .hint = "Entitlements are a property list with a dictionary of true, false, whole numbers, "
                          "strings, arrays and dictionaries."},
      "The entitlements can't be read: %s on line %d.", problem, line);
  return false;
}

static bool take(reader *r, spfx_str expected) {
  if (r->text.len - r->at < expected.len || memcmp(r->text.ptr + r->at, expected.ptr, expected.len))
    return false;
  r->at += expected.len;
  return true;
}

// Moves past the next occurrence of the text.
static bool take_until(reader *r, spfx_str end) {
  for (; r->at < r->text.len; r->at++)
    if (take(r, end)) return true;
  return false;
}

static bool skip_space(reader *r) {
  for (;;) {
    while (r->at < r->text.len && strchr(" \t\r\n", r->text.ptr[r->at])) r->at++;
    if (!take(r, SPFX_STR("<!--"))) return true;
    if (!take_until(r, SPFX_STR("-->"))) return fail(r, "a comment doesn't end");
  }
}

// Joins two runs of bytes behind a DER type and length.
static spfx_bytes der_join(reader *r, uint8_t type, spfx_bytes a, spfx_bytes b) {
  size_t size = a.len + b.len;
  uint8_t header[6] = {type, (uint8_t)size};
  size_t header_size = 2;
  if (size >= 0x80) {
    int bytes = 1;
    while (size >> (8 * bytes)) bytes++; // The text limit keeps this at 3 or below.
    header[1] = (uint8_t)(0x80 | bytes);
    for (int i = 0; i < bytes; i++) header[2 + i] = (uint8_t)(size >> (8 * (bytes - 1 - i)));
    header_size += (size_t)bytes;
  }
  uint8_t *out = bas_arena_alloc(r->arena, header_size + size);
  memcpy(out, header, header_size);
  if (a.len) memcpy(out + header_size, a.ptr, a.len);
  if (b.len) memcpy(out + header_size + a.len, b.ptr, b.len);
  return (spfx_bytes){out, header_size + size};
}

static spfx_bytes der(reader *r, uint8_t type, spfx_bytes body) {
  return der_join(r, type, body, (spfx_bytes){0});
}

// Reads text up to a closing tag, which it also takes.
static bool read_text(reader *r, spfx_str end, spfx_bytes *out) {
  static const struct {
    spfx_str name;
    char value;
  } escapes[] = {{SPFX_STR("&amp;"), '&'},
                 {SPFX_STR("&lt;"), '<'},
                 {SPFX_STR("&gt;"), '>'},
                 {SPFX_STR("&quot;"), '"'},
                 {SPFX_STR("&apos;"), '\''}};
  size_t limit = r->at;
  while (limit < r->text.len && r->text.ptr[limit] != '<') limit++;
  char *text = bas_arena_alloc(r->arena, limit - r->at + 1);
  size_t length = 0;
  while (r->at < limit) {
    char c = r->text.ptr[r->at];
    if (c == '&') {
      int i = 0;
      while (i < BAS_COUNT(escapes) && !take(r, escapes[i].name)) i++;
      if (i == BAS_COUNT(escapes)) return fail(r, "there's an unknown & code");
      text[length++] = escapes[i].value;
      continue;
    }
    if ((unsigned char)c < 0x20 && !strchr("\t\r\n", c))
      return fail(r, "there's an invisible control character");
    text[length++] = c;
    r->at++;
  }
  if (!take(r, end)) return fail(r, "a piece of text doesn't end with its closing tag");
  *out = (spfx_bytes){text, length};
  return true;
}

static bool read_integer(reader *r, spfx_bytes *out) {
  bool negative = take(r, SPFX_STR("-"));
  uint64_t value = 0, limit = negative ? (uint64_t)INT64_MAX + 1 : INT64_MAX;
  size_t start = r->at;
  for (; r->at < r->text.len && r->text.ptr[r->at] >= '0' && r->text.ptr[r->at] <= '9'; r->at++) {
    uint64_t digit = (uint64_t)(r->text.ptr[r->at] - '0');
    if (value > (limit - digit) / 10) return fail(r, "a number is too large");
    value = value * 10 + digit;
  }
  if (r->at == start || !take(r, SPFX_STR("</integer>"))) return fail(r, "a number isn't a whole number");
  if (negative) value = 0 - value;
  uint8_t bytes[8];
  for (int i = 0; i < 8; i++) bytes[i] = (uint8_t)(value >> (56 - 8 * i));
  // DER wants the shortest form that keeps the sign, which is the top bit.
  int first = 0;
  while (first < 7 && ((bytes[first] == 0 && bytes[first + 1] < 0x80) ||
                       (bytes[first] == 0xff && bytes[first + 1] >= 0x80)))
    first++;
  *out = der(r, DER_INTEGER, (spfx_bytes){bytes + first, (size_t)(8 - first)});
  return true;
}

static int compare_pairs(const void *left, const void *right) {
  spfx_bytes a = ((const pair *)left)->key, b = ((const pair *)right)->key;
  int order = memcmp(a.ptr, b.ptr, BAS_MIN(a.len, b.len));
  return order ? order : (a.len > b.len) - (a.len < b.len);
}

static void note_exec_flag(reader *r, spfx_bytes key, spfx_bytes value) {
  static const struct {
    spfx_str key;
    uint64_t flag;
  } flags[] = {{SPFX_STR("get-task-allow"), EXP_EXEC_ALLOW_UNSIGNED},
               {SPFX_STR("run-unsigned-code"), EXP_EXEC_ALLOW_UNSIGNED},
               {SPFX_STR("dynamic-codesigning"), EXP_EXEC_JIT},
               {SPFX_STR("com.apple.private.cs.debugger"), EXP_EXEC_DEBUGGER},
               {SPFX_STR("com.apple.private.skip-library-validation"), EXP_EXEC_SKIP_LIBRARY_CHECK}};
  const uint8_t *p = value.ptr;
  if (p[0] != DER_BOOLEAN || !p[2]) return;
  for (int i = 0; i < BAS_COUNT(flags); i++)
    if (bas_str_eq((spfx_str){key.ptr, key.len}, flags[i].key)) r->exec_flags |= flags[i].flag;
}

static bool read_value(reader *r, int depth, spfx_bytes *out);

static bool read_pairs(reader *r, int depth, pair_list *pairs) {
  for (;;) {
    if (!skip_space(r)) return false;
    if (take(r, SPFX_STR("</dict>"))) return true;
    pair next;
    if (!take(r, SPFX_STR("<key>"))) return fail(r, "a dictionary has something other than a key");
    if (!read_text(r, SPFX_STR("</key>"), &next.key)) return false;
    if (!next.key.len) return fail(r, "a key is empty");
    if (!skip_space(r) || !read_value(r, depth, &next.der)) return false;
    if (depth == 1) note_exec_flag(r, next.key, next.der);
    BAS_PUSH(r->arena->allocator, pairs, next);
  }
}

static bool read_dictionary(reader *r, int depth, spfx_bytes *out) {
  pair_list pairs = {0};
  bool ok = read_pairs(r, depth, &pairs);
  if (ok && pairs.count) qsort(pairs.items, (size_t)pairs.count, sizeof(pair), compare_pairs);
  size_t size = 0;
  for (int i = 0; ok && i < pairs.count; i++) {
    if (i && !compare_pairs(&pairs.items[i - 1], &pairs.items[i]))
      ok = fail(r, "a key appears twice in the dictionary ending");
    pairs.items[i].der = der_join(r, DER_LIST, der(r, DER_STRING, pairs.items[i].key), pairs.items[i].der);
    size += pairs.items[i].der.len;
  }
  if (ok) {
    uint8_t *body = bas_arena_alloc(r->arena, size + 1), *at = body;
    for (int i = 0; i < pairs.count; i++) {
      memcpy(at, pairs.items[i].der.ptr, pairs.items[i].der.len);
      at += pairs.items[i].der.len;
    }
    *out = der(r, DER_DICTIONARY, (spfx_bytes){body, size});
  }
  BAS_ARRAY_FREE(r->arena->allocator, &pairs);
  return ok;
}

static bool read_array(reader *r, int depth, spfx_bytes *out) {
  BAS_ARRAY(uint8_t) body = {0};
  bool ok = false;
  for (;;) {
    if (!skip_space(r)) break;
    if (take(r, SPFX_STR("</array>"))) {
      ok = true;
      break;
    }
    spfx_bytes item;
    if (!read_value(r, depth, &item)) break;
    BAS_RESERVE(r->arena->allocator, &body, body.count + (int)item.len);
    memcpy(body.items + body.count, item.ptr, item.len);
    body.count += (int)item.len;
  }
  if (ok) *out = der(r, DER_LIST, (spfx_bytes){body.items, (size_t)body.count});
  BAS_ARRAY_FREE(r->arena->allocator, &body);
  return ok;
}

static bool read_value(reader *r, int depth, spfx_bytes *out) {
  static const uint8_t yes = 0xff, no = 0;
  if (depth >= MAX_DEPTH) return fail(r, "values are nested too deeply");
  if (take(r, SPFX_STR("<true/>"))) return *out = der(r, DER_BOOLEAN, (spfx_bytes){&yes, 1}), true;
  if (take(r, SPFX_STR("<false/>"))) return *out = der(r, DER_BOOLEAN, (spfx_bytes){&no, 1}), true;
  if (take(r, SPFX_STR("<string/>"))) return *out = der(r, DER_STRING, (spfx_bytes){0}), true;
  if (take(r, SPFX_STR("<array/>"))) return *out = der(r, DER_LIST, (spfx_bytes){0}), true;
  if (take(r, SPFX_STR("<dict/>"))) return *out = der(r, DER_DICTIONARY, (spfx_bytes){0}), true;
  if (take(r, SPFX_STR("<integer>"))) return read_integer(r, out);
  if (take(r, SPFX_STR("<array>"))) return read_array(r, depth + 1, out);
  if (take(r, SPFX_STR("<dict>"))) return read_dictionary(r, depth + 1, out);
  if (!take(r, SPFX_STR("<string>"))) return fail(r, "there's a value of an unknown kind");
  spfx_bytes text;
  if (!read_text(r, SPFX_STR("</string>"), &text)) return false;
  *out = der(r, DER_STRING, text);
  return true;
}

bool exp_sign_entitlements(spfx_str text, bas_arena *arena, spfx_diag_sink diag, spfx_bytes *out,
                           uint64_t *exec_flags) {
  static const uint8_t version[3] = {DER_INTEGER, 1, 1};
  reader r = {.text = text, .arena = arena, .diag = diag};
  if (text.len > MAX_TEXT_SIZE) return fail(&r, "they're larger than 1 MB, starting");
  if (!bas_utf8_valid(text)) return fail(&r, "they aren't UTF-8 text, starting");
  if (take(&r, SPFX_STR("<?xml")) && !take_until(&r, SPFX_STR("?>")))
    return fail(&r, "the first tag doesn't end");
  if (!skip_space(&r)) return false;
  if (take(&r, SPFX_STR("<!DOCTYPE")) && !take_until(&r, SPFX_STR(">")))
    return fail(&r, "the DOCTYPE tag doesn't end");
  if (!skip_space(&r)) return false;
  if (!take(&r, SPFX_STR("<plist")) || !take_until(&r, SPFX_STR(">")))
    return fail(&r, "there's no <plist> tag");
  if (!skip_space(&r)) return false;
  if (memcmp("<dict", text.ptr + r.at, BAS_MIN(5, text.len - r.at))) return fail(&r, "there's no dictionary");
  spfx_bytes dictionary;
  if (!read_value(&r, 0, &dictionary) || !skip_space(&r)) return false;
  if (!take(&r, SPFX_STR("</plist>")) || !skip_space(&r) || r.at != text.len)
    return fail(&r, "there's something after the dictionary");
  *out = der_join(&r, DER_ENTITLEMENTS, (spfx_bytes){version, sizeof(version)}, dictionary);
  *exec_flags |= r.exec_flags;
  return true;
}
