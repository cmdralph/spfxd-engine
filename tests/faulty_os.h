// File access that fails at a chosen call, for tests of what survives a full disk or a crash.
#ifndef FAULTY_OS_H
#define FAULTY_OS_H

#include "os/os.h"

// Passes calls on to `inner` until the fail_at-th (counted from 1), which fails. With stop, every later call
// fails too, as after a crash, and a write that stops part way leaves the first half of its bytes behind.
typedef struct faulty_os {
  tls_os inner;
  int calls, fail_at;
  bool stop;
} faulty_os;

static inline bool faulty_os_fails(faulty_os *f) {
  f->calls++;
  return f->calls == f->fail_at || (f->stop && f->fail_at && f->calls > f->fail_at);
}

static inline tls_os_status faulty_os_write(void *user, const char *root, const char *path, const void *data,
                                            size_t size) {
  faulty_os *f = user;
  if (!faulty_os_fails(f)) return f->inner.write_file(f->inner.user, root, path, data, size);
  if (f->stop && f->calls == f->fail_at) f->inner.write_file(f->inner.user, root, path, data, size / 2);
  return TLS_OS_FULL;
}

static inline tls_os_status faulty_os_rename(void *user, const char *root, const char *from, const char *to) {
  faulty_os *f = user;
  return faulty_os_fails(f) ? TLS_OS_BUSY : f->inner.rename_file(f->inner.user, root, from, to);
}

static inline tls_os_status faulty_os_remove(void *user, const char *root, const char *path) {
  faulty_os *f = user;
  return faulty_os_fails(f) ? TLS_OS_DENIED : f->inner.remove_path(f->inner.user, root, path);
}

static inline tls_os_status faulty_os_sync(void *user, const char *root, const char *path) {
  faulty_os *f = user;
  return faulty_os_fails(f) ? TLS_OS_FAILED : f->inner.sync_folder(f->inner.user, root, path);
}

// Only the calls that change files are wrapped. The rest are the system's, which ignore `user`.
static inline tls_os faulty_os_table(faulty_os *f) {
  tls_os os = f->inner;
  os.write_file = faulty_os_write;
  os.rename_file = faulty_os_rename;
  os.remove_path = faulty_os_remove;
  os.sync_folder = faulty_os_sync;
  os.user = f;
  return os;
}

#endif
