// The Info.plist of an exported macOS app.
#ifndef EXP_PLIST_H
#define EXP_PLIST_H

#include "base/base.h"

typedef struct exp_plist {
  const char *name;       // What the game is called, any text.
  const char *executable; // The program's file name in Contents/MacOS.
  const char *identifier; // Such as "com.example.lantern": letters, digits, dots and hyphens.
} exp_plist;

// The whole file, NUL-terminated, in the arena.
const char *exp_plist_write(bas_arena *arena, const exp_plist *plist);
// Whether a file that exp_plist_write made names this identifier.
bool exp_plist_names(const char *text, const char *identifier);
// Whether text can be a bundle identifier.
bool exp_plist_identifier_valid(const char *identifier);

#endif
