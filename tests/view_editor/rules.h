// How much of something is in view, by the measures that the rules of the view go by, and where it is on the
// screen. All of it is worked out from what the session measures, and nothing from what the view decided.
#ifndef TEST_VIEW_EDITOR_RULES_H
#define TEST_VIEW_EDITOR_RULES_H

#include "look/canvas.h"
#include "view_editor/walk.h"

typedef struct sight { // What the editor's camera shows of something, in pixels.
  bool placed;
  bool behind; // Some of it is behind the camera, and in none of the numbers.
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
// Whether its upper or lower edge is out of view, and neither was before.
bool cut_above_or_below(sight s, sight before);
bool fills_the_scene(desk *d, sight s);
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
// Whether the one of several things that was chosen last is in view. Surroundings have no place.
bool shows_the_last(desk *d);
float stretch(desk *d);       // How much of the scene is across a flat view, or how far away a deep one is.
float stretch_to_be(desk *d); // The same of where it ends beside a panel that slides.
float clamped(desk *d, float across); // A flat view has a nearest and a furthest.
bool same_lens(const ses_lens *a, const ses_lens *b);
// Rule 2b: more of the scene comes into view only if the thing wouldn't fit otherwise. At the old stretch it
// would be this much larger. The margin that F keeps, and perspective with depth, allow 15 and 25 %.
bool needed_the_room(desk *d, const ses_item *item, float grown);
// With depth: whether what is chosen is a whole in the middle of the view from so much nearer than it is now
// already, and its last thing is no speck there.
bool fits_from_nearer(desk *d, float times);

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

// ---- How sure the walk is (test_wander.c) ----

typedef enum tri { NO, MAYBE, YES } tri;
#define BOTH(a, b)   ((a) < (b) ? (a) : (b))
#define ONE_OF(a, b) ((a) > (b) ? (a) : (b))
#define NOT(a)       ((tri)(YES - (a)))
typedef enum edge {
  EDGE_IN_VIEW, // 45 to 55 % of it is in view, or as near to the other measures of enough.
  EDGE_PARTLY,  // So little of it is in view that "partly" and "nothing" are one.
  EDGE_FITS,    // Within 2 % of the size of the free part.
  EDGE_LARGE,   // Near twice the free part, or its parts fill about an eighth to a quarter of its bounds.
  EDGE_BY_LIST, // Choosing in a list chooses and moves the view in one, so neither came after the other.
  EDGE_SLIDING, // A panel was still on its way, so there was no view that somebody left.
  EDGE_SHEET,   // The sheet of a narrow window comes up over the scene, and the chosen may make way for it.
  EDGE_APART,   // With depth a group of pictures and models may have room for the larger kind only.
  EDGE_TWICE,   // Two changes at once, where the one between them may have needed more room.
  EDGE_F_KEPT,  // Whether F's close view still counts after D and D, or after the thing was moved.
  EDGE_CUT,     // It was cut before D: rule 3a moves what isn't whole "any more", the task what isn't whole.
  EDGE_COUNT
} edge;

// YES above the band, NO below it. Within it nobody can tell, for this reason.
tri band(float value, float low, float high, edge e, unsigned *why);
tri is_large(sight s, unsigned *why); // Rule 1: more than twice as large as the free part, or mostly empty.
// The same of what is out of view, which looks large beside the camera: as it is once it is shown.
tri is_large_when_shown(desk *d, unsigned *why);
bool has_sheet(desk *d); // Only Canvas has one, and the others don't say so.

// Any point of the thing that is really visible, also of one that is hardly in view. The soil is clicked just
// under the Fox.
bool point_on(walk *w, const char *name, spfx_vec2 *out);

#endif
