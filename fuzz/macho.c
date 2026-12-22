// The signer of macOS programs: the program itself, the entitlements text and the names of files in the app.
#include "export/codesign.h"
#include "export/macho_sign.h"

#include <stdlib.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

static void ignore(void *user, const spfx_diag *diag) {
  (void)user;
  if (!diag->message[0] || !diag->code) abort();
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  spfx_diag_sink sink = {ignore, NULL};
  exp_sign_desc desc = {.identifier = "com.example.fuzz",
                        .executable = {data, size},
                        .info_plist = {"<plist/>", 8},
                        .diag = sink};
  exp_sign_result first, second;
  if (exp_codesign_adhoc(&desc, &first)) {
    // Signing again replaces the signature with the same one, so nothing else may have changed.
    exp_sign_desc again = desc;
    again.executable = (spfx_bytes){first.executable, first.executable_size};
    if (!exp_codesign_adhoc(&again, &second)) abort();
    if (first.executable_size != second.executable_size ||
        memcmp(first.executable, second.executable, first.executable_size) != 0)
      abort();
    exp_sign_result_free(&again, &second);
    exp_sign_result_free(&desc, &first);
  }

  bas_arena arena;
  bas_arena_init(&arena, bas_allocator_or_default(desc.allocator), 0);
  spfx_bytes der;
  uint64_t flags = 0;
  exp_sign_entitlements((spfx_str){(const char *)data, size}, &arena, sink, &der, &flags);
  bas_arena_free(&arena);

  exp_sign_file file = {.path = {(const char *)data, size}, .data = {data, size}};
  desc.files = &file;
  desc.file_count = 1;
  exp_text resources;
  if (exp_sign_resources(&desc, &resources)) exp_text_free(&resources);
  return 0;
}
