// Keeping tuned values: what is written into the project, and why some things can't be.
#include "support.h"

#include <spfx/tools/document.h>

static spfx_store *store(fixture *f) {
  return spfx_project_store(f->project);
}

static void tune(fixture *f, spfx_entity entity, const char *key, const void *value) {
  CHECK(spfx_tune(f->inspector, f->world, entity, fixture_property(f, entity, key), value));
}

// The document text of a field of the fox, "" if it isn't written.
static const char *written(fixture *f, const char *key) {
  const char *text = spfx_doc_get(store(f), fixture_object(f, f->fox), key);
  return text ? text : "";
}

static const char *why_not(fixture *f) {
  spfx_tuned change = {0};
  CHECK_INT(fixture_changes(f, &change, 1), 1);
  return change.cannot_keep ? change.cannot_keep : "";
}

TEST(keep_writes_each_field_under_its_key_as_one_step) {
  fixture *f = fixture_open_project(false);
  tune(f, f->fox, "feel.speed", &(float){7.5f});
  tune(f, f->fox, "sprite.layer", &(int32_t){3});
  tune(f, f->fox, "script.walker.jump_height", &(double){3.25});
  spfx_tuned changes[3];
  CHECK_INT(fixture_changes(f, changes, 3), 3);
  for (int i = 0; i < 3; i++) CHECK(!changes[i].cannot_keep);
  CHECK(spfx_tune_keep(f->inspector, SPFX_TUNED_ALL));
  CHECK_INT(fixture_changes(f, changes, 3), 0);
  CHECK_STR(written(f, "feel.speed"), "7.5");
  CHECK_STR(written(f, "sprite.layer"), "3");
  CHECK_STR(written(f, "script.walker.jump_height"), "3.25");
  // The documents still have to be saved.
  CHECK(strstr(fixture_file(f, SCENE_PATH), "feel.speed = 4.0") != NULL);

  CHECK_STR(spfx_doc_undo_label(store(f), (spfx_id){0}), "Keep 3 changes");
  CHECK(spfx_doc_undo(store(f), (spfx_id){0}));
  CHECK_STR(written(f, "feel.speed"), "4.0");
  CHECK_STR(written(f, "sprite.layer"), "");
  CHECK_STR(written(f, "script.walker.jump_height"), "");
  CHECK(!spfx_doc_undo_label(store(f), (spfx_id){0}));
  fixture_close(f);
}

TEST(one_change_can_be_kept_alone) {
  fixture *f = fixture_open_project(false);
  tune(f, f->fox, "feel.speed", &(float){7});
  tune(f, f->fox, "feel.lives", &(uint32_t){5});
  CHECK(spfx_tune_keep(f->inspector, 1));
  CHECK_STR(spfx_doc_undo_label(store(f), (spfx_id){0}), "Keep Lives");
  spfx_tuned left = {0};
  CHECK_INT(fixture_changes(f, &left, 1), 1);
  CHECK_STR(left.property.key, "feel.speed");
  CHECK_STR(written(f, "feel.lives"), "5");
  CHECK_STR(written(f, "feel.speed"), "4.0");
  CHECK(!spfx_tune_keep(f->inspector, 9));
  fixture_close(f);
}

TEST(several_changes_are_kept_as_one_step) {
  fixture *f = fixture_open_project(false);
  spfx_entity passing = fixture_spawn(f, (spfx_id){0}); // Made by the game, so it has no place in the scene.
  tune(f, f->fox, "feel.speed", &(float){7});
  tune(f, f->fox, "feel.lives", &(uint32_t){5});
  tune(f, passing, "feel.speed", &(float){9});
  tune(f, f->fox, "sprite.layer", &(int32_t){3});
  CHECK(spfx_tune_keep_several(f->inspector, (const size_t[]){3, 0, 2, 0}, 4)); // In any order, or twice.
  spfx_tuned left[3] = {0};
  CHECK_INT(fixture_changes(f, left, 3), 2);
  CHECK_STR(left[0].property.key, "feel.lives");
  CHECK_STR(left[1].property.key, "feel.speed");
  CHECK(left[1].cannot_keep != NULL);
  CHECK_STR(written(f, "feel.speed"), "7.0");
  CHECK_STR(written(f, "sprite.layer"), "3");
  CHECK_STR(spfx_doc_undo_label(store(f), (spfx_id){0}), "Keep 2 changes");
  CHECK(spfx_doc_undo(store(f), (spfx_id){0}));
  CHECK_STR(written(f, "feel.speed"), "4.0");
  CHECK_STR(written(f, "sprite.layer"), "");

  CHECK(!spfx_tune_keep_several(f->inspector, (const size_t[]){1}, 1)); // Nothing of it has a place.
  CHECK(!spfx_tune_keep_several(f->inspector, (const size_t[]){9}, 1));
  CHECK(!spfx_tune_keep_several(f->inspector, (const size_t[]){0}, 0));
  CHECK(!spfx_tune_keep_several(f->inspector, NULL, 3)); // Not all of them by accident.
  CHECK(!spfx_tune_keep_several(NULL, (const size_t[]){0}, 1));
  CHECK_INT(fixture_changes(f, NULL, 0), 2);
  fixture_close(f);
}

TEST(what_is_pointed_at_is_written_by_its_lasting_name) {
  fixture *f = fixture_open_project(false);
  tune(f, f->fox, "feel.friend", &f->pond);
  spfx_id sound = spfx_project_find(f->project, "sounds/pop.wav");
  CHECK(sound.value != 0);
  tune(f, f->fox, "feel.sound", &sound);
  CHECK(spfx_tune_keep(f->inspector, SPFX_TUNED_ALL));
  CHECK(strstr(written(f, "feel.friend"), "Pond") != NULL);
  CHECK(strstr(written(f, "feel.sound"), "sounds/pop.wav") != NULL);
  spfx_ref ref;
  CHECK(spfx_doc_get_ref(store(f), fixture_object(f, f->fox), "feel.friend", &ref));
  CHECK_INT(ref.object[0].value, fixture_object(f, f->pond).object.value);
  fixture_close(f);
}

TEST(pointing_at_what_the_project_does_not_have_cannot_be_kept) {
  fixture *f = fixture_open_project(false);
  spfx_entity passing = spfx_spawn(f->world, &(spfx_spawn_desc){.name = "Splash"});
  tune(f, f->fox, "feel.friend", &passing);
  CHECK_STR(why_not(f), "It points at something made while the game was running.");
  spfx_entity elsewhere =
      spfx_spawn(f->world, &(spfx_spawn_desc){.name = "Gull", .stable_id = (spfx_id){0x9911}});
  tune(f, f->fox, "feel.friend", &elsewhere);
  CHECK_STR(why_not(f), "It points at something that isn't in this scene.");
  CHECK(!spfx_tune_keep(f->inspector, 0));
  CHECK(strstr(f->last_diag, "isn't in this scene") != NULL);
  spfx_tune_discard(f->inspector, f->world, SPFX_TUNED_ALL);
  tune(f, f->fox, "feel.sound", &(spfx_id){0x1234});
  CHECK_STR(why_not(f), "It points at a file that isn't in the project.");
  fixture_close(f);
}

TEST(what_was_made_while_playing_has_nowhere_to_be_kept) {
  fixture *f = fixture_open_project(false);
  spfx_entity passing = fixture_spawn(f, (spfx_id){0});
  tune(f, passing, "feel.speed", &(float){9});
  CHECK_STR(why_not(f), "It was made while the game was running, so there is nowhere to keep it.");
  CHECK(!spfx_tune_keep(f->inspector, 0));
  CHECK_INT(fixture_changes(f, NULL, 0), 1);
  spfx_tune_discard(f->inspector, f->world, SPFX_TUNED_ALL);

  // The pond has no script in the scene; the game gave it one.
  spfx_add(f->world, f->pond, f->script, NULL);
  tune(f, f->pond, "script.walker.jump_height", &(double){4});
  CHECK_STR(why_not(f), "The game gave it this script while running, so there is nowhere to keep it.");
  CHECK(!spfx_doc_undo_label(store(f), (spfx_id){0}));
  fixture_close(f);
}

TEST(what_was_deleted_since_says_so) {
  fixture *f = fixture_open_project(false);
  spfx_at fox = fixture_object(f, f->fox);
  tune(f, f->fox, "feel.speed", &(float){9});
  CHECK_STR(why_not(f), "");
  CHECK(spfx_doc_remove(store(f), fox));
  CHECK_STR(why_not(f), "It is no longer in its scene, so there is nowhere to keep it.");
  CHECK(!spfx_tune_keep(f->inspector, 0));
  CHECK(spfx_doc_undo(store(f), (spfx_id){0}));
  CHECK_STR(why_not(f), ""); // It is back, and so is the place to keep it.
  CHECK(spfx_tune_keep(f->inspector, 0));
  CHECK_STR(written(f, "feel.speed"), "9.0");
  fixture_close(f);
}

TEST(keeping_all_leaves_what_cannot_be_kept) {
  fixture *f = fixture_open_project(false);
  spfx_entity passing = fixture_spawn(f, (spfx_id){0});
  tune(f, passing, "feel.speed", &(float){9});
  tune(f, f->fox, "feel.speed", &(float){8});
  CHECK(spfx_tune_keep(f->inspector, SPFX_TUNED_ALL));
  CHECK_INT(fixture_changes(f, NULL, 0), 1);
  CHECK_STR(written(f, "feel.speed"), "8.0");
  // Named after the one that was written.
  CHECK_STR(spfx_doc_undo_label(store(f), (spfx_id){0}), "Keep Running speed");
  fixture_close(f);
}

TEST(a_read_only_project_keeps_nothing) {
  fixture *f = fixture_open_project(true);
  tune(f, f->fox, "feel.speed", &(float){9});
  CHECK_STR(why_not(f), "The project was opened read-only, so nothing can be written.");
  CHECK(!spfx_tune_keep(f->inspector, SPFX_TUNED_ALL));
  CHECK(!spfx_tune_keep(f->inspector, 0));
  CHECK_INT(fixture_changes(f, NULL, 0), 1);
  CHECK_STR(written(f, "feel.speed"), "4.0");
  fixture_close(f);
}

TEST(keeping_and_saving_writes_the_file_or_nothing) {
  fixture *f = fixture_open_project(false);
  tune(f, f->fox, "feel.speed", &(float){7.5f});
  f->fail_writes = true;
  CHECK(!ins_keep(f->inspector, SPFX_TUNED_ALL, true));
  CHECK_INT(fixture_changes(f, NULL, 0), 1);
  CHECK_STR(written(f, "feel.speed"), "4.0");
  CHECK(strstr(fixture_file(f, SCENE_PATH), "feel.speed = 4.0") != NULL);

  f->fail_writes = false;
  CHECK(ins_keep(f->inspector, SPFX_TUNED_ALL, true));
  CHECK_INT(fixture_changes(f, NULL, 0), 0);
  CHECK(strstr(fixture_file(f, SCENE_PATH), "feel.speed = 7.5") != NULL);
  fixture_close(f);
}

TEST(a_value_changed_in_the_document_replaces_the_one_that_waits) {
  fixture *f = fixture_open_project(false);
  tune(f, f->fox, "feel.speed", &(float){9});
  tune(f, f->fox, "feel.lives", &(uint32_t){5});
  tune(f, f->fox, "script.walker.jump_height", &(double){3.25});
  spfx_at fox = fixture_object(f, f->fox);
  CHECK(spfx_doc_set(store(f), fixture_object(f, f->pond), "feel.speed", "2.0")); // Another thing.
  CHECK_INT(fixture_changes(f, NULL, 0), 3);
  CHECK(spfx_doc_begin(store(f), "Given up"));
  CHECK(spfx_doc_set(store(f), fox, "feel.speed", "6.0"));
  spfx_doc_cancel(store(f));
  CHECK_INT(fixture_changes(f, NULL, 0), 3);
  CHECK(spfx_doc_set(store(f), fox, "feel.speed", "5.0"));
  CHECK_INT(fixture_changes(f, NULL, 0), 2);
  tune(f, f->fox, "feel.speed", &(float){9});
  CHECK(spfx_doc_undo(store(f), (spfx_id){0}));
  CHECK_INT(fixture_changes(f, NULL, 0), 2);
  CHECK(spfx_doc_redo(store(f), (spfx_id){0}));
  CHECK_INT(fixture_changes(f, NULL, 0), 2);
  CHECK(spfx_doc_set(store(f), fox, "script.walker.jump_height", "2.0"));
  CHECK_INT(fixture_changes(f, NULL, 0), 1);
  // Without the script there is nothing left that the value could belong to.
  tune(f, f->fox, "script.walker.jump_height", &(double){3.25});
  CHECK(spfx_doc_remove_component(store(f), fox, "script.walker"));
  spfx_tuned left = {0};
  CHECK_INT(fixture_changes(f, &left, 1), 1);
  CHECK_STR(left.property.key, "feel.lives");
  fixture_close(f);
}

TEST(a_renamed_file_leaves_the_values_that_wait) {
  fixture *f = fixture_open_project(false);
  tune(f, f->fox, "script.walker.jump_height", &(double){3.25}); // Which opens the scene.
  spfx_at fox = fixture_object(f, f->fox);
  CHECK(spfx_doc_set(store(f), fox, "feel.sound", "\"@0000000000a1 art/hop.wav\""));
  tune(f, f->fox, "feel.sound", &(spfx_id){0x1234});
  // Renaming a file writes its new path beside the same ID, wherever it is used.
  CHECK(spfx_doc_set(store(f), fox, "feel.sound", "\"@0000000000a1 art/jump.wav\""));
  char source[256];
  snprintf(source, sizeof(source), "%s", spfx_doc_get(store(f), fox, "script.walker.source"));
  char *folder = strstr(source, "scripts/");
  CHECK(folder != NULL);
  snprintf(folder, sizeof(source) - (size_t)(folder - source), "moved/walker.luau\"");
  CHECK(spfx_doc_set(store(f), fox, "script.walker.source", source));
  CHECK_INT(fixture_changes(f, NULL, 0), 2);
  CHECK(spfx_doc_set(store(f), fox, "feel.sound", "\"@0000000000a2 art/jump.wav\"")); // Another file.
  CHECK_INT(fixture_changes(f, NULL, 0), 1);
  fixture_close(f);
}
