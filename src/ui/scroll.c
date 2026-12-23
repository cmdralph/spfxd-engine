// Scrolling: wheel and keys, scrollbars, a finger with momentum, and bringing a box into view. Offsets are
// doubles, so a list of ten million rows still moves by single pixels. The layout clamps them.
#include "ui/internal.h"

#define GLIDE_DRAG  3.5  // How quickly a glide slows down, per second.
#define GLIDE_STOP  8.0  // Points per second that no longer count as movement.
#define THUMB_LEAST 20.0 // Points, so that the thumb of a long list can still be caught.

double ui_scroll_max(const ui_node *node, int axis) {
  double most = node->content[axis] - node->size[axis];
  return most > 0.25 ? most : 0; // Less is rounding, not content.
}

static bool can_scroll(const ui_node *n, int axis, double by) {
  uint32_t flag = axis == UI_X ? SPFX_UI_SCROLL_X : SPFX_UI_SCROLL_Y;
  if (!(n->decl.box.flags & flag) || ui_inert(n) || by == 0) return false;
  return by < 0 ? n->scroll[axis] > 0 : n->scroll[axis] < ui_scroll_max(n, axis);
}

static ui_node *scroller(const ui_surface *s, ui_node *from, int axis, double by) {
  for (ui_node *n = from; n; n = n->parent ? ui_at(s, n->parent) : NULL)
    if (can_scroll(n, axis, by)) return n;
  return NULL;
}

static double move_by(ui_node *n, int axis, double by) { // How far it really went.
  double before = n->scroll[axis];
  n->scroll[axis] = BAS_MAX(BAS_MIN(before + by, ui_scroll_max(n, axis)), 0.0);
  return n->scroll[axis] - before;
}

bool ui_scroll_by(ui_surface *surface, ui_node *from, double dx, double dy) {
  double by[2] = {dx, dy};
  bool moved = false;
  for (int axis = 0; axis < 2; axis++) {
    ui_node *n = scroller(surface, from, axis, by[axis]);
    if (n && move_by(n, axis, by[axis]) != 0) moved = true;
  }
  return moved;
}

bool ui_scroll_to(ui_surface *surface, const ui_node *node) {
  double from[2] = {node->pos[UI_X], node->pos[UI_Y]};
  bool moved = false;
  for (uint32_t i = node->parent; i; i = ui_at(surface, i)->parent) {
    ui_node *n = ui_at(surface, i);
    for (int axis = 0; axis < 2; axis++) {
      if (!(n->decl.box.flags & (axis == UI_X ? SPFX_UI_SCROLL_X : SPFX_UI_SCROLL_Y))) continue;
      double top = n->pad[axis][0];
      if (axis == UI_Y) top = BAS_MAX(top, ui_sticky_cover(surface, node, n->index)); // Clear of headings.
      double before = from[axis] - (n->pos[axis] + top);
      double after = from[axis] + node->size[axis] - (n->pos[axis] + n->size[axis] - n->pad[axis][1]);
      double by = before < 0 ? before : after > 0 ? BAS_MIN(after, before) : 0;
      if (by == 0) continue;
      double went = move_by(n, axis, by);
      from[axis] -= went;
      if (went != 0) moved = true;
    }
  }
  return moved;
}

// ---- Scrollbars ----

bool ui_scrollbar(const spfx_ui *ui, const ui_node *node, int axis, spfx_rect *track, spfx_rect *thumb) {
  uint32_t flag = axis == UI_X ? SPFX_UI_SCROLL_X : SPFX_UI_SCROLL_Y;
  double most = ui_scroll_max(node, axis);
  if (!(node->decl.box.flags & flag) || most <= 0) return false;
  spfx_rect r = node->rect;
  float thick = spfx_ui_points(ui, SPFX_UI_N_SCROLLBAR);
  double length = (double)(axis == UI_X ? r.w : r.h);
  double part = BAS_MIN(BAS_MAX(length * node->size[axis] / node->content[axis], THUMB_LEAST), length);
  double at = (length - part) * BAS_MIN(node->scroll[axis] / most, 1.0);
  if (axis == UI_X) {
    *track = (spfx_rect){r.x, r.y + r.h - thick, r.w, thick};
    *thumb = (spfx_rect){r.x + (float)at, track->y, (float)part, thick};
  } else {
    *track = (spfx_rect){r.x + r.w - thick, r.y, thick, r.h};
    *thumb = (spfx_rect){track->x, r.y + (float)at, thick, (float)part};
  }
  return true;
}

void ui_bar_press(const spfx_ui *ui, ui_surface *surface, ui_node *node, int axis) {
  spfx_rect track, thumb;
  if (!ui_scrollbar(ui, node, axis, &track, &thumb)) return;
  surface->bar_node = node->id;
  surface->bar_axis = axis;
  float from_start = axis == UI_X ? surface->pointer.x - thumb.x : surface->pointer.y - thumb.y;
  // A press beside the thumb brings its middle there and holds it.
  surface->bar_grab =
      ui_contains(thumb, surface->pointer) ? from_start : (axis == UI_X ? thumb.w : thumb.h) / 2;
  ui_bar_drag(ui, surface);
}

void ui_bar_drag(const spfx_ui *ui, ui_surface *surface) {
  ui_node *n = ui_node_by_id(surface, surface->bar_node);
  int axis = surface->bar_axis;
  spfx_rect track, thumb;
  if (!n || !ui_scrollbar(ui, n, axis, &track, &thumb)) return;
  double free = (double)(axis == UI_X ? track.w - thumb.w : track.h - thumb.h);
  double at = (double)(axis == UI_X ? surface->pointer.x - track.x : surface->pointer.y - track.y) -
              (double)surface->bar_grab;
  if (free > 0) n->scroll[axis] = BAS_MAX(BAS_MIN(at / free, 1.0), 0.0) * ui_scroll_max(n, axis);
}

// ---- A finger ----

bool ui_pan_begin(const spfx_ui *ui, ui_surface *surface, ui_node *from, spfx_vec2 moved) {
  int axis = fabsf(moved.x) > fabsf(moved.y) ? UI_X : UI_Y;
  ui_node *n = scroller(surface, from, axis, -(double)(axis == UI_X ? moved.x : moved.y));
  if (!n) return false;
  surface->pan_node = n->id;
  surface->panning = true;
  surface->gliding = false;
  surface->pan_speed = surface->pan_moved = (spfx_vec2){0};
  surface->pan_ns = ui->now_ns;
  return true;
}

static spfx_vec2 pan(ui_surface *surface, double dx, double dy) {
  ui_node *n = ui_node_by_id(surface, surface->pan_node);
  if (!n || ui_inert(n)) return (spfx_vec2){0};
  uint32_t flags = n->decl.box.flags;
  return (spfx_vec2){flags & SPFX_UI_SCROLL_X ? (float)move_by(n, UI_X, dx) : 0,
                     flags & SPFX_UI_SCROLL_Y ? (float)move_by(n, UI_Y, dy) : 0};
}

void ui_pan_move(ui_surface *surface, spfx_vec2 delta) {
  spfx_vec2 went = pan(surface, -(double)delta.x, -(double)delta.y);
  surface->pan_moved.x += went.x;
  surface->pan_moved.y += went.y;
}

void ui_pan_end(ui_surface *surface) {
  double speed = hypot((double)surface->pan_speed.x, (double)surface->pan_speed.y);
  surface->gliding = surface->panning && speed > GLIDE_STOP;
  surface->panning = false;
}

void ui_pan_step(const spfx_ui *ui, ui_surface *surface) {
  if (!surface->panning && !surface->gliding) return;
  double gone = ui->now_ns > surface->pan_ns ? (double)(ui->now_ns - surface->pan_ns) / 1e9 : 0;
  surface->pan_ns = ui->now_ns;
  if (gone <= 0) return;
  spfx_vec2 *speed = &surface->pan_speed;
  if (surface->panning) {
    // An average over the last few hundredths of a second: a finger that rests before it lifts throws
    // nothing.
    float fresh = (float)(1 - exp(-gone / 0.04));
    speed->x += ((float)((double)surface->pan_moved.x / gone) - speed->x) * fresh;
    speed->y += ((float)((double)surface->pan_moved.y / gone) - speed->y) * fresh;
    surface->pan_moved = (spfx_vec2){0};
    return;
  }
  gone = BAS_MIN(gone, 0.05); // After a pause, go on from here rather than jump.
  spfx_vec2 went = pan(surface, (double)speed->x * gone, (double)speed->y * gone);
  float slower = (float)exp(-gone * GLIDE_DRAG);
  *speed = (spfx_vec2){went.x == 0 ? 0 : speed->x * slower, went.y == 0 ? 0 : speed->y * slower};
  if (ui->scheme->prefs.reduced_motion || hypot((double)speed->x, (double)speed->y) < GLIDE_STOP)
    surface->gliding = false;
}
