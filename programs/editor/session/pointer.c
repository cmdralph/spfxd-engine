// The pointer in the viewport: selecting, dragging, rectangles, and moving the camera by hand.
#include "internal.h"

#include <spfx/input.h>

// How steeply one has to look onto the ground at a place, as the sine of the angle, for a drag to follow it.
// Flatter, it is seen edge on: a pixel is miles there, and a thing would leap to the eye or from it.
#define FLATTEST 0.1f

static bool from_above(const ses_lens *lens, spfx_vec3 place) {
  return lens->position.y - place.y > FLATTEST * spfx_vec3_distance(lens->position, place);
}

static float distance(spfx_vec2 a, spfx_vec2 b) {
  return spfx_vec2_length(spfx_vec2_sub(a, b));
}

static bool finite2(spfx_vec2 v) {
  return isfinite(v.x) && isfinite(v.y);
}

static spfx_vec3 axis_of(ses_grab grab) {
  return SPFX_VEC3(grab == SES_GRAB_AXIS_X, grab == SES_GRAB_AXIS_Y, grab == SES_GRAB_AXIS_Z);
}

static bool is_axis(ses_grab grab) {
  return grab == SES_GRAB_AXIS_X || grab == SES_GRAB_AXIS_Y || grab == SES_GRAB_AXIS_Z;
}

// What an entity is seen through: 2D layers have a view of their own.
static ses_lens lens_for(ses_session *ses, bool layer) {
  ses_lens lens = ses_lens_now(ses);
  return layer ? ses_lens_of_layers(&lens) : lens;
}

static bool in_layer(ses_session *ses, spfx_entity entity) {
  ses_lens lens = ses_lens_now(ses);
  ses_body body;
  spfx_world *world = ses_world(ses);
  if (!world || !spfx_alive(world, entity)) return false;
  ses_body_as_on(ses, world, entity, &lens, &body);
  return body.layer;
}

// ---- Handles ----

void ses_view_show_axes(ses_session *ses, bool on) {
  ses->view.axes = on;
}

// The one of the selected things that the handles stand at: the last that has a place.
static ses_item handled(const ses_session *ses) {
  size_t count;
  ses_item *items = ses_chosen(ses, &count);
  while (count--)
    if (!ses_nowhere(ses, items[count])) return items[count];
  return (ses_item){0};
}

bool ses_view_axes(ses_session *ses, spfx_vec2 *origin, spfx_vec2 ends[3]) {
  if (!ses->view.axes || ses_playing(ses) || !ses->edit) return false;
  spfx_entity entity = handled(ses).entity;
  if (!entity.id) return false;
  spfx_vec3 at = spfx_world_position(ses->edit, entity);
  ses_lens lens = lens_for(ses, in_layer(ses, entity));
  if (!ses_lens_to_pixel(&lens, at, origin)) return false;
  float length = ses->view.feel.axis_length * ses->view.scale / ses_lens_scale(&lens, at);
  for (int i = 0; i < 3; i++) {
    spfx_vec3 end = spfx_vec3_add(at, spfx_vec3_scale(axis_of((ses_grab)(SES_GRAB_AXIS_X + i)), length));
    if (!ses_lens_to_pixel(&lens, end, &ends[i])) ends[i] = *origin;
  }
  return true;
}

static ses_grab axis_at(ses_session *ses, spfx_vec2 pixel) {
  spfx_vec2 origin, ends[3];
  if (!ses_view_axes(ses, &origin, ends)) return SES_GRAB_NONE;
  float reach = ses->view.feel.axis_reach * ses->view.scale, best = reach;
  ses_grab grab = SES_GRAB_NONE;
  for (int i = 0; i < 3; i++) {
    spfx_vec2 along = spfx_vec2_sub(ends[i], origin), to = spfx_vec2_sub(pixel, origin);
    float length = spfx_vec2_length(along);
    // Close to the middle all three meet, and the thing itself is what is meant.
    if (length < reach * 3) continue;
    float t = spfx_vec2_dot(to, along) / length;
    if (t < reach * 2 || t > length + reach) continue;
    float off = distance(pixel, spfx_vec2_add(origin, spfx_vec2_scale(along, spfx_min(t, length) / length)));
    if (off > best) continue;
    best = off;
    grab = (ses_grab)(SES_GRAB_AXIS_X + i);
  }
  return grab;
}

// How far along a handle's line the place nearest to the pointer is. False when looking straight along it,
// and beyond where the line vanishes, because what is nearest there lies behind the eye.
static bool along_axis(const ses_lens *lens, spfx_vec2 pixel, spfx_vec3 at, spfx_vec3 axis, float *out) {
  spfx_vec3 origin, direction;
  ses_lens_ray(lens, pixel, &origin, &direction);
  spfx_vec3 w = spfx_vec3_sub(at, origin);
  float b = spfx_vec3_dot(axis, direction), apart = 1 - b * b;
  if (apart < 1e-3f) return false;
  *out = (b * spfx_vec3_dot(direction, w) - spfx_vec3_dot(axis, w)) / apart;
  return isfinite(*out) && (lens->flat || spfx_vec3_dot(direction, w) + b * *out > 0);
}

// Near where a line or the ground vanishes, a pixel is miles long. What is dragged waits there rather than
// leave for where nobody can see it. What was taken further off than that may still go as far again.
static bool in_sight(const ses_session *ses, const ses_lens *lens, spfx_vec3 to, spfx_vec3 from) {
  if (lens->flat) return true;
  float deep = spfx_vec3_dot(spfx_vec3_sub(to, lens->position), lens->forward);
  float was = spfx_vec3_dot(spfx_vec3_sub(from, lens->position), lens->forward);
  return deep > 0 && deep <= spfx_max(ses->view.pose.distance * SES_FARTHEST, 2 * was);
}

// ---- Dragging ----

// Moves those that can be moved to the front of `items`, and returns how many they are.
static size_t collect_dragged(ses_session *ses, ses_item *items, size_t count) {
  ses->held.things.count = 0;
  for (size_t i = 0; i < count; i++) {
    if (ses_nowhere(ses, items[i])) continue;
    spfx_entity parent = spfx_parent(ses->edit, items[i].entity);
    ses_dragged thing = {.object = items[i].id,
                         .local = spfx_transform_get(ses->edit, items[i].entity)->position,
                         .to_local = spfx_mat4_identity(),
                         .size = 1};
    if (parent.id) {
      spfx_mat4 m = spfx_world_matrix(ses->edit, parent);
      // A parent flattened to nothing hides its children, and no position would move them.
      if (!spfx_mat4_inverse(&m, &thing.to_local)) continue;
      thing.size = ses_longest_side(&m);
    }
    items[ses->held.things.count] = items[i];
    SES_PUSH(ses->allocator, &ses->held.things, thing);
  }
  return ses->held.things.count;
}

// Moves everything collected by a vector in the world.
static bool move_dragged(ses_session *ses, spfx_vec3 by, float precision) {
  bool good = true;
  for (size_t i = 0; good && i < ses->held.things.count; i++) {
    const ses_dragged *thing = &ses->held.things.items[i];
    spfx_vec3 d = spfx_mat4_transform_vector(&thing->to_local, by);
    float unit = precision / spfx_max(thing->size, 1e-6f), least = unit * 1e-3f;
    spfx_vec3 to = ses_tidy(spfx_vec3_add(thing->local, d), unit);
    // What isn't moved keeps the exact number somebody gave it.
    if (fabsf(d.x) <= least) to.x = thing->local.x;
    if (fabsf(d.y) <= least) to.y = thing->local.y;
    if (fabsf(d.z) <= least) to.z = thing->local.z;
    good = ses_set_vec3(ses, thing->object, "transform.position", to);
  }
  return good;
}

static bool begin_drag(ses_session *ses) {
  ses_held *held = &ses->held;
  size_t count;
  ses_item *items = ses_chosen_tops(ses, &count);
  count = collect_dragged(ses, items, count);
  if (!count || !spfx_doc_begin(ses->store, ses_text(ses->frame, "Move %s", ses_call_all(ses, items, count))))
    return false;
  held->hold = SES_HOLD_MOVE;
  if (!is_axis(held->grab)) held->grab = SES_GRAB_ITEM_MOVE;
  return true;
}

// Back where everything began is no step, so that undo never does nothing.
void ses_finish_drag(ses_session *ses) {
  bool moved = false;
  for (size_t i = 0; i < ses->held.things.count; i++) {
    const ses_dragged *thing = &ses->held.things.items[i];
    spfx_entity entity = spfx_find_stable(ses->edit, ses_stable(ses, thing->object));
    const spfx_transform *now = entity.id ? spfx_transform_get(ses->edit, entity) : NULL;
    moved = moved || !now || now->position.x != thing->local.x || now->position.y != thing->local.y ||
            now->position.z != thing->local.z;
  }
  if (moved)
    ses_finish(ses);
  else
    spfx_doc_cancel(ses->store);
}

static void to_grid(float *by, float from, float snap) {
  *by = roundf((from + *by) / snap) * snap - from;
}

static void drag(ses_session *ses, const ses_pointer *pointer) {
  ses_held *held = &ses->held;
  ses_lens lens = lens_for(ses, held->layer);
  bool flat = ses->view.mode == SES_VIEW_2D || held->layer, ground = !flat && held->normal.y == 1;
  bool axis = is_axis(held->grab);
  spfx_vec3 by = {0};
  if (axis) {
    spfx_vec3 line = axis_of(held->grab);
    float t;
    if (!along_axis(&lens, pointer->position, held->origin, line, &t)) return;
    by = spfx_vec3_scale(line, t - held->along);
    spfx_vec3 from = spfx_vec3_add(held->origin, spfx_vec3_scale(line, held->along));
    if (!in_sight(ses, &lens, spfx_vec3_add(from, by), from)) return;
  } else {
    spfx_vec3 now;
    // Above the horizon there is no ground under the pointer, so the thing waits where it was.
    spfx_vec2 at = spfx_vec2_sub(pointer->position, held->off);
    if (!ses_lens_on_plane(&lens, at, held->anchor, held->normal, &now)) return;
    if (!in_sight(ses, &lens, now, held->anchor)) return;
    by = spfx_vec3_sub(now, held->anchor);
    if (flat) by.z = 0;
    if (ground) by.y = 0;
    if (pointer->shift) { // Only the direction it went furthest.
      float x = fabsf(by.x), y = fabsf(by.y), z = fabsf(by.z);
      if (x >= y && x >= z)
        by.y = by.z = 0;
      else if (y >= z)
        by.x = by.z = 0;
      else
        by.x = by.y = 0;
    }
  }
  const ses_view *v = &ses->view;
  float snap = pointer->command ? (v->snap > 0 ? 0 : v->last_snap) : v->snap;
  float precision = 0.1f / ses_lens_scale(&lens, held->origin); // A tenth of a pixel.
  if (snap > 0) {
    // Along a plane, both directions go to the grid, also the one the pointer hardly moved in.
    bool plane = !axis && !pointer->shift && (flat || ground);
    precision = snap * 1e-4f;
    if (plane || by.x != 0) to_grid(&by.x, held->origin.x, snap);
    if ((plane && flat) || by.y != 0) to_grid(&by.y, held->origin.y, snap);
    if ((plane && ground) || by.z != 0) to_grid(&by.z, held->origin.z, snap);
  }
  if (move_dragged(ses, by, precision)) return;
  spfx_doc_cancel(ses->store);
  held->hold = SES_HOLD_NONE;
  held->grab = SES_GRAB_NONE;
}

// ---- Rectangles ----

static spfx_rect box_now(const ses_held *held) {
  float x = spfx_min(held->start.x, held->last.x), y = spfx_min(held->start.y, held->last.y);
  return (spfx_rect){x, y, fabsf(held->start.x - held->last.x), fabsf(held->start.y - held->last.y)};
}

typedef struct extent {
  float least, most;
} extent;

// How far four corners reach to either side of a line.
static extent beside(const spfx_vec2 corners[4], spfx_vec2 a, spfx_vec2 out) {
  extent e = {INFINITY, -INFINITY};
  for (int k = 0; k < 4; k++) {
    float t = spfx_vec2_dot(spfx_vec2_sub(corners[k], a), out);
    e.least = spfx_min(e.least, t);
    e.most = spfx_max(e.most, t);
  }
  return e;
}

// Whether a rectangle touches a shape with four corners, which may be turned, or with `whole` lies in it.
static bool meets(spfx_rect r, const ses_outline_shape *shape, bool whole) {
  spfx_rect b = shape->bounds;
  if (b.x > r.x + r.w || r.x > b.x + b.w || b.y > r.y + r.h || r.y > b.y + b.h) return false;
  const spfx_vec2 rect[4] = {{r.x, r.y}, {r.x + r.w, r.y}, {r.x + r.w, r.y + r.h}, {r.x, r.y + r.h}};
  for (int i = 0; i < 4; i++) { // They are apart if the line along any side of the shape separates them.
    spfx_vec2 a = shape->corner[i], side = spfx_vec2_sub(shape->corner[(i + 1) & 3], a);
    spfx_vec2 out = {side.y, -side.x};
    extent theirs = beside(rect, a, out), own = beside(shape->corner, a, out);
    if (theirs.least > own.most || theirs.most < own.least) return false;
    if (whole && (theirs.least < own.least || theirs.most > own.most)) return false;
  }
  return true;
}

// A backdrop: it fills the viewport, so without this rule there would be no empty space to press.
static bool is_backdrop(const ses_session *ses, const ses_outline_shape *shape) {
  return meets(ses->view.rect, shape, true);
}

static void restore_selection(ses_session *ses) {
  ses->selection.count = 0;
  for (size_t i = 0; i < ses->held.before.count; i++)
    SES_PUSH(ses->allocator, &ses->selection, ses->held.before.items[i]);
}

static void box_below(ses_session *ses, spfx_entity entity, const ses_lens *lens, spfx_rect box) {
  for (; entity.id; entity = spfx_next_sibling(ses->edit, entity)) {
    if (entity.id == ses->view.camera.id) continue;
    ses_body body;
    ses_outline_shape shape;
    bool shows = false;
    if (ses_seen_inside(ses, ses->edit, entity)) // It has no icon: what is seen of it is what is in it.
      shows = ses_shape(ses, entity, lens, &shape);
    else if (ses_marked(ses, ses->edit, entity, &body) ||
             (ses_body_of(ses, ses->edit, entity, lens, &body) && body.axes))
      shows = ses_body_shape(ses, &body, lens, &shape);
    if (shows && meets(box, &shape, false)) {
      spfx_rect b = shape.bounds;
      bool inside = b.x >= box.x && b.y >= box.y && b.x + b.w <= box.x + box.w && b.y + b.h <= box.y + box.h;
      if (inside || !is_backdrop(ses, &shape))
        ses_select_item(ses, ses_item_of(ses, entity), ses->held.toggle ? SES_SELECT_TOGGLE : SES_SELECT_ADD);
    }
    box_below(ses, spfx_first_child(ses->edit, entity), lens, box);
  }
}

// It is one choice, and only once it is let go. One that is to add something and catches nothing is none.
static void select_box(ses_session *ses, bool ended) {
  const uint32_t times = ses->selected_times;
  const bool adds = ses->held.add || ses->held.toggle;
  if (adds)
    restore_selection(ses);
  else
    ses->selection.count = 0;
  ses_lens lens = ses_lens_now(ses);
  box_below(ses, spfx_first_child(ses->edit, (spfx_entity){0}), &lens, box_now(&ses->held));
  const bool any = ses->selected_times != times;
  ses->selected_times = times + (ended && (any || !adds) ? 1 : 0);
}

bool ses_view_box(const ses_session *ses, spfx_rect *out) {
  if (!ses->edit || ses->held.hold != SES_HOLD_BOX || !ses->held.far) return false;
  if (out) *out = box_now(&ses->held);
  return true;
}

// ---- The pointer ----

static void let_go(ses_held *held) {
  held->hold = SES_HOLD_NONE;
  held->grab = SES_GRAB_NONE;
}

// The scene's file can go while a button is down, and what was held is gone with it. Never in the middle of a
// move: the project takes nothing in while a step is open.
static void drop_if_gone(ses_session *ses) {
  if (!ses->edit) let_go(&ses->held);
}

static void look(ses_session *ses, ses_grab grab) {
  ses->held.hold = SES_HOLD_LOOK;
  ses->held.grab = grab;
  ses->held.far = true; // It is no click that could turn into something else.
  // The right button may only ask for a menu, so nothing happens before it moves.
  ses->held.still = ses->held.button == SPFX_BUTTON_RIGHT;
  if (ses->held.still) return;
  ses_camera_stop(ses);
  if (grab == SES_GRAB_ORBIT) ses_camera_orbit_begin(ses);
}

static void press_axis(ses_session *ses, const ses_pointer *p, ses_grab axis) {
  ses_held *held = &ses->held;
  held->item = handled(ses);
  held->origin = spfx_world_position(ses->edit, held->item.entity);
  held->layer = in_layer(ses, held->item.entity);
  ses_lens lens = lens_for(ses, held->layer);
  if (!along_axis(&lens, p->position, held->origin, axis_of(axis), &held->along)) return;
  held->grab = axis;
  held->hold = SES_HOLD_PRESS;
}

static void press_empty(ses_session *ses, ses_item backdrop) {
  ses_held *held = &ses->held;
  bool pan = ses->view.feel.empty_pans && !held->add;
  held->empty = true;
  held->item = backdrop;
  held->hold = pan ? SES_HOLD_LOOK : SES_HOLD_BOX;
  held->grab = pan ? SES_GRAB_PAN : SES_GRAB_BOX;
  held->before.count = 0;
  for (size_t i = 0; i < ses->selection.count; i++)
    SES_PUSH(ses->allocator, &held->before, ses->selection.items[i]);
}

static void press_item(ses_session *ses, ses_item item, spfx_vec3 point, spfx_vec2 pixel) {
  ses_held *held = &ses->held;
  if (ses_selected(ses, item) && !held->add)
    held->on_click = true; // The whole selection can be dragged from any of its parts.
  else
    ses_select_item(ses, item, held->add || held->toggle ? SES_SELECT_ADD : SES_SELECT_ONLY);
  held->hold = SES_HOLD_PRESS;
  held->grab = SES_GRAB_ITEM;
  held->item = item;
  held->anchor = point;
  held->off = SPFX_VEC2(0, 0);
  held->origin = spfx_world_position(ses->edit, item.entity);
  held->layer = in_layer(ses, item.entity);
  held->normal = lens_for(ses, held->layer).forward;
  // A mark is a picture of a size of its own around its thing's place: what is taken is that place, at a
  // distance from the pointer, so that nothing jumps there.
  ses_body body;
  bool by_place = ses_marked(ses, ses->edit, item.entity, &body);
  ses_lens lens = lens_for(ses, held->layer);
  // Seen from above, things keep to the ground: on the plane of the screen they would float off it unnoticed.
  float down = asinf(spfx_clamp(-held->normal.y, -1, 1)) * SPFX_RAD_TO_DEG;
  if (ses->view.mode == SES_VIEW_3D && !held->layer && down > ses->view.feel.ground_pitch) {
    bool there = from_above(&lens, point);
    // Something tall may be taken as high as the eye. Its own place, at its foot, still keeps to the ground,
    // unless that lies behind the eye, where no pointer can have hold of it.
    spfx_vec2 foot;
    if (!there && from_above(&lens, held->origin) && ses_lens_to_pixel(&lens, held->origin, &foot))
      there = by_place = true, held->anchor = held->origin;
    if (there) held->normal = SPFX_VEC3(0, 1, 0);
  }
  spfx_vec2 middle;
  if (by_place && ses_lens_to_pixel(&lens, held->anchor, &middle)) held->off = spfx_vec2_sub(pixel, middle);
}

void ses_view_press(ses_session *ses, const ses_pointer *p) {
  ses_held *held = &ses->held;
  // A second button during a drag does nothing, so that it can't end it by accident.
  if (held->hold != SES_HOLD_NONE || !finite2(p->position) || !ses->edit) return;
  ses_settle(ses);
  held->button = p->button;
  held->start = held->last = p->position;
  held->far = held->on_click = held->empty = false;
  held->add = p->shift;
  held->toggle = p->command && !p->shift;
  held->item = (ses_item){0};
  held->still = false;
  // The person has begun to work, which the right button alone doesn't say.
  if (ses->view.looked && p->button != SPFX_BUTTON_RIGHT) ses->view.shown = true;
  bool left = p->button == SPFX_BUTTON_LEFT, solid = ses->view.mode == SES_VIEW_3D;
  spfx_vec3 point;
  ses_item item;
  if (ses_playing(ses)) {
    if (!left) return;
    item = ses_item_of(ses, ses_pick(ses, p->position, &point));
    if (item.entity.id)
      ses_select_item(ses, item,
                      held->add      ? SES_SELECT_ADD
                      : held->toggle ? SES_SELECT_TOGGLE
                                     : SES_SELECT_ONLY);
    else if (!held->add && !held->toggle)
      ses_select_none(ses);
    return;
  }
  if (p->button == SPFX_BUTTON_MIDDLE || (left && p->space)) {
    look(ses, SES_GRAB_PAN);
    return;
  }
  if (p->button == SPFX_BUTTON_RIGHT || (left && p->alt && solid)) {
    look(ses, solid ? SES_GRAB_ORBIT : SES_GRAB_PAN);
    return;
  }
  if (!left) return;
  ses_grab axis = axis_at(ses, p->position);
  if (axis != SES_GRAB_NONE) {
    press_axis(ses, p, axis);
    return;
  }
  item = ses_item_of(ses, ses_pick(ses, p->position, &point));
  ses_lens lens = ses_lens_now(ses);
  ses_outline_shape shape;
  ses_body body;
  // A mark is small whatever lies inside its thing, so it is never a backdrop.
  if (!item.entity.id || (!ses_selected(ses, item) && !ses_marked(ses, ses->edit, item.entity, &body) &&
                          ses_shape(ses, item.entity, &lens, &shape) && is_backdrop(ses, &shape)))
    press_empty(ses, item);
  else
    press_item(ses, item, point, p->position);
}

static ses_grab hover(ses_session *ses, spfx_vec2 pixel) {
  ses_grab axis = axis_at(ses, pixel);
  ses->hovered = axis == SES_GRAB_NONE ? ses_item_of(ses, ses_pick(ses, pixel, NULL)) : (ses_item){0};
  if (axis != SES_GRAB_NONE) return axis;
  if (!ses->hovered.entity.id) return SES_GRAB_NONE;
  return !ses_playing(ses) && ses_selected(ses, ses->hovered) ? SES_GRAB_ITEM_MOVE : SES_GRAB_ITEM;
}

ses_grab ses_view_move(ses_session *ses, const ses_pointer *p) {
  ses_held *held = &ses->held;
  drop_if_gone(ses);
  if (!finite2(p->position)) return held->grab;
  if (held->hold == SES_HOLD_NONE) return hover(ses, p->position);
  spfx_vec2 by = spfx_vec2_sub(p->position, held->last);
  held->last = p->position;
  if (!held->far) {
    held->far = distance(p->position, held->start) > ses->view.feel.drag_start * ses->view.scale;
    if (!held->far) return held->grab;
    by = spfx_vec2_sub(p->position, held->start); // Catch up with the pointer.
    if (held->hold == SES_HOLD_PRESS && !begin_drag(ses)) {
      let_go(held);
      return SES_GRAB_NONE;
    }
    if (held->hold == SES_HOLD_LOOK) ses_camera_stop(ses);
  }
  switch (held->hold) {
  case SES_HOLD_LOOK:
    if (held->still) {
      if (by.x == 0 && by.y == 0) break;
      held->still = false;
      ses_camera_stop(ses);
      if (held->grab == SES_GRAB_ORBIT) ses_camera_orbit_begin(ses);
    }
    if (held->grab == SES_GRAB_ORBIT)
      ses_camera_orbit(ses, by);
    else
      ses_camera_pan(ses, by);
    break;
  case SES_HOLD_MOVE: drag(ses, p); break;
  case SES_HOLD_BOX:
    if (ses->view.feel.box_live) select_box(ses, false);
    break;
  default: break;
  }
  return held->grab;
}

void ses_finish_box(ses_session *ses) {
  if (ses->edit && ses->held.far) select_box(ses, true);
}

void ses_view_release(ses_session *ses, const ses_pointer *p) {
  ses_held *held = &ses->held;
  drop_if_gone(ses);
  if (held->hold == SES_HOLD_NONE || p->button != held->button) return;
  if (p->position.x != held->last.x || p->position.y != held->last.y) ses_view_move(ses, p);
  ses_hold hold = held->hold;
  let_go(held);
  if (hold == SES_HOLD_MOVE) {
    ses_finish_drag(ses);
  } else if (held->far) {
    if (hold == SES_HOLD_BOX) ses_finish_box(ses);
  } else if (held->on_click || (held->empty && held->item.id.value)) {
    ses_select_item(ses, held->item,
                    held->toggle ? SES_SELECT_TOGGLE
                    : held->add  ? SES_SELECT_ADD
                                 : SES_SELECT_ONLY);
  } else if (held->empty && !held->add && !held->toggle) {
    ses_select_none(ses);
  }
}

void ses_view_let_go(ses_session *ses) {
  ses_settle(ses);
}

bool ses_view_cancel(ses_session *ses) {
  ses_hold hold = ses->held.hold;
  if (hold == SES_HOLD_NONE) return false;
  let_go(&ses->held);
  if (hold == SES_HOLD_MOVE) spfx_doc_cancel(ses->store);
  if (hold == SES_HOLD_BOX && ses->edit) restore_selection(ses);
  return true;
}

// ---- Arrow keys ----

// The direction along the ground closest to another one.
static spfx_vec3 nearest_on_ground(spfx_vec3 v) {
  if (fabsf(v.x) >= fabsf(v.z)) return SPFX_VEC3(v.x < 0 ? -1.0f : 1.0f, 0, 0);
  return SPFX_VEC3(0, 0, v.z < 0 ? -1.0f : 1.0f);
}

void ses_view_nudge(ses_session *ses, int x, int y, bool ten) {
  if (!ses_can_edit(ses) || !ses->edit || (!x && !y)) return;
  size_t count;
  ses_item *items = ses_chosen_tops(ses, &count);
  count = collect_dragged(ses, items, count);
  if (!count) return;
  ses_lens lens = ses_lens_edit(ses);
  float step = (ses->view.snap > 0 ? ses->view.snap : 1 / ses->pixels_per_unit) * (ten ? 10.0f : 1.0f);
  spfx_vec3 right = {1, 0, 0}, up = {0, 1, 0};
  if (ses->view.mode == SES_VIEW_3D) { // Away from the eye.
    right = nearest_on_ground(lens.right);
    up = spfx_vec3_cross(SPFX_VEC3(0, 1, 0), right);
  }
  spfx_vec3 by = spfx_vec3_add(spfx_vec3_scale(right, (float)x * step), spfx_vec3_scale(up, (float)y * step));
  if (!spfx_doc_begin(ses->store, ses_text(ses->frame, "Move %s", ses_call_all(ses, items, count)))) return;
  // Presses in quick succession are one step, as long as the same things are selected.
  uint64_t key = count;
  for (size_t i = 0; i < count; i++) key = (key * 0x100000001b3u) ^ items[i].id.value;
  spfx_doc_merge_key(ses->store, ses_text(ses->frame, "nudge:%llx", (unsigned long long)key));
  if (move_dragged(ses, by, step * 1e-4f))
    ses_finish_drag(ses);
  else
    spfx_doc_cancel(ses->store);
}
