// The calls importers use. All may come from a worker thread and touch only their own import.
#include "import/cook.h"

#include <SDL3/SDL.h>

static spfx_allocator heap_of(void) {
  return bas_allocator_or_default((spfx_allocator){0});
}

static char *copy_text(const char *text) {
  if (!text) return NULL;
  size_t size = strlen(text) + 1;
  return memcpy(bas_alloc(heap_of(), size), text, size);
}

// ---- What a cook may see ----

// Asking leaves a trace, although nothing changes for the caller.
static spfx_import *traced(const spfx_import *io) {
  return (spfx_import *)(uintptr_t)io;
}

const char *spfx_import_path(const spfx_import *io) {
  cok_ask_for(traced(io), COK_ASK_PATH, "", true);
  return io->path;
}

spfx_id spfx_import_asset(const spfx_import *io) {
  cok_ask_for(traced(io), COK_ASK_ASSET, "", true);
  return io->asset;
}

bool spfx_import_release(const spfx_import *io) {
  return io->target.release;
}

const void *spfx_import_source(const spfx_import *io, size_t *size) {
  if (size) *size = io->document ? 0 : io->source.size;
  return io->document ? NULL : io->source.bytes;
}

bool spfx_import_document(const spfx_import *io, const spfx_store **store, spfx_id *doc) {
  *store = io->document ? io->project->store : NULL;
  *doc = io->document ? io->asset : (spfx_id){0};
  return io->document;
}

const char *spfx_import_setting(const spfx_import *io, const char *key) {
  for (int i = 0; i < io->settings.count; i++)
    if (!strcmp(io->settings.items[i].key, key)) return io->settings.items[i].value;
  return NULL;
}

const void *spfx_import_read(spfx_import *io, const char *path, size_t *size) {
  char normal[TLS_PATH_MAX + 1];
  if (size) *size = 0;
  if (!path || tls_path_normalise(bas_str(path), normal) || prj_ignored(normal)) return NULL;
  const cok_ask *asked = cok_ask_for(io, COK_ASK_READ, normal, true);
  if (size) *size = asked->data.size;
  return asked->data.bytes;
}

spfx_id spfx_import_find(spfx_import *io, const char *path) {
  return path ? cok_answer_id(cok_ask_for(io, COK_ASK_FIND, path, true)) : (spfx_id){0};
}

// ---- What it makes ----

bool cok_part_valid(const char *part) {
  size_t len = strlen(part);
  if (len >= sizeof(((spfx_ref *)0)->part)) return false;
  for (size_t i = 0; i < len; i++) {
    char c = part[i];
    if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' ||
          c == '.' || c == '/' || c == '-'))
      return false;
  }
  return true;
}

static uint8_t *build_blob(spfx_id id, spfx_blob_type type, uint64_t layout, const spfx_id *needs, int count,
                           const void *payload, size_t size, size_t *total) {
  size_t start = (sizeof(spfx_blob_header) + (size_t)count * sizeof(spfx_id) + 15) & ~(size_t)15;
  spfx_blob_header head = {.magic = SPFX_BLOB_MAGIC,
                           .version = SPFX_BLOB_VERSION,
                           .type = (uint16_t)type,
                           .asset = id,
                           .layout = layout,
                           .payload_size = (uint32_t)size,
                           .dep_count = (uint32_t)count};
  spfx_allocator a = heap_of();
  // Asked for directly: too little memory for a huge image is no reason to end the program.
  uint8_t *blob = size <= UINT32_MAX ? a.fn(a.user, NULL, 0, start + size) : NULL;
  if (!blob) return NULL;
  memset(blob, 0, start);
  memcpy(blob, &head, sizeof(head));
  if (count) memcpy(blob + sizeof(head), needs, (size_t)count * sizeof(spfx_id));
  if (size) memcpy(blob + start, payload, size);
  *total = start + size;
  return blob;
}

static void too_large(spfx_import *io) {
  spfx_import_fail(io, "The result is too large for the memory or for one asset (4 GiB).",
                   "Make the file smaller.");
}

void spfx_import_needs(spfx_import *io, spfx_id asset) {
  if (!asset.value) return;
  for (int i = 0; i < io->needs.count; i++)
    if (io->needs.items[i].value == asset.value) return;
  BAS_PUSH(heap_of(), &io->needs, asset);
}

void cok_place_last_needs(spfx_import *io) {
  if (!io->needs.count || !io->result->outputs.count) return;
  cok_output *last = &io->result->outputs.items[io->result->outputs.count - 1];
  spfx_blob_header head;
  memcpy(&head, last->blob, sizeof(head));
  BAS_ARRAY(spfx_id) all = {0};
  BAS_RESERVE(heap_of(), &all, (int)head.dep_count + io->needs.count);
  if (head.dep_count) memcpy(all.items, last->blob + sizeof(head), head.dep_count * sizeof(spfx_id));
  all.count = (int)head.dep_count;
  for (int i = 0; i < io->needs.count; i++) {
    bool there = false;
    for (int k = 0; k < all.count && !there; k++) there = all.items[k].value == io->needs.items[i].value;
    if (!there) all.items[all.count++] = io->needs.items[i];
  }
  size_t size;
  uint8_t *blob = build_blob(last->id, last->type, head.layout, all.items, all.count,
                             last->blob + last->size - head.payload_size, head.payload_size, &size);
  if (blob) {
    bas_free(heap_of(), last->blob, last->size);
    last->blob = blob;
    last->size = size;
  } else {
    too_large(io);
  }
  BAS_ARRAY_FREE(heap_of(), &all);
}

bool spfx_import_emit(spfx_import *io, const char *part, spfx_blob_type type, uint64_t layout,
                      const void *payload, size_t size) {
  cok_result *result = io->result;
  if (!part) part = "";
  bool twice = false;
  for (int i = 0; i < result->outputs.count; i++) twice |= !strcmp(result->outputs.items[i].part, part);
  if (!cok_part_valid(part) || twice || !type) {
    char message[256];
    SDL_snprintf(message, sizeof(message), "The importer made a part with %s: \"%.80s\".",
                 twice ? "a name it already used" : "an unusable name or type", part);
    spfx_import_fail(io, message, NULL);
    return false;
  }
  cok_output output = {.type = type, .id = part[0] ? spfx_id_derive_name(io->asset, part) : io->asset};
  SDL_strlcpy(output.part, part, sizeof(output.part));
  output.blob = build_blob(output.id, type, layout, io->needs.items, io->needs.count, payload, size,
                           &output.size);
  if (!output.blob) {
    too_large(io);
    return false;
  }
  io->needs.count = 0;
  BAS_PUSH(heap_of(), &result->outputs, output);
  return true;
}

// ---- What is wrong ----

void spfx_import_report(spfx_import *io, const spfx_diag *diag) {
  cok_note note = {.severity = diag->severity,
                   .code = copy_text(diag->code),
                   .message = copy_text(diag->message ? diag->message : "Something is wrong with this file."),
                   .hint = copy_text(diag->hint),
                   .object = diag->object,
                   .line = BAS_MAX(diag->line, 0),
                   .column = BAS_MAX(diag->column, 0)};
  BAS_PUSH(heap_of(), &io->result->notes, note);
  if (diag->severity == SPFX_ERROR) io->failed = true;
}

void spfx_import_fail(spfx_import *io, const char *message, const char *hint) {
  spfx_import_report(
      io, &(spfx_diag){.severity = SPFX_ERROR, .code = "cook.failed", .message = message, .hint = hint});
}
