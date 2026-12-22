// IDs and references as text.
#include "document/model.h"
#include "test.h"

TEST(id_text_round_trips) {
  static const char *const good[] = {"25b9ee0zbgj0", "000000000001", "9zzzzzzzzzzz", "2f5kznwj47ta"};
  for (int i = 0; i < BAS_COUNT(good); i++) {
    char text[SPFX_ID_TEXT_SIZE];
    spfx_id id = spfx_id_parse(good[i]);
    CHECK(id.value != 0);
    spfx_id_format(id, text);
    CHECK_STR(text, good[i]);
  }
  CHECK_INT(spfx_id_parse("000000000001").value, 1);
  CHECK_INT(spfx_id_parse("9zzzzzzzzzzz").value, ((uint64_t)10 << 55) - 1);
}

TEST(id_refuses_everything_else) {
  static const char *const bad[] = {
      "",
      "25b9ee0zbgj",
      "25b9ee0zbgj00",
      "a5b9ee0zbgj0",
      "25b9ee0zbgi0",
      "25b9ee0zbgl0",
      "25b9ee0zbgo0",
      "25b9ee0zbgu0",
      "25B9ee0zbgj0",
      " 5b9ee0zbgj0",
      "25b9ee0zbgj ",
      "000000000000",
      "25b9ee0zbg\xc3\xa9",
  };
  for (int i = 0; i < BAS_COUNT(bad); i++) CHECK_INT(spfx_id_parse(bad[i]).value, 0);
  CHECK_INT(spfx_id_parse(NULL).value, 0);
  char text[SPFX_ID_TEXT_SIZE] = "x";
  spfx_id_format((spfx_id){0}, text);
  CHECK_STR(text, "");
  spfx_id_format(SPFX_DOC_FIRST, text);
  CHECK_STR(text, "");
}

TEST(id_folds_any_bits_into_the_range) {
  CHECK_INT(doc_id_fold(0).value, 1);
  CHECK_INT(doc_id_fold((uint64_t)10 << 55).value, 1);
  uint64_t bits = 7;
  for (int i = 0; i < 1000; i++) {
    char text[SPFX_ID_TEXT_SIZE];
    bits = bas_hash_u64(bits);
    spfx_id id = doc_id_fold(bits);
    spfx_id_format(id, text);
    CHECK_INT(spfx_id_parse(text).value, id.value);
  }
}

// These values are stored in cooked files and saved games, so a change here breaks projects.
TEST(id_derive_is_stable) {
  spfx_id scene = spfx_id_parse("2f5kznwj47ta"), player = spfx_id_parse("25b9ee0zbgj0");
  char text[SPFX_ID_TEXT_SIZE];
  spfx_id_format(spfx_id_derive(scene, player), text);
  CHECK_STR(text, "06cbge6mh3tc");
  spfx_id_format(spfx_id_derive_name(scene, "mesh/Body"), text);
  CHECK_STR(text, "5kbv58y8d3fm");
  CHECK(spfx_id_derive(scene, player).value != spfx_id_derive(player, scene).value);
  CHECK(spfx_id_derive_name(scene, "a").value != spfx_id_derive_name(scene, "b").value);
  CHECK(spfx_id_derive_name(scene, "a").value != spfx_id_derive_name(player, "a").value);
}

TEST(id_is_found_in_scripts) {
  const uint64_t id = spfx_id_parse("5th82f7ag3bc").value;
  CHECK_INT(doc_id_in_script(SPFX_STR("-- spfx:id 5th82f7ag3bc\n--!strict\n")).value, id);
  CHECK_INT(doc_id_in_script(SPFX_STR("//  spfx:id 5th82f7ag3bc  \r\nfloat x;")).value, id);
  CHECK_INT(doc_id_in_script(SPFX_STR("--!strict\n-- spfx:id 5th82f7ag3bc")).value, id);
  CHECK_INT(doc_id_in_script(SPFX_STR("\xef\xbb\xbf-- spfx:id 5th82f7ag3bc\n")).value, id);
  CHECK_INT(doc_id_in_script(SPFX_STR("local x = 1\n-- spfx:id 5th82f7ag3bc\n")).value, 0);
  CHECK_INT(doc_id_in_script(SPFX_STR("-- spfx:id 5th82f7ag3\n")).value, 0);
  CHECK_INT(doc_id_in_script(SPFX_STR("-- spfx:id 5th82f7ag3bc extra\n")).value, 0);
  CHECK_INT(doc_id_in_script(SPFX_STR("")).value, 0);
}

static void check_ref(const char *text, uint32_t depth, const char *part, const char *hint) {
  spfx_ref ref;
  char again[256];
  CHECK(spfx_ref_parse(text, &ref));
  CHECK_INT(ref.depth, depth);
  CHECK_STR(ref.part, part);
  CHECK_INT(spfx_ref_format(&ref, hint, again, sizeof(again)), strlen(text));
  CHECK_STR(again, text);
}

TEST(ref_forms_round_trip) {
  check_ref("@7e6szaeavsnt art/hero.png", 0, "", "art/hero.png");
  check_ref("@7e6szaeavsnt", 0, "", NULL);
  check_ref("@1h15g5e4g7x0:mesh/Body models/knight.glb", 0, "mesh/Body", "models/knight.glb");
  check_ref("#25b9ee0zbgj0 Player", 1, "", "Player");
  check_ref("@2f5kznwj47ta#25b9ee0zbgj0 Big player", 1, "", "Big player");
  check_ref("#096q14dr9gpq/2penecfseczp Glow", 2, "", "Glow");
  check_ref("@2f5kznwj47ta#096q14dr9gpq/2penecfseczp:a.b-c_d", 2, "a.b-c_d", NULL);
  spfx_ref ref;
  CHECK(spfx_ref_parse("@2f5kznwj47ta#25b9ee0zbgj0 Player", &ref));
  CHECK_INT(ref.asset.value, spfx_id_parse("2f5kznwj47ta").value);
  CHECK_INT(ref.object[0].value, spfx_id_parse("25b9ee0zbgj0").value);
}

TEST(ref_refuses_everything_else) {
  static const char *const bad[] = {
      "",
      "Player",
      "@",
      "#",
      "@7e6szaeavsn",
      "@7e6szaeavsntx",
      "@7e6szaeavsnt:",
      "@7e6szaeavsnt:a\"b",
      "@7e6szaeavsnt#",
      "#25b9ee0zbgj0/",
      "#25b9ee0zbgj0:part",
      " @7e6szaeavsnt",
      "@7e6szaeavsnt\tx",
      "@7e6szaeavsnt:0123456789012345678901234567890123456789012345678901234567890123",
      // One object deeper than a reference goes.
      "#25b9ee0zbgj0/25b9ee0zbgj0/25b9ee0zbgj0/25b9ee0zbgj0/25b9ee0zbgj0/25b9ee0zbgj0/25b9ee0zbgj0/"
      "25b9ee0zbgj0/"
      "25b9ee0zbgj0",
  };
  for (int i = 0; i < BAS_COUNT(bad); i++) {
    spfx_ref ref = {.depth = 9};
    CHECK(!spfx_ref_parse(bad[i], &ref));
    CHECK_INT(ref.depth, 0);
  }
}

TEST(ref_format_truncates_like_snprintf) {
  spfx_ref ref;
  char text[8];
  CHECK(spfx_ref_parse("#25b9ee0zbgj0", &ref));
  CHECK_INT(spfx_ref_format(&ref, "Player", text, sizeof(text)), 20);
  CHECK_STR(text, "#25b9ee");
  CHECK_INT(spfx_ref_format(&(spfx_ref){0}, "Player", text, sizeof(text)), 0);
  CHECK_STR(text, "");
}
