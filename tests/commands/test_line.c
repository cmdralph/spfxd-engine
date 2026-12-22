#include "commands/cmd.h"
#include "test.h"

#include <stdlib.h>

// Splits a line and compares the words, written here with "|" between them.
static void splits(const char *line, const char *expected) {
  bas_arena arena;
  bas_arena_init(&arena, bas_allocator_or_default((spfx_allocator){0}), 256);
  int argc = -1;
  const char **argv;
  const char *why;
  CHECK(cmd_split(&arena, line, &argc, &argv, &why));
  char joined[512] = "";
  for (int i = 0; i < argc; i++) {
    size_t used = strlen(joined);
    snprintf(joined + used, sizeof(joined) - used, "%s%s", i ? "|" : "", argv[i]);
  }
  CHECK_STR(joined, expected);
  bas_arena_free(&arena);
}

static void refuses(const char *line, const char *reason) {
  bas_arena arena;
  bas_arena_init(&arena, bas_allocator_or_default((spfx_allocator){0}), 256);
  int argc;
  const char **argv;
  const char *why = NULL;
  CHECK(!cmd_split(&arena, line, &argc, &argv, &why));
  CHECK_STR(why, reason);
  bas_arena_free(&arena);
}

TEST(line_splits_at_blanks) {
  splits("", "");
  splits(" \t\r\n ", "");
  splits("set  a\tb\r\n", "set|a|b");
  splits("name Gr\xc3\xbcn \xf0\x9f\x8e\xae", "name|Gr\xc3\xbcn|\xf0\x9f\x8e\xae");
}

TEST(line_quotes_hold_blanks) {
  splits("add \"Big coin\" x", "add|Big coin|x");
  splits("name=\"Big coin\"", "name=Big coin");
  splits("a \"\" b", "a||b");
  splits("Bob's 'hat'", "Bob's|'hat'");
  splits("a\"b c\"d", "ab cd");
}

// The rules of Windows programs: backslashes are ordinary except before a quote.
TEST(line_backslashes_follow_windows) {
  splits("C:\\games\\x \\\\server\\share", "C:\\games\\x|\\\\server\\share");
  splits("say \\\"hi\\\"", "say|\"hi\"");
  splits("\"a \\\"b\\\" c\"", "a \"b\" c");
  splits("\"C:\\My Games\\\\\" next", "C:\\My Games\\|next");
  splits("a\\\\\\\"b", "a\\\"b");
  splits("end\\", "end\\");
}

TEST(line_that_cannot_be_read) {
  refuses("say \"never closed", "a quote is never closed");
  refuses("say \"closed by nothing\\\"", "a quote is never closed");
  char many[600] = "";
  for (int i = 0; i <= CMD_MAX_WORDS; i++) strcat(many, "x ");
  refuses(many, "it has too many words");
  char *long_line = malloc(CMD_MAX_LINE + 2);
  memset(long_line, 'x', CMD_MAX_LINE + 1);
  long_line[CMD_MAX_LINE + 1] = 0;
  refuses(long_line, "the line is too long");
  long_line[CMD_MAX_LINE] = 0;
  bas_arena arena;
  bas_arena_init(&arena, bas_allocator_or_default((spfx_allocator){0}), 256);
  int argc;
  const char **argv;
  const char *why;
  CHECK(cmd_split(&arena, long_line, &argc, &argv, &why));
  CHECK_INT(strlen(argv[0]), CMD_MAX_LINE);
  bas_arena_free(&arena);
  free(long_line);
}
