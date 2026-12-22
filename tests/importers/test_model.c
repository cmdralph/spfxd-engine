// Models are built here: a square of two triangles with a material and a picture, with each test changing
// the part of the description it is about.
#include "support.h"

typedef struct quad {
  const char *nodes;       // JSON array.
  const char *scene_nodes; // JSON array.
  const char *meshes;      // JSON array.
  const char *materials;   // JSON array.
  const char *extra;       // More members of the top object, each ending in a comma.
  const char *buffer;      // Members of the one buffer.
  const float *positions;  // 4 points.
  const uint16_t *indices; // 6.
  bool own_pictures;       // `extra` has the textures and images.
  int points;              // Of one more list of points that has no data.
} quad;

static const float SQUARE[12] = {0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0};
static const float UVS[8] = {0, 1, 1, 1, 1, 0, 0, 0};
static const float NORMALS[12] = {0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1};
static const uint16_t TRIANGLES[6] = {0, 1, 2, 0, 2, 3};

#define PRIMITIVE "{\"attributes\":{\"POSITION\":0,\"TEXCOORD_0\":1},\"indices\":2,\"material\":0}"
#define BODY      "{\"name\":\"Body\",\"primitives\":[" PRIMITIVE "]}"
#define ONE_NODE  "[{\"name\":\"Body\",\"mesh\":0}]"
#define WOOD                                                                                                 \
  "{\"name\":\"Wood\",\"pbrMetallicRoughness\":{\"baseColorFactor\":[1,0.5,0,1],"                            \
  "\"metallicFactor\":0,\"roughnessFactor\":0.5,\"baseColorTexture\":{\"index\":0}}}"

#define PICTURE                                                                                              \
  "\"textures\":[{\"source\":0,\"sampler\":0}],"                                                             \
  "\"images\":[{\"name\":\"pic\",\"bufferView\":4,\"mimeType\":\"image/png\"}],"

// Layout of the binary chunk: positions, texture coordinates, indices (and two bytes of space), normals, PNG.
enum { AT_UV = 48, AT_INDICES = 80, AT_NORMALS = 92, AT_PICTURE = 140 };

static bytes quad_glb(quad q) {
  static const uint8_t PIXELS[2 * 2 * 4] = {255, 0, 0,   255, 0,   255, 0,   255,
                                            0,   0, 255, 255, 255, 255, 255, 255};
  bytes png = png_make(2, 2, PIXELS);
  uint8_t *bin = calloc(1, AT_PICTURE + png.size);
  memcpy(bin, q.positions ? q.positions : SQUARE, 48);
  memcpy(bin + AT_UV, UVS, 32);
  memcpy(bin + AT_INDICES, q.indices ? q.indices : TRIANGLES, 12);
  memcpy(bin + AT_NORMALS, NORMALS, 48);
  memcpy(bin + AT_PICTURE, png.ptr, png.size);
  char buffer[64];
  snprintf(buffer, sizeof(buffer), "\"byteLength\":%zu", AT_PICTURE + png.size);
  char points[128] = "";
  if (q.points)
    snprintf(points, sizeof(points),
             ",{\"componentType\":5126,\"count\":%d,\"type\":\"VEC3\",\"min\":[0,0,0],\"max\":[0,0,0]}",
             q.points);
  char *json = malloc(8192);
  snprintf(json, 8192,
           "{\"asset\":{\"version\":\"2.0\"},%s\"scene\":0,\"scenes\":[{\"nodes\":%s}],\"nodes\":%s,"
           "\"meshes\":%s,\"materials\":%s,%s"
           "\"samplers\":[{\"magFilter\":9728,\"wrapS\":33071,\"wrapT\":33071}],"
           "\"accessors\":["
           "{\"bufferView\":0,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\",\"min\":[0,0,0],"
           "\"max\":[1,1,0]},"
           "{\"bufferView\":1,\"componentType\":5126,\"count\":4,\"type\":\"VEC2\"},"
           "{\"bufferView\":2,\"componentType\":5123,\"count\":6,\"type\":\"SCALAR\"},"
           "{\"bufferView\":3,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"}%s],"
           "\"bufferViews\":[{\"buffer\":0,\"byteLength\":48},"
           "{\"buffer\":0,\"byteOffset\":48,\"byteLength\":32},"
           "{\"buffer\":0,\"byteOffset\":80,\"byteLength\":12},"
           "{\"buffer\":0,\"byteOffset\":92,\"byteLength\":48},"
           "{\"buffer\":0,\"byteOffset\":140,\"byteLength\":%zu}],"
           "\"buffers\":[{%s}]}",
           q.extra ? q.extra : "", q.scene_nodes ? q.scene_nodes : "[0]", q.nodes ? q.nodes : ONE_NODE,
           q.meshes ? q.meshes : "[" BODY "]", q.materials ? q.materials : "[" WOOD "]",
           q.own_pictures ? "" : PICTURE, points, png.size, q.buffer ? q.buffer : buffer);
  bytes glb = glb_make(json, bin, AT_PICTURE + png.size);
  free(json);
  free(bin);
  free(png.ptr);
  return glb;
}

static record *cooked(quad q, bool expected) {
  record *r = record_new();
  bytes glb = quad_glb(q);
  bool good = record_cook(r, glb, "models/a.glb", 1);
  if (good != expected) test_fail(__FILE__, __LINE__, "cook gave %d: %s", good, r->reports.message);
  free(glb.ptr);
  return r;
}

static spfx_mesh_payload mesh_head(const emitted *e) {
  spfx_mesh_payload head = {0};
  if (e) memcpy(&head, e->payload.ptr, sizeof(head));
  return head;
}

static spfx_mesh_vertex mesh_vertex(const emitted *e, uint32_t i) {
  spfx_mesh_vertex v = {0};
  if (e) memcpy(&v, e->payload.ptr + mesh_head(e).vertices_offset + i * sizeof(v), sizeof(v));
  return v;
}

static uint32_t mesh_index(const emitted *e, uint32_t i) {
  uint16_t index = 0;
  if (e) memcpy(&index, e->payload.ptr + mesh_head(e).indices_offset + i * 2, sizeof(index));
  return index;
}

TEST(a_model_becomes_parts_the_loader_takes) {
  record *r = cooked((quad){0}, true);
  CHECK_INT(r->reports.count, 0);
  CHECK_INT(r->count, 4);
  CHECK_STR(r->items[0].part, "image/pic");
  CHECK_STR(r->items[1].part, "material/Wood");
  CHECK_STR(r->items[2].part, "mesh/Body");
  CHECK_STR(r->items[3].part, "");
  CHECK_INT(r->items[1].need_count, 1);
  CHECK_INT(r->items[1].needs[0].value, part_id("image/pic").value);
  CHECK_INT(r->items[2].need_count, 1);
  CHECK_INT(r->items[2].needs[0].value, part_id("material/Wood").value);
  CHECK_INT(r->items[3].need_count, 1);

  loaded *l = loaded_new(r);
  const ast_mesh *mesh = ast_get_mesh(l->assets, part_id("mesh/Body"));
  const ast_mesh *whole = ast_get_mesh(l->assets, MODEL_ASSET);
  const ast_material *material = ast_get_material(l->assets, part_id("material/Wood"));
  const ast_image *image = ast_get_image(l->assets, part_id("image/pic"));
  ast_update(l->assets, true);
  CHECK_INT(l->reports.count, 0);
  CHECK_INT(mesh->state, AST_READY);
  CHECK_INT(whole->state, AST_READY);
  CHECK_INT(mesh->part_count, 1);
  CHECK_INT(mesh->parts[0].material.value, part_id("material/Wood").value);
  CHECK_INT(mesh->parts[0].index_count, 6);
  CHECK_NEAR(mesh->max.x, 1, 0);
  CHECK_NEAR(mesh->max.y, 1, 0);
  CHECK_NEAR(mesh->min.x, 0, 0);
  CHECK_INT(material->state, AST_READY);
  CHECK_INT(material->image.value, part_id("image/pic").value);
  CHECK_NEAR(material->roughness, 0.5, 1e-6);
  CHECK_NEAR(material->metallic, 0, 0);
  CHECK_NEAR(material->color.r, 1, 1e-4);
  CHECK_NEAR(material->color.g, 0.7354, 1e-3); // Linear 0.5 as a colour picker shows it.
  CHECK_INT(image->state, AST_READY);
  CHECK_INT(image->width, 2);
  CHECK_INT(image->flags, SPFX_TEXTURE_SHARP); // Nearest and clamped.
  loaded_free(l);
  record_free(r);
}

TEST(missing_normals_give_flat_triangles) {
  record *r = cooked((quad){0}, true);
  const emitted *mesh = record_part(r, "mesh/Body");
  CHECK_INT(mesh_head(mesh).vertex_count, 6);
  CHECK_INT(mesh_head(mesh).index_count, 6);
  for (uint32_t i = 0; i < 6; i++) {
    spfx_mesh_vertex v = mesh_vertex(mesh, i);
    CHECK_INT(v.normal[0], 0);
    CHECK_INT(v.normal[1], 0);
    CHECK_INT(v.normal[2], 127);
  }
  record_free(r);
}

TEST(an_objects_place_is_baked_into_its_points_and_normals) {
  // Moved, stretched and turned a quarter around x, so the square lies flat and faces up.
  record *r = cooked(
      (quad){.meshes = "[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":3},\"indices\":2}]}]",
             .nodes = "[{\"name\":\"Floor\",\"mesh\":0,\"translation\":[10,0,0],"
                      "\"rotation\":[-0.70710678,0,0,0.70710678],\"scale\":[2,3,1]}]"},
      true);
  const emitted *mesh = record_part(r, "mesh/Floor"); // Named after the object.
  CHECK(mesh != NULL);
  CHECK_INT(mesh_head(mesh).vertex_count, 4);
  spfx_mesh_vertex far = mesh_vertex(mesh, 2);
  CHECK_NEAR(far.position[0], 12, 1e-5);
  CHECK_NEAR(far.position[1], 0, 1e-5);
  CHECK_NEAR(far.position[2], -3, 1e-5);
  CHECK_INT(far.normal[0], 0);
  CHECK_INT(far.normal[1], 127);
  CHECK_INT(far.normal[2], 0);
  CHECK_INT(mesh_head(mesh).part_count, 1);
  record_free(r);
}

TEST(a_mirrored_object_keeps_its_front_in_front) {
  record *r = cooked((quad){.nodes = "[{\"mesh\":0,\"scale\":[-1,1,1]}]"}, true);
  const emitted *mesh = record_part(r, "mesh/Body");
  for (uint32_t i = 0; i < 6; i++) CHECK_INT(mesh_vertex(mesh, i).normal[2], 127);
  CHECK_NEAR(mesh_head(mesh).min[0], -1, 0);
  // Each triangle still turns anticlockwise seen from the front.
  for (uint32_t t = 0; t < 2; t++) {
    spfx_mesh_vertex v[3];
    for (uint32_t i = 0; i < 3; i++) v[i] = mesh_vertex(mesh, mesh_index(mesh, t * 3 + i));
    float area = (v[1].position[0] - v[0].position[0]) * (v[2].position[1] - v[0].position[1]) -
                 (v[1].position[1] - v[0].position[1]) * (v[2].position[0] - v[0].position[0]);
    CHECK(area > 0);
  }
  record_free(r);
}

TEST(objects_that_share_a_mesh_are_baked_into_one_part) {
  record *r = cooked(
      (quad){.nodes = "[{\"mesh\":0},{\"mesh\":0,\"translation\":[5,0,0]}]", .scene_nodes = "[0,1]"}, true);
  const emitted *mesh = record_part(r, "mesh/Body");
  CHECK_INT(mesh_head(mesh).index_count, 12);
  CHECK_INT(mesh_head(mesh).part_count, 1);
  CHECK_NEAR(mesh_head(mesh).max[0], 6, 0);
  CHECK_INT(mesh_head(record_part(r, NULL)).index_count, 12);
  record_free(r);
}

TEST(a_part_keeps_its_name_when_other_things_change) {
  record *before = cooked((quad){0}, true);
  record *after =
      cooked((quad){.meshes = "[{\"name\":\"New\",\"primitives\":[" PRIMITIVE "]}," BODY "," BODY "]",
                    .materials = "[" WOOD ",{\"name\":\"Wood\"},{}]",
                    .nodes = "[{\"mesh\":0},{\"mesh\":1},{\"mesh\":2}]",
                    .scene_nodes = "[0,1,2]"},
             true);
  CHECK(record_part(before, "mesh/Body") != NULL);
  CHECK(record_part(after, "mesh/Body") != NULL);
  CHECK(record_part(after, "mesh/Body.2") != NULL);
  CHECK(record_part(after, "mesh/New") != NULL);
  CHECK(record_part(after, "material/Wood") != NULL);
  CHECK(record_part(after, "material/Wood.2") != NULL);
  CHECK(record_part(after, "material/material2") != NULL);
  const emitted *a = record_part(before, "mesh/Body"), *b = record_part(after, "mesh/Body");
  CHECK_INT(a->payload.size, b->payload.size);
  CHECK(!memcmp(a->payload.ptr, b->payload.ptr, a->payload.size));
  record_free(before);
  record_free(after);
}

TEST(the_scale_setting_multiplies_every_point) {
  record *r = record_new();
  bytes glb = quad_glb((quad){0});
  CHECK(record_cook(r, glb, "models/a.glb", 0.5f));
  CHECK_NEAR(mesh_head(record_part(r, "mesh/Body")).max[1], 0.5, 0);
  free(glb.ptr);
  record_free(r);
}

TEST(values_outside_what_is_possible_are_brought_into_range) {
  record *r = cooked((quad){.materials = "[{\"name\":\"Odd\",\"doubleSided\":true,\"alphaMode\":\"BLEND\","
                                         "\"emissiveFactor\":[-1,0,2],\"pbrMetallicRoughness\":{"
                                         "\"baseColorFactor\":[2,-1,0,7],\"roughnessFactor\":4}}]"},
                     true);
  CHECK(reported(&r->reports, "import.model-material-range"));
  CHECK(strstr(r->reports.message, "Odd"));
  spfx_material_payload m;
  memcpy(&m, record_part(r, "material/Odd")->payload.ptr, sizeof(m));
  CHECK_NEAR(m.color.r, 1, 0);
  CHECK_NEAR(m.color.g, 0, 0);
  CHECK_NEAR(m.color.a, 1, 0);
  CHECK_NEAR(m.roughness, 1, 0);
  CHECK_NEAR(m.emissive.r, 0, 0);
  CHECK(m.emissive.b > 1);
  CHECK_INT(m.flags, SPFX_MATERIAL_DOUBLE_SIDED | SPFX_MATERIAL_CUTOUT);
  loaded *l = loaded_new(r);
  const ast_material *material = ast_get_material(l->assets, part_id("material/Odd"));
  ast_update(l->assets, true);
  CHECK_INT(material->state, AST_READY);
  CHECK_INT(l->reports.count, 0);
  loaded_free(l);
  record_free(r);
}

// ---- Files ----

static void refused(quad q, const char *code) {
  record *r = cooked(q, false);
  if (!reported(&r->reports, code))
    test_fail(__FILE__, __LINE__, "expected %s, got %s: %s", code, r->reports.codes, r->reports.message);
  CHECK(r->reports.errors >= 1);
  CHECK(record_part(r, NULL) == NULL);
  record_free(r);
}

TEST(a_file_outside_the_project_is_refused_and_never_read) {
  static const char *const OUTSIDE[] = {"../../secret.bin",      "..%2F..%2Fsecret.bin",  "/etc/passwd",
                                        "file:///etc/passwd",    "x/../../../secret.bin", "C:\\\\secret.bin",
                                        "..\\\\..\\\\secret.bin"};
  for (size_t i = 0; i < sizeof(OUTSIDE) / sizeof(OUTSIDE[0]); i++) {
    char buffer[128];
    snprintf(buffer, sizeof(buffer), "\"byteLength\":200,\"uri\":\"%s\"", OUTSIDE[i]);
    record *r = record_new();
    static const uint8_t SECRET[256] = {0};
    record_file(r, "../secret.bin", SECRET, sizeof(SECRET));
    record_file(r, "secret.bin", SECRET, sizeof(SECRET));
    // Without a binary chunk, so that the buffer has to come from its address.
    char json[512];
    snprintf(json, sizeof(json), "{\"asset\":{\"version\":\"2.0\"},\"buffers\":[{%s}]}", buffer);
    bytes glb = glb_make(json, NULL, 0);
    CHECK(!record_cook(r, glb, "models/a.glb", 1));
    CHECK(reported(&r->reports, "import.model-outside"));
    CHECK_STR(r->asked, "");
    CHECK_INT(r->count, 0);
    free(glb.ptr);
    record_free(r);
  }
}

TEST(a_file_next_to_the_model_is_read_through_the_project) {
  uint8_t data[92];
  memcpy(data, SQUARE, 48);
  memcpy(data + AT_UV, UVS, 32);
  memcpy(data + AT_INDICES, TRIANGLES, 12);
  static const char GLTF[] =
      "{\"asset\":{\"version\":\"2.0\"},\"nodes\":[{\"mesh\":0}],\"meshes\":[{\"name\":\"Plane\","
      "\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":1,\"material\":0}]}],"
      "\"materials\":[{\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":0}}}],"
      "\"textures\":[{\"source\":0}],\"images\":[{\"uri\":\"../art/pic%20a.png\"}],"
      "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\","
      "\"min\":[0,0,0],\"max\":[1,1,0]},{\"bufferView\":1,\"componentType\":5123,\"count\":6,"
      "\"type\":\"SCALAR\"}],\"bufferViews\":[{\"buffer\":0,\"byteLength\":48},"
      "{\"buffer\":0,\"byteOffset\":80,\"byteLength\":12}],"
      "\"buffers\":[{\"byteLength\":92,\"uri\":\"data/./a.bin\"}]}";
  record *r = record_new();
  record_file(r, "models/data/a.bin", data, sizeof(data));
  r->assets[r->asset_count].path = "art/pic a.png";
  r->assets[r->asset_count++].id = 77;
  CHECK(record_cook(r, (bytes){(uint8_t *)(uintptr_t)GLTF, sizeof(GLTF) - 1}, "models/a.gltf", 1));
  CHECK_STR(r->asked, "models/data/a.bin ");
  // The picture is the project's own asset, so nothing is emitted for it.
  CHECK_INT(r->count, 3);
  spfx_material_payload m;
  memcpy(&m, record_part(r, "material/material0")->payload.ptr, sizeof(m));
  CHECK_INT(m.image.value, 77);
  CHECK_INT(record_part(r, "material/material0")->needs[0].value, 77);
  record_free(r);

  r = record_new();
  record_file(r, "models/data/a.bin", data, sizeof(data));
  CHECK(!record_cook(r, (bytes){(uint8_t *)(uintptr_t)GLTF, sizeof(GLTF) - 1}, "models/a.gltf", 1));
  CHECK(reported(&r->reports, "import.model-missing-file")); // The picture.
  record_free(r);

  r = record_new();
  record_file(r, "models/data/a.bin", data, 40);
  CHECK(!record_cook(r, (bytes){(uint8_t *)(uintptr_t)GLTF, sizeof(GLTF) - 1}, "models/a.gltf", 1));
  CHECK(reported(&r->reports, "import.model-damaged"));
  record_free(r);

  r = record_new();
  CHECK(!record_cook(r, (bytes){(uint8_t *)(uintptr_t)GLTF, sizeof(GLTF) - 1}, "models/a.gltf", 1));
  CHECK(reported(&r->reports, "import.model-missing-file")); // The buffer.
  record_free(r);
}

// ---- Damage ----

TEST(a_triangle_that_uses_a_missing_point_is_refused) {
  static const uint16_t BEYOND[6] = {0, 1, 4, 0, 2, 3};
  refused((quad){.indices = BEYOND}, "import.model-damaged");
}

TEST(a_point_that_is_not_a_number_is_refused) {
  float positions[12];
  memcpy(positions, SQUARE, sizeof(positions));
  positions[4] = NAN;
  refused((quad){.positions = positions}, "import.model-point");
}

TEST(a_model_with_nothing_to_draw_is_refused) {
  refused((quad){.meshes = "[{\"name\":\"Wire\",\"primitives\":[{\"mode\":1,\"attributes\":"
                           "{\"POSITION\":0},\"indices\":2}]}]"},
          "import.model-empty");
}

TEST(an_extension_that_cannot_be_read_is_named) {
  record *r = cooked((quad){.extra = "\"extensionsRequired\":[\"KHR_draco_mesh_compression\"],"
                                     "\"extensionsUsed\":[\"KHR_draco_mesh_compression\"],"},
                     false);
  CHECK(reported(&r->reports, "import.model-unsupported"));
  CHECK(strstr(r->reports.message, "KHR_draco_mesh_compression"));
  record_free(r);
}

TEST(data_that_lies_about_its_size_is_refused) {
  refused((quad){.buffer = "\"byteLength\":4000000"}, "import.model-damaged");
  refused((quad){.buffer = "\"byteLength\":48"}, "import.model-damaged");
  refused((quad){.meshes = "[{\"primitives\":[{\"attributes\":{\"POSITION\":2},\"indices\":2}]}]"},
          "import.model-damaged");
  refused((quad){.nodes = "[{\"mesh\":0,\"children\":[1]},{\"children\":[0]}]"}, "import.model-damaged");
}

TEST(a_model_cut_short_anywhere_is_refused_or_cooked_whole) {
  bytes glb = quad_glb((quad){0});
  for (size_t cut = 0; cut < glb.size; cut += 13) {
    // A copy of exactly this size, so that the sanitizers see a read past the end.
    uint8_t *copy = malloc(cut ? cut : 1);
    memcpy(copy, glb.ptr, cut);
    record *r = record_new();
    if (record_cook(r, (bytes){copy, cut}, "models/a.glb", 1))
      CHECK(record_part(r, NULL) != NULL);
    else
      CHECK(r->reports.errors >= 1);
    record_free(r);
    free(copy);
  }
  free(glb.ptr);
}

// ---- Memory ----

TEST(pictures_with_one_source_are_cooked_once) {
  record *r = cooked(
      (quad){.materials = "[{\"name\":\"A\",\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":1}}},"
                          "{\"name\":\"B\",\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":2}}},"
                          "{\"name\":\"C\",\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":3}}}]",
             .extra = "\"textures\":[{\"source\":0,\"sampler\":0},{\"source\":1,\"sampler\":0},"
                      "{\"source\":2,\"sampler\":0},{\"source\":1}],\"images\":["
                      "{\"name\":\"a\",\"bufferView\":4,\"mimeType\":\"image/png\"},"
                      "{\"name\":\"b\",\"bufferView\":4,\"mimeType\":\"image/png\"},"
                      "{\"name\":\"c\",\"bufferView\":4,\"mimeType\":\"image/png\"}],",
             .own_pictures = true},
      true);
  CHECK(record_part(r, "image/a") != NULL);
  CHECK(!record_part(r, "image/b"));
  CHECK(!record_part(r, "image/c"));
  static const char *const parts[] = {"material/A", "material/B", "material/C"};
  for (int i = 0; i < 3; i++) {
    const emitted *material = record_part(r, parts[i]);
    CHECK(material != NULL);
    if (material) CHECK_INT(material->needs[0].value, part_id("image/a").value);
  }
  record_free(r);
}

// The first lines of a PNG promise a size, and nothing may be reserved or decoded before it is known to fit.
static bytes promising_png(uint32_t width, uint32_t height) {
  static const uint8_t PIXEL[4] = {0};
  bytes png = png_make(1, 1, PIXEL);
  uint8_t *head = png.ptr + 12; // "IHDR", then the sizes.
  for (int i = 0; i < 4; i++) {
    head[4 + i] = (uint8_t)(width >> (24 - 8 * i));
    head[8 + i] = (uint8_t)(height >> (24 - 8 * i));
  }
  uint32_t crc = 0xffffffffu;
  for (int i = 0; i < 17; i++) {
    crc ^= head[i];
    for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1)));
  }
  crc = ~crc;
  for (int i = 0; i < 4; i++) head[17 + i] = (uint8_t)(crc >> (24 - 8 * i));
  return png;
}

TEST(pictures_that_need_too_much_together_are_refused_before_decoding) {
  // Each would fit. As text, so that they are two sources.
  char extra[2048] = "\"images\":[";
  for (int i = 0; i < 2; i++) {
    bytes png = promising_png(12000 + (uint32_t)i, 12000);
    static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t used = strlen(extra);
    used += (size_t)snprintf(extra + used, sizeof(extra) - used, "%s{\"uri\":\"data:image/png;base64,",
                             i ? "," : "");
    for (size_t at = 0; at < png.size; at += 3) {
      uint32_t three = 0;
      for (size_t k = 0; k < 3; k++) three = three << 8 | (at + k < png.size ? png.ptr[at + k] : 0);
      for (size_t k = 0; k < 4; k++)
        extra[used++] = at + k > png.size ? '=' : digits[three >> (18 - 6 * k) & 63];
    }
    snprintf(extra + used, sizeof(extra) - used, "\"}");
    free(png.ptr);
  }
  size_t used = strlen(extra);
  snprintf(extra + used, sizeof(extra) - used, "],\"textures\":[{\"source\":0},{\"source\":1}],");
  record *r = cooked((quad){.extra = extra, .own_pictures = true}, false);
  CHECK(reported(&r->reports, "import.model-too-large"));
  CHECK_INT(r->reports.count, 1);
  CHECK_INT(r->count, 0);
  record_free(r);
}

TEST(meshes_are_counted_together_before_any_is_baked) {
  // Points without data are zero, so a small file can ask for any number of them.
  char meshes[2048] = "[", nodes[1024] = "[", shown[128] = "[";
  for (int i = 0; i < 5; i++) {
    size_t used = strlen(meshes);
    snprintf(meshes + used, sizeof(meshes) - used,
             "%s{\"primitives\":[{\"attributes\":{\"POSITION\":4},\"material\":0}]}", i ? "," : "");
    used = strlen(nodes);
    snprintf(nodes + used, sizeof(nodes) - used, "%s{\"mesh\":%d}", i ? "," : "", i);
    used = strlen(shown);
    snprintf(shown + used, sizeof(shown) - used, "%s%d", i ? "," : "", i);
  }
  strcat(meshes, "]");
  strcat(nodes, "]");
  strcat(shown, "]");
  record *r = cooked((quad){.meshes = meshes, .nodes = nodes, .scene_nodes = shown, .points = 999999}, false);
  CHECK(reported(&r->reports, "import.model-too-large"));
  CHECK_INT(r->reports.count, 1);
  CHECK_INT(r->count, 0);
  record_free(r);
}
