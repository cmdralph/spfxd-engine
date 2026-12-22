// Values as TOML text: the canonical spelling, rules, comparing and reading.
#include "document/model.h"
#include "test.h"

#include <float.h>
#include <locale.h>
#include <stdlib.h>

static void check_float(float value, const char *expected) {
  doc_text text = {0};
  CHECK(doc_value_add_float(&text, value));
  CHECK_STR(text.ptr, expected);
  float again = 0;
  CHECK(doc_value_floats((spfx_str){text.ptr, text.len}, &again, 1));
  CHECK(again == value);
  doc_text_free(&text);
}

TEST(value_floats_are_the_shortest_that_read_back) {
  check_float(0.0f, "0.0");
  check_float(-0.0f, "0.0");
  check_float(1.0f, "1.0");
  check_float(-6.5f, "-6.5");
  check_float(0.1f, "0.1");
  check_float(2.25f, "2.25");
  check_float(1.0f / 3.0f, "0.33333334");
  check_float(3.14159274f, "3.1415927");
  check_float(16777216.0f, "16777216.0");
  check_float(100000000.0f, "100000000.0");
  check_float(1e9f, "1e9");
  check_float(1.5e10f, "1.5e10");
  check_float(0.0001f, "0.0001");
  check_float(0.00001f, "1e-5");
  check_float(1.25e-7f, "1.25e-7");
  check_float(FLT_MAX, "3.4028235e38");
  check_float(-FLT_MIN, "-1.1754944e-38");
  check_float(1e-45f, "1e-45");
  // A power of two whose nearest seven digits don't read back, though seven others do.
  check_float(0x1p-44f, "5.684342e-14");
  doc_text text = {0};
  CHECK(!doc_value_add_float(&text, INFINITY));
  CHECK(!doc_value_add_float(&text, NAN));
  CHECK(!doc_value_add_floats(&text, (float[]){1, NAN}, 2));
  CHECK_INT(text.len, 0);
}

TEST(value_every_kind_of_float_reads_back) {
  uint64_t random = 1;
  for (int i = 0; i < 20000; i++) {
    random = bas_hash_u64(random + (uint64_t)i);
    uint32_t bits = (uint32_t)random;
    float value, again = 0;
    memcpy(&value, &bits, sizeof(value));
    if (!isfinite(value)) continue;
    doc_text text = {0};
    CHECK(doc_value_add_float(&text, value));
    CHECK((float)strtod(text.ptr, NULL) == value);
    if (i % 16 == 0) CHECK(doc_value_floats((spfx_str){text.ptr, text.len}, &again, 1) && again == value);
    // The C library's shortest spelling may only be longer or equal.
    char print[32];
    int digits = 1;
    while (snprintf(print, sizeof(print), "%.*e", digits - 1, (double)value), strtof(print, NULL) != value)
      digits++;
    int ours = 0;
    bool leading = true;
    for (const char *c = text.ptr; *c && *c != 'e'; c++) {
      if (*c >= '1' && *c <= '9') leading = false;
      if (!leading && *c >= '0' && *c <= '9') ours++;
    }
    if (strchr(text.ptr, 'e')) CHECK(ours <= digits);
    doc_text_free(&text);
  }
}

TEST(value_floats_ignore_the_locale) {
  static const char *const names[] = {"de_DE.UTF-8", "de_DE", "fr_FR.UTF-8", "German"};
  for (int i = 0; i < BAS_COUNT(names); i++) {
    if (setlocale(LC_NUMERIC, names[i])) break;
  }
  check_float(2.25f, "2.25");
  check_float(1.25e-7f, "1.25e-7");
  setlocale(LC_NUMERIC, "C");
}

static void check_string(spfx_str value, const char *expected) {
  doc_text text = {0}, again = {0};
  doc_value_add_string(&text, value);
  CHECK_STR(text.ptr, expected);
  CHECK(doc_value_string((spfx_str){text.ptr, text.len}, &again));
  CHECK(bas_str_eq((spfx_str){again.ptr, again.len}, value));
  doc_text_free(&text);
  doc_text_free(&again);
}

TEST(value_strings_are_escaped) {
  check_string(SPFX_STR(""), "\"\"");
  check_string(SPFX_STR("Grüße 🎮"), "\"Grüße 🎮\"");
  check_string(SPFX_STR("a\"b\\c"), "\"a\\\"b\\\\c\"");
  check_string(SPFX_STR("\b\t\n\f\r"), "\"\\b\\t\\n\\f\\r\"");
  check_string(SPFX_STR("\x01\x1f\x7f"), "\"\\u0001\\u001f\\u007f\"");
  check_string(SPFX_STR("nul\0nul"), "\"nul\\u0000nul\"");
}

static void check_canonical(spfx_doc_field_type type, const char *value, const char *expected) {
  spfx_doc_field_rule rule = {.type = type};
  doc_text text = {0};
  char why[DOC_WHY_SIZE] = "";
  if (doc_value_canonical(&rule, bas_str(value), 0, "\n", &text, why))
    CHECK_STR(text.ptr, expected);
  else
    test_fail(__FILE__, __LINE__, "%s was refused: %s", value, why);
  CHECK(doc_value_equal(&rule, value, expected));
  doc_text_free(&text);
}

TEST(value_canonical_text) {
  check_canonical(SPFX_DOC_FIELD_BOOL, "true", "true");
  check_canonical(SPFX_DOC_FIELD_INT, "0x10", "16");
  check_canonical(SPFX_DOC_FIELD_INT, "+1_000", "1000");
  check_canonical(SPFX_DOC_FIELD_FLOAT, "5", "5.0");
  check_canonical(SPFX_DOC_FIELD_FLOAT, "0.10000000149", "0.1");
  check_canonical(SPFX_DOC_FIELD_FLOAT, "-0.0", "0.0");
  check_canonical(SPFX_DOC_FIELD_VEC3, "[ 1,2.50, # comment\n 3e0 ]", "[1.0, 2.5, 3.0]");
  check_canonical(SPFX_DOC_FIELD_COLOR, "\"#FF8800\"", "\"#ff8800\"");
  check_canonical(SPFX_DOC_FIELD_COLOR, "\"#ff8800FF\"", "\"#ff8800\"");
  check_canonical(SPFX_DOC_FIELD_COLOR, "\"#ff880080\"", "\"#ff880080\"");
  check_canonical(SPFX_DOC_FIELD_STRING, "'C:\\art'", "\"C:\\\\art\"");
  check_canonical(SPFX_DOC_FIELD_STRING, "\"\"\"\ntwo\nlines\"\"\"", "\"two\\nlines\"");
  check_canonical(SPFX_DOC_FIELD_LIST, "['a',1 , 2.50,true,[ ]]", "[\"a\", 1, 2.5, true, []]");
  check_canonical(SPFX_DOC_FIELD_LIST, "[3.141592653589793]", "[3.141592653589793]");
  check_canonical(SPFX_DOC_FIELD_LIST, "[{a=1,\"b c\"='x'}, {}]", "[{ a = 1, \"b c\" = \"x\" }, {}]");
  // What has no spelling of ours stays as it was written.
  check_canonical(SPFX_DOC_FIELD_LIST, "[1979-05-27,  inf]", "[1979-05-27,  inf]");
  check_canonical(SPFX_DOC_FIELD_ANY, "[ 1,2 ]", "[ 1,2 ]");
}

TEST(value_doubles_keep_every_digit) {
  check_canonical(SPFX_DOC_FIELD_DOUBLE, "16777217", "16777217.0");
  check_canonical(SPFX_DOC_FIELD_DOUBLE, "0.30000000000000004", "0.30000000000000004");
  check_canonical(SPFX_DOC_FIELD_DOUBLE, "0.1", "0.1");
  check_canonical(SPFX_DOC_FIELD_DOUBLE, "1e300", "1e300");
  check_canonical(SPFX_DOC_FIELD_DOUBLE, "-0.0", "0.0");
  // Equal means equal in 64 bits: a change too small for a float is still a change.
  spfx_doc_field_rule number = {.type = SPFX_DOC_FIELD_DOUBLE};
  CHECK(doc_value_equal(&number, "2", "2.0"));
  CHECK(!doc_value_equal(&number, "16777216.0", "16777217.0"));
  check_refused((spfx_doc_field_rule){SPFX_DOC_FIELD_DOUBLE}, "\"1\"", "a number");
  check_refused((spfx_doc_field_rule){SPFX_DOC_FIELD_DOUBLE}, "inf", "finite");
  check_refused((spfx_doc_field_rule){SPFX_DOC_FIELD_DOUBLE, .min = 0, .max = 0.5}, "0.75",
                "between 0 and 0.5");
}

TEST(value_long_lists_have_one_item_per_line) {
  spfx_doc_field_rule rule = {.type = SPFX_DOC_FIELD_LIST};
  const char *list = "[\"aaaaaaaaaaaaaaaaaaaa\", \"bbbbbbbbbbbbbbbbbbbb\", \"cccccccccccccccccccc\", "
                     "\"dddddddddddddddddddd\"]";
  size_t len = strlen(list); // 96 columns.
  doc_text text = {0};
  CHECK(doc_value_canonical(&rule, bas_str(list), DOC_LINE_WIDTH - len, "\n", &text, NULL));
  CHECK_STR(text.ptr, list);
  text.len = 0;
  CHECK(doc_value_canonical(&rule, bas_str(list), DOC_LINE_WIDTH - len + 1, "\r\n", &text, NULL));
  CHECK_STR(text.ptr, "[\r\n  \"aaaaaaaaaaaaaaaaaaaa\",\r\n  \"bbbbbbbbbbbbbbbbbbbb\",\r\n"
                      "  \"cccccccccccccccccccc\",\r\n  \"dddddddddddddddddddd\",\r\n]");
  CHECK(doc_value_equal(&rule, text.ptr, list));
  doc_text_free(&text);
}

static void check_refused(spfx_doc_field_rule rule, const char *value, const char *reason) {
  char why[DOC_WHY_SIZE] = "";
  doc_text text = {0};
  CHECK(!doc_value_canonical(&rule, bas_str(value), 0, "\n", &text, why));
  if (!strstr(why, reason))
    test_fail(__FILE__, __LINE__, "%s: \"%s\" doesn't say \"%s\"", value, why, reason);
  CHECK_INT(text.len, 0);
  doc_text_free(&text);
}

TEST(value_rules_refuse_with_a_reason) {
  check_refused((spfx_doc_field_rule){SPFX_DOC_FIELD_BOOL}, "1", "true or false");
  check_refused((spfx_doc_field_rule){SPFX_DOC_FIELD_INT}, "1.0", "whole number");
  check_refused((spfx_doc_field_rule){SPFX_DOC_FIELD_INT, .min = 1, .max = 8}, "9", "between 1 and 8");
  check_refused((spfx_doc_field_rule){SPFX_DOC_FIELD_FLOAT}, "\"1\"", "a number");
  check_refused((spfx_doc_field_rule){SPFX_DOC_FIELD_FLOAT}, "nan", "finite");
  check_refused((spfx_doc_field_rule){SPFX_DOC_FIELD_FLOAT}, "1e39", "finite");
  check_refused((spfx_doc_field_rule){SPFX_DOC_FIELD_FLOAT, .min = 0, .max = 0.5}, "0.75",
                "between 0 and 0.5");
  check_refused((spfx_doc_field_rule){SPFX_DOC_FIELD_VEC2}, "[1, 2, 3]", "2 numbers");
  check_refused((spfx_doc_field_rule){SPFX_DOC_FIELD_VEC3}, "[1, 2, \"3\"]", "3 numbers");
  check_refused((spfx_doc_field_rule){SPFX_DOC_FIELD_COLOR}, "\"#ff88\"", "color");
  check_refused((spfx_doc_field_rule){SPFX_DOC_FIELD_COLOR}, "\"#ff88zz\"", "color");
  check_refused((spfx_doc_field_rule){SPFX_DOC_FIELD_STRING}, "5", "quotes");
  check_refused((spfx_doc_field_rule){SPFX_DOC_FIELD_STRING}, "\"a\\u0000b\"", "number zero");
  check_refused((spfx_doc_field_rule){SPFX_DOC_FIELD_ENUM}, "sun", "quotes");
  check_refused((spfx_doc_field_rule){SPFX_DOC_FIELD_ASSET}, "\"#25b9ee0zbgj0\"", "asset");
  check_refused((spfx_doc_field_rule){SPFX_DOC_FIELD_ASSET}, "\"art/hero.png\"", "asset");
  check_refused((spfx_doc_field_rule){SPFX_DOC_FIELD_OBJECT}, "\"@7e6szaeavsnt\"", "object");
  check_refused((spfx_doc_field_rule){SPFX_DOC_FIELD_LIST}, "1", "list");
}

TEST(value_refuses_text_that_is_not_one_value) {
  static const char *const bad[] = {
      "",        " ",        "1 2",      "1 # comment",    " 1",         "1\n",        "\"a", "[1, 2",
      "[1 2]",   "[1,,2]",   "{a = }",   "{a = 1, a = 2}", "hello",      "tru",        "01",  "1__0",
      "\"\\q\"", "\"\xff\"", "1\nb = 2", "\"\"\"a",        "'''a''''''", "2020-13-01",
  };
  toml_result_t parsed;
  for (int i = 0; i < BAS_COUNT(bad); i++) {
    char why[DOC_WHY_SIZE] = "";
    if (doc_value_parse(bas_str(bad[i]), &parsed, why))
      test_fail(__FILE__, __LINE__, "%s was accepted", bad[i]);
    CHECK(why[0] != 0);
  }
}

static char *nested(char open, char close, int depth) {
  char *text = malloc((size_t)depth * 5 + 2);
  size_t len = 0;
  for (int i = 0; i < depth; i++) {
    if (open == '{' && i) text[len++] = 'a', text[len++] = '=';
    text[len++] = open;
  }
  for (int i = 0; i < depth; i++) text[len++] = close;
  text[len] = 0;
  return text;
}

static char *list_of(int count) {
  char *text = malloc((size_t)count * 2 + 3);
  size_t len = 0;
  text[len++] = '[';
  for (int i = 0; i < count; i++) text[len++] = '1', text[len++] = ',';
  text[len++] = ']';
  text[len] = 0;
  return text;
}

static char *table_of(int count) {
  char *text = malloc((size_t)count * 16 + 3);
  size_t len = 0;
  text[len++] = '{';
  for (int i = 0; i < count; i++) len += (size_t)snprintf(text + len, 16, "k%d=1,", i);
  text[len++] = '}';
  text[len] = 0;
  return text;
}

TEST(value_limits_are_exact) {
  const struct {
    char *text;
    const char *reason; // NULL: accepted.
  } cases[] = {
      {nested('[', ']', DOC_MAX_NESTING), NULL},
      {nested('[', ']', DOC_MAX_NESTING + 1), "30 deep"},
      {nested('{', '}', DOC_MAX_NESTING), NULL},
      {nested('{', '}', DOC_MAX_NESTING + 1), "30 deep"},
      {list_of(DOC_MAX_ITEMS), NULL},
      {list_of(DOC_MAX_ITEMS + 1), "16384 items"},
      {table_of(DOC_MAX_FIELDS), NULL},
      {table_of(DOC_MAX_FIELDS + 1), "1024 fields"},
  };
  for (int i = 0; i < BAS_COUNT(cases); i++) {
    toml_result_t parsed;
    char why[DOC_WHY_SIZE] = "";
    bool ok = doc_value_parse(bas_str(cases[i].text), &parsed, why);
    CHECK(ok == !cases[i].reason);
    if (ok)
      toml_free(parsed);
    else
      CHECK(cases[i].reason && strstr(why, cases[i].reason));
    free(cases[i].text);
  }
}

TEST(value_equality_is_about_meaning) {
  spfx_doc_field_rule number = {.type = SPFX_DOC_FIELD_FLOAT}, vector = {.type = SPFX_DOC_FIELD_VEC2};
  CHECK(doc_value_equal(&number, "5", "5.0"));
  CHECK(doc_value_equal(&number, "0.1", "0.10000000149"));
  CHECK(!doc_value_equal(&number, "0.1", "0.2"));
  CHECK(doc_value_equal(&vector, "[1,2]", "[ 1.0, 2.0 ]"));
  CHECK(!doc_value_equal(&vector, "[1, 2]", "[1, 2, 3]"));
  CHECK(!doc_value_equal(NULL, "5", "5.0"));
  CHECK(doc_value_equal(NULL, "0x10", "16"));
  CHECK(doc_value_equal(NULL, "\"@7e6szaeavsnt old.png\"", "'@7e6szaeavsnt new.png'"));
  CHECK(!doc_value_equal(NULL, "\"@7e6szaeavsnt a\"", "\"@1h15g5e4g7x0 a\""));
  CHECK(!doc_value_equal(NULL, "\"old name\"", "\"new name\""));
  CHECK(doc_value_equal(NULL, "{a = 1, b = 2}", "{b=2,a=1}"));
  CHECK(!doc_value_equal(NULL, "{a = 1}", "{b = 1}"));
  CHECK(!doc_value_equal(NULL, "2020-01-01", "2020-01-02"));
  CHECK(doc_value_equal(NULL, NULL, NULL));
  CHECK(!doc_value_equal(NULL, NULL, "1"));
  CHECK(!doc_value_equal(NULL, "[", "1"));
}

TEST(value_reads_leave_out_untouched_on_failure) {
  bool flag = true;
  int64_t whole = 7;
  float floats[3] = {7, 7, 7};
  CHECK(!doc_value_bool(SPFX_STR("0"), &flag) && flag);
  CHECK(!doc_value_int(SPFX_STR("1.5"), &whole) && whole == 7);
  CHECK(!doc_value_floats(SPFX_STR("[1, 2, 'x']"), floats, 3) && floats[0] == 7);
  CHECK(!doc_value_floats(SPFX_STR("[1, 2]"), floats, 3) && floats[0] == 7);
  CHECK(doc_value_bool(SPFX_STR("false"), &flag) && !flag);
  CHECK(doc_value_int(SPFX_STR("-9223372036854775808"), &whole) && whole == INT64_MIN);
  CHECK(doc_value_floats(SPFX_STR("[1, 2.5, -3e1]"), floats, 3) && floats[1] == 2.5f && floats[2] == -30);
}
