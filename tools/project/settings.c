// What a program remembers for a person between two starts: one small text file for each program in the
// person's own folder, outside every project.
#include "project/project.h"

#include <stdio.h>

#define MOST      65536 // Bytes.
#define NAME_ROOM 64
#define FOLDER    "settings"

// The file of `program`, below the user folder. False, reported, for a name that could lead anywhere else.
static bool file_of(const char *program, char out[sizeof(FOLDER) + NAME_ROOM + 8], spfx_diag_sink diag) {
  size_t length = 0;
  while (program && length < NAME_ROOM && program[length]) {
    char c = program[length];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_'))
      break;
    length++;
  }
  if (!length || length >= NAME_ROOM || program[length]) {
    bas_report(diag,
               (spfx_diag){.severity = SPFX_ERROR,
                           .code = "settings.name",
                           .hint = "Use fewer than 64 letters, digits, '-' and '_'."},
               "Settings can't be kept under this program name.");
    return false;
  }
  snprintf(out, sizeof(FOLDER) + NAME_ROOM + 8, FOLDER "/%s.txt", program);
  return true;
}

static void failed(spfx_diag_sink diag, const char *what, const char *why) {
  bas_report(
      diag,
      (spfx_diag){.severity = SPFX_ERROR,
                  .code = "settings.file",
                  .hint = "Check that your user folder can be read and written, or set SPFX_USER_DIR."},
      "Your settings can't be %s: %s.", what, why);
}

size_t prj_settings_read_on(const tls_os *os, const char *program, char *out, size_t capacity,
                            spfx_diag_sink diag) {
  if (out && capacity) out[0] = 0;
  char path[sizeof(FOLDER) + NAME_ROOM + 8], folder[4096];
  if (!file_of(program, path, diag)) return 0;
  spfx_allocator a = bas_allocator_or_default((spfx_allocator){0});
  tls_os_data data = {0};
  tls_os_status status = os->user_folder(os->user, folder, sizeof(folder));
  if (status == TLS_OS_OK) status = os->read_file(os->user, folder, path, MOST, a, &data);
  if (status == TLS_OS_NOT_FOUND) return 0; // Nothing was kept yet.
  if (status != TLS_OS_OK) {
    failed(diag, "read", tls_os_explain(status));
    return 0;
  }
  size_t size = data.size;
  if (out && capacity) {
    size_t kept = size < capacity ? size : capacity - 1;
    if (kept) memcpy(out, data.bytes, kept);
    out[kept] = 0;
  }
  tls_os_data_free(a, &data);
  return size;
}

bool prj_settings_write_on(const tls_os *os, const char *program, const char *text, spfx_diag_sink diag) {
  char path[sizeof(FOLDER) + NAME_ROOM + 8], folder[4096];
  if (!file_of(program, path, diag)) return false;
  size_t size = 0;
  while (text && size <= MOST && text[size]) size++;
  if (!text || size > MOST) {
    failed(diag, "written", text ? "they are larger than 64 KB" : "there is no text");
    return false;
  }
  tls_os_status status = os->user_folder(os->user, folder, sizeof(folder));
  if (status == TLS_OS_OK) status = os->make_folders(os->user, folder, "");
  if (status == TLS_OS_OK) status = os->make_folders(os->user, folder, FOLDER);
  if (status == TLS_OS_OK) status = tls_os_replace(os, folder, path, text, size);
  if (status != TLS_OS_OK) failed(diag, "written", tls_os_explain(status));
  return status == TLS_OS_OK;
}

size_t spfx_settings_read(const char *program, char *out, size_t capacity, spfx_diag_sink diag) {
  tls_os os = tls_os_system();
  return prj_settings_read_on(&os, program, out, capacity, diag);
}

bool spfx_settings_write(const char *program, const char *text, spfx_diag_sink diag) {
  tls_os os = tls_os_system();
  return prj_settings_write_on(&os, program, text, diag);
}
