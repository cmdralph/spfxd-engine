// The pack reader: finding things among thousands, and refusing every kind of damage.
#include "support.h"

#include "assets/pack.h"

#include <SDL3/SDL.h>

// A pack laid out as the exporter does. Entry i has id (i + 1) * 3 and the path "art/%05d.png".
typedef struct built {
  blob file;
  size_t entries, paths; // Offsets of the tables.
} built;

enum { PATH_LENGTH = 13 }; // "art/00000.png"

static built build(uint32_t count) {
  spfx_pack_header head = {.magic = SPFX_PACK_MAGIC,
                           .version = SPFX_PACK_VERSION,
                           .entry_count = count,
                           .path_count = count,
                           .start_scene = {count ? 3 : 0}};
  built b = {.entries = sizeof(head)};
  b.paths = b.entries + count * sizeof(spfx_pack_entry);
  size_t text = b.paths + count * sizeof(spfx_pack_path);
  size_t blobs = (text + (size_t)count * PATH_LENGTH + 15) / 16 * 16;
  size_t each = (sizeof(spfx_blob_header) + sizeof(spfx_material_payload) + 15) / 16 * 16;
  b.file.size = blobs + count * each;
  b.file.bytes = calloc(1, b.file.size);
  memcpy(b.file.bytes, &head, sizeof(head));
  for (uint32_t i = 0; i < count; i++) {
    uint64_t id = (i + 1) * 3;
    blob one = material_blob(id, 0);
    spfx_pack_entry entry = {{id}, blobs + i * each, one.size};
    spfx_pack_path path = {{id}, (uint32_t)(text + (size_t)i * PATH_LENGTH), PATH_LENGTH};
    char name[32];
    snprintf(name, sizeof(name), "art/%05u.png", i);
    memcpy(b.file.bytes + b.entries + i * sizeof(entry), &entry, sizeof(entry));
    memcpy(b.file.bytes + b.paths + i * sizeof(path), &path, sizeof(path));
    memcpy(b.file.bytes + path.offset, name, PATH_LENGTH);
    memcpy(b.file.bytes + entry.offset, one.bytes, one.size);
    free(one.bytes);
  }
  return b;
}

static const spfx_asset_source *open_built(const built *b, reports *said) {
  return ast_pack_open_bytes((spfx_bytes){b->file.bytes, b->file.size}, (spfx_allocator){0},
                             report_sink(said));
}

TEST(a_pack_with_thousands_of_assets_finds_each) {
  built b = build(5000);
  reports said = {0};
  const spfx_asset_source *pack = open_built(&b, &said);
  if (!pack) {
    test_fail(__FILE__, __LINE__, "%s", said.message);
    free(b.file.bytes);
    return;
  }
  for (uint32_t i = 0; i < 5000; i++) {
    char name[32];
    snprintf(name, sizeof(name), "art/%05u.png", i);
    uint64_t id = (i + 1) * 3;
    CHECK_INT(pack->find(pack->user, name).value, id);
    const void *bytes = NULL;
    size_t size = 0;
    CHECK_INT(pack->get(pack->user, ID(id), &bytes, &size), SPFX_LOAD_READY);
    spfx_blob_header head = {0};
    if (bytes) memcpy(&head, bytes, sizeof(head));
    CHECK(head.asset.value == id && size == 88);
    CHECK_INT(pack->get(pack->user, ID(id + 1), &bytes, &size), SPFX_LOAD_UNKNOWN);
  }
  const char *unknown[] = {"",
                           "art",
                           "art/00000.pn",
                           "art/00000.pngs",
                           "zebra",
                           "@",
                           "@000000000003x",
                           "@00000000000l",
                           "@a00000000003",
                           "@00000000001j art/old name.png"}; // 49 is no asset.
  for (size_t i = 0; i < SDL_arraysize(unknown); i++) CHECK_INT(pack->find(pack->user, unknown[i]).value, 0);
  CHECK_INT(pack->find(pack->user, "@000000000003").value, 3);
  CHECK_INT(pack->find(pack->user, "@00000000001g art/old name.png").value, 48);
  spfx_id id;
  CHECK(!pack->changed(pack->user, &id));
  CHECK_INT(said.count, 0);

  // The cache reads it like any other source.
  spfx_assets *assets = ast_create(&(ast_desc){.source = pack, .diag = report_sink(&said)});
  const ast_material *material = ast_get_material(assets, ast_find(assets, "art/00499.png"));
  ast_update(assets, false);
  CHECK(material->state == AST_READY);
  ast_destroy(assets);
  ast_pack_close(pack);
  free(b.file.bytes);
}

TEST(an_empty_pack_is_fine) {
  built b = build(0);
  reports said = {0};
  const spfx_asset_source *pack = open_built(&b, &said);
  CHECK(pack && !pack->find(pack->user, "a").value);
  ast_pack_close(pack);
  ast_pack_close(NULL);
  free(b.file.bytes);
}

TEST(a_pack_cut_short_is_refused_at_every_length) {
  built b = build(3);
  for (size_t size = 0; size < b.file.size; size++) {
    reports said = {0};
    uint8_t *copy = malloc(size ? size : 1);
    memcpy(copy, b.file.bytes, size);
    const spfx_asset_source *pack =
        ast_pack_open_bytes((spfx_bytes){copy, size}, (spfx_allocator){0}, report_sink(&said));
    // Only the padding after the last blob may go missing.
    if (pack ? b.file.size - size > 8 : said.count != 1)
      test_fail(__FILE__, __LINE__, "%zu of %zu bytes: %d reports", size, b.file.size, said.count);
    ast_pack_close(pack);
    free(copy);
  }
  free(b.file.bytes);
}

// Writes a value over a good pack of four and expects it to be refused.
static void refuse(size_t offset, const void *value, size_t size, const char *code, int line) {
  built b = build(4);
  reports said = {0};
  memcpy(b.file.bytes + offset, value, size);
  const spfx_asset_source *pack = open_built(&b, &said);
  if (pack || said.count != 1 || strcmp(said.code, code) != 0)
    test_fail(__FILE__, line, "expected %s, got %d reports, the last %s", code, said.count, said.code);
  ast_pack_close(pack);
  free(b.file.bytes);
}
#define REFUSE(offset, type, ...)                                                                            \
  refuse((offset), &(type){__VA_ARGS__}, sizeof(type), "pack.damaged", __LINE__)

TEST(damaged_packs_are_refused) {
  built b = build(4);
  spfx_pack_entry e[4];
  spfx_pack_path p[4];
  memcpy(e, b.file.bytes + b.entries, sizeof(e));
  memcpy(p, b.file.bytes + b.paths, sizeof(p));
  size_t second = b.entries + sizeof(e[0]), second_path = b.paths + sizeof(p[0]);
  uint64_t whole = b.file.size;
  free(b.file.bytes);

  REFUSE(0, uint32_t, 1);
  refuse(4, &(uint16_t){2}, 2, "pack.version", __LINE__);
  REFUSE(6, uint16_t, 1);
  REFUSE(8, uint32_t, UINT32_MAX);
  REFUSE(12, uint32_t, UINT32_MAX);
  REFUSE(16, uint64_t, 4); // The first scene isn't there.

  REFUSE(b.entries, spfx_pack_entry, {0}, e[0].offset, e[0].size);
  REFUSE(second, spfx_pack_entry, e[0].asset, e[1].offset, e[1].size);      // Twice.
  REFUSE(second, spfx_pack_entry, {100}, e[1].offset, e[1].size);           // Out of order.
  REFUSE(second, spfx_pack_entry, e[1].asset, e[0].offset, e[1].size);      // In the same place.
  REFUSE(second, spfx_pack_entry, e[1].asset, e[0].offset + 16, e[1].size); // Overlapping.
  REFUSE(second, spfx_pack_entry, e[1].asset, e[1].offset + 8, 40);         // Not aligned.
  REFUSE(second, spfx_pack_entry, e[1].asset, 0, e[1].size);                // Over the tables.
  REFUSE(second, spfx_pack_entry, e[1].asset, whole / 16 * 16 + 16, 32);    // Behind the end.
  REFUSE(second, spfx_pack_entry, e[1].asset, UINT64_MAX - 15, 32);         // Its end wraps.
  REFUSE(second, spfx_pack_entry, e[1].asset, e[1].offset, UINT64_MAX);
  REFUSE(second, spfx_pack_entry, e[1].asset, e[1].offset, 31);

  REFUSE(second_path, spfx_pack_path, {7}, p[1].offset, p[1].length); // Of no asset.
  REFUSE(second_path, spfx_pack_path, p[1].asset, p[0].offset, p[1].length);
  REFUSE(second_path, spfx_pack_path, p[1].asset, p[3].offset, p[1].length);
  REFUSE(second_path, spfx_pack_path, p[1].asset, p[1].offset, 0);
  REFUSE(second_path, spfx_pack_path, p[1].asset, 0, 13);
  REFUSE(second_path, spfx_pack_path, p[1].asset, (uint32_t)e[0].offset, 13);
  REFUSE(second_path, spfx_pack_path, p[1].asset, p[1].offset, UINT32_MAX);
  REFUSE(p[1].offset + 5, uint8_t, 0xff);
  REFUSE(p[1].offset + 12, uint8_t, 0);
}

TEST(a_pack_is_read_from_a_file) {
  const char *folder = getenv("SPFX_TEST_OUTPUT");
  char path[1024], missing[1024];
  snprintf(path, sizeof(path), "%s/assets-test.spfxpack", folder ? folder : ".");
  snprintf(missing, sizeof(missing), "%s/assets-none.spfxpack", folder ? folder : ".");
  built b = build(10);
  heap memory = {0};
  reports said = {0};
  CHECK(SDL_SaveFile(path, b.file.bytes, b.file.size));
  const spfx_asset_source *pack = ast_pack_open(path, heap_allocator(&memory), report_sink(&said));
  CHECK(pack && pack->find(pack->user, "art/00009.png").value == 30);
  CHECK_INT(said.count, 0);
  ast_pack_close(pack);

  CHECK(SDL_SaveFile(path, b.file.bytes, 100));
  CHECK(!ast_pack_open(path, heap_allocator(&memory), report_sink(&said)));
  CHECK_STR(said.code, "pack.damaged");
  CHECK(SDL_SaveFile(path, b.file.bytes, 0));
  CHECK(!ast_pack_open(path, heap_allocator(&memory), report_sink(&said)));
  CHECK_INT(said.count, 2);
  CHECK(!ast_pack_open(missing, heap_allocator(&memory), report_sink(&said)));
  CHECK_STR(said.code, "pack.unreadable");
  CHECK_INT(said.count, 3);
  CHECK(SDL_RemovePath(path));

  // Nothing lies beside this program, and that's no mistake.
  CHECK(!ast_pack_open(NULL, heap_allocator(&memory), report_sink(&said)));
  CHECK_INT(said.count, 3);
  CHECK_INT(memory.bytes, 0);
  free(b.file.bytes);
}

// A pack never fails: what isn't in it is unknown, and what is damaged is refused. Both are said here.
TEST(what_a_pack_cannot_give_is_reported) {
  built b = build(10);
  reports said = {0};
  const spfx_asset_source *pack = open_built(&b, &said);
  spfx_pack_entry entry;
  memcpy(&entry, b.file.bytes + b.entries + sizeof(entry), sizeof(entry)); // The second, with the id 6.
  memset(b.file.bytes + entry.offset, 0, 4);
  spfx_assets *assets = ast_create(&(ast_desc){.source = pack, .diag = report_sink(&said)});
  CHECK(pack && assets);
  const uint64_t ids[] = {4, 6}; // Not there, and damaged.
  for (int i = 0; i < 2; i++) {
    const ast_material *material = ast_get_material(assets, ID(ids[i]));
    ast_update(assets, true);
    CHECK(material->state == AST_FAILED);
    CHECK_INT(said.count, 1);
    CHECK_INT(said.asset.value, ids[i]);
    if (!i) CHECK_STR(said.code, "asset.missing");
    said = (reports){0};
  }
  ast_destroy(assets);
  ast_pack_close(pack);
  free(b.file.bytes);
}
