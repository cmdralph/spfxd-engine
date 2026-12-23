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

// Saved files, caches and the ids of prefab instances depend on these never changing.
TEST(hash_values_never_change) {
  static const struct {
    size_t length;
    uint64_t plain, seeded;
  } bytes[] = {{0, 0x9b14954103357fb4, 0x5bd017a98f5637e3},  {1, 0x8e11796d8c1c86f4, 0x3b1d15622cb7d5fe},
               {8, 0x970130c8d5f4991c, 0x78e018437a1dfaff},  {9, 0x323cd0a3642dd29b, 0xdabbec05e77ac5a6},
               {16, 0x4f3a765821879abd, 0x658e609171d3fd08}, {17, 0x30f92449860c3ab1, 0x9c44ae69650e6c15},
               {40, 0x8f8af21d4ab02d1a, 0xfd4db6c095df9932}};
  const char *text = "abcdefghijklmnopqrstuvwxyz0123456789ABCD";
  for (int i = 0; i < BAS_COUNT(bytes); i++) {
    CHECK(bas_hash(text, bytes[i].length, 0) == bytes[i].plain);
    CHECK(bas_hash(text, bytes[i].length, 7) == bytes[i].seeded);
  }
  CHECK(bas_hash_u64(0) == 0xc9d874ca57d9e055);
  CHECK(bas_hash_u64(1) == 0xf2f37271ad33e225);
  CHECK(bas_hash_u64(0x0123456789abcdef) == 0x858cb4977a9c18ec);
  CHECK(bas_hash_u64(UINT64_MAX) == 0x8e1a4acd601c1d69);
}

TEST(hash_spreads) {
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
