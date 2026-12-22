// Importers small enough to see through, for tests of the machinery around them.
#ifndef COOK_FIXTURE_H
#define COOK_FIXTURE_H

#include "import/cook.h"
#include "project/fixture.h"

#include <stdatomic.h>

#define TEST_LAYOUT 77

// "txt" files are little programs. Each line is one of:
//   say TEXT      adds TEXT to the result
//   read PATH     adds the text of another file, or "none"
//   find PATH     adds the ID behind it
//   need PATH     like find, and the game must load it as well
//   part NAME     ends the result so far as the part NAME; the rest is the asset itself
//   path, id, release, filter   add what the importer is told
//   warn, fail, silent, bad     a warning, an error, failing without a word, an unusable part name
bool cook_text(spfx_import *io, void *user);
// Scenes and project settings become the text of their "say" field, and need everything in "uses".
bool cook_document(spfx_import *io, void *user);

extern atomic_int cooks; // How often an importer ran.
extern atomic_bool cooks_wait; // Text importers wait while it is set.

void cook_open(fixture *f); // With all importers.
// Asks until the answer is not PENDING, for at most ten seconds.
spfx_load_state cook_wait(fixture *f, spfx_id id, const void **blob, size_t *size);
// The payload of a finished asset as text, or its state in brackets.
const char *cooked(fixture *f, const char *path);
const char *cooked_id(fixture *f, spfx_id id);
bool named(fixture *f, spfx_id id); // Whether `changed` names it within ten seconds.

#endif
