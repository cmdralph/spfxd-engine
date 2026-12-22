// Making scenes: a path the save would refuse is refused at once, the making is part of its step, and what
// comes after finds the new scene.
#include "rig.h"

#define TWO "scenes/two.scene.toml"

static spfx_id document_of(rig *r, const char *path) {
  spfx_id ids[64];
  size_t count = spfx_store_documents(r->store, ids, 64);
  for (size_t i = 0; i < count && i < 64; i++)
    if (strcmp(spfx_store_path(r->store, ids[i]), path) == 0) return ids[i];
  return (spfx_id){0};
}

static bool on_disk(const rig *r, const char *path) {
  char full[1200];
  snprintf(full, sizeof(full), "%s/%s", r->root, path);
  return SDL_GetPathInfo(full, NULL);
}

// Runs a file of these lines.
static bool run_commands(rig *r, const char *lines) {
  char path[1100], line[1200];
  snprintf(path, sizeof(path), "%s/../commands.txt", r->root);
  write_text(path, lines);
  snprintf(line, sizeof(line), "run \"%s\"", path);
  return run(r, line);
}

TEST(command_scene_new_refuses_what_could_never_be_saved) {
  static const char *const bad[] = {
      "scenes/LEVEL1.scene.toml", // One file with level1.scene.toml on macOS and Windows.
      "export/x.scene.toml",
      "Export/x.scene.toml",
      ".hidden/x.scene.toml",
      "art/coin.png/x.scene.toml",
      "scenes/a123456789b123456789c123456789d123456789e123456789f123456789g123456789h123456789i123456789"
      "j123456789k123456789l123456789m123456789n123456789o123456789p123456789q123456789r123456789"
      "s123456789t123456789u123456789v123456789w123456789x123456789y12345.scene.toml",
  };
  rig r;
  rig_start(&r, "scene-unsavable");
  for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
    char line[512];
    snprintf(line, sizeof(line), "scene.new %s", bad[i]);
    if (run(&r, line)) test_fail(__FILE__, __LINE__, "\"%s\" was made", bad[i]);
    CHECK(r.seen.printed[0] == 0);
  }
  CHECK(run(&r, "scene.new scenes/two.scene.toml"));
  CHECK(!run(&r, "scene.new scenes/TWO.scene.toml"));
  CHECK(!run(&r, "scene.new scenes/two.scene.toml/x.scene.toml"));
  // Nor the other way round: an unsaved scene already needs a folder of this name.
  CHECK(run(&r, "scene.new scenes/three.scene.toml/inner/x.scene.toml"));
  CHECK(!run(&r, "scene.new scenes/three.scene.toml"));
  CHECK(!run(&r, "scene.new scenes/THREE.scene.toml"));
  CHECK(run(&r, "entity.add scenes/level1.scene.toml Lamp"));
  CHECK(spfx_project_save(r.project));
  CHECK(on_disk(&r, TWO));
  rig_stop(&r);
}

// Another program may put something at the path afterwards. Undoing the scene frees the save again.
TEST(command_scene_new_undone_does_not_block_saving) {
  rig r;
  rig_start(&r, "scene-blocked");
  CHECK(run(&r, "entity.add scenes/level1.scene.toml Lamp"));
  CHECK(run(&r, "scene.new " TWO));
  char full[1200];
  snprintf(full, sizeof(full), "%s/" TWO, r.root);
  write_text(full, "not ours\n");
  seen_clear(&r.seen);
  CHECK(!spfx_project_save(r.project));
  CHECK(strstr(r.seen.codes, "save.new-path") != NULL);
  CHECK(run(&r, "undo"));
  CHECK(spfx_project_save(r.project));
  char *kept = read_text(full);
  CHECK_STR(kept, "not ours\n");
  SDL_free(kept);
  rig_stop(&r);
}

TEST(command_scene_new_undone_leaves_no_file) {
  rig r;
  rig_start(&r, "scene-undone");
  size_t assets = spfx_project_assets(r.project, NULL, 0);
  CHECK(run(&r, "scene.new " TWO));
  spfx_id scene = document_of(&r, TWO);
  spfx_project_update(r.project);
  CHECK_INT(spfx_project_assets(r.project, NULL, 0), assets + 1);
  CHECK(run(&r, "undo"));
  CHECK_INT(spfx_store_state(r.store, scene), SPFX_DOC_NONE);
  spfx_project_update(r.project);
  CHECK_INT(spfx_project_assets(r.project, NULL, 0), assets);
  spfx_asset_info info;
  CHECK(!spfx_project_asset(r.project, scene, &info));
  CHECK(spfx_project_save(r.project));
  CHECK(!on_disk(&r, TWO));

  CHECK(run(&r, "redo"));
  CHECK_INT(document_of(&r, TWO).value, scene.value);
  CHECK(spfx_project_save(r.project));
  CHECK(on_disk(&r, TWO));
  CHECK_INT(spfx_project_find(r.project, TWO).value, scene.value);
  // It is a file now, which undo does not delete.
  CHECK(!run(&r, "undo"));
  CHECK(strstr(r.seen.codes, "document.undo-stale") != NULL);
  CHECK_INT(spfx_project_find(r.project, TWO).value, scene.value);
  CHECK(spfx_project_save(r.project));
  CHECK(on_disk(&r, TWO));
  rig_stop(&r);
}

TEST(command_file_that_fails_leaves_no_new_scene) {
  rig r;
  rig_start(&r, "scene-file-failed");
  CHECK(!run_commands(&r, "scene.new " TWO "\nentity.add " TWO " a/b\n"));
  CHECK(strstr(r.seen.text, "Line 2 failed") != NULL);
  CHECK_INT(document_of(&r, TWO).value, 0);
  CHECK(spfx_project_save(r.project));
  CHECK(!on_disk(&r, TWO));
  CHECK(run_commands(&r, "scene.new " TWO "\nentity.add " TWO " Lamp\n"));
  CHECK(spfx_project_save(r.project));
  CHECK(on_disk(&r, TWO));
  rig_stop(&r);
}

// Later lines, and later commands, find a scene that is not a file yet, by its path.
TEST(command_later_lines_find_a_scene_made_before) {
  rig r;
  rig_start(&r, "scene-then-fill");
  CHECK(run_commands(&r, "scene.new " TWO "\nentity.add " TWO " Lamp\n"
                         "set scenes/level1.scene.toml Player script.player.source " TWO "\n"));
  spfx_id scene = document_of(&r, TWO);
  CHECK(scene.value != 0);
  CHECK(spfx_doc_find(r.store, scene, "Lamp").object.value != 0);
  spfx_ref ref;
  CHECK(spfx_doc_get_ref(r.store, at(&r, "Player"), "script.player.source", &ref));
  CHECK_INT(ref.asset.value, scene.value);
  CHECK(run(&r, "component.add scenes\\two.scene.toml Lamp light"));
  CHECK(run(&r, "entity.add ./" TWO " Other"));
  rig_stop(&r);
}
