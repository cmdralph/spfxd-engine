// Feeds arbitrary bytes to the model importer. Beyond not crashing, a failure must be explained, and what a
// success sends must be what the runtime's loader expects: indices that point at points that are there.
#include "import/import.h"

#include <math.h>
#include <stddef.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

// One input. Whatever a model asks for beside it is its own bytes again, which is enough to read past most
// ends.
typedef struct run {
  spfx_bytes file;
  int reports, sent;
} run;

static void count_report(void *user, const spfx_diag *diag) {
  if (diag->code && diag->message && diag->message[0]) ((run *)user)->reports++;
}

static const void *read_file(void *user, const char *path, size_t *size) {
  (void)path;
  const run *r = user;
  *size = r->file.len;
  return r->file.ptr;
}

static spfx_id find(void *user, const char *path) {
  (void)user;
  return (spfx_id){path[0] == 'm' ? 7u : 0};
}

static void needs(void *user, spfx_id asset) {
  (void)user;
  if (!asset.value) __builtin_trap();
}

static void check_mesh(spfx_bytes payload) {
  spfx_mesh_payload head;
  if (payload.len < sizeof(head)) __builtin_trap();
  memcpy(&head, payload.ptr, sizeof(head));
  size_t wide = head.vertex_count > 65536 ? 4 : 2;
  if (head.parts_offset + (size_t)head.part_count * sizeof(spfx_mesh_part) > head.vertices_offset ||
      head.vertices_offset + (size_t)head.vertex_count * sizeof(spfx_mesh_vertex) > head.indices_offset ||
      head.indices_offset + (size_t)head.index_count * wide != payload.len || !head.part_count ||
      head.part_count > SPFX_MESH_MAX_PARTS)
    __builtin_trap();
  for (uint32_t i = 0; i < head.index_count; i++) {
    uint32_t index = 0;
    memcpy(&index, (const uint8_t *)payload.ptr + head.indices_offset + i * wide, wide);
    if (index >= head.vertex_count) __builtin_trap();
  }
  for (uint32_t i = 0; i < head.vertex_count; i++) {
    spfx_mesh_vertex v;
    memcpy(&v, (const uint8_t *)payload.ptr + head.vertices_offset + i * sizeof(v), sizeof(v));
    for (int k = 0; k < 3; k++)
      if (!isfinite(v.position[k])) __builtin_trap();
  }
}

static bool emit(void *user, const char *part, spfx_blob_type type, uint64_t layout, spfx_bytes payload) {
  (void)part;
  (void)layout;
  ((run *)user)->sent++;
  if (type == SPFX_BLOB_MESH) check_mesh(payload);
  if (type == SPFX_BLOB_MATERIAL) {
    spfx_material_payload m;
    if (payload.len != sizeof(m)) __builtin_trap();
    memcpy(&m, payload.ptr, sizeof(m));
    if (!(m.roughness >= 0 && m.roughness <= 1) || !(m.metallic >= 0 && m.metallic <= 1) ||
        !(m.color.a >= 0 && m.color.a <= 1))
      __builtin_trap();
  }
  return true;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  run r = {.file = {data, size}};
  imp_model_io io = {
      .user = &r, .read = read_file, .find = find, .needs = needs, .emit = emit, .diag = {count_report, &r}};
  bool good = imp_model_cook(r.file, "models/fuzz.glb", (spfx_id){1}, 1, &io);
  if (good ? !r.sent : !r.reports) __builtin_trap();
  return 0;
}
