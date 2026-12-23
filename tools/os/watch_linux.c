// Watching with inotify, which watches one folder at a time: every folder in the tree gets its own watch, and
// new ones are added as they appear.
#include "os.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <unistd.h>

enum { FULL_PATH = 4096 + TLS_PATH_BUFFER, RETRY_MS = 2000 };

#define WATCHED                                                                                              \
  (IN_CREATE | IN_DELETE | IN_MODIFY | IN_CLOSE_WRITE | IN_ATTRIB | IN_MOVED_FROM | IN_MOVED_TO |            \
   IN_DELETE_SELF | IN_MOVE_SELF | IN_ONLYDIR)

typedef struct folder {
  int wd;
  char *path; // below the root; "" for the root
} folder;

struct tls_watch {
  spfx_allocator allocator;
  int fd;
  char root[4096];
  BAS_ARRAY(folder) folders;
  bas_map by_wd;     // watch descriptor to index in folders
  bool incomplete;   // the root or something below it could not be watched, so try again
  uint64_t retry_ns; // when to
  tls_path_set pending, delivered;
};

static uint64_t now_ns(void) {
  tls_os os = tls_os_system();
  return os.clock_ns(os.user);
}

static void full_path(const tls_watch *watch, const char *path, char out[FULL_PATH]) {
  snprintf(out, FULL_PATH, "%s%s%s", watch->root, *path ? "/" : "", path);
}

static void remember(tls_watch *watch, int wd, const char *path) {
  size_t len = strlen(path) + 1;
  char *copy = bas_alloc(watch->allocator, len);
  memcpy(copy, path, len);
  uint64_t at;
  if (bas_map_get(&watch->by_wd, (uint64_t)wd, &at)) {
    // The same folder under a new name.
    folder *old = &watch->folders.items[at];
    bas_free(watch->allocator, old->path, strlen(old->path) + 1);
    old->path = copy;
    return;
  }
  bas_map_set(&watch->by_wd, (uint64_t)wd, (uint64_t)watch->folders.count);
  BAS_PUSH(watch->allocator, &watch->folders, (folder){wd, copy});
}

static void forget(tls_watch *watch, int index) {
  folder gone = watch->folders.items[index];
  bas_map_remove(&watch->by_wd, (uint64_t)gone.wd);
  bas_free(watch->allocator, gone.path, strlen(gone.path) + 1);
  int last = --watch->folders.count;
  if (index != last) {
    watch->folders.items[index] = watch->folders.items[last];
    bas_map_set(&watch->by_wd, (uint64_t)watch->folders.items[index].wd, (uint64_t)index);
  }
}

// Stops watching a folder and everything below it. "" drops the whole tree.
static void drop_tree(tls_watch *watch, const char *path) {
  size_t len = strlen(path);
  for (int i = watch->folders.count - 1; i >= 0; i--) {
    const char *at = watch->folders.items[i].path;
    if (len && (strncmp(at, path, len) || (at[len] && at[len] != '/'))) continue;
    inotify_rm_watch(watch->fd, watch->folders.items[i].wd);
    forget(watch, i);
  }
}

// Watches a folder and those below it. The watch comes before the listing, so whatever appears in between is
// seen by one or the other. With report, what is found is reported: it may be older than the watch.
static tls_os_status add_tree(tls_watch *watch, const char *path, bool report) {
  char full[FULL_PATH];
  full_path(watch, path, full);
  int wd = inotify_add_watch(watch->fd, full, WATCHED | (*path ? IN_DONT_FOLLOW : 0));
  if (wd < 0) {
    if (errno == ENOSPC || errno == ENOMEM) return TLS_OS_FULL;
    // Gone again, or unreadable: there is nothing here to watch.
    return *path ? TLS_OS_OK : errno == ENOENT ? TLS_OS_NOT_FOUND : TLS_OS_DENIED;
  }
  remember(watch, wd, path);
  // Out of descriptors or memory leaves what is below unwatched; a folder that is gone or closed to us has
  // nothing to watch.
  int fd = open(full, O_RDONLY | O_DIRECTORY | O_CLOEXEC | (*path ? O_NOFOLLOW : 0));
  if (fd < 0) return errno == EMFILE || errno == ENFILE || errno == ENOMEM ? TLS_OS_FULL : TLS_OS_OK;
  DIR *dir = fdopendir(fd);
  if (!dir) {
    close(fd);
    return TLS_OS_FULL;
  }
  tls_os_status status = TLS_OS_OK;
  for (struct dirent *entry; status == TLS_OS_OK && (entry = readdir(dir));) {
    if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
    char child[TLS_PATH_BUFFER];
    int len = snprintf(child, sizeof(child), "%s%s%s", path, *path ? "/" : "", entry->d_name);
    if (len < 0 || (size_t)len >= sizeof(child)) continue;
    if (report) tls_path_set_add(&watch->pending, child);
    bool is_folder = entry->d_type == DT_DIR;
    struct stat st;
    if (entry->d_type == DT_UNKNOWN && !fstatat(dirfd(dir), entry->d_name, &st, AT_SYMLINK_NOFOLLOW))
      is_folder = S_ISDIR(st.st_mode);
    if (is_folder) status = add_tree(watch, child, report);
  }
  closedir(dir);
  return status;
}

// Something is no longer watched: say that it may have changed, and try again later.
static void lose(tls_watch *watch) {
  watch->incomplete = true;
  watch->retry_ns = now_ns() + RETRY_MS * UINT64_C(1000000);
  tls_path_set_rescan(&watch->pending);
}

static void handle(tls_watch *watch, const struct inotify_event *event, bool *overflowed) {
  if (event->mask & IN_Q_OVERFLOW) {
    *overflowed = true;
    return;
  }
  uint64_t at;
  if (event->wd <= 0 || !bas_map_get(&watch->by_wd, (uint64_t)event->wd, &at)) return;
  if (event->mask & IN_IGNORED) {
    if (!*watch->folders.items[at].path) lose(watch);
    forget(watch, (int)at);
    return;
  }
  const char *path = watch->folders.items[at].path;
  if (event->mask & (IN_DELETE_SELF | IN_MOVE_SELF | IN_UNMOUNT)) {
    // Below the root, the parent's own events tell the story.
    if (!*path) {
      lose(watch);
      drop_tree(watch, "");
    }
    return;
  }
  if (!event->len) return;
  char child[TLS_PATH_BUFFER];
  int len = snprintf(child, sizeof(child), "%s%s%s", path, *path ? "/" : "", event->name);
  if (len < 0 || (size_t)len >= sizeof(child)) return;
  tls_path_set_add(&watch->pending, child);
  if (!(event->mask & IN_ISDIR)) return;
  if (event->mask & (IN_MOVED_FROM | IN_DELETE)) drop_tree(watch, child);
  // A folder already watched keeps its watch and takes the new name.
  if (event->mask & (IN_CREATE | IN_MOVED_TO)) {
    if (add_tree(watch, child, true) != TLS_OS_OK) lose(watch);
  }
}

bool tls_watch_poll(tls_watch *watch, tls_changes *out) {
  _Alignas(struct inotify_event) char buffer[16 * 1024];
  bool overflowed = false;
  // Bounded, so a tree that never stops changing cannot keep the caller here.
  for (int round = 0; round < 64; round++) {
    ssize_t n = read(watch->fd, buffer, sizeof(buffer));
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) break;
    for (ssize_t offset = 0; offset < n;) {
      const struct inotify_event *event = (const struct inotify_event *)(buffer + offset);
      handle(watch, event, &overflowed);
      offset += (ssize_t)(sizeof(*event) + event->len);
    }
  }
  if (overflowed) {
    // Lost events may include new folders, so watch the tree afresh.
    drop_tree(watch, "");
    if (add_tree(watch, "", false) != TLS_OS_OK)
      lose(watch);
    else
      tls_path_set_rescan(&watch->pending);
  } else if (watch->incomplete && now_ns() >= watch->retry_ns) {
    // A folder that was moved away may be back, or watches and descriptors may be free again. What happened
    // in between is for the rescan to find.
    if (add_tree(watch, "", false) == TLS_OS_OK) {
      watch->incomplete = false;
      tls_path_set_rescan(&watch->pending);
    } else {
      watch->retry_ns = now_ns() + RETRY_MS * UINT64_C(1000000);
    }
  }
  return tls_path_set_take(&watch->pending, &watch->delivered, out);
}

void tls_watch_destroy(tls_watch *watch) {
  if (!watch) return;
  drop_tree(watch, "");
  if (watch->fd >= 0) close(watch->fd);
  BAS_ARRAY_FREE(watch->allocator, &watch->folders);
  bas_map_free(&watch->by_wd);
  tls_path_set_free(&watch->pending);
  tls_path_set_free(&watch->delivered);
  BAS_DELETE(watch->allocator, watch);
}

tls_os_status tls_watch_create(spfx_allocator a, const char *root, tls_watch **out) {
  *out = NULL;
  struct stat st;
  if (stat(root, &st)) return errno == ENOENT ? TLS_OS_NOT_FOUND : TLS_OS_DENIED;
  if (!S_ISDIR(st.st_mode)) return TLS_OS_WRONG_KIND;
  if (strlen(root) >= sizeof(((tls_watch *)0)->root)) return TLS_OS_BAD_PATH;
  a = bas_allocator_or_default(a);
  tls_watch *watch = BAS_NEW(a, tls_watch);
  watch->allocator = a;
  memcpy(watch->root, root, strlen(root) + 1);
  bas_map_init(&watch->by_wd, a);
  tls_path_set_init(&watch->pending, a);
  tls_path_set_init(&watch->delivered, a);
  watch->fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
  tls_os_status status = watch->fd < 0 ? TLS_OS_FULL : add_tree(watch, "", false);
  if (status != TLS_OS_OK) {
    tls_watch_destroy(watch);
    return status;
  }
  *out = watch;
  return TLS_OS_OK;
}
