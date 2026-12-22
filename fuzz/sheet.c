// Feeds arbitrary bytes to the sheet compiler: as a whole document, and as the value of a condition and the
// text of an action. What it accepts must be a payload the runtime accepts; what it refuses must come with
// an explanation. Sentences are made for all of them.
#include "sheet/sheet.h"

#include <stdio.h>
#include <stdlib.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

#define REQUIRE(condition)                                                                                   \
  ((condition) ? (void)0 : (fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition), abort()))
#define SHEET "spfx = \"sheet 1\"\nid = \"5s9vfeb62khg\"\n"

static void count_errors(void *user, const spfx_diag *diag) {
  REQUIRE(diag->code && diag->message && diag->message[0]);
  *(int *)user += diag->severity == SPFX_ERROR;
}

static uint64_t count_up(void *user) {
  return ++*(uint64_t *)user;
}

static bool sheet_kind(void *user, const char *doc_type, const char *kind) {
  (void)user;
  (void)doc_type;
  return !strcmp(kind, "variable") || !strcmp(kind, "row") || !strcmp(kind, "if") || !strcmp(kind, "do");
}

static bool sheet_field(void *user, const char *doc_type, const char *kind, const char *key,
                        spfx_doc_field_rule *out) {
  (void)user;
  (void)doc_type;
  return sht_doc_field(kind, key, out);
}

static void say_everything(spfx_script_env *env, const spfx_store *store, spfx_at at, int *left) {
  char out[64];
  size_t length = spfx_sheet_sentence(env, store, at, out, sizeof(out));
  REQUIRE(strlen(out) <= length && (length >= sizeof(out) || strlen(out) == length));
  spfx_id children[32];
  size_t count = spfx_doc_children(store, at, children, 32);
  for (size_t i = 0; i < BAS_MIN(count, 32) && --*left > 0; i++)
    say_everything(env, store, (spfx_at){at.doc, children[i]}, left);
}

static void compile(spfx_script_env *env, int *errors, const char *text, size_t size) {
  static const spfx_doc_schema schema = {NULL, sheet_kind, sheet_field};
  uint64_t next = 1;
  spfx_store *store = spfx_store_create(&(spfx_store_desc){
      .schema = &schema, .diag = {count_errors, errors}, .random = count_up, .random_user = &next});
  spfx_id sheet = spfx_store_load(store, "fuzz.sheet.toml", (spfx_id){1}, text, size);
  if (sheet.value) {
    int left = 64;
    say_everything(env, store, (spfx_at){.doc = sheet}, &left);
    spfx_bytes luau, payload;
    *errors = 0;
    if (spfx_sheet_compile(env, store, sheet, false, &luau, &payload)) {
      REQUIRE(!*errors && luau.len &&
              spfx_script_blob_check(payload, (spfx_diag_sink){count_errors, errors}));
      REQUIRE(sct_sheet_give(env, store, sheet));
      // Lines are only ever added by the compiler itself, never by what someone typed.
      size_t lines = 0;
      for (size_t i = 0; i < luau.len; i++) lines += ((const char *)luau.ptr)[i] == '\n';
      REQUIRE(sct_env_file(env, sheet)->line_count == lines);
      spfx_script_free(env, luau);
      spfx_script_free(env, payload);
    } else {
      REQUIRE(*errors && !luau.len && !payload.len);
      REQUIRE(!sct_sheet_give(env, store, sheet));
    }
  }
  spfx_store_destroy(store);
}

// The bytes as one TOML text, so that every one of them reaches the reader of expressions.
static void compile_value(spfx_script_env *env, int *errors, const uint8_t *data, size_t size) {
  static const char start[] = SHEET "[variable.000000000v01]\nname = \"score\"\nvalue = 0\n"
                                    "[row.1111111111r1]\n[if.222222222c01]\nparent = \"1111111111r1\"\n"
                                    "op = \"test\"\nvalue = \"";
  static const char middle[] = "\"\n[do.222222222a01]\nparent = \"1111111111r1\"\nop = \"log\"\ntext = \"";
  size = BAS_MIN(size, 2 * SHT_MAX_VALUE);
  char *text = malloc(sizeof(start) + sizeof(middle) + 12 * size + 8), *at = text;
  REQUIRE(text != NULL);
  for (int part = 0; part < 2; part++) {
    const char *before = part ? middle : start;
    memcpy(at, before, strlen(before));
    at += strlen(before);
    for (size_t i = 0; i < size; i++) {
      if (data[i] < 0x20 || data[i] == 0x7f || data[i] == '"' || data[i] == '\\')
        at += snprintf(at, 7, "\\u%04x", data[i]);
      else
        *at++ = (char)data[i];
    }
  }
  memcpy(at, "\"\n", 2);
  compile(env, errors, text, (size_t)(at - text) + 2);
  free(text);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  int errors = 0;
  spfx_diag_sink sink = {count_errors, &errors};
  spfx_registry *registry = spfx_registry_create((spfx_allocator){0}, sink);
  spfx_script_env *env = spfx_script_env_create(&(spfx_script_env_desc){.diag = sink, .registry = registry});
  compile(env, &errors, (const char *)data, size);
  compile_value(env, &errors, data, size);
  spfx_script_env_destroy(env);
  spfx_registry_destroy(registry);
  return 0;
}
