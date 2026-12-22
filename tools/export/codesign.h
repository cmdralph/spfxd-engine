// Signs macOS app bundles without Apple's tools, from any operating system. The signature is "ad hoc": it
// names no developer, but it's what Apple silicon needs before it runs a program at all.
#ifndef EXP_CODESIGN_H
#define EXP_CODESIGN_H

#include "base/base.h"

typedef struct exp_sign_file {
  spfx_str path; // Relative to Contents/, with '/', such as "Resources/game.pack".
  spfx_bytes data;
} exp_sign_file;

typedef struct exp_sign_desc {
  const char *identifier;     // The bundle identifier, such as "com.example.lantern".
  spfx_bytes executable;      // Mach-O for arm64, x86_64 or both, signed or not.
  spfx_bytes info_plist;      // The exact bytes of Contents/Info.plist.
  const exp_sign_file *files; // Every other file in Contents/, in any order.
  int file_count;
  const char *entitlements; // Property list text, or NULL for none.
  spfx_allocator allocator;
  spfx_diag_sink diag;
} exp_sign_desc;

typedef struct exp_sign_result {
  void *executable; // Replaces the program in Contents/MacOS.
  size_t executable_size;
  char *code_resources; // Goes in Contents/_CodeSignature/CodeResources. Not NUL-terminated.
  size_t code_resources_size;
} exp_sign_result;

// Signs a bundle whose only program is the executable. The same input always gives the same bytes. On failure
// it reports a diagnostic, clears the result and returns false.
bool exp_codesign_adhoc(const exp_sign_desc *desc, exp_sign_result *out);

// Frees a result with the descriptor's allocator and clears it. Harmless on a cleared result.
void exp_sign_result_free(const exp_sign_desc *desc, exp_sign_result *result);

#endif
