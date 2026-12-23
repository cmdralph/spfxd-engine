// What a person arranged by hand, as lines of text: one `key = value` line for each field, from one table.
// The file is the person's to damage, so each line stands for itself, and one that makes no sense is skipped.
// Numbers are read and written by hand: the C library's would follow the program's locale.
#include "look/look.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

typedef enum field_type { WAY, SHADE, FLAG, LENGTH } field_type;

typedef struct field {
  const char *key;
  field_type type;
  size_t offset;
} field;

#define KEPT(member) offsetof(look_kept, member)
static const field kept_fields[] = {
    {"way", WAY, KEPT(way)},
    {"shade", SHADE, KEPT(shade)},
    {"canvas.side.1", LENGTH, KEPT(side[LOOK_CANVAS][0])},
    {"canvas.side.2", LENGTH, KEPT(side[LOOK_CANVAS][1])},
    {"bench.side.1", LENGTH, KEPT(side[LOOK_BENCH][0])},
    {"bench.side.2", LENGTH, KEPT(side[LOOK_BENCH][1])},
    {"pages.side.1", LENGTH, KEPT(side[LOOK_PAGES][0])},
    {"pages.side.2", LENGTH, KEPT(side[LOOK_PAGES][1])},
    {"problems.height", LENGTH, KEPT(strip)},
    {"card.moved", FLAG, KEPT(card_moved)},
    {"card.x", LENGTH, KEPT(card_at.x)},
    {"card.y", LENGTH, KEPT(card_at.y)},
    {"outline.pinned", FLAG, KEPT(outline_pinned)},
    {"card.pinned", FLAG, KEPT(card_pinned)},
};

typedef struct window_size {
  float width, height;
} window_size;

static const field window_fields[] = {
    {"window.width", LENGTH, offsetof(window_size, width)},
    {"window.height", LENGTH, offsetof(window_size, height)},
};

#define COUNT(table) (sizeof(table) / sizeof((table)[0]))

static const char *const ways[LOOK_WAYS] = {"canvas", "bench", "pages"};
static const char *const shades[] = {"system", "light", "dark"};
static const char *const flags[] = {"false", "true"};

// ---- Reading ----

// The index of the word, or -1.
static int word_of(const char *at, size_t length, const char *const *words, size_t count) {
  for (size_t i = 0; i < count; i++)
    if (strlen(words[i]) == length && !memcmp(words[i], at, length)) return (int)i;
  return -1;
}

static size_t digits_of(const char *at, const char *end, double *value, double scale) {
  size_t count = 0;
  for (; at + count < end && at[count] >= '0' && at[count] <= '9' && count < 8; count++) {
    if (scale) {
      scale /= 10;
      *value += (at[count] - '0') * scale;
    } else {
      *value = *value * 10 + (at[count] - '0');
    }
  }
  return count;
}

// "-12", "3.25": at most seven digits on either side of the point, and nothing else.
static bool length_of(const char *at, const char *end, float *out) {
  bool below = at < end && *at == '-';
  at += below;
  double value = 0;
  size_t whole = digits_of(at, end, &value, 0);
  if (!whole || whole > 7) return false;
  at += whole;
  if (at < end && *at == '.') {
    size_t part = digits_of(++at, end, &value, 1);
    if (!part || part > 7) return false;
    at += part;
  }
  if (at != end) return false;
  float rounded = (float)(below ? -value : value);
  if (!(rounded > -1e7f && rounded < 1e7f)) return false; // It would be too long to be written again.
  *out = rounded;
  return true;
}

static bool take(const field *f, const char *value, const char *end, void *base) {
  void *to = (char *)base + f->offset;
  size_t length = (size_t)(end - value);
  int word = -1;
  switch (f->type) {
  case WAY:
    if ((word = word_of(value, length, ways, COUNT(ways))) >= 0) *(look_way *)to = (look_way)word;
    break;
  case SHADE:
    if ((word = word_of(value, length, shades, COUNT(shades))) >= 0) *(look_shade *)to = (look_shade)word;
    break;
  case FLAG:
    if ((word = word_of(value, length, flags, COUNT(flags))) >= 0) *(bool *)to = word;
    break;
  case LENGTH: return length_of(value, end, to);
  }
  return word >= 0;
}

static void trim(const char **from, const char **end) {
  while (*from < *end && (**from == ' ' || **from == '\t' || **from == '\r')) ++*from;
  while (*end > *from && ((*end)[-1] == ' ' || (*end)[-1] == '\t' || (*end)[-1] == '\r')) --*end;
}

// How many lines were understood.
static int read_fields(const char *text, const field *fields, size_t count, void *base) {
  int understood = 0;
  while (text && *text) {
    const char *end = strchr(text, '\n');
    if (!end) end = text + strlen(text);
    const char *equals = memchr(text, '=', (size_t)(end - text));
    if (equals) {
      const char *key = text, *key_end = equals, *value = equals + 1, *value_end = end;
      trim(&key, &key_end);
      trim(&value, &value_end);
      for (size_t i = 0; i < count; i++)
        if (word_of(key, (size_t)(key_end - key), &fields[i].key, 1) == 0) {
          understood += take(&fields[i], value, value_end, base);
          break;
        }
    }
    text = *end ? end + 1 : end;
  }
  return understood;
}

bool look_kept_read(const char *text, look_kept *out) {
  *out = (look_kept){0};
  return read_fields(text, kept_fields, COUNT(kept_fields), out) > 0;
}

static bool usable(float width, float height) {
  return width >= 320 && width <= 16384 && height >= 240 && height <= 16384;
}

bool look_window_read(const char *text, int *width, int *height) {
  window_size size = {0};
  read_fields(text, window_fields, COUNT(window_fields), &size);
  if (!usable(size.width, size.height)) return false;
  *width = (int)size.width;
  *height = (int)size.height;
  return true;
}

// ---- Writing ----

static void add(char *out, size_t capacity, size_t *length, const char *text) {
  size_t size = strlen(text);
  if (*length + 1 < capacity) {
    size_t room = capacity - 1 - *length;
    memcpy(out + *length, text, size < room ? size : room);
  }
  *length += size;
}

static size_t write_fields(const field *fields, size_t count, const void *base, char *out, size_t capacity) {
  size_t length = 0;
  for (size_t i = 0; i < count; i++) {
    const void *from = (const char *)base + fields[i].offset;
    char number[32];
    const char *value = NULL;
    switch (fields[i].type) {
    case WAY:
      if ((unsigned)*(const look_way *)from < COUNT(ways)) value = ways[*(const look_way *)from];
      break;
    case SHADE:
      if ((unsigned)*(const look_shade *)from < COUNT(shades)) value = shades[*(const look_shade *)from];
      break;
    case FLAG: value = flags[*(const bool *)from]; break;
    case LENGTH: {
      double v = (double)*(const float *)from;
      if (!(v > -1e7 && v < 1e7)) break; // Nor is a NAN a length.
      long long hundredths = (long long)((v < 0 ? -v : v) * 100 + 0.5);
      snprintf(number, sizeof(number), "%s%lld.%02lld", v < 0 && hundredths ? "-" : "", hundredths / 100,
               hundredths % 100);
      value = number;
      break;
    }
    }
    if (!value) continue;
    add(out, capacity, &length, fields[i].key);
    add(out, capacity, &length, " = ");
    add(out, capacity, &length, value);
    add(out, capacity, &length, "\n");
  }
  if (capacity) out[length < capacity ? length : capacity - 1] = 0;
  return length;
}

size_t look_kept_write(const look_kept *kept, char *out, size_t capacity) {
  return write_fields(kept_fields, COUNT(kept_fields), kept, out, capacity);
}

size_t look_window_write(int width, int height, char *out, size_t capacity) {
  window_size size = {(float)width, (float)height};
  if (!usable(size.width, size.height)) {
    if (capacity) out[0] = 0;
    return 0;
  }
  return write_fields(window_fields, COUNT(window_fields), &size, out, capacity);
}
