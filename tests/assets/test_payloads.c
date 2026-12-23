// Damaged bytes: cut at every length, changed one at a time, and each rule of asset_format.h broken once.
#include "support.h"

#include "assets/internal.h"

typedef struct outcome {
  ast_state image, mesh, material;
  int reports;
} outcome;

// Loads one blob under id 5 and looks at it as everything. Parts of an accepted mesh must lie inside it.
static outcome load(const uint8_t *bytes, size_t size, uint32_t index_count) {
  heap memory = {0};
  reports said = {0};
  fake *source = fake_create();
  blob copy = {malloc(size ? size : 1), size};
  if (size) memcpy(copy.bytes, bytes, size);
  fake_put(source, 5, SPFX_LOAD_READY, copy);
  spfx_assets *assets = ast_create(&(ast_desc){
      .source = &source->source, .allocator = heap_allocator(&memory), .diag = report_sink(&said)});
  const ast_image *image = ast_get_image(assets, ID(5));
  const ast_mesh *mesh = ast_get_mesh(assets, ID(5));
  const ast_material *material = ast_get_material(assets, ID(5));
  ast_update(assets, true);
  outcome o = {image->state, mesh->state, material->state, said.count};
  CHECK(image->width && image->height);
  for (uint32_t i = 0; i < mesh->part_count; i++)
    CHECK((uint64_t)mesh->parts[i].first_index + mesh->parts[i].index_count <= index_count);
  // A shader needs no layout, so the changed type is only noticed by whoever uses it.
  if (!said.count) ast_get_image(assets, ID(5)), ast_get_mesh(assets, ID(5));
  o.reports = said.count;
  ast_destroy(assets);
  fake_destroy(source);
  CHECK_INT(memory.bytes, 0);
  return o;
}

static bool ready(outcome o) {
  return o.image == AST_READY || o.mesh == AST_READY || o.material == AST_READY;
}

static void damage(blob whole, uint32_t index_count) {
  CHECK(ready(load(whole.bytes, whole.size, index_count)));
  for (size_t size = 0; size < whole.size; size++) {
    outcome o = load(whole.bytes, size, index_count);
    if (ready(o) || !o.reports)
      test_fail(__FILE__, __LINE__, "%zu of %zu bytes were accepted", size, whole.size);
  }
  static const uint8_t flips[] = {0x01, 0x80, 0xff};
  for (size_t at = 0; at < whole.size; at++) {
    for (size_t i = 0; i < sizeof(flips); i++) {
      whole.bytes[at] ^= flips[i];
      outcome o = load(whole.bytes, whole.size, index_count);
      if (!ready(o) && !o.reports) test_fail(__FILE__, __LINE__, "a change at %zu failed silently", at);
      if (ready(o) && at < sizeof(spfx_blob_header))
        test_fail(__FILE__, __LINE__, "a change at %zu of the header was accepted", at);
      whole.bytes[at] ^= flips[i];
    }
  }
  free(whole.bytes);
}

TEST(damaged_pictures_are_refused) {
  damage(image_blob(5, 5, 3, 9), 0);
}

TEST(damaged_meshes_are_refused) {
  blob payload = mesh_payload(6, 2);
  damage(make_blob(SPFX_BLOB_MESH, 5, NULL, 0, payload.bytes, payload.size), 12);
  free(payload.bytes);
}

TEST(damaged_materials_are_refused) {
  spfx_material_payload payload = plain_material(0);
  uint64_t need = 77;
  damage(make_blob(SPFX_BLOB_MATERIAL, 5, NULL, 0, &payload, sizeof(payload)), 0);
  // Needing something else is no damage, but needing an asset without an id is.
  blob b = make_blob(SPFX_BLOB_MATERIAL, 5, &need, 1, &payload, sizeof(payload));
  memset(b.bytes + sizeof(spfx_blob_header), 0, sizeof(need));
  CHECK(load(b.bytes, b.size, 0).material == AST_FAILED);
  memcpy(b.bytes + sizeof(spfx_blob_header), &need, sizeof(need));
  b.bytes[sizeof(spfx_blob_header) + 8] = 1; // The padding.
  CHECK(load(b.bytes, b.size, 0).material == AST_FAILED);
  free(b.bytes);
}

TEST(a_blob_header_must_fit) {
  reports said = {0};
  ast_blob out;
  blob b = material_blob(5, 6);
  spfx_blob_header head;
  memcpy(&head, b.bytes, sizeof(head));
  const spfx_blob_header good = head;
  CHECK(ast_blob_read(ID(5), (spfx_bytes){b.bytes, b.size}, report_sink(&said), &out));
  CHECK(out.need_count == 1 && ast_blob_need(&out, 0).value == 6);
  CHECK(!ast_blob_read(ID(6), (spfx_bytes){b.bytes, b.size}, report_sink(&said), &out));
  CHECK(!ast_blob_read(ID(5), (spfx_bytes){NULL, 0}, report_sink(&said), &out));

  // Sums that would wrap in 32 bits, and more needs than an asset can have.
  uint32_t counts[][2] = {{UINT32_MAX, 56}, {0x20000000, 56}, {1, UINT32_MAX}, {65537, 56}, {1, 0}};
  for (int i = 0; i < 5; i++) {
    head = good;
    head.dep_count = counts[i][0];
    head.payload_size = counts[i][1];
    memcpy(b.bytes, &head, sizeof(head));
    said.count = 0;
    CHECK(!ast_blob_read(ID(5), (spfx_bytes){b.bytes, b.size}, report_sink(&said), &out));
    CHECK_INT(said.count, 1);
  }
  head = good;
  head.layout++;
  memcpy(b.bytes, &head, sizeof(head));
  CHECK(!ast_blob_read(ID(5), (spfx_bytes){b.bytes, b.size}, report_sink(&said), &out));
  CHECK_STR(said.code, "asset.version");
  free(b.bytes);
}

static ast_step image_step(spfx_texture_payload head, size_t size) {
  reports said = {0};
  uint8_t *bytes = calloc(1, size);
  memcpy(bytes, &head, sizeof(head));
  ast_job job = {0};
  ast_step step = ast_image_step(NULL, report_sink(&said), ID(1), (spfx_bytes){bytes, size}, 1000, &job);
  CHECK((step == AST_BROKEN) == (said.count == 1));
  free(bytes);
  return step;
}

TEST(picture_sizes_and_settings_are_checked) {
  CHECK_INT(image_step((spfx_texture_payload){2, 2, 7, 0}, 32), AST_DONE);
  CHECK_INT(image_step((spfx_texture_payload){2, 2, 8, 0}, 32), AST_BROKEN);
  CHECK_INT(image_step((spfx_texture_payload){2, 2, 0, 1}, 32), AST_BROKEN);
  CHECK_INT(image_step((spfx_texture_payload){0, 2, 0, 0}, 16), AST_BROKEN);
  CHECK_INT(image_step((spfx_texture_payload){2, 0, 0, 0}, 16), AST_BROKEN);
  CHECK_INT(image_step((spfx_texture_payload){16384, 1, 0, 0}, 16 + 65536), AST_DONE);
  CHECK_INT(image_step((spfx_texture_payload){16385, 1, 0, 0}, 16 + 65540), AST_BROKEN);
  CHECK_INT(image_step((spfx_texture_payload){65536, 65536, 0, 0}, 16), AST_BROKEN); // 0 bytes in 32 bits.
  CHECK_INT(image_step((spfx_texture_payload){2, 2, 0, 0}, 33), AST_BROKEN);
}

static ast_step mesh_steps(blob payload) {
  reports said = {0};
  spfx_bytes bytes = {payload.bytes, payload.size};
  ast_job job = {0};
  ast_step step = AST_MORE;
  while (step == AST_MORE) step = ast_mesh_step(NULL, report_sink(&said), ID(1), bytes, 100, &job);
  CHECK((step == AST_BROKEN) == (said.count == 1));
  return step;
}

// Changes one 32-bit value of a good mesh and expects a refusal.
static void refuse_mesh(size_t offset, uint32_t value) {
  blob b = mesh_payload(6, 2);
  memcpy(b.bytes + offset, &value, sizeof(value));
  if (mesh_steps(b) != AST_BROKEN)
    test_fail(__FILE__, __LINE__, "a mesh with %u at %zu was accepted", value, offset);
  free(b.bytes);
}

TEST(mesh_ranges_and_values_are_checked) {
  blob good = mesh_payload(6, 2);
  CHECK_INT(mesh_steps(good), AST_DONE);
  spfx_mesh_payload m;
  memcpy(&m, good.bytes, sizeof(m));
  free(good.bytes);

  refuse_mesh(offsetof(spfx_mesh_payload, vertex_count), 0);
  refuse_mesh(offsetof(spfx_mesh_payload, vertex_count), 0x0aaaaaab); // Times 24 wraps to 8.
  refuse_mesh(offsetof(spfx_mesh_payload, vertex_count), 5);          // The last index has no point then.
  refuse_mesh(offsetof(spfx_mesh_payload, index_count), 0);
  refuse_mesh(offsetof(spfx_mesh_payload, index_count), 11);
  refuse_mesh(offsetof(spfx_mesh_payload, index_count), 0x80000001);
  refuse_mesh(offsetof(spfx_mesh_payload, part_count), 0);
  refuse_mesh(offsetof(spfx_mesh_payload, part_count), SPFX_MESH_MAX_PARTS + 1);
  refuse_mesh(offsetof(spfx_mesh_payload, zero), 1);
  refuse_mesh(offsetof(spfx_mesh_payload, zero2), 1);
  const size_t offsets[] = {offsetof(spfx_mesh_payload, parts_offset),
                            offsetof(spfx_mesh_payload, vertices_offset),
                            offsetof(spfx_mesh_payload, indices_offset)};
  for (int i = 0; i < 3; i++) {
    refuse_mesh(offsets[i], 0);
    refuse_mesh(offsets[i], (uint32_t)good.size);
    refuse_mesh(offsets[i], UINT32_MAX - 3);
  }
  const uint32_t not_a_number = 0x7fc00000, infinite = 0x7f800000, minus_one = 0xbf800000;
  refuse_mesh(offsetof(spfx_mesh_payload, min), not_a_number);
  refuse_mesh(offsetof(spfx_mesh_payload, max), infinite);
  refuse_mesh(offsetof(spfx_mesh_payload, max) + 4, minus_one);
  refuse_mesh(m.vertices_offset + 24, not_a_number);
  refuse_mesh(m.parts_offset, 12);             // The first part starts at the end.
  refuse_mesh(m.parts_offset, UINT32_MAX - 2); // Its end wraps.
  refuse_mesh(m.parts_offset + 4, 0);
  refuse_mesh(m.parts_offset + 4, 4);
  refuse_mesh(m.parts_offset + 4, 15);
  refuse_mesh(m.indices_offset, 6);
  refuse_mesh(m.indices_offset + 20, 0xffff0000);
}

TEST(meshes_use_wide_indices_only_when_needed) {
  for (uint32_t count = 65535; count <= 65537; count++) {
    blob b = mesh_payload(count, 1);
    CHECK_INT(mesh_steps(b), AST_DONE);
    spfx_mesh_payload m;
    memcpy(&m, b.bytes, sizeof(m));
    CHECK(ast_mesh_wide(&m) == (count > 65536));
    free(b.bytes);
  }
}

TEST(material_values_are_checked) {
  const spfx_material_payload good = plain_material(3);
  spfx_material_payload bad[10];
  for (int i = 0; i < 10; i++) bad[i] = good;
  bad[0].roughness = NAN;
  bad[1].roughness = 1.5f;
  bad[2].metallic = -0.1f;
  bad[3].color.g = INFINITY;
  bad[4].color.a = 2;
  bad[5].emissive.b = -1;
  bad[6].emissive.a = NAN;
  bad[7].flags = 4;
  bad[8].zero = 1;
  bad[9].color.r = NAN;
  ast_material out;
  reports said = {0};
  CHECK(ast_material_read(report_sink(&said), ID(1), (spfx_bytes){&good, sizeof(good)}, &out));
  CHECK_NEAR(out.emissive.r, 4, 0);
  CHECK_INT(out.image.value, 3);
  CHECK_INT(said.count, 0);
  for (int i = 0; i < 10; i++)
    if (ast_material_read(report_sink(&said), ID(1), (spfx_bytes){&bad[i], sizeof(bad[i])}, &out))
      test_fail(__FILE__, __LINE__, "material %d was accepted", i);
  CHECK_INT(said.count, 10);
}
