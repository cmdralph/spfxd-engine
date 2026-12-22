#include "document/scan.h"

#include <stdio.h>

void doc_scan_start(doc_scan *s, const char *text, size_t size) {
  *s = (doc_scan){.text = text, .end = size, .line = 1};
}

bool doc_scan_fail(doc_scan *s, const char *why) {
  snprintf(s->why, sizeof(s->why), "%s", why);
  s->why_line = s->line;
  s->why_column = (int)BAS_MIN(s->at - s->line_start, (size_t)INT32_MAX - 1) + 1;
  return false;
}

static bool fail_limit(doc_scan *s, const char *why) {
  s->over_limit = true;
  return doc_scan_fail(s, why);
}

// The character some places ahead, or -1 past the end.
static int peek(const doc_scan *s, size_t ahead) {
  return ahead < s->end - s->at ? (unsigned char)s->text[s->at + ahead] : -1;
}

static bool at_line_end(const doc_scan *s) {
  int c = peek(s, 0);
  return c == '\n' || (c == '\r' && peek(s, 1) == '\n');
}

static void take_line_end(doc_scan *s) {
  s->at += peek(s, 0) == '\r' ? 2 : 1;
  s->line++;
  s->line_start = s->at;
}

void doc_scan_spaces(doc_scan *s) {
  while (peek(s, 0) == ' ' || peek(s, 0) == '\t') s->at++;
}

static bool scan_comment(doc_scan *s) {
  while (s->at < s->end && !at_line_end(s)) {
    int c = peek(s, 0);
    if ((c < 0x20 && c != '\t') || c == 0x7f) return doc_scan_fail(s, "a comment holds a control character");
    s->at++;
  }
  return true;
}

bool doc_scan_line_end(doc_scan *s) {
  doc_scan_spaces(s);
  if (peek(s, 0) == '#' && !scan_comment(s)) return false;
  if (s->at == s->end) return true;
  if (!at_line_end(s)) return doc_scan_fail(s, "something unexpected follows on the same line");
  take_line_end(s);
  return true;
}

bool doc_scan_blank_lines(doc_scan *s) {
  while (s->at < s->end) {
    size_t start = s->at;
    doc_scan_spaces(s);
    if (s->at < s->end && peek(s, 0) != '#' && !at_line_end(s)) {
      s->at = start;
      return true;
    }
    if (!doc_scan_line_end(s)) return false;
  }
  return true;
}

void doc_scan_skip_line(doc_scan *s) {
  const char *newline = memchr(s->text + s->at, '\n', s->end - s->at);
  s->at = newline ? (size_t)(newline - s->text) + 1 : s->end;
  s->line++;
  s->line_start = s->at;
}

// ---- Strings ----

static bool scan_long_string(doc_scan *s, int quote) {
  s->at += 3;
  while (s->at < s->end) {
    int c = peek(s, 0);
    if (c == quote) {
      size_t run = 1;
      while (run < 6 && peek(s, run) == quote) run++;
      // Up to two quotes may stand right before the closing three.
      if (run == 6) return doc_scan_fail(s, "there are too many quotes in a row");
      s->at += run;
      if (run >= 3) return true;
    } else if (at_line_end(s)) {
      take_line_end(s);
    } else {
      s->at += c == '\\' && quote == '"' && peek(s, 1) >= 0 && peek(s, 1) != '\n' ? 2 : 1;
    }
  }
  return doc_scan_fail(s, "a text that starts with three quotes never ends");
}

static bool scan_string(doc_scan *s) {
  int quote = peek(s, 0);
  if (peek(s, 1) == quote && peek(s, 2) == quote) return scan_long_string(s, quote);
  s->at++;
  while (peek(s, 0) != quote) {
    if (s->at == s->end || at_line_end(s)) return doc_scan_fail(s, "a text has no closing quote");
    s->at += peek(s, 0) == '\\' && quote == '"' && peek(s, 1) >= 0 && peek(s, 1) != '\n' ? 2 : 1;
  }
  s->at++;
  return true;
}

// ---- Keys ----

static bool is_bare(int c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
}

static bool scan_quoted_part(doc_scan *s, doc_text *key) {
  size_t start = s->at;
  if (peek(s, 1) == peek(s, 0) && peek(s, 2) == peek(s, 0)) {
    return doc_scan_fail(s, "a name can't start with three quotes");
  }
  if (!scan_string(s)) return false;
  doc_text part = {.allocator = key->allocator};
  if (!doc_value_string((spfx_str){s->text + start, s->at - start}, &part)) {
    doc_text_free(&part);
    s->at = start;
    return doc_scan_fail(s, "a quoted name isn't valid text");
  }
  bool bare = part.len > 0;
  for (size_t i = 0; i < part.len; i++) bare = bare && is_bare((unsigned char)part.ptr[i]);
  spfx_str text = {part.ptr, part.len};
  if (bare)
    doc_text_add(key, text);
  else
    doc_value_add_string(key, text);
  doc_text_free(&part);
  return true;
}

bool doc_scan_key(doc_scan *s, doc_text *key, int *parts) {
  for (int count = 1;; count++) {
    if (count > DOC_MAX_KEY_PARTS) return fail_limit(s, "a name has more than 10 parts");
    size_t start = s->at;
    if (peek(s, 0) == '"' || peek(s, 0) == '\'') {
      if (!scan_quoted_part(s, key)) return false;
    } else {
      while (is_bare(peek(s, 0))) s->at++;
      if (s->at == start) return doc_scan_fail(s, "a field name is missing here");
      doc_text_add(key, (spfx_str){s->text + start, s->at - start});
    }
    size_t end = s->at;
    doc_scan_spaces(s);
    if (peek(s, 0) != '.') {
      s->at = end;
      if (parts) *parts = count;
      return true;
    }
    s->at++;
    doc_scan_spaces(s);
    doc_text_add(key, SPFX_STR("."));
  }
}

// ---- Values ----

static bool is_digit(int c) {
  return c >= '0' && c <= '9';
}

static bool scan_word(doc_scan *s) {
  static const char *const words[] = {"true", "false", "inf", "nan"};
  size_t len = 0;
  for (int c; c = peek(s, len), is_bare(c) || c == '+' || c == '.' || c == ':';) len++;
  // A date and a time may have a single space between them.
  if (len == 10 && is_digit(peek(s, 0)) && peek(s, 4) == '-' && peek(s, 10) == ' ' && is_digit(peek(s, 11)) &&
      is_digit(peek(s, 12)) && peek(s, 13) == ':') {
    len = 11;
    for (int c; c = peek(s, len), is_bare(c) || c == '+' || c == '.' || c == ':';) len++;
  }
  if (!len) return doc_scan_fail(s, "a value is missing here");
  // Refusing other words here ends an unclosed bracket at the next object instead of the end of the file.
  int first = peek(s, 0);
  bool known = is_digit(first) || first == '+' || first == '-';
  for (int i = 0; !known && i < BAS_COUNT(words); i++) {
    known = strlen(words[i]) == len && !memcmp(s->text + s->at, words[i], len);
  }
  if (!known) return doc_scan_fail(s, "a value is not a number, true, false or a text in quotes");
  s->at += len;
  return true;
}

// Skips what may stand between the items of a list or table.
static bool scan_gap(doc_scan *s) {
  for (;;) {
    doc_scan_spaces(s);
    if (peek(s, 0) == '#' && !scan_comment(s)) return false;
    if (!at_line_end(s)) return true;
    take_line_end(s);
  }
}

// Recursion ends at the nesting limit.
static bool scan_nested(doc_scan *s, int brackets, int braces, doc_text *key) {
  int open = peek(s, 0);
  if (open == '"' || open == '\'') return scan_string(s);
  if (open != '[' && open != '{') return scan_word(s);
  if (++*(open == '[' ? &brackets : &braces) > DOC_MAX_NESTING) {
    return fail_limit(s, "brackets are nested more than 30 deep");
  }
  s->at++;
  int close = open == '[' ? ']' : '}';
  for (int count = 0;; count++) {
    if (!scan_gap(s)) return false;
    if (peek(s, 0) == close) break;
    if (s->at == s->end) return doc_scan_fail(s, "a bracket is never closed");
    if (open == '[' && count == DOC_MAX_ITEMS) return fail_limit(s, "a list has more than 16384 items");
    if (open == '{' && count == DOC_MAX_FIELDS)
      return fail_limit(s, "a table in braces has more than 1024 fields");
    if (open == '{') {
      key->len = 0;
      if (!doc_scan_key(s, key, NULL)) return false;
      doc_scan_spaces(s);
      if (peek(s, 0) != '=') return doc_scan_fail(s, "\"=\" is missing after a field name");
      s->at++;
      doc_scan_spaces(s);
    }
    if (!scan_nested(s, brackets, braces, key)) return false;
    if (!scan_gap(s)) return false;
    if (peek(s, 0) == close) break;
    if (peek(s, 0) != ',') return doc_scan_fail(s, "a comma or a closing bracket is missing");
    s->at++;
  }
  s->at++;
  return true;
}

bool doc_scan_value(doc_scan *s) {
  doc_text key = {0};
  bool ok = scan_nested(s, 0, 0, &key);
  doc_text_free(&key);
  return ok;
}
