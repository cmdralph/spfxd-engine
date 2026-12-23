// What the editor remembers between two starts. Whatever is read can be written, and reads back the same.
#include "look/look.h"

#include <stdlib.h>
#include <string.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  char *text = malloc(size + 1);
  if (!text) return 0;
  if (size) memcpy(text, data, size);
  text[size] = 0;
  look_kept kept, again;
  look_kept_read(text, &kept);
  char first[1024], second[1024];
  size_t length = look_kept_write(&kept, first, sizeof(first));
  if (length >= sizeof(first) || strlen(first) != length) __builtin_trap();
  look_kept_read(first, &again);
  if (look_kept_write(&again, second, sizeof(second)) != length || memcmp(first, second, length) != 0)
    __builtin_trap();
  int width = 0, height = 0;
  if (look_window_read(text, &width, &height)) {
    if (!look_window_write(width, height, second, sizeof(second))) __builtin_trap();
    int wide = 0, high = 0;
    if (!look_window_read(second, &wide, &high) || wide != width || high != height) __builtin_trap();
  }
  free(text);
  return 0;
}
