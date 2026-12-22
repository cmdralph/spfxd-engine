// The parts of a signature that the signer in codesign.c puts together.
#ifndef EXP_MACHO_SIGN_H
#define EXP_MACHO_SIGN_H

#include "export/codesign.h"

// Text that grows. Its memory is capacity bytes, not len.
typedef struct exp_text {
  spfx_allocator allocator;
  char *ptr;
  size_t len, capacity;
} exp_text;

// Writes the CodeResources file: a property list with the hash of every file in the bundle. The caller frees
// the text. Reports a diagnostic and returns false, leaving nothing to free, if a file can't be in a signed
// bundle.
bool exp_sign_resources(const exp_sign_desc *desc, exp_text *out);
void exp_text_free(exp_text *text);

// Permissions the kernel reads from the code directory instead of the entitlements.
enum {
  EXP_EXEC_MAIN_PROGRAM = 0x01,
  EXP_EXEC_ALLOW_UNSIGNED = 0x10,
  EXP_EXEC_DEBUGGER = 0x20,
  EXP_EXEC_JIT = 0x40,
  EXP_EXEC_SKIP_LIBRARY_CHECK = 0x80,
};

// Translates entitlements from property list text to the binary form (DER) that macOS reads. The bytes live
// in the arena. Adds EXP_EXEC_ bits to exec_flags. Reports a diagnostic and returns false for text that
// Apple's signer would refuse too.
bool exp_sign_entitlements(spfx_str text, bas_arena *arena, spfx_diag_sink diag, spfx_bytes *der,
                           uint64_t *exec_flags);

#endif
