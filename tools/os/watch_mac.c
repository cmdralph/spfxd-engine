// Watching with FSEvents. The system calls us on a private queue; we put the paths in a locked set that
// tls_watch_poll empties.
#include "os.h"

#include <CoreServices/CoreServices.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/param.h>
#include <sys/stat.h>
#include <unistd.h>

struct tls_watch {
  spfx_allocator allocator;
  FSEventStreamRef stream;
  dispatch_queue_t queue;
  pthread_mutex_t lock; // guards pending
  tls_path_set pending, delivered;
  char root[MAXPATHLEN]; // the real path, as events spell it
  size_t root_len;
};

// The kernel maps each batch of events into the program without malloc. The thread sanitizer doesn't notice
// that, and blames whoever used the same address before. So this one function reads them without it, and all
// else is checked. `volatile` keeps the loop from becoming a call that is checked again. False: too long.
#if __has_feature(thread_sanitizer)
__attribute__((no_sanitize("thread")))
#endif
static bool copy_event(const volatile char *from, const volatile FSEventStreamEventFlags *from_flags,
                       char path[MAXPATHLEN], FSEventStreamEventFlags *flags) {
  *flags = *from_flags;
  for (size_t i = 0; i < MAXPATHLEN; i++)
    if (!(path[i] = from[i])) return true;
  return false;
}

static void on_events(ConstFSEventStreamRef stream, void *info, size_t count, void *paths,
                      const FSEventStreamEventFlags flags[], const FSEventStreamEventId ids[]) {
  (void)stream;
  (void)ids;
  tls_watch *watch = info;
  char **names = paths;
  const FSEventStreamEventFlags lost =
      kFSEventStreamEventFlagMustScanSubDirs | kFSEventStreamEventFlagUserDropped |
      kFSEventStreamEventFlagKernelDropped | kFSEventStreamEventFlagEventIdsWrapped |
      kFSEventStreamEventFlagRootChanged | kFSEventStreamEventFlagMount | kFSEventStreamEventFlagUnmount;
  char path[MAXPATHLEN];
  FSEventStreamEventFlags what;
  pthread_mutex_lock(&watch->lock);
  for (size_t i = 0; i < count; i++) {
    if (!copy_event(names[i], &flags[i], path, &what) || (what & lost))
      tls_path_set_rescan(&watch->pending);
    else if (!strncmp(path, watch->root, watch->root_len) && path[watch->root_len] == '/')
      tls_path_set_add(&watch->pending, path + watch->root_len + 1);
  }
  pthread_mutex_unlock(&watch->lock);
}

// The folder's path with links resolved and letters as stored.
static tls_os_status real_folder(const char *path, char out[MAXPATHLEN]) {
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) return errno == ENOENT ? TLS_OS_NOT_FOUND : TLS_OS_DENIED;
  struct stat st;
  tls_os_status status = TLS_OS_OK;
  if (fstat(fd, &st) || fcntl(fd, F_GETPATH, out))
    status = TLS_OS_FAILED;
  else if (!S_ISDIR(st.st_mode))
    status = TLS_OS_WRONG_KIND;
  close(fd);
  return status;
}

static bool start_stream(tls_watch *watch) {
  CFStringRef path = CFStringCreateWithCString(NULL, watch->root, kCFStringEncodingUTF8);
  if (!path) return false;
  CFArrayRef paths = CFArrayCreate(NULL, (const void **)&path, 1, &kCFTypeArrayCallBacks);
  FSEventStreamContext context = {.info = watch};
  if (paths)
    watch->stream = FSEventStreamCreate(NULL, on_events, &context, paths, kFSEventStreamEventIdSinceNow, 0.02,
                                        kFSEventStreamCreateFlagFileEvents | kFSEventStreamCreateFlagNoDefer |
                                            kFSEventStreamCreateFlagWatchRoot);
  if (paths) CFRelease(paths);
  CFRelease(path);
  if (!watch->stream) return false;
  FSEventStreamSetDispatchQueue(watch->stream, watch->queue);
  if (FSEventStreamStart(watch->stream)) return true;
  FSEventStreamInvalidate(watch->stream);
  FSEventStreamRelease(watch->stream);
  watch->stream = NULL;
  return false;
}

static void nothing(void *user) {
  (void)user;
}

void tls_watch_destroy(tls_watch *watch) {
  if (!watch) return;
  if (watch->stream) {
    FSEventStreamStop(watch->stream);
    FSEventStreamInvalidate(watch->stream);
    FSEventStreamRelease(watch->stream);
  }
  if (watch->queue) {
    // A callback may still be running; the queue is serial, so this returns after it.
    dispatch_sync_f(watch->queue, NULL, nothing);
    dispatch_release(watch->queue);
  }
  pthread_mutex_destroy(&watch->lock);
  tls_path_set_free(&watch->pending);
  tls_path_set_free(&watch->delivered);
  BAS_DELETE(watch->allocator, watch);
}

tls_os_status tls_watch_create(spfx_allocator a, const char *root, tls_watch **out) {
  *out = NULL;
  char real[MAXPATHLEN];
  tls_os_status status = real_folder(root, real);
  if (status != TLS_OS_OK) return status;
  a = bas_allocator_or_default(a);
  tls_watch *watch = BAS_NEW(a, tls_watch);
  watch->allocator = a;
  // The sets grow on the queue's thread and swap places, so both use the C heap: the caller's allocator need
  // not be safe to use from two threads.
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  tls_path_set_init(&watch->pending, heap);
  tls_path_set_init(&watch->delivered, heap);
  memcpy(watch->root, real, strlen(real) + 1);
  watch->root_len = strcmp(real, "/") ? strlen(real) : 0;
  pthread_mutex_init(&watch->lock, NULL);
  watch->queue = dispatch_queue_create("spfx.watch", DISPATCH_QUEUE_SERIAL);
  if (!watch->queue || !start_stream(watch)) {
    tls_watch_destroy(watch);
    return TLS_OS_FAILED;
  }
  *out = watch;
  return TLS_OS_OK;
}

bool tls_watch_poll(tls_watch *watch, tls_changes *out) {
  pthread_mutex_lock(&watch->lock);
  bool changed = tls_path_set_take(&watch->pending, &watch->delivered, out);
  pthread_mutex_unlock(&watch->lock);
  return changed;
}
