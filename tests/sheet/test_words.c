// What a sentence, a comment and a text in the code say is what the sheet holds, and no more.
#include "support.h"

#include <SDL3/SDL.h>

#define VALUES SCORE VARIABLE("2", "name = 'open'\nvalue = false") VARIABLE("3", "name = 'label'\nvalue = ''")

static void was_said(spfx_world *world, const void *args, void *result) {
  (void)world;
  (void)args;
  (void)result;
}

TEST(sentences_keep_the_brackets_of_the_code) {
  static const struct {
    const char *first, *second, *sentence;
  } cases[] = {
      {"op = 'test'\nvalue = 'score == 0 or open'", "op = 'test'\nvalue = 'open'",
       "If (score == 0 or open) and open is true: add 1 to score."},
      {"op = 'test'\nnot = true\nvalue = 'score == 5 or score == 0'", NULL,
       "If it isn't true that (score == 5 or score == 0): add 1 to score."},
      {"op = 'test'\nnot = true\nvalue = 'score == 5'", NULL,
       "If it isn't true that (score == 5): add 1 to score."},
      {"op = 'test'\nvalue = 'score == 5 or score == 0'", NULL,
       "If score == 5 or score == 0: add 1 to score."},
      {"op = 'compare'\nleft = 'open or score == 1'\nis = '=='\nright = 'open'", NULL,
       "If (open or score == 1) is open: add 1 to score."},
  };
  bench *b = bench_open();
  for (int i = 0; i < BAS_COUNT(cases); i++) {
    char *body;
    SDL_asprintf(&body,
                 VALUES ROW("") DO("1", "op = 'add'\ntarget = 'score'\nvalue = 1") IF("1", "%s") "%s%s%s",
                 cases[i].first, cases[i].second ? "[if.222222222c02]\nparent = '" ROW_ID "'\n" : "",
                 cases[i].second ? cases[i].second : "", cases[i].second ? "\n" : "");
    CHECK(bench_compile(b, body));
    CHECK_STR(bench_sentence(b, ROW_ID), cases[i].sentence);
    SDL_free(body);
  }
  bench_close(b);
}

TEST(a_typed_text_stays_what_it_is) {
  bench *b = bench_open();
  const spfx_field_info words = {.name = "words", .kind = SPFX_KIND_STRING, .size = 64};
  const spfx_function_info said = {.name = "was_said",
                                   .size = 64,
                                   .param_count = 1,
                                   .params = &words,
                                   .result = SPFX_KIND_BOOL,
                                   .call = was_said};
  CHECK(spfx_registry_add(b->registry, &(spfx_schema){.functions = &said, .function_count = 1}));
  // The "isn't" goes into the phrase, not into what was typed.
  CHECK(bench_compile(b, VALUES ROW("") IF("1", "op = 'was_said'\nnot = true\nwords = 'the door is open'")));
  CHECK_STR(bench_sentence(b, "222222222c01"), "It isn't true that the door is open was said");
  // A quote can't end the text it stands in.
  CHECK(bench_compile(b, VALUES ROW("") DO("1", "op = 'log'\ntext = 'hi\" to the log, then write \"bye'")));
  CHECK_STR(bench_sentence(b, "222222222a01"),
            "Write \xe2\x80\x9chi\" to the log, then write \"bye\xe2\x80\x9d to the log");
  CHECK(b->luau && strstr(b->luau, "write \"hi\\\" to the log, then write \\\"bye\" to the log\n"));
  CHECK(bench_compile(b, VALUES ROW("") DO("1", "op = 'log'\ntext = \"a\xe2\x80\x9d b\"")));
  CHECK_STR(bench_sentence(b, "222222222a01"), "Write \xe2\x80\x9c"
                                               "a\\\xe2\x80\x9d b\xe2\x80\x9d to the log");
  bench_close(b);
}

// A mark that turns the direction of writing would let a line be read as something it isn't.
TEST(direction_marks_are_written_as_escapes) {
  static const char *const marks[] = {"\xe2\x80\xae", "\xe2\x81\xa6", "\xe2\x80\x8f", "\xe2\x80\xa8"};
  static const char *const escapes[] = {"\\u{202e}", "\\u{2066}", "\\u{200f}", "\\u{2028}"};
  bench *b = bench_open();
  for (int i = 0; i < BAS_COUNT(marks); i++) {
    char *body, want[64];
    SDL_asprintf(&body,
                 VALUES ROW("") DO("1", "op = 'log'\ntext = 'a%sb'")
                     DO("2", "op = 'set'\ntarget = 'label'\nvalue = '\"%s{score}\"'"),
                 marks[i], marks[i]);
    snprintf(want, sizeof(want), "print(\"a%sb\")", escapes[i]);
    EXPECT_CODE(b, body, want);
    CHECK(b->luau && !strstr(b->luau, marks[i]));
    CHECK(!strstr(bench_sentence(b, ROW_ID), marks[i]));
    SDL_free(body);
  }
  bench_close(b);
}

TEST(bytes_that_are_no_text_are_refused_where_they_are) {
  bench *b = bench_open();
  EXPECT_ERROR(b, VALUES ROW("") DO("1", "op = 'set'\ntarget = 'label'\nvalue = '\"\\xff\\xfe\"'"),
               "222222222a01", "that aren't text", NULL);
  EXPECT_ERROR(b, VALUES ROW("") DO("1", "op = 'log'\ntext = '{score} {\"\\xc3\"}'"), "222222222a01",
               "that aren't text", NULL);
  const char *sentence = bench_sentence(b, "222222222a01");
  CHECK(bas_utf8_valid(bas_str(sentence)));
  bench_close(b);
}
