// Sizes and places: two passes per axis over the boxes in draw order, x first, because the height of wrapped
// text depends on its width. Everything is computed in points with doubles and only the finished edges are
// rounded to pixels, so boxes that touch share an edge and nothing drifts however long the row is.
#include "ui/internal.h"

typedef struct solver {
  spfx_ui *ui;
  ui_surface *s;
  int axis;
} solver;

static uint8_t size_kind(const ui_node *n, int axis) {
  return axis == UI_X ? n->decl.box.width.kind : n->decl.box.height.kind;
}
static spfx_ui_size size_of(const ui_node *n, int axis) {
  return axis == UI_X ? n->decl.box.width : n->decl.box.height;
}
static bool scrolls(const ui_node *n, int axis) {
  return n->decl.box.flags & (axis == UI_X ? SPFX_UI_SCROLL_X : SPFX_UI_SCROLL_Y);
}
static double bound(const ui_node *n, int axis, double v) {
  spfx_ui_size size = size_of(n, axis);
  if (size.max > 0) v = BAS_MIN(v, (double)size.max);
  return BAS_MAX(v, (double)size.min);
}
static bool along(const ui_node *n, int axis) { // Its children share this axis.
  return n->decl.box.layout == (axis == UI_X ? SPFX_UI_ROW : SPFX_UI_COLUMN);
}
// A row that starts a new line when the next child doesn't fit, like words in a sentence.
static bool flows(const ui_node *n) {
  return n->decl.box.layout == SPFX_UI_ROW && (n->decl.box.flags & SPFX_UI_WRAP) && n->first_child;
}
static double inner_size(const ui_node *n, int axis) {
  return BAS_MAX(n->size[axis] - n->pad[axis][0] - n->pad[axis][1], 0.0);
}
static ui_node *next_of(const ui_surface *s, const ui_node *n) {
  return n->next ? ui_at(s, n->next) : NULL;
}
static ui_node *first_of(const ui_surface *s, const ui_node *n) {
  return n->first_child ? ui_at(s, n->first_child) : NULL;
}

static double lead(uint8_t align, double free) { // Space before what is aligned.
  if (free <= 0) return 0;
  return align == SPFX_UI_CENTER ? free / 2 : align == SPFX_UI_END ? free : 0;
}

static bool glued(const ui_node *row, const ui_node *c) {
  return flows(row) && (c->decl.box.flags & SPFX_UI_GLUE);
}
// The space between a child and the next one.
static double gap_after(const ui_surface *s, const ui_node *n, const ui_node *c) {
  const ui_node *next = next_of(s, c);
  return next && !glued(n, next) ? n->gap : 0;
}

typedef struct flow_line {
  ui_node *end;         // The first child of the next line, or NULL.
  double width, height; // Of this one.
  double base;          // Its text baseline below its top; negative: none.
  double middle;        // Where boxes without text have theirs: half way up the tallest capitals.
} flow_line;

// The line that begins with `first`. Heights are the ones the children want.
static flow_line line_from(const ui_surface *s, const ui_node *n, ui_node *first) {
  double room = inner_size(n, UI_X) + 0.01, scale = (double)s->scale;
  double above = -1, below = 0, capitals = 0, tallest = 0; // The last: of the boxes without text.
  flow_line line = {0};
  ui_node *c = first;
  for (; c; c = next_of(s, c)) {
    if (c != first && !glued(n, c)) {
      double needs = n->gap + c->size[UI_X]; // With all that is glued to it.
      for (const ui_node *k = next_of(s, c); k && glued(n, k); k = next_of(s, k)) needs += k->size[UI_X];
      if (line.width + needs > room) break;
      line.width += n->gap;
    }
    line.width += c->size[UI_X];
    if (n->decl.box.align == SPFX_UI_START && c->base >= 0) {
      above = BAS_MAX(above, c->base);
      below = BAS_MAX(below, c->fit[UI_Y] - c->base);
      capitals = BAS_MAX(capitals, c->capitals);
    } else {
      tallest = BAS_MAX(tallest, c->fit[UI_Y]);
    }
  }
  line.end = c;
  line.height = tallest;
  line.base = above;
  line.middle = tallest / 2;
  if (above < 0) return line;
  // On a whole pixel, so that text and icons are rounded from the same place.
  line.base = ceil(BAS_MAX(above, (tallest + capitals) / 2) * scale - 0.01) / scale;
  line.middle = line.base - capitals / 2;
  line.height = line.base + BAS_MAX(below, (tallest - capitals) / 2);
  return line;
}

// How far below the top of its line a child begins.
static double line_offset(const ui_node *n, const flow_line *line, const ui_node *c) {
  double free = line->height - c->size[UI_Y];
  if (n->decl.box.align != SPFX_UI_START) return lead(n->decl.box.align, free);
  if (c->base >= 0) return line->base - c->base;
  // One that grows is as high as the line, and has nowhere else to go.
  return BAS_MAX(BAS_MIN(line->middle - c->size[UI_Y] / 2, free), 0.0);
}

// ---- Wanted sizes, children first ----

static double natural_size(const solver *v, ui_node *n, double *text_least) {
  const ui_surface *s = v->s;
  int axis = v->axis;
  double sum = 0, most = 0;
  if (axis == UI_Y && flows(n)) {
    for (ui_node *c = first_of(s, n); c;) {
      flow_line line = line_from(s, n, c);
      sum += line.height + (line.end ? n->gap : 0);
      c = line.end;
    }
  } else {
    bool sums = along(n, axis);
    for (ui_node *c = first_of(s, n); c; c = next_of(s, c)) {
      sum += c->fit[axis] + gap_after(s, n, c);
      most = BAS_MAX(most, c->fit[axis]);
    }
    if (!sums) sum = most;
  }
  if (axis == UI_Y && n->decl.extent > 0) sum = n->decl.extent;
  double own;
  if (axis == UI_X) {
    own = ui_text_width(v->ui, s, n);
    *text_least = n->decl.box.text ? BAS_MIN(own, (double)ui_text_points(v->ui, n)) : 0;
  } else {
    own = ui_text_height(v->ui, s, n, inner_size(n, UI_X), text_least);
  }
  return BAS_MAX(sum, own);
}

// Finds the baseline of the first text in a box, wherever its own layout puts that.
static void find_base(const solver *v, ui_node *n) {
  n->base = -1;
  n->capitals = 0;
  if (ui_text_base(v->ui, v->s, n, n->fit[UI_Y])) return;
  double room = n->fit[UI_Y] - n->pad[UI_Y][0] - n->pad[UI_Y][1], at = n->pad[UI_Y][0];
  uint8_t layout = n->decl.box.layout;
  for (const ui_node *c = first_of(v->s, n); c; c = next_of(v->s, c)) {
    if (c->base >= 0) {
      double free = room - c->fit[UI_Y];
      if (layout == SPFX_UI_ROW && !flows(n)) at += lead(n->decl.box.align, free);
      if (layout == SPFX_UI_STACK) at += free * (c->decl.box.anchor / 3) / 2 + (double)c->decl.box.offset.y;
      n->base = BAS_MAX(at + c->base, 0.0);
      n->capitals = c->capitals;
      return;
    }
    if (layout == SPFX_UI_COLUMN) at += c->fit[UI_Y] + n->gap;
  }
}

// The height that a row or control needs for what it holds, also in children that only fill the height it
// has.
static double held_height(const solver *v, const ui_node *n) {
  double sum = 0, most = 0;
  for (const ui_node *c = first_of(v->s, n); c; c = next_of(v->s, c)) {
    uint8_t kind = size_kind(c, UI_Y);
    bool fills = kind == SPFX_UI_SIZE_GROW || kind == SPFX_UI_SIZE_PERCENT;
    double height = fills && !scrolls(c, UI_Y) ? held_height(v, c) : c->fit[UI_Y];
    sum += height + gap_after(v->s, n, c);
    most = BAS_MAX(most, height);
  }
  return BAS_MAX(n->holds, along(n, UI_Y) ? sum : most);
}

static void want(const solver *v, ui_node *n) {
  const spfx_ui_box *b = &n->decl.box;
  int axis = v->axis;
  spfx_ui_size pad = axis == UI_X ? b->pad_x : b->pad_y, size = size_of(n, axis);
  bool styled = pad.kind != SPFX_UI_SIZE_PT && pad.kind != SPFX_UI_SIZE_TOKEN;
  if (styled) {
    const spfx_ui_style *style = ui_style_of(v->ui, n);
    pad = axis == UI_X ? style->pad_x : style->pad_y;
  }
  double points = (double)ui_points(v->ui, pad);
  double before = points;
  // An icon is lighter than text, so with equal room on both sides it looks too far in.
  if (styled && axis == UI_X && n->decl.widget == UI_W_BUTTON && b->icon && b->text)
    before = BAS_MIN(points, (double)spfx_ui_points(v->ui, SPFX_UI_N_SPACE_S));
  n->pad[axis][0] = before + n->safe[axis][0];
  n->pad[axis][1] = points + n->safe[axis][1];
  n->gap = (double)ui_points(v->ui, b->gap);
  double pads = n->pad[axis][0] + n->pad[axis][1], least = 0;
  double value = axis == UI_Y ? ui_value_height(v->ui, v->s, n) : 0;
  double natural = BAS_MAX(natural_size(v, n, &least), value) + pads;
  // Around other boxes, the padding gives way before a row grows.
  n->holds = b->text || value > 0 ? natural : natural - pads;
  switch (size.kind) {
  case SPFX_UI_SIZE_PT: n->fit[axis] = (double)size.value; break;
  case SPFX_UI_SIZE_TOKEN: {
    double wanted = (double)ui_points(v->ui, size);
    // Controls and rows make room for larger text.
    bool grows = axis == UI_Y && (size.token == SPFX_UI_N_ROW_H || size.token == SPFX_UI_N_CONTROL_H);
    n->fit[axis] = grows && !scrolls(n, UI_Y) ? BAS_MAX(wanted, held_height(v, n)) : wanted;
    break;
  }
  case SPFX_UI_SIZE_GROW:
  case SPFX_UI_SIZE_PERCENT: n->fit[axis] = 0; break;
  default: n->fit[axis] = natural; break;
  }
  n->fit[axis] = bound(n, axis, n->fit[axis]);
  bool text = b->text && !n->first_child;
  n->least[axis] = size.kind != SPFX_UI_SIZE_FIT
                       ? n->fit[axis]
                       : BAS_MIN(n->fit[axis], bound(n, axis, text ? least + pads : 0));
  if (axis == UI_Y) find_base(v, n);
}

// ---- Given sizes, parents first ----

// The size of a child that doesn't share the axis with its siblings.
static double lone_size(const ui_node *parent, const ui_node *c, int axis, double room) {
  double v = c->fit[axis];
  switch (size_kind(c, axis)) {
  case SPFX_UI_SIZE_GROW: v = room; break;
  case SPFX_UI_SIZE_PERCENT: v = room * (double)size_of(c, axis).value / 100; break;
  case SPFX_UI_SIZE_FIT:
    if (parent->decl.box.align == SPFX_UI_STRETCH && parent->decl.box.layout != SPFX_UI_STACK)
      v = room;
    else if (!scrolls(parent, axis))
      v = BAS_MAX(BAS_MIN(v, room), c->least[axis]);
    break;
  default: break;
  }
  return bound(c, axis, v);
}

// Divides `room` among the GROW children by weight, within their bounds. Whoever hits a bound is settled and
// the rest divide what remains, so each round settles at least one.
static void grow(const solver *v, ui_node *n, double room, double weights) {
  const ui_surface *s = v->s;
  int axis = v->axis;
#define EACH_GROWING(c)                                                                                      \
  for (ui_node *c = first_of(s, n); c; c = next_of(s, c))                                                    \
    if (size_kind(c, axis) == SPFX_UI_SIZE_GROW && c->size[axis] < 0)
#define WEIGHT(c) (size_of(c, axis).value > 0 ? (double)size_of(c, axis).value : 1.0)
  while (weights > 0) {
    double excess = 0; // Above zero when lower bounds took more than their share.
    double share = BAS_MAX(room, 0.0) / weights;
    EACH_GROWING(c) excess += bound(c, axis, share * WEIGHT(c)) - share * WEIGHT(c);
    bool settled = false;
    double room_left = room, weights_left = weights;
    EACH_GROWING(c) {
      double fair = share * WEIGHT(c), size = bound(c, axis, fair);
      if (excess > 1e-9 ? size <= fair : excess < -1e-9 ? size >= fair : false) continue;
      c->size[axis] = size;
      room_left -= size;
      weights_left -= WEIGHT(c);
      settled = true;
    }
    if (!settled || fabs(excess) <= 1e-9) return;
    room = room_left;
    weights = weights_left;
  }
#undef EACH_GROWING
#undef WEIGHT
}

// Takes up to `*over` points from children that hold text themselves, or from the others.
static void shrink(const solver *v, ui_node *n, bool text, double *over) {
  const ui_surface *s = v->s;
  int axis = v->axis;
  double can = 0;
#define EACH_SHRINKING(c)                                                                                    \
  for (ui_node *c = first_of(s, n); c; c = next_of(s, c))                                                    \
    if (size_kind(c, axis) == SPFX_UI_SIZE_FIT && (c->decl.box.text && !c->first_child) == text)
  EACH_SHRINKING(c) can += c->size[axis] - c->least[axis];
  if (can <= 0) return;
  double part = BAS_MIN(*over / can, 1.0);
  EACH_SHRINKING(c) c->size[axis] -= (c->size[axis] - c->least[axis]) * part;
#undef EACH_SHRINKING
  *over -= can * part;
}

static void share(const solver *v, ui_node *n) {
  const ui_surface *s = v->s;
  int axis = v->axis;
  double room = inner_size(n, axis), used = 0, weights = 0, least = 0;
  for (ui_node *c = first_of(s, n); c; c = next_of(s, c)) {
    if (c->next) used += n->gap;
    spfx_ui_size size = size_of(c, axis);
    if (size.kind == SPFX_UI_SIZE_GROW) {
      c->size[axis] = -1; // Not settled yet.
      weights += size.value > 0 ? (double)size.value : 1;
      least += (double)size.min;
      continue;
    }
    c->size[axis] = size.kind == SPFX_UI_SIZE_PERCENT ? lone_size(n, c, axis, room) : c->fit[axis];
    used += c->size[axis];
  }
  if (weights > 0) grow(v, n, room - used, weights);
  double over = used + least - room;
  if (over <= 0 || scrolls(n, axis)) return;
  shrink(v, n, true, &over);
  if (over > 0) shrink(v, n, false, &over);
}

static void give(const solver *v, ui_node *n) {
  int axis = v->axis;
  if (axis == UI_Y && n->decl.box.text && (n->decl.box.flags & SPFX_UI_WRAP) && !scrolls(n, UI_Y))
    ui_text_cut(v->ui, v->s, n, inner_size(n, axis));
  if (!n->first_child) return;
  bool rows = axis == UI_Y && n->decl.extent > 0;
  if (along(n, axis) && !flows(n) && !rows) {
    share(v, n);
    return;
  }
  double room = inner_size(n, axis);
  if (axis == UI_Y && flows(n)) {
    for (ui_node *c = first_of(v->s, n); c;) {
      flow_line line = line_from(v->s, n, c);
      for (; c != line.end; c = next_of(v->s, c)) c->size[UI_Y] = lone_size(n, c, UI_Y, line.height);
    }
    return;
  }
  for (ui_node *c = first_of(v->s, n); c; c = next_of(v->s, c))
    c->size[axis] = rows ? c->fit[axis] : lone_size(n, c, axis, room);
}

// ---- Places, parents first ----

static double to_pixel(double points, double scale) { // Halves go up, also below zero, so rows stay even.
  return floor(points * scale + 0.5) / scale;
}

static void place_popup(const spfx_ui *ui, const ui_surface *s, ui_node *n) {
  const ui_node *layer = ui_at(s, n->parent), *owner = ui_node_by_id(s, n->decl.beside);
  spfx_rect a = owner ? owner->rect : n->decl.anchor;
  if (owner) { // Beside what shows of a box that is larger than the view, or partly scrolled out of it.
    float x0 = BAS_MAX(a.x, owner->clip.x), y0 = BAS_MAX(a.y, owner->clip.y);
    float x1 = BAS_MIN(a.x + a.w, owner->clip.x + owner->clip.w);
    float y1 = BAS_MIN(a.y + a.h, owner->clip.y + owner->clip.h);
    a = (spfx_rect){x0, y0, BAS_MAX(x1 - x0, 0.0f), BAS_MAX(y1 - y0, 0.0f)};
  }
  double near_edge[2] = {(double)a.x, (double)a.y};
  double far_edge[2] = {(double)a.x + (double)a.w, (double)a.y + (double)a.h};
  int place = n->decl.place;
  double gap = place == UI_PLACE_APART ? (double)spfx_ui_points(ui, SPFX_UI_N_SPACE_S) : 0;
  if (place == UI_PLACE_APART) place = UI_PLACE_BELOW;
  for (int axis = 0; axis < 2; axis++) {
    double from = layer->pad[axis][0], to = layer->size[axis] - layer->pad[axis][1], size = n->size[axis];
    bool leaves = place == UI_PLACE_POINT || place == (axis == UI_Y ? UI_PLACE_BELOW : UI_PLACE_BESIDE);
    double at = near_edge[axis];
    if (place == UI_PLACE_CENTER) {
      at = from + (to - from - size) / 2;
    } else if (leaves) {
      double before = near_edge[axis] - size - gap,
             after = place == UI_PLACE_POINT ? at : far_edge[axis] + gap;
      at = after + size > to && before >= from ? before : after;
    }
    at += (double)(axis == UI_X ? n->decl.box.offset.x : n->decl.box.offset.y);
    n->pos[axis] = BAS_MAX(BAS_MIN(at, to - size), from);
  }
}

static void place_children(const ui_surface *s, ui_node *n, const double *origin) {
  const spfx_ui_box *b = &n->decl.box;
  double room[2] = {inner_size(n, UI_X), inner_size(n, UI_Y)};
  if (n->index == s->overlay) return; // Popups place themselves when their turn comes.
  if (b->layout == SPFX_UI_STACK) {
    for (ui_node *c = first_of(s, n); c; c = next_of(s, c)) {
      int column = c->decl.box.anchor % 3, row = c->decl.box.anchor / 3;
      c->pos[UI_X] = origin[UI_X] + (room[UI_X] - c->size[UI_X]) * column / 2 + (double)c->decl.box.offset.x;
      c->pos[UI_Y] = origin[UI_Y] + (room[UI_Y] - c->size[UI_Y]) * row / 2 + (double)c->decl.box.offset.y;
    }
    return;
  }
  int main = b->layout == SPFX_UI_ROW ? UI_X : UI_Y, cross = !main;
  if (flows(n)) {
    double top = origin[UI_Y];
    for (ui_node *c = first_of(s, n); c;) {
      flow_line line = line_from(s, n, c);
      double x = origin[UI_X] + lead(b->justify, room[UI_X] - line.width);
      for (; c != line.end; c = next_of(s, c)) {
        c->pos[UI_X] = x;
        c->pos[UI_Y] = top + line_offset(n, &line, c);
        x += c->size[UI_X] + gap_after(s, n, c);
      }
      top += line.height + n->gap;
    }
    return;
  }
  double used = 0, gap = n->gap;
  for (ui_node *c = first_of(s, n); c; c = next_of(s, c)) used += c->size[main] + (c->next ? gap : 0);
  double free = room[main] - used, at = origin[main] + lead(b->justify, free);
  if (b->justify == SPFX_UI_BETWEEN && free > 0 && n->child_count > 1) gap += free / (n->child_count - 1);
  for (ui_node *c = first_of(s, n); c; c = next_of(s, c)) {
    c->pos[main] = c->decl.placed_at ? origin[main] + c->decl.at : at;
    c->pos[cross] = origin[cross] + lead(b->align, room[cross] - c->size[cross]);
    at += c->size[main] + gap;
  }
}

// How much there is to see, from the children's sizes and places when nothing is scrolled.
static void measure_content(spfx_ui *ui, const ui_surface *s, ui_node *n, const double *origin) {
  double far_edge[2] = {origin[UI_X], origin[UI_Y]};
  for (ui_node *c = first_of(s, n); c; c = next_of(s, c))
    for (int axis = 0; axis < 2; axis++)
      far_edge[axis] = BAS_MAX(far_edge[axis], c->pos[axis] + c->size[axis]);
  if (n->decl.extent > 0) far_edge[UI_Y] = origin[UI_Y] + n->decl.extent;
  for (int axis = 0; axis < 2; axis++)
    n->content[axis] = far_edge[axis] - origin[axis] + n->pad[axis][0] + n->pad[axis][1];
  if (n->decl.box.text && !n->first_child) {
    double least, text = ui_text_height(ui, s, n, inner_size(n, UI_X), &least);
    n->content[UI_Y] = BAS_MAX(n->content[UI_Y], text + n->pad[UI_Y][0] + n->pad[UI_Y][1]);
  }
}

static spfx_rect intersect(spfx_rect a, spfx_rect b) {
  float x0 = BAS_MAX(a.x, b.x), y0 = BAS_MAX(a.y, b.y);
  float x1 = BAS_MIN(a.x + a.w, b.x + b.w), y1 = BAS_MIN(a.y + a.h, b.y + b.h);
  return (spfx_rect){x0, y0, BAS_MAX(x1 - x0, 0.0f), BAS_MAX(y1 - y0, 0.0f)};
}

static bool paints(const spfx_ui *ui, const ui_node *n) {
  const spfx_ui_ink *fill = &ui_style_of(ui, n)->normal.fill;
  return n->decl.box.image.id || n->decl.box.draw || n->decl.paint || fill->token || fill->color.a > 0;
}

static void inherit(const spfx_ui *ui, ui_surface *s, ui_node *n) {
  static const ui_node none = {0};
  const ui_node *parent = n->parent ? ui_at(s, n->parent) : &none;
  uint32_t flags = n->decl.box.flags, sliding = SPFX_UI_SCROLL_X | SPFX_UI_SCROLL_Y;
  uint8_t widget = n->decl.widget;
  bool popup = widget == UI_W_POPUP || widget == UI_W_MENU;
  n->disabled = parent->disabled || (flags & SPFX_UI_DISABLED);
  n->invisible = parent->invisible || n->decl.box.fade >= 1;
  n->passthrough = parent->passthrough || (flags & SPFX_UI_PASSTHROUGH);
  if (n->decl.grab > 0) s->grabs = true;
  n->takes = !n->invisible && !(flags & SPFX_UI_PASSTHROUGH) && widget != UI_W_TOOLTIP &&
             ((flags & SPFX_UI_CLICKABLE) || popup ||
              (!n->passthrough && ((flags & sliding) || n->sticks || paints(ui, n))));
  if (!n->parent)
    n->clip = (spfx_rect){0, 0, s->size.x, s->size.y};
  else if (parent->decl.box.flags & (SPFX_UI_CLIP | sliding))
    n->clip = intersect(parent->clip, parent->rect);
  else
    n->clip = parent->clip;
}

static void place(spfx_ui *ui, ui_surface *s) {
  double scale = (double)s->scale;
  s->grabs = false;
  for (int i = 0; i < s->order.count; i++) {
    ui_node *n = ui_at(s, s->order.items[i]);
    if (s->overlay && n->parent == s->overlay) place_popup(ui, s, n);
    ui_stick(s, n); // Before its rectangle, and before what it holds is placed inside it.
    double edge[2][2];
    for (int axis = 0; axis < 2; axis++) {
      edge[axis][0] = to_pixel(n->pos[axis], scale);
      edge[axis][1] = to_pixel(n->pos[axis] + n->size[axis], scale);
    }
    n->rect = (spfx_rect){(float)edge[UI_X][0], (float)edge[UI_Y][0], (float)(edge[UI_X][1] - edge[UI_X][0]),
                          (float)(edge[UI_Y][1] - edge[UI_Y][0])};
    inherit(ui, s, n);
    double origin[2] = {n->pos[UI_X] + n->pad[UI_X][0], n->pos[UI_Y] + n->pad[UI_Y][0]};
    place_children(s, n, origin);
    if (!scrolls(n, UI_X) && !scrolls(n, UI_Y)) {
      n->scroll[UI_X] = n->scroll[UI_Y] = 0;
      continue;
    }
    measure_content(ui, s, n, origin);
    double by[2];
    for (int axis = 0; axis < 2; axis++) {
      double most = scrolls(n, axis) ? ui_scroll_max(n, axis) : 0;
      n->scroll[axis] = BAS_MAX(BAS_MIN(n->scroll[axis], most), 0.0);
      by[axis] = to_pixel(n->scroll[axis], scale); // Whole pixels, so that content moves as one piece.
    }
    for (ui_node *c = first_of(s, n); c; c = next_of(s, c))
      for (int axis = 0; axis < 2; axis++) c->pos[axis] -= by[axis];
  }
}

// ---- The whole ----

static void solve(spfx_ui *ui, ui_surface *s) {
  ui_node *layers[2] = {ui_at(s, s->root), s->overlay ? ui_at(s, s->overlay) : NULL};
  for (int axis = UI_X; axis <= UI_Y; axis++) {
    solver v = {ui, s, axis};
    for (int i = s->order.count - 1; i >= 0; i--) want(&v, ui_at(s, s->order.items[i]));
    double size = (double)(axis == UI_X ? s->size.x : s->size.y);
    layers[0]->size[axis] = size;
    for (int i = 0; i < s->order.count; i++) {
      ui_node *n = ui_at(s, s->order.items[i]);
      if (n == layers[1]) n->size[axis] = size;
      give(&v, n);
    }
  }
  layers[0]->pos[UI_X] = layers[0]->pos[UI_Y] = 0;
  if (layers[1]) layers[1]->pos[UI_X] = layers[1]->pos[UI_Y] = 0;
  place(ui, s);
}

// Updates how far each SAFE_AREA box reaches into the surface's insets. True if one changed, so its padding
// and everything after it is stale.
static bool find_insets(ui_surface *s) {
  spfx_rect safe = s->desc.safe_area;
  bool changed = false, any = safe.w > 0 && safe.h > 0;
  double scale = (double)s->scale;
  double from[2] = {(double)safe.x / scale, (double)safe.y / scale};
  double to[2] = {(double)(safe.x + safe.w) / scale, (double)(safe.y + safe.h) / scale};
  double end[2] = {(double)s->size.x, (double)s->size.y};
  for (int i = 0; i < s->order.count; i++) {
    ui_node *n = ui_at(s, s->order.items[i]);
    bool pads = any && (n->decl.box.flags & SPFX_UI_SAFE_AREA);
    for (int axis = 0; axis < 2; axis++) {
      double before = 0, after = 0;
      if (pads) {
        before = BAS_MIN(BAS_MAX(from[axis] - n->pos[axis], 0.0), BAS_MAX(from[axis], 0.0));
        after = BAS_MIN(BAS_MAX(n->pos[axis] + n->size[axis] - to[axis], 0.0),
                        BAS_MAX(end[axis] - to[axis], 0.0));
      }
      if (fabs(before - n->safe[axis][0]) > 0.01 || fabs(after - n->safe[axis][1]) > 0.01) changed = true;
      n->safe[axis][0] = before;
      n->safe[axis][1] = after;
    }
  }
  return changed;
}

void ui_layout(spfx_ui *ui, ui_surface *surface) {
  solve(ui, surface);
  // Padding for the insets can move a box, which changes what it overlaps. Nested ones settle one by one.
  for (int round = 0; round < 4 && find_insets(surface); round++) solve(ui, surface);
  if (surface->reveal) {
    const ui_node *n = ui_node_by_id(surface, surface->reveal);
    surface->reveal = 0;
    if (n && ui_scroll_to(surface, n)) place(ui, surface);
  }
  ui_paint_order(ui, surface);
  for (int i = 0; i < surface->order.count; i++) {
    ui_node *n = ui_at(surface, surface->order.items[i]);
    if (n->decl.placed) n->decl.placed(ui, surface, n);
    if (!(n->decl.extent > 0)) continue;
    double from = n->scroll[UI_Y] - n->pad[UI_Y][0], to = from + n->size[UI_Y];
    if (BAS_MAX(from, 0.0) + 0.01 < n->decl.covered_from ||
        BAS_MIN(to, n->decl.extent) - 0.01 > n->decl.covered_to)
      surface->dirty = true;
  }
}
