// Things of the sample by their names: where they are on the screen, how much of them is to be seen, and
// choosing them.
#ifndef TEST_VIEW_EDITOR_THINGS_H
#define TEST_VIEW_EDITOR_THINGS_H

#include "editor/support.h"

float free_share(desk *d, const char *name); // Of it, in the part of the scene that nothing covers, 0 to 1.
bool check_whole(desk *d, const char *name, const char *when);
spfx_rect on_screen(desk *d, const char *name);                  // In pixels, which are points here.
void choose_both(desk *d, const char *const names[], int count); // As clicks with Shift do.
void click_under_the_fox(desk *d);                               // On the soil.
void put_thing(desk *d, const char *name, float x, float y, float z);

#endif
