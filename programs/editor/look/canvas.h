// What the files of Canvas (canvas*.c) share: its lengths, and the room its floating panels have.
#ifndef LOOK_CANVAS_H
#define LOOK_CANVAS_H

#include "look/parts.h"

#define CANVAS_MARGIN    16.0f // Around everything that floats.
#define CANVAS_PILL_H    40.0f
#define CANVAS_GAP       8.0f // Between the pill and what stands above or below it.
#define CANVAS_CARD_W    304.0f
#define CANVAS_OUTLINE_W 264.0f
#define CANVAS_HEAD_H    32.0f // The first row of every panel, so that all stand at one height.
#define CANVAS_AWAY      8.0f  // How far a panel moves while it fades in.

// The part of the window that no pinned panel takes, in points, once nothing slides any more. Everything that
// floats is placed in it.
static inline spfx_rect canvas_room(const look *l) {
  const look_sides *s = &l->sides;
  return (spfx_rect){s->left, 0, s->wide - s->left - s->right, s->high};
}

// How much of its left edge the open outline takes, however few rows it shows. 0: it is closed or pinned.
static inline float canvas_left(const look *l) {
  return l->way == LOOK_CANVAS && l->outline_open && l->sides.left <= 0 ? 2 * CANVAS_MARGIN + CANVAS_OUTLINE_W
                                                                        : 0;
}

static inline float canvas_clamp(float v, float lo, float hi) {
  return v > hi && hi >= lo ? hi : v < lo ? lo : v;
}

// A floating panel. Its offset is from the upper left corner of the window.
spfx_ui_box canvas_float(look *l, const char *id, const char *label, float width);
// The same at the lower edge, `up` points above it, in the middle of what the pinned panels leave.
spfx_ui_box canvas_bar(look *l, const char *id, const char *label, float width, float up);
// "Keep at the side", or "Let it float again".
void canvas_pin(look *l, look_do what, bool pinned);

void canvas_signs(
    look *l); // Of problems, at their things. Right after the scene, so that panels lie over them.
void canvas_card(look *l);
// Whether the values of what is chosen are on the screen.
bool canvas_card_shows(const look *l);
bool canvas_scene_fits(const look *l); // Whether the scene has the size that this build gives it.
void canvas_pill(look *l);
void canvas_changes(look *l);
void canvas_trouble(look *l);

#endif
