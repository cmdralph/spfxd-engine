#include "project/fixture.h"

static void refer_to(fixture *f, const char *path, const char *key) {
  spfx_id asset = spfx_project_find(f->project, path);
  CHECK(asset.value != 0);
  spfx_id scene = spfx_project_find(f->project, "scenes/one.scene.toml");
  spfx_ref ref = {.asset = asset};
  CHECK(spfx_doc_set_ref(spfx_project_store(f->project), (spfx_at){.doc = scene}, key, &ref, path));
}

TEST(identity_is_derived_until_someone_refers_to_it) {
  fixture f;
  fixture_new(&f, "derived");
  put(&f, "art/hero.png", "abc");
  put(&f, "scripts/a.luau", "print(1)\r\n");
  put(&f, "shaders/a.slang", "float4 x;\n");
  put(&f, "scenes/two.scene.toml", "# Mine\nspfx = \"scene 1\"\nspeed = 2\n");
  fixture_open(&f);
  spfx_id hero = spfx_project_find(f.project, "art/hero.png");
  spfx_id script = spfx_project_find(f.project, "scripts/a.luau");
  spfx_id shader = spfx_project_find(f.project, "shaders/a.slang");
  spfx_id two = spfx_project_find(f.project, "scenes/two.scene.toml");
  CHECK(hero.value && script.value && shader.value && two.value);
  CHECK(hero.value == spfx_id_derive_name(id_of(PROJECT_ID), "art/hero.png").value);
  CHECK(spfx_project_save(f.project));
  CHECK(!there(&f, "art/hero.png.meta.toml"));
  CHECK_STR(text_of(&f, "scripts/a.luau"), "print(1)\r\n");

  refer_to(&f, "art/hero.png", "texture");
  refer_to(&f, "scripts/a.luau", "script");
  refer_to(&f, "shaders/a.slang", "shader");
  refer_to(&f, "scenes/two.scene.toml", "next");
  CHECK(spfx_project_save(f.project));
  char id[SPFX_ID_TEXT_SIZE], line[128];
  const char *sidecar = text_of(&f, "art/hero.png.meta.toml");
  spfx_id_format(hero, id);
  snprintf(line, sizeof(line), "id = \"%s\"\n", id);
  CHECK(strstr(sidecar, line) != NULL);
  CHECK(strstr(sidecar, "size = 3\n") != NULL);
  // The first 32 digits of the SHA-256 of "abc".
  CHECK(strstr(sidecar, "hash = \"ba7816bf8f01cfea414140de5dae2223\"") != NULL);
  spfx_id_format(script, id);
  snprintf(line, sizeof(line), "-- spfx:id %s\r\nprint(1)\r\n", id);
  CHECK_STR(text_of(&f, "scripts/a.luau"), line);
  spfx_id_format(shader, id);
  snprintf(line, sizeof(line), "// spfx:id %s\nfloat4 x;\n", id);
  CHECK_STR(text_of(&f, "shaders/a.slang"), line);
  spfx_id_format(two, id);
  CHECK(strstr(text_of(&f, "scenes/two.scene.toml"), id) != NULL);
  CHECK(!strncmp(text_of(&f, "scenes/two.scene.toml"), "# Mine\n", 7));
  fixture_close(&f);

  // Now everything may be renamed.
  move(&f, "art/hero.png", "pictures/knight.png");
  move(&f, "art/hero.png.meta.toml", "pictures/knight.png.meta.toml");
  move(&f, "scripts/a.luau", "scripts/b.luau");
  move(&f, "scenes/two.scene.toml", "scenes/three.scene.toml");
  fixture_open(&f);
  CHECK(spfx_project_find(f.project, "pictures/knight.png").value == hero.value);
  CHECK(spfx_project_find(f.project, "scripts/b.luau").value == script.value);
  CHECK(spfx_project_find(f.project, "scenes/three.scene.toml").value == two.value);
  CHECK_INT(spfx_project_check(f.project), 0);
  fixture_end(&f);
}

TEST(identity_sidecar_keeps_its_settings) {
  fixture f;
  fixture_new(&f, "settings");
  put(&f, "art/hero.png", "abc");
  put(&f, "art/hero.png.meta.toml", "# Pixel art\nspfx = \"asset 1\"\nfilter = \"nearest\" # sharp\n");
  fixture_open(&f);
  refer_to(&f, "art/hero.png", "texture");
  CHECK(spfx_project_save(f.project));
  const char *text = text_of(&f, "art/hero.png.meta.toml");
  CHECK(!strncmp(text, "# Pixel art\n", 12));
  CHECK(strstr(text, "filter = \"nearest\" # sharp\n") != NULL);
  CHECK(strstr(text, "id = \"") != NULL);
  fixture_end(&f);
}

TEST(identity_repeated_ids_are_reported) {
  fixture f;
  fixture_new(&f, "repeated");
  put(&f, "scenes/copy.scene.toml", "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\nspeed = 9\n");
  fixture_open(&f);
  f.said[0] = 0;
  CHECK(spfx_project_check(f.project) >= 1);
  CHECK(said(&f, "project.repeated-id"));
  CHECK_INT(spfx_project_assets(f.project, NULL, 0), 2);
  // Once the copy has an ID of its own, both are assets.
  put(&f, "scenes/copy.scene.toml", "spfx = \"scene 1\"\nid = \"3f5kznwj47ta\"\nspeed = 9\n");
  look_again(&f);
  CHECK_INT(spfx_project_check(f.project), 0);
  CHECK_INT(spfx_project_assets(f.project, NULL, 0), 3);
  fixture_end(&f);
}

TEST(identity_a_copy_made_later_does_not_take_over) {
  fixture f;
  fixture_new(&f, "copied");
  fixture_open(&f);
  spfx_project_update(f.project);
  // Its path comes first, so only being known longer decides.
  put(&f, "scenes/a.scene.toml", "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\nspeed = 9\n");
  look_again(&f);
  spfx_asset_info info;
  CHECK(spfx_project_asset(f.project, id_of(SCENE_ID), &info));
  CHECK_STR(info.path, "scenes/one.scene.toml");
  // When the first one goes, the copy is the asset.
  drop(&f, "scenes/one.scene.toml");
  look_again(&f);
  CHECK(spfx_project_asset(f.project, id_of(SCENE_ID), &info));
  CHECK_STR(info.path, "scenes/a.scene.toml");
  CHECK(!info.missing);
  fixture_end(&f);
}

static void count_reference(void *user, const spfx_ref *ref, const char *hint) {
  char *out = user;
  size_t used = strlen(out);
  snprintf(out + used, 512 - used, "%s%u:%s;", ref->asset.value ? "@" : "#", ref->depth, hint);
}

TEST(identity_references_in_text) {
  char found[512] = "";
  static const char text[] = "a = \"@7e6szaeavsnt art/hero.png\" # \"@7e6szaeavsnt no\"\n"
                             "b = ['#25b9ee0zbgj0 Player', \"plain @7e6szaeavsnt\", \"\"]\n"
                             "c = \"\"\"@7e6szaeavsnt block\"\"\"\n"
                             "d = \"a \\\" quote\"\ne = \"@2f5kznwj47ta#25b9ee0zbgj0\"\nf = \"never ends @7e6\n";
  prj_each_reference(text, strlen(text), count_reference, found);
  CHECK_STR(found, "@0:art/hero.png;#1:Player;@1:;");
}
