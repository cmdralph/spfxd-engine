#include "base/base.h"
#include "test.h"

TEST(utf8_round_trips_every_code_point) {
  for (uint32_t cp = 1; cp <= 0x10ffff; cp++) {
    if (cp >= 0xd800 && cp <= 0xdfff) continue;
    char bytes[4];
    spfx_str s = {bytes, (size_t)bas_utf8_encode(cp, bytes)};
    size_t at = 0;
    uint32_t back = bas_utf8_next(s, &at);
    if (back != cp || at != s.len) {
      test_fail(__FILE__, __LINE__, "U+%04X came back as U+%04X", cp, back);
      return;
    }
  }
}

TEST(utf8_rejects_broken_text) {
  static const char *const broken[] = {"\x80",         "\xc0\x80",         "\xc1\xbf",         "\xe0\x80\x80",
                                       "\xed\xa0\x80", "\xf0\x80\x80\x80", "\xf4\x90\x80\x80", "\xff",
                                       "a\xe2\x82"};
  for (int i = 0; i < BAS_COUNT(broken); i++) {
    spfx_str s = bas_str(broken[i]);
    CHECK(!bas_utf8_valid(s));
    bool replaced = false;
    for (size_t at = 0, steps = 0; at < s.len; steps++) {
      replaced |= bas_utf8_next(s, &at) == 0xfffd;
      CHECK(steps < s.len);
      if (steps >= s.len) break;
    }
    CHECK(replaced);
  }
  CHECK(bas_utf8_valid(SPFX_STR("日本語 العربية 🎮")));
  CHECK_INT(bas_utf8_encode(0xd800, (char[4]){0}), 3);
}

TEST(hash_is_fixed_and_spreads) {
  // Saved files and caches depend on these never changing.
  CHECK(bas_hash("", 0, 0) != bas_hash("", 0, 1));
  CHECK(bas_hash("coin", 4, 0) == bas_hash("coin", 4, 0));
  CHECK(bas_hash("coin", 4, 0) != bas_hash("coim", 4, 0));
  CHECK(bas_hash("a\0", 2, 0) != bas_hash("a", 1, 0));
  int buckets[256] = {0};
  for (uint64_t i = 0; i < 25600; i++) buckets[bas_hash(&i, sizeof(i), 0) & 255]++;
  for (int i = 0; i < 256; i++) CHECK(buckets[i] > 50 && buckets[i] < 150);
}

static void keep_message(void *user, const spfx_diag *d) {
  snprintf(user, 64, "%s|%s", d->code, d->message);
}

static void keep_whole(void *user, const spfx_diag *d) {
  snprintf(user, 2048, "%s", d->message);
}

// A name of three-byte characters, shifted so that the cut falls at each place within one.
TEST(a_long_message_is_cut_between_characters) {
  static char name[3 * 500 + 1], got[2048];
  for (int i = 0; i < 500; i++) memcpy(name + 3 * i, "\u65E5", 3);
  for (int pad = 0; pad < 4; pad++) {
    bas_report((spfx_diag_sink){keep_whole, got}, (spfx_diag){0}, "%.*s%s", pad, "abc", name);
    CHECK(bas_utf8_valid(bas_str(got)));
    size_t length = strlen(got);
    CHECK(length > 1019 && length <= 1023);
    CHECK_INT((length - (size_t)pad) % 3, 0);
  }
  // Text that ends exactly at the limit keeps its last character.
  bas_report((spfx_diag_sink){keep_whole, got}, (spfx_diag){0}, "%.*s", 1023, name);
  CHECK_INT(strlen(got), 1023);
  // Bytes that were never UTF-8 are passed on as they are.
  static char bytes[1101];
  memset(bytes, 0x80, 1100);
  bas_report((spfx_diag_sink){keep_whole, got}, (spfx_diag){0}, "%s", bytes);
  CHECK(strlen(got) >= 1019);
}

TEST(report_formats_and_delivers) {
  char got[64] = "";
  bas_report((spfx_diag_sink){keep_message, got}, (spfx_diag){.code = "test.code"}, "%d enemies", 3);
  CHECK_STR(got, "test.code|3 enemies");
}
