// A world with scripts for the tests: compiles Luau, loads it, runs ticks and keeps what was reported.
#ifndef TEST_SCRIPT_RIG_H
#define TEST_SCRIPT_RIG_H

#include "script_blob/payload.h"
#include "test.h"

#include "luacode.h"

#include <spfx/sprite.h>

typedef struct rig_diag {
  spfx_severity severity;
  char code[48], message[1024], hint[256], path[256];
  int line;
  spfx_entity entity;
  spfx_id asset, object;
} rig_diag;

typedef struct rig {
  spfx_world *world;
  spfx_scripts *scripts;
  rig_diag diags[128];
  int count; // May pass the room there is.
} rig;

static inline void rig_text(char *out, size_t size, const char *text) {
  snprintf(out, size, "%s", text ? text : "");
}

static inline void rig_on_diag(void *user, const spfx_diag *diag) {
  rig *r = user;
  if (r->count >= BAS_COUNT(r->diags)) {
    r->count++;
    return;
  }
  rig_diag *out = &r->diags[r->count++];
  *out = (rig_diag){.severity = diag->severity,
                    .line = diag->line,
                    .entity = diag->entity,
                    .asset = diag->asset,
                    .object = diag->object};
  rig_text(out->code, sizeof(out->code), diag->code);
  rig_text(out->message, sizeof(out->message), diag->message);
  rig_text(out->hint, sizeof(out->hint), diag->hint);
  rig_text(out->path, sizeof(out->path), diag->path);
}

// How many diagnostics have this code.
static inline int rig_reports(const rig *r, const char *code) {
  int count = 0;
  for (int i = 0; i < BAS_MIN(r->count, BAS_COUNT(r->diags)); i++) count += !strcmp(r->diags[i].code, code);
  return count;
}

static inline const rig_diag *rig_find(const rig *r, const char *code) {
  static const rig_diag none = {0};
  for (int i = 0; i < BAS_MIN(r->count, BAS_COUNT(r->diags)); i++)
    if (!strcmp(r->diags[i].code, code)) return &r->diags[i];
  return &none;
}

static inline void rig_dump(const rig *r) {
  for (int i = 0; i < BAS_MIN(r->count, BAS_COUNT(r->diags)); i++)
    printf("  [%s] %s:%d %s | %s\n", r->diags[i].code, r->diags[i].path, r->diags[i].line,
           r->diags[i].message, r->diags[i].hint);
}

// Fails the test, showing them, if anything was reported.
static inline void rig_quiet_at(rig *r, const char *file, int line) {
  if (!r->count) return;
  test_fail(file, line, "%d diagnostics were not expected", r->count);
  rig_dump(r);
  r->count = 0;
}
#define CHECK_QUIET(r) rig_quiet_at((r), __FILE__, __LINE__)

static inline void rig_open_with(rig *r, spfx_registry *registry, spfx_scripts_desc desc) {
  memset(r, 0, sizeof(*r));
  spfx_diag_sink sink = {rig_on_diag, r};
  r->world = spfx_world_create(&(spfx_world_desc){.registry = registry, .diag = sink});
  desc.diag = sink;
  r->scripts = spfx_scripts_create(r->world, &desc);
  if (!r->scripts) test_fail(__FILE__, __LINE__, "no scripts");
}

static inline void rig_open(rig *r) {
  rig_open_with(r, NULL, (spfx_scripts_desc){0});
}

static inline void rig_close(rig *r) {
  spfx_scripts_destroy(r->scripts);
  spfx_world_destroy(r->world);
}

// Compiles and packs a script. Free the pointer with free().
static inline spfx_bytes rig_build(payload_desc desc, const char *source) {
  lua_CompileOptions options = {.optimizationLevel = 1, .debugLevel = 2};
  size_t size;
  char *code = luau_compile(source, strlen(source), &options, &size);
  if (!code) abort();
  desc.code = (spfx_bytes){(const uint8_t *)code, size};
  spfx_bytes payload = payload_build(&desc);
  free(code);
  return payload;
}

static inline bool rig_load(rig *r, payload_desc desc, const char *source, spfx_script_report *report) {
  spfx_bytes payload = rig_build(desc, source);
  bool ok = spfx_scripts_load(r->scripts, &payload, 1, report);
  free((void *)payload.ptr);
  return ok;
}

static inline spfx_entity rig_spawn(rig *r, const char *name, uint64_t script) {
  spfx_entity e = spfx_spawn(r->world, &(spfx_spawn_desc){.name = name});
  if (script) spfx_add(r->world, e, spfx_scripts_type(r->scripts, (spfx_id){script}), NULL);
  return e;
}

static inline void rig_tick(rig *r, int count) {
  while (count-- > 0) {
    spfx_world_tick_begin(r->world);
    spfx_scripts_tick(r->scripts, 1.0f / 60);
    spfx_world_tick_end(r->world);
  }
}

static inline void rig_frame(rig *r) {
  spfx_world_frame_begin(r->world, 1);
  spfx_scripts_frame(r->scripts, 1.0f / 60);
  spfx_world_frame_sync(r->world);
  spfx_world_frame_end(r->world);
}

static inline double rig_number(rig *r, spfx_entity e, uint64_t script, const char *field) {
  spfx_script_value value;
  if (!spfx_script_get(r->scripts, e, (spfx_id){script}, field, &value)) return -12345;
  return value.kind == SPFX_KIND_BOOL ? value.as.boolean : value.as.number;
}

// Loads `body` as the function go(self) of a script of its own on a new entity, and calls it.
static inline bool rig_run(rig *r, uint64_t id, const char *body, spfx_script_value *result) {
  char source[8192];
  snprintf(source, sizeof(source), "local T = {} function T.go(self) %s\nend return T", body);
  if (!rig_load(r, (payload_desc){.id = id}, source, NULL)) return false;
  return spfx_script_call(r->scripts, rig_spawn(r, "Tester", id), (spfx_id){id}, "go", NULL, 0, result);
}

// What scripts printed since the last time, joined by spaces. Fails the test if anything else was reported.
static inline const char *rig_printed(rig *r, const char *file, int line) {
  static char text[8192];
  size_t len = 0;
  bool other = false;
  text[0] = 0;
  for (int i = 0; i < BAS_MIN(r->count, BAS_COUNT(r->diags)); i++) {
    other = other || strcmp(r->diags[i].code, "script.print") != 0;
    len += (size_t)snprintf(text + len, sizeof(text) - len, "%s%s", len ? " " : "", r->diags[i].message);
    if (len >= sizeof(text)) abort();
  }
  if (other) rig_quiet_at(r, file, line);
  r->count = 0;
  return text;
}
#define CHECK_PRINTED(r, expected) CHECK_STR(rig_printed((r), __FILE__, __LINE__), expected)

static inline void rig_set_number(rig *r, spfx_entity e, uint64_t script, const char *field, double number) {
  spfx_script_value value = {.kind = SPFX_KIND_F64, .as.number = number};
  if (!spfx_script_set(r->scripts, e, (spfx_id){script}, field, &value))
    test_fail(__FILE__, __LINE__, "`%s` was not set", field);
}

static inline void rig_set_entity(rig *r, spfx_entity e, uint64_t script, const char *field, spfx_entity to) {
  spfx_script_value value = {.kind = SPFX_KIND_ENTITY, .as.entity = to};
  if (!spfx_script_set(r->scripts, e, (spfx_id){script}, field, &value))
    test_fail(__FILE__, __LINE__, "`%s` was not set", field);
}

static inline scr_base *rig_row(rig *r, spfx_entity e, uint64_t script) {
  return spfx_edit(r->world, e, spfx_scripts_type(r->scripts, (spfx_id){script}));
}

#define NUMBER_FIELD(field, value)                                                                           \
  {                                                                                                          \
    .name = field, .kind = SPFX_KIND_F64, .number = { value }                                                \
  }

#endif
