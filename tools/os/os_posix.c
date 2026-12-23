// The macOS and Linux calls. A path below a root is walked one folder at a time with openat and O_NOFOLLOW,
// so a link anywhere below the root stops the call, even one put there while it runs.
#ifndef _WIN32
#include "os.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifndef __APPLE__
#include <sys/random.h>
#endif

static tls_os_status status_of(int error) {
  switch (error) {
  case ENOENT: return TLS_OS_NOT_FOUND;
  case ENAMETOOLONG:
  case EILSEQ: return TLS_OS_BAD_PATH;
  case ELOOP: return TLS_OS_LINK;
  case ENOTDIR:
  case EISDIR: return TLS_OS_WRONG_KIND;
  case EEXIST: return TLS_OS_EXISTS;
  case ENOTEMPTY: return TLS_OS_NOT_EMPTY;
  case EACCES:
  case EPERM:
  case EROFS: return TLS_OS_DENIED;
  case EBUSY:
  case ETXTBSY: return TLS_OS_BUSY;
  case ENOSPC:
  case EDQUOT:
  case EFBIG:
  case EMFILE:
  case ENFILE: return TLS_OS_FULL;
  default: return TLS_OS_FAILED;
  }
}

// ---- Walking ----

static tls_os_status open_folder_in(int dir, const char *name, int *out) {
  *out = openat(dir, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  if (*out >= 0) return TLS_OS_OK;
  int error = errno;
  // Systems disagree on the error a link gives here, so look.
  struct stat st;
  if ((error == ELOOP || error == ENOTDIR) && !fstatat(dir, name, &st, AT_SYMLINK_NOFOLLOW) &&
      S_ISLNK(st.st_mode))
    return TLS_OS_LINK;
  return status_of(error);
}

// The folder that holds the last name of a path, and that name.
typedef struct place {
  int dir;
  const char *name;
  char path[TLS_PATH_BUFFER];
} place;

static tls_os_status find_place(const char *root, const char *path, place *out) {
  if (!tls_path_for_call(path, false, out->path)) return TLS_OS_BAD_PATH;
  int dir = open(root, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (dir < 0) return status_of(errno);
  char *name = out->path;
  for (char *slash; (slash = strchr(name, '/')); name = slash + 1) {
    *slash = 0;
    int next;
    tls_os_status status = open_folder_in(dir, name, &next);
    close(dir);
    if (status != TLS_OS_OK) return status;
    dir = next;
  }
  out->dir = dir;
  out->name = name;
  return TLS_OS_OK;
}

// An open descriptor for a folder, "" being the root.
static tls_os_status open_folder(const char *root, const char *path, int *out) {
  if (path && !*path) {
    *out = open(root, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    return *out >= 0 ? TLS_OS_OK : status_of(errno);
  }
  place at;
  tls_os_status status = find_place(root, path, &at);
  if (status != TLS_OS_OK) return status;
  status = open_folder_in(at.dir, at.name, out);
  close(at.dir);
  return status;
}

// What is at a place, without following it. NOT_FOUND if nothing is.
static tls_os_status look(const place *at, struct stat *st) {
  return fstatat(at->dir, at->name, st, AT_SYMLINK_NOFOLLOW) ? status_of(errno) : TLS_OS_OK;
}

// Whether nobody may write a file, or at least this process may not.
static bool read_only(int dir, const char *name, const struct stat *st) {
  if (!S_ISREG(st->st_mode)) return false;
  if (!(st->st_mode & 0222)) return true;
  return faccessat(dir, name, W_OK, 0) && (errno == EACCES || errno == EPERM || errno == EROFS);
}

static tls_os_info info_of(const struct stat *st) {
#ifdef __APPLE__
  struct timespec modified = st->st_mtimespec;
#else
  struct timespec modified = st->st_mtim;
#endif
  tls_os_kind kind = S_ISREG(st->st_mode)   ? TLS_KIND_FILE
                     : S_ISDIR(st->st_mode) ? TLS_KIND_FOLDER
                     : S_ISLNK(st->st_mode) ? TLS_KIND_LINK
                                            : TLS_KIND_OTHER;
  return (tls_os_info){kind,
                       kind == TLS_KIND_FILE ? (uint64_t)st->st_size : 0,
                       tls_os_time_ns(modified.tv_sec, modified.tv_nsec),
                       (uint64_t)st->st_dev,
                       (uint64_t)st->st_ino,
                       kind == TLS_KIND_FILE && !(st->st_mode & 0222)};
}

// ---- Reading ----

static ptrdiff_t read_some(void *user, void *buffer, size_t size) {
  ssize_t n;
  do n = read(*(int *)user, buffer, size);
  while (n < 0 && errno == EINTR);
  return n;
}

static tls_os_status posix_read_file(void *user, const char *root, const char *path, size_t max_size,
                                     spfx_allocator a, tls_os_data *out) {
  (void)user;
  *out = (tls_os_data){0};
  place at;
  tls_os_status status = find_place(root, path, &at);
  if (status != TLS_OS_OK) return status;
  // O_NONBLOCK: a pipe with a file's name must not hang the call.
  int fd = openat(at.dir, at.name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
  status = fd < 0 ? status_of(errno) : TLS_OS_OK;
  close(at.dir);
  if (status != TLS_OS_OK) return status;
  struct stat st;
  if (fstat(fd, &st))
    status = status_of(errno);
  else if (!S_ISREG(st.st_mode))
    status = TLS_OS_WRONG_KIND;
  else
    status = tls_os_collect(read_some, &fd, (uint64_t)st.st_size, max_size, a, out);
  close(fd);
  return status;
}

static tls_os_status posix_info(void *user, const char *root, const char *path, tls_os_info *out) {
  (void)user;
  *out = (tls_os_info){0};
  struct stat st;
  tls_os_status status;
  if (path && !*path) {
    int fd;
    status = open_folder(root, path, &fd);
    if (status != TLS_OS_OK) return status;
    status = fstat(fd, &st) ? status_of(errno) : TLS_OS_OK;
    close(fd);
  } else {
    place at;
    status = find_place(root, path, &at);
    if (status != TLS_OS_OK) return status;
    status = look(&at, &st);
    bool locked = status == TLS_OS_OK && read_only(at.dir, at.name, &st);
    close(at.dir);
    if (status == TLS_OS_OK) {
      *out = info_of(&st);
      out->read_only = locked;
    }
    return status;
  }
  if (status == TLS_OS_OK) *out = info_of(&st);
  return status;
}

// ---- Listing ----

typedef struct walk {
  tls_os_list *list;
  tls_os_list_desc desc;
  char path[TLS_PATH_BUFFER + 1024]; // the folder being listed, then the entry in hand
} walk;

// Takes ownership of fd. w->path holds the folder's path, len bytes long.
static tls_os_status list_folder(walk *w, int fd, size_t len, int depth) {
  DIR *dir = fdopendir(fd);
  if (!dir) {
    tls_os_status status = status_of(errno);
    close(fd);
    snprintf(w->list->failed, sizeof(w->list->failed), "%s", w->path);
    return status;
  }
  tls_os_status status = TLS_OS_OK;
  while (status == TLS_OS_OK) {
    errno = 0;
    struct dirent *entry = readdir(dir);
    if (!entry) {
      if (errno) status = status_of(errno);
      break;
    }
    if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
    struct stat st;
    if (fstatat(dirfd(dir), entry->d_name, &st, AT_SYMLINK_NOFOLLOW)) {
      if (errno != ENOENT) status = status_of(errno);
      continue;
    }
    size_t name_len = strlen(entry->d_name), child_len = len + (len > 0) + name_len;
    if (depth > w->desc.max_depth || w->list->count >= w->desc.max_count || child_len >= sizeof(w->path)) {
      status = TLS_OS_TOO_BIG;
      break;
    }
    if (len) w->path[len] = '/';
    memcpy(w->path + child_len - name_len, entry->d_name, name_len + 1);
    char normal[TLS_PATH_BUFFER];
    bool usable = tls_path_for_call(w->path, false, normal) && !strcmp(normal, w->path);
    tls_os_info info = info_of(&st);
    tls_os_list_add(w->list, w->path, &info, usable);
    if (info.kind == TLS_KIND_FOLDER && usable && (!w->desc.enter || w->desc.enter(w->desc.user, w->path))) {
      int sub;
      status = open_folder_in(dirfd(dir), entry->d_name, &sub);
      if (status == TLS_OS_OK)
        status = list_folder(w, sub, child_len, depth + 1);
      else if (status == TLS_OS_NOT_FOUND || status == TLS_OS_LINK || status == TLS_OS_WRONG_KIND)
        status = TLS_OS_OK; // it changed since we looked; the watcher will say so
      else
        snprintf(w->list->failed, sizeof(w->list->failed), "%s", w->path);
    }
    w->path[len] = 0;
  }
  // The deepest failing folder has already named itself.
  if (status != TLS_OS_OK && !w->list->failed[0])
    snprintf(w->list->failed, sizeof(w->list->failed), "%.*s", (int)len, w->path);
  closedir(dir);
  return status;
}

static tls_os_status posix_list(void *user, const char *root, const char *path, const tls_os_list_desc *desc,
                                spfx_allocator a, tls_os_list *out) {
  (void)user;
  *out = (tls_os_list){0};
  bas_arena_init(&out->names, bas_allocator_or_default(a), 16 * 1024);
  walk w = {.list = out};
  if (desc) w.desc = *desc;
  if (!w.desc.max_depth) w.desc.max_depth = 64;
  if (!w.desc.max_count) w.desc.max_count = 100000;
  if (!tls_path_for_call(path, true, w.path)) return TLS_OS_BAD_PATH;
  int fd;
  tls_os_status status = open_folder(root, w.path, &fd);
  if (status == TLS_OS_OK)
    status = list_folder(&w, fd, strlen(w.path), 1);
  else
    snprintf(out->failed, sizeof(out->failed), "%s", w.path);
  if (status == TLS_OS_OK) {
    tls_os_list_sort(out);
  } else {
    BAS_ARRAY_FREE(out->names.allocator, out);
    bas_arena_free(&out->names);
  }
  return status;
}

// ---- Changing ----

// Creates the root and its parents, following whatever links the caller's own path holds.
static tls_os_status make_root(const char *root) {
  char path[4096];
  size_t len = strlen(root);
  if (!len || len >= sizeof(path)) return TLS_OS_BAD_PATH;
  memcpy(path, root, len + 1);
  for (char *slash = strchr(path + 1, '/'); slash; slash = strchr(slash + 1, '/')) {
    *slash = 0;
    mkdir(path, 0777); // a real failure shows up at the last step
    *slash = '/';
  }
  if (!mkdir(path, 0777)) return TLS_OS_OK;
  int error = errno;
  struct stat st;
  if (!stat(path, &st)) return S_ISDIR(st.st_mode) ? TLS_OS_OK : TLS_OS_WRONG_KIND;
  return status_of(error);
}

static tls_os_status posix_make_folders(void *user, const char *root, const char *path) {
  (void)user;
  char normal[TLS_PATH_BUFFER];
  if (!tls_path_for_call(path, true, normal)) return TLS_OS_BAD_PATH;
  tls_os_status status = make_root(root);
  if (status != TLS_OS_OK || !*normal) return status;
  int dir = open(root, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (dir < 0) return status_of(errno);
  for (char *name = normal, *slash; name; name = slash ? slash + 1 : NULL) {
    slash = strchr(name, '/');
    if (slash) *slash = 0;
    int next = -1;
    if (mkdirat(dir, name, 0777) && errno != EEXIST)
      status = status_of(errno);
    else
      status = open_folder_in(dir, name, &next);
    close(dir);
    if (status != TLS_OS_OK) return status;
    dir = next;
  }
  close(dir);
  return TLS_OS_OK;
}

static int sync_descriptor(int fd) {
#ifdef __APPLE__
  // fsync alone lets the drive write out of order. The barrier keeps this ahead of the renames that follow,
  // without the long wait of a full flush.
  if (!fcntl(fd, F_BARRIERFSYNC)) return 0;
#endif
  return fsync(fd);
}

static tls_os_status write_all(int fd, const uint8_t *data, size_t size) {
  while (size) {
    ssize_t n = write(fd, data, BAS_MIN(size, (size_t)1 << 30));
    if (n < 0 && errno == EINTR) continue;
    if (n < 0) return status_of(errno);
    data += n;
    size -= (size_t)n;
  }
  return sync_descriptor(fd) ? status_of(errno) : TLS_OS_OK;
}

// A temporary file holds what a file is about to hold, so it must be no more open than that one. Its name is
// the file's with the suffix, or with a tag of eight digits and the suffix.
static tls_os_status match_target(const place *at, int fd) {
  size_t len = strlen(at->name), suffix = strlen(TLS_TEMP_SUFFIX);
  if (len <= suffix || strcmp(at->name + len - suffix, TLS_TEMP_SUFFIX) != 0) return TLS_OS_OK;
  char name[TLS_PATH_BUFFER];
  struct stat st;
  for (size_t cut = suffix; cut <= suffix + 9 && cut < len; cut += 9) {
    if (cut != suffix && at->name[len - cut] != '.') break;
    snprintf(name, sizeof(name), "%.*s", (int)(len - cut), at->name);
    if (fstatat(at->dir, name, &st, AT_SYMLINK_NOFOLLOW) || !S_ISREG(st.st_mode)) continue;
    return fchmod(fd, st.st_mode & 07777) && errno != ENOTSUP ? status_of(errno) : TLS_OS_OK;
  }
  return TLS_OS_OK;
}

static tls_os_status write_at(const place *at, const void *data, size_t size) {
  struct stat st;
  tls_os_status status = look(at, &st);
  if (status == TLS_OS_OK) {
    if (S_ISLNK(st.st_mode)) return TLS_OS_LINK;
    if (S_ISDIR(st.st_mode)) return TLS_OS_WRONG_KIND;
    // A new file rather than the old one emptied: the old one may have other names.
    if (unlinkat(at->dir, at->name, 0)) return status_of(errno);
  } else if (status != TLS_OS_NOT_FOUND) {
    return status;
  }
  int fd = openat(at->dir, at->name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0666);
  if (fd < 0) return status_of(errno);
  status = match_target(at, fd);
  if (status == TLS_OS_OK) status = write_all(fd, data, size);
  if (close(fd) && status == TLS_OS_OK) status = status_of(errno);
  if (status != TLS_OS_OK) unlinkat(at->dir, at->name, 0);
  return status;
}

static tls_os_status posix_write_file(void *user, const char *root, const char *path, const void *data,
                                      size_t size) {
  (void)user;
  place at;
  tls_os_status status = find_place(root, path, &at);
  if (status != TLS_OS_OK) return status;
  status = write_at(&at, data, size);
  close(at.dir);
  return status;
}

static tls_os_status rename_between(const place *from, const place *to) {
  struct stat st, target;
  tls_os_status status = look(from, &st);
  if (status != TLS_OS_OK) return status;
  if (S_ISLNK(st.st_mode)) return TLS_OS_LINK;
  status = look(to, &target);
  if (status == TLS_OS_OK && S_ISLNK(target.st_mode)) return TLS_OS_LINK;
  if (status != TLS_OS_OK && status != TLS_OS_NOT_FOUND) return status;
  // The new file takes the old one's place, permissions included. A file renamed to its own name in other
  // letters is one file and keeps them anyway.
  if (status == TLS_OS_OK && S_ISREG(st.st_mode) && S_ISREG(target.st_mode) &&
      (st.st_ino != target.st_ino || st.st_dev != target.st_dev)) {
    if (read_only(to->dir, to->name, &target)) return TLS_OS_DENIED;
    if ((st.st_mode & 07777) != (target.st_mode & 07777) &&
        fchmodat(from->dir, from->name, target.st_mode & 07777, 0) && errno != ENOTSUP)
      return status_of(errno);
  }
  return renameat(from->dir, from->name, to->dir, to->name) ? status_of(errno) : TLS_OS_OK;
}

static tls_os_status posix_rename_file(void *user, const char *root, const char *from, const char *to) {
  (void)user;
  place source, target;
  tls_os_status status = find_place(root, from, &source);
  if (status != TLS_OS_OK) return status;
  status = find_place(root, to, &target);
  if (status == TLS_OS_OK) {
    status = rename_between(&source, &target);
    close(target.dir);
  }
  close(source.dir);
  return status;
}

static tls_os_status posix_remove_path(void *user, const char *root, const char *path) {
  (void)user;
  place at;
  tls_os_status status = find_place(root, path, &at);
  if (status != TLS_OS_OK) return status;
  struct stat st;
  status = look(&at, &st);
  if (status == TLS_OS_OK && unlinkat(at.dir, at.name, S_ISDIR(st.st_mode) ? AT_REMOVEDIR : 0))
    status = status_of(errno);
  close(at.dir);
  return status;
}

static tls_os_status posix_sync_folder(void *user, const char *root, const char *path) {
  (void)user;
  int fd;
  tls_os_status status = open_folder(root, path, &fd);
  if (status != TLS_OS_OK) return status;
  if (sync_descriptor(fd)) status = status_of(errno);
  close(fd);
  return status;
}

// ---- Locks ----

struct tls_os_lock {
  int fd;
};

enum { LOCK_ATTEMPTS = 64 }; // Each takes microseconds.

static tls_os_status lock_at(const place *at, int *out) {
  // The last holder may remove the file between our open and our lock. A lock on a removed file protects
  // nothing, so check and start again.
  for (int attempt = 0; attempt < LOCK_ATTEMPTS; attempt++) {
    int fd = openat(at->dir, at->name, O_RDWR | O_CREAT | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC, 0666);
    // macOS says so if the file is removed while it is opened. The last time it is the folder that is gone.
    if (fd < 0 && errno == ENOENT && attempt < LOCK_ATTEMPTS - 1) continue;
    if (fd < 0) return status_of(errno);
    struct stat held, named;
    tls_os_status status = TLS_OS_OK;
    if (fstat(fd, &held))
      status = status_of(errno);
    else if (!S_ISREG(held.st_mode))
      status = TLS_OS_WRONG_KIND;
    else if (flock(fd, LOCK_EX | LOCK_NB))
      status = errno == EWOULDBLOCK ? TLS_OS_BUSY : status_of(errno);
    else if (!fstatat(at->dir, at->name, &named, AT_SYMLINK_NOFOLLOW) && named.st_ino == held.st_ino &&
             named.st_dev == held.st_dev) {
      *out = fd;
      return TLS_OS_OK;
    }
    close(fd);
    if (status != TLS_OS_OK) return status;
  }
  return TLS_OS_BUSY;
}

static tls_os_status posix_lock(void *user, const char *root, const char *path, tls_os_lock **out) {
  (void)user;
  *out = NULL;
  place at;
  tls_os_status status = find_place(root, path, &at);
  if (status != TLS_OS_OK) return status;
  int fd;
  status = lock_at(&at, &fd);
  close(at.dir);
  if (status != TLS_OS_OK) return status;
  *out = BAS_NEW(bas_allocator_or_default((spfx_allocator){0}), tls_os_lock);
  (*out)->fd = fd;
  return TLS_OS_OK;
}

static void posix_unlock(void *user, tls_os_lock *lock) {
  (void)user;
  if (!lock) return;
  close(lock->fd);
  BAS_DELETE(bas_allocator_or_default((spfx_allocator){0}), lock);
}

// ---- The rest ----

static tls_os_status posix_user_folder(void *user, char *out, size_t capacity) {
  (void)user;
  const char *replaced = getenv("SPFX_USER_DIR");
  const char *home = getenv("HOME");
  int len;
  if (replaced && *replaced) {
    len = snprintf(out, capacity, "%s", replaced);
  } else {
#ifdef __APPLE__
    if (!home || !*home) return TLS_OS_NOT_FOUND;
    len = snprintf(out, capacity, "%s/Library/Application Support/SPFXD", home);
#else
    // The XDG rules say a relative value is to be ignored.
    const char *data = getenv("XDG_DATA_HOME");
    if (data && data[0] == '/')
      len = snprintf(out, capacity, "%s/spfxd", data);
    else if (home && *home)
      len = snprintf(out, capacity, "%s/.local/share/spfxd", home);
    else
      return TLS_OS_NOT_FOUND;
#endif
  }
  return len >= 0 && (size_t)len < capacity ? TLS_OS_OK : TLS_OS_TOO_BIG;
}

static tls_os_status posix_random_u64(void *user, uint64_t *out) {
  (void)user;
#ifdef __APPLE__
  arc4random_buf(out, sizeof(*out));
#else
  ssize_t n;
  do n = getrandom(out, sizeof(*out), 0);
  while (n < 0 && errno == EINTR);
  if (n != (ssize_t)sizeof(*out)) return TLS_OS_FAILED;
#endif
  return TLS_OS_OK;
}

static uint64_t posix_clock_ns(void *user) {
  (void)user;
  struct timespec now;
  clock_gettime(CLOCK_MONOTONIC, &now);
  return (uint64_t)now.tv_sec * 1000000000u + (uint64_t)now.tv_nsec;
}

tls_os tls_os_system(void) {
  return (tls_os){posix_read_file,   posix_info,
                  posix_list,        posix_make_folders,
                  posix_write_file,  posix_rename_file,
                  posix_remove_path, posix_sync_folder,
                  posix_lock,        posix_unlock,
                  posix_user_folder, posix_random_u64,
                  posix_clock_ns,    NULL};
}
#endif
