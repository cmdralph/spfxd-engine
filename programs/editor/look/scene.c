// The scene's part of the window: what the pointer does there, and the lines drawn over it. The box itself is
// a hole that lets the pointer through, so that a running game gets it and the editor sees the rest.
#include "look/parts.h"

#define DOUBLE_CLICK_S 0.4
#define NOTCH_PT       48.0f // One click of a mouse wheel.
#define FINGER_PT      10.0f // A trackpad's distances arrive as tenths.

static float pixels_per_point(const look *l) {
  float scale = spfx_get_window(l->app).scale;
  return (scale > 0 ? scale : 1) * l->zoom;
}

spfx_rect look_scene_pixels(const look *l) {
  float k = pixels_per_point(l);
  return (spfx_rect){l->scene.x * k, l->scene.y * k, l->scene.w * k, l->scene.h * k};
}

// ---- The pointer ----

static bool held(const look *l, spfx_key left, spfx_key right) {
  return spfx_key_held(l->app, left) || spfx_key_held(l->app, right);
}

static ses_pointer pointer_at(const look *l, spfx_vec2 position, int button) {
#ifdef __APPLE__
  bool command = held(l, SPFX_KEY_LEFT_SUPER, SPFX_KEY_RIGHT_SUPER);
#else
  bool command = held(l, SPFX_KEY_LEFT_CTRL, SPFX_KEY_RIGHT_CTRL);
#endif
  return (ses_pointer){.position = position,
                       .button = button,
                       .shift = held(l, SPFX_KEY_LEFT_SHIFT, SPFX_KEY_RIGHT_SHIFT),
                       .command = command,
                       .alt = held(l, SPFX_KEY_LEFT_ALT, SPFX_KEY_RIGHT_ALT),
                       .space = spfx_key_held(l->app, SPFX_KEY_SPACE),
                       .clicks = l->clicks};
}

static bool inside(const look *l, spfx_vec2 p) {
  spfx_rect r = look_scene_pixels(l);
  return p.x >= r.x && p.y >= r.y && p.x < r.x + r.w && p.y < r.y + r.h;
}

static void press(look *l, const spfx_event *event) {
  if (!inside(l, event->position)) return;
  bool near =
      fabsf(event->position.x - l->pressed_pixel.x) + fabsf(event->position.y - l->pressed_pixel.y) < 8;
  l->clicks = near && l->clock - l->pressed_at < DOUBLE_CLICK_S ? l->clicks + 1 : 1;
  l->pressed_at = l->clock;
  l->pressed_pixel = event->position;
  ses_pointer p = pointer_at(l, event->position, (int)event->button);
  ses_play play = ses_play_state(l->ses);
  // A running game has the pointer to itself, except with the command key held.
  if (play == SES_STARTING || (play == SES_PLAYING && !p.command)) return;
  if (play == SES_PLAYING) p.command = false;
  spfx_ui_focus(l->ui, (spfx_ui_id){0});
  l->scene_held = true;
  ses_view_press(l->ses, &p);
}

void look_scene_event(look *l, const spfx_event *event) {
  switch (event->kind) {
  case SPFX_EVENT_BUTTON_DOWN: press(l, event); break;
  case SPFX_EVENT_BUTTON_UP:
    if (l->scene_held) {
      ses_pointer p = pointer_at(l, event->position, (int)event->button);
      ses_view_release(l->ses, &p);
      l->scene_held = false;
    }
    break;
  case SPFX_EVENT_POINTER_MOVE: {
    if (!l->scene_held && (!inside(l, event->position) || ses_play_state(l->ses) == SES_PLAYING)) break;
    ses_pointer p = pointer_at(l, event->position, 0);
    l->grab = ses_view_move(l->ses, &p);
    l->over_scene = true;
    break;
  }
  case SPFX_EVENT_WHEEL: {
    spfx_vec2 at = spfx_pointer(l->app);
    if (!inside(l, at)) break;
    ses_pointer p = pointer_at(l, at, 0);
    bool fingers = event->delta.x != roundf(event->delta.x) || event->delta.y != roundf(event->delta.y);
    float k = fingers ? FINGER_PT : NOTCH_PT;
    ses_view_scroll(l->ses, &p, (spfx_vec2){-event->delta.x * k, event->delta.y * k}, 0);
    break;
  }
  case SPFX_EVENT_FOCUS_LOST:
    if (l->scene_held) ses_view_cancel(l->ses);
    l->scene_held = false;
    break;
  default: break;
  }
}

static spfx_ui_cursor cursor_of(ses_grab grab) {
  switch (grab) {
  case SES_GRAB_ITEM: return SPFX_UI_CURSOR_HAND;
  case SES_GRAB_ITEM_MOVE:
  case SES_GRAB_AXIS_X:
  case SES_GRAB_AXIS_Y:
  case SES_GRAB_AXIS_Z:
  case SES_GRAB_PAN:
  case SES_GRAB_ORBIT: return SPFX_UI_CURSOR_MOVE;
  case SES_GRAB_BOX: return SPFX_UI_CURSOR_CROSSHAIR;
  default: return SPFX_UI_CURSOR_ARROW;
  }
}

// ---- What is drawn over it ----

typedef struct trail {
  spfx_vec2 *points;
  int count;
} trail;

typedef struct overlay { // Everything in points, measured before it is drawn.
  ses_marker *markers;   // Lights, cameras: they show nothing themselves.
  size_t marker_count;
  float marker_size;
  uint64_t lit;
  ses_outline_shape *shapes;
  size_t shape_count;
  trail runs[2];
  bool axes, deep, box, playing;
  spfx_vec2 origin, ends[3];
  spfx_rect boxed;
} overlay;

static spfx_vec2 to_points(spfx_vec2 p, float k) {
  return (spfx_vec2){p.x / k, p.y / k};
}

void look_land(spfx_vec2 *points, int count) {
  for (int i = 2; i + 1 < count; i++) {
    spfx_vec2 a = points[i - 2], b = points[i - 1], c = points[i], next = points[i + 1];
    float fall = b.y - a.y, left = c.y - b.y; // Down the screen is positive.
    bool caught = fall > 0 && left > 0 && left < fall && fabsf(next.y - c.y) < 0.01f;
    if (caught) points[i].x = b.x + (b.x - a.x) * left / fall;
  }
}

static void read_trail(look *l, int run, trail *out, float k) {
  size_t count = ses_view_trail(l->ses, run, NULL, 0);
  if (count < 2) return;
  spfx_vec2 *points = look_keep(l, count * sizeof(*points));
  size_t got = ses_view_trail(l->ses, run, points, count);
  if (got < count) count = got;
  look_land(points, (int)count);
  int kept = 0;
  for (size_t i = 0; i < count; i++) { // Standing still adds nothing to see.
    spfx_vec2 p = to_points(points[i], k);
    if (kept && fabsf(p.x - points[kept - 1].x) + fabsf(p.y - points[kept - 1].y) < 1.5f) continue;
    points[kept++] = p;
  }
  *out = (trail){points, kept};
}

// Something with a picture in it, such as a lantern with a flame, is seen without a mark, and the mark would
// hide it.
static bool shows_itself(const look *l, ses_item item) {
  const look_node *n = look_node_of(l, look_node_id(item));
  for (uint32_t i = 0; n && i < n->count; i++) {
    ses_kind kind = l->nodes[n->first + i].row.kind;
    if (kind == SES_KIND_SPRITE || kind == SES_KIND_MESH) return true;
  }
  return false;
}

static void read_markers(look *l, overlay *o, float k) {
  size_t count = ses_view_markers(l->ses, NULL, 0);
  o->markers = look_keep(l, (count + 1) * sizeof(*o->markers));
  size_t got = ses_view_markers(l->ses, o->markers, count);
  if (got < count) count = got;
  o->marker_size = spfx_ui_points(l->ui, SPFX_UI_N_MARK) - 2;
  o->lit = look_node_id(ses_hovered(l->ses));
  for (size_t i = 0; i < count; i++) {
    ses_marker m = o->markers[i];
    if (m.kind == SES_KIND_ENVIRONMENT) continue; // It is everywhere, so a mark at one place would lie.
    if (shows_itself(l, m.item) && look_node_id(m.item) != o->lit) continue;
    m.pixel = to_points(m.pixel, k);
    o->markers[o->marker_count++] = m;
  }
}

static void read_shapes(look *l, overlay *o, float k) {
  size_t count = ses_view_shapes(l->ses, NULL, 0);
  o->shapes = look_keep(l, (count + 1) * sizeof(*o->shapes));
  size_t got = ses_view_shapes(l->ses, o->shapes, count);
  if (got < count) count = got;
  for (size_t i = 0; i < count; i++) {
    ses_outline_shape s = o->shapes[i];
    // The sky is always under the pointer. Lines around it would come and go at the edges of the view.
    bool backdrop = s.bounds.w >= l->scene.w * k * 0.7f && !s.selected;
    if (backdrop) continue;
    for (int c = 0; c < 4; c++) s.corner[c] = to_points(s.corner[c], k);
    o->shapes[o->shape_count++] = s;
  }
}

static overlay *read_overlay(look *l) {
  float k = pixels_per_point(l);
  overlay *o = look_keep(l, sizeof(*o));
  o->playing = l->play != SES_EDITING;
  read_trail(l, 0, &o->runs[0], k);
  read_trail(l, 1, &o->runs[1], k);
  if (l->play == SES_PLAYING || l->play == SES_STARTING) return o;
  read_markers(l, o, k);
  read_shapes(l, o, k);
  if (!o->playing && ses_view_axes(l->ses, &o->origin, o->ends)) {
    o->axes = true;
    o->deep = ses_view_get_mode(l->ses) == SES_VIEW_3D;
    o->origin = to_points(o->origin, k);
    for (int i = 0; i < 3; i++) o->ends[i] = to_points(o->ends[i], k);
  }
  if (ses_view_box(l->ses, &o->boxed)) {
    o->box = true;
    o->boxed = (spfx_rect){o->boxed.x / k, o->boxed.y / k, o->boxed.w / k, o->boxed.h / k};
  }
  return o;
}

static bool on_edge(float a, float b, float low, float high) {
  return (fabsf(a - low) < 1 && fabsf(b - low) < 1) || (fabsf(a - high) < 1 && fabsf(b - high) < 1);
}

void look_sides(const spfx_vec2 corner[4], spfx_rect view, bool side[4]) {
  for (int i = 0; i < 4; i++) {
    spfx_vec2 a = corner[i], b = corner[(i + 1) % 4];
    side[i] = !on_edge(a.x, b.x, view.x, view.x + view.w) && !on_edge(a.y, b.y, view.y, view.y + view.h);
  }
}

static void draw_outline(spfx_ui_draw *draw, const spfx_vec2 corner[4], float width, spfx_rect view) {
  bool side[4];
  look_sides(corner, view, side);
  if (side[0] + side[1] + side[2] + side[3] == 1) return; // One line across the picture outlines nothing.
  int first = 0; // Behind a side that is left out, so that what is drawn is one line.
  for (int i = 0; i < 4; i++)
    if (!side[i]) first = i + 1;
  spfx_vec2 path[5];
  for (int pass = 0; pass < 2; pass++) {
    float wide = pass ? width : width + 2;
    spfx_color color = spfx_ui_draw_color(draw, pass ? SPFX_UI_C_OVERLAY : SPFX_UI_C_OVERLAY_EDGE);
    int count = 0;
    for (int i = 0; i < 4; i++) {
      int s = (first + i) % 4;
      if (side[s] && !count) path[count++] = corner[s];
      if (side[s]) path[count++] = corner[(s + 1) % 4];
      if (count && (!side[s] || i == 3)) {
        spfx_ui_draw_path(draw, path, count, wide, color, 0, 0);
        count = 0;
      }
    }
  }
}

static void draw_trail(spfx_ui_draw *draw, const trail *t, bool newest) {
  if (t->count < 2) return;
  spfx_color line = spfx_ui_draw_color(draw, SPFX_UI_C_OVERLAY); // No accent stands out on every sky.
  spfx_color edge = spfx_ui_draw_color(draw, SPFX_UI_C_OVERLAY_EDGE);
  edge.a = 1; // The pieces of a curve overlap, and would show as dots.
  if (newest) spfx_ui_draw_path(draw, t->points, t->count, 4.5f, edge, 0, 0);
  spfx_ui_draw_path(draw, t->points, t->count, newest ? 2.5f : 1.5f, line, newest ? 0 : 2, newest ? 0 : 5);
}

// A dark disc keeps it readable on a bright sky as well as on a dark one.
static void draw_marker(spfx_ui_draw *draw, const ses_marker *m, float size, bool lit) {
  spfx_color disc = spfx_ui_draw_color(draw, SPFX_UI_C_OVERLAY_EDGE),
             sign = spfx_ui_draw_color(draw, SPFX_UI_C_OVERLAY);
  disc.a = lit ? 0.9f : 0.5f;
  if (!m->active) sign.a = 0.5f;
  float r = size * 0.75f;
  spfx_ui_draw_rect(draw, (spfx_rect){m->pixel.x - r, m->pixel.y - r, 2 * r, 2 * r}, disc, r, lit ? 1.5f : 0,
                    sign);
  spfx_ui_draw_icon(draw, look_kind_icon(m->kind), (spfx_vec2){m->pixel.x - size / 2, m->pixel.y - size / 2},
                    size, sign);
}

static void draw_axis(spfx_ui_draw *draw, spfx_vec2 from, spfx_vec2 to, spfx_color color) {
  float dx = to.x - from.x, dy = to.y - from.y, length = sqrtf(dx * dx + dy * dy);
  if (length < 4) return;
  dx /= length;
  dy /= length;
  spfx_vec2 head[3] = {
      {to.x - dx * 9 - dy * 5, to.y - dy * 9 + dx * 5}, to, {to.x - dx * 9 + dy * 5, to.y - dy * 9 - dx * 5}};
  spfx_color edge = spfx_ui_draw_color(draw, SPFX_UI_C_OVERLAY_EDGE);
  edge.a = 1;
  spfx_ui_draw_line(draw, from, to, 5, edge);
  spfx_ui_draw_path(draw, head, 3, 5, edge, 0, 0);
  spfx_ui_draw_line(draw, from, to, 2.5f, color);
  spfx_ui_draw_path(draw, head, 3, 2.5f, color, 0, 0);
}

static void draw_overlay(spfx_ui_draw *draw, spfx_rect r, void *user) {
  const overlay *o = user;
  draw_trail(draw, &o->runs[1], false);
  draw_trail(draw, &o->runs[0], true);
  for (size_t i = 0; i < o->marker_count; i++)
    draw_marker(draw, &o->markers[i], o->marker_size, look_node_id(o->markers[i].item) == o->lit);
  for (int selected = 0; selected < 2; selected++)
    for (size_t i = 0; i < o->shape_count; i++)
      if (o->shapes[i].selected == (selected != 0))
        draw_outline(draw, o->shapes[i].corner, selected ? 1.5f : 1, r);
  if (o->axes) {
    static const spfx_ui_color colors[] = {SPFX_UI_C_AXIS_X, SPFX_UI_C_AXIS_Y, SPFX_UI_C_AXIS_Z};
    for (int i = 0; i < (o->deep ? 3 : 2); i++)
      draw_axis(draw, o->origin, o->ends[i], spfx_ui_draw_color(draw, colors[i]));
  }
  if (o->box) {
    spfx_ui_draw_rect(draw, o->boxed, spfx_ui_draw_color(draw, SPFX_UI_C_SELECTION), 0, 1,
                      spfx_ui_draw_color(draw, SPFX_UI_C_OVERLAY));
  }
  if (o->playing) { // Says that this is a copy, without moving anything.
    const spfx_color none = {0};
    spfx_ui_draw_rect(draw, r, none, 0, 2, spfx_ui_draw_color(draw, SPFX_UI_C_ACCENT_FILL));
  }
}

void look_scene(look *l, const spfx_ui_box *box) {
  spfx_ui_box b = *box;
  b.id = "scene";
  b.label = "Scene";
  b.flags |= SPFX_UI_PASSTHROUGH | SPFX_UI_CLIP;
  b.cursor = (uint8_t)cursor_of(l->play == SES_PLAYING ? SES_GRAB_NONE : l->grab);
  b.draw = draw_overlay;
  b.draw_user = read_overlay(l);
  spfx_ui_leaf(l->ui, &b);
  l->scene_box = spfx_ui_last_id(l->ui);
}

bool look_chosen_rect(look *l, spfx_rect *out) {
  if (!l->chosen_count) return false;
  float k = pixels_per_point(l);
  size_t count = ses_view_shapes(l->ses, NULL, 0);
  ses_outline_shape *shapes = look_keep(l, (count + 1) * sizeof(*shapes));
  size_t got = ses_view_shapes(l->ses, shapes, count);
  if (got < count) count = got;
  bool any = false;
  float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  for (size_t i = 0; i < count; i++) {
    if (!shapes[i].selected) continue;
    spfx_rect b = shapes[i].bounds;
    x0 = any ? fminf(x0, b.x) : b.x;
    y0 = any ? fminf(y0, b.y) : b.y;
    x1 = any ? fmaxf(x1, b.x + b.w) : b.x + b.w;
    y1 = any ? fmaxf(y1, b.y + b.h) : b.y + b.h;
    any = true;
  }
  *out = (spfx_rect){x0 / k, y0 / k, (x1 - x0) / k, (y1 - y0) / k};
  return any;
}
