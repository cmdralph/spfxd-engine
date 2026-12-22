#include "cook/fixture.h"

static spfx_id find(fixture *f, const char *path) {
  const spfx_asset_source *source = spfx_project_source(f->project);
  return source->find(source->user, path);
}

static spfx_load_state state_of(fixture *f, spfx_id id) {
  const spfx_asset_source *source = spfx_project_source(f->project);
  const void *blob;
  size_t size;
  return source->get(source->user, id, &blob, &size);
}

// Until everything that was going on is over and has been told.
static void settle(fixture *f) {
  spfx_id changed;
  const spfx_asset_source *source = spfx_project_source(f->project);
  for (int i = 0; i < 200; i++) {
    while (source->changed(source->user, &changed)) {
    }
    SDL_Delay(1);
  }
  heard(f, SPFX_PROJECT_NONE, (spfx_id){0});
}

TEST(source_ready_pending_failed) {
  for (int workers = 0; workers <= 4; workers += 4) {
    fixture f;
    fixture_new(&f, "source");
    f.workers = workers;
    put(&f, "a.txt", "say one\n");
    put(&f, "loud.TXT2", "say capital\n");
    put(&f, "fails.txt", "fail\n");
    put(&f, "silent.txt", "silent\n");
    put(&f, "bad.txt", "bad\n");
    put(&f, "music.ogg", "x");
    cook_open(&f);
    spfx_id a = find(&f, "a.txt");
    CHECK(a.value != 0);
    CHECK_INT(state_of(&f, a), SPFX_LOAD_PENDING);
    CHECK(named(&f, a));
    CHECK_STR(cooked(&f, "a.txt"), "one");
    CHECK(heard(&f, SPFX_PROJECT_COOKED, a));
    CHECK_STR(cooked(&f, "loud.TXT2"), "capital");
    CHECK_STR(cooked(&f, "scenes/one.scene.toml"), "");
    f.said[0] = 0; // Whoever asks says nothing more about a failure, so each has to come with a reason.
    CHECK_STR(cooked(&f, "fails.txt"), "[failed]");
    CHECK(f.said[0]);
    CHECK(heard(&f, SPFX_PROJECT_COOK_FAILED, find(&f, "fails.txt")));
    f.said[0] = 0;
    CHECK_STR(cooked(&f, "silent.txt"), "[failed]");
    CHECK(f.said[0]);
    f.said[0] = 0;
    CHECK_STR(cooked(&f, "bad.txt"), "[failed]");
    CHECK(f.said[0]);
    CHECK_STR(cooked(&f, "music.ogg"), "[failed]");
    CHECK(said(&f, "cook.no-importer"));
    CHECK_INT(state_of(&f, (spfx_id){123}), SPFX_LOAD_UNKNOWN);
    CHECK_INT(state_of(&f, (spfx_id){0}), SPFX_LOAD_UNKNOWN);

    // Names.
    CHECK(find(&f, "project.toml").value == id_of(PROJECT_ID).value);
    CHECK(find(&f, "@" SCENE_ID " any hint").value == id_of(SCENE_ID).value);
    CHECK(!find(&f, "@3f5kznwj47ta").value);
    CHECK(!find(&f, "@nonsense").value);
    CHECK(!find(&f, "../game/a.txt").value);
    CHECK(!find(&f, "").value);
    fixture_end(&f);
  }
}

TEST(source_parts) {
  fixture f;
  fixture_new(&f, "parts");
  put(&f, "a.txt", "say wheel\npart mesh/Wheel\nsay car\n");
  put(&f, "a.txt.meta.toml", "spfx = \"asset 1\"\nid = \"7e6szaeavsnt\"\n");
  put(&f, "scenes/one.scene.toml",
      "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\n"
      "uses = [\"@7e6szaeavsnt:mesh/Wheel a.txt\", \"@7e6szaeavsnt:gone\"]\n");
  cook_open(&f);
  spfx_id car = id_of("7e6szaeavsnt");
  spfx_id wheel = spfx_id_derive_name(car, "mesh/Wheel"), gone = spfx_id_derive_name(car, "gone");
  CHECK_INT(state_of(&f, wheel), SPFX_LOAD_PENDING); // Nobody has said yet whose part that is.
  CHECK_STR(cooked(&f, "scenes/one.scene.toml"), "");
  CHECK_STR(cooked_id(&f, wheel), "wheel");
  CHECK_STR(cooked_id(&f, gone), "[unknown]");
  CHECK_STR(cooked(&f, "a.txt"), "car");
  settle(&f);
  put(&f, "a.txt", "say wheel\npart mesh/Wheel\nsay truck\npart gone\nsay truck\n");
  look_again(&f);
  const spfx_asset_source *source = spfx_project_source(f.project);
  bool wheel_named = false, car_named = false, gone_named = false;
  Uint64 end = SDL_GetTicks() + 10000;
  while (!(car_named && gone_named) && SDL_GetTicks() < end) {
    spfx_id changed;
    while (source->changed(source->user, &changed)) {
      wheel_named |= changed.value == wheel.value;
      gone_named |= changed.value == gone.value;
      car_named |= changed.value == car.value;
    }
    SDL_Delay(1);
  }
  CHECK(car_named && gone_named && !wheel_named); // Only what is different.
  CHECK_STR(cooked_id(&f, gone), "truck");
  fixture_end(&f);
}

TEST(source_a_failed_cook_keeps_the_previous_blob) {
  fixture f;
  fixture_new(&f, "keeps");
  put(&f, "a.txt", "say good\n");
  cook_open(&f);
  CHECK_STR(cooked(&f, "a.txt"), "good");
  spfx_id a = find(&f, "a.txt");
  settle(&f);
  put(&f, "a.txt", "say worse\nfail\n");
  look_again(&f);
  CHECK(wait_for(&f, SPFX_PROJECT_COOK_FAILED, a));
  CHECK(said(&f, "cook.failed"));
  CHECK_STR(cooked(&f, "a.txt"), "good");
  put(&f, "a.txt", "say better\n");
  look_again(&f);
  CHECK(named(&f, a));
  CHECK_STR(cooked(&f, "a.txt"), "better");
  // Written anew with the same content: no news.
  settle(&f);
  put(&f, "a.txt", "say better\n");
  look_again(&f);
  settle(&f);
  CHECK(!said(&f, "cook.no-importer"));
  CHECK_INT(state_of(&f, a), SPFX_LOAD_READY);
  fixture_end(&f);
}

TEST(source_documents_follow_edits) {
  fixture f;
  fixture_new(&f, "documents");
  cook_open(&f);
  CHECK_STR(cooked(&f, "scenes/one.scene.toml"), "");
  settle(&f);
  spfx_id scene = id_of(SCENE_ID);
  spfx_store *store = spfx_project_store(f.project);
  CHECK(spfx_doc_set_string(store, (spfx_at){.doc = scene}, "say", "hello"));
  CHECK(named(&f, scene));
  CHECK_STR(cooked_id(&f, scene), "hello");
  CHECK(spfx_doc_set_string(store, (spfx_at){.doc = scene}, "say", "fail"));
  CHECK(named(&f, scene));
  CHECK_STR(cooked_id(&f, scene), "hello");
  CHECK(said(&f, "cook.failed"));
  CHECK(spfx_doc_undo(store, (spfx_id){0}));
  CHECK(spfx_doc_undo(store, (spfx_id){0}));
  CHECK(named(&f, scene));
  CHECK_STR(cooked_id(&f, scene), "");
  fixture_end(&f);
}

TEST(source_unsaved_text_counts) {
  fixture f;
  fixture_new(&f, "unsaved");
  put(&f, "a.luau", "say disk\n");
  put(&f, "b.txt", "read a.luau\n");
  put(&f, "b.txt.meta.toml", "spfx = \"asset 1\"\nid = \"7e6szaeavsnt\"\n");
  put(&f, "c.txt", "filter\n");
  f.workers = 2;
  cook_open(&f);
  CHECK_STR(cooked(&f, "a.luau"), "disk");
  CHECK_STR(cooked(&f, "b.txt"), "say disk\n");
  CHECK_STR(cooked(&f, "c.txt"), "unset");
  settle(&f);
  spfx_store *store = spfx_project_store(f.project);
  spfx_id script = spfx_project_find(f.project, "a.luau");
  CHECK(spfx_doc_set_string(store, (spfx_at){.doc = script}, "text", "say unsaved\n"));
  CHECK(named(&f, id_of("7e6szaeavsnt")));
  CHECK_STR(cooked(&f, "a.luau"), "unsaved");
  CHECK_STR(cooked(&f, "b.txt"), "say unsaved\n");
  // A setting in a sidecar that was never on disk.
  spfx_id c = spfx_project_find(f.project, "c.txt");
  CHECK(prj_load(f.project, c));
  CHECK(spfx_doc_set_string(store, (spfx_at){.doc = c}, "filter", "nearest"));
  CHECK(named(&f, c));
  CHECK_STR(cooked(&f, "c.txt"), "\"nearest\"");
  fixture_end(&f);
}

TEST(source_reads_nothing_outside) {
  fixture f;
  fixture_new(&f, "outside");
  put_bytes(f.base, "secret.txt", "secret", 6);
  put(&f, ".hidden/secret.txt", "secret");
  char text[2048];
  snprintf(text, sizeof(text),
           "read ../secret.txt\nread %s/secret.txt\nread a/../../secret.txt\nread .hidden/secret.txt\n"
           "read sub/../a.txt\nfind ../secret.txt\n",
           f.base);
  put(&f, "a.txt", text);
#ifndef _WIN32
  char link[1100];
  snprintf(link, sizeof(link), "%s/link.txt", f.root);
  CHECK_INT(symlink("../secret.txt", link), 0);
  put(&f, "b.txt", "read link.txt\n");
#endif
  cook_open(&f);
  CHECK_STR(cooked(&f, "a.txt"), "nonenonenonenonenonenone");
#ifndef _WIN32
  CHECK_STR(cooked(&f, "b.txt"), "none");
#endif
  fixture_end(&f);
}

TEST(source_dependencies_cook_again) {
  fixture f;
  fixture_new(&f, "depend");
  put(&f, "a.txt", "read data.bin\nfind later.txt\n");
  cook_open(&f);
  CHECK_STR(cooked(&f, "a.txt"), "nonenone");
  spfx_id a = find(&f, "a.txt");
  settle(&f);
  put(&f, "data.bin", "DATA");
  look_again(&f);
  CHECK(named(&f, a));
  CHECK_STR(cooked(&f, "a.txt"), "DATAnone");
  settle(&f);
  put(&f, "later.txt", "say x\n");
  put(&f, "later.txt.meta.toml", "spfx = \"asset 1\"\nid = \"3e6szaeavsnt\"\n");
  look_again(&f);
  CHECK(named(&f, a));
  CHECK_STR(cooked(&f, "a.txt"), "DATA3e6szaeavsnt");
  settle(&f);
  drop(&f, "data.bin");
  look_again(&f);
  CHECK(named(&f, a));
  CHECK_STR(cooked(&f, "a.txt"), "none3e6szaeavsnt");
  fixture_end(&f);
}

TEST(source_files_that_come_and_go) {
  fixture f;
  fixture_new(&f, "come");
  cook_open(&f);
  spfx_id late = id_of("7e6szaeavsnt");
  CHECK_INT(state_of(&f, late), SPFX_LOAD_UNKNOWN);
  put(&f, "late.txt.meta.toml", "spfx = \"asset 1\"\nid = \"7e6szaeavsnt\"\n");
  put(&f, "late.txt", "say here\n");
  look_again(&f);
  CHECK(named(&f, late));
  CHECK_STR(cooked_id(&f, late), "here");
  settle(&f);
  drop(&f, "late.txt");
  look_again(&f);
  CHECK(named(&f, late));
  CHECK_INT(state_of(&f, late), SPFX_LOAD_UNKNOWN);
  put(&f, "late.txt", "say back\n");
  look_again(&f);
  CHECK(named(&f, late));
  CHECK_STR(cooked_id(&f, late), "back");
  fixture_end(&f);
}

TEST(source_a_file_that_becomes_unusable_says_so) {
  fixture f;
  fixture_new(&f, "unusable");
  put(&f, "a.txt.meta.toml", "spfx = \"asset 1\"\nid = \"7e6szaeavsnt\"\n");
  put(&f, "a.txt", "say one\n");
  cook_open(&f);
  spfx_id a = id_of("7e6szaeavsnt");
  CHECK_STR(cooked_id(&f, a), "one");
  settle(&f);
  f.said[0] = 0;
  move(&f, "a.txt.meta.toml", "a.ogg.meta.toml");
  move(&f, "a.txt", "a.ogg");
  look_again(&f);
  CHECK(named(&f, a));
  CHECK_INT(state_of(&f, a), SPFX_LOAD_FAILED);
  CHECK_STR(f.said, " cook.no-importer ");
  CHECK_INT(state_of(&f, a), SPFX_LOAD_FAILED);
  CHECK_STR(f.said, " cook.no-importer "); // Once.
  move(&f, "a.ogg.meta.toml", "a.txt.meta.toml");
  move(&f, "a.ogg", "a.txt");
  look_again(&f);
  CHECK_STR(cooked_id(&f, a), "one");
  fixture_end(&f);
}

TEST(source_changes_while_it_cooks) {
  fixture f;
  fixture_new(&f, "busy");
  f.workers = 2;
  put(&f, "a.txt", "say one\nread b.txt\n");
  put(&f, "b.txt", "B");
  put(&f, "other.txt", "x");
  cook_open(&f);
  atomic_store(&cooks_wait, true);
  atomic_store(&cooks, 0);
  spfx_id a = find(&f, "a.txt");
  CHECK_INT(state_of(&f, a), SPFX_LOAD_PENDING);
  while (!atomic_load(&cooks)) SDL_Delay(1);
  CHECK_INT(state_of(&f, a), SPFX_LOAD_PENDING); // Asking doesn't wait for the worker, which is stuck.
  put(&f, "other.txt", "yy");                    // Not used by it.
  put(&f, "a.txt", "say two\nread b.txt\n");
  look_again(&f);
  atomic_store(&cooks_wait, false);
  Uint64 end = SDL_GetTicks() + 10000;
  while (strcmp(cooked(&f, "a.txt"), "twoB") != 0 && SDL_GetTicks() < end) spfx_project_update(f.project);
  CHECK_STR(cooked(&f, "a.txt"), "twoB");
  CHECK_INT(atomic_load(&cooks), 2);
  fixture_end(&f);
}

TEST(source_a_saved_script_arrives_quickly) {
  fixture f;
  fixture_new(&f, "quick");
  f.workers = 2;
  f.watch = true;
  put(&f, "a.luau", "say 0\n");
  cook_open(&f);
  CHECK_STR(cooked(&f, "a.luau"), "0");
  spfx_id script = find(&f, "a.luau");
  settle(&f);
  Uint64 best = UINT64_MAX;
  // The machine may be busy with something else, so the best of several counts.
  for (int i = 1; i <= 10 && best > 100; i++) {
    char text[32], expected[16];
    snprintf(text, sizeof(text), "say %d\n", i);
    snprintf(expected, sizeof(expected), "%d", i);
    put(&f, "a.luau", text);
    Uint64 begin = SDL_GetTicks();
    CHECK(named(&f, script));
    CHECK_STR(cooked_id(&f, script), expected);
    best = SDL_min(best, SDL_GetTicks() - begin);
  }
  if (best > 100) test_fail(__FILE__, __LINE__, "the best took %d ms", (int)best);
  fixture_end(&f);
}

TEST(source_closes_while_imports_run) {
  for (int round = 0; round < 5; round++) {
    fixture f;
    fixture_new(&f, "close");
    f.workers = 4;
    for (int i = 0; i < 40; i++) {
      char path[32];
      snprintf(path, sizeof(path), "t%d.txt", i);
      put(&f, path, "say x\nread scenes/one.scene.toml\nfind project.toml\n");
    }
    cook_open(&f);
    spfx_id ids[64];
    size_t count = spfx_project_assets(f.project, ids, 64);
    for (size_t i = 0; i < count; i++) state_of(&f, ids[i]);
    for (int i = 0; i < round; i++) spfx_project_update(f.project);
    fixture_end(&f);
  }
}

TEST(source_importers_must_not_overlap) {
  fixture f;
  fixture_new(&f, "importers");
  cook_open(&f);
  static const spfx_importer refused[] = {
      {.name = "text", .extensions = "abc", .cook = cook_text},
      {.name = "other", .extensions = "png,TXT", .cook = cook_text},
      {.name = "other", .document_type = "scene", .cook = cook_document},
      {.name = "other", .cook = cook_text},
      {.name = "other", .extensions = "abc"},
      {.name = "other", .extensions = "abc", .document_type = "abc", .cook = cook_text}};
  for (int i = 0; i < BAS_COUNT(refused); i++) CHECK(!spfx_project_add_importer(f.project, &refused[i]));
  static const spfx_importer fine = {.name = "other", .extensions = "tx,abc", .cook = cook_text};
  CHECK(spfx_project_add_importer(f.project, &fine));
  fixture_end(&f);
}

TEST(source_cook_all) {
  fixture f;
  fixture_new(&f, "all");
  f.workers = 2;
  put(&f, "a.txt", "say one\n");
  put(&f, "music.ogg", "x");
  cook_open(&f);
  size_t good, bad;
  CHECK(cok_cook_all(f.project, &(spfx_cook_target){0}, &good, &bad));
  CHECK_INT(good, 3); // The settings and the scene too.
  CHECK_INT(bad, 0);
  put(&f, "b.txt", "fail\n");
  look_again(&f);
  CHECK(!cok_cook_all(f.project, &(spfx_cook_target){0}, &good, &bad));
  CHECK_INT(good, 3);
  CHECK_INT(bad, 1);
  CHECK(said(&f, "cook.failed"));
  fixture_end(&f);
}

// ---- Parts nobody has named yet ----

static spfx_id part_of(const char *asset, const char *part) {
  return spfx_id_derive_name(id_of(asset), part);
}

TEST(source_a_part_waits_for_the_file_that_has_it) {
  fixture f;
  fixture_new(&f, "whose");
  put(&f, "a.txt", "say one\n");
  put(&f, "b.txt", "say wheel\npart mesh/Wheel\nsay car\n");
  put(&f, "b.txt.meta.toml", "spfx = \"asset 1\"\nid = \"7e6szaeavsnt\"\n");
  cook_open(&f);
  spfx_id wheel = part_of("7e6szaeavsnt", "mesh/Wheel"), none = part_of("7e6szaeavsnt", "mesh/None");
  CHECK_INT(state_of(&f, wheel), SPFX_LOAD_PENDING);
  CHECK_INT(state_of(&f, none), SPFX_LOAD_PENDING);
  CHECK(named(&f, wheel));
  CHECK_STR(cooked_id(&f, wheel), "wheel");
  CHECK_STR(cooked_id(&f, none), "[unknown]");
  CHECK_INT(state_of(&f, none), SPFX_LOAD_UNKNOWN); // And it stays so.
  CHECK_STR(f.said, "");
  // A file that comes later may have it.
  settle(&f);
  put(&f, "c.txt", "say none\npart mesh/None\nsay late\n");
  put(&f, "c.txt.meta.toml", "spfx = \"asset 1\"\nid = \"3f5kznwj47ta\"\n");
  spfx_id late = part_of("3f5kznwj47ta", "mesh/None");
  CHECK_INT(state_of(&f, late), SPFX_LOAD_UNKNOWN);
  look_again(&f);
  CHECK(named(&f, late));
  CHECK_STR(cooked_id(&f, late), "none");
  fixture_end(&f);
}

TEST(source_a_part_of_a_file_that_fails_is_no_missing_asset) {
  fixture f;
  fixture_new(&f, "whose_fails");
  put(&f, "b.txt", "say wheel\npart mesh/Wheel\nfail\n");
  put(&f, "b.txt.meta.toml", "spfx = \"asset 1\"\nid = \"7e6szaeavsnt\"\n");
  put(&f, "scenes/one.scene.toml",
      "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\nuses = [\"@7e6szaeavsnt:mesh/Wheel b.txt\"]\n");
  cook_open(&f);
  spfx_id wheel = part_of("7e6szaeavsnt", "mesh/Wheel"), none = part_of("7e6szaeavsnt", "mesh/None");
  CHECK_STR(cooked(&f, "scenes/one.scene.toml"), ""); // The scene says whose part it is.
  CHECK_STR(cooked_id(&f, wheel), "[failed]");
  char said_once[sizeof(f.said)];
  memcpy(said_once, f.said, sizeof(said_once));
  CHECK(said_once[0] != 0);
  // Of an ID alone nobody can say that it belongs to the file that fails, and nobody waits for ever.
  CHECK_STR(cooked_id(&f, none), "[unknown]");
  settle(&f);
  CHECK_INT(state_of(&f, wheel), SPFX_LOAD_FAILED);
  CHECK_STR(f.said, said_once);
  put(&f, "b.txt", "say wheel\npart mesh/Wheel\nsay none\npart mesh/None\nsay car\n");
  look_again(&f);
  CHECK(named(&f, none));
  CHECK_STR(cooked_id(&f, none), "none");
  CHECK_STR(cooked_id(&f, wheel), "wheel");
  fixture_end(&f);
}

// ---- The same every time ----

enum { CROWD = 24 };

static spfx_id crowd_id(int i) { // In no order.
  return (spfx_id){(uint64_t)(i * 7 % CROWD + 1) * 0x9e3779b97f4a7c15u >> 8};
}

// Edits many scenes in one step, and writes down in which order the source names them.
static int crowd_order(spfx_id out[CROWD]) {
  fixture f;
  fixture_new(&f, "crowd");
  char path[64], id[SPFX_ID_TEXT_SIZE], text[256];
  for (int i = 0; i < CROWD; i++) {
    spfx_id_format(crowd_id(i), id);
    snprintf(path, sizeof(path), "scenes/s%02d.scene.toml", i);
    snprintf(text, sizeof(text), "spfx = \"scene 1\"\nid = \"%s\"\nsay = \"before\"\n", id);
    put(&f, path, text);
  }
  cook_open(&f);
  for (int i = 0; i < CROWD; i++) CHECK_STR(cooked_id(&f, crowd_id(i)), "before");
  settle(&f);
  spfx_store *store = spfx_project_store(f.project);
  CHECK(spfx_doc_begin(store, "All"));
  for (int i = 0; i < CROWD; i++)
    CHECK(spfx_doc_set_string(store, (spfx_at){.doc = crowd_id(i)}, "say", "after"));
  CHECK(spfx_doc_commit(store));
  const spfx_asset_source *source = spfx_project_source(f.project);
  int count = 0;
  spfx_id changed;
  Uint64 end = SDL_GetTicks() + 10000;
  while (count < CROWD && SDL_GetTicks() < end)
    while (source->changed(source->user, &changed))
      if (count < CROWD) out[count++] = changed;
  fixture_end(&f);
  return count;
}

TEST(source_names_changes_in_the_same_order_every_time) {
  spfx_id first[CROWD] = {0}, again[CROWD] = {0};
  CHECK_INT(crowd_order(first), CROWD);
  for (int run = 0; run < 3; run++) {
    CHECK_INT(crowd_order(again), CROWD);
    CHECK(!memcmp(first, again, sizeof(first)));
  }
}
