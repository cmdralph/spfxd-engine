// How much of something a view of the scene shows, what has to hold of the next view, and the nearest one of
// which that does. `about` is a thing, or NULL for all that is chosen.
#ifndef LOOK_VIEW_H
#define LOOK_VIEW_H

#include "look/state.h"

typedef struct look_sight { // Zeroed: it is nowhere.
  bool somewhere;
  float part; // Of what the free part of the view could show of it at once, 0 to 1.
  bool seen;  // Half of it, or half of what fits of something long, or so much as fills an eighth of the free
              // part.
  bool some;  // More than a trace of it: a fiftieth of it, or so much as fills a thousandth of the free part.
  bool near;  // Some of it is in the scene, perhaps under something.
  bool fits;  // Into the free part.
  bool large; // More than twice as wide or high as that, like the ground, or in parts with much between them.
  bool middle; // Its middle is in the free part.
  bool behind; // Some of it is behind the camera.
} look_sight;

// Zero: nowhere.
spfx_rect look_where(const look *l, const ses_item *about, const look_view *view);
// A view that might come, which the camera has to reach.
look_view look_posed(const look *l, const look_view *view, ses_pose pose);
// A sky or the ground is `large`: it never fits, and moving to its middle would only lose what somebody was
// looking at.
look_sight look_sight_of(const look *l, const ses_item *about, const look_view *view);
// Brings something into the free part without another zoom. It steps back only if it wouldn't be in view
// then.
ses_pose look_brought(const look *l, const ses_item *about, const look_view *from);
// Moved the shortest way. Something too large comes no further than until it counts as in view, so that what
// stands on the soil is still there. On a slope or turned to the side only a corner of it may be where its
// upper edge is, and the rest lies further down.
look_view look_moved_a_little(const look *l, const ses_item *thing, const look_view *view);

// ---- What has to hold ----

typedef struct look_need {
  const ses_item *about; // NULL: what is chosen.
  // Of several things: the one chosen last, in case there is no view of them all. The others may be too far
  // from it.
  const ses_item *last;
  float least; // Its longer side, in pixels, if none was in view: no speck beside something huge. Or zero.
  bool keeps_last; // It was in view, so it stays there.
  bool seen;
  float part;      // At least so much of it is in view (sight.part), if it `fits`.
  bool wide, high; // It isn't cut off at the sides, or not at the top and bottom.
  bool fits;
  bool before; // It was in view as a whole, so none of it may be behind the camera.
} look_need;

// As much of it as there was in a view from before. A flat scene shows the same stretch from left to right in
// every arrangement, so there it gets no narrower. With another depth, what was cut off anyway may be so a
// little more: it looks different then, and staying in its place matters more.
look_need look_need_as_in(const look *l, const ses_item *about, const look_view *view, bool turns);
// And the last one of them (look_need.last) at least as large as F would have it, or half as large as it is
// without stepping back from `start`: something small, as a coin, may get a little smaller to be seen
// together with the others.
void look_need_last(const look *l, look_need *n, const look_view *start);
bool look_holds(const look *l, const look_need *n, const look_view *view);
// How much of what has to be seen is, from 0 to 1, to choose between views of which none shows all of it.
float look_worth(const look *l, const look_need *n, const look_view *view);
// From a view of which something may not hold to the nearest one of which it does: that one itself, or moved
// the shortest way, or straight to the thing, or further away. If it holds of none, to the best of them.
ses_pose look_nearest(const look *l, const look_need *n, const look_view *start);

#endif
