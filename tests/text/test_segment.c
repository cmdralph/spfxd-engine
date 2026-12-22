#include "text_util.h"

#define NEXT(text, at) ((int)txt_grapheme_next(SPFX_STR(text), at))
#define PREV(text, at) ((int)txt_grapheme_prev(SPFX_STR(text), at))

TEST(graphemes_step_over_whole_characters) {
  CHECK_INT(NEXT("abc", 0), 1);
  CHECK_INT(NEXT("abc", 3), 3);
  CHECK_INT(NEXT("abc", 99), 3);
  CHECK_INT(PREV("abc", 0), 0);
  CHECK_INT(PREV("abc", 99), 2);
  // e with a combining accent, then a two-byte letter.
  CHECK_INT(NEXT("e\u0301\u00f1x", 0), 3);
  CHECK_INT(NEXT("e\u0301\u00f1x", 3), 5);
  CHECK_INT(PREV("e\u0301\u00f1x", 5), 3);
  CHECK_INT(PREV("e\u0301\u00f1x", 3), 0);
  // From the middle of a grapheme.
  CHECK_INT(NEXT("e\u0301x", 1), 3);
  CHECK_INT(PREV("e\u0301x", 2), 0);
  CHECK_INT(NEXT("a\r\nb", 1), 3);
  CHECK_INT(PREV("a\r\nb", 3), 1);
}

TEST(graphemes_keep_emoji_flags_and_conjuncts_together) {
  // A family of three joined people, 18 bytes.
  CHECK_INT(NEXT("\U0001F468\u200D\U0001F469\u200D\U0001F467!", 0), 18);
  CHECK_INT(PREV("\U0001F468\u200D\U0001F469\u200D\U0001F467!", 18), 0);
  // Two flags of two letters each: the pairs count from the start, also when asked from the end.
  CHECK_INT(PREV("\U0001F1E9\U0001F1EA\U0001F1EB\U0001F1F7", 16), 8);
  CHECK_INT(PREV("\U0001F1E9\U0001F1EA\U0001F1EB\U0001F1F7", 8), 0);
  CHECK_INT(NEXT("\u0915\u094D\u0937x", 0), 9); // Devanagari ksha.
}

TEST(graphemes_take_broken_bytes_one_at_a_time) {
  CHECK_INT(NEXT("\xff\xfe"
                 "a",
                 0),
            1);
  CHECK_INT(NEXT("\xff\xfe"
                 "a",
                 1),
            2);
  CHECK_INT(NEXT("a\xe3\x81", 1), 2); // A character that breaks off.
  CHECK_INT(PREV("a\xe3\x81", 3), 2);
}

TEST(graphemes_split_endless_clusters_the_same_way_from_every_side) {
  // An attacker can stack marks without end. 300 two-byte accents after one letter.
  char text[1 + 2 * 300];
  text[0] = 'o';
  for (int i = 0; i < 300; i++) memcpy(text + 1 + 2 * i, "\u0301", 2);
  spfx_str s = {text, sizeof(text)};
  size_t ends[16];
  int count = 0;
  for (size_t at = 0; at < s.len && count < 16; count++) at = ends[count] = txt_grapheme_next(s, at);
  CHECK_INT(count, 5); // 301 code points, at most 64 each.
  CHECK_INT(ends[0], 1 + 2 * 63);
  for (int i = count - 1; i > 0; i--) CHECK_INT(txt_grapheme_prev(s, ends[i]), ends[i - 1]);
  CHECK_INT(txt_grapheme_prev(s, ends[0]), 0);
}

TEST(words_are_found_around_an_offset) {
  spfx_str text = SPFX_STR("Don't  stop, 3.14!");
  struct {
    size_t at, start, end;
  } cases[] = {{0, 0, 5},  {3, 0, 5},    {5, 5, 7},    {6, 5, 7},
               {8, 7, 11}, {11, 11, 12}, {14, 13, 17}, {18, 17, 18}};
  for (int i = 0; i < BAS_COUNT(cases); i++) {
    size_t start, end;
    txt_word_at(text, cases[i].at, &start, &end);
    CHECK_INT(start, cases[i].start);
    CHECK_INT(end, cases[i].end);
  }
  size_t start = 9, end = 9;
  txt_word_at((spfx_str){0}, 5, &start, &end);
  CHECK_INT(start + end, 0);
}

TEST(words_in_long_text_need_no_spaces_nearby) {
  static char text[20000];
  memset(text, 'a', sizeof(text));
  size_t start, end;
  txt_word_at((spfx_str){text, sizeof(text)}, 10000, &start, &end);
  CHECK(start <= 10000 && end > 10000 && end <= sizeof(text));
  text[9990] = ' ';
  txt_word_at((spfx_str){text, sizeof(text)}, 10000, &start, &end);
  CHECK_INT(start, 9991);
}

TEST(cutting_to_a_size_never_splits_a_grapheme) {
  CHECK_INT(txt_fit_bytes(SPFX_STR("ab"), 9), 2);
  CHECK_INT(txt_fit_bytes(SPFX_STR("abc"), 2), 2);
  CHECK_INT(txt_fit_bytes(SPFX_STR("ae\u0301"), 2), 1);
  CHECK_INT(txt_fit_bytes(SPFX_STR("ae\u0301"), 3), 1);
  CHECK_INT(txt_fit_bytes(SPFX_STR("ae\u0301"), 4), 4);
  CHECK_INT(txt_fit_bytes(SPFX_STR("\u00e9"), 1), 0);
}
