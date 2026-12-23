// The lines and signs drawn over the scene, and what stands in it: the notice, the words of an empty scene,
// the thing that waits for its place. Its box is a hole that lets the pointer through (hand.c).
#include "look/parts.h"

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
  spfx_vec2 zero; // Where the grid's two main lines cross.
  float grid;     // Between two lines. 0: none.
  bool high_contrast;
  bool turned; // A view in depth, so where the axes of the scene point is worth saying.
  spfx_vec3 compass[3];
  bool ghost; // Something waits for its place here,
  ses_outline_shape shape;
  ses_kind kind;
  spfx_texture picture; // and this is what it looks like. Zero: only its outline shows.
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

static void read_markers(look *l, overlay *o, float k) {
  // This goes through the whole scene, so it isn't asked for the count first unless there are more than
  // before.
  size_t count, room = l->marker_room;
  for (;;) {
    o->markers = look_keep(l, (room + 1) * sizeof(*o->markers));
    count = ses_view_markers(l->ses, o->markers, room);
    if (count <= room) break;
    room = l->marker_room = count + count / 4;
  }
  o->marker_size = spfx_ui_points(l->ui, SPFX_UI_N_MARK) - 2;
  o->lit = look_node_id(ses_hovered(l->ses));
  for (size_t i = 0; i < count; i++) {
    ses_marker m = o->markers[i];
    if (m.seen_inside && look_node_id(m.item) != o->lit) continue;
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
    if (look_backdrop(l, &s, k)) continue; // Lines around it would come and go at the edges of the view.
    for (size_t c = 0; c < s.point_count; c++) s.point[c].at = to_points(s.point[c].at, k);
    o->shapes[o->shape_count++] = s;
  }
}

bool look_backdrop(const look *l, const ses_outline_shape *shape, float k) {
  return shape->bounds.w >= l->scene.w * k * 0.7f && !shape->selected;
}

static void read_ghost(look *l, overlay *o, float k) {
  spfx_vec2 at = spfx_pointer(l->app);
  if (!l->placing.name[0] || !look_place_free(l, at) ||
      !ses_new_shape(l->ses, l->placing.name, l->placing.parent, &at, &o->shape))
    return;
  o->ghost = true;
  o->kind = l->placing.kind;
  bool flat = ses_view_get_mode(l->ses) == SES_VIEW_2D; // In depth a picture would have to be bent.
  if (flat && o->kind == SES_KIND_SPRITE && l->placing.file.value)
    o->picture = ses_picture(l->ses, l->placing.file);
  spfx_rect b = o->shape.bounds;
  o->shape.bounds = (spfx_rect){b.x / k, b.y / k, b.w / k, b.h / k};
  for (size_t i = 0; i < o->shape.point_count; i++) o->shape.point[i].at = to_points(o->shape.point[i].at, k);
}

#define GRID_LEAST 24.0f // Points between two lines, or they become a texture.
#define STEP_LEAST 8.0f  // The same for the steps of what is being moved, which show only for that long.

// The size of the steps that what is held or waits for its place lands on now. 0: none.
static float step_now(const look *l) {
  bool moves = l->scene_held && l->grab >= SES_GRAB_ITEM_MOVE && l->grab <= SES_GRAB_AXIS_Z;
  float snap = ses_view_snap(l->ses);
  if (l->placing.name[0]) return snap;
  if (!moves) return 0;
  if (look_command_held(l)) return snap > 0 ? 0 : l->snap_step; // It turns snapping round for one drag.
  return snap;
}

bool look_steps_show(const look *l) {
  return l->play == SES_EDITING && step_now(l) > 0;
}

static void read_grid(look *l, overlay *o, float k) {
  spfx_vec2 one;
  float snap = step_now(l);
  if ((!l->grid && snap <= 0) || ses_view_get_mode(l->ses) != SES_VIEW_2D ||
      !ses_view_to_pixel(l->ses, (spfx_vec3){0, 0, 0}, &o->zero) ||
      !ses_view_to_pixel(l->ses, (spfx_vec3){1, 0, 0}, &one))
    return;
  float metre = (one.x - o->zero.x) / k;
  o->zero = to_points(o->zero, k);
  if (!(metre > 0) || !isfinite(metre)) return;
  if (snap * metre >= STEP_LEAST) {
    o->grid = snap * metre;
    return;
  }
  if (!l->grid) return;
  // Every metre. From far away every 5, 10, 50 and so on, and from near every half and tenth of one.
  float step = 1;
  for (int i = 0; step * metre < GRID_LEAST && i < 24; i++) step *= i % 2 ? 2 : 5;
  if (metre * 0.1f >= GRID_LEAST)
    step = 0.1f;
  else if (metre * 0.5f >= 4 * GRID_LEAST)
    step = 0.5f;
  o->grid = step * metre;
}

static overlay *read_overlay(look *l) {
  float k = look_pixels_per_point(l);
  overlay *o = look_keep(l, sizeof(*o));
  o->playing = l->play != SES_EDITING;
  o->high_contrast = l->prefs.high_contrast;
  read_trail(l, 0, &o->runs[0], k);
  read_trail(l, 1, &o->runs[1], k);
  if (l->play == SES_PLAYING || l->play == SES_STARTING) return o;
  if (!o->playing) {
    read_grid(l, o, k);
    read_ghost(l, o, k);
    o->turned = ses_view_compass(l->ses, o->compass);
  }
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

int look_outline_lines(const ses_outline_point *point, size_t count, look_line *line) {
  size_t first = 0; // Behind a side that is left out, so that what is drawn is as few lines as possible.
  for (size_t i = 0; i < count; i++)
    if (point[i].cut) first = i + 1;
  int lines = 0;
  bool going = false;
  for (size_t i = 0; i < count; i++) {
    const ses_outline_point *from = &point[(first + i) % count], *to = &point[(first + i + 1) % count];
    if (from->cut) {
      going = false;
      continue;
    }
    if (!going) line[lines++] = (look_line){.at = {from->at}, .count = 1};
    going = true;
    look_line *l = &line[lines - 1];
    l->at[l->count++] = to->at;
  }
  return lines;
}

// Dashed: it isn't there, or not yet.
static void draw_outline(spfx_ui_draw *draw, const ses_outline_shape *shape, float width, bool dashed) {
  look_line lines[SES_OUTLINE_POINTS];
  int count = look_outline_lines(shape->point, shape->point_count, lines);
  spfx_color edge = spfx_ui_draw_color(draw, SPFX_UI_C_OVERLAY_EDGE);
  spfx_color fill = spfx_ui_draw_color(draw, SPFX_UI_C_OVERLAY);
  for (int i = 0; i < count; i++) spfx_ui_draw_path(draw, lines[i].at, lines[i].count, width + 2, edge, 0, 0);
  for (int i = 0; i < count; i++)
    spfx_ui_draw_path(draw, lines[i].at, lines[i].count, width, fill, dashed ? 5 : 0, dashed ? 4 : 0);
}

// Over the pictures, because a backdrop would hide a grid behind it: a light line with a dark one beside it
// is seen on both. The two through the middle of the scene are stronger.
static void draw_grid(spfx_ui_draw *draw, spfx_rect r, spfx_vec2 zero, float step) {
  spfx_color light = spfx_ui_draw_color(draw, SPFX_UI_C_OVERLAY),
             dark = spfx_ui_draw_color(draw, SPFX_UI_C_OVERLAY_EDGE);
  dark.a = 0.12f;
  for (int across = 0; across < 2; across++) {
    float start = across ? r.y : r.x, length = across ? r.h : r.w, middle = across ? zero.y : zero.x;
    float first = ceilf((start - middle) / step), lines = floorf(length / step) + 1;
    for (float i = 0; i < lines; i++) {
      float at = roundf(middle + (first + i) * step);
      if (at >= start + length) break;
      light.a = first + i == 0 ? 0.45f : 0.16f;
      spfx_rect line = across ? (spfx_rect){r.x, at, r.w, 1} : (spfx_rect){at, r.y, 1, r.h}, beside = line;
      *(across ? &beside.y : &beside.x) += 1;
      spfx_ui_draw_rect(draw, beside, dark, 0, 0, dark);
      spfx_ui_draw_rect(draw, line, light, 0, 0, light);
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
static void draw_mark(spfx_ui_draw *draw, spfx_vec2 at, spfx_ui_icon icon, float size, spfx_color disc,
                      spfx_color sign, bool lit) {
  float r = size * 0.75f;
  spfx_ui_draw_rect(draw, (spfx_rect){at.x - r, at.y - r, 2 * r, 2 * r}, disc, r, lit ? 1.5f : 0, sign);
  spfx_ui_draw_icon(draw, icon, (spfx_vec2){at.x - size / 2, at.y - size / 2}, size, sign);
}

static void draw_marker(spfx_ui_draw *draw, const ses_marker *m, float size, bool lit) {
  spfx_color disc = spfx_ui_draw_color(draw, SPFX_UI_C_OVERLAY_EDGE),
             sign = spfx_ui_draw_color(draw, SPFX_UI_C_OVERLAY);
  disc.a = lit ? 0.9f : 0.5f;
  if (m->off && !lit) { // There are more important things to see.
    disc.a *= 0.5f;
    sign.a *= 0.5f;
  }
  if (m->missing) { // The other way round, because it has to be noticed among the others.
    spfx_color dark = disc;
    disc = sign;
    sign = dark;
    disc.a = sign.a = 1;
  }
  if (!m->active && !m->off) sign.a = 0.5f;
  spfx_ui_icon icon = m->missing ? SPFX_UI_ICON_PROBLEM
                      : m->off   ? SPFX_UI_ICON_EYE_OFF
                                 : look_kind_icon(m->kind);
  draw_mark(draw, m->pixel, icon, size, disc, sign, lit);
}

// What will be there after a click.
static void draw_ghost(spfx_ui_draw *draw, const overlay *o) {
  const ses_outline_shape *s = &o->shape;
  if (!s->point_count) return;
  if (s->bounds.w < 1 && s->bounds.h < 1) {
    spfx_color disc = spfx_ui_draw_color(draw, SPFX_UI_C_OVERLAY_EDGE);
    disc.a = 0.5f;
    draw_mark(draw, s->point[0].at, look_kind_icon(o->kind), o->marker_size, disc,
              spfx_ui_draw_color(draw, SPFX_UI_C_OVERLAY), true);
    return;
  }
  if (o->picture.id)
    spfx_ui_draw_image(draw, o->picture, s->bounds, (spfx_rect){0}, (spfx_color){1, 1, 1, 0.6f});
  draw_outline(draw, s, o->high_contrast ? 2 : 1.5f, true);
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

#define COMPASS      48.0f // Points across,
#define COMPASS_EDGE 16.0f // and from both edges of the scene.
#define COMPASS_LINE 18.0f

// Which way X, Y and Z go in a view in depth. What points away is drawn first and faintly.
static void draw_compass(spfx_ui_draw *draw, spfx_rect r, const spfx_vec3 way[3]) {
  static const spfx_ui_color colors[] = {SPFX_UI_C_AXIS_X, SPFX_UI_C_AXIS_Y, SPFX_UI_C_AXIS_Z};
  static const char *const names[] = {"X", "Y", "Z"};
  spfx_vec2 middle = {r.x + COMPASS_EDGE + COMPASS / 2, r.y + r.h - COMPASS_EDGE - COMPASS / 2};
  spfx_color edge = spfx_ui_draw_color(draw, SPFX_UI_C_OVERLAY_EDGE);
  int order[3] = {0, 1, 2};
  for (int i = 0; i < 2; i++)
    for (int k = 0; k < 2 - i; k++)
      if (way[order[k]].z > way[order[k + 1]].z) {
        int other = order[k];
        order[k] = order[k + 1];
        order[k + 1] = other;
      }
  for (int i = 0; i < 3; i++) {
    int axis = order[i];
    float strength = way[axis].z < -0.01f ? 0.45f : 1;
    spfx_color color = spfx_ui_draw_color(draw, colors[axis]);
    color.a = edge.a = strength;
    spfx_vec2 end = {middle.x + way[axis].x * COMPASS_LINE, middle.y - way[axis].y * COMPASS_LINE};
    spfx_ui_draw_line(draw, middle, end, 4.5f, edge);
    spfx_ui_draw_line(draw, middle, end, 2.5f, color);
    spfx_vec2 name = {middle.x + way[axis].x * (COMPASS_LINE + 9) - 4,
                      middle.y - way[axis].y * (COMPASS_LINE + 9) - 8};
    for (int side = 0; side < 4; side++) // The dark edge that everything over the scene has.
      spfx_ui_draw_text(draw, (spfx_vec2){name.x + (side % 2 ? 1 : -1), name.y + (side / 2 ? 1 : -1)},
                        names[axis], 12, edge);
    spfx_ui_draw_text(draw, name, names[axis], 12, color);
  }
}

static void draw_overlay(spfx_ui_draw *draw, spfx_rect r, void *user) {
  const overlay *o = user;
  if (o->grid > 0) draw_grid(draw, r, o->zero, o->grid);
  draw_trail(draw, &o->runs[1], false);
  draw_trail(draw, &o->runs[0], true);
  for (size_t i = 0; i < o->marker_count; i++)
    draw_marker(draw, &o->markers[i], o->marker_size, look_node_id(o->markers[i].item) == o->lit);
  for (int selected = 0; selected < 2; selected++)
    for (size_t i = 0; i < o->shape_count; i++)
      if (o->shapes[i].selected == (selected != 0))
        draw_outline(draw, &o->shapes[i],
                     o->high_contrast && o->shapes[i].off ? 2
                     : selected                           ? 1.5f
                                                          : 1,
                     o->shapes[i].off);
  if (o->axes) {
    static const spfx_ui_color colors[] = {SPFX_UI_C_AXIS_X, SPFX_UI_C_AXIS_Y, SPFX_UI_C_AXIS_Z};
    for (int i = 0; i < (o->deep ? 3 : 2); i++)
      draw_axis(draw, o->origin, o->ends[i], spfx_ui_draw_color(draw, colors[i]));
  }
  if (o->ghost) draw_ghost(draw, o);
  if (o->turned) draw_compass(draw, r, o->compass);
  if (o->box) {
    spfx_ui_draw_rect(draw, o->boxed, spfx_ui_draw_color(draw, SPFX_UI_C_SELECTION), 0, 1,
                      spfx_ui_draw_color(draw, SPFX_UI_C_OVERLAY));
  }
  if (o->playing) { // Says that this is a copy, without moving anything.
    const spfx_color none = {0};
    spfx_ui_draw_rect(draw, r, none, 0, 2, spfx_ui_draw_color(draw, SPFX_UI_C_ACCENT_FILL));
  }
}

// ---- What stands in it ----

#define NOTICE_H    32.0f
#define NOTICE_EDGE 16.0f

static void notice(look *l) {
  bool waits = l->placing.name[0] && l->play == SES_EDITING;
  bool shows = waits || l->notice.until > l->clock;
  l->notice_shown = spfx_ui_animate(l->ui, l->scene_box, 0, shows ? 1.0f : 0.0f, SPFX_UI_D_FADE);
  const char *text = l->notice.text;
  if (waits) {
    const look_node *in = look_node_of(l, look_node_id(l->placing.parent));
    const char *name = look_short(l, l->placing.label);
    text = l->placing.carried ? look_text(l, "Let go where %s goes.", name)
           : in ? look_text(l, "Click where %s goes. It will lie in %s.", name, look_short(l, in->row.name))
                : look_text(l, "Click where %s goes. Enter puts it in the middle. Esc stops.", name);
  }
  if (!shows && !l->notice_shown) return;
  // It keeps its words while it goes.
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "notice",
                                      .label = text,
                                      .role = SPFX_UI_ROLE_LABEL,
                                      .style = l->classes[LOOK_FLOAT],
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .pad_x = LOOK_TOKEN(SPACE_M),
                                      .pad_y = LOOK_TOKEN(SPACE_XS),
                                      .height = {.kind = SPFX_UI_SIZE_FIT, .min = NOTICE_H},
                                      .width = {.kind = SPFX_UI_SIZE_FIT,
                                                .max = fmaxf(l->scene.w - 2 * NOTICE_EDGE, 80)},
                                      .anchor = SPFX_UI_BOTTOM,
                                      .offset = {0, -fmaxf(l->low + 8, NOTICE_EDGE)},
                                      .fade = 1 - l->notice_shown,
                                      .flags = SPFX_UI_PASSTHROUGH});
  // What to do about it comes last, so a narrow scene must not cut it.
  spfx_ui_label(l->ui, text, &(spfx_ui_box){.id = "text", .flags = SPFX_UI_WRAP});
  spfx_ui_end(l->ui);
}

static void nothing_here(look *l) {
  if (l->node_count > 1 || l->play != SES_EDITING || l->placing.name[0] || !ses_scene(l->ses).value) return;
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "empty scene",
                                      .label = "An empty scene",
                                      .style = l->classes[LOOK_FLOAT],
                                      .role = SPFX_UI_ROLE_GROUP,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_M),
                                      .pad_x = LOOK_TOKEN(SPACE_L),
                                      .pad_y = LOOK_TOKEN(SPACE_L),
                                      .anchor = SPFX_UI_MIDDLE});
  spfx_ui_label(l->ui, "Nothing is in this scene yet.", NULL);
  if (spfx_ui_button(l->ui, "Add something", &(spfx_ui_box){.style = SPFX_UI_STYLE_PRIMARY}))
    look_ask(l, LOOK_DO_ADD, 0);
  spfx_ui_end(l->ui);
}

void look_scene(look *l, const spfx_ui_box *box) {
  spfx_ui_box b = *box;
  b.id = "scene";
  b.label = "Scene";
  b.layout = SPFX_UI_STACK;
  b.flags |= SPFX_UI_PASSTHROUGH | SPFX_UI_CLIP;
  b.cursor = (uint8_t)(l->placing.name[0] ? SPFX_UI_CURSOR_CROSSHAIR
                                          : cursor_of(l->play == SES_PLAYING ? SES_GRAB_NONE : l->grab));
  b.draw = draw_overlay;
  b.draw_user = read_overlay(l);
  spfx_ui_begin(l->ui, &b);
  l->scene_box = spfx_ui_last_id(l->ui);
  nothing_here(l);
  notice(l);
  look_menu_spot(l);
  spfx_ui_end(l->ui);
}

bool look_chosen_rect(look *l, spfx_rect *out) {
  if (!ses_selection(l->ses, NULL, 0)) return false; // As it is now, not as it was when the build began.
  float k = look_pixels_per_point(l);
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

const ses_thing_shape *look_things(look *l, size_t *count) {
  size_t known = ses_view_things(l->ses, NULL, 0);
  ses_thing_shape *things = look_keep(l, (known + 1) * sizeof(*things));
  size_t got = ses_view_things(l->ses, things, known);
  *count = got < known ? got : known;
  float k = look_pixels_per_point(l);
  for (size_t i = 0; i < *count; i++) {
    spfx_rect r = things[i].bounds;
    things[i].bounds = (spfx_rect){r.x / k, r.y / k, r.w / k, r.h / k};
  }
  return things;
}

bool look_subject_rect(look *l, spfx_vec2 most, spfx_rect *out) {
  if (look_chosen_rect(l, out) && out->w < most.x && out->h < most.y) return true;
  uint64_t player = look_node_id(ses_player(l->ses));
  size_t count;
  const ses_thing_shape *things = look_things(l, &count);
  for (size_t i = 0; player && i < count; i++) {
    if (look_node_id(things[i].item) != player) continue;
    *out = things[i].bounds;
    return true;
  }
  return false;
}
