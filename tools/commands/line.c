#include "commands/cmd.h"

static bool is_blank(char c) {
  return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

// Reads one word starting at *at into *out and moves both past it. A word is never longer than what it was
// read from. False if a quote is left open.
static bool read_word(const char **at, char **out) {
  const char *in = *at;
  char *to = *out;
  bool quoted = false;
  while (*in && (quoted || !is_blank(*in))) {
    size_t slashes = 0;
    while (in[slashes] == '\\') slashes++;
    if (slashes) {
      bool before_quote = in[slashes] == '"';
      size_t kept = before_quote ? slashes / 2 : slashes;
      memset(to, '\\', kept);
      to += kept;
      in += slashes;
      if (before_quote && slashes % 2) *to++ = *in++;
    } else if (*in == '"') {
      quoted = !quoted;
      in++;
    } else {
      *to++ = *in++;
    }
  }
  *to++ = 0;
  *at = in;
  *out = to;
  return !quoted;
}

bool cmd_split(bas_arena *arena, const char *line, int *argc, const char ***argv, const char **why) {
  *argc = 0;
  *argv = NULL;
  *why = NULL;
  size_t length = strlen(line);
  if (length > CMD_MAX_LINE) {
    *why = "the line is too long";
    return false;
  }
  const char **words = BAS_ARENA_ARRAY(arena, const char *, CMD_MAX_WORDS);
  // Blanks between words make room for the NULs, and the last word ends where the line did.
  char *out = bas_arena_alloc(arena, length + 2);
  const char *at = line;
  for (;;) {
    while (is_blank(*at)) at++;
    if (!*at) break;
    if (*argc == CMD_MAX_WORDS) {
      *why = "it has too many words";
      return false;
    }
    words[*argc] = out;
    if (!read_word(&at, &out)) {
      *why = "a quote is never closed";
      return false;
    }
    (*argc)++;
  }
  *argv = words;
  return true;
}
