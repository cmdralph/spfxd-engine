#include "assets/pack.h"
#include "cook/fixture.h"

static void pack_project(fixture *f, const char *name) {
  fixture_new(f, name);
  put(f, "project.toml",
      "spfx = \"project 1\"\nid = \"" PROJECT_ID "\"\nname = \"Test\"\nsay = \"settings\"\n"
      "start_scene = \"@" SCENE_ID " scenes/one.scene.toml\"\n"
      "export.always = [\"@4e6szaeavsnt always.txt\"]\n");
  put(f, "scenes/one.scene.toml",
      "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\nsay = \"level\"\n"
      "uses = [\"@7e6szaeavsnt art/car.txt\", \"@7e6szaeavsnt:mesh/Wheel\"]\n");
  put(f, "art/car.txt", "say wheel\npart mesh/Wheel\nsay unused\npart mesh/Unused\nneed art/paint.txt\n");
  put(f, "art/car.txt.meta.toml", "spfx = \"asset 1\"\nid = \"7e6szaeavsnt\"\n");
  put(f, "art/paint.txt", "say red\nneed art/car.txt\n"); // They need each other.
  put(f, "always.txt", "release\n");
  put(f, "always.txt.meta.toml", "spfx = \"asset 1\"\nid = \"4e6szaeavsnt\"\n");
  put(f, "unused.txt", "say nobody\n");
}

static tls_os_data read_pack(const fixture *f, const char *path) {
  tls_os os = tls_os_system();
  tls_os_data data;
  CHECK_INT(os.read_file(os.user, f->base, path, 1 << 24, (spfx_allocator){0}, &data), TLS_OS_OK);
  return data;
}

static bool pack_to(fixture *f, const char *name, spfx_cook_target target) {
  char path[1100];
  snprintf(path, sizeof(path), "%s/%s", f->base, name);
  return spfx_project_pack(f->project, &target, path);
}

TEST(pack_gives_what_the_project_gives) {
  fixture f;
  pack_project(&f, "pack");
  cook_open(&f);
  CHECK(pack_to(&f, "out/deep/game.spfxpack", (spfx_cook_target){0}));
  tls_os_data data = read_pack(&f, "out/deep/game.spfxpack");
  const spfx_asset_source *pack =
      ast_pack_open_bytes((spfx_bytes){data.bytes, data.size}, (spfx_allocator){0}, fixture_sink(&f));
  CHECK(pack != NULL);
  if (!pack) return;
  spfx_pack_header head;
  memcpy(&head, data.bytes, sizeof(head));
  CHECK(head.start_scene.value == id_of(SCENE_ID).value);
  CHECK_INT(head.entry_count, 6);
  CHECK_INT(head.path_count, 5);

  const spfx_asset_source *live = spfx_project_source(f.project);
  static const char *const paths[] = {"project.toml", "scenes/one.scene.toml", "art/car.txt", "art/paint.txt",
                                      "always.txt"};
  spfx_id ids[6];
  for (int i = 0; i < 5; i++) {
    ids[i] = pack->find(pack->user, paths[i]);
    CHECK(ids[i].value != 0 && ids[i].value == live->find(live->user, paths[i]).value);
  }
  CHECK(ids[0].value == id_of(PROJECT_ID).value);
  ids[5] = spfx_id_derive_name(id_of("7e6szaeavsnt"), "mesh/Wheel");
  for (int i = 0; i < 6; i++) {
    const void *a, *b;
    size_t as, bs;
    CHECK_INT(pack->get(pack->user, ids[i], &a, &as), SPFX_LOAD_READY);
    CHECK_INT(cook_wait(&f, ids[i], &b, &bs), SPFX_LOAD_READY);
    CHECK(as == bs && !memcmp(a, b, as));
  }
  const void *blob;
  size_t size;
  CHECK(!pack->find(pack->user, "unused.txt").value);
  CHECK_INT(pack->get(pack->user, spfx_id_derive_name(id_of("7e6szaeavsnt"), "mesh/Unused"), &blob, &size),
            SPFX_LOAD_UNKNOWN);
  ast_pack_close(pack);
  tls_os_data_free((spfx_allocator){0}, &data);
  fixture_end(&f);
}

TEST(pack_is_the_same_every_time) {
  tls_os_data first = {0};
  static fixture f;
  // Cold and warm cache, without and with workers, and in another folder.
  for (int i = 0; i < 6; i++) {
    if (i % 3 == 0) pack_project(&f, "same");
    f.workers = i % 2 ? 4 : 0;
    cook_open(&f);
    CHECK(pack_to(&f, "game.spfxpack", (spfx_cook_target){.release = true}));
    tls_os_data data = read_pack(&f, "game.spfxpack");
    if (i == 0) {
      first = data;
    } else {
      CHECK(data.size == first.size && !memcmp(data.bytes, first.bytes, first.size));
      tls_os_data_free((spfx_allocator){0}, &data);
    }
    if (i % 3 == 2)
      fixture_end(&f);
    else
      fixture_close(&f);
  }
  tls_os_data_free((spfx_allocator){0}, &first);
}

// Changes one file, and packing must refuse and leave what is there alone.
static void refuse(const char *path, const char *text, const char *code) {
  fixture f;
  pack_project(&f, "refuse");
  put_bytes(f.base, "game.spfxpack", "old", 3);
  if (text)
    put(&f, path, text);
  else
    drop(&f, path);
  cook_open(&f);
  if (pack_to(&f, "game.spfxpack", (spfx_cook_target){0}))
    test_fail(__FILE__, __LINE__, "packed in spite of %s", code);
  if (!said(&f, code)) test_fail(__FILE__, __LINE__, "expected %s, got %s", code, f.said);
  CHECK_STR(text_in(f.base, "game.spfxpack"), "old");
  CHECK_STR(text_in(f.base, "game.spfxpack" TLS_TEMP_SUFFIX), "");
  fixture_end(&f);
}

TEST(pack_writes_nothing_with_errors) {
  refuse("art/paint.txt", "fail\n", "cook.failed");
  refuse("always.txt", NULL, "project.missing-asset");
  refuse("project.toml", "spfx = \"project 1\"\nid = \"" PROJECT_ID "\"\nname = \"x\"\n",
         "pack.no-start-scene");
  refuse("project.toml",
         "spfx = \"project 1\"\nid = \"" PROJECT_ID "\"\nname = \"x\"\nstart_scene = \"@7e6szaeavsnt\"\n",
         "pack.no-start-scene");
  refuse("art/car.txt", "say no wheel any more\n", "pack.missing-part");
  refuse("scenes/one.scene.toml", "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\nsay = = 1\n", "pack.errors");
  refuse("scenes/one.scene.toml",
         "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\nuses = [\"@5e6szaeavsnt music.ogg\"]\n",
         "project.missing-asset");
}

TEST(pack_reports_a_place_it_cannot_write_to) {
  fixture f;
  pack_project(&f, "unwritable");
  put_bytes(f.base, "file", "x", 1);
  cook_open(&f);
  CHECK(!pack_to(&f, "file/game.spfxpack", (spfx_cook_target){0}));
  CHECK(said(&f, "pack.unwritable"));
  CHECK(!pack_to(&f, "folder/", (spfx_cook_target){0}));
  fixture_end(&f);
}

// The settings of a formatter are no mistake, but a game can't carry them either.
TEST(pack_leaves_files_of_other_programs_alone) {
  fixture f;
  pack_project(&f, "stylua");
  put(&f, "stylua.toml", "column_width = 100\n[[lists]]\nname = 1\n");
  cook_open(&f);
  CHECK_INT(spfx_project_check(f.project), 0);
  CHECK(pack_to(&f, "game.spfxpack", (spfx_cook_target){0}));
  CHECK_STR(f.said, "");
  put(&f, "always.txt", "need stylua.toml\n");
  look_again(&f);
  CHECK(!pack_to(&f, "game.spfxpack", (spfx_cook_target){0}));
  CHECK(said(&f, "document.not-a-project-file"));
  fixture_end(&f);
}
