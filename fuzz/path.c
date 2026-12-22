// Paths from project files, imported models and packs: whatever passes must stay inside the project folder.
#include "os/os.h"

#include <stdlib.h>
#include <string.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  spfx_str path = {(const char *)data, size};
  char normal[TLS_PATH_MAX + 1], again[TLS_PATH_MAX + 1];
  const char *refused = tls_path_normalise(path, normal);
  if (refused) {
    if (!refused[0] || normal[0]) abort();
    return 0;
  }
  size_t length = strlen(normal);
  if (length == 0 || length > TLS_PATH_MAX || normal[0] == '/' || normal[length - 1] == '/') abort();
  if (strchr(normal, '\\') || strchr(normal, ':') || strstr(normal, "//")) abort();
  for (const char *part = normal; part; part = strchr(part, '/')) {
    if (*part == '/') part++;
    size_t n = strcspn(part, "/");
    if (n == 0 || (n == 1 && part[0] == '.') || (n == 2 && part[0] == '.' && part[1] == '.')) abort();
  }
  // Normal paths are left as they are, and equal to themselves.
  if (tls_path_normalise((spfx_str){normal, length}, again) || strcmp(normal, again) != 0) abort();
  if (tls_path_compare_folded(normal, again) != 0) abort();
  return 0;
}
