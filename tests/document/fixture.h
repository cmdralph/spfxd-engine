// A store with a small schema, a clock and an ID source the test controls, and a record of what it reports.
#ifndef TEST_DOCUMENT_FIXTURE_H
#define TEST_DOCUMENT_FIXTURE_H

#include "test.h"
#include <spfx/tools/document.h>
#include <stdlib.h>

typedef struct fixture {
  spfx_store *store;
  uint64_t random, now;
  int reports;
  char codes[1024]; // every code reported, each followed by a space
  char message[512];
} fixture;

typedef struct fixture_field {
  const char *key;
  spfx_doc_field_type type;
  const char *default_value;
  double min, max;
  const char *current_key;
} fixture_field;

// In schema order. light.reach was renamed to light.range.
static const fixture_field fixture_fields[] = {
    {"name", SPFX_DOC_FIELD_STRING, "\"\"", 0, 0, NULL},
    {"parent", SPFX_DOC_FIELD_STRING, NULL, 0, 0, NULL},
    {"prefab", SPFX_DOC_FIELD_ASSET, NULL, 0, 0, NULL},
    {"transform.position", SPFX_DOC_FIELD_VEC3, "[0.0, 0.0, 0.0]", 0, 0, NULL},
    {"transform.scale", SPFX_DOC_FIELD_VEC3, "[1.0, 1.0, 1.0]", 0, 0, NULL},
    {"light.color", SPFX_DOC_FIELD_COLOR, "\"#ffffff\"", 0, 0, NULL},
    {"light.range", SPFX_DOC_FIELD_FLOAT, "5.0", 0, 100, NULL},
    {"light.reach", SPFX_DOC_FIELD_FLOAT, "5.0", 0, 100, "light.range"},
    {"body.mass", SPFX_DOC_FIELD_FLOAT, "1.0", 0, 0, NULL},
    {"body.fixed", SPFX_DOC_FIELD_BOOL, "false", 0, 0, NULL},
    {"environment.ambient", SPFX_DOC_FIELD_COLOR, "\"#000000\"", 0, 0, NULL},
};

static inline bool fixture_object_kind(void *user, const char *doc_type, const char *kind) {
  (void)user;
  if (strcmp(doc_type, "scene") == 0 || strcmp(doc_type, "prefab") == 0) return strcmp(kind, "entity") == 0;
  return strcmp(doc_type, "sheet") == 0 && strcmp(kind, "row") == 0;
}

static inline bool fixture_field_rule(void *user, const char *doc_type, const char *kind, const char *key,
                                      spfx_doc_field_rule *out) {
  (void)user, (void)doc_type, (void)kind;
  for (size_t i = 0; i < sizeof(fixture_fields) / sizeof(fixture_fields[0]); i++) {
    const fixture_field *f = &fixture_fields[i];
    if (strcmp(f->key, key) != 0) continue;
    *out = (spfx_doc_field_rule){f->type, f->default_value, (uint32_t)i, f->current_key, f->min, f->max};
    return true;
  }
  return false;
}

static inline void fixture_diag(void *user, const spfx_diag *diag) {
  fixture *f = user;
  f->reports++;
  size_t used = strlen(f->codes);
  snprintf(f->codes + used, sizeof(f->codes) - used, "%s ", diag->code);
  snprintf(f->message, sizeof(f->message), "%s", diag->message);
}
static inline uint64_t fixture_random(void *user) {
  return ++((fixture *)user)->random * 0x9e3779b97f4a7c15u;
}
static inline uint64_t fixture_now(void *user) {
  return ((fixture *)user)->now;
}

static inline void fixture_start(fixture *f) {
  static const spfx_doc_schema schema = {NULL, fixture_object_kind, fixture_field_rule};
  *f = (fixture){.now = 1000};
  f->store = spfx_store_create(&(spfx_store_desc){.schema = &schema,
                                                  .diag = {fixture_diag, f},
                                                  .random = fixture_random,
                                                  .random_user = f,
                                                  .now = fixture_now,
                                                  .now_user = f});
}
static inline void fixture_stop(fixture *f) {
  spfx_store_destroy(f->store);
}

static inline void fixture_clear(fixture *f) {
  f->reports = 0;
  f->codes[0] = f->message[0] = 0;
}
static inline bool fixture_reported(const fixture *f, const char *code) {
  return strstr(f->codes, code) != NULL;
}

static inline spfx_id fixture_load(fixture *f, const char *path, const char *text) {
  return spfx_store_load(f->store, path, (spfx_id){0}, text, strlen(text));
}

// The document's text equals expected, byte for byte.
#define CHECK_TEXT(f, doc, expected)                                                                         \
  do {                                                                                                       \
    char *text_ = spfx_store_write((f)->store, (doc), NULL);                                                 \
    CHECK_STR(text_, expected);                                                                              \
    spfx_store_free((f)->store, text_);                                                                      \
  } while (0)

#define AT(doc, text) ((spfx_at){(doc), spfx_id_parse(text)})

#endif
