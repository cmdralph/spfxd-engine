// Runs a fuzz target over its corpus: each file as it is, cut short at many places, and with single bytes
// changed.
#include "base/base.h"

#include <SDL3/SDL.h>
#include <stdio.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

static void run_copy(const uint8_t *data, size_t size) {
  // An exact-size heap copy lets the address sanitizer catch reads past the end.
  uint8_t *copy = SDL_malloc(size ? size : 1);
  if (!copy) return;
  if (size) memcpy(copy, data, size);
  LLVMFuzzerTestOneInput(copy, size);
  SDL_free(copy);
}

int main(int argc, char **argv) {
  int count = 0;
  char **files = argc > 1 ? SDL_GlobDirectory(argv[1], NULL, 0, &count) : NULL;
  int replayed = 0;
  for (int i = 0; i < count; i++) {
    char path[1024];
    SDL_snprintf(path, sizeof(path), "%s/%s", argv[1], files[i]);
    size_t size = 0;
    uint8_t *data = SDL_LoadFile(path, &size);
    if (!data) continue;
    run_copy(data, size);
    size_t step = size / 200 + 1;
    for (size_t cut = 0; cut < size; cut += step) run_copy(data, cut);
    uint64_t r = bas_hash(data, size, 1);
    for (int n = 0; n < 400 && size; n++) {
      r = bas_hash_u64(r + 1);
      size_t at = (size_t)(r % size);
      uint8_t old = data[at];
      data[at] = (uint8_t)(r >> 32);
      run_copy(data, size);
      data[at] = old;
    }
    SDL_free(data);
    replayed++;
  }
  SDL_free(files);
  if (!replayed) {
    fprintf(stderr, "There's nothing to replay in %s.\n", argc > 1 ? argv[1] : "(no folder given)");
    return 1;
  }
  printf("Replayed %d files\n", replayed);
  return 0;
}
