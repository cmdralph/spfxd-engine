// Slang reports problems as blocks of text:
//
//   error[E30015]: undefined identifier
//    --> shaders/water.slang:2:14
//     |
//   2 | float3 c = colr * 2;
//     |            ^^^^ undefined identifier 'colr'.
//   --'
//
// The label under the code is the most specific sentence, so it becomes the message.
#include "shader/slang.h"

#include <stdio.h>
#include <stdlib.h>

typedef struct {
  bool open;
  spfx_severity severity;
  int number;
  char title[256], label[512], path[512];
  int line, column;
} block;

static bool starts(spfx_str s, const char *prefix) {
  size_t n = strlen(prefix);
  return s.len >= n && !memcmp(s.ptr, prefix, n);
}

static spfx_str skip(spfx_str s, size_t n) {
  return (spfx_str){s.ptr + n, s.len - n};
}

static void copy(char *out, size_t size, spfx_str s) {
  size_t n = BAS_MIN(s.len, size - 1);
  if (n) memcpy(out, s.ptr, n);
  out[n] = 0;
}

static void emit(block *b, const char *path, spfx_diag_sink diag) {
  // These only repeat that something above went wrong. Slang also numbers real errors 39999, such as a call
  // with too few arguments, so that one is told apart by its title.
  bool echo = (b->number == 39999 && !strcmp(b->title, "import failed due to compilation error")) ||
              b->number == 40003;
  if (b->open && !echo) {
    char *text = b->label[0] ? b->label : b->title;
    size_t len = strlen(text);
    if (len && text[len - 1] == '.') text[--len] = 0;
    if (text[0] >= 'a' && text[0] <= 'z') text[0] = (char)(text[0] - 'a' + 'A');
    char code[32];
    snprintf(code, sizeof(code), "shader.slang-%d", b->number);
    bas_report(diag,
               (spfx_diag){.severity = b->severity,
                           .code = code,
                           .path = b->path[0] ? b->path : path,
                           .line = b->line,
                           .column = b->column},
               "%s.", text);
  }
  *b = (block){0};
}

// "error[E123]: title", with an optional "fatal " in front.
static bool parse_header(spfx_str line, block *b) {
  if (starts(line, "fatal ")) line = skip(line, 6);
  static const struct {
    const char *word;
    spfx_severity severity;
  } kinds[] = {{"error[E", SPFX_ERROR}, {"warning[E", SPFX_WARNING}, {"note[E", SPFX_NOTE}};
  for (int i = 0; i < BAS_COUNT(kinds); i++) {
    if (!starts(line, kinds[i].word)) continue;
    spfx_str rest = skip(line, strlen(kinds[i].word));
    int number = 0;
    while (rest.len && rest.ptr[0] >= '0' && rest.ptr[0] <= '9' && number < 100000000) {
      number = number * 10 + (rest.ptr[0] - '0');
      rest = skip(rest, 1);
    }
    if (!starts(rest, "]: ")) return false;
    *b = (block){.open = true, .severity = kinds[i].severity, .number = number};
    copy(b->title, sizeof(b->title), skip(rest, 3));
    return true;
  }
  return false;
}

// " --> path:line:column". The path may hold colons itself, so the numbers are read from the end.
static void parse_place(spfx_str rest, block *b) {
  char text[600];
  copy(text, sizeof(text), rest);
  char *column = strrchr(text, ':');
  if (!column) return;
  *column++ = 0;
  char *line = strrchr(text, ':');
  if (!line) return;
  *line++ = 0;
  b->line = (int)strtol(line, NULL, 10);
  b->column = (int)strtol(column, NULL, 10);
  copy(b->path, sizeof(b->path), bas_str(text));
}

void shd_slang_report(spfx_str text, const char *path, spfx_diag_sink diag) {
  block b = {0};
  bool any = false;
  for (size_t at = 0; at < text.len;) {
    size_t end = at;
    while (end < text.len && text.ptr[end] != '\n') end++;
    spfx_str line = {text.ptr + at, end - at};
    at = end + 1;
    if (line.len && line.ptr[line.len - 1] == '\r') line.len--;

    block next;
    if (parse_header(line, &next)) {
      emit(&b, path, diag);
      b = next;
      any = true;
      continue;
    }
    while (line.len && line.ptr[0] == ' ') line = skip(line, 1);
    if (starts(line, "--> ") && !b.line) {
      parse_place(skip(line, 4), &b);
    } else if (starts(line, "| ") && !b.label[0]) {
      line = skip(line, 2);
      while (line.len && line.ptr[0] == ' ') line = skip(line, 1);
      size_t carets = 0;
      while (carets < line.len && line.ptr[carets] == '^') carets++;
      if (carets && carets < line.len && line.ptr[carets] == ' ')
        copy(b.label, sizeof(b.label), skip(line, carets + 1));
    }
  }
  emit(&b, path, diag);
  // Never swallow a report this code can't read.
  if (!any && text.len)
    bas_report(diag, (spfx_diag){.code = "shader.slang", .path = path}, "%.*s", (int)BAS_MIN(text.len, 900),
               text.ptr);
}
