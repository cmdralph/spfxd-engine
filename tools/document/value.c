// Field values as TOML text: checking, comparing, and the one spelling the engine writes.
#include "document/scan.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static bool refuse(char *why, const char *text) {
  if (why) snprintf(why, DOC_WHY_SIZE, "%s", text);
  return false;
}

// ---- Parsing ----

bool doc_value_parse(spfx_str text, toml_result_t *out, char why[DOC_WHY_SIZE]) {
  // A whole script is one value, and escaping makes it up to six times as long.
  if (text.len > 6 * DOC_MAX_FILE + 2) return refuse(why, "it is too long");
  doc_scan scan;
  doc_scan_start(&scan, text.ptr, text.len);
  if (!doc_scan_value(&scan)) return refuse(why, scan.why);
  if (scan.at != scan.end) return refuse(why, "something unexpected follows the value");
  if (!bas_utf8_valid(text)) return refuse(why, "it is not valid UTF-8");
  doc_text line = {0};
  doc_text_add(&line, SPFX_STR("v="));
  doc_text_add(&line, text);
  toml_result_t parsed = toml_parse(line.ptr, (int)line.len);
  doc_text_free(&line);
  if (!parsed.ok) {
    // The line number tomlc17 puts in front would mean nothing here.
    const char *message = parsed.errmsg;
    if (message[0] == '(' && strstr(message, ") ")) message = strstr(message, ") ") + 2;
    refuse(why, message);
    toml_free(parsed);
    return false;
  }
  *out = parsed;
  return true;
}

toml_datum_t doc_value_of(const toml_result_t *parsed) {
  return parsed->toptab.u.tab.value[0];
}

static spfx_str str_of(toml_datum_t v) {
  return (spfx_str){v.u.str.ptr, (size_t)v.u.str.len};
}

static bool has_nul(spfx_str text) {
  return text.len && memchr(text.ptr, 0, text.len);
}

// ---- Numbers as text ----

// The shortest digits that read back to the same number, without trailing zeros, and the power of ten of the
// last one. Nothing here writes or reads a decimal point, which would depend on the locale.
static uint64_t shortest_digits(double value, bool single, int *power) {
  char text[64];
  int most = single ? 9 : 17;
  for (int count = 1;; count++) {
    snprintf(text, sizeof(text), "%.*e", count - 1, value);
    uint64_t digits = 0;
    const char *at = text;
    for (; *at != 'e'; at++) {
      if (*at >= '0' && *at <= '9') digits = digits * 10 + (uint64_t)(*at - '0');
    }
    *power = (int)strtol(at + 1, NULL, 10) - (count - 1);
    // Just above a power of two the nearest decimal can miss while its neighbour still reads back.
    for (int i = 0; i < 3; i++) {
      uint64_t candidate = i == 0 ? digits : i == 1 ? digits + 1 : digits - 1;
      snprintf(text, sizeof(text), "%" PRIu64 "e%d", candidate, *power);
      double read = strtod(text, NULL);
      if (count < most && (single ? (float)read != (float)value : read != value)) continue;
      while (candidate && candidate % 10 == 0) candidate /= 10, ++*power;
      return candidate;
    }
  }
}

// value is finite.
static void add_number(doc_text *out, double value, bool single) {
  if (value == 0) { // Minus zero as well.
    doc_text_add(out, SPFX_STR("0.0"));
    return;
  }
  int power, count;
  char digits[32], text[64];
  count = snprintf(digits, sizeof(digits), "%" PRIu64, shortest_digits(fabs(value), single, &power));
  int exponent = power + count - 1;
  size_t len = 0;
  if (value < 0) text[len++] = '-';
  if (exponent < -4 || exponent > 8) {
    len += (size_t)snprintf(text + len, sizeof(text) - len, "%c%s%se%d", digits[0], count > 1 ? "." : "",
                            digits + 1, exponent);
  } else if (exponent < 0) {
    len += (size_t)snprintf(text + len, sizeof(text) - len, "0.%.*s%s", -exponent - 1, "0000", digits);
  } else {
    for (int i = 0; i <= BAS_MAX(exponent + 1, count - 1); i++) {
      if (i == exponent + 1) text[len++] = '.';
      text[len++] = i < count ? digits[i] : '0';
    }
  }
  doc_text_add(out, (spfx_str){text, len});
}

void doc_value_add_int(doc_text *out, int64_t value) {
  char text[32];
  int len = snprintf(text, sizeof(text), "%" PRId64, value);
  doc_text_add(out, (spfx_str){text, (size_t)len});
}

bool doc_value_add_float(doc_text *out, float value) {
  if (!isfinite(value)) return false;
  add_number(out, (double)value, true);
  return true;
}

bool doc_value_add_double(doc_text *out, double value) {
  if (!isfinite(value)) return false;
  add_number(out, value, false);
  return true;
}

bool doc_value_add_floats(doc_text *out, const float *values, size_t count) {
  for (size_t i = 0; i < count; i++) {
    if (!isfinite(values[i])) return false;
  }
  doc_text_add(out, SPFX_STR("["));
  for (size_t i = 0; i < count; i++) {
    if (i) doc_text_add(out, SPFX_STR(", "));
    add_number(out, (double)values[i], true);
  }
  doc_text_add(out, SPFX_STR("]"));
  return true;
}

void doc_value_add_string(doc_text *out, spfx_str value) {
  static const char named[] = "\b\t\n\f\r\"\\", letters[] = "btnfr\"\\";
  doc_text_add(out, SPFX_STR("\""));
  size_t plain = 0;
  for (size_t i = 0; i < value.len; i++) {
    unsigned char c = (unsigned char)value.ptr[i];
    if (c >= 0x20 && c != '"' && c != '\\' && c != 0x7f) continue;
    if (i > plain) doc_text_add(out, (spfx_str){value.ptr + plain, i - plain});
    plain = i + 1;
    char escape[8];
    const char *name = c ? strchr(named, c) : NULL;
    int len = name ? snprintf(escape, sizeof(escape), "\\%c", letters[name - named])
                   : snprintf(escape, sizeof(escape), "\\u%04x", c);
    doc_text_add(out, (spfx_str){escape, (size_t)len});
  }
  if (value.len > plain) doc_text_add(out, (spfx_str){value.ptr + plain, value.len - plain});
  doc_text_add(out, SPFX_STR("\""));
}

// ---- Rules ----

static int component_count(spfx_doc_field_type type) {
  return type == SPFX_DOC_FIELD_VEC2   ? 2
         : type == SPFX_DOC_FIELD_VEC3 ? 3
         : type == SPFX_DOC_FIELD_VEC4 ? 4
                                       : 0;
}

static bool number_of(toml_datum_t v, double *out) {
  if (v.type == TOML_INT64)
    *out = (double)v.u.int64;
  else if (v.type == TOML_FP64)
    *out = v.u.fp64;
  else
    return false;
  return true;
}

// Rounds to 32 bits; false for infinities, not-a-number and what is too large.
static bool float_of(toml_datum_t v, float *out) {
  double number;
  // Half a step above the largest one still rounds down to it.
  if (!number_of(v, &number) || !(fabs(number) < 0x1.ffffffp127)) return false;
  *out = (float)number;
  return true;
}

// "#rrggbb" or "#rrggbbaa" as one number with the alpha lowest.
static bool color_of(toml_datum_t v, uint32_t *out) {
  if (v.type != TOML_STRING || (v.u.str.len != 7 && v.u.str.len != 9) || v.u.str.ptr[0] != '#') return false;
  uint32_t color = 0;
  for (int i = 1; i < v.u.str.len; i++) {
    char c = v.u.str.ptr[i];
    int digit = c >= '0' && c <= '9'   ? c - '0'
                : c >= 'a' && c <= 'f' ? c - 'a' + 10
                : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                       : -1;
    if (digit < 0) return false;
    color = color << 4 | (uint32_t)digit;
  }
  *out = v.u.str.len == 7 ? color << 8 | 0xff : color;
  return true;
}

static bool check_range(const spfx_doc_field_rule *rule, double value, char *why) {
  if ((rule->min == 0 && rule->max == 0) || (value >= rule->min && value <= rule->max)) return true;
  if (why) {
    doc_text text = {0};
    double bounds[2] = {rule->min, rule->max};
    for (int i = 0; i < 2; i++) {
      doc_text_add(&text, i ? SPFX_STR(" and ") : SPFX_STR("must be between "));
      if (fabs(bounds[i]) < 1e15 && bounds[i] == (double)(int64_t)bounds[i]) {
        doc_value_add_int(&text, (int64_t)bounds[i]);
      } else if (isfinite(bounds[i])) {
        add_number(&text, bounds[i], false);
      } else {
        doc_text_add(&text, bounds[i] < 0 ? SPFX_STR("minus infinity") : SPFX_STR("infinity"));
      }
    }
    refuse(why, text.ptr);
    doc_text_free(&text);
  }
  return false;
}

static bool check_number(const spfx_doc_field_rule *rule, toml_datum_t v, const char *expected, char *why) {
  double number;
  float rounded;
  if (!number_of(v, &number)) return refuse(why, expected);
  if (!float_of(v, &rounded)) return refuse(why, "must be a finite number that is not too large");
  return check_range(rule, number, why);
}

static bool check_ref(toml_datum_t v, bool object, char *why) {
  // An empty text is how a field says "nothing" where its default is something.
  if (v.type == TOML_STRING && !v.u.str.len) return true;
  spfx_ref ref;
  bool ok = v.type == TOML_STRING && !has_nul(str_of(v)) && spfx_ref_parse(v.u.str.ptr, &ref);
  if (object) {
    return (ok && ref.depth) || refuse(why, "must refer to an object, like \"#25b9ee0zbgj0 Player\"");
  }
  return (ok && !ref.depth) || refuse(why, "must refer to an asset, like \"@7e6szaeavsnt art/hero.png\"");
}

bool doc_value_check(const spfx_doc_field_rule *rule, toml_datum_t v, char why[DOC_WHY_SIZE]) {
  uint32_t color;
  switch (rule->type) {
  case SPFX_DOC_FIELD_ANY: return true;
  case SPFX_DOC_FIELD_BOOL: return v.type == TOML_BOOLEAN || refuse(why, "must be true or false");
  case SPFX_DOC_FIELD_INT:
    if (v.type != TOML_INT64) return refuse(why, "must be a whole number");
    return check_range(rule, (double)v.u.int64, why);
  case SPFX_DOC_FIELD_FLOAT: return check_number(rule, v, "must be a number", why);
  case SPFX_DOC_FIELD_DOUBLE: {
    double number;
    if (!number_of(v, &number)) return refuse(why, "must be a number");
    if (!isfinite(number)) return refuse(why, "must be a finite number that is not too large");
    return check_range(rule, number, why);
  }
  case SPFX_DOC_FIELD_VEC2:
  case SPFX_DOC_FIELD_VEC3:
  case SPFX_DOC_FIELD_VEC4: {
    static const char *const expected[] = {"must be 2 numbers, like [0.0, 0.0]",
                                           "must be 3 numbers, like [0.0, 0.0, 0.0]",
                                           "must be 4 numbers, like [0.0, 0.0, 0.0, 0.0]"};
    int count = component_count(rule->type);
    if (v.type != TOML_ARRAY || v.u.arr.size != count) return refuse(why, expected[count - 2]);
    for (int i = 0; i < count; i++) {
      if (!check_number(rule, v.u.arr.elem[i], expected[count - 2], why)) return false;
    }
    return true;
  }
  case SPFX_DOC_FIELD_COLOR: return color_of(v, &color) || refuse(why, "must be a color, like \"#ff8800\"");
  case SPFX_DOC_FIELD_STRING:
  case SPFX_DOC_FIELD_ENUM:
    if (v.type != TOML_STRING) return refuse(why, "must be a text in quotes");
    return !has_nul(str_of(v)) || refuse(why, "must not hold the character with the number zero");
  case SPFX_DOC_FIELD_ASSET: return check_ref(v, false, why);
  case SPFX_DOC_FIELD_OBJECT: return check_ref(v, true, why);
  case SPFX_DOC_FIELD_LIST: return v.type == TOML_ARRAY || refuse(why, "must be a list in brackets");
  }
  return true;
}

// ---- Canonical text ----

// Appends a value on one line. False if it holds something that has no canonical spelling of ours: a date, an
// infinity or not-a-number.
static bool add_value(doc_text *out, spfx_doc_field_type type, toml_datum_t v) {
  uint32_t color;
  float number;
  double wide;
  if (type == SPFX_DOC_FIELD_FLOAT) return float_of(v, &number) && doc_value_add_float(out, number);
  if (type == SPFX_DOC_FIELD_DOUBLE) return number_of(v, &wide) && doc_value_add_double(out, wide);
  if (type == SPFX_DOC_FIELD_COLOR && color_of(v, &color)) {
    char text[12];
    bool opaque = (color & 0xff) == 0xff;
    snprintf(text, sizeof(text), "#%0*" PRIx32, opaque ? 6 : 8, opaque ? color >> 8 : color);
    doc_value_add_string(out, bas_str(text));
    return true;
  }
  if (component_count(type)) type = SPFX_DOC_FIELD_FLOAT; // Of the items.
  switch (v.type) {
  case TOML_STRING: doc_value_add_string(out, str_of(v)); return true;
  case TOML_INT64: doc_value_add_int(out, v.u.int64); return true;
  case TOML_BOOLEAN: doc_text_add(out, v.u.boolean ? SPFX_STR("true") : SPFX_STR("false")); return true;
  case TOML_FP64:
    if (!isfinite(v.u.fp64)) return false;
    add_number(out, v.u.fp64, false);
    return true;
  case TOML_ARRAY:
    doc_text_add(out, SPFX_STR("["));
    for (int i = 0; i < v.u.arr.size; i++) {
      if (i) doc_text_add(out, SPFX_STR(", "));
      if (!add_value(out, type, v.u.arr.elem[i])) return false;
    }
    doc_text_add(out, SPFX_STR("]"));
    return true;
  case TOML_TABLE:
    doc_text_add(out, v.u.tab.size ? SPFX_STR("{ ") : SPFX_STR("{"));
    for (int i = 0; i < v.u.tab.size; i++) {
      if (i) doc_text_add(out, SPFX_STR(", "));
      spfx_str key = {v.u.tab.key[i], (size_t)v.u.tab.len[i]};
      doc_text quoted = {.allocator = out->allocator};
      doc_value_add_string(&quoted, key);
      doc_text normal = {.allocator = out->allocator};
      doc_key_normalize((spfx_str){quoted.ptr, quoted.len}, &normal);
      doc_text_add(out, (spfx_str){normal.ptr, normal.len});
      doc_text_free(&normal);
      doc_text_free(&quoted);
      doc_text_add(out, SPFX_STR(" = "));
      if (!add_value(out, SPFX_DOC_FIELD_ANY, v.u.tab.value[i])) return false;
    }
    doc_text_add(out, v.u.tab.size ? SPFX_STR(" }") : SPFX_STR("}"));
    return true;
  default: return false;
  }
}

static size_t count_columns(spfx_str text) {
  size_t columns = 0;
  for (size_t i = 0; i < text.len; i++) columns += ((unsigned char)text.ptr[i] & 0xc0) != 0x80;
  return columns;
}

bool doc_value_canonical(const spfx_doc_field_rule *rule, spfx_str text, size_t column, const char *eol,
                         doc_text *out, char why[DOC_WHY_SIZE]) {
  toml_result_t parsed;
  if (!doc_value_parse(text, &parsed, why)) return false;
  toml_datum_t v = doc_value_of(&parsed);
  bool ok = !rule || doc_value_check(rule, v, why);
  if (ok && (!rule || rule->type == SPFX_DOC_FIELD_ANY)) {
    doc_text_add(out, text);
  } else if (ok) {
    doc_text line = {.allocator = out->allocator};
    if (!add_value(&line, rule->type, v)) {
      // Only a list can hold what has no spelling of ours, and then it stays as it is.
      doc_text_add(out, text);
    } else if (v.type != TOML_ARRAY || !v.u.arr.size ||
               column + count_columns((spfx_str){line.ptr, line.len}) <= DOC_LINE_WIDTH) {
      doc_text_add(out, (spfx_str){line.ptr, line.len});
    } else {
      spfx_doc_field_type item = component_count(rule->type) ? SPFX_DOC_FIELD_FLOAT : SPFX_DOC_FIELD_LIST;
      doc_text_add(out, SPFX_STR("["));
      for (int i = 0; i < v.u.arr.size; i++) {
        doc_text_add(out, bas_str(eol));
        doc_text_add(out, SPFX_STR("  "));
        add_value(out, item, v.u.arr.elem[i]);
        doc_text_add(out, SPFX_STR(","));
      }
      doc_text_add(out, bas_str(eol));
      doc_text_add(out, SPFX_STR("]"));
    }
    doc_text_free(&line);
  }
  toml_free(parsed);
  return ok;
}

// ---- Comparing ----

static bool refs_equal(const spfx_ref *a, const spfx_ref *b) {
  if (a->asset.value != b->asset.value || a->depth != b->depth || strcmp(a->part, b->part) != 0) return false;
  for (uint32_t i = 0; i < a->depth; i++) {
    if (a->object[i].value != b->object[i].value) return false;
  }
  return true;
}

static bool strings_equal(spfx_str a, spfx_str b) {
  if (bas_str_eq(a, b)) return true;
  spfx_ref ref_a, ref_b;
  return !has_nul(a) && !has_nul(b) && spfx_ref_parse(a.ptr, &ref_a) && spfx_ref_parse(b.ptr, &ref_b) &&
         refs_equal(&ref_a, &ref_b);
}

static bool datums_equal(spfx_doc_field_type type, toml_datum_t a, toml_datum_t b) {
  float number_a, number_b;
  uint32_t color_a, color_b;
  double wide_a, wide_b;
  if (type == SPFX_DOC_FIELD_FLOAT && float_of(a, &number_a) && float_of(b, &number_b))
    return number_a == number_b;
  if (type == SPFX_DOC_FIELD_DOUBLE && number_of(a, &wide_a) && number_of(b, &wide_b)) return wide_a == wide_b;
  if (type == SPFX_DOC_FIELD_COLOR && color_of(a, &color_a) && color_of(b, &color_b))
    return color_a == color_b;
  if (a.type != b.type) return false;
  if (component_count(type)) type = SPFX_DOC_FIELD_FLOAT;
  switch (a.type) {
  case TOML_STRING: return strings_equal(str_of(a), str_of(b));
  case TOML_INT64: return a.u.int64 == b.u.int64;
  case TOML_FP64: return a.u.fp64 == b.u.fp64 || (isnan(a.u.fp64) && isnan(b.u.fp64));
  case TOML_BOOLEAN: return a.u.boolean == b.u.boolean;
  case TOML_DATE:
  case TOML_TIME:
  case TOML_DATETIME:
  case TOML_DATETIMETZ:
    return a.u.ts.year == b.u.ts.year && a.u.ts.month == b.u.ts.month && a.u.ts.day == b.u.ts.day &&
           a.u.ts.hour == b.u.ts.hour && a.u.ts.minute == b.u.ts.minute && a.u.ts.second == b.u.ts.second &&
           a.u.ts.usec == b.u.ts.usec && a.u.ts.tz == b.u.ts.tz;
  case TOML_ARRAY:
    if (a.u.arr.size != b.u.arr.size) return false;
    for (int i = 0; i < a.u.arr.size; i++) {
      if (!datums_equal(type, a.u.arr.elem[i], b.u.arr.elem[i])) return false;
    }
    return true;
  case TOML_TABLE:
    if (a.u.tab.size != b.u.tab.size) return false;
    for (int i = 0; i < a.u.tab.size; i++) {
      spfx_str key = {a.u.tab.key[i], (size_t)a.u.tab.len[i]};
      int j = 0;
      while (j < b.u.tab.size && !bas_str_eq(key, (spfx_str){b.u.tab.key[j], (size_t)b.u.tab.len[j]})) j++;
      if (j == b.u.tab.size || !datums_equal(SPFX_DOC_FIELD_ANY, a.u.tab.value[i], b.u.tab.value[j]))
        return false;
    }
    return true;
  default: return false;
  }
}

bool doc_value_equal(const spfx_doc_field_rule *rule, const char *a, const char *b) {
  if (!a || !b) return a == b;
  if (!strcmp(a, b)) return true;
  toml_result_t parsed_a, parsed_b;
  if (!doc_value_parse(bas_str(a), &parsed_a, NULL)) return false;
  bool equal = false;
  if (doc_value_parse(bas_str(b), &parsed_b, NULL)) {
    equal = datums_equal(rule ? rule->type : SPFX_DOC_FIELD_ANY, doc_value_of(&parsed_a),
                         doc_value_of(&parsed_b));
    toml_free(parsed_b);
  }
  toml_free(parsed_a);
  return equal;
}

// ---- Reading ----

bool doc_value_bool(spfx_str text, bool *out) {
  toml_result_t parsed;
  if (!doc_value_parse(text, &parsed, NULL)) return false;
  toml_datum_t v = doc_value_of(&parsed);
  if (v.type == TOML_BOOLEAN) *out = v.u.boolean;
  toml_free(parsed);
  return v.type == TOML_BOOLEAN;
}

bool doc_value_int(spfx_str text, int64_t *out) {
  toml_result_t parsed;
  if (!doc_value_parse(text, &parsed, NULL)) return false;
  toml_datum_t v = doc_value_of(&parsed);
  if (v.type == TOML_INT64) *out = v.u.int64;
  toml_free(parsed);
  return v.type == TOML_INT64;
}

bool doc_value_floats(spfx_str text, float *out, size_t count) {
  toml_result_t parsed;
  if (!doc_value_parse(text, &parsed, NULL)) return false;
  toml_datum_t v = doc_value_of(&parsed);
  float number;
  bool ok = true;
  if (v.type == TOML_ARRAY && (size_t)v.u.arr.size == count) {
    for (size_t i = 0; i < count; i++) ok = ok && float_of(v.u.arr.elem[i], &number);
    for (size_t i = 0; ok && i < count; i++) float_of(v.u.arr.elem[i], &out[i]);
  } else {
    ok = count == 1 && float_of(v, out);
  }
  toml_free(parsed);
  return ok;
}

bool doc_value_string(spfx_str text, doc_text *out) {
  toml_result_t parsed;
  if (!doc_value_parse(text, &parsed, NULL)) return false;
  toml_datum_t v = doc_value_of(&parsed);
  bool ok = v.type == TOML_STRING;
  if (ok) doc_text_add(out, str_of(v));
  toml_free(parsed);
  return ok;
}
