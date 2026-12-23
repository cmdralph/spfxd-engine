#include "os/os.h"
#include "test.h"

#include <SDL3/SDL.h>
#include <stdlib.h>

// From test_os.c.
void os_test_folder(char *out, size_t size, const char *name);
void os_test_remove(const char *root);

enum { LIMIT_MS = 10000, QUIET_MS = 300 };

static void put(const char *root, const char *path, const char *text) {
  tls_os os = tls_os_system();
  CHECK_INT(os.write_file(os.user, root, path, text, strlen(text)), TLS_OS_OK);
}

// Reads away what is already on its way, so the next wait sees only what follows.
static void settle(tls_watch *watch) {
  tls_changes changes;
  Uint64 start = SDL_GetTicks(), last = start;
  while (SDL_GetTicks() - last < QUIET_MS && SDL_GetTicks() - start < LIMIT_MS) {
    if (tls_watch_poll(watch, &changes)) last = SDL_GetTicks();
    SDL_Delay(10);
  }
}

// Polls until every expected path has been reported. A rescan is a failure here: these changes are far too
// few to lose any.
static void expect(tls_watch *watch, const char *const *expected, int count, int line) {
  bool seen[16] = {false};
  int missing = count;
  Uint64 start = SDL_GetTicks();
  while (missing && SDL_GetTicks() - start < LIMIT_MS) {
    tls_changes changes;
    if (tls_watch_poll(watch, &changes)) {
      if (changes.rescan) {
        test_fail(__FILE__, line, "the watcher asked for a rescan");
        return;
      }
      for (int i = 0; i < changes.count; i++)
        for (int e = 0; e < count; e++)
          if (!seen[e] && !strcmp(changes.paths[i], expected[e])) {
            seen[e] = true;
            missing--;
          }
    }
    SDL_Delay(5);
  }
  for (int e = 0; e < count; e++)
    if (!seen[e]) test_fail(__FILE__, line, "no change was reported for %s", expected[e]);
}

#define EXPECT(watch, ...)                                                                                   \
  do {                                                                                                       \
    static const char *const expected_[] = {__VA_ARGS__};                                                    \
    expect((watch), expected_, BAS_COUNT(expected_), __LINE__);                                              \
  } while (0)

static tls_watch *watch_new(char *root, size_t size, const char *name) {
  os_test_folder(root, size, name);
  tls_watch *watch = NULL;
  CHECK_INT(tls_watch_create((spfx_allocator){0}, root, &watch), TLS_OS_OK);
  return watch;
}

TEST(watch_sees_files_made_changed_renamed_and_removed) {
  tls_os os = tls_os_system();
  char root[1024], full[1100];
  tls_watch *watch = watch_new(root, sizeof(root), "watch");
  if (!watch) return;
  settle(watch);
  tls_changes changes;
  Uint64 start = SDL_GetTicks();
  CHECK(!tls_watch_poll(watch, &changes));
  CHECK(SDL_GetTicks() - start < 1000); // it does not wait for something to happen

  put(root, "a.txt", "one");
  EXPECT(watch, "a.txt");

  settle(watch);
  snprintf(full, sizeof(full), "%s/a.txt", root);
  FILE *file = fopen(full, "ab");
  CHECK(file);
  if (file) {
    fputs(" two", file);
    fclose(file);
  }
  EXPECT(watch, "a.txt");

  settle(watch);
  CHECK_INT(os.rename_file(os.user, root, "a.txt", "b.txt"), TLS_OS_OK);
  EXPECT(watch, "a.txt", "b.txt");

  settle(watch);
  CHECK_INT(os.remove_path(os.user, root, "b.txt"), TLS_OS_OK);
  EXPECT(watch, "b.txt");

  // How many editors save: remove, then rename another file into place.
  put(root, "c.txt", "old");
  put(root, "c.new", "new");
  settle(watch);
  CHECK_INT(os.remove_path(os.user, root, "c.txt"), TLS_OS_OK);
  CHECK_INT(os.rename_file(os.user, root, "c.new", "c.txt"), TLS_OS_OK);
  EXPECT(watch, "c.txt", "c.new");

  settle(watch);
  CHECK_INT(tls_os_replace(&os, root, "c.txt", "newer", 5), TLS_OS_OK);
  EXPECT(watch, "c.txt");

  tls_watch_destroy(watch);
  os_test_remove(root);
}

TEST(watch_follows_folders_as_they_come_and_go) {
  tls_os os = tls_os_system();
  char base[1024], root[1100];
  os_test_folder(base, sizeof(base), "folders");
  snprintf(root, sizeof(root), "%s/project", base);
  CHECK_INT(os.make_folders(os.user, root, "there/before"), TLS_OS_OK);
  CHECK_INT(os.make_folders(os.user, base, "elsewhere/in"), TLS_OS_OK);
  put(base, "elsewhere/in/brought", "x");
  tls_watch *watch = NULL;
  CHECK_INT(tls_watch_create((spfx_allocator){0}, root, &watch), TLS_OS_OK);
  if (!watch) return;
  settle(watch);

  put(root, "there/before/f", "x");
  EXPECT(watch, "there/before/f");

  // A file made the moment its folders are.
  settle(watch);
  CHECK_INT(os.make_folders(os.user, root, "x/y/z"), TLS_OS_OK);
  put(root, "x/y/z/deep", "x");
  EXPECT(watch, "x/y/z/deep");
  settle(watch);
  put(root, "x/y/z/more", "x");
  EXPECT(watch, "x/y/z/more");

  settle(watch);
  CHECK_INT(os.rename_file(os.user, root, "x", "w"), TLS_OS_OK);
  EXPECT(watch, "x", "w");
  settle(watch);
  put(root, "w/y/z/after", "x");
  EXPECT(watch, "w/y/z/after");

  // A folder moved in from outside is reported, and what happens in it afterwards too.
  settle(watch);
  CHECK_INT(os.rename_file(os.user, base, "elsewhere", "project/arrived"), TLS_OS_OK);
  EXPECT(watch, "arrived");
  settle(watch);
  put(root, "arrived/in/later", "x");
  EXPECT(watch, "arrived/in/later");

  // And nothing is said about a folder that has been moved out.
  CHECK_INT(os.rename_file(os.user, base, "project/arrived", "gone"), TLS_OS_OK);
  EXPECT(watch, "arrived");
  settle(watch);
  put(base, "gone/in/unseen", "x");
  put(root, "seen", "x");
  Uint64 start = SDL_GetTicks();
  bool seen = false;
  while (SDL_GetTicks() - start < QUIET_MS * 3 || (!seen && SDL_GetTicks() - start < LIMIT_MS)) {
    tls_changes changes;
    if (tls_watch_poll(watch, &changes))
      for (int i = 0; i < changes.count; i++) {
        CHECK(!strstr(changes.paths[i], "unseen"));
        seen |= !strcmp(changes.paths[i], "seen");
      }
    SDL_Delay(10);
  }
  CHECK(seen);

  settle(watch);
  CHECK_INT(os.remove_path(os.user, root, "w/y/z/deep"), TLS_OS_OK);
  CHECK_INT(os.remove_path(os.user, root, "w/y/z/more"), TLS_OS_OK);
  CHECK_INT(os.remove_path(os.user, root, "w/y/z/after"), TLS_OS_OK);
  CHECK_INT(os.remove_path(os.user, root, "w/y/z"), TLS_OS_OK);
  EXPECT(watch, "w/y/z/deep", "w/y/z");

  tls_watch_destroy(watch);
  os_test_remove(base);
}

// Creates `count` files named f0 onwards.
static void make_many(const char *root, int count) {
  char path[1200];
  int failed = 0;
  for (int i = 0; i < count; i++) {
    snprintf(path, sizeof(path), "%s/f%d", root, i);
    FILE *file = fopen(path, "wb");
    failed += !file || fclose(file);
  }
  CHECK_INT(failed, 0);
}

TEST(watch_reports_every_one_of_many_files) {
  enum { MANY = 600 };
  char root[1024];
  tls_watch *watch = watch_new(root, sizeof(root), "many");
  if (!watch) return;
  settle(watch);
  make_many(root, MANY);
  static bool seen[MANY];
  memset(seen, 0, sizeof(seen));
  int missing = MANY;
  bool rescan = false;
  Uint64 start = SDL_GetTicks();
  while (missing && !rescan && SDL_GetTicks() - start < LIMIT_MS) {
    tls_changes changes;
    if (tls_watch_poll(watch, &changes)) {
      rescan = changes.rescan;
      for (int i = 0; i < changes.count; i++) {
        int number = changes.paths[i][0] == 'f' ? atoi(changes.paths[i] + 1) : -1;
        if (number >= 0 && number < MANY && !seen[number]) {
          seen[number] = true;
          missing--;
        }
      }
    }
    SDL_Delay(5);
  }
  // A system may give up and say so; what it may not do is lose some quietly.
  CHECK(rescan || !missing);
  tls_watch_destroy(watch);
  os_test_remove(root);
}

TEST(watch_asks_for_a_rescan_when_too_much_happens) {
  char root[1024];
  tls_watch *watch = watch_new(root, sizeof(root), "flood");
  if (!watch) return;
  settle(watch);
  make_many(root, TLS_WATCH_MAX_PATHS + 200);
  SDL_Delay(QUIET_MS); // let it pile up unread
  bool rescan = false;
  Uint64 start = SDL_GetTicks();
  while (!rescan && SDL_GetTicks() - start < LIMIT_MS) {
    tls_changes changes;
    if (tls_watch_poll(watch, &changes)) rescan = changes.rescan;
    SDL_Delay(5);
  }
  CHECK(rescan);
  // And carries on afterwards.
  settle(watch);
  put(root, "after", "x");
  EXPECT(watch, "after");
  tls_watch_destroy(watch);
  os_test_remove(root);
}

TEST(watch_asks_for_a_rescan_when_its_folder_goes) {
  tls_os os = tls_os_system();
  char base[1024], root[1100];
  os_test_folder(base, sizeof(base), "goes");
  snprintf(root, sizeof(root), "%s/project", base);
  CHECK_INT(os.make_folders(os.user, root, ""), TLS_OS_OK);
  tls_watch *watch = NULL;
  CHECK_INT(tls_watch_create((spfx_allocator){0}, root, &watch), TLS_OS_OK);
  if (!watch) return;
  settle(watch);
  CHECK_INT(os.remove_path(os.user, base, "project"), TLS_OS_OK);
  bool rescan = false;
  Uint64 start = SDL_GetTicks();
  while (!rescan && SDL_GetTicks() - start < LIMIT_MS) {
    tls_changes changes;
    if (tls_watch_poll(watch, &changes)) rescan = changes.rescan;
    SDL_Delay(5);
  }
  CHECK(rescan);
  tls_watch_destroy(watch);
  os_test_remove(base);
}

TEST(watch_goes_on_when_its_folder_is_put_back) {
  tls_os os = tls_os_system();
  char base[1024], root[1100];
  os_test_folder(base, sizeof(base), "back");
  snprintf(root, sizeof(root), "%s/project", base);
  CHECK_INT(os.make_folders(os.user, root, "in"), TLS_OS_OK);
  tls_watch *watch = NULL;
  CHECK_INT(tls_watch_create((spfx_allocator){0}, root, &watch), TLS_OS_OK);
  if (!watch) return;
  settle(watch);
  CHECK_INT(os.rename_file(os.user, base, "project", "aside"), TLS_OS_OK);
  settle(watch);
  CHECK_INT(os.rename_file(os.user, base, "aside", "project"), TLS_OS_OK);
  // Watching may take a moment to start again, so keep changing things until one is reported by name.
  bool seen = false;
  Uint64 start = SDL_GetTicks(), written = 0;
  for (int n = 0; !seen && SDL_GetTicks() - start < LIMIT_MS;) {
    if (SDL_GetTicks() - written > 500) {
      char path[32];
      snprintf(path, sizeof(path), "in/after%d", n++);
      put(root, path, "x");
      written = SDL_GetTicks();
    }
    tls_changes changes;
    if (tls_watch_poll(watch, &changes))
      for (int i = 0; i < changes.count; i++) seen |= !strncmp(changes.paths[i], "in/after", 8);
    SDL_Delay(10);
  }
  CHECK(seen);
  tls_watch_destroy(watch);
  os_test_remove(base);
}

TEST(watch_needs_a_folder) {
  char root[1024], path[1100];
  os_test_folder(root, sizeof(root), "none");
  put(root, "file", "x");
  tls_watch *watch = (tls_watch *)root;
  snprintf(path, sizeof(path), "%s/missing", root);
  CHECK_INT(tls_watch_create((spfx_allocator){0}, path, &watch), TLS_OS_NOT_FOUND);
  CHECK(!watch);
  snprintf(path, sizeof(path), "%s/file", root);
  CHECK_INT(tls_watch_create((spfx_allocator){0}, path, &watch), TLS_OS_WRONG_KIND);
  CHECK(!watch);
  tls_watch_destroy(NULL);
  os_test_remove(root);
}
