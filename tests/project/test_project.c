#include "project/fixture.h"

static const char scene_with_image[] = "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\n"
                                       "[entity.25b9ee0zbgj0] # Hero\nname = \"Hero\"\n"
                                       "sprite.texture = \"@7e6szaeavsnt art/hero.png\"\n";

TEST(project_create_and_open) {
  fixture f;
  fixture_empty(&f, "create");
  char root[1100];
  snprintf(root, sizeof(root), "%s/new game", f.root);
  CHECK(!spfx_project_create(root, "two\nlines", fixture_sink(&f)));
  CHECK(said(&f, "project.name"));
  CHECK(!there(&f, "new game/project.toml"));
  CHECK(spfx_project_create(root, "Coin \"Cave\"", fixture_sink(&f)));
  CHECK(there(&f, "new game/scenes"));
  CHECK(strstr(text_of(&f, "new game/.gitignore"), ".spfx/") != NULL);
  CHECK(strstr(text_of(&f, "new game/.gitattributes"), "eol=lf") != NULL);
  f.said[0] = 0;
  CHECK(!spfx_project_create(root, "Again", fixture_sink(&f)));
  CHECK(said(&f, "project.create"));

  snprintf(f.root, sizeof(f.root), "%s", root);
  spfx_project *project = fixture_open(&f);
  CHECK(spfx_project_writable(project));
  CHECK_INT(spfx_project_assets(project, NULL, 0), 1);
  spfx_id settings = spfx_project_find(project, "project.toml");
  char name[64] = "";
  CHECK(spfx_doc_get_string(spfx_project_store(project), (spfx_at){.doc = settings}, "name", name,
                            sizeof(name)));
  CHECK_STR(name, "Coin \"Cave\"");
  CHECK_INT(spfx_project_check(project), 0);
  fixture_end(&f);
}

TEST(project_create_keeps_files_and_fails_cleanly) {
  fixture f;
  fixture_empty(&f, "create-over");
  put(&f, ".gitignore", "mine\n");
  CHECK(spfx_project_create(f.root, "Name", fixture_sink(&f)));
  CHECK_STR(text_of(&f, ".gitignore"), "mine\n");
  fixture_end(&f);

  fixture_empty(&f, "create-damaged");
  put(&f, "scenes", "a file where a folder belongs");
  CHECK(!spfx_project_create(f.root, "Name", fixture_sink(&f)));
  CHECK(said(&f, "project.create"));
  CHECK(!there(&f, "project.toml"));
  fixture_end(&f);
}

// Events are forgotten once there are too many, and none of those from opening may be left behind.
TEST(project_opens_with_more_files_than_events_are_kept) {
  fixture f;
  fixture_empty(&f, "open-many");
  CHECK(spfx_project_create(f.root, "Many", fixture_sink(&f)));
  int files = PRJ_MAX_EVENTS + 10;
  for (int i = 0; i < files; i++) {
    char path[64];
    snprintf(path, sizeof(path), "%d/%d.ttf", i / 256, i);
    put(&f, path, "a");
  }
  spfx_project *project = fixture_open(&f);
  CHECK_INT(spfx_project_assets(project, NULL, 0), files + 1);
  spfx_project_event event;
  CHECK(!spfx_project_next_event(project, &event));
  put(&f, "late.ttf", "b");
  prj_sync(project, (const char *const[]){"late.ttf"}, 1);
  CHECK(spfx_project_next_event(project, &event));
  CHECK_INT(event.type, SPFX_PROJECT_RELOADED);
  CHECK(!spfx_project_next_event(project, &event));
  fixture_end(&f);
}

TEST(project_open_refuses_other_folders) {
  fixture f;
  fixture_empty(&f, "open-refuses");
  spfx_project_desc desc = {.root = f.root, .user_dir = f.user, .diag = fixture_sink(&f)};
  CHECK(prj_open(&desc) == NULL);
  CHECK(said(&f, "project.not-found"));
  put(&f, "project.toml", "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\n");
  CHECK(prj_open(&desc) == NULL);
  CHECK(said(&f, "project.not-a-project"));
  put(&f, "project.toml", "\x00\xff[[[");
  f.said[0] = 0;
  CHECK(prj_open(&desc) == NULL);
  CHECK(said(&f, "project.not-a-project"));
  fixture_end(&f);
}

TEST(project_assets_and_find) {
  fixture f;
  fixture_new(&f, "assets");
  put(&f, "art/hero.png", "not really");
  put(&f, "art/hero.png.meta.toml", "spfx = \"asset 1\"\nid = \"7e6szaeavsnt\"\n");
  put(&f, "scripts/a.luau", "-- spfx:id 5th82f7ag3bc\nprint(1)\n");
  put(&f, "notes.txt", "hello");
  put(&f, ".hidden/x.png", "no");
  put(&f, "export/old.png", "no");
  put(&f, "art/coin.png.spfx-tmp", "no");
  spfx_project *project = fixture_open(&f);
  static const struct {
    const char *path, *type, *id;
  } expected[] = {{"art/hero.png", "image", "7e6szaeavsnt"},
                  {"notes.txt", "file", NULL},
                  {"project.toml", "project", PROJECT_ID},
                  {"scenes/one.scene.toml", "scene", SCENE_ID},
                  {"scripts/a.luau", "script", "5th82f7ag3bc"}};
  spfx_id ids[8];
  CHECK_INT(spfx_project_assets(project, ids, 8), BAS_COUNT(expected));
  for (int i = 0; i < BAS_COUNT(expected); i++) {
    spfx_asset_info info;
    CHECK(spfx_project_asset(project, ids[i], &info));
    CHECK_STR(info.path, expected[i].path);
    CHECK_STR(info.type, expected[i].type);
    CHECK(!info.missing);
    if (expected[i].id) CHECK(info.id.value == id_of(expected[i].id).value);
  }
  CHECK_INT(spfx_project_assets(project, ids, 2), BAS_COUNT(expected));
  spfx_asset_info none;
  CHECK(!spfx_project_asset(project, (spfx_id){12345}, &none));

  spfx_store *store = spfx_project_store(project);
  CHECK_INT(spfx_store_state(store, id_of(SCENE_ID)), SPFX_DOC_NONE);
  CHECK(spfx_project_find(project, "scenes/one.scene.toml").value == id_of(SCENE_ID).value);
  CHECK_INT(spfx_store_state(store, id_of(SCENE_ID)), SPFX_DOC_OK);
  CHECK(spfx_project_find(project, "art/hero.png").value == id_of("7e6szaeavsnt").value);
  static const char *const absent[] = {"nothing.png",
                                       "../game/project.toml",
                                       "/etc/passwd",
                                       ".hidden/x.png",
                                       "export/old.png",
                                       "art/hero.png.meta.toml",
                                       ""};
  for (int i = 0; i < BAS_COUNT(absent); i++) CHECK(!spfx_project_find(project, absent[i]).value);
  fixture_end(&f);
}

#ifndef _WIN32
TEST(project_never_follows_links) {
  fixture f;
  fixture_new(&f, "links");
  put_bytes(f.base, "secret/plan.txt", "x", 1);
  put_bytes(f.base, "secret/two.scene.toml", "spfx = \"scene 1\"\n", 17);
  char link[1100];
  snprintf(link, sizeof(link), "%s/outside", f.root);
  CHECK_INT(symlink("../secret", link), 0);
  snprintf(link, sizeof(link), "%s/scenes/two.scene.toml", f.root);
  CHECK_INT(symlink("../../secret/two.scene.toml", link), 0);
  spfx_project *project = fixture_open(&f);
  CHECK_INT(spfx_project_assets(project, NULL, 0), 2);
  CHECK(!spfx_project_find(project, "outside/plan.txt").value);
  CHECK(!spfx_project_find(project, "scenes/two.scene.toml").value);
  f.said[0] = 0;
  CHECK_INT(spfx_project_check(project), 0);
  CHECK(said(&f, "project.link"));
  drop(&f, "outside");
  fixture_end(&f);
}
#endif

static size_t snapshot(const char *root, char *out, size_t size) {
  tls_os os = tls_os_system();
  tls_os_list list;
  size_t used = 0;
  CHECK_INT(os.list(os.user, root, "", NULL, (spfx_allocator){0}, &list), TLS_OS_OK);
  for (int i = 0; i < list.count && used < size; i++)
    used += (size_t)snprintf(out + used, size - used, "%s %lld %lld %lld\n", list.items[i].path,
                             (long long)list.items[i].info.size, (long long)list.items[i].info.modified_ns,
                             (long long)list.items[i].info.file);
  tls_os_list_free(&list);
  CHECK(used < size);
  return used;
}

TEST(project_example_opens_without_a_trace) {
  static char before[32768], after[32768];
  fixture f;
  fixture_empty(&f, "example");
  snprintf(f.root, sizeof(f.root), "tests/data/projects/coin-cave");
  f.read_only = true;
  snapshot(f.root, before, sizeof(before));
  spfx_project *project = fixture_open(&f);
  CHECK(!spfx_project_writable(project));
  CHECK_INT(spfx_project_check(project), 0);
  CHECK(!said(&f, "project.lost-sidecar"));
  spfx_id level = spfx_project_find(project, "scenes/level1.scene.toml");
  CHECK(level.value == id_of(SCENE_ID).value);
  spfx_store *store = spfx_project_store(project);
  CHECK(spfx_doc_set(store, (spfx_at){.doc = level}, "environment.ambient", "\"#ffffff\""));
  spfx_project_update(project);
  CHECK(!spfx_project_save(project));
  CHECK(said(&f, "save.read-only"));
  CHECK(spfx_store_dirty(store, level));
  fixture_close(&f);
  snapshot(f.root, after, sizeof(after));
  CHECK_STR(after, before);
  fixture_end(&f);
}

TEST(project_check_finds_what_is_wrong) {
  fixture f;
  fixture_new(&f, "check");
  put(&f, "scenes/one.scene.toml", scene_with_image);
  fixture_open(&f);
  f.said[0] = 0;
  CHECK_INT(spfx_project_check(f.project), 1);
  CHECK(said(&f, "project.missing-asset"));
  put(&f, "art/hero.png", "x");
  put(&f, "art/hero.png.meta.toml", "spfx = \"asset 1\"\nid = \"7e6szaeavsnt\"\n");
  look_again(&f);
  CHECK_INT(spfx_project_check(f.project), 0);

  // Objects, in this and in another document.
  put(&f, "scenes/two.scene.toml",
      "spfx = \"scene 1\"\nid = \"3f5kznwj47ta\"\n[entity.096q14dr9gpq]\n"
      "a = \"#096q14dr9gpq Self\"\nb = \"@" SCENE_ID "#25b9ee0zbgj0 Hero\"\n"
      "c = [\"#196q14dr9gpq Gone\"]\nd = \"@" SCENE_ID "#35b9ee0zbgj0\"\n");
  look_again(&f);
  f.said[0] = 0;
  CHECK_INT(spfx_project_check(f.project), 2);
  CHECK(said(&f, "project.missing-object"));

  // Damaged and orphaned files. Unsaved text counts, not the text on disk.
  put(&f, "scenes/two.scene.toml",
      "spfx = \"scene 1\"\nid = \"3f5kznwj47ta\"\n[entity.096q14dr9gpq]\na = = 1\n");
  drop(&f, "art/hero.png");
  look_again(&f);
  // Who uses the picture says that it is gone. What was left beside it says nothing new.
  f.said[0] = 0;
  CHECK(spfx_project_check(f.project) >= 1);
  CHECK(said(&f, "project.missing-asset"));
  CHECK(!said(&f, "project.lost-sidecar"));
  spfx_id scene = spfx_project_find(f.project, "scenes/one.scene.toml");
  CHECK(spfx_doc_set(spfx_project_store(f.project), (spfx_at){scene, id_of("25b9ee0zbgj0")}, "sprite.texture",
                     NULL));
  f.said[0] = 0;
  CHECK(spfx_project_check(f.project) >= 1);
  CHECK(said(&f, "project.lost-sidecar"));
  CHECK(!said(&f, "project.missing-asset"));
  fixture_end(&f);
}

typedef struct told {
  int changed, updated, closing;
} told;
static void on_changed(spfx_project *project, void *data) {
  (void)project;
  ((told *)data)->changed++;
}
static void on_updated(spfx_project *project, void *data) {
  (void)project;
  ((told *)data)->updated++;
}
static void on_closing(spfx_project *project, void *data) {
  CHECK(spfx_project_store(project) != NULL);
  ((told *)data)->closing++;
}

TEST(project_attachments_hear_of_changes) {
  fixture f;
  fixture_new(&f, "attach");
  fixture_open(&f);
  static const char key;
  told t = {0};
  prj_attach(f.project, &(prj_attachment){&key, &t, on_updated, on_changed, on_closing});
  CHECK(prj_attached(f.project, &key) == &t);
  CHECK(prj_attached(f.project, &t) == NULL);
  spfx_project_update(f.project);
  CHECK_INT(t.updated, 1);
  CHECK_INT(t.changed, 1); // The files found by opening.
  spfx_project_update(f.project);
  CHECK_INT(t.changed, 1);
  spfx_id scene = spfx_project_find(f.project, "scenes/one.scene.toml");
  spfx_store *store = spfx_project_store(f.project);
  CHECK(spfx_doc_begin(store, "Speed"));
  CHECK(spfx_doc_set_int(store, (spfx_at){.doc = scene}, "speed", 2));
  CHECK(spfx_doc_commit(store));
  spfx_project_update(f.project);
  CHECK_INT(t.changed, 2);
  put(&f, "scripts/a.luau", "print(1)\n");
  look_again(&f);
  CHECK_INT(t.changed, 3);
  put(&f, "scripts/a.luau", "print(22)\n");
  prj_sync(f.project, (const char *const[]){"scripts/a.luau"}, 1);
  spfx_project_check(f.project); // Before anything is looked at, not only in update.
  CHECK_INT(t.changed, 4);
  fixture_end(&f);
  CHECK_INT(t.closing, 1);
}

// Names that this system may not be able to hold, as another one would list them.
static tls_os_status list_with_twins(void *user, const char *root, const char *path,
                                     const tls_os_list_desc *desc, spfx_allocator a, tls_os_list *out) {
  tls_os os = tls_os_system();
  (void)user;
  tls_os_status status = os.list(os.user, root, path, desc, a, out);
  if (status != TLS_OS_OK) return status;
  tls_os_info info = {.kind = TLS_KIND_FILE, .size = 1, .modified_ns = 1, .file = 1};
  tls_os_list_add(out, "art/HERO.png", &info, true);
  tls_os_list_add(out, "art/what?.png", &info, false);
  tls_os_list_sort(out);
  return status;
}

TEST(project_names_that_fail_elsewhere) {
  fixture f;
  fixture_new(&f, "twins");
  put(&f, "art/hero.png", "x");
  f.os.list = list_with_twins;
  fixture_open(&f);
  f.said[0] = 0;
  CHECK_INT(spfx_project_check(f.project), 1);
  CHECK(said(&f, "project.same-name"));
  CHECK(said(&f, "project.bad-name"));
  // One of the two is an asset, always the same one.
  CHECK_INT(spfx_project_assets(f.project, NULL, 0), 3);
  CHECK(spfx_project_find(f.project, "art/HERO.png").value != 0);
  CHECK(!spfx_project_find(f.project, "art/hero.png").value);
  f.os = tls_os_system();
  fixture_end(&f);
}
