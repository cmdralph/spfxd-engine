// What the two walks at random have in common.
#ifndef TEST_VIEW_EDITOR_WALK_H
#define TEST_VIEW_EDITOR_WALK_H

#include "view_editor/switch.h"

typedef struct walk {
  desk d;
  uint32_t at;     // Of the numbers that decide.
  bool close;      // F was the last thing that was about the view, and is about what is chosen.
  bool made_room;  // And neither the outline nor the hand has changed since where the card may stand.
  bool gone;       // What was chosen is deleted. The next step brings it back first.
  bool wrong;      // It ends with the first step that did something wrong.
  char steps[600]; // For the message, the last ones.
} walk;

uint32_t draw(walk *w, uint32_t below); // The next number that decides, from 0 to below - 1.
void say_step(walk *w, const char *what);
void move_view(walk *w); // With the wheel, the keys or the hand.

#endif
