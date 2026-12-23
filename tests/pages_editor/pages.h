// What the tests of Pages share.
#ifndef TEST_PAGES_H
#define TEST_PAGES_H

#include "editor/support.h"

// Chooses these two, as a script would, and lets the screen follow.
void pages_choose_two(desk *d, const char *a, const char *b);
// Chooses nothing, so that the page is about the scene.
void pages_choose_nothing(desk *d);
bool pages_chosen(desk *d, const char *name);
// The box of this entry of the index. False, failing the test, if there is none on the screen.
bool pages_entry(desk *d, const char *name, spfx_rect *out);
// Clicks an entry, with these of SPFX_UI_MOD_* held.
void pages_click(desk *d, const char *name, uint8_t mods);

#endif
