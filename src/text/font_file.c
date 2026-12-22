#include "text/txt_internal.h"

#if defined(_WIN32)
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

// HarfBuzz counts bytes in 32 bits, and no font comes near this.
#define FILE_MAX 0x7fffffff

#if defined(_WIN32)

bool txt_file_map(const char *path, spfx_bytes *out) {
  *out = (spfx_bytes){0};
  wchar_t wide[1024];
  if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide, BAS_COUNT(wide))) return false;
  HANDLE file = CreateFileW(wide, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                            FILE_ATTRIBUTE_NORMAL, NULL);
  if (file == INVALID_HANDLE_VALUE) return false;
  LARGE_INTEGER size;
  const void *view = NULL;
  if (GetFileSizeEx(file, &size) && size.QuadPart > 0 && size.QuadPart <= FILE_MAX) {
    HANDLE mapping = CreateFileMappingW(file, NULL, PAGE_READONLY, 0, 0, NULL);
    if (mapping) {
      view = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
      CloseHandle(mapping); // The view keeps the mapping alive.
    }
  }
  CloseHandle(file);
  if (view) *out = (spfx_bytes){view, (size_t)size.QuadPart};
  return view != NULL;
}

void txt_file_unmap(spfx_bytes bytes) {
  if (bytes.ptr) UnmapViewOfFile(bytes.ptr);
}

#else

bool txt_file_map(const char *path, spfx_bytes *out) {
  *out = (spfx_bytes){0};
  // Without O_NONBLOCK, opening a pipe would wait for its other end.
  int file = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
  if (file < 0) return false;
  struct stat info;
  void *view = MAP_FAILED;
  if (fstat(file, &info) == 0 && S_ISREG(info.st_mode) && info.st_size > 0 && info.st_size <= FILE_MAX)
    view = mmap(NULL, (size_t)info.st_size, PROT_READ, MAP_PRIVATE, file, 0);
  close(file); // The mapping stays.
  if (view == MAP_FAILED) return false;
  *out = (spfx_bytes){view, (size_t)info.st_size};
  return true;
}

void txt_file_unmap(spfx_bytes bytes) {
  if (bytes.ptr) munmap((void *)(uintptr_t)bytes.ptr, bytes.len);
}

#endif
