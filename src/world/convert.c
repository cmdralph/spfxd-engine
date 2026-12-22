// Turning one layout of a type into another. Loading and hot reload share it. The old bytes may come from a
// damaged file, so every value is checked even when nothing about the layout changed.
#include "world/wld_cooked.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

typedef enum step_kind {
  STEP_NUMBER, // Any number or bool to any other.
  STEP_FORMAT, // Number or bool to string.
  STEP_FLOATS, // Vectors, colours and rectangles: the leading parts both have.
  STEP_ENUM,
  STEP_STRING,
  STEP_COPY, // Entity and asset references.
  STEP_LOSE  // Nothing sensible to do: the default stays.
} step_kind;

typedef struct enum_map {
  uint32_t from, to;
  bool known; // False: the new type has no such value.
} enum_map;

typedef struct plan_step {
  const spfx_field_info *from, *to;
  step_kind kind;
  uint32_t count;      // Elements both have.
  uint32_t floats;     // STEP_FLOATS: parts of an element both have.
  const enum_map *map; // STEP_ENUM: sorted by `from`.
  uint32_t map_count;
} plan_step;

struct wld_plan {
  spfx_allocator allocator;
  bas_arena arena;
  const spfx_type_info *from, *to;
  plan_step *steps;
  uint32_t step_count;
  bool *taken; // One per field of `from`.
  bool is_copy;
};

// ---- Text ----

size_t wld_text_fit(const char *p, size_t size, size_t capacity, bool *cut) {
  const char *nul = size ? memchr(p, 0, size) : NULL;
  size_t len = nul ? (size_t)(nul - p) : size;
  size_t fit = BAS_MIN(len, capacity ? capacity - 1 : 0);
  while (fit > 0 && fit < len && ((unsigned char)p[fit] & 0xc0) == 0x80) fit--;
  spfx_str text = {p, fit};
  for (size_t at = 0; at < fit;) {
    size_t start = at;
    // Broken bytes read as U+FFFD, which the text may also really contain.
    if (bas_utf8_next(text, &at) == 0xfffd && (at - start != 3 || memcmp(p + start, "\xef\xbf\xbd", 3) != 0))
      fit = start;
  }
  *cut = !nul || fit < len;
  return fit;
}

wld_short_name wld_shorten(const char *name) {
  wld_short_name out;
  if (!*name) return (wld_short_name){"(unnamed)"};
  bool cut;
  size_t len = 0, room = sizeof(out.text) - 3;
  // No further than what fits: a file can give one entity a huge name and thousands of bad values.
  while (len <= room && name[len]) len++;
  size_t fit = wld_text_fit(name, len + 1, room, &cut);
  memcpy(out.text, name, fit);
  memcpy(out.text + fit, cut ? "..." : "", cut ? 4 : 1);
  return out;
}

const char *wld_renamed_hint(const spfx_type_info *type) {
  if (!strncmp(type->name, "script:", 7))
    return "Set the value again on the object if it was renamed. Scripts can also keep it with `spfx.was`.";
  return "If a field or a choice was renamed, list its old name under \"was\". Then cook the scene again.";
}

// The shortest text that reads back as the same number.
static int format_number(spfx_kind kind, double value, char *out, size_t size) {
  if (kind == SPFX_KIND_BOOL) return snprintf(out, size, "%s", value != 0 ? "true" : "false");
  if (kind == SPFX_KIND_I32 || kind == SPFX_KIND_U32) return snprintf(out, size, "%.0f", value);
  int len = 0;
  for (int digits = 6; digits <= 17; digits++) {
    len = snprintf(out, size, "%.*g", digits, value);
    double back = strtod(out, NULL);
    if (kind == SPFX_KIND_F32 ? (float)back == (float)value : back == value) break;
  }
  return len;
}

// ---- Numbers ----

static bool is_number(spfx_kind kind) {
  return kind >= SPFX_KIND_BOOL && kind <= SPFX_KIND_F64;
}

// How many floats a vector kind has, or 0.
static uint32_t float_parts(spfx_kind kind) {
  switch (kind) {
  case SPFX_KIND_VEC2: return 2;
  case SPFX_KIND_VEC3: return 3;
  case SPFX_KIND_COLOR:
  case SPFX_KIND_RECT: return 4;
  default: return 0;
  }
}

// A double holds every value of every number kind. False if the bytes are no usable value.
static bool read_number(spfx_kind kind, const unsigned char *p, double *out) {
  int32_t i;
  uint32_t u;
  float f;
  switch (kind) {
  case SPFX_KIND_BOOL: *out = *p; return *p <= 1;
  case SPFX_KIND_I32:
    memcpy(&i, p, 4);
    *out = i;
    return true;
  case SPFX_KIND_U32:
    memcpy(&u, p, 4);
    *out = u;
    return true;
  case SPFX_KIND_F32:
    memcpy(&f, p, 4);
    *out = (double)f;
    break;
  default: memcpy(out, p, 8); break;
  }
  return isfinite(*out);
}

// False if the value had to be moved into range.
static bool write_number(spfx_kind kind, double value, unsigned char *p) {
  // Fractions are dropped, so -0.5 becomes 0 without leaving the range of an unsigned number.
  double whole = kind == SPFX_KIND_I32 || kind == SPFX_KIND_U32 ? trunc(value) : value;
  double low = -DBL_MAX, high = DBL_MAX;
  if (kind == SPFX_KIND_I32) low = INT32_MIN, high = INT32_MAX;
  if (kind == SPFX_KIND_U32) low = 0, high = UINT32_MAX;
  if (kind == SPFX_KIND_F32) low = -(double)FLT_MAX, high = (double)FLT_MAX;
  double kept = whole < low ? low : whole > high ? high : whole;
  if (kind == SPFX_KIND_BOOL) {
    *p = value != 0;
  } else if (kind == SPFX_KIND_I32) {
    int32_t i = (int32_t)kept;
    memcpy(p, &i, 4);
  } else if (kind == SPFX_KIND_U32) {
    uint32_t u = (uint32_t)kept;
    memcpy(p, &u, 4);
  } else if (kind == SPFX_KIND_F32) {
    float f = (float)kept;
    memcpy(p, &f, 4);
  } else {
    memcpy(p, &kept, 8);
  }
  return kept == whole;
}

static uint32_t read_enum(const unsigned char *p, uint32_t size) {
  return size == 1 ? *p : ckd_u32(p);
}

// ---- Making a plan ----

static bool was_named(const char *const *was, const char *wanted) {
  for (; was && *was; was++) {
    if (!strcmp(*was, wanted)) return true;
  }
  return false;
}

static const spfx_value_info *find_value(const spfx_field_info *field, const char *name) {
  for (uint32_t i = 0; i < field->value_count; i++) {
    if (!strcmp(field->values[i].name, name)) return &field->values[i];
  }
  for (uint32_t i = 0; i < field->value_count; i++) {
    if (was_named(field->values[i].was, name)) return &field->values[i];
  }
  return NULL;
}

// Returns true if every value keeps its number.
static bool map_values(bas_arena *arena, plan_step *step) {
  const spfx_field_info *from = step->from;
  enum_map *map = BAS_ARENA_ARRAY(arena, enum_map, from->value_count);
  bool same = true;
  for (uint32_t i = 0; i < from->value_count; i++) {
    const spfx_value_info *to = find_value(step->to, from->values[i].name);
    enum_map entry = {from->values[i].value, to ? to->value : 0, to != NULL};
    if (!entry.known || entry.from != entry.to) same = false;
    // Sorted so that a column of millions stays cheap. Of two names for one number the first wins.
    uint32_t at = i;
    for (; at > 0 && map[at - 1].from > entry.from; at--) map[at] = map[at - 1];
    map[at] = entry;
  }
  step->map = map;
  step->map_count = from->value_count;
  return same;
}

// Returns true if copying the bytes would do.
static bool plan_field(wld_plan *plan, const spfx_field_info *from, const spfx_field_info *to) {
  plan_step *step = &plan->steps[plan->step_count++];
  *step = (plan_step){.from = from, .to = to, .kind = STEP_LOSE};
  step->count = BAS_MIN(wld_field_count(from), wld_field_count(to));
  bool same_values = true;
  if (is_number(from->kind) && is_number(to->kind)) {
    step->kind = STEP_NUMBER;
  } else if (is_number(from->kind) && to->kind == SPFX_KIND_STRING) {
    step->kind = STEP_FORMAT;
  } else if (float_parts(from->kind) && float_parts(to->kind)) {
    step->kind = STEP_FLOATS;
    step->floats = BAS_MIN(float_parts(from->kind), float_parts(to->kind));
  } else if (from->kind != to->kind) {
    return false;
  } else if (from->kind == SPFX_KIND_ENUM) {
    step->kind = STEP_ENUM;
    same_values = map_values(&plan->arena, step);
  } else if (from->kind == SPFX_KIND_STRING) {
    step->kind = STEP_STRING;
  } else if (from->kind == SPFX_KIND_ENTITY || !from->asset || !to->asset ||
             !strcmp(from->asset, to->asset)) {
    step->kind = STEP_COPY; // Cooked data does not say which kind of asset a field held.
  }
  return step->kind != STEP_LOSE && same_values && from->kind == to->kind && from->offset == to->offset &&
         from->size == to->size && wld_field_count(from) == wld_field_count(to);
}

wld_plan *wld_plan_make_without(spfx_allocator a, const spfx_type_info *from, const spfx_type_info *to,
                                uint32_t flags) {
  wld_plan *plan = BAS_NEW(a, wld_plan);
  *plan = (wld_plan){.allocator = a, .from = from, .to = to};
  bas_arena_init(&plan->arena, a, 4096);
  plan->steps = BAS_ARENA_ARRAY(&plan->arena, plan_step, to->field_count);
  plan->taken = BAS_ARENA_ARRAY(&plan->arena, bool, from->field_count);
  plan->is_copy = from->size == to->size && from->field_count == to->field_count;
  uint32_t *source = BAS_ARENA_ARRAY(&plan->arena, uint32_t, to->field_count); // Index + 1

  // Exact names first: when `speed` became `pace` and a new `speed` was added, an old `speed` belongs to the
  // field that has its name now.
  for (int by_old_name = 0; by_old_name < 2; by_old_name++) {
    for (uint32_t t = 0; t < to->field_count; t++) {
      const spfx_field_info *field = &to->fields[t];
      for (uint32_t f = 0; f < from->field_count && !source[t]; f++) {
        const char *name = from->fields[f].name;
        if (plan->taken[f]) continue;
        if (by_old_name ? !was_named(field->was, name) : strcmp(field->name, name) != 0) continue;
        plan->taken[f] = true;
        source[t] = f + 1;
      }
    }
  }
  for (uint32_t t = 0; t < to->field_count; t++) {
    if (!source[t] || (to->fields[t].flags & flags) ||
        !plan_field(plan, &from->fields[source[t] - 1], &to->fields[t]))
      plan->is_copy = false;
  }
  return plan;
}

wld_plan *wld_plan_make(spfx_allocator a, const spfx_type_info *from, const spfx_type_info *to) {
  return wld_plan_make_without(a, from, to, 0);
}

void wld_plan_free(wld_plan *plan) {
  if (!plan) return;
  bas_arena_free(&plan->arena);
  BAS_DELETE(plan->allocator, plan);
}

bool wld_plan_is_copy(const wld_plan *plan) {
  return plan->is_copy;
}

const spfx_field_info *wld_plan_dropped(const wld_plan *plan, uint32_t *index) {
  while (*index < plan->from->field_count) {
    uint32_t i = (*index)++;
    if (!plan->taken[i]) return &plan->from->fields[i];
  }
  return NULL;
}

// ---- Applying it ----

static void quote(const char *text, size_t text_size, char *out, size_t size) {
  bool cut;
  int len = (int)wld_text_fit(text, text_size, size - 2, &cut);
  snprintf(out, size, "\"%.*s\"", len, text);
}

// Writes a value of the old layout as text for a message.
static void describe(const spfx_field_info *field, const unsigned char *p, char *out, size_t size) {
  float v[4] = {0};
  uint64_t id;
  double number;
  switch (field->kind) {
  case SPFX_KIND_VEC2:
    memcpy(v, p, 8);
    snprintf(out, size, "(%g, %g)", (double)v[0], (double)v[1]);
    return;
  case SPFX_KIND_VEC3:
    memcpy(v, p, 12);
    snprintf(out, size, "(%g, %g, %g)", (double)v[0], (double)v[1], (double)v[2]);
    return;
  case SPFX_KIND_COLOR:
  case SPFX_KIND_RECT:
    memcpy(v, p, 16);
    snprintf(out, size, "(%.4g, %.4g, %.4g, %.4g)", (double)v[0], (double)v[1], (double)v[2], (double)v[3]);
    return;
  case SPFX_KIND_ENUM: {
    uint32_t value = read_enum(p, field->size);
    for (uint32_t i = 0; i < field->value_count; i++) {
      if (field->values[i].value != value) continue;
      quote(field->values[i].name, strlen(field->values[i].name) + 1, out, size);
      return;
    }
    snprintf(out, size, "the unknown choice %u", value);
    return;
  }
  case SPFX_KIND_STRING: quote((const char *)p, field->size, out, size); return;
  case SPFX_KIND_ENTITY: snprintf(out, size, "an entity"); return;
  case SPFX_KIND_ASSET:
    memcpy(&id, p, 8);
    snprintf(out, size, "the asset %016llx", (unsigned long long)id);
    return;
  default:
    if (read_number(field->kind, p, &number))
      format_number(field->kind, number, out, size);
    else
      snprintf(out, size, "the unusable number %g", number);
    return;
  }
}

static const char fate_default[] = "went back to its default";
static const char fate_range[] = "was limited to what its type can hold";
static const char fate_cut[] = "was cut short";

static const char *convert_enum(const plan_step *step, const unsigned char *from, unsigned char *to) {
  uint32_t value = read_enum(from, step->from->size), low = 0, high = step->map_count;
  while (low < high) {
    uint32_t middle = low + (high - low) / 2;
    if (step->map[middle].from < value)
      low = middle + 1;
    else
      high = middle;
  }
  if (low == step->map_count || step->map[low].from != value || !step->map[low].known) return fate_default;
  if (step->to->size == 1)
    *to = (unsigned char)step->map[low].to;
  else
    memcpy(to, &step->map[low].to, 4);
  return NULL;
}

// Converts one element. Returns what happened to a value that did not survive whole. `to` keeps the default
// wherever nothing can be written.
static const char *convert_element(const plan_step *step, const unsigned char *from, unsigned char *to) {
  const spfx_field_info *in = step->from, *out = step->to;
  switch (step->kind) {
  case STEP_NUMBER: {
    double value;
    if (!read_number(in->kind, from, &value)) return fate_default;
    return write_number(out->kind, value, to) ? NULL : fate_range;
  }
  case STEP_FORMAT: {
    double value;
    char text[32];
    if (!read_number(in->kind, from, &value)) return fate_default;
    int len = format_number(in->kind, value, text, sizeof(text));
    // The first half of a number would be another number.
    if (len < 0 || (uint32_t)len >= out->size) return fate_default;
    memset(to, 0, out->size);
    memcpy(to, text, (size_t)len);
    return NULL;
  }
  case STEP_FLOATS: {
    const char *fate = NULL;
    for (uint32_t i = 0; i < step->floats; i++) {
      float value;
      memcpy(&value, from + i * 4, 4);
      if (isfinite(value))
        memcpy(to + i * 4, &value, 4);
      else
        fate = fate_default;
    }
    return fate;
  }
  case STEP_ENUM: return convert_enum(step, from, to);
  case STEP_STRING: {
    bool cut;
    size_t len = wld_text_fit((const char *)from, in->size, out->size, &cut);
    memset(to, 0, out->size);
    memcpy(to, from, len);
    return cut ? fate_cut : NULL;
  }
  case STEP_COPY: memcpy(to, from, 8); return NULL;
  case STEP_LOSE: break;
  }
  // A reference to nothing loses nothing.
  static const unsigned char none[8] = {0};
  bool empty = (in->kind == SPFX_KIND_ENTITY || in->kind == SPFX_KIND_ASSET) && !memcmp(from, none, 8);
  return empty ? NULL : fate_default;
}

void wld_plan_apply(const wld_plan *plan, const void *from, void *to, wld_convert_report *report) {
  for (uint32_t s = 0; s < plan->step_count; s++) {
    const plan_step *step = &plan->steps[s];
    const unsigned char *in = (const unsigned char *)from + step->from->offset;
    unsigned char *out = (unsigned char *)to + step->to->offset;
    for (uint32_t i = 0; i < step->count; i++, in += step->from->size, out += step->to->size) {
      const char *fate = convert_element(step, in, out);
      if (!fate || !report || report->lost++) continue;
      report->first_field = step->to->name;
      report->first_fate = fate;
      describe(step->from, in, report->first_value, sizeof(report->first_value));
    }
  }
}

// ---- Converting a live world ----

void wld_pool_convert(spfx_world *w, spfx_type type, const wld_plan *plan, const spfx_type_info *to) {
  wld_pool *pool = w->pools[type];
  if (!pool) return;
  wld_convert_report first = {0};
  spfx_entity first_entity = {0};
  uint32_t lost = 0, base = 0;
  for (int p = 0; p < pool->pages.count; p++) {
    wld_page *page = &pool->pages.items[p];
    unsigned char *data = bas_alloc_zero(w->allocator, bas_mul_size(page->rows, to->size));
    for (uint32_t i = 0; data && i < page->rows && base + i < pool->used; i++) {
      unsigned char *row = data + (size_t)i * to->size;
      if (to->defaults) memcpy(row, to->defaults, to->size);
      if (!page->data) continue; // It was a tag until now.
      wld_convert_report report = {0};
      wld_plan_apply(plan, page->data + (size_t)i * pool->size, row, &report);
      // Handlers can still read a removed row, but nobody misses what it lost.
      if (!report.lost || (page->skip[i] & WLD_ROW_REMOVED)) continue;
      if (!lost) first = report, first_entity = page->entities[i];
      lost += report.lost;
    }
    bas_free(w->allocator, page->data, (size_t)page->rows * pool->size);
    page->data = data;
    base += page->rows;
  }
  pool->size = to->size;
  if (!lost) return;
  char more[64] = "";
  if (lost > 1) snprintf(more, sizeof(more), " %u other values of this type changed too.", lost - 1);
  wld_report_always(w, "convert.value", first_entity, NULL, 0, wld_renamed_hint(to),
                    "\"%s\" of \"%s\" on \"%s\" held %s and %s, because the type changed.%s",
                    first.first_field, to->name, wld_shorten(spfx_entity_name(w, first_entity)).text,
                    first.first_value, first.first_fate, more);
}
