// What people do to a project's files with other programs: copying, renaming and moving them, whether the
// project is open or not.
#include "project/fixture.h"

#define SCENE_HEAD "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\n"
#define HERO_ID    "7e6szaeavsnt"
#define HERO_SIDECAR                                                                                         \
  "spfx = \"asset 1\"\nid = \"" HERO_ID "\"\nsize = 3\nhash = \"ba7816bf8f01cfea414140de5dae2223\"\n"        \
  "filter = \"nearest\"\n"

static const char *path_of(const fixture *f, const char *id) {
  spfx_asset_info info;
  return spfx_project_asset(f->project, id_of(id), &info) && !info.missing ? info.path : "";
}

// Takes the index away, so the next opening knows nothing from before.
static void forget_index(const fixture *f) {
  tls_os os = tls_os_system();
  tls_os_list list;
  CHECK_INT(os.list(os.user, f->user, "index", NULL, (spfx_allocator){0}, &list), TLS_OS_OK);
  CHECK_INT(list.count, 1);
  for (int i = 0; i < list.count; i++)
    CHECK_INT(os.remove_path(os.user, f->user, list.items[i].path), TLS_OS_OK);
  tls_os_list_free(&list);
}

static void reopen(fixture *f) {
  fixture_close(f);
  f->said[0] = 0;
  fixture_open(f);
}

// ---- Copies ----

TEST(repair_a_copy_stays_a_copy_after_reopening) {
  fixture f;
  fixture_new(&f, "copy");
  fixture_open(&f);
  spfx_project_update(f.project);
  // Its name is shorter and comes first, so only the index knows better.
  put(&f, "scenes/a.scene.toml", SCENE_HEAD "speed = 9\n");
  look_again(&f);
  CHECK(said(&f, "project.repeated-id"));
  spfx_id copy = spfx_project_find(f.project, "scenes/a.scene.toml");
  CHECK(copy.value && copy.value != id_of(SCENE_ID).value);
  for (int i = 0; i < 2; i++) {
    CHECK_STR(path_of(&f, SCENE_ID), "scenes/one.scene.toml");
    CHECK_INT(spfx_project_find(f.project, "scenes/a.scene.toml").value, copy.value);
    CHECK_INT(spfx_project_assets(f.project, NULL, 0), 3);
    // Nothing is written before the person saves.
    CHECK_STR(text_of(&f, "scenes/a.scene.toml"), SCENE_HEAD "speed = 9\n");
    if (!i) reopen(&f);
  }
  CHECK(said(&f, "project.repeated-id"));
  CHECK(spfx_project_check(f.project) >= 1);
  CHECK(spfx_project_save(f.project));
  char id[SPFX_ID_TEXT_SIZE], text[128];
  spfx_id_format(copy, id);
  snprintf(text, sizeof(text), "spfx = \"scene 1\"\nid = \"%s\"\nspeed = 9\n", id);
  CHECK_STR(text_of(&f, "scenes/a.scene.toml"), text);
  CHECK_STR(text_of(&f, "scenes/one.scene.toml"), SCENE_HEAD "speed = 1\n");
  CHECK_INT(spfx_project_check(f.project), 0);
  reopen(&f);
  CHECK_STR(f.said, "");
  CHECK_INT(spfx_project_find(f.project, "scenes/a.scene.toml").value, copy.value);
  CHECK_STR(path_of(&f, SCENE_ID), "scenes/one.scene.toml");
  fixture_end(&f);
}

TEST(repair_without_an_index_references_and_names_decide) {
  fixture f;
  fixture_new(&f, "guess");
  put(&f, "scenes/a.scene.toml", SCENE_HEAD "speed = 9\n");
  put(&f, "materials/red copy.material.toml", "spfx = \"material 1\"\nid = \"3f5kznwj47ta\"\n");
  put(&f, "materials/red.material.toml", "spfx = \"material 1\"\nid = \"3f5kznwj47ta\"\n");
  fixture_open(&f);
  // project.toml names scenes/one.scene.toml. Nothing names a material.
  CHECK_STR(path_of(&f, SCENE_ID), "scenes/one.scene.toml");
  CHECK_STR(path_of(&f, "3f5kznwj47ta"), "materials/red.material.toml");
  reopen(&f);
  forget_index(&f);
  fixture_close(&f);
  fixture_open(&f);
  CHECK_STR(path_of(&f, SCENE_ID), "scenes/one.scene.toml");
  fixture_end(&f);
}

TEST(repair_a_damaged_index_costs_only_the_guess) {
  fixture f;
  fixture_new(&f, "index");
  fixture_open(&f);
  fixture_close(&f);
  tls_os os = tls_os_system();
  tls_os_list list;
  CHECK_INT(os.list(os.user, f.user, "index", NULL, (spfx_allocator){0}, &list), TLS_OS_OK);
  CHECK_INT(list.count, 1);
  if (list.count) put_bytes(f.user, list.items[0].path, "SPFXIDX1 but not one", 20);
  fixture_open(&f);
  CHECK_STR(f.said, "");
  CHECK_STR(path_of(&f, SCENE_ID), "scenes/one.scene.toml");
  fixture_close(&f);
  // It is whole again.
  tls_os_data data;
  prj_index index;
  spfx_allocator a = bas_allocator_or_default((spfx_allocator){0});
  CHECK_INT(os.read_file(os.user, f.user, list.items[0].path, 1 << 16, a, &data), TLS_OS_OK);
  CHECK(prj_index_decode(a, data.bytes, data.size, &index));
  CHECK_INT(index.items.count, 2);
  prj_index_free(a, &index);
  tls_os_data_free(a, &data);
  tls_os_list_free(&list);
  fixture_open(&f);
  fixture_end(&f);
}

TEST(repair_never_in_a_read_only_project) {
  fixture f;
  fixture_new(&f, "readonly");
  put(&f, "scenes/one copy.scene.toml", SCENE_HEAD "speed = 9\n");
  f.read_only = true;
  fixture_open(&f);
  CHECK(said(&f, "project.repeated-id"));
  CHECK_STR(path_of(&f, SCENE_ID), "scenes/one.scene.toml");
  CHECK_INT(spfx_project_assets(f.project, NULL, 0), 2);
  CHECK(spfx_project_check(f.project) >= 1);
  CHECK(!spfx_project_save(f.project));
  CHECK_STR(text_of(&f, "scenes/one copy.scene.toml"), SCENE_HEAD "speed = 9\n");
  fixture_end(&f);
}

TEST(repair_a_copy_takes_the_id_when_the_original_goes) {
  fixture f;
  fixture_new(&f, "handover");
  fixture_open(&f);
  put(&f, "levels/one.scene.toml", SCENE_HEAD "speed = 1\n");
  look_again(&f);
  spfx_id copy = spfx_project_find(f.project, "levels/one.scene.toml");
  CHECK(copy.value != id_of(SCENE_ID).value);
  drop(&f, "scenes/one.scene.toml");
  look_again(&f);
  CHECK_STR(path_of(&f, SCENE_ID), "levels/one.scene.toml");
  spfx_asset_info info;
  CHECK(!spfx_project_asset(f.project, copy, &info));
  CHECK(spfx_project_save(f.project));
  CHECK_STR(text_of(&f, "levels/one.scene.toml"), SCENE_HEAD "speed = 1\n");
  CHECK_INT(spfx_project_check(f.project), 0);
  fixture_end(&f);
}

TEST(repair_a_copy_someone_uses_keeps_its_own_id) {
  fixture f;
  fixture_new(&f, "used");
  fixture_open(&f);
  put(&f, "levels/one.scene.toml", SCENE_HEAD "speed = 1\n");
  look_again(&f);
  spfx_id copy = spfx_project_find(f.project, "levels/one.scene.toml");
  spfx_ref ref = {.asset = copy};
  CHECK(spfx_doc_set_ref(spfx_project_store(f.project), (spfx_at){.doc = id_of(PROJECT_ID)}, "next", &ref,
                         "levels/one.scene.toml"));
  drop(&f, "scenes/one.scene.toml");
  look_again(&f);
  CHECK_INT(spfx_project_find(f.project, "levels/one.scene.toml").value, copy.value);
  CHECK(spfx_project_save(f.project));
  char id[SPFX_ID_TEXT_SIZE];
  spfx_id_format(copy, id);
  CHECK(strstr(text_of(&f, "levels/one.scene.toml"), id) != NULL);
  CHECK(strstr(text_of(&f, "project.toml"), id) != NULL);
  fixture_end(&f);
}

TEST(repair_copies_of_scripts_and_pictures) {
  fixture f;
  fixture_new(&f, "kinds");
  put(&f, "scripts/a.luau", "-- Moves.\n-- spfx:id 3f5kznwj47ta\nprint(1)\n");
  put(&f, "art/hero.png", "abc");
  put(&f, "art/hero.png.meta.toml", HERO_SIDECAR);
  fixture_open(&f);
  put(&f, "scripts/a copy.luau", "-- Moves.\n-- spfx:id 3f5kznwj47ta\nprint(2)\n");
  put(&f, "art/hero copy.png", "abc");
  put(&f, "art/hero copy.png.meta.toml", HERO_SIDECAR);
  look_again(&f);
  spfx_id script = spfx_project_find(f.project, "scripts/a copy.luau");
  spfx_id picture = spfx_project_find(f.project, "art/hero copy.png");
  CHECK_STR(path_of(&f, "3f5kznwj47ta"), "scripts/a.luau");
  CHECK_STR(path_of(&f, HERO_ID), "art/hero.png");
  // An edit from outside before the save.
  put(&f, "scripts/a copy.luau", "-- Moves.\n-- spfx:id 3f5kznwj47ta\nprint(3)\n");
  look_again(&f);
  CHECK_INT(spfx_project_find(f.project, "scripts/a copy.luau").value, script.value);
  CHECK(spfx_project_save(f.project));
  char id[SPFX_ID_TEXT_SIZE], text[256];
  spfx_id_format(script, id);
  snprintf(text, sizeof(text), "-- Moves.\n-- spfx:id %s\nprint(3)\n", id);
  CHECK_STR(text_of(&f, "scripts/a copy.luau"), text);
  spfx_id_format(picture, id);
  snprintf(text, sizeof(text), "id = \"%s\"\n", id);
  CHECK(strstr(text_of(&f, "art/hero copy.png.meta.toml"), text) != NULL);
  CHECK(strstr(text_of(&f, "art/hero copy.png.meta.toml"), "filter = \"nearest\"\n") != NULL);
  CHECK_STR(text_of(&f, "art/hero.png.meta.toml"), HERO_SIDECAR);
  CHECK_INT(spfx_project_check(f.project), 0);
  fixture_end(&f);
}

// ---- Moves ----

static void picture_project(fixture *f, const char *name) {
  fixture_new(f, name);
  put(f, "art/hero.png", "abc");
  put(f, "art/hero.png.meta.toml", HERO_SIDECAR);
  put(f, "scenes/one.scene.toml", SCENE_HEAD "texture = \"@" HERO_ID " art/hero.png\"\n");
}

static void check_moved(fixture *f, const char *to) {
  char sidecar[256];
  snprintf(sidecar, sizeof(sidecar), "%s.meta.toml", to);
  CHECK_STR(path_of(f, HERO_ID), to);
  CHECK_INT(spfx_project_check(f->project), 0);
  // The settings came along, though nothing is written yet.
  char filter[32] = "";
  CHECK(prj_load(f->project, id_of(HERO_ID)));
  spfx_doc_get_string(spfx_project_store(f->project), (spfx_at){.doc = id_of(HERO_ID)}, "filter", filter,
                      sizeof(filter));
  CHECK_STR(filter, "nearest");
  CHECK(there(f, "art/hero.png.meta.toml"));
  CHECK(!there(f, sidecar));
  CHECK(spfx_project_save(f->project));
  CHECK_STR(text_of(f, sidecar), HERO_SIDECAR);
  CHECK(!there(f, "art/hero.png.meta.toml"));
  look_again(f);
  CHECK_STR(path_of(f, HERO_ID), to);
  CHECK_INT(spfx_project_check(f->project), 0);
}

TEST(repair_a_renamed_picture_keeps_its_id) {
  for (int open = 0; open < 2; open++) {
    fixture f;
    picture_project(&f, "picture");
    if (open) fixture_open(&f);
    move(&f, "art/hero.png", "pictures/knight.png");
    if (open)
      look_again(&f);
    else
      fixture_open(&f);
    CHECK(said(&f, "project.moved"));
    check_moved(&f, "pictures/knight.png");
    reopen(&f);
    CHECK_STR(f.said, "");
    CHECK_STR(path_of(&f, HERO_ID), "pictures/knight.png");
    fixture_end(&f);
  }
}

TEST(repair_a_rename_that_is_taken_back) {
  fixture f;
  picture_project(&f, "back");
  fixture_open(&f);
  move(&f, "art/hero.png", "art/knight.png");
  look_again(&f);
  CHECK_STR(path_of(&f, HERO_ID), "art/knight.png");
  move(&f, "art/knight.png", "art/hero.png");
  look_again(&f);
  CHECK_STR(path_of(&f, HERO_ID), "art/hero.png");
  CHECK(spfx_project_save(f.project));
  CHECK_STR(text_of(&f, "art/hero.png.meta.toml"), HERO_SIDECAR);
  CHECK(!there(&f, "art/knight.png.meta.toml"));
  CHECK_INT(spfx_project_check(f.project), 0);
  // Gone for good, the settings that are left still say what is missing.
  move(&f, "art/hero.png", "art/knight.png");
  look_again(&f);
  drop(&f, "art/knight.png");
  look_again(&f);
  look_again(&f);
  CHECK(spfx_project_save(f.project));
  CHECK_STR(text_of(&f, "art/hero.png.meta.toml"), HERO_SIDECAR);
  put(&f, "art/hero.png", "abc");
  look_again(&f);
  CHECK_STR(path_of(&f, HERO_ID), "art/hero.png");
  fixture_end(&f);
}

TEST(repair_only_the_same_picture_is_taken_for_it) {
  fixture f;
  picture_project(&f, "other");
  put(&f, "art/b.png", "abd"); // As large, but another picture.
  drop(&f, "art/hero.png");
  fixture_open(&f);
  CHECK_STR(path_of(&f, HERO_ID), "");
  CHECK(spfx_project_find(f.project, "art/b.png").value != 0);
  CHECK(spfx_project_check(f.project) >= 1);
  CHECK(spfx_project_save(f.project));
  CHECK_STR(text_of(&f, "art/hero.png.meta.toml"), HERO_SIDECAR);
  fixture_end(&f);
}

// The index knows the picture as it was cooked or read last, not as the last save described it.
TEST(repair_the_index_knows_a_picture_that_was_changed) {
  fixture f;
  picture_project(&f, "changed");
  put(&f, "art/hero.png", "abcdef");
  fixture_open(&f);
  prj_file *hero = prj_file_of(f.project, id_of(HERO_ID));
  CHECK(hero && prj_content_read(f.project, hero));
  fixture_close(&f);
  move(&f, "art/hero.png", "art/knight.png");
  fixture_open(&f);
  CHECK_STR(path_of(&f, HERO_ID), "art/knight.png");
  fixture_end(&f);
}

TEST(repair_a_file_without_a_written_id_is_followed_while_open) {
  fixture f;
  fixture_new(&f, "derived_move");
  put(&f, "art/hero.png", "abc");
  fixture_open(&f);
  spfx_id hero = spfx_project_find(f.project, "art/hero.png");
  spfx_ref ref = {.asset = hero};
  CHECK(spfx_doc_set_ref(spfx_project_store(f.project), (spfx_at){.doc = id_of(PROJECT_ID)}, "icon", &ref,
                         "art/hero.png"));
  move(&f, "art/hero.png", "art/knight.png");
  look_again(&f);
  CHECK_INT(spfx_project_find(f.project, "art/knight.png").value, hero.value);
  // A new file takes the old name. The ID its path would give is in use.
  put(&f, "art/hero.png", "abcd");
  look_again(&f);
  CHECK(spfx_project_find(f.project, "art/hero.png").value != hero.value);
  CHECK_INT(spfx_project_find(f.project, "art/knight.png").value, hero.value);
  CHECK(spfx_project_save(f.project));
  CHECK(there(&f, "art/knight.png.meta.toml"));
  CHECK_INT(spfx_project_check(f.project), 0);
  reopen(&f);
  CHECK_INT(spfx_project_find(f.project, "art/knight.png").value, hero.value);
  CHECK(spfx_project_find(f.project, "art/hero.png").value != hero.value);
  CHECK_STR(f.said, "");
  fixture_end(&f);
}

// Whether a folder lists this path letter by letter. Asking for the path itself finds it in any spelling.
static bool listed_as(const fixture *f, const char *path) {
  tls_os os = tls_os_system();
  tls_os_list list;
  CHECK_INT(os.list(os.user, f->root, "", NULL, (spfx_allocator){0}, &list), TLS_OS_OK);
  bool found = false;
  for (int i = 0; i < list.count; i++) found |= !strcmp(list.items[i].path, path);
  tls_os_list_free(&list);
  return found;
}

// Each time the system is asked first: if it still has the old name, the rename failed and not the project.
TEST(repair_a_name_that_changes_only_in_letter_case) {
  fixture f;
  picture_project(&f, "case");
  if (!there(&f, "art/HERO.png")) { // Here they are two files, and nothing about the names is special.
    fixture_open(&f);
    fixture_end(&f);
    return;
  }
  fixture_open(&f);
  move(&f, "art/hero.png", "art/Hero.png");
  CHECK(listed_as(&f, "art/Hero.png") && !listed_as(&f, "art/hero.png"));
  prj_sync(f.project, (const char *const[]){"art/Hero.png"}, 1);
  CHECK(!said(&f, "project.same-name"));
  CHECK_STR(path_of(&f, HERO_ID), "art/Hero.png");
  move(&f, "art/Hero.png", "art/hero.png");
  CHECK(listed_as(&f, "art/hero.png") && !listed_as(&f, "art/Hero.png"));
  prj_sync(f.project, (const char *const[]){"art/Hero.png", "art/hero.png"}, 2);
  CHECK(!said(&f, "project.same-name"));
  CHECK_STR(path_of(&f, HERO_ID), "art/hero.png");
  // A folder too.
  move(&f, "art", "Art");
  CHECK(listed_as(&f, "Art") && !listed_as(&f, "art"));
  prj_sync(f.project, (const char *const[]){"Art", "art"}, 2);
  CHECK(!said(&f, "project.same-name"));
  CHECK_STR(path_of(&f, HERO_ID), "Art/hero.png");
  fixture_end(&f);
}

// ---- The index ----

TEST(index_round_trip_and_damage) {
  spfx_allocator a = bas_allocator_or_default((spfx_allocator){0});
  prj_index_entry items[] = {
      {.path = "art/hero.png", .id = {7}, .content = {.known = true, .size = 3, .hash = {1, 2, 3}}},
      {.path = "scenes/one.scene.toml", .id = {8}}};
  prj_index index = {.project = {42}};
  index.items.items = items;
  index.items.count = 2;
  tls_os_data data;
  prj_index_encode(a, &index, &data);
  prj_index back;
  CHECK(prj_index_decode(a, data.bytes, data.size, &back));
  CHECK_INT(back.project.value, 42);
  CHECK_INT(back.items.count, 2);
  if (back.items.count == 2) {
    CHECK_STR(back.items.items[0].path, "art/hero.png");
    CHECK_INT(back.items.items[0].id.value, 7);
    CHECK(back.items.items[0].content.known && back.items.items[0].content.size == 3);
    CHECK_INT(back.items.items[0].content.hash[2], 3);
    CHECK(!back.items.items[1].content.known);
  }
  prj_index_free(a, &back);
  for (size_t size = 0; size < data.size; size++) CHECK(!prj_index_decode(a, data.bytes, size, &back));
  for (size_t i = 0; i < data.size; i++) {
    data.bytes[i] ^= 0x10;
    CHECK(!prj_index_decode(a, data.bytes, data.size, &back));
    data.bytes[i] ^= 0x10;
  }
  tls_os_data_free(a, &data);
  // Whole, but not what this program would write.
  static const char *const wrong[] = {"../other", "/etc/passwd", "a//b", ".git/config", "z.png"};
  for (int i = 0; i < BAS_COUNT(wrong); i++) {
    char path[64];
    snprintf(path, sizeof(path), "%s", wrong[i]);
    items[0].path = path;
    prj_index_encode(a, &index, &data);
    CHECK(!prj_index_decode(a, data.bytes, data.size, &back));
    tls_os_data_free(a, &data);
  }
}

// The fuzz corpus is only worth something while its files are accepted.
TEST(index_corpus_is_read) {
  spfx_allocator a = bas_allocator_or_default((spfx_allocator){0});
  tls_os os = tls_os_system();
  tls_os_data data;
  prj_index index;
  CHECK_INT(os.read_file(os.user, "fuzz/corpus/file_index", "two_files.bin", 1 << 16, a, &data), TLS_OS_OK);
  CHECK(prj_index_decode(a, data.bytes, data.size, &index));
  CHECK_INT(index.items.count, 2);
  prj_index_free(a, &index);
  tls_os_data_free(a, &data);
}

// A new file under the name of one that moved away takes over the settings file left there. The save that
// moves the old settings must not remove it, whether the project has seen the new file or not.
TEST(repair_a_new_file_keeps_the_settings_file_left_under_its_name) {
  for (int seen = 1; seen >= 0; seen--) {
    fixture f;
    fixture_new(&f, "left-taken");
    put(&f, "art/a.png", "abc");
    put(&f, "art/a.png.meta.toml", HERO_SIDECAR);
    fixture_open(&f);
    move(&f, "art/a.png", "art/b.png");
    look_again(&f);
    CHECK_STR(path_of(&f, HERO_ID), "art/b.png");
    put(&f, "art/a.png", "xyz");
    if (seen) look_again(&f);
    CHECK(spfx_project_save(f.project));
    CHECK(there(&f, "art/a.png.meta.toml"));
    CHECK(strstr(text_of(&f, "art/b.png.meta.toml"), "filter = \"nearest\"") != NULL);
    reopen(&f);
    CHECK_STR(path_of(&f, HERO_ID), "art/b.png");
    CHECK(there(&f, "art/a.png.meta.toml"));
    fixture_end(&f);
  }
}
