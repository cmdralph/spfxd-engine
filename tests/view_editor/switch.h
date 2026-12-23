// What a change of the arrangement may do to the view and the card.
#ifndef TEST_VIEW_EDITOR_SWITCH_H
#define TEST_VIEW_EDITOR_SWITCH_H

#include "editor/support.h"

#include "session/internal.h"

typedef struct seen { // What a person sees of both.
  ses_lens lens;
  float zoom;
  spfx_rect card; // Zero where none floats.
} seen;

seen seen_now(desk *d);
void switch_to(desk *d, look_way way); // And waits until everything has arrived.
spfx_rect card_at(desk *d);
bool touches_it(desk *d); // Whether the card lies over what it is about, or closer to it than 8 points.
float middle_of(desk *d); // What the middle of a flat view shows, from the left.
// Fail the test unless the view and the card are as they were.
bool check_same_view(desk *d, const seen *before, const char *what);
bool check_round_trips(desk *d, const char *what); // To both other arrangements and back.

#endif
