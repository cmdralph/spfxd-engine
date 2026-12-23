// Text and bytes agree both ways, and text that doesn't fit changes nothing.
#include "support.h"

#define VALUES(...) (const spfx_value_info[]){__VA_ARGS__}

static const spfx_value_info colors[] = {{.name = "red", .value = 0}, {.name = "green", .value = 1}};

// The text reads into bytes that write the same text.
static void round_trip(spfx_field_info info, const char *text, const char *canonical) {
  unsigned char value[64] = {0};
  spfx_property property = {.info = &info};
  if (!spfx_property_parse(&property, text, value)) {
    test_fail(__FILE__, __LINE__, "%s was refused", text);
    return;
  }
  char out[128];
  size_t length = spfx_property_format(&property, value, out, sizeof(out));
  CHECK_STR(out, canonical);
  CHECK_INT(length, strlen(canonical));
  unsigned char again[64] = {0};
  CHECK(spfx_property_parse(&property, out, again));
  CHECK(!memcmp(value, again, ins_field_bytes(&info)));
}

static void refused(spfx_field_info info, const char *text) {
  unsigned char value[64], before[64];
  memset(value, 0x5a, sizeof(value));
  memcpy(before, value, sizeof(value));
  spfx_property property = {.info = &info};
  if (spfx_property_parse(&property, text, value)) test_fail(__FILE__, __LINE__, "%s was taken", text);
  CHECK(!memcmp(value, before, sizeof(value)));
}

#define KIND(of, bytes) ((spfx_field_info){.name = "x", .kind = of, .size = bytes})

TEST(every_kind_reads_back_as_the_shortest_text) {
  round_trip(KIND(SPFX_KIND_BOOL, 1), "true", "true");
  round_trip(KIND(SPFX_KIND_BOOL, 1), "false", "false");
  round_trip(KIND(SPFX_KIND_I32, 4), "-2147483648", "-2147483648");
  round_trip(KIND(SPFX_KIND_U32, 4), "4294967295", "4294967295");
  round_trip(KIND(SPFX_KIND_F32, 4), "0.10000000149", "0.1");
  round_trip(KIND(SPFX_KIND_F32, 4), "3", "3.0");
  round_trip(KIND(SPFX_KIND_F64, 8), "0.30000000000000004", "0.30000000000000004");
  round_trip(KIND(SPFX_KIND_F64, 8), "16777217", "16777217.0");
  round_trip(KIND(SPFX_KIND_VEC2, 8), "[1, -2.5]", "[1.0, -2.5]");
  round_trip(KIND(SPFX_KIND_VEC3, 12), "[1,2,3e0]", "[1.0, 2.0, 3.0]");
  round_trip(KIND(SPFX_KIND_RECT, 16), "[0, 0, 16, 16]", "[0.0, 0.0, 16.0, 16.0]");
  round_trip(KIND(SPFX_KIND_COLOR, 16), "\"#FF8800\"", "\"#ff8800\"");
  round_trip(KIND(SPFX_KIND_COLOR, 16), "\"#ff880080\"", "\"#ff880080\"");
  round_trip(KIND(SPFX_KIND_STRING, 16), "'say \"hi\"'", "\"say \\\"hi\\\"\"");
  round_trip(KIND(SPFX_KIND_STRING, 16), "\"\"", "\"\"");
  spfx_field_info choice = KIND(SPFX_KIND_ENUM, 1);
  choice.values = colors;
  choice.value_count = 2;
  round_trip(choice, "\"green\"", "\"green\"");
  choice.size = 4;
  round_trip(choice, "\"red\"", "\"red\"");
  round_trip(KIND(SPFX_KIND_ENTITY, 8), "\"\"", "\"\"");
  round_trip(KIND(SPFX_KIND_ENTITY, 8), "\"live:00000001000000ff\"", "\"live:00000001000000ff\"");
  round_trip(KIND(SPFX_KIND_ASSET, 8), "\"\"", "\"\"");
  round_trip(KIND(SPFX_KIND_ASSET, 8), "\"@7e6szaeavsnt art/hero.png\"", "\"@7e6szaeavsnt\"");
  spfx_field_info list = KIND(SPFX_KIND_F32, 4);
  list.count = 3;
  round_trip(list, "[1, 2, 3]", "[1.0, 2.0, 3.0]");
  spfx_field_info vectors = KIND(SPFX_KIND_VEC2, 8);
  vectors.count = 2;
  round_trip(vectors, "[[1, 2], [3, 4]]", "[[1.0, 2.0], [3.0, 4.0]]");
}

TEST(text_that_does_not_fit_changes_nothing) {
  refused(KIND(SPFX_KIND_BOOL, 1), "1");
  refused(KIND(SPFX_KIND_I32, 4), "2147483648");
  refused(KIND(SPFX_KIND_I32, 4), "1.5");
  refused(KIND(SPFX_KIND_U32, 4), "-1");
  refused(KIND(SPFX_KIND_F32, 4), "1e39");
  refused(KIND(SPFX_KIND_F32, 4), "nan");
  refused(KIND(SPFX_KIND_F64, 8), "inf");
  refused(KIND(SPFX_KIND_VEC2, 8), "[1, 2, 3]");
  refused(KIND(SPFX_KIND_VEC3, 12), "[1, 2, \"3\"]");
  refused(KIND(SPFX_KIND_COLOR, 16), "\"#ff88\"");
  refused(KIND(SPFX_KIND_COLOR, 16), "\"#gggggg\"");
  refused(KIND(SPFX_KIND_STRING, 4), "\"four\"");
  refused(KIND(SPFX_KIND_STRING, 16), "\"a\\u0000b\"");
  refused(KIND(SPFX_KIND_STRING, 16), "bare words");
  refused(KIND(SPFX_KIND_ENTITY, 8), "\"#25b9ee0zbgj0\""); // Needs a world.
  refused(KIND(SPFX_KIND_ENTITY, 8), "\"live:12\"");
  refused(KIND(SPFX_KIND_ASSET, 8), "\"art/hero.png\"");
  refused(KIND(SPFX_KIND_ASSET, 8), "\"#25b9ee0zbgj0\"");
  spfx_field_info choice = KIND(SPFX_KIND_ENUM, 1);
  choice.values = colors;
  choice.value_count = 2;
  refused(choice, "\"blue\"");
  refused(choice, "1");
  spfx_field_info list = KIND(SPFX_KIND_F32, 4);
  list.count = 2;
  refused(list, "[1, 2, 3]");
  refused(list, "[1, true]");
  refused(list, "5");
}

TEST(earlier_names_still_read_and_short_lists_keep_the_rest) {
  spfx_field_info choice = KIND(SPFX_KIND_ENUM, 4);
  choice.values = VALUES({.name = "bored", .was = (const char *const[]){"sleepy", NULL}, .value = 2});
  choice.value_count = 1;
  uint32_t mood = 0;
  char why[INS_WHY_SIZE];
  CHECK(ins_value_read(&choice, SPFX_STR("\"sleepy\""), NULL, &mood, why));
  CHECK_INT(mood, 2);

  spfx_field_info list = KIND(SPFX_KIND_I32, 4);
  list.count = 3;
  int32_t slots[3] = {7, 8, 9};
  CHECK(ins_value_read(&list, SPFX_STR("[1]"), NULL, slots, why));
  CHECK_INT(slots[0], 1);
  CHECK_INT(slots[2], 9);
  CHECK(!ins_value_read(&list, SPFX_STR("[1, 2, 3, 4]"), NULL, slots, why));
  CHECK(strstr(why, "no longer than"));
}

static bool part_asset(void *user, const spfx_ref *ref, spfx_id *out) {
  (void)user;
  *out = (spfx_id){ref->asset.value + 1};
  return ref->asset.value != 0;
}

static bool nobody(void *user, const spfx_ref *ref, spfx_entity *out) {
  (void)user;
  (void)ref;
  *out = (spfx_entity){0};
  return true;
}

TEST(references_go_through_the_caller_and_files_never_hold_handles) {
  spfx_field_info asset = KIND(SPFX_KIND_ASSET, 8), entity = KIND(SPFX_KIND_ENTITY, 8);
  ins_resolve files = {.asset = part_asset, .entity = nobody};
  spfx_id id = {0};
  spfx_entity target = {5};
  char why[INS_WHY_SIZE] = "";
  CHECK(ins_value_read(&asset, SPFX_STR("\"@0000000000z1:mesh/Body\""), &files, &id, why));
  CHECK_INT(id.value, spfx_id_parse("0000000000z1").value + 1);
  CHECK(ins_value_read(&asset, SPFX_STR("\"@0000000000z1:mesh/Body\""), NULL, &id, why));
  CHECK_INT(id.value, spfx_id_derive_name(spfx_id_parse("0000000000z1"), "mesh/Body").value);
  CHECK(ins_value_read(&entity, SPFX_STR("\"#25b9ee0zbgj0 Gate\""), &files, &target, why));
  CHECK_INT(target.id, 0);
  CHECK(!ins_value_read(&entity, SPFX_STR("\"live:0000000000000001\""), &files, &target, why));
}

TEST(what_no_file_can_hold_is_shown_and_cut_short_safely) {
  spfx_field_info info = KIND(SPFX_KIND_F32, 4), text = KIND(SPFX_KIND_STRING, 4);
  spfx_property property = {.info = &info};
  float value = NAN;
  char out[64];
  spfx_property_format(&property, &value, out, sizeof(out));
  CHECK_STR(out, "nan");
  // Not terminated, and not UTF-8: a C program can leave that behind.
  property.info = &text;
  spfx_property_format(&property, "a\xff" "bc", out, sizeof(out));
  CHECK_STR(out, "\"a\xef\xbf\xbd" "bc\"");
  // Like snprintf: the whole length, and what fits.
  CHECK_INT(spfx_property_format(&property, "abc", out, 3), 5);
  CHECK_STR(out, "\"a");
}
