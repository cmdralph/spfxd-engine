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
ses_lens lens_to_be(desk *d);          // Where the editor's camera is once it has arrived.
// Where all of what is chosen is then, in points, also beyond the scene. Not as the editor measures it, but
// by the corners of its picture or model, or of the box around a group. False: it is nowhere, or it reaches
// behind the camera.
bool whole_rect(desk *d, spfx_rect *out);
// How much of that lies in the scene, from 0 to 1. `free`: in the part of it that nothing covers, and 1 is
// what the editor calls seen: half of it, or as much as an eighth of that part.
float part_in_view(desk *d, const spfx_rect *free);
float share_of(desk *d, const char *name); // Of any thing in the scene, chosen or not, from 0 to 1.
spfx_rect card_at(desk *d);
bool touches_it(desk *d); // Whether the card lies over what it is about, or closer to it than 8 points.
float middle_of(desk *d); // What the middle of a flat view shows, from the left.
// Fail the test unless the view and the card are as they were.
bool check_same_view(desk *d, const seen *before, const char *what);
bool check_round_trips(desk *d, const char *what); // To both other arrangements and back.

// The sample in Canvas, 1440 by 900, with one thing chosen as a script would.
bool open_with(desk *d, const char *name, bool deep, const char *thing);
void look_straight(desk *d); // With depth: from the front, almost level.
void go_far_away(desk *d);   // To where nothing is.
// Moves the view until the right edge of what is chosen is this far from the right edge of the scene.
void put_at_the_right(desk *d, float points);
void check_in_view(desk *d, float least, const char *when); // At least so much of it, from 0 to 1.
void press(desk *d, look_do what);                          // Like a button, and waits until it is done.
void choose_in_list(desk *d, const char *name);             // Which brings it into view.

#endif
