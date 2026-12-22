#include "faulty_os.h"
#include "project/fixture.h"

#ifndef _WIN32
#include <sys/stat.h>
#endif

static spfx_id scene_of(fixture *f, const char *path) {
  spfx_id scene = spfx_project_find(f->project, path);
  CHECK(scene.value != 0);
  return scene;
}

static void set_speed(fixture *f, const char *path, int speed) {
  CHECK(
      spfx_doc_set_int(spfx_project_store(f->project), (spfx_at){.doc = scene_of(f, path)}, "speed", speed));
}

TEST(save_writes_only_what_changed) {
  fixture f;
  fixture_new(&f, "save");
  put(&f, "scenes/two.scene.toml",
      "spfx = \"scene 1\"\nid = \"3f5kznwj47ta\"\n# Mine\nspeed   =  1 # slow\n");
  fixture_open(&f);
  spfx_store *store = spfx_project_store(f.project);
  CHECK(spfx_project_save(f.project)); // Nothing to do.
  spfx_id two = scene_of(&f, "scenes/two.scene.toml");
  set_speed(&f, "scenes/two.scene.toml", 7);
  CHECK(spfx_store_dirty(store, two));
  CHECK(spfx_project_save(f.project));
  CHECK(!spfx_store_dirty(store, two));
  CHECK_STR(text_of(&f, "scenes/two.scene.toml"),
            "spfx = \"scene 1\"\nid = \"3f5kznwj47ta\"\n# Mine\nspeed   =  7 # slow\n");
  // What this program wrote is no news to it.
  look_again(&f);
  CHECK(!heard(&f, SPFX_PROJECT_RELOADED, two));
  fixture_end(&f);
}

TEST(save_new_documents) {
  fixture f;
  fixture_new(&f, "save-new");
  fixture_open(&f);
  spfx_store *store = spfx_project_store(f.project);
  spfx_id level = spfx_store_new(store, "scene", "scenes/deep/down/new.scene.toml");
  CHECK(level.value != 0);
  spfx_project_update(f.project);
  spfx_asset_info info;
  CHECK(spfx_project_asset(f.project, level, &info));
  CHECK_STR(info.path, "scenes/deep/down/new.scene.toml");
  CHECK(spfx_project_save(f.project));
  CHECK(strstr(text_of(&f, "scenes/deep/down/new.scene.toml"), "spfx = \"scene 1\"") != NULL);
  fixture_close(&f);

  static const char *const refused[] = {"../out.scene.toml", "/out.scene.toml", ".git/x.toml",
                                        "scenes/one.scene.toml", "art/x.png"};
  for (int i = 0; i < BAS_COUNT(refused); i++) {
    fixture_open(&f);
    f.said[0] = 0;
    CHECK(spfx_store_new(spfx_project_store(f.project), "scene", refused[i]).value != 0);
    set_speed(&f, "scenes/one.scene.toml", 5);
    CHECK(!spfx_project_save(f.project));
    CHECK(said(&f, "save.new-path"));
    CHECK(strstr(text_of(&f, "scenes/one.scene.toml"), "speed = 1") != NULL);
    fixture_close(&f);
  }
  fixture_end(&f);
}

// ---- All or nothing ----

static const char *const saved[] = {"scenes/one.scene.toml", "scenes/two.scene.toml", "scenes/new.scene.toml",
                                    "art/hero.png.meta.toml", "scripts/a.luau"};
enum { SAVED = 5 };

static void restore(fixture *f) {
  tls_os os = tls_os_system();
  for (int i = 0; i < SAVED; i++) os.remove_path(os.user, f->root, saved[i]);
  put(f, saved[0], "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\nspeed = 1\n");
  put(f, saved[1], "spfx = \"scene 1\"\nid = \"3f5kznwj47ta\"\nspeed = 1\n");
  put(f, saved[4], "print(1)\n");
  put(f, "art/hero.png", "abc");
}

static bool is_new(const fixture *f, int i) {
  const char *text = text_of(f, saved[i]);
  if (i < 2) return strstr(text, "speed = 2\n") != NULL;
  if (i == 2) return strstr(text, "speed = 3\n") != NULL;
  return strstr(text, i == 3 ? "hash = " : "-- spfx:id ") != NULL;
}

static bool is_old(const fixture *f, int i) {
  if (i < 2) return strstr(text_of(f, saved[i]), "speed = 1\n") != NULL;
  if (i < 4) return !there(f, saved[i]);
  return !strcmp(text_of(f, saved[i]), "print(1)\n");
}

static void edit_all(fixture *f) {
  spfx_store *store = spfx_project_store(f->project);
  set_speed(f, saved[0], 2);
  set_speed(f, saved[1], 2);
  spfx_at first = {.doc = scene_of(f, saved[0])};
  spfx_id level = spfx_store_new(store, "scene", saved[2]);
  CHECK(spfx_doc_set_int(store, (spfx_at){.doc = level}, "speed", 3));
  spfx_ref hero = {.asset = spfx_project_find(f->project, "art/hero.png")};
  spfx_ref script = {.asset = spfx_project_find(f->project, saved[4])};
  CHECK(spfx_doc_set_ref(store, first, "texture", &hero, "art/hero.png"));
  CHECK(spfx_doc_set_ref(store, first, "script", &script, saved[4]));
}

static bool leftovers(const fixture *f) {
  tls_os os = tls_os_system();
  tls_os_list list;
  bool found = false;
  if (os.list(os.user, f->root, "", NULL, (spfx_allocator){0}, &list) != TLS_OS_OK) return true;
  for (int i = 0; i < list.count; i++) found |= strstr(list.items[i].path, TLS_TEMP_SUFFIX) != NULL;
  tls_os_list_free(&list);
  return found;
}

// Saves with the n-th change to the disk failing. Returns whether the save got that far.
static bool save_with_fault(fixture *f, int n, bool stop) {
  restore(f);
  faulty_os faulty = {.inner = tls_os_system()};
  f->os = faulty_os_table(&faulty);
  fixture_open(f);
  edit_all(f);
  faulty.calls = 0;
  faulty.fail_at = n;
  faulty.stop = stop;
  bool ok = spfx_project_save(f->project);
  bool reached = faulty.calls >= n;
  if (!stop && !ok) {
    // The program goes on, so trying again must bring everything over.
    faulty.fail_at = 0;
    CHECK(spfx_project_save(f->project));
    ok = true;
  }
  if (!reached) CHECK(ok);
  // As after a crash: nothing more is written on closing.
  fixture_close(f);
  f->os = tls_os_system();
  fixture_open(f);
  int new_ones = 0, old_ones = 0;
  for (int i = 0; i < SAVED; i++) {
    new_ones += is_new(f, i);
    old_ones += is_old(f, i);
  }
  if (!(new_ones == SAVED || (!ok && old_ones == SAVED)))
    test_fail(__FILE__, __LINE__, "%s at change %d: %d new, %d old", stop ? "stopping" : "failing", n,
              new_ones, old_ones);
  CHECK_INT(spfx_project_check(f->project), 0);
  if (new_ones == SAVED && ok) CHECK(!leftovers(f));
  // A later save clears nothing it should not, and works.
  set_speed(f, saved[0], 8);
  CHECK(spfx_project_save(f->project));
  CHECK(strstr(text_of(f, saved[0]), "speed = 8\n") != NULL);
  fixture_close(f);
  return reached;
}

TEST(save_is_all_or_nothing) {
  fixture f;
  fixture_new(&f, "atomic");
  for (int stop = 0; stop < 2; stop++) {
    int n = 1;
    while (n < 200 && save_with_fault(&f, n, stop)) n++;
    CHECK(n > 10); // Five files, their places and the list.
    CHECK(n < 200);
  }
  fixture_end(&f);
}

TEST(save_one_file_that_fails) {
  fixture f;
  fixture_new(&f, "one");
  for (int n = 1; n < 20; n++) {
    put(&f, "scenes/one.scene.toml", "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\nspeed = 1\n");
    faulty_os faulty = {.inner = tls_os_system()};
    f.os = faulty_os_table(&faulty);
    fixture_open(&f);
    set_speed(&f, "scenes/one.scene.toml", 2);
    faulty.calls = 0, faulty.fail_at = n, faulty.stop = true;
    bool ok = spfx_project_save(f.project), reached = faulty.calls >= n;
    fixture_close(&f);
    const char *text = text_of(&f, "scenes/one.scene.toml");
    CHECK(strstr(text, "speed = 2\n") || (!ok && strstr(text, "speed = 1\n")));
    if (!reached) break;
  }
  fixture_end(&f);
}

// ---- Other programs ----

TEST(save_takes_in_what_others_changed) {
  fixture f;
  fixture_new(&f, "merge");
  put(&f, "scenes/one.scene.toml", "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\nspeed = 1\nheight = 1\n");
  fixture_open(&f);
  set_speed(&f, "scenes/one.scene.toml", 2);
  put(&f, "scenes/one.scene.toml", "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\nspeed = 1\nheight = 33\n");
  CHECK(spfx_project_save(f.project));
  CHECK_STR(text_of(&f, "scenes/one.scene.toml"),
            "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\nspeed = 2\nheight = 33\n");
  CHECK(heard(&f, SPFX_PROJECT_RELOADED, id_of(SCENE_ID)));
  fixture_end(&f);
}

TEST(save_keeps_a_copy_of_what_it_overwrites) {
  fixture f;
  fixture_new(&f, "backup");
  fixture_open(&f);
  set_speed(&f, "scenes/one.scene.toml", 2);
  put(&f, "scenes/one.scene.toml", "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\nspeed = 777\n");
  CHECK(spfx_project_save(f.project));
  CHECK(heard(&f, SPFX_PROJECT_CONFLICT, id_of(SCENE_ID)));
  CHECK(strstr(text_of(&f, "scenes/one.scene.toml"), "speed = 2\n") != NULL);
  tls_os_list list;
  tls_os os = tls_os_system();
  bool kept = false;
  CHECK_INT(os.list(os.user, f.root, ".spfx", NULL, (spfx_allocator){0}, &list), TLS_OS_OK);
  for (int i = 0; i < list.count; i++)
    kept |= list.items[i].info.kind == TLS_KIND_FILE &&
            strstr(text_of(&f, list.items[i].path), "speed = 777\n") != NULL;
  tls_os_list_free(&list);
  CHECK(kept);
  fixture_end(&f);
}

TEST(save_is_blocked_by_damage) {
  fixture f;
  fixture_new(&f, "damaged");
  put(&f, "scenes/two.scene.toml", "spfx = \"scene 1\"\nid = \"3f5kznwj47ta\"\nspeed = 1\n");
  fixture_open(&f);
  set_speed(&f, "scenes/one.scene.toml", 2);
  set_speed(&f, "scenes/two.scene.toml", 2);
  static const char damaged[] = "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\nspeed = = 5\n";
  put(&f, "scenes/one.scene.toml", damaged);
  CHECK(!spfx_project_save(f.project));
  CHECK(said(&f, "save.damaged-outside"));
  CHECK_STR(text_of(&f, "scenes/one.scene.toml"), damaged);
  CHECK(strstr(text_of(&f, "scenes/two.scene.toml"), "speed = 1\n") != NULL);
  CHECK(spfx_store_dirty(spfx_project_store(f.project), id_of(SCENE_ID)));
  put(&f, "scenes/one.scene.toml", "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\nspeed = 1\n");
  CHECK(spfx_project_save(f.project));
  CHECK(strstr(text_of(&f, "scenes/one.scene.toml"), "speed = 2\n") != NULL);
  CHECK(strstr(text_of(&f, "scenes/two.scene.toml"), "speed = 2\n") != NULL);
  fixture_end(&f);
}

#ifdef _WIN32
static void set_read_only(const fixture *f, const char *path, bool read_only) {
  char full[1200];
  snprintf(full, sizeof(full), "%s/%s", f->root, path);
  CHECK(SetFileAttributesA(full, read_only ? FILE_ATTRIBUTE_READONLY : FILE_ATTRIBUTE_NORMAL));
}
#else
static void set_mode(const fixture *f, const char *path, unsigned mode) {
  char full[1200];
  snprintf(full, sizeof(full), "%s/%s", f->root, path);
  CHECK_INT(chmod(full, (mode_t)mode), 0);
}
static void set_read_only(const fixture *f, const char *path, bool read_only) {
  set_mode(f, path, read_only ? 0444 : 0644);
}

TEST(save_keeps_the_permissions_of_a_file) {
  fixture f;
  fixture_new(&f, "mode");
  fixture_open(&f);
  set_mode(&f, "scenes/one.scene.toml", 0600);
  set_speed(&f, "scenes/one.scene.toml", 2);
  CHECK(spfx_project_save(f.project));
  char full[1200];
  struct stat st;
  snprintf(full, sizeof(full), "%s/scenes/one.scene.toml", f.root);
  CHECK_INT(stat(full, &st), 0);
  CHECK_INT(st.st_mode & 07777, 0600);
  fixture_end(&f);
}
#endif

TEST(save_refuses_a_read_only_file_and_names_it) {
  fixture f;
  fixture_new(&f, "read-only");
  put(&f, "scenes/two.scene.toml", "spfx = \"scene 1\"\nid = \"3f5kznwj47ta\"\nspeed = 1\n");
  fixture_open(&f);
  set_speed(&f, "scenes/one.scene.toml", 2);
  set_speed(&f, "scenes/two.scene.toml", 2);
  set_read_only(&f, "scenes/two.scene.toml", true);
  CHECK(!spfx_project_save(f.project));
  CHECK(said(&f, "save.read-only-file"));
  CHECK(strstr(f.message, "scenes/two.scene.toml") != NULL);
  CHECK(strstr(text_of(&f, "scenes/one.scene.toml"), "speed = 1\n") != NULL);
  CHECK(strstr(text_of(&f, "scenes/two.scene.toml"), "speed = 1\n") != NULL);
  CHECK(!there(&f, "scenes/one.scene.toml" TLS_TEMP_SUFFIX));
  set_read_only(&f, "scenes/two.scene.toml", false);
  CHECK(spfx_project_save(f.project));
  CHECK(strstr(text_of(&f, "scenes/two.scene.toml"), "speed = 2\n") != NULL);
  fixture_end(&f);
}

TEST(save_waits_for_no_open_step_and_no_other_program) {
  fixture f;
  fixture_new(&f, "blocked");
  fixture_open(&f);
  spfx_store *store = spfx_project_store(f.project);
  CHECK(spfx_doc_begin(store, "Drag"));
  set_speed(&f, "scenes/one.scene.toml", 2);
  CHECK(!spfx_project_save(f.project));
  CHECK(said(&f, "save.step-open"));
  CHECK(spfx_doc_commit(store));
  prj_save_lock lock;
  CHECK(prj_save_lock_take(f.project, &lock));
  CHECK(!spfx_project_save(f.project));
  CHECK(said(&f, "save.busy"));
  prj_save_lock_drop(f.project, &lock);
  CHECK(spfx_project_save(f.project));
  fixture_end(&f);
}

TEST(save_ignores_a_damaged_list) {
  fixture f;
  fixture_new(&f, "bad-list");
  fixture_open(&f);
  prj_save_lock lock;
  CHECK(prj_save_lock_take(f.project, &lock));
  prj_save_lock_drop(f.project, &lock);
  fixture_close(&f);
  put_bytes(f.user, lock.name, "SPFXSAV1 nonsense", 17);
  fixture_open(&f);
  set_speed(&f, "scenes/one.scene.toml", 2);
  CHECK(spfx_project_save(f.project));
  CHECK(strstr(text_of(&f, "scenes/one.scene.toml"), "speed = 2\n") != NULL);
  fixture_end(&f);
}

// Someone made the file read-only after the save was cut off.
TEST(save_finishes_an_earlier_one_when_the_file_can_be_written) {
  static const char after[] = "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\nspeed = 2\n";
  char path[] = "scenes/one.scene.toml";
  spfx_allocator a = bas_allocator_or_default((spfx_allocator){0});
  fixture f;
  fixture_new(&f, "unfinished");
  fixture_open(&f);
  prj_save_lock lock;
  CHECK(prj_save_lock_take(f.project, &lock));
  prj_save_lock_drop(f.project, &lock);
  fixture_close(&f);
  const char *before = text_of(&f, path);
  prj_manifest_item item = {path, tls_sha256_of(before, strlen(before)), tls_sha256_of(after, strlen(after))};
  prj_manifest manifest = {.project = id_of(PROJECT_ID)};
  BAS_PUSH(a, &manifest.items, item);
  tls_os_data list;
  prj_manifest_encode(a, &manifest, &list);
  put_bytes(f.user, lock.name, list.bytes, list.size);
  tls_os_data_free(a, &list);
  BAS_ARRAY_FREE(a, &manifest.items);
  put(&f, "scenes/one.scene.toml" TLS_TEMP_SUFFIX, after);
  set_read_only(&f, path, true);

  fixture_open(&f);
  CHECK(said(&f, "save.unfinished"));
  CHECK(strstr(f.message, "read-only") != NULL);
  CHECK(strstr(f.hint, "writable") != NULL);
  CHECK(prj_save_pending(f.project));
  CHECK_STR(text_of(&f, path), before);
  CHECK_STR(text_of(&f, "scenes/one.scene.toml" TLS_TEMP_SUFFIX), after); // The new version isn't lost.
  fixture_close(&f);

  set_read_only(&f, path, false);
  f.said[0] = 0;
  fixture_open(&f);
  CHECK(!said(&f, "save.unfinished"));
  CHECK(!prj_save_pending(f.project));
  CHECK_STR(text_of(&f, path), after);
  CHECK(!there(&f, "scenes/one.scene.toml" TLS_TEMP_SUFFIX));
  fixture_end(&f);
}
