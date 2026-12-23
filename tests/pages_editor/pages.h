// What the tests of Pages share.
#ifndef TEST_PAGES_H
#define TEST_PAGES_H

#include "editor/support.h"

// Chooses these two, as a script would, and lets the screen follow.
void pages_choose_two(desk *d, const char *a, const char *b);
// Chooses nothing, so that the page is about the scene.
void pages_choose_nothing(desk *d);
bool pages_chosen(desk *d, const char *name);

#endif
