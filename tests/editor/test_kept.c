// What the editor remembers between two starts, as text.
#include "look/look.h"
#include "test.h"

#include <locale.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static look_kept all_set(void) {
  look_kept kept = {.way = LOOK_BENCH,
                    .shade = LOOK_DARK,
                    .strip = 180.25f,
                    .card_moved = true,
                    .card_at = {-12.5f, 40},
                    .outline_pinned = true,
                    .card_pinned = true};
  for (int way = 0; way < LOOK_WAYS; way++)
    for (int i = 0; i < 2; i++) kept.side[way][i] = 100 + (float)way * 10 + (float)i + 0.5f;
  return kept;
}

static void same(const look_kept *a, const look_kept *b) {
  CHECK_INT(a->way, b->way);
  CHECK_INT(a->shade, b->shade);
  for (int way = 0; way < LOOK_WAYS; way++)
    for (int i = 0; i < 2; i++) CHECK_NEAR(a->side[way][i], b->side[way][i], 0.005);
  CHECK_NEAR(a->strip, b->strip, 0.005);
  CHECK(a->card_moved == b->card_moved);
  CHECK(a->outline_pinned == b->outline_pinned && a->card_pinned == b->card_pinned);
  CHECK_NEAR(a->card_at.x, b->card_at.x, 0.005);
  CHECK_NEAR(a->card_at.y, b->card_at.y, 0.005);
}

TEST(everything_kept_reads_back) {
  look_kept kept = all_set(), read;
  char text[1024];
  size_t length = look_kept_write(&kept, text, sizeof(text));
  CHECK_INT(length, strlen(text));
  CHECK(strstr(text, "way = bench\n") != NULL);
  CHECK(strstr(text, "card.x = -12.50\n") != NULL);
  CHECK(look_kept_read(text, &read));
  same(&read, &kept);
  // Cut to the room there is, and the whole length told.
  char small[8];
  CHECK_INT(look_kept_write(&kept, small, sizeof(small)), length);
  CHECK_STR(small, "way = b");
  CHECK_INT(look_kept_write(&kept, NULL, 0), length);
}

TEST(damaged_lines_and_unknown_keys_are_skipped) {
  look_kept read;
  CHECK(look_kept_read("way = pages\r\n"
                       "  shade=light  \n"
                       "from.later = 3\n"
                       "bench.side.1 = 12px\n"
                       "bench.side.2 = 300\n"
                       "problems.height = 1,5\n"
                       "card.x = 99999999\n"
                       "card.y = .5\n"
                       "card.moved = yes\n"
                       "outline.pinned = 1\n"
                       "no equals sign\n"
                       "= 4\n"
                       "way = sideways",
                       &read));
  look_kept expected = {.way = LOOK_PAGES, .shade = LOOK_LIGHT, .side[LOOK_BENCH] = {0, 300}};
  same(&read, &expected);
  static const char *const nothing[] = {"", "\n\n", "way", "way =", "\xff\xfe = \x01", "Way = bench", NULL};
  for (int i = 0; i < 7; i++) {
    read = all_set();
    CHECK(!look_kept_read(nothing[i], &read));
    look_kept zero = {0};
    same(&read, &zero);
  }
}

TEST(numbers_do_not_follow_the_locale) {
  const char *was = setlocale(LC_NUMERIC, NULL);
  char before[64];
  snprintf(before, sizeof(before), "%s", was ? was : "C");
  if (!setlocale(LC_NUMERIC, "de_DE.UTF-8")) setlocale(LC_NUMERIC, "de_DE"); // Where there is one.
  look_kept kept = {.strip = 1.5f}, read;
  char text[1024];
  look_kept_write(&kept, text, sizeof(text));
  CHECK(strstr(text, "problems.height = 1.50\n") != NULL);
  CHECK(look_kept_read(text, &read));
  CHECK_NEAR(read.strip, 1.5, 0.001);
  setlocale(LC_NUMERIC, before);
}

TEST(what_is_no_length_has_no_line) {
  look_kept kept = {.strip = NAN, .card_at = {INFINITY, 1e9f}};
  char text[1024];
  look_kept_write(&kept, text, sizeof(text));
  CHECK(!strstr(text, "problems.height"));
  CHECK(!strstr(text, "card.x"));
  CHECK(!strstr(text, "card.y"));
}

// Rounded to what a float can hold, seven digits may become eight, which are never written.
TEST(what_is_read_can_be_written_again) {
  static const char *const values[] = {"9999999.9999999", "-9999999.9999999", "8388607.5", "-0.0000001"};
  for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); i++) {
    char line[64], first[1024], second[1024];
    snprintf(line, sizeof(line), "card.x = %s\n", values[i]);
    look_kept read;
    CHECK(look_kept_read(line, &read) == (i > 1));
    look_kept_write(&read, first, sizeof(first));
    look_kept_read(first, &read);
    look_kept_write(&read, second, sizeof(second));
    CHECK_STR(second, first);
  }
}

TEST(the_window_size_stands_beside_the_rest) {
  look_kept kept = all_set(), read;
  char text[1024];
  size_t length = look_kept_write(&kept, text, sizeof(text));
  CHECK(look_window_write(1200, 800, text + length, sizeof(text) - length) > 0);
  int width = 1, height = 2;
  CHECK(look_window_read(text, &width, &height));
  CHECK_INT(width, 1200);
  CHECK_INT(height, 800);
  CHECK(look_kept_read(text, &read));
  same(&read, &kept);
  static const char *const unusable[] = {"window.width = 1200\n", "window.width = 10\nwindow.height = 800\n",
                                         "window.width = 1200\nwindow.height = 99999\n", ""};
  for (int i = 0; i < 4; i++) {
    width = 1, height = 2;
    CHECK(!look_window_read(unusable[i], &width, &height));
    CHECK(width == 1 && height == 2);
  }
  CHECK_INT(look_window_write(0, 0, text, sizeof(text)), 0);
  CHECK_STR(text, "");
}
