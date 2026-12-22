#include "cook/fixture.h"

atomic_int cooks;
atomic_bool cooks_wait;

typedef struct line_out {
  char text[8192];
  size_t used;
} line_out;

static void add(line_out *out, const char *text, size_t size) {
  size = BAS_MIN(size, sizeof(out->text) - out->used);
  if (size) memcpy(out->text + out->used, text, size);
  out->used += size;
}

static void add_id(line_out *out, spfx_id id) {
  char text[SPFX_ID_TEXT_SIZE] = "none";
  if (id.value) spfx_id_format(id, text);
  add(out, text, strlen(text));
}

static bool run_line(spfx_import *io, const char *word, const char *rest, line_out *out) {
  if (!strcmp(word, "say")) {
    add(out, rest, strlen(rest));
  } else if (!strcmp(word, "read")) {
    size_t size;
    const void *text = spfx_import_read(io, rest, &size);
    add(out, text ? text : "none", text ? size : 4);
  } else if (!strcmp(word, "find") || !strcmp(word, "need")) {
    spfx_id id = spfx_import_find(io, rest);
    if (word[0] == 'n') spfx_import_needs(io, id);
    add_id(out, id);
  } else if (!strcmp(word, "part")) {
    if (!spfx_import_emit(io, rest, SPFX_BLOB_MESH, TEST_LAYOUT, out->text, out->used)) return false;
    out->used = 0;
  } else if (!strcmp(word, "path")) {
    add(out, spfx_import_path(io), strlen(spfx_import_path(io)));
  } else if (!strcmp(word, "id")) {
    add_id(out, spfx_import_asset(io));
  } else if (!strcmp(word, "release")) {
    add(out, spfx_import_release(io) ? "release" : "development", spfx_import_release(io) ? 7 : 11);
  } else if (!strcmp(word, "filter")) {
    const char *value = spfx_import_setting(io, "filter");
    add(out, value ? value : "unset", value ? strlen(value) : 5);
  } else if (!strcmp(word, "warn")) {
    spfx_import_report(io, &(spfx_diag){.severity = SPFX_WARNING, .code = "text.warned", .message = "Look.", .line = 3});
  } else if (!strcmp(word, "fail")) {
    spfx_import_fail(io, "This file says so.", NULL);
    return false;
  } else if (!strcmp(word, "silent")) {
    return false;
  } else if (!strcmp(word, "bad")) {
    return spfx_import_emit(io, "no spaces", SPFX_BLOB_MESH, TEST_LAYOUT, "", 0);
  }
  return true;
}

bool cook_text(spfx_import *io, void *user) {
  (void)user;
  atomic_fetch_add(&cooks, 1);
  while (atomic_load(&cooks_wait)) SDL_Delay(1);
  size_t size;
  const char *source = spfx_import_source(io, &size), *end = source + size;
  line_out out = {.used = 0};
  while (source < end) {
    const char *newline = memchr(source, '\n', (size_t)(end - source));
    char line[512];
    size_t length = (size_t)((newline ? newline : end) - source);
    snprintf(line, sizeof(line), "%.*s", (int)length, source);
    char *space = strchr(line, ' ');
    if (space) *space = 0;
    if (!run_line(io, line, space ? space + 1 : "", &out)) return false;
    source += length + (newline != NULL);
  }
  return spfx_import_emit(io, NULL, SPFX_BLOB_TEXTURE, TEST_LAYOUT, out.text, out.used);
}

static void need_reference(void *user, const spfx_ref *ref, const char *hint) {
  (void)hint;
  char text[128];
  spfx_ref_format(ref, NULL, text, sizeof(text));
  spfx_id id = spfx_import_find(user, text);
  spfx_import_needs(user, id);
}

bool cook_document(spfx_import *io, void *user) {
  atomic_fetch_add(&cooks, 1);
  const spfx_store *store;
  spfx_id doc;
  if (!spfx_import_document(io, &store, &doc)) return false;
  spfx_at root = {.doc = doc};
  char text[256] = "";
  spfx_doc_get_string(store, root, "say", text, sizeof(text));
  const char *uses = spfx_doc_get(store, root, "uses");
  if (uses) prj_each_reference(uses, strlen(uses), need_reference, io);
  if (!strcmp(text, "fail")) {
    spfx_import_fail(io, "This document says so.", NULL);
    return false;
  }
  return spfx_import_emit(io, NULL, user ? SPFX_BLOB_SETTINGS : SPFX_BLOB_SCENE, TEST_LAYOUT, text, strlen(text));
}

void cook_open(fixture *f) {
  static const spfx_importer importers[] = {
      {.name = "text", .version = 1, .extensions = "txt,TXT2", .cook = cook_text},
      {.name = "script", .version = 1, .extensions = "luau", .cook = cook_text},
      {.name = "scene", .version = 1, .document_type = "scene", .cook = cook_document},
      {.name = "settings", .version = 1, .document_type = "project", .cook = cook_document, .user = &cooks}};
  fixture_open(f);
  for (int i = 0; i < BAS_COUNT(importers); i++) CHECK(spfx_project_add_importer(f->project, &importers[i]));
}

spfx_load_state cook_wait(fixture *f, spfx_id id, const void **blob, size_t *size) {
  const spfx_asset_source *source = spfx_project_source(f->project);
  Uint64 end = SDL_GetTicks() + 10000;
  spfx_load_state state;
  while ((state = source->get(source->user, id, blob, size)) == SPFX_LOAD_PENDING && SDL_GetTicks() < end) {
    spfx_project_update(f->project);
    SDL_Delay(1);
  }
  return state;
}

const char *cooked_id(fixture *f, spfx_id id) {
  static char kept[4][8300];
  static int next;
  static const char *const states[] = {"[unknown]", "[pending]", "", "[failed]"};
  const void *blob;
  size_t size;
  spfx_load_state state = cook_wait(f, id, &blob, &size);
  if (state != SPFX_LOAD_READY) return states[state];
  spfx_blob_header head;
  memcpy(&head, blob, sizeof(head));
  CHECK(head.magic == SPFX_BLOB_MAGIC && head.asset.value == id.value && head.layout == TEST_LAYOUT);
  char *out = kept[next++ % 4];
  memcpy(out, (const char *)blob + size - head.payload_size, head.payload_size);
  out[head.payload_size] = 0;
  return out;
}

const char *cooked(fixture *f, const char *path) {
  const spfx_asset_source *source = spfx_project_source(f->project);
  spfx_id id = source->find(source->user, path);
  return id.value ? cooked_id(f, id) : "[not found]";
}

bool named(fixture *f, spfx_id id) {
  const spfx_asset_source *source = spfx_project_source(f->project);
  Uint64 end = SDL_GetTicks() + 10000;
  while (SDL_GetTicks() < end) {
    spfx_id changed;
    while (source->changed(source->user, &changed))
      if (changed.value == id.value) return true;
    SDL_Delay(1);
  }
  return false;
}
