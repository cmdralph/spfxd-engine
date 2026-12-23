// How the editor looks and answers. It shows a session (session/session.h) in one of three arrangements and
// turns what a person does into calls on it.
//
// The three are different ideas of how work flows, not colours: docs/design/directions.md. They share the
// session, the components in this folder and every shortcut, so one can be exchanged for another at any
// moment.
#ifndef LOOK_LOOK_H
#define LOOK_LOOK_H

#include "session/session.h"

typedef enum look_way { LOOK_CANVAS = 0, LOOK_BENCH, LOOK_PAGES, LOOK_WAYS } look_way;
typedef enum look_shade { LOOK_AS_SYSTEM = 0, LOOK_LIGHT, LOOK_DARK } look_shade;

typedef struct look look;

// What a person arranged by hand, to be there again the next time. Lengths are points, and 0 is as it comes.
// It may come from a damaged file: whatever makes no sense is taken as 0.
typedef struct look_kept {
  look_way way;
  look_shade shade;
  float side[LOOK_WAYS][2]; // Widths and heights that a divider changes.
  float strip;              // Height of the open list of problems.
  bool card_moved;          // The card of Canvas was put somewhere,
  spfx_vec2 card_at;        // and this is where.
  bool outline_pinned;      // Canvas: they are kept at the side.
  bool card_pinned;
} look_kept;

typedef struct look_desc {
  ses_session *session;
  const look_kept *kept; // Copied, but for `way` and `shade`, which are below. NULL: nothing.
  look_way way;
  look_shade shade;
  float zoom; // Of everything but the scene. 0 is 1.
} look_desc;

// "canvas", "bench" or "pages". False for anything else.
bool look_way_named(const char *name, look_way *out);

// Never NULL. The session must outlive it.
look *look_create(const look_desc *desc);
// Call after the app is gone and before ses_close.
void look_destroy(look *l);
// Call from the app's start, after ses_attach. False, reported, if there is nothing to draw with.
bool look_start(look *l, spfx_app *app);
// Call for every event the app reports.
void look_event(look *l, const spfx_event *event);
// Call once per frame. It updates the session, queues the scene for drawing and asks for the next frame if
// something moves.
void look_frame(look *l, float dt);

void look_set_way(look *l, look_way way);
look_way look_get_way(const look *l);
// What to give look_create the next time.
void look_get_kept(const look *l, look_kept *out);
void look_set_shade(look *l, look_shade shade);

// ---- Kept between two starts (kept.c) ----

// What a text of `key = value` lines holds. Damaged lines and unknown keys are skipped, and what no line
// gives is as it comes. False if no line was understood.
bool look_kept_read(const char *text, look_kept *out);
// Writes that text, cut to capacity - 1 bytes and ending in a NUL, and returns its whole length. A length
// that is no number has no line.
size_t look_kept_write(const look_kept *kept, char *out, size_t capacity);
// The window's size in points, kept in the same text. False, with nothing changed, unless both sides are
// there and are a size a window can have.
bool look_window_read(const char *text, int *width, int *height);
// Its lines, to follow the ones above, written in the same way. Nothing for a size that is not usable.
size_t look_window_write(int width, int height, char *out, size_t capacity);

#endif
