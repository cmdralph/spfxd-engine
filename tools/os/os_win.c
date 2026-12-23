// The Windows calls. Paths go to the system as UTF-16 with the \\?\ prefix, which allows long ones. Below the
// root each folder is opened as itself, not as what a link there points to, and held open without delete
// sharing while the call runs, so nothing can put a junction in its place.
#include "os.h"

#include <windows.h>

#include <bcrypt.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#pragma comment(lib, "bcrypt.lib")

enum {
  MAX_DEPTH = TLS_PATH_BUFFER / 2 + 1,
  SHARE_ALL = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE
};

static tls_os_status status_of(DWORD error) {
  switch (error) {
  case ERROR_FILE_NOT_FOUND:
  case ERROR_PATH_NOT_FOUND:
  case ERROR_INVALID_DRIVE:
  case ERROR_BAD_NETPATH: return TLS_OS_NOT_FOUND;
  case ERROR_INVALID_NAME:
  case ERROR_BAD_PATHNAME:
  case ERROR_FILENAME_EXCED_RANGE: return TLS_OS_BAD_PATH;
  case ERROR_DIRECTORY: return TLS_OS_WRONG_KIND;
  case ERROR_ALREADY_EXISTS:
  case ERROR_FILE_EXISTS: return TLS_OS_EXISTS;
  case ERROR_DIR_NOT_EMPTY: return TLS_OS_NOT_EMPTY;
  case ERROR_ACCESS_DENIED:
  case ERROR_WRITE_PROTECT: return TLS_OS_DENIED;
  case ERROR_SHARING_VIOLATION:
  case ERROR_LOCK_VIOLATION:
  case ERROR_USER_MAPPED_FILE: return TLS_OS_BUSY;
  case ERROR_DISK_FULL:
  case ERROR_HANDLE_DISK_FULL:
  case ERROR_DISK_QUOTA_EXCEEDED:
  case ERROR_TOO_MANY_OPEN_FILES: return TLS_OS_FULL;
  default: return TLS_OS_FAILED;
  }
}

static tls_os_status last_status(void) {
  return status_of(GetLastError());
}

// From 100 ns steps since 1601.
static int64_t unix_ns(uint64_t steps) {
  return tls_os_time_ns((int64_t)(steps / 10000000) - 11644473600, (int64_t)(steps % 10000000) * 100);
}

// ---- Text ----

static wchar_t *wide_of(const char *text) {
  int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, NULL, 0);
  if (length <= 0) return NULL;
  wchar_t *wide = malloc((size_t)length * sizeof(wchar_t));
  if (wide) MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, wide, length);
  return wide;
}

bool tls_win_utf8(const wchar_t *text, int length, char *out, int capacity) {
  // A size of zero would ask the system how much room is needed instead.
  if (capacity < 2) {
    if (capacity == 1) out[0] = 0;
    return !length;
  }
  bool exact = true;
  int n =
      length ? WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, length, out, capacity - 1, NULL, NULL)
             : 0;
  if (length && !n) {
    exact = false;
    n = WideCharToMultiByte(CP_UTF8, 0, text, length, out, capacity - 1, NULL, NULL);
  }
  out[n] = 0;
  return exact && (n || !length);
}

wchar_t *tls_win_path(const char *root, const char *below) {
  wchar_t *given = wide_of(root);
  wchar_t *tail = wide_of(below);
  wchar_t *full = NULL, *path = NULL;
  if (!given || !tail || !*given) goto done;
  for (wchar_t *c = given; *c; c++)
    if (*c == L'/') *c = L'\\';
  if (!wcsncmp(given, L"\\\\?\\", 4)) {
    full = given;
    given = NULL;
  } else {
    DWORD need = GetFullPathNameW(given, 0, NULL, NULL);
    full = need ? malloc((size_t)need * sizeof(wchar_t)) : NULL;
    if (!full) goto done;
    DWORD n = GetFullPathNameW(given, need, full, NULL);
    if (!n || n >= need) goto done;
  }
  const wchar_t *prefix = L"\\\\?\\", *rest = full;
  if (!wcsncmp(full, L"\\\\?\\", 4)) {
    prefix = L"";
  } else if (!wcsncmp(full, L"\\\\", 2)) {
    prefix = L"\\\\?\\UNC\\";
    rest = full + 2;
  }
  size_t size = wcslen(prefix) + wcslen(rest) + wcslen(tail) + 2;
  path = malloc(size * sizeof(wchar_t));
  if (!path) goto done;
  wcscpy(path, prefix);
  wcscat(path, rest);
  size_t length = wcslen(path);
  // A drive keeps its slash ("C:\"); any other final slash is dropped before joining.
  if (length && path[length - 1] == L'\\' && !(length > 1 && path[length - 2] == L':')) path[--length] = 0;
  if (*tail) {
    if (length && path[length - 1] != L'\\') path[length++] = L'\\';
    for (const wchar_t *c = tail; *c; c++) path[length++] = *c == L'/' ? L'\\' : *c;
    path[length] = 0;
  }
done:
  free(given);
  free(tail);
  free(full);
  return path;
}

// ---- Walking ----

// Opens what is at a path itself, never what a link there points to. Folders included.
static HANDLE open_entry(const wchar_t *path, DWORD access, DWORD share) {
  return CreateFileW(path, access, share, NULL, OPEN_EXISTING,
                     FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
}

// What an open entry is. Only reparse points that stand for another name (symbolic links and junctions) count
// as links: cloud-file placeholders are ordinary files.
static tls_os_status kind_of(HANDLE entry, tls_os_kind *kind, DWORD *attributes) {
  FILE_ATTRIBUTE_TAG_INFO tag;
  if (!GetFileInformationByHandleEx(entry, FileAttributeTagInfo, &tag, sizeof(tag))) return last_status();
  if (attributes) *attributes = tag.FileAttributes;
  if ((tag.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && IsReparseTagNameSurrogate(tag.ReparseTag))
    *kind = TLS_KIND_LINK;
  else
    *kind = tag.FileAttributes & FILE_ATTRIBUTE_DIRECTORY ? TLS_KIND_FOLDER : TLS_KIND_FILE;
  return TLS_OS_OK;
}

// The kind at a path, without holding it. NOT_FOUND if nothing is there.
static tls_os_status look(const wchar_t *path, tls_os_kind *kind) {
  HANDLE entry = open_entry(path, FILE_READ_ATTRIBUTES, SHARE_ALL);
  if (entry == INVALID_HANDLE_VALUE) return last_status();
  tls_os_status status = kind_of(entry, kind, NULL);
  CloseHandle(entry);
  return status;
}

// A path below the root with the folders on the way to it held open.
typedef struct place {
  wchar_t *path; // the whole path
  HANDLE held[MAX_DEPTH];
  int count;
} place;

static void leave(place *at) {
  while (at->count) CloseHandle(at->held[--at->count]);
  free(at->path);
  at->path = NULL;
}

// Opens one folder of the walk and keeps it from being renamed, removed or replaced until leave.
static tls_os_status hold(place *at, const wchar_t *path) {
  if (at->count == MAX_DEPTH) return TLS_OS_BAD_PATH;
  // Sharing rules apply only to handles that can read, so ask to list the folder.
  HANDLE folder =
      open_entry(path, FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE);
  if (folder == INVALID_HANDLE_VALUE) return last_status();
  tls_os_kind kind;
  tls_os_status status = kind_of(folder, &kind, NULL);
  if (status == TLS_OS_OK && kind != TLS_KIND_FOLDER)
    status = kind == TLS_KIND_LINK ? TLS_OS_LINK : TLS_OS_WRONG_KIND;
  if (status != TLS_OS_OK) {
    CloseHandle(folder);
    return status;
  }
  at->held[at->count++] = folder;
  return TLS_OS_OK;
}

// Walks a normal path below the root. With create, every name in it becomes a folder; without, all but the
// last must be folders already.
static tls_os_status walk_path(const char *root, const char *below, bool create, place *at) {
  at->count = 0;
  wchar_t *base = tls_win_path(root, "");
  at->path = tls_win_path(root, below);
  if (!base || !at->path) {
    free(base);
    leave(at);
    return TLS_OS_BAD_PATH;
  }
  size_t skip = wcslen(base);
  if (skip && base[skip - 1] != L'\\') skip++;
  free(base);
  tls_os_status status = TLS_OS_OK;
  for (wchar_t *c = at->path + skip; status == TLS_OS_OK; c++) {
    bool end = !*c;
    if (!end && *c != L'\\') continue;
    if (end && !create) break;
    wchar_t kept = *c;
    *c = 0;
    if (create && !CreateDirectoryW(at->path, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
      status = last_status();
    else
      status = hold(at, at->path);
    *c = kept;
    if (end) break;
  }
  if (status != TLS_OS_OK) leave(at);
  return status;
}

static tls_os_status find_place(const char *root, const char *path, place *at) {
  char normal[TLS_PATH_BUFFER];
  if (!tls_path_for_call(path, false, normal)) return TLS_OS_BAD_PATH;
  return walk_path(root, normal, false, at);
}

// Antivirus programs and editors hold files for a moment. These errors are worth another try.
static bool worth_retrying(DWORD error) {
  return error == ERROR_SHARING_VIOLATION || error == ERROR_ACCESS_DENIED || error == ERROR_LOCK_VIOLATION ||
         error == ERROR_USER_MAPPED_FILE;
}

static bool retry_after(int attempt) {
  if (attempt >= 9 || !worth_retrying(GetLastError())) return false;
  DWORD error = GetLastError();
  Sleep(1u << attempt); // about half a second in all
  SetLastError(error);
  return true;
}

static tls_os_status delete_entry(const wchar_t *path, bool folder) {
  for (int attempt = 0;; attempt++) {
    if (folder ? RemoveDirectoryW(path) : DeleteFileW(path)) return TLS_OS_OK;
    if (!retry_after(attempt)) return last_status();
  }
}

// ---- Reading ----

static tls_os_info info_of(const BY_HANDLE_FILE_INFORMATION *data, tls_os_kind kind) {
  uint64_t size = (uint64_t)data->nFileSizeHigh << 32 | data->nFileSizeLow;
  uint64_t time = (uint64_t)data->ftLastWriteTime.dwHighDateTime << 32 | data->ftLastWriteTime.dwLowDateTime;
  return (tls_os_info){kind,
                       kind == TLS_KIND_FILE ? size : 0,
                       unix_ns(time),
                       data->dwVolumeSerialNumber,
                       (uint64_t)data->nFileIndexHigh << 32 | data->nFileIndexLow,
                       kind == TLS_KIND_FILE && (data->dwFileAttributes & FILE_ATTRIBUTE_READONLY) != 0};
}

static ptrdiff_t read_some(void *user, void *buffer, size_t size) {
  DWORD n;
  if (!ReadFile(*(HANDLE *)user, buffer, (DWORD)size, &n, NULL)) return -1;
  return (ptrdiff_t)n;
}

static tls_os_status read_open(const wchar_t *path, HANDLE *file, size_t max_size, spfx_allocator a,
                               tls_os_data *out) {
  tls_os_kind kind;
  DWORD attributes;
  tls_os_status status = kind_of(*file, &kind, &attributes);
  if (status != TLS_OS_OK) return status;
  if (kind != TLS_KIND_FILE) return kind == TLS_KIND_LINK ? TLS_OS_LINK : TLS_OS_WRONG_KIND;
  if (attributes & FILE_ATTRIBUTE_REPARSE_POINT) {
    // A cloud placeholder: open it the ordinary way, so its provider supplies the contents.
    CloseHandle(*file);
    *file = CreateFileW(path, GENERIC_READ, SHARE_ALL, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (*file == INVALID_HANDLE_VALUE) return last_status();
  }
  LARGE_INTEGER size;
  if (!GetFileSizeEx(*file, &size)) return last_status();
  return tls_os_collect(read_some, file, (uint64_t)size.QuadPart, max_size, a, out);
}

static tls_os_status win_read_file(void *user, const char *root, const char *path, size_t max_size,
                                   spfx_allocator a, tls_os_data *out) {
  (void)user;
  *out = (tls_os_data){0};
  place at;
  tls_os_status status = find_place(root, path, &at);
  if (status != TLS_OS_OK) return status;
  HANDLE file;
  for (int attempt = 0;; attempt++) {
    file = open_entry(at.path, GENERIC_READ, SHARE_ALL);
    if (file != INVALID_HANDLE_VALUE || !retry_after(attempt)) break;
  }
  status = file == INVALID_HANDLE_VALUE ? last_status() : read_open(at.path, &file, max_size, a, out);
  if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
  leave(&at);
  return status;
}

static tls_os_status describe(HANDLE entry, tls_os_info *out) {
  tls_os_kind kind;
  tls_os_status status = kind_of(entry, &kind, NULL);
  BY_HANDLE_FILE_INFORMATION data;
  if (status == TLS_OS_OK && !GetFileInformationByHandle(entry, &data)) status = last_status();
  if (status == TLS_OS_OK) *out = info_of(&data, kind);
  return status;
}

// The root is the caller's own choice, so a link there is followed.
static HANDLE open_root(const char *root, DWORD access) {
  wchar_t *path = tls_win_path(root, "");
  if (!path) {
    SetLastError(ERROR_INVALID_NAME);
    return INVALID_HANDLE_VALUE;
  }
  HANDLE folder = CreateFileW(path, access, SHARE_ALL, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
  DWORD error = GetLastError();
  free(path);
  SetLastError(error);
  return folder;
}

static tls_os_status win_info(void *user, const char *root, const char *path, tls_os_info *out) {
  (void)user;
  *out = (tls_os_info){0};
  if (path && !*path) {
    HANDLE folder = open_root(root, FILE_READ_ATTRIBUTES);
    if (folder == INVALID_HANDLE_VALUE) return last_status();
    tls_os_status status = describe(folder, out);
    CloseHandle(folder);
    if (status == TLS_OS_OK && out->kind != TLS_KIND_FOLDER) status = TLS_OS_WRONG_KIND;
    return status;
  }
  place at;
  tls_os_status status = find_place(root, path, &at);
  if (status != TLS_OS_OK) return status;
  HANDLE entry = open_entry(at.path, FILE_READ_ATTRIBUTES, SHARE_ALL);
  if (entry == INVALID_HANDLE_VALUE) {
    status = last_status();
  } else {
    status = describe(entry, out);
    CloseHandle(entry);
  }
  leave(&at);
  return status;
}

// ---- Listing ----

typedef struct walk {
  tls_os_list *list;
  tls_os_list_desc desc;
} walk;

static tls_os_status list_folder(walk *w, HANDLE folder, const wchar_t *wide, const char *path, int depth);

// One name found in a folder: add it, and go into it if it is a folder.
static tls_os_status list_entry(walk *w, const FILE_ID_BOTH_DIR_INFO *found, uint64_t device,
                                const wchar_t *parent, const char *path, int depth) {
  int length = (int)(found->FileNameLength / sizeof(wchar_t));
  if ((length == 1 && found->FileName[0] == L'.') ||
      (length == 2 && found->FileName[0] == L'.' && found->FileName[1] == L'.'))
    return TLS_OS_OK;
  if (depth > w->desc.max_depth || w->list->count >= w->desc.max_count) return TLS_OS_TOO_BIG;

  char name[1024], child[TLS_PATH_BUFFER + 1024];
  bool exact = tls_win_utf8(found->FileName, length, name, sizeof(name));
  int child_length = snprintf(child, sizeof(child), "%s%s%s", path, *path ? "/" : "", name);
  if (child_length < 0 || (size_t)child_length >= sizeof(child)) return TLS_OS_TOO_BIG;

  size_t parent_length = wcslen(parent);
  wchar_t *wide = malloc((parent_length + (size_t)length + 2) * sizeof(wchar_t));
  if (!wide) return TLS_OS_FAILED;
  memcpy(wide, parent, parent_length * sizeof(wchar_t));
  if (parent_length && wide[parent_length - 1] != L'\\') wide[parent_length++] = L'\\';
  memcpy(wide + parent_length, found->FileName, (size_t)length * sizeof(wchar_t));
  wide[parent_length + (size_t)length] = 0;

  tls_os_kind kind = found->FileAttributes & FILE_ATTRIBUTE_DIRECTORY ? TLS_KIND_FOLDER : TLS_KIND_FILE;
  // The listing does not say whether a reparse point is a link, so ask. They are rare.
  if ((found->FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && look(wide, &kind) != TLS_OS_OK)
    kind = TLS_KIND_LINK;
  tls_os_info info = {kind,
                      kind == TLS_KIND_FILE ? (uint64_t)found->EndOfFile.QuadPart : 0,
                      unix_ns((uint64_t)found->LastWriteTime.QuadPart),
                      device,
                      (uint64_t)found->FileId.QuadPart,
                      kind == TLS_KIND_FILE && (found->FileAttributes & FILE_ATTRIBUTE_READONLY) != 0};
  char normal[TLS_PATH_BUFFER];
  bool usable = exact && tls_path_for_call(child, false, normal) && !strcmp(normal, child);
  tls_os_list_add(w->list, child, &info, usable);

  tls_os_status status = TLS_OS_OK;
  if (kind == TLS_KIND_FOLDER && usable && (!w->desc.enter || w->desc.enter(w->desc.user, child))) {
    HANDLE sub =
        open_entry(wide, FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE);
    if (sub == INVALID_HANDLE_VALUE) {
      status = last_status();
    } else {
      tls_os_kind now;
      status = kind_of(sub, &now, NULL);
      if (status == TLS_OS_OK && now == TLS_KIND_FOLDER) status = list_folder(w, sub, wide, child, depth + 1);
      CloseHandle(sub);
    }
    if (status == TLS_OS_NOT_FOUND) status = TLS_OS_OK; // gone since we looked; the watcher will say so
    if (status != TLS_OS_OK && !w->list->failed[0])
      snprintf(w->list->failed, sizeof(w->list->failed), "%s", child);
  }
  free(wide);
  return status;
}

static tls_os_status list_folder(walk *w, HANDLE folder, const wchar_t *wide, const char *path, int depth) {
  enum { BUFFER = 64 * 1024 };
  BY_HANDLE_FILE_INFORMATION data;
  if (!GetFileInformationByHandle(folder, &data)) return last_status();
  unsigned char *buffer = malloc(BUFFER);
  if (!buffer) return TLS_OS_FAILED;
  tls_os_status status = TLS_OS_OK;
  FILE_INFO_BY_HANDLE_CLASS what = FileIdBothDirectoryRestartInfo;
  while (status == TLS_OS_OK) {
    if (!GetFileInformationByHandleEx(folder, what, buffer, BUFFER)) {
      if (GetLastError() != ERROR_NO_MORE_FILES) status = last_status();
      break;
    }
    what = FileIdBothDirectoryInfo;
    for (size_t offset = 0; status == TLS_OS_OK;) {
      const FILE_ID_BOTH_DIR_INFO *found = (const FILE_ID_BOTH_DIR_INFO *)(buffer + offset);
      status = list_entry(w, found, data.dwVolumeSerialNumber, wide, path, depth);
      if (!found->NextEntryOffset) break;
      offset += found->NextEntryOffset;
    }
  }
  free(buffer);
  return status;
}

static tls_os_status win_list(void *user, const char *root, const char *path, const tls_os_list_desc *desc,
                              spfx_allocator a, tls_os_list *out) {
  (void)user;
  *out = (tls_os_list){0};
  bas_arena_init(&out->names, bas_allocator_or_default(a), 16 * 1024);
  walk w = {.list = out};
  if (desc) w.desc = *desc;
  if (!w.desc.max_depth) w.desc.max_depth = 64;
  if (!w.desc.max_count) w.desc.max_count = 100000;
  char normal[TLS_PATH_BUFFER];
  if (!tls_path_for_call(path, true, normal)) return TLS_OS_BAD_PATH;

  place at = {0};
  HANDLE folder = INVALID_HANDLE_VALUE;
  tls_os_status status = TLS_OS_OK;
  if (!*normal) {
    folder = open_root(root, FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES);
    at.path = tls_win_path(root, "");
    if (folder == INVALID_HANDLE_VALUE) status = last_status();
    if (status == TLS_OS_OK && !at.path) status = TLS_OS_BAD_PATH;
  } else {
    status = walk_path(root, normal, false, &at);
    if (status == TLS_OS_OK) status = hold(&at, at.path);
    if (status == TLS_OS_OK) folder = at.held[at.count - 1];
  }
  if (status == TLS_OS_OK) {
    tls_os_kind kind;
    status = kind_of(folder, &kind, NULL);
    if (status == TLS_OS_OK && kind != TLS_KIND_FOLDER) status = TLS_OS_WRONG_KIND;
  }
  if (status == TLS_OS_OK) status = list_folder(&w, folder, at.path, normal, 1);
  if (!*normal && folder != INVALID_HANDLE_VALUE) CloseHandle(folder);
  leave(&at);
  if (status == TLS_OS_OK) {
    tls_os_list_sort(out);
  } else {
    if (!out->failed[0]) snprintf(out->failed, sizeof(out->failed), "%s", normal);
    BAS_ARRAY_FREE(out->names.allocator, out);
    bas_arena_free(&out->names);
  }
  return status;
}

// ---- Changing ----

static tls_os_status make_root(const char *root) {
  wchar_t *path = tls_win_path(root, "");
  if (!path) return TLS_OS_BAD_PATH;
  // Past "\\?\". Creating a drive or a share fails harmlessly; a real failure shows up at the end.
  for (wchar_t *c = path + 4; *c; c++) {
    if (*c != L'\\') continue;
    *c = 0;
    CreateDirectoryW(path, NULL);
    *c = L'\\';
  }
  tls_os_status status = TLS_OS_OK;
  if (!CreateDirectoryW(path, NULL)) {
    DWORD error = GetLastError(), attributes = GetFileAttributesW(path);
    if (attributes == INVALID_FILE_ATTRIBUTES)
      status = status_of(error);
    else if (!(attributes & FILE_ATTRIBUTE_DIRECTORY))
      status = TLS_OS_WRONG_KIND;
  }
  free(path);
  return status;
}

static tls_os_status win_make_folders(void *user, const char *root, const char *path) {
  (void)user;
  char normal[TLS_PATH_BUFFER];
  if (!tls_path_for_call(path, true, normal)) return TLS_OS_BAD_PATH;
  tls_os_status status = make_root(root);
  if (status != TLS_OS_OK || !*normal) return status;
  place at;
  status = walk_path(root, normal, true, &at);
  if (status == TLS_OS_OK) leave(&at);
  return status;
}

static tls_os_status write_all(HANDLE file, const uint8_t *data, size_t size) {
  while (size) {
    DWORD n;
    if (!WriteFile(file, data, (DWORD)BAS_MIN(size, (size_t)1 << 30), &n, NULL)) return last_status();
    data += n;
    size -= n;
  }
  return FlushFileBuffers(file) ? TLS_OS_OK : last_status();
}

// A file's access list, to free with free(). NULL where it can't be read, as on a share or a drive without
// access lists.
static void *access_of(const wchar_t *path) {
  DWORD size = 0;
  GetFileSecurityW(path, DACL_SECURITY_INFORMATION, NULL, 0, &size);
  void *security = size ? malloc(size) : NULL;
  if (security && GetFileSecurityW(path, DACL_SECURITY_INFORMATION, security, size, &size)) return security;
  free(security);
  return NULL;
}

// Gives the new file the access list of the one it replaces. Where that can't be read or set, the file keeps
// what it has.
static void keep_access(const wchar_t *from, const wchar_t *to) {
  void *security = access_of(to);
  if (security) SetFileSecurityW(from, DACL_SECURITY_INFORMATION, security);
  free(security);
}

// A temporary file holds what a file is about to hold, so it must be no more open than that one from the
// moment it exists. Its name is the file's with the suffix, or with a tag of eight digits and the suffix. NULL
// for any other name, or where there is no such file.
static void *access_of_target(const wchar_t *path) {
  static const wchar_t SUFFIX[] = L"" TLS_TEMP_SUFFIX;
  size_t len = wcslen(path), suffix = sizeof(SUFFIX) / sizeof(*SUFFIX) - 1;
  if (len <= suffix || wcscmp(path + len - suffix, SUFFIX) != 0) return NULL;
  wchar_t *target = malloc((len + 1) * sizeof(*target));
  if (!target) return NULL;
  void *security = NULL;
  for (size_t cut = suffix; !security && cut <= suffix + 9 && cut < len; cut += 9) {
    if (cut != suffix && path[len - cut] != L'.') break;
    memcpy(target, path, (len - cut) * sizeof(*target));
    target[len - cut] = 0;
    tls_os_kind kind;
    if (look(target, &kind) == TLS_OS_OK && kind == TLS_KIND_FILE) security = access_of(target);
  }
  free(target);
  return security;
}

static tls_os_status write_at(const wchar_t *path, const void *data, size_t size) {
  tls_os_kind kind;
  tls_os_status status = look(path, &kind);
  if (status == TLS_OS_OK) {
    if (kind != TLS_KIND_FILE) return kind == TLS_KIND_LINK ? TLS_OS_LINK : TLS_OS_WRONG_KIND;
    // A new file rather than the old one emptied: the old one may have other names.
    status = delete_entry(path, false);
    if (status != TLS_OS_OK) return status;
  } else if (status != TLS_OS_NOT_FOUND) {
    return status;
  }
  void *security = access_of_target(path);
  SECURITY_ATTRIBUTES attributes = {.nLength = sizeof(attributes), .lpSecurityDescriptor = security};
  HANDLE file;
  for (int attempt = 0;; attempt++) {
    file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, security ? &attributes : NULL, CREATE_NEW,
                       FILE_ATTRIBUTE_NORMAL, NULL);
    // A removed file that someone still has open refuses its name for a moment.
    if (file != INVALID_HANDLE_VALUE || !retry_after(attempt)) break;
  }
  DWORD error = file == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
  free(security);
  if (file == INVALID_HANDLE_VALUE) return status_of(error);
  status = write_all(file, data, size);
  if (!CloseHandle(file) && status == TLS_OS_OK) status = last_status();
  if (status != TLS_OS_OK) delete_entry(path, false);
  return status;
}

static tls_os_status win_write_file(void *user, const char *root, const char *path, const void *data,
                                    size_t size) {
  (void)user;
  place at;
  tls_os_status status = find_place(root, path, &at);
  if (status != TLS_OS_OK) return status;
  status = write_at(at.path, data, size);
  leave(&at);
  return status;
}

// Whether two paths lead to one entry, as two spellings of a name do where case is ignored.
static bool same_entry(const wchar_t *a, const wchar_t *b) {
  HANDLE first = open_entry(a, FILE_READ_ATTRIBUTES, SHARE_ALL);
  HANDLE second = open_entry(b, FILE_READ_ATTRIBUTES, SHARE_ALL);
  BY_HANDLE_FILE_INFORMATION x, y;
  bool same = first != INVALID_HANDLE_VALUE && second != INVALID_HANDLE_VALUE &&
              GetFileInformationByHandle(first, &x) && GetFileInformationByHandle(second, &y) &&
              x.dwVolumeSerialNumber == y.dwVolumeSerialNumber && x.nFileIndexHigh == y.nFileIndexHigh &&
              x.nFileIndexLow == y.nFileIndexLow;
  if (first != INVALID_HANDLE_VALUE) CloseHandle(first);
  if (second != INVALID_HANDLE_VALUE) CloseHandle(second);
  return same;
}

static tls_os_status move_over(const wchar_t *from, const wchar_t *to) {
  tls_os_kind kind;
  tls_os_status status = look(from, &kind);
  if (status != TLS_OS_OK) return status;
  if (kind == TLS_KIND_LINK) return TLS_OS_LINK;
  // Windows replaces only files: asking for it with a folder is an error.
  DWORD flags = MOVEFILE_WRITE_THROUGH | (kind == TLS_KIND_FILE ? MOVEFILE_REPLACE_EXISTING : 0);
  // A change of letter case alone finds the source itself at the target.
  if (!same_entry(from, to)) {
    status = look(to, &kind);
    if (status == TLS_OS_OK && kind == TLS_KIND_LINK) return TLS_OS_LINK;
    if (status == TLS_OS_OK && kind == TLS_KIND_FOLDER) return TLS_OS_WRONG_KIND;
    if (status != TLS_OS_OK && status != TLS_OS_NOT_FOUND) return status;
    DWORD present = GetFileAttributesW(to);
    if (status == TLS_OS_OK && present != INVALID_FILE_ATTRIBUTES) {
      if (present & FILE_ATTRIBUTE_READONLY) return TLS_OS_DENIED;
      keep_access(from, to);
    }
  }
  for (int attempt = 0;; attempt++) {
    if (MoveFileExW(from, to, flags)) return TLS_OS_OK;
    if (!retry_after(attempt)) break;
  }
  // A target that someone has open is refused like a forbidden one. Unless it is read-only, say it is in use.
  DWORD error = GetLastError(), attributes = GetFileAttributesW(to);
  if (error == ERROR_ACCESS_DENIED && attributes != INVALID_FILE_ATTRIBUTES &&
      !(attributes & FILE_ATTRIBUTE_READONLY))
    return TLS_OS_BUSY;
  return status_of(error);
}

static tls_os_status win_rename_file(void *user, const char *root, const char *from, const char *to) {
  (void)user;
  place source, target;
  tls_os_status status = find_place(root, from, &source);
  if (status != TLS_OS_OK) return status;
  status = find_place(root, to, &target);
  if (status == TLS_OS_OK) {
    status = move_over(source.path, target.path);
    leave(&target);
  }
  leave(&source);
  return status;
}

static tls_os_status win_remove_path(void *user, const char *root, const char *path) {
  (void)user;
  place at;
  tls_os_status status = find_place(root, path, &at);
  if (status != TLS_OS_OK) return status;
  // A junction or folder link is removed as a folder, which removes only the link.
  DWORD attributes = GetFileAttributesW(at.path);
  status = attributes == INVALID_FILE_ATTRIBUTES
               ? last_status()
               : delete_entry(at.path, (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0);
  leave(&at);
  return status;
}

// NTFS journals renames and removals itself, and offers no way to flush a folder without extra rights.
static tls_os_status win_sync_folder(void *user, const char *root, const char *path) {
  tls_os_info info;
  tls_os_status status = win_info(user, root, path, &info);
  if (status == TLS_OS_OK && info.kind != TLS_KIND_FOLDER)
    status = info.kind == TLS_KIND_LINK ? TLS_OS_LINK : TLS_OS_WRONG_KIND;
  return status;
}

// ---- Locks ----

struct tls_os_lock {
  HANDLE file;
};

static uint64_t file_number(HANDLE file) {
  BY_HANDLE_FILE_INFORMATION data;
  if (!GetFileInformationByHandle(file, &data)) return 0;
  return (uint64_t)data.nFileIndexHigh << 32 | data.nFileIndexLow;
}

static tls_os_status lock_at(const wchar_t *path, HANDLE *out) {
  // The last holder may remove the file between our open and our lock, so check and start again.
  for (int attempt = 0; attempt < 8; attempt++) {
    HANDLE file = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, SHARE_ALL, NULL, OPEN_ALWAYS,
                              FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (file == INVALID_HANDLE_VALUE) {
      if (attempt < 7 && retry_after(attempt)) continue;
      return last_status();
    }
    tls_os_kind kind;
    tls_os_status status = kind_of(file, &kind, NULL);
    if (status == TLS_OS_OK && kind != TLS_KIND_FILE)
      status = kind == TLS_KIND_LINK ? TLS_OS_LINK : TLS_OS_WRONG_KIND;
    // Lock a byte far past the end, so other programs can still read what the file says.
    OVERLAPPED range = {.OffsetHigh = 0x7fffffff};
    if (status == TLS_OS_OK &&
        !LockFileEx(file, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &range))
      status = GetLastError() == ERROR_IO_PENDING ? TLS_OS_BUSY : last_status();
    if (status == TLS_OS_OK) {
      HANDLE named = open_entry(path, FILE_READ_ATTRIBUTES, SHARE_ALL);
      bool same = named != INVALID_HANDLE_VALUE && file_number(named) == file_number(file);
      if (named != INVALID_HANDLE_VALUE) CloseHandle(named);
      if (same) {
        *out = file;
        return TLS_OS_OK;
      }
    }
    CloseHandle(file);
    if (status != TLS_OS_OK) return status;
  }
  return TLS_OS_BUSY;
}

static tls_os_status win_lock(void *user, const char *root, const char *path, tls_os_lock **out) {
  (void)user;
  *out = NULL;
  place at;
  tls_os_status status = find_place(root, path, &at);
  if (status != TLS_OS_OK) return status;
  HANDLE file;
  status = lock_at(at.path, &file);
  leave(&at);
  if (status != TLS_OS_OK) return status;
  *out = BAS_NEW(bas_allocator_or_default((spfx_allocator){0}), tls_os_lock);
  (*out)->file = file;
  return TLS_OS_OK;
}

static void win_unlock(void *user, tls_os_lock *lock) {
  (void)user;
  if (!lock) return;
  OVERLAPPED range = {.OffsetHigh = 0x7fffffff};
  UnlockFileEx(lock->file, 0, 1, 0, &range);
  CloseHandle(lock->file);
  BAS_DELETE(bas_allocator_or_default((spfx_allocator){0}), lock);
}

// ---- The rest ----

// An environment variable, or NULL if it is unset or empty. Free with free().
static wchar_t *variable(const wchar_t *name) {
  DWORD need = GetEnvironmentVariableW(name, NULL, 0);
  wchar_t *value = need > 1 ? malloc((size_t)need * sizeof(wchar_t)) : NULL;
  if (value && GetEnvironmentVariableW(name, value, need) != need - 1) {
    free(value);
    return NULL;
  }
  return value;
}

static tls_os_status win_user_folder(void *user, char *out, size_t capacity) {
  (void)user;
  if (!capacity) return TLS_OS_TOO_BIG;
  const char *suffix = "";
  wchar_t *folder = variable(L"SPFX_USER_DIR");
  if (!folder) {
    folder = variable(L"LOCALAPPDATA");
    suffix = "/SPFXD";
  }
  if (!folder) return TLS_OS_NOT_FOUND;
  int room = (int)BAS_MIN(capacity, (size_t)INT32_MAX);
  bool exact = tls_win_utf8(folder, (int)wcslen(folder), out, room);
  free(folder);
  size_t length = strlen(out);
  if (!exact || length + strlen(suffix) >= capacity) return TLS_OS_TOO_BIG;
  memcpy(out + length, suffix, strlen(suffix) + 1);
  for (char *c = out; *c; c++)
    if (*c == '\\') *c = '/';
  return TLS_OS_OK;
}

static tls_os_status win_random_u64(void *user, uint64_t *out) {
  (void)user;
  NTSTATUS failed = BCryptGenRandom(NULL, (PUCHAR)out, sizeof(*out), BCRYPT_USE_SYSTEM_PREFERRED_RNG);
  return failed ? TLS_OS_FAILED : TLS_OS_OK;
}

static uint64_t win_clock_ns(void *user) {
  (void)user;
  LARGE_INTEGER count, rate;
  QueryPerformanceFrequency(&rate);
  QueryPerformanceCounter(&count);
  uint64_t ticks = (uint64_t)count.QuadPart, per_second = (uint64_t)rate.QuadPart;
  return ticks / per_second * 1000000000u + ticks % per_second * 1000000000u / per_second;
}

tls_os tls_os_system(void) {
  return (tls_os){win_read_file,   win_info,
                  win_list,        win_make_folders,
                  win_write_file,  win_rename_file,
                  win_remove_path, win_sync_folder,
                  win_lock,        win_unlock,
                  win_user_folder, win_random_u64,
                  win_clock_ns,    NULL};
}
