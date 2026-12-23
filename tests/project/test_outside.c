#include "project/fixture.h"

static void open_watched(fixture *f, const char *name) {
  fixture_new(f, name);
  f->watch = true;
  fixture_open(f);
  CHECK(spfx_project_find(f->project, "scenes/one.scene.toml").value != 0);
  spfx_project_update(f->project);
  heard(f, SPFX_PROJECT_NONE, (spfx_id){0});
}

static int speed_of(fixture *f, const char *key) {
  int64_t value = -1;
  spfx_doc_get_int(spfx_project_store(f->project), (spfx_at){.doc = id_of(SCENE_ID)}, key, &value);
  return (int)value;
}

static void set(fixture *f, const char *key, int value) {
  CHECK(spfx_doc_set_int(spfx_project_store(f->project), (spfx_at){.doc = id_of(SCENE_ID)}, key, value));
}

static void write_scene(fixture *f, const char *rest) {
  char text[512];
  snprintf(text, sizeof(text), "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\n%s", rest);
  put(f, "scenes/one.scene.toml", text);
}

TEST(outside_edit_of_a_clean_document) {
  fixture f;
  open_watched(&f, "edit");
  write_scene(&f, "speed = 5\n");
  CHECK(wait_for(&f, SPFX_PROJECT_RELOADED, id_of(SCENE_ID)));
  CHECK_INT(speed_of(&f, "speed"), 5);
  CHECK(!spfx_store_dirty(spfx_project_store(f.project), id_of(SCENE_ID)));
  fixture_end(&f);
}

TEST(outside_edit_beside_unsaved_ones) {
  fixture f;
  open_watched(&f, "edit-unsaved");
  set(&f, "height", 3);
  write_scene(&f, "speed = 5\n");
  CHECK(wait_for(&f, SPFX_PROJECT_RELOADED, id_of(SCENE_ID)));
  CHECK_INT(speed_of(&f, "speed"), 5);
  CHECK_INT(speed_of(&f, "height"), 3);
  CHECK(spfx_store_dirty(spfx_project_store(f.project), id_of(SCENE_ID)));
  // The same value changed on both sides: ours stays and the event says so.
  set(&f, "speed", 6);
  write_scene(&f, "speed = 7\n");
  CHECK(wait_for(&f, SPFX_PROJECT_CONFLICT, id_of(SCENE_ID)));
  CHECK_INT(speed_of(&f, "speed"), 6);
  fixture_end(&f);
}

TEST(outside_damage_keeps_the_last_good_version) {
  fixture f;
  open_watched(&f, "damage");
  write_scene(&f, "speed = = 5\n");
  CHECK(wait_for(&f, SPFX_PROJECT_DAMAGED, id_of(SCENE_ID)));
  CHECK_INT(speed_of(&f, "speed"), 1);
  write_scene(&f, "speed = 8\n");
  CHECK(wait_for(&f, SPFX_PROJECT_RELOADED, id_of(SCENE_ID)));
  CHECK_INT(speed_of(&f, "speed"), 8);
  // Taking the mistake back gives the very text this program knows. Whoever was told of the damage must hear
  // it.
  write_scene(&f, "speed = = 5\n");
  CHECK(wait_for(&f, SPFX_PROJECT_DAMAGED, id_of(SCENE_ID)));
  write_scene(&f, "speed = 8\n");
  CHECK(wait_for(&f, SPFX_PROJECT_RELOADED, id_of(SCENE_ID)));
  CHECK_INT(speed_of(&f, "speed"), 8);
  fixture_end(&f);
}

TEST(outside_delete) {
  fixture f;
  open_watched(&f, "delete");
  spfx_store *store = spfx_project_store(f.project);
  spfx_asset_info info;
  drop(&f, "scenes/one.scene.toml");
  CHECK(wait_for(&f, SPFX_PROJECT_REMOVED, id_of(SCENE_ID)));
  CHECK_INT(spfx_store_state(store, id_of(SCENE_ID)), SPFX_DOC_NONE);
  CHECK(spfx_project_asset(f.project, id_of(SCENE_ID), &info));
  CHECK(info.missing);
  CHECK(!spfx_project_find(f.project, "scenes/one.scene.toml").value);

  write_scene(&f, "speed = 1\n");
  CHECK(wait_for(&f, SPFX_PROJECT_RELOADED, id_of(SCENE_ID)));
  CHECK(spfx_project_find(f.project, "scenes/one.scene.toml").value != 0);
  set(&f, "speed", 4);
  drop(&f, "scenes/one.scene.toml");
  CHECK(wait_for(&f, SPFX_PROJECT_REMOVED, id_of(SCENE_ID)));
  CHECK(said(&f, "project.removed-unsaved"));
  CHECK_INT(spfx_store_state(store, id_of(SCENE_ID)), SPFX_DOC_MISSING);
  CHECK_INT(speed_of(&f, "speed"), 4);
  CHECK(spfx_project_save(f.project));
  CHECK(strstr(text_of(&f, "scenes/one.scene.toml"), "speed = 4\n") != NULL);
  CHECK_INT(spfx_store_state(store, id_of(SCENE_ID)), SPFX_DOC_OK);
  fixture_end(&f);
}

TEST(outside_rename) {
  fixture f;
  open_watched(&f, "rename");
  set(&f, "speed", 4);
  move(&f, "scenes/one.scene.toml", "levels/first.scene.toml");
  CHECK(wait_for(&f, SPFX_PROJECT_MOVED, id_of(SCENE_ID)));
  spfx_asset_info info;
  CHECK(spfx_project_asset(f.project, id_of(SCENE_ID), &info));
  CHECK_STR(info.path, "levels/first.scene.toml");
  CHECK(!info.missing);
  CHECK_INT(speed_of(&f, "speed"), 4);
  CHECK(spfx_project_save(f.project));
  CHECK(strstr(text_of(&f, "levels/first.scene.toml"), "speed = 4\n") != NULL);
  CHECK(!there(&f, "scenes/one.scene.toml"));
  fixture_end(&f);
}

TEST(outside_change_waits_for_an_open_step) {
  fixture f;
  open_watched(&f, "step");
  spfx_store *store = spfx_project_store(f.project);
  CHECK(spfx_doc_begin(store, "Drag"));
  set(&f, "height", 2);
  write_scene(&f, "speed = 5\n");
  Uint64 end = SDL_GetTicks() + 300;
  while (SDL_GetTicks() < end) {
    spfx_project_update(f.project);
    SDL_Delay(5);
  }
  CHECK_INT(speed_of(&f, "speed"), 1);
  CHECK(spfx_doc_commit(store));
  CHECK(wait_for(&f, SPFX_PROJECT_RELOADED, id_of(SCENE_ID)));
  CHECK_INT(speed_of(&f, "speed"), 5);
  CHECK_INT(speed_of(&f, "height"), 2);
  fixture_end(&f);
}

TEST(outside_new_files_and_folders) {
  fixture f;
  open_watched(&f, "new-files");
  put(&f, "art/deep/hero.png", "abc");
  spfx_id hero = spfx_id_derive_name(id_of(PROJECT_ID), "art/deep/hero.png");
  CHECK(wait_for(&f, SPFX_PROJECT_RELOADED, hero));
  CHECK(spfx_project_find(f.project, "art/deep/hero.png").value == hero.value);
  move(&f, "art/deep", "art/shallow");
  Uint64 end = SDL_GetTicks() + 10000;
  while (!spfx_project_find(f.project, "art/shallow/hero.png").value && SDL_GetTicks() < end) {
    spfx_project_update(f.project);
    SDL_Delay(1);
  }
  CHECK(spfx_project_find(f.project, "art/shallow/hero.png").value != 0);
  CHECK(!spfx_project_find(f.project, "art/deep/hero.png").value);
  fixture_end(&f);
}
