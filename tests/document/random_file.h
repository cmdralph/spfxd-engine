// Random valid scene files over a small pool of IDs, written the way people write them: fields in any order,
// odd spacing, comments anywhere. Two of them differ in every way a file can change.
#ifndef TEST_DOCUMENT_RANDOM_FILE_H
#define TEST_DOCUMENT_RANDOM_FILE_H

#include "fixture.h"

typedef struct random_source {
  uint64_t state;
} random_source;

static inline uint32_t random_below(random_source *r, uint32_t limit) {
  r->state = r->state * 6364136223846793005u + 1442695040888963407u;
  return (uint32_t)(r->state >> 33) % limit;
}

#define RANDOM_FILE_SIZE 32768
#define RANDOM_OBJECTS   10

typedef struct random_file {
  random_source *random;
  char *out;
  size_t length;
  int parent[RANDOM_OBJECTS]; // -1: top level. -2: not in the file.
  int order[RANDOM_OBJECTS];
} random_file;

static inline void random_put(random_file *f, const char *text) {
  size_t length = strlen(text);
  if (f->length + length >= RANDOM_FILE_SIZE) return;
  memcpy(f->out + f->length, text, length + 1);
  f->length += length;
}

static inline void random_id(int index, char out[SPFX_ID_TEXT_SIZE]) {
  spfx_id_format(spfx_id_derive_name((spfx_id){1}, (const char[]){(char)('a' + index), 0}), out);
}

static inline void random_comment(random_file *f, uint32_t one_in) {
  static const char *const comments[] = {"# one\n", "\n", "# two\n# three\n", "\n# four\n", "  # five\n"};
  if (!random_below(f->random, one_in)) random_put(f, comments[random_below(f->random, 5)]);
}

static inline void random_fields(random_file *f, const char *const (*fields)[4], int count) {
  int order[16];
  for (int i = 0; i < count; i++) order[i] = i;
  for (int i = count - 1; i > 0 && !random_below(f->random, 2); i--) {
    int other = (int)random_below(f->random, (uint32_t)i + 1), kept = order[i];
    order[i] = order[other], order[other] = kept;
  }
  for (int i = 0; i < count; i++) {
    uint32_t choice = random_below(f->random, 5);
    if (choice > 2) continue;
    random_comment(f, 6);
    random_put(f, fields[order[i]][0]);
    random_put(f, random_below(f->random, 8) ? " = " : "   =  ");
    random_put(f, fields[order[i]][1 + choice]);
    random_put(f, random_below(f->random, 8) ? "\n" : " # aside\n");
  }
}

static inline void random_object(random_file *f, int index) {
  static const char *const plain[][4] = {
      {"name", "\"A\"", "\"B\"", "'C'"},
      {"transform.position", "[1.0, 2.0, 3.0]", "[ 1, 2, 3 ]", "[\n  4.0,\n  5.0, # y\n  6.0,\n]"},
      {"transform.scale", "[2.0, 2.0, 2.0]", "[3.0, 3.0, 3.0]", "[2.0, 2.0, 2.00]"},
      {"body.mass", "2.0", "3.0", "2.00"},
      {"tags", "[\"x\"]", "[\"x\", \"y\"]", "[]"},
      {"later.unknown", "1", "{ a = 1 }", "\"\"\"\nlong # text\n[not.a.header]\n\"\"\""},
  };
  static const char *const light[][4] = {
      {"light.range", "6.0", "7.0", "6.00"},
      {"light.color", "\"#ff0000\"", "\"#00ff00\"", "\"#FF0000\""},
  };
  char id[SPFX_ID_TEXT_SIZE], line[64];
  random_id(index, id);
  random_put(f, "\n");
  random_comment(f, 5);
  snprintf(line, sizeof(line), "[entity.%s]%s\n", id, random_below(f->random, 3) ? " # A" : "");
  random_put(f, line);
  if (f->parent[index] >= 0) {
    random_id(f->parent[index], id);
    snprintf(line, sizeof(line), "parent = \"%s\"%s\n", id, random_below(f->random, 6) ? "" : " # above");
    random_put(f, line);
  } else if (!random_below(f->random, 12)) {
    random_put(f, "parent = \"7zzzzzzzzzzz\"\n"); // Names nothing, so the object stays at the top.
  }
  random_fields(f, plain, 6);
  uint32_t form = random_below(f->random, 4);
  if (form == 0) random_put(f, "light = {}\n");
  if (form > 1) random_fields(f, light, 2);
}

static inline void random_children(random_file *f, int parent) {
  for (int i = 0; i < RANDOM_OBJECTS; i++) {
    int index = f->order[i];
    if (f->parent[index] != parent) continue;
    random_object(f, index);
    random_children(f, index);
  }
}

// Fills out with RANDOM_FILE_SIZE bytes at most.
static inline void random_scene(random_source *random, char *out) {
  random_file f = {.random = random, .out = out};
  random_put(&f, random_below(random, 5) ? "" : "# A scene.\n");
  random_put(&f, "spfx = \"scene 1\"\nid = \"2f5kznwj47ta\"\n");
  static const char *const head[][4] = {{"environment.ambient", "\"#101010\"", "\"#202020\"", "\"#303030\""},
                                        {"note", "1", "2", "3"}};
  random_fields(&f, head, 2);
  for (int i = 0; i < RANDOM_OBJECTS; i++) {
    // Parents come from a shuffled list, always from an earlier place in it, so there is no cycle.
    int at = (int)random_below(random, (uint32_t)i + 1);
    f.order[i] = f.order[at], f.order[at] = i;
  }
  for (int i = 0; i < RANDOM_OBJECTS; i++) {
    int parent = i ? (int)random_below(random, (uint32_t)i * 2) : RANDOM_OBJECTS;
    f.parent[f.order[i]] = parent < i ? f.order[parent] : -1;
    if (!random_below(random, 4)) f.parent[f.order[i]] = -2;
  }
  // Below an object that is left out nothing can hang.
  for (int i = 0; i < RANDOM_OBJECTS; i++) {
    int parent = f.parent[f.order[i]];
    if (parent >= 0 && f.parent[parent] == -2) f.parent[f.order[i]] = -1;
  }
  random_children(&f, -1);
  if (!random_below(random, 4)) random_put(&f, "\n# The end.\n");
  if (!random_below(random, 6)) out[f.length - 1] = 0; // No final newline.
}

// Whether two texts are equal apart from a line ending at the very end, which no edit can say.
static inline bool random_same(const char *a, const char *b) {
  size_t a_length = strlen(a), b_length = strlen(b);
  if (a_length && a[a_length - 1] == '\n') a_length -= 1 + (a_length > 1 && a[a_length - 2] == '\r');
  if (b_length && b[b_length - 1] == '\n') b_length -= 1 + (b_length > 1 && b[b_length - 2] == '\r');
  return a_length == b_length && memcmp(a, b, a_length) == 0;
}

#endif
