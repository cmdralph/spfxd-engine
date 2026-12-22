#include "os/os.h"
#include "test.h"

#include <SDL3/SDL.h>
#include <stdatomic.h>
#include <stdlib.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <signal.h>
#include <sys/resource.h>
#include <unistd.h>
#endif

// Shared with test_watch.c.
void os_test_folder(char *out, size_t size, const char *name);
void os_test_remove(const char *root);

// A new empty folder below the test output folder.
void os_test_folder(char *out, size_t size, const char *name) {
  tls_os os = tls_os_system();
  const char *base = getenv("SPFX_TEST_OUTPUT");
  uint64_t number = 0;
  CHECK_INT(os.random_u64(os.user, &number), TLS_OS_OK);
  snprintf(out, size, "%s/os-%s-%016llx", base ? base : ".", name, (unsigned long long)number);
  CHECK_INT(os.make_folders(os.user, out, ""), TLS_OS_OK);
}

void os_test_remove(const char *root) {
  tls_os os = tls_os_system();
  tls_os_list list;
  if (os.list(os.user, root, "", NULL, (spfx_allocator){0}, &list) != TLS_OS_OK) return;
  // Sorted by path, so from the end each folder is empty when its turn comes.
  for (int i = list.count - 1; i >= 0; i--) os.remove_path(os.user, root, list.items[i].path);
  tls_os_list_free(&list);
#ifdef _WIN32
  RemoveDirectoryA(root);
#else
  rmdir(root);
#endif
}

static void put(const char *root, const char *path, const char *text) {
  tls_os os = tls_os_system();
  CHECK_INT(os.write_file(os.user, root, path, text, strlen(text)), TLS_OS_OK);
}

static void check_text(const char *root, const char *path, const char *expected) {
  tls_os os = tls_os_system();
  tls_os_data data;
  tls_os_status status = os.read_file(os.user, root, path, 1 << 20, (spfx_allocator){0}, &data);
  if (status != TLS_OS_OK) {
    test_fail(__FILE__, __LINE__, "reading %s: %s", path, tls_os_explain(status));
    return;
  }
  CHECK_STR((const char *)data.bytes, expected);
  CHECK_INT(data.size, strlen(expected));
  tls_os_data_free((spfx_allocator){0}, &data);
}

static bool exists(const char *root, const char *path) {
  tls_os os = tls_os_system();
  tls_os_info info;
  return os.info(os.user, root, path, &info) == TLS_OS_OK;
}

static bool make_link(const char *target, const char *link, bool folder) {
#ifdef _WIN32
  char from[1024], to[1024];
  snprintf(from, sizeof(from), "%s", target);
  snprintf(to, sizeof(to), "%s", link);
  for (char *c = from; *c; c++)
    if (*c == '/') *c = '\\';
  return CreateSymbolicLinkA(to, from,
                             (folder ? SYMBOLIC_LINK_FLAG_DIRECTORY : 0) |
                                 SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE) != 0;
#else
  (void)folder;
  return !symlink(target, link);
#endif
}

TEST(os_reads_and_describes_what_it_wrote) {
  tls_os os = tls_os_system();
  char root[1024];
  os_test_folder(root, sizeof(root), "read");
  put(root, "a.txt", "hello");
  put(root, "empty", "");
  check_text(root, "a.txt", "hello");
  check_text(root, "./a.txt", "hello");
  check_text(root, "empty", "");

  tls_os_info info, folder;
  CHECK_INT(os.info(os.user, root, "a.txt", &info), TLS_OS_OK);
  CHECK_INT(info.kind, TLS_KIND_FILE);
  CHECK_INT(info.size, 5);
  CHECK(info.file != 0);
  // Within a day of now: the time counts from 1970 on every system.
  SDL_Time now = 0;
  SDL_GetCurrentTime(&now);
  CHECK(llabs(info.modified_ns - now) < 86400LL * 1000000000);
  CHECK_INT(os.info(os.user, root, "", &folder), TLS_OS_OK);
  CHECK_INT(folder.kind, TLS_KIND_FOLDER);
  CHECK_INT(folder.size, 0);

  tls_os_data data = {(uint8_t *)root, 9};
  CHECK_INT(os.read_file(os.user, root, "a.txt", 4, (spfx_allocator){0}, &data), TLS_OS_TOO_BIG);
  CHECK(!data.bytes && !data.size);
  CHECK_INT(os.read_file(os.user, root, "none", 100, (spfx_allocator){0}, &data), TLS_OS_NOT_FOUND);
  CHECK_INT(os.read_file(os.user, root, "none/a", 100, (spfx_allocator){0}, &data), TLS_OS_NOT_FOUND);
  CHECK_INT(os.info(os.user, root, "none", &info), TLS_OS_NOT_FOUND);
  CHECK_INT(os.make_folders(os.user, root, "dir"), TLS_OS_OK);
  CHECK_INT(os.read_file(os.user, root, "dir", 100, (spfx_allocator){0}, &data), TLS_OS_WRONG_KIND);
  CHECK_INT(os.write_file(os.user, root, "dir", "x", 1), TLS_OS_WRONG_KIND);
  CHECK_INT(os.write_file(os.user, root, "none/a", "x", 1), TLS_OS_NOT_FOUND);
  CHECK(os.write_file(os.user, root, "a.txt/inside", "x", 1) != TLS_OS_OK);
  os_test_remove(root);
}

TEST(os_renames_replaces_and_removes) {
  tls_os os = tls_os_system();
  char root[1024];
  os_test_folder(root, sizeof(root), "rename");
  put(root, "a", "first");
  put(root, "b", "second");
  tls_os_info before, after;
  CHECK_INT(os.info(os.user, root, "a", &before), TLS_OS_OK);
  CHECK_INT(os.rename_file(os.user, root, "a", "b"), TLS_OS_OK);
  CHECK(!exists(root, "a"));
  check_text(root, "b", "first");
  CHECK_INT(os.info(os.user, root, "b", &after), TLS_OS_OK);
  CHECK(before.file == after.file && before.device == after.device);
  CHECK_INT(os.rename_file(os.user, root, "a", "b"), TLS_OS_NOT_FOUND);
  check_text(root, "b", "first");

  CHECK_INT(os.make_folders(os.user, root, "dir/sub"), TLS_OS_OK);
  CHECK_INT(os.make_folders(os.user, root, "dir/sub"), TLS_OS_OK);
  CHECK_INT(os.rename_file(os.user, root, "b", "dir/sub/b"), TLS_OS_OK);
  check_text(root, "dir/sub/b", "first");
  CHECK_INT(os.make_folders(os.user, root, "dir/sub/b"), TLS_OS_WRONG_KIND);
  CHECK_INT(os.make_folders(os.user, root, "dir/sub/b/c"), TLS_OS_WRONG_KIND);
  CHECK_INT(os.sync_folder(os.user, root, "dir/sub"), TLS_OS_OK);
  CHECK_INT(os.sync_folder(os.user, root, ""), TLS_OS_OK);
  CHECK_INT(os.sync_folder(os.user, root, "none"), TLS_OS_NOT_FOUND);

  CHECK_INT(os.remove_path(os.user, root, "dir/sub"), TLS_OS_NOT_EMPTY);
  CHECK_INT(os.remove_path(os.user, root, "dir/sub/b"), TLS_OS_OK);
  CHECK_INT(os.remove_path(os.user, root, "dir/sub/b"), TLS_OS_NOT_FOUND);
  CHECK_INT(os.remove_path(os.user, root, "dir/sub"), TLS_OS_OK);
  CHECK(!exists(root, "dir/sub"));

  // The root and its parents are created when missing.
  char deeper[1100];
  snprintf(deeper, sizeof(deeper), "%s/new/root", root);
  CHECK_INT(os.make_folders(os.user, deeper, "x/y"), TLS_OS_OK);
  CHECK(exists(root, "new/root/x/y"));
  os_test_remove(root);
}

typedef struct {
  const char *root;
  atomic_bool stop;
  atomic_int reads, torn, missing;
} reader;

enum { SMALL = 60000, LARGE = 150000 };

static int SDLCALL read_until_stopped(void *user) {
  reader *r = user;
  tls_os os = tls_os_system();
  while (!atomic_load(&r->stop)) {
    tls_os_data data;
    tls_os_status status = os.read_file(os.user, r->root, "f", 1 << 20, (spfx_allocator){0}, &data);
    if (status != TLS_OS_OK) {
      // Windows may refuse to open during the swap itself; the name never disappears.
      if (status == TLS_OS_NOT_FOUND) atomic_fetch_add(&r->missing, 1);
      continue;
    }
    bool whole = (data.size == SMALL && data.bytes[0] == 'a' && data.bytes[SMALL - 1] == 'a') ||
                 (data.size == LARGE && data.bytes[0] == 'b' && data.bytes[LARGE - 1] == 'b');
    if (!whole) atomic_fetch_add(&r->torn, 1);
    atomic_fetch_add(&r->reads, 1);
    tls_os_data_free((spfx_allocator){0}, &data);
#ifdef _WIN32
    SDL_Delay(1); // leave the writer a moment when the file is not open
#endif
  }
  return 0;
}

TEST(os_replace_shows_a_reader_the_old_file_or_the_new) {
  tls_os os = tls_os_system();
  char root[1024];
  os_test_folder(root, sizeof(root), "atomic");
  static char first[SMALL], second[LARGE];
  memset(first, 'a', SMALL);
  memset(second, 'b', LARGE);
  CHECK_INT(tls_os_replace(&os, root, "f", first, SMALL), TLS_OS_OK);
  reader r = {.root = root};
  SDL_Thread *thread = SDL_CreateThread(read_until_stopped, "reader", &r);
  CHECK(thread);
  int failed = 0, replaced = 0;
  for (int i = 0; i < 100 || (i < 2000 && atomic_load(&r.reads) < 20); i++) {
    tls_os_status status = tls_os_replace(&os, root, "f", i & 1 ? first : second, i & 1 ? SMALL : LARGE);
    replaced += status == TLS_OS_OK;
#ifdef _WIN32
    // Windows will not replace a file that is open, so a replace may give up and leave the old one.
    if (status == TLS_OS_BUSY) continue;
#endif
    failed += status != TLS_OS_OK;
  }
  atomic_store(&r.stop, true);
  SDL_WaitThread(thread, NULL);
  CHECK_INT(failed, 0);
  CHECK(replaced > 0);
  CHECK(atomic_load(&r.reads) > 0);
  CHECK_INT(atomic_load(&r.torn), 0);
  CHECK_INT(atomic_load(&r.missing), 0);
  CHECK(!exists(root, "f" TLS_TEMP_SUFFIX));
  os_test_remove(root);
}

// ---- A table that fails ----

// Passes calls on to `inner` until the fail_at-th (counted from 1), which fails. With stop, every later call
// fails too, as after a crash, and a write that stops part way leaves the first half of its bytes behind.
typedef struct faulty {
  tls_os inner;
  int calls, fail_at;
  bool stop;
} faulty;

static bool fails(faulty *f) {
  f->calls++;
  return f->calls == f->fail_at || (f->stop && f->fail_at && f->calls > f->fail_at);
}

static tls_os_status faulty_write(void *user, const char *root, const char *path, const void *data,
                                  size_t size) {
  faulty *f = user;
  if (!fails(f)) return f->inner.write_file(f->inner.user, root, path, data, size);
  if (f->stop && f->calls == f->fail_at) f->inner.write_file(f->inner.user, root, path, data, size / 2);
  return TLS_OS_FULL;
}

static tls_os_status faulty_rename(void *user, const char *root, const char *from, const char *to) {
  faulty *f = user;
  return fails(f) ? TLS_OS_BUSY : f->inner.rename_file(f->inner.user, root, from, to);
}

static tls_os_status faulty_remove(void *user, const char *root, const char *path) {
  faulty *f = user;
  return fails(f) ? TLS_OS_DENIED : f->inner.remove_path(f->inner.user, root, path);
}

static tls_os_status faulty_sync(void *user, const char *root, const char *path) {
  faulty *f = user;
  return fails(f) ? TLS_OS_FAILED : f->inner.sync_folder(f->inner.user, root, path);
}

// Only the calls that change files are wrapped. The rest are the system's, which ignore `user`.
static tls_os wrap(faulty *f) {
  tls_os os = f->inner;
  os.write_file = faulty_write;
  os.rename_file = faulty_rename;
  os.remove_path = faulty_remove;
  os.sync_folder = faulty_sync;
  os.user = f;
  return os;
}

TEST(os_replace_keeps_a_whole_file_whatever_step_fails) {
  char root[1024];
  os_test_folder(root, sizeof(root), "fault");
  CHECK_INT(tls_os_system().make_folders(NULL, root, "dir"), TLS_OS_OK);
  // Write, rename, sync.
  static const tls_os_status expected[] = {TLS_OS_FULL, TLS_OS_BUSY, TLS_OS_FAILED, TLS_OS_OK};
  for (int stop = 0; stop < 2; stop++) {
    for (int step = 1; step <= BAS_COUNT(expected); step++) {
      put(root, "dir/f", "old text");
      faulty f = {tls_os_system(), 0, step, stop != 0};
      tls_os os = wrap(&f);
      CHECK_INT(tls_os_replace(&os, root, "dir/f", "new text", 8), expected[step - 1]);
      check_text(root, "dir/f", step <= 2 ? "old text" : "new text");
      // A process that stops cannot tidy up; one that carries on must.
      bool left = exists(root, "dir/f" TLS_TEMP_SUFFIX);
      CHECK_INT(left, stop && step <= 2);
      if (step == BAS_COUNT(expected)) CHECK_INT(f.calls, 3);
      // Whatever was left does not get in the way of the next try.
      tls_os real = tls_os_system();
      CHECK_INT(tls_os_replace(&real, root, "dir/f", "again", 5), TLS_OS_OK);
      check_text(root, "dir/f", "again");
    }
  }
  tls_os os = tls_os_system();
  CHECK_INT(tls_os_replace(&os, root, "../f", "x", 1), TLS_OS_BAD_PATH);
  CHECK_INT(tls_os_replace(&os, root, "none/f", "x", 1), TLS_OS_NOT_FOUND);
  os_test_remove(root);
}

#ifndef _WIN32
TEST(os_write_that_fails_leaves_nothing_behind) {
  tls_os os = tls_os_system();
  char root[1024];
  os_test_folder(root, sizeof(root), "full");
  put(root, "f", "old");
  // A file size limit stands in for a full disk: the write stops part way with an error.
  struct rlimit before, limited;
  CHECK(!getrlimit(RLIMIT_FSIZE, &before));
  limited = before;
  limited.rlim_cur = 1000;
  void (*handler)(int) = signal(SIGXFSZ, SIG_IGN);
  static char data[5000];
  CHECK(!setrlimit(RLIMIT_FSIZE, &limited));
  tls_os_status written = os.write_file(os.user, root, "partial", data, sizeof(data));
  tls_os_status replaced = tls_os_replace(&os, root, "f", data, sizeof(data));
  CHECK(!setrlimit(RLIMIT_FSIZE, &before));
  signal(SIGXFSZ, handler);
  CHECK_INT(written, TLS_OS_FULL);
  CHECK_INT(replaced, TLS_OS_FULL);
  CHECK(!exists(root, "partial"));
  CHECK(!exists(root, "f" TLS_TEMP_SUFFIX));
  check_text(root, "f", "old");
  os_test_remove(root);
}
#endif

// ---- Staying inside ----

TEST(os_refuses_paths_that_leave_the_root) {
  tls_os os = tls_os_system();
  char base[1024], root[1100];
  os_test_folder(base, sizeof(base), "escape");
  snprintf(root, sizeof(root), "%s/project", base);
  CHECK_INT(os.make_folders(os.user, root, ""), TLS_OS_OK);
  put(base, "secret", "keep");
  put(root, "f", "x");
  static const char *const paths[] = {"../secret", "a/../../secret", "/etc/hosts", "..", "a\\..\\b", "con",
                                      ""};
  for (int i = 0; i < BAS_COUNT(paths); i++) {
    const char *p = paths[i];
    tls_os_data data;
    tls_os_info info;
    tls_os_lock *lock;
    CHECK_INT(os.read_file(os.user, root, p, 100, (spfx_allocator){0}, &data), TLS_OS_BAD_PATH);
    CHECK_INT(os.write_file(os.user, root, p, "y", 1), TLS_OS_BAD_PATH);
    CHECK_INT(os.remove_path(os.user, root, p), TLS_OS_BAD_PATH);
    CHECK_INT(os.rename_file(os.user, root, p, "g"), TLS_OS_BAD_PATH);
    CHECK_INT(os.rename_file(os.user, root, "f", p), TLS_OS_BAD_PATH);
    CHECK_INT(os.lock(os.user, root, p, &lock), TLS_OS_BAD_PATH);
    CHECK(!lock);
    if (!*p) continue; // "" names the root for the folder calls
    CHECK_INT(os.info(os.user, root, p, &info), TLS_OS_BAD_PATH);
    CHECK_INT(os.make_folders(os.user, root, p), TLS_OS_BAD_PATH);
    CHECK_INT(os.sync_folder(os.user, root, p), TLS_OS_BAD_PATH);
    tls_os_list list;
    CHECK_INT(os.list(os.user, root, p, NULL, (spfx_allocator){0}, &list), TLS_OS_BAD_PATH);
    tls_os_list_free(&list);
  }
  check_text(base, "secret", "keep");
  check_text(root, "f", "x");
  os_test_remove(base);
}

TEST(os_does_not_follow_links_below_the_root) {
  tls_os os = tls_os_system();
  char base[1024], root[1100], outside[1100], link[1200], target[1200];
  os_test_folder(base, sizeof(base), "links");
  snprintf(root, sizeof(root), "%s/project", base);
  snprintf(outside, sizeof(outside), "%s/outside", base);
  CHECK_INT(os.make_folders(os.user, root, "dir"), TLS_OS_OK);
  CHECK_INT(os.make_folders(os.user, outside, ""), TLS_OS_OK);
  put(outside, "secret", "keep");
  put(root, "dir/f", "mine");
  snprintf(link, sizeof(link), "%s/dir/out", root);
  CHECK(make_link(outside, link, true));
  snprintf(link, sizeof(link), "%s/dir/file", root);
  snprintf(target, sizeof(target), "%s/secret", outside);
  CHECK(make_link(target, link, false));

  tls_os_data data;
  tls_os_info info;
  tls_os_lock *lock;
  spfx_allocator heap = {0};
  CHECK_INT(os.read_file(os.user, root, "dir/out/secret", 100, heap, &data), TLS_OS_LINK);
  CHECK_INT(os.read_file(os.user, root, "dir/file", 100, heap, &data), TLS_OS_LINK);
  CHECK(!data.bytes);
  CHECK_INT(os.info(os.user, root, "dir/out/secret", &info), TLS_OS_LINK);
  CHECK_INT(os.info(os.user, root, "dir/out", &info), TLS_OS_OK);
  CHECK_INT(info.kind, TLS_KIND_LINK);
  CHECK_INT(os.write_file(os.user, root, "dir/out/new", "x", 1), TLS_OS_LINK);
  CHECK_INT(os.write_file(os.user, root, "dir/file", "x", 1), TLS_OS_LINK);
  CHECK_INT(os.rename_file(os.user, root, "dir/f", "dir/out/f"), TLS_OS_LINK);
  CHECK_INT(os.rename_file(os.user, root, "dir/f", "dir/file"), TLS_OS_LINK);
  CHECK_INT(os.rename_file(os.user, root, "dir/file", "dir/g"), TLS_OS_LINK);
  CHECK_INT(os.rename_file(os.user, root, "dir/out/secret", "dir/g"), TLS_OS_LINK);
  CHECK_INT(os.remove_path(os.user, root, "dir/out/secret"), TLS_OS_LINK);
  CHECK_INT(os.make_folders(os.user, root, "dir/out/new"), TLS_OS_LINK);
  CHECK_INT(os.sync_folder(os.user, root, "dir/out"), TLS_OS_LINK);
  CHECK_INT(os.lock(os.user, root, "dir/out/l", &lock), TLS_OS_LINK);
  CHECK(os.lock(os.user, root, "dir/file", &lock) == TLS_OS_LINK && !lock);

  tls_os_list list;
  CHECK_INT(os.list(os.user, root, "dir/out", NULL, heap, &list), TLS_OS_LINK);
  tls_os_list_free(&list);
  CHECK_INT(os.list(os.user, root, "", NULL, heap, &list), TLS_OS_OK);
  CHECK_INT(list.count, 4); // dir, dir/f and the two links, nothing through them
  for (int i = 0; i < list.count; i++)
    if (!strcmp(list.items[i].path, "dir/out") || !strcmp(list.items[i].path, "dir/file"))
      CHECK_INT(list.items[i].info.kind, TLS_KIND_LINK);
  tls_os_list_free(&list);

  check_text(outside, "secret", "keep");
  CHECK(!exists(outside, "new"));
  CHECK(!exists(outside, "f"));
  CHECK(!exists(outside, "l"));
  check_text(root, "dir/f", "mine");

  // Removing a link removes the link and not what it leads to.
  CHECK_INT(os.remove_path(os.user, root, "dir/out"), TLS_OS_OK);
  CHECK_INT(os.remove_path(os.user, root, "dir/file"), TLS_OS_OK);
  check_text(outside, "secret", "keep");

  // The root is the caller's choice and may itself be reached through a link.
  snprintf(link, sizeof(link), "%s/alias", base);
  CHECK(make_link(root, link, true));
  check_text(link, "dir/f", "mine");
  CHECK_INT(os.remove_path(os.user, base, "alias"), TLS_OS_OK);
  os_test_remove(base);
}

// ---- Listing ----

static bool not_git(void *user, const char *path) {
  ++*(int *)user;
  return strcmp(path, ".git") != 0;
}

TEST(os_lists_in_order_within_limits) {
  tls_os os = tls_os_system();
  spfx_allocator heap = {0};
  char root[1024];
  os_test_folder(root, sizeof(root), "list");
  CHECK_INT(os.make_folders(os.user, root, "b/deep/er"), TLS_OS_OK);
  CHECK_INT(os.make_folders(os.user, root, ".git/objects"), TLS_OS_OK);
  static const char *const files[] = {"c", "a", "b-side", "b/z", "b/deep/er/f", ".git/objects/x"};
  for (int i = 0; i < BAS_COUNT(files); i++) put(root, files[i], "12345");

  int asked = 0;
  tls_os_list_desc desc = {.enter = not_git, .user = &asked};
  tls_os_list list;
  CHECK_INT(os.list(os.user, root, "", &desc, heap, &list), TLS_OS_OK);
  static const char *const expected[] = {".git",      "a",           "b",   "b-side", "b/deep",
                                         "b/deep/er", "b/deep/er/f", "b/z", "c"};
  CHECK_INT(list.count, BAS_COUNT(expected));
  for (int i = 0; i < list.count && i < BAS_COUNT(expected); i++) {
    CHECK_STR(list.items[i].path, expected[i]);
    CHECK(list.items[i].usable);
    tls_os_info info;
    CHECK_INT(os.info(os.user, root, list.items[i].path, &info), TLS_OS_OK);
    CHECK_INT(list.items[i].info.kind, info.kind);
    CHECK_INT(list.items[i].info.size, info.size);
    CHECK(list.items[i].info.file == info.file && list.items[i].info.device == info.device);
  }
  CHECK_INT(asked, 4);
  tls_os_list_free(&list);
  CHECK_INT(list.count, 0);

  // Paths are below the root even when a folder inside it is listed.
  CHECK_INT(os.list(os.user, root, "b/deep", NULL, heap, &list), TLS_OS_OK);
  CHECK_INT(list.count, 2);
  if (list.count == 2) CHECK_STR(list.items[1].path, "b/deep/er/f");
  tls_os_list_free(&list);

  // Four levels hold b/deep/er/f; three do not.
  desc = (tls_os_list_desc){.max_depth = 4};
  CHECK_INT(os.list(os.user, root, "", &desc, heap, &list), TLS_OS_OK);
  tls_os_list_free(&list);
  desc.max_depth = 3;
  CHECK_INT(os.list(os.user, root, "", &desc, heap, &list), TLS_OS_TOO_BIG);
  CHECK_STR(list.failed, "b/deep/er");
  CHECK_INT(list.count, 0);
  tls_os_list_free(&list);
  desc = (tls_os_list_desc){.max_count = 11};
  CHECK_INT(os.list(os.user, root, "", &desc, heap, &list), TLS_OS_OK);
  CHECK_INT(list.count, 11);
  tls_os_list_free(&list);
  desc.max_count = 10;
  CHECK_INT(os.list(os.user, root, "", &desc, heap, &list), TLS_OS_TOO_BIG);
  CHECK_INT(list.count, 0);
  tls_os_list_free(&list);

  CHECK_INT(os.list(os.user, root, "none", NULL, heap, &list), TLS_OS_NOT_FOUND);
  CHECK_STR(list.failed, "none");
  tls_os_list_free(&list);
  CHECK_INT(os.list(os.user, root, "a", NULL, heap, &list), TLS_OS_WRONG_KIND);
  tls_os_list_free(&list);
  os_test_remove(root);
}

#ifndef _WIN32
TEST(os_reports_names_it_cannot_use) {
  tls_os os = tls_os_system();
  spfx_allocator heap = {0};
  char root[1024], path[1200];
  os_test_folder(root, sizeof(root), "names");
  // Only another program can make these, so go around the rules.
  snprintf(path, sizeof(path), "%s/what?", root);
  CHECK(!symlink("nowhere", path));
  tls_os_list list;
  CHECK_INT(os.list(os.user, root, "", NULL, heap, &list), TLS_OS_OK);
  CHECK_INT(list.count, 1);
  if (list.count == 1) {
    CHECK_STR(list.items[0].path, "what?");
    CHECK(!list.items[0].usable);
  }
  tls_os_list_free(&list);
  CHECK(!unlink(path));
  os_test_remove(root);
}
#endif

// ---- Locks and the rest ----

TEST(os_lock_is_held_by_one_at_a_time) {
  tls_os os = tls_os_system();
  char root[1024];
  os_test_folder(root, sizeof(root), "lock");
  put(root, "l", "contents");
  tls_os_lock *first, *second, *other;
  CHECK_INT(os.lock(os.user, root, "l", &first), TLS_OS_OK);
  CHECK_INT(os.lock(os.user, root, "l", &second), TLS_OS_BUSY);
  CHECK(first && !second);
  check_text(root, "l", "contents"); // a lock does not stop readers
  CHECK_INT(os.lock(os.user, root, "new", &other), TLS_OS_OK);
  CHECK(exists(root, "new"));
  os.unlock(os.user, other);
  os.unlock(os.user, first);
  CHECK_INT(os.lock(os.user, root, "l", &second), TLS_OS_OK);
  // The holder may remove its own file before letting go.
  CHECK_INT(os.remove_path(os.user, root, "l"), TLS_OS_OK);
  os.unlock(os.user, second);
  os.unlock(os.user, NULL);
  CHECK_INT(os.make_folders(os.user, root, "dir"), TLS_OS_OK);
  CHECK(os.lock(os.user, root, "dir", &other) != TLS_OS_OK);
  CHECK(!other);
  os_test_remove(root);
}

TEST(os_finds_the_user_folder) {
  tls_os os = tls_os_system();
  const char *found = SDL_getenv_unsafe("SPFX_USER_DIR");
  char *before = found ? SDL_strdup(found) : NULL;
  char folder[1024], tiny[4];
  SDL_setenv_unsafe("SPFX_USER_DIR", "/somewhere/else", 1);
  CHECK_INT(os.user_folder(os.user, folder, sizeof(folder)), TLS_OS_OK);
  CHECK_STR(folder, "/somewhere/else");
  CHECK_INT(os.user_folder(os.user, tiny, sizeof(tiny)), TLS_OS_TOO_BIG);
  SDL_unsetenv_unsafe("SPFX_USER_DIR");
  CHECK_INT(os.user_folder(os.user, folder, sizeof(folder)), TLS_OS_OK);
#if defined(__APPLE__)
  CHECK(strstr(folder, "/Library/Application Support/SPFXD"));
#elif defined(_WIN32)
  CHECK(strstr(folder, "/SPFXD") && !strchr(folder, '\\'));
#else
  CHECK(strstr(folder, "/spfxd"));
#endif
  if (before) SDL_setenv_unsafe("SPFX_USER_DIR", before, 1);
  SDL_free(before);
}

TEST(os_gives_random_numbers_and_a_clock) {
  tls_os os = tls_os_system();
  uint64_t a = 0, b = 0;
  CHECK_INT(os.random_u64(os.user, &a), TLS_OS_OK);
  CHECK_INT(os.random_u64(os.user, &b), TLS_OS_OK);
  CHECK(a != b);
  uint64_t start = os.clock_ns(os.user);
  SDL_Delay(5);
  uint64_t passed = os.clock_ns(os.user) - start;
  CHECK(passed >= 4000000 && passed < 5000000000u);
  CHECK_STR(tls_os_explain(TLS_OS_BUSY), "another program is using it");
  CHECK_STR(tls_os_explain((tls_os_status)99), "the system reported an error");
}
