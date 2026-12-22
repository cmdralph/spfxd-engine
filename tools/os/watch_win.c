// Watching with ReadDirectoryChangesW: one overlapped read covering the whole tree, collected when polled.
#include "os.h"

#include <windows.h>

#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

enum {
  EVENT_BYTES = 64 * 1024, // the most a network share accepts
  CHECK_MS = 2000,         // how often the root is looked at again
  LONG_PATH = 32768,
};

struct tls_watch {
  spfx_allocator allocator;
  HANDLE folder, ready;
  OVERLAPPED overlapped;
  bool reading; // a read is in the system's hands, and so is the buffer
  bool gone;    // the folder can not be watched at the moment
  ULONGLONG checked;
  wchar_t *root; // in long names
  tls_path_set pending, delivered;
  DWORD buffer[EVENT_BYTES / sizeof(DWORD)]; // the system needs DWORD alignment
};

static bool listen_again(tls_watch *watch) {
  ResetEvent(watch->ready);
  watch->overlapped = (OVERLAPPED){.hEvent = watch->ready};
  DWORD changes = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_SIZE |
                  FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_CREATION | FILE_NOTIFY_CHANGE_ATTRIBUTES;
  watch->reading = ReadDirectoryChangesW(watch->folder, watch->buffer, sizeof(watch->buffer), TRUE, changes,
                                         NULL, &watch->overlapped, NULL) != 0;
  return watch->reading;
}

// One changed name, as the system spells it: relative, with backslashes.
static void note(tls_watch *watch, const wchar_t *name, int length, DWORD action) {
  size_t root_length = wcslen(watch->root);
  wchar_t *full = malloc((root_length + (size_t)length + 2) * sizeof(wchar_t));
  if (!full) {
    tls_path_set_rescan(&watch->pending);
    return;
  }
  memcpy(full, watch->root, root_length * sizeof(wchar_t));
  if (root_length && full[root_length - 1] != L'\\') full[root_length++] = L'\\';
  memcpy(full + root_length, name, (size_t)length * sizeof(wchar_t));
  full[root_length + (size_t)length] = 0;

  // A folder is "modified" whenever something in it changes, and that something is reported by itself.
  DWORD attributes = GetFileAttributesW(full);
  bool folder_noise = action == FILE_ACTION_MODIFIED && attributes != INVALID_FILE_ATTRIBUTES &&
                      (attributes & FILE_ATTRIBUTE_DIRECTORY);
  const wchar_t *below = full + root_length;
  wchar_t long_form[2048];
  bool short_name = wmemchr(below, L'~', (size_t)length) != NULL;
  if (!folder_noise && short_name) {
    // It may be an old-style short name, which no one else uses.
    DWORD n = GetLongPathNameW(full, long_form, 2048);
    if (n && n < 2048 && n > root_length && !_wcsnicmp(long_form, watch->root, wcslen(watch->root))) {
      below = long_form + root_length;
      length = (int)(n - root_length);
    } else {
      tls_path_set_rescan(&watch->pending);
    }
  }
  if (!folder_noise) {
    char path[TLS_PATH_BUFFER];
    if (tls_win_utf8(below, length, path, sizeof(path))) {
      for (char *c = path; *c; c++)
        if (*c == '\\') *c = '/';
      tls_path_set_add(&watch->pending, path);
    }
  }
  free(full);
}

static void collect(tls_watch *watch, DWORD bytes) {
  const size_t header = offsetof(FILE_NOTIFY_INFORMATION, FileName);
  const unsigned char *buffer = (const unsigned char *)watch->buffer;
  if (bytes > sizeof(watch->buffer)) bytes = sizeof(watch->buffer);
  for (size_t offset = 0; offset + header <= bytes;) {
    const FILE_NOTIFY_INFORMATION *event = (const FILE_NOTIFY_INFORMATION *)(buffer + offset);
    if (offset + header + event->FileNameLength > bytes) break;
    note(watch, event->FileName, (int)(event->FileNameLength / sizeof(wchar_t)), event->Action);
    if (!event->NextEntryOffset) break;
    offset += event->NextEntryOffset;
  }
}

// Sharing everything, so watching never stops anyone renaming or removing.
static HANDLE open_folder(const wchar_t *path) {
  return CreateFileW(path, FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                     OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, NULL);
}

static void close_folder(tls_watch *watch) {
  if (watch->reading) {
    // The buffer stays in use until the cancelled read has finished.
    DWORD bytes;
    CancelIoEx(watch->folder, &watch->overlapped);
    GetOverlappedResult(watch->folder, &watch->overlapped, &bytes, TRUE);
    watch->reading = false;
  }
  if (watch->folder != INVALID_HANDLE_VALUE) CloseHandle(watch->folder);
  watch->folder = INVALID_HANDLE_VALUE;
}

static void give_up(tls_watch *watch) {
  close_folder(watch);
  watch->gone = true;
  tls_path_set_rescan(&watch->pending);
}

// The read follows the folder wherever it is moved, so ask whether the root's name still leads to it.
static bool still_at_root(const tls_watch *watch) {
  HANDLE now = open_folder(watch->root);
  if (now == INVALID_HANDLE_VALUE) return false;
  BY_HANDLE_FILE_INFORMATION a, b;
  bool same = GetFileInformationByHandle(now, &a) && GetFileInformationByHandle(watch->folder, &b) &&
              a.dwVolumeSerialNumber == b.dwVolumeSerialNumber && a.nFileIndexHigh == b.nFileIndexHigh &&
              a.nFileIndexLow == b.nFileIndexLow;
  CloseHandle(now);
  return same;
}

// A folder that was moved away may be put back, by a restore for one.
static void check_root(tls_watch *watch) {
  ULONGLONG now = GetTickCount64();
  if (now - watch->checked < CHECK_MS) return;
  watch->checked = now;
  if (!watch->gone) {
    if (!still_at_root(watch)) give_up(watch);
    return;
  }
  watch->folder = open_folder(watch->root);
  if (watch->folder == INVALID_HANDLE_VALUE) return;
  if (!listen_again(watch)) {
    close_folder(watch);
    return;
  }
  watch->gone = false;
  tls_path_set_rescan(&watch->pending);
}

bool tls_watch_poll(tls_watch *watch, tls_changes *out) {
  check_root(watch);
  // Bounded, so a tree that never stops changing cannot keep the caller here.
  for (int round = 0; round < 64 && !watch->gone && watch->reading; round++) {
    DWORD bytes = 0;
    if (!GetOverlappedResult(watch->folder, &watch->overlapped, &bytes, FALSE)) {
      DWORD error = GetLastError();
      if (error == ERROR_IO_INCOMPLETE) break;
      watch->reading = false;
      tls_path_set_rescan(&watch->pending);
      // ERROR_NOTIFY_ENUM_DIR only says that events were lost. Anything else: the folder is gone.
      if (error != ERROR_NOTIFY_ENUM_DIR || !listen_again(watch)) give_up(watch);
      continue;
    }
    watch->reading = false;
    if (bytes)
      collect(watch, bytes);
    else
      tls_path_set_rescan(&watch->pending); // more happened than the buffer holds
    if (!listen_again(watch)) give_up(watch);
  }
  return tls_path_set_take(&watch->pending, &watch->delivered, out);
}

void tls_watch_destroy(tls_watch *watch) {
  if (!watch) return;
  close_folder(watch);
  if (watch->ready) CloseHandle(watch->ready);
  free(watch->root);
  tls_path_set_free(&watch->pending);
  tls_path_set_free(&watch->delivered);
  BAS_DELETE(watch->allocator, watch);
}

tls_os_status tls_watch_create(spfx_allocator a, const char *root, tls_watch **out) {
  *out = NULL;
  wchar_t *path = tls_win_path(root, "");
  if (!path) return TLS_OS_BAD_PATH;
  DWORD attributes = GetFileAttributesW(path);
  if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
    free(path);
    return attributes == INVALID_FILE_ATTRIBUTES ? TLS_OS_NOT_FOUND : TLS_OS_WRONG_KIND;
  }
  // Changed names are cut at the root's length, so it must be spelled as they will be: in long names.
  wchar_t *full = malloc(LONG_PATH * sizeof(wchar_t));
  DWORD length = full ? GetLongPathNameW(path, full, LONG_PATH) : 0;
  if (length && length < LONG_PATH) {
    free(path);
    path = full;
  } else {
    free(full);
  }
  a = bas_allocator_or_default(a);
  tls_watch *watch = BAS_NEW(a, tls_watch);
  watch->allocator = a;
  watch->root = path;
  tls_path_set_init(&watch->pending, a);
  tls_path_set_init(&watch->delivered, a);
  watch->checked = GetTickCount64();
  watch->folder = open_folder(path);
  watch->ready = CreateEventW(NULL, TRUE, FALSE, NULL);
  if (watch->folder == INVALID_HANDLE_VALUE || !watch->ready || !listen_again(watch)) {
    tls_watch_destroy(watch);
    return TLS_OS_FAILED;
  }
  *out = watch;
  return TLS_OS_OK;
}
