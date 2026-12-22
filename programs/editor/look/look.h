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

typedef struct look_desc {
  ses_session *session;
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
void look_set_shade(look *l, look_shade shade);

#endif
