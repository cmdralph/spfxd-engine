#include "cook/fixture.h"

#ifndef _WIN32
#include <sys/stat.h>
#endif

// What a new session makes of a file, and how often an importer ran for it.
static int cooks_for(fixture *f, const char *path, const char *expected) {
  cook_open(f);
  atomic_store(&cooks, 0);
  CHECK_STR(cooked(f, path), expected);
  fixture_close(f); // Finishes writing the cache.
  return atomic_load(&cooks);
}

TEST(cache_hits_and_misses) {
  for (int workers = 0; workers <= 4; workers += 4) {
    fixture f;
    fixture_new(&f, "cache");
    f.workers = workers;
    put(&f, "a.txt", "say one\n");
    CHECK_INT(cooks_for(&f, "a.txt", "one"), 1);
    CHECK_INT(cooks_for(&f, "a.txt", "one"), 0);
    put(&f, "a.txt", "say two\n");
    CHECK_INT(cooks_for(&f, "a.txt", "two"), 1);
    put(&f, "a.txt", "say one\n"); // Back to an earlier state.
    CHECK_INT(cooks_for(&f, "a.txt", "one"), 0);
    put(&f, "b.txt", "say one\n"); // A copy: only its ID is another.
    CHECK_INT(cooks_for(&f, "b.txt", "one"), 0);

    // Settings.
    put(&f, "a.txt", "filter\n");
    CHECK_INT(cooks_for(&f, "a.txt", "unset"), 1);
    put(&f, "a.txt.meta.toml", "spfx = \"asset 1\"\nfilter = \"nearest\"\n");
    CHECK_INT(cooks_for(&f, "a.txt", "\"nearest\""), 1);
    put(&f, "a.txt.meta.toml",
        "# Its ID and size are no settings.\nspfx = \"asset 1\"\nid = \"7e6szaeavsnt\"\n"
        "size = 9\nfilter = \"nearest\"\n");
    CHECK_INT(cooks_for(&f, "a.txt", "\"nearest\""), 0);

    // Another file that is read.
    put(&f, "a.txt", "read b.txt\nread c.txt\n");
    CHECK_INT(cooks_for(&f, "a.txt", "say one\nnone"), 1);
    CHECK_INT(cooks_for(&f, "a.txt", "say one\nnone"), 0);
    put(&f, "b.txt", "B");
    CHECK_INT(cooks_for(&f, "a.txt", "Bnone"), 1);
    put(&f, "c.txt", "C");
    CHECK_INT(cooks_for(&f, "a.txt", "BC"), 1);

    // A path that leads somewhere, or not yet.
    put(&f, "a.txt", "find later.txt\n");
    CHECK_INT(cooks_for(&f, "a.txt", "none"), 1);
    CHECK_INT(cooks_for(&f, "a.txt", "none"), 0);
    put(&f, "later.txt", "x");
    put(&f, "later.txt.meta.toml", "spfx = \"asset 1\"\nid = \"3e6szaeavsnt\"\n");
    CHECK_INT(cooks_for(&f, "a.txt", "3e6szaeavsnt"), 1);

    // Where it lies and what its ID is, only if asked.
    put(&f, "a.txt", "path\nid\n");
    CHECK_INT(cooks_for(&f, "a.txt", "a.txt7e6szaeavsnt"), 1);
    move(&f, "a.txt", "sub/a.txt");
    move(&f, "a.txt.meta.toml", "sub/a.txt.meta.toml");
    CHECK_INT(cooks_for(&f, "sub/a.txt", "sub/a.txt7e6szaeavsnt"), 1);
    put(&f, "sub/a.txt", "say one\n");
    put(&f, "sub/a.txt.meta.toml", "spfx = \"asset 1\"\nid = \"7e6szaeavsnt\"\n");
    CHECK_INT(cooks_for(&f, "sub/a.txt", "one"), 0);
    fixture_end(&f);
  }
}

typedef struct collected {
  int running;
  bool ok, cached;
  char text[64];
} collected;

static void collect(spfx_project *project, cok_result *result, void *user) {
  (void)project;
  collected *c = user;
  c->running--;
  c->ok = result->ok;
  c->cached = result->from_cache;
  if (result->outputs.count) {
    const cok_output *output = &result->outputs.items[result->outputs.count - 1];
    spfx_blob_header head;
    memcpy(&head, output->blob, sizeof(head));
    snprintf(c->text, sizeof(c->text), "%.*s", (int)head.payload_size,
             (const char *)output->blob + output->size - head.payload_size);
  }
  cok_result_free(result);
}

static collected cook_once(fixture *f, const char *path, uint32_t version, spfx_cook_target target) {
  spfx_importer importer = {.name = "text", .version = version, .extensions = "txt", .cook = cook_text};
  fixture_open(f);
  CHECK(spfx_project_add_importer(f->project, &importer));
  collected c = {.running = 1};
  const prj_file *file = prj_file_at(f->project, path);
  CHECK(file && cok_start(f->project, file, &target, collect, &c));
  cok_wait(f->project, &c.running);
  fixture_close(f);
  CHECK(c.ok);
  return c;
}

TEST(cache_knows_importer_and_target) {
  fixture f;
  fixture_new(&f, "cache-key");
  put(&f, "a.txt", "release\n");
  CHECK(!cook_once(&f, "a.txt", 1, (spfx_cook_target){0}).cached);
  CHECK(cook_once(&f, "a.txt", 1, (spfx_cook_target){0}).cached);
  CHECK(!cook_once(&f, "a.txt", 2, (spfx_cook_target){0}).cached);
  collected release = cook_once(&f, "a.txt", 1, (spfx_cook_target){.release = true});
  CHECK(!release.cached);
  CHECK_STR(release.text, "release");
  CHECK(!cook_once(&f, "a.txt", 1, (spfx_cook_target){.platform = 1000}).cached);
  collected development = cook_once(&f, "a.txt", 1, (spfx_cook_target){0});
  CHECK_STR(development.text, "development");
  fixture_end(&f);
}

// Calls fn for every finished file of the cache.
static int each_cached(const fixture *f, void (*fn)(const fixture *f, const char *path)) {
  tls_os os = tls_os_system();
  tls_os_list list;
  int count = 0;
  if (os.list(os.user, f->user, COK_CACHE_FOLDER, NULL, (spfx_allocator){0}, &list) != TLS_OS_OK) return 0;
  for (int i = 0; i < list.count; i++) {
    if (list.items[i].info.kind != TLS_KIND_FILE) continue;
    CHECK(strstr(list.items[i].path, "/tmp/") == NULL); // Nothing half done is left.
    fn(f, list.items[i].path);
    count++;
  }
  tls_os_list_free(&list);
  return count;
}

static size_t damage_at;
static void flip_a_byte(const fixture *f, const char *path) {
  tls_os os = tls_os_system();
  tls_os_data data;
  CHECK_INT(os.read_file(os.user, f->user, path, 1 << 20, (spfx_allocator){0}, &data), TLS_OS_OK);
  data.bytes[damage_at % data.size] ^= 4;
  put_bytes(f->user, path, data.bytes, data.size);
  tls_os_data_free((spfx_allocator){0}, &data);
}
static void cut_short(const fixture *f, const char *path) {
  tls_os os = tls_os_system();
  tls_os_data data;
  CHECK_INT(os.read_file(os.user, f->user, path, 1 << 20, (spfx_allocator){0}, &data), TLS_OS_OK);
  put_bytes(f->user, path, data.bytes, data.size / 2);
  tls_os_data_free((spfx_allocator){0}, &data);
}
static void leave(const fixture *f, const char *path) {
  (void)f;
  (void)path;
}

TEST(cache_cooks_damaged_entries_again) {
  fixture f;
  fixture_new(&f, "cache-damage");
  put(&f, "a.txt", "say good\nneed scenes/one.scene.toml\n");
  CHECK_INT(cooks_for(&f, "a.txt", "good" SCENE_ID), 1);
  CHECK(each_cached(&f, leave) == 2);
  for (damage_at = 0; damage_at < 160; damage_at += 7) {
    each_cached(&f, flip_a_byte);
    CHECK_INT(cooks_for(&f, "a.txt", "good" SCENE_ID), 1);
    CHECK_INT(cooks_for(&f, "a.txt", "good" SCENE_ID), 0);
  }
  each_cached(&f, cut_short);
  CHECK_INT(cooks_for(&f, "a.txt", "good" SCENE_ID), 1);
  fixture_end(&f);
}

#ifndef _WIN32
static void flip_and_lock(const fixture *f, const char *path) {
  char full[1400];
  snprintf(full, sizeof(full), "%s/%s", f->user, path);
  CHECK_INT(chmod(full, 0644), 0);
  flip_a_byte(f, path);
  CHECK_INT(chmod(full, 0444), 0);
}

// Otherwise it would stay damaged, and the file would be cooked again in every session.
TEST(cache_replaces_a_damaged_entry_that_is_read_only) {
  fixture f;
  fixture_new(&f, "cache-read-only");
  put(&f, "a.txt", "say good\n");
  CHECK_INT(cooks_for(&f, "a.txt", "good"), 1);
  damage_at = 90;
  CHECK(each_cached(&f, flip_and_lock) == 2);
  CHECK_INT(cooks_for(&f, "a.txt", "good"), 1);
  CHECK_INT(cooks_for(&f, "a.txt", "good"), 0);
  CHECK_STR(f.said, "");
  fixture_end(&f);
}
#endif

TEST(cache_repeats_warnings_but_keeps_no_failures) {
  fixture f;
  fixture_new(&f, "cache-notes");
  put(&f, "a.txt", "say x\nwarn\n");
  for (int i = 0; i < 2; i++) {
    f.said[0] = 0;
    CHECK_INT(cooks_for(&f, "a.txt", "x"), i == 0);
    CHECK(said(&f, "text.warned"));
  }
  put(&f, "a.txt", "fail\n");
  for (int i = 0; i < 2; i++) {
    f.said[0] = 0;
    CHECK_INT(cooks_for(&f, "a.txt", "[failed]"), 1);
    CHECK(said(&f, "cook.failed"));
  }
  fixture_end(&f);
}

TEST(cache_is_shared_by_programs_at_once) {
  fixture f;
  fixture_new(&f, "cache-shared");
  for (int i = 0; i < 20; i++) {
    char path[32], text[64];
    snprintf(path, sizeof(path), "t%d.txt", i);
    snprintf(text, sizeof(text), "say number %d\npart half\nsay rest\n", i % 5);
    put(&f, path, text);
  }
  fixture g = f;
  f.workers = g.workers = 4;
  cook_open(&f);
  cook_open(&g);
  const spfx_asset_source *a = spfx_project_source(f.project), *b = spfx_project_source(g.project);
  for (int round = 0; round < 2; round++) {
    for (int i = 0; i < 20; i++) {
      char path[32];
      const void *x, *y;
      size_t xs, ys;
      snprintf(path, sizeof(path), "t%d.txt", i);
      spfx_id id = a->find(a->user, path);
      if (round == 0) {
        a->get(a->user, id, &x, &xs);
        b->get(b->user, id, &y, &ys);
        continue;
      }
      CHECK_INT(cook_wait(&f, id, &x, &xs), SPFX_LOAD_READY);
      CHECK_INT(cook_wait(&g, id, &y, &ys), SPFX_LOAD_READY);
      CHECK(xs == ys && !memcmp(x, y, xs));
    }
  }
  fixture_close(&g);
  fixture_end(&f);
}

TEST(cache_trims_the_oldest) {
  fixture f;
  fixture_new(&f, "cache-trim");
  char block[1000] = {0};
  tls_os_data data = {(uint8_t *)block, sizeof(block)};
  tls_sha256 keys[10];
  for (int i = 0; i < 10; i++) {
    keys[i] = tls_sha256_of(&i, sizeof(i));
    cok_cache_store(&f.os, f.user, &keys[i], ".out", &data);
    SDL_Delay(5); // So their ages differ.
  }
  cok_cache_trim(&f.os, f.user, 1 << 20);
  CHECK_INT(each_cached(&f, leave), 10);
  cok_cache_trim(&f.os, f.user, 8000);
  CHECK_INT(each_cached(&f, leave), 5); // 6000 bytes, at 1072 each.
  tls_os_data back;
  CHECK(!cok_cache_load(&f.os, f.user, &keys[0], ".out", &back));
  CHECK(cok_cache_load(&f.os, f.user, &keys[9], ".out", &back));
  CHECK(back.size == sizeof(block) && !memcmp(back.bytes, block, sizeof(block)));
  tls_os_data_free((spfx_allocator){0}, &back);
  fixture_end(&f);
}

// The fuzz corpus is only worth something while its files are accepted.
TEST(cache_corpus_is_read) {
  const char *corpus = "fuzz/corpus/cook_cache";
  tls_os os = tls_os_system();
  tls_os_data data;
  CHECK_INT(os.read_file(os.user, corpus, "questions.bin", 1 << 16, (spfx_allocator){0}, &data), TLS_OS_OK);
  cok_questions questions;
  CHECK(cok_questions_decode(data.bytes + 1, data.size - 1, &questions));
  CHECK_INT(questions.count, 4);
  cok_questions_free(&questions);
  tls_os_data_free((spfx_allocator){0}, &data);
  CHECK_INT(os.read_file(os.user, corpus, "result_note1.bin", 1 << 16, (spfx_allocator){0}, &data),
            TLS_OS_OK);
  cok_result *result = BAS_NEW(bas_allocator_or_default((spfx_allocator){0}), cok_result);
  CHECK(cok_result_decode(data.bytes + 1, data.size - 1, (spfx_id){42}, result));
  CHECK_INT(result->outputs.count, 2);
  CHECK_INT(result->notes.count, 1);
  cok_result_free(result);
  tls_os_data_free((spfx_allocator){0}, &data);
}
