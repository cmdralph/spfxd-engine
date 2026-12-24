// How much of something is in view, by the measures that the rules of the view go by, and where it is on the
// screen. All of it is worked out from what the session measures, and nothing from what the view decided.
#ifndef TEST_VIEW_EDITOR_RULES_H
#define TEST_VIEW_EDITOR_RULES_H

#include "look/canvas.h"
#include "view_editor/walk.h"

typedef struct sight { // What the editor's camera shows of something, in pixels.
  bool placed;
  spfx_rect bounds, free;
  float area, inside;
} sight;

sight see_at(desk *d, const ses_item *item, const ses_pose *pose);
sight see(desk *d, const ses_item *item); // Where the view is on its way to. NULL: what is chosen.
sight see_named(desk *d, const char *name);
// How much of it is in view by the rules' own measure: 1 is what they call enough.
float measured(sight s);
bool contained(sight s, float slack);
bool whole(sight s);           // As a person would say it: no edge of it is missing.
bool quite_whole(sight s);     // Also if it gets larger.
float part_of_bounds(sight s); // Of its bounds, and not of what is seen of it.
bool shows_as_much(sight s, sight before);
float against_free(sight s); // The longer of its sides against that side of the free part.
bool is_deep(desk *d);
// Where a thing is in the scene, wherever the camera stands. NULL: all that is chosen.
ses_box box_in_scene(desk *d, const ses_item *item);
bool same_box(const ses_box *a, const ses_box *b);
// Whether pictures in layers and models are chosen together, and there is depth.
bool is_mixed(desk *d);
// They lie apart by the same way at any distance, so a narrow part of the window may have no room for both.
// Then F has none either.
bool is_apart(desk *d);
float stretch(desk *d); // How much of the scene is across a flat view, or how far away a deep one is.
float clamped(desk *d, float across); // A flat view has a nearest and a furthest.
bool same_lens(const ses_lens *a, const ses_lens *b);
// Rule 2b: more of the scene comes into view only if the thing wouldn't fit otherwise. At the old stretch it
// would be this much larger. The margin that F keeps, and perspective with depth, allow 15 and 25 %.
bool needed_the_room(desk *d, const ses_item *item, float grown);

typedef struct anchor { // A point by which the place and size of something on the screen are told.
  bool ok, layer;
  spfx_vec3 point;
  spfx_vec2 at; // In pixels.
  float scale;  // Pixels per metre there.
  sight sight;  // Of the thing.
} anchor;

anchor anchor_at(desk *d, spfx_vec3 point, bool layer);
spfx_vec2 centre_of(sight s);
// The middle of a thing, as it is seen. What doesn't fit, or has pictures and models, has no one place.
anchor anchor_of(desk *d, const ses_item *item);

#endif
