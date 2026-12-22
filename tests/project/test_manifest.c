#include "project/fixture.h"

TEST(manifest_round_trip_and_damage) {
  spfx_allocator a = bas_allocator_or_default((spfx_allocator){0});
  prj_manifest_item items[] = {{.path = "scenes/one.scene.toml", .new_hash = tls_sha256_of("a", 1)},
                               {.path = "art/hero.png.meta.toml", .old_hash = tls_sha256_of("b", 1)}};
  prj_manifest manifest = {.project = {42}};
  manifest.items.items = items;
  manifest.items.count = 2;
  tls_os_data data;
  prj_manifest_encode(a, &manifest, &data);
  prj_manifest back;
  CHECK(prj_manifest_decode(a, data.bytes, data.size, &back));
  CHECK_INT(back.project.value, 42);
  CHECK_INT(back.items.count, 2);
  for (int i = 0; i < 2; i++) {
    CHECK_STR(back.items.items[i].path, items[i].path);
    CHECK(!memcmp(&back.items.items[i].old_hash, &items[i].old_hash, 32));
    CHECK(!memcmp(&back.items.items[i].new_hash, &items[i].new_hash, 32));
  }
  prj_manifest_free(a, &back);
  for (size_t size = 0; size < data.size; size++) CHECK(!prj_manifest_decode(a, data.bytes, size, &back));
  for (size_t i = 0; i < data.size; i++) {
    data.bytes[i] ^= 0x10;
    CHECK(!prj_manifest_decode(a, data.bytes, data.size, &back));
    data.bytes[i] ^= 0x10;
  }
  tls_os_data_free(a, &data);

  // Right in every way but for where it points.
  static const char *const outside[] = {"../other", "/etc/passwd", "a//b", ".git/config"};
  for (int i = 0; i < BAS_COUNT(outside); i++) {
    char path[64];
    snprintf(path, sizeof(path), "%s", outside[i]);
    items[0].path = path;
    prj_manifest_encode(a, &manifest, &data);
    CHECK(!prj_manifest_decode(a, data.bytes, data.size, &back));
    tls_os_data_free(a, &data);
  }
}

// The fuzz corpus is only worth something while its files are accepted.
TEST(manifest_corpus_is_read) {
  spfx_allocator a = bas_allocator_or_default((spfx_allocator){0});
  tls_os os = tls_os_system();
  tls_os_data data;
  prj_manifest manifest;
  CHECK_INT(os.read_file(os.user, "fuzz/corpus/save_manifest", "two_files.bin", 1 << 16, a, &data),
            TLS_OS_OK);
  CHECK(prj_manifest_decode(a, data.bytes, data.size, &manifest));
  CHECK_INT(manifest.items.count, 2);
  prj_manifest_free(a, &manifest);
  tls_os_data_free(a, &data);
}
