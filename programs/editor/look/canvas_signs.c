// The signs of problems in the scene, at the things that have them.
#include "look/canvas.h"

#define SIGN  24.0f // Its disc.
#define APART 4.0f  // Between two, one of which made room for the other.
#define EDGE  4.0f  // A sign keeps this far from the view's edges, as long as its thing is in view.
#define ROUND 0.71f // Where an oval that fills a box is halfway between two of its sides.

typedef struct sign {
  ses_item item;
  spfx_vec2 at; // Its upper left corner in the window, in points.
  size_t order; // Of its thing in the outline.
  size_t first; // The problem that its tooltip says.
  int count;
} sign;

// How far from the middle of a thing its sign has its own, across or down. A picture is most often empty at
// its corners: a glow, a tree, an animal. There a sign hangs in the air and seems to belong to what is behind
// it, so it stands on the oval within the bounds. A small thing has it at its corner, or it would be covered.
static float outwards(float half) {
  return fminf(half, fmaxf(half * ROUND, SIGN));
}

// Its place, if the thing is in view.
static bool placed(look *l, sign *s) {
  ses_outline_shape shape;
  if (!ses_view_shape(l->ses, s->item, &shape)) return false;
  float k = look_pixels_per_point(l);
  spfx_rect view = l->scene;
  spfx_rect r = {shape.bounds.x / k, shape.bounds.y / k, shape.bounds.w / k, shape.bounds.h / k};
  if (r.x >= view.x + view.w || r.y >= view.y + view.h || r.x + r.w <= view.x || r.y + r.h <= view.y)
    return false;
  float x = r.x + r.w / 2 + outwards(r.w / 2), y = r.y + r.h / 2 - outwards(r.h / 2);
  s->at.x = canvas_clamp(x - SIGN / 2, view.x + EDGE, view.x + view.w - EDGE - SIGN);
  s->at.y = canvas_clamp(y - SIGN / 2, view.y + EDGE, view.y + view.h - EDGE - SIGN);
  return true;
}

// Whether one hides more than half of the other. With any overlap as the rule they would jump while zooming.
static const sign *hides(const sign *signs, int count, spfx_vec2 at) {
  for (int i = 0; i < count; i++)
    if (fabsf(signs[i].at.x - at.x) < SIGN / 2 && fabsf(signs[i].at.y - at.y) < SIGN / 2) return &signs[i];
  return NULL;
}

// A thing that shows nothing itself has the outline, and so the corner, of what lies in it. The later sign
// goes below the earlier one, or up from its corner where the view ends.
static void make_room(const look *l, const sign *signs, int count, sign *s) {
  float lowest = l->scene.y + l->scene.h - EDGE - SIGN, y = s->at.y;
  const sign *other;
  while ((other = hides(signs, count, s->at)) && other->at.y + SIGN + APART <= lowest)
    s->at.y = other->at.y + SIGN + APART;
  if (!other) return;
  s->at.y = y;
  while ((other = hides(signs, count, s->at))) s->at.y = other->at.y - SIGN - APART;
}

// As in the outline, so that a parent is on top and none moves when a new problem comes.
static int by_order(const void *a, const void *b) {
  size_t x = ((const sign *)a)->order, y = ((const sign *)b)->order;
  return (x > y) - (x < y);
}

// One for each thing in view. More than LOOK_SIGNS: too many to show.
static int find(look *l, sign *signs) {
  int seen = 0;
  size_t met = 0;
  struct {
    uint64_t id;
    int sign; // -1: out of view.
  } *things = look_keep(l, l->problem_count * sizeof(*things));
  for (size_t i = 0; i < l->problem_count; i++) {
    const ses_problem *p = &l->problems[i];
    uint64_t id = look_node_id(p->item);
    if (p->severity == SPFX_NOTE || !id) continue;
    size_t same = 0;
    while (same < met && things[same].id != id) same++;
    if (same == met) {
      const look_node *node = look_node_of(l, id);
      sign s = {.item = p->item, .first = i, .order = node ? (size_t)(node - l->nodes) : SIZE_MAX};
      things[met].id = id;
      things[met++].sign = placed(l, &s) ? seen : -1;
      if (things[same].sign >= 0) {
        if (seen == LOOK_SIGNS) return seen + 1;
        signs[seen++] = s;
      }
    }
    if (things[same].sign >= 0) signs[things[same].sign].count++;
  }
  return seen;
}

static void show(look *l, const sign *s) {
  const char *what = l->problems[s->first].what, *said = what;
  if (s->count > 1) said = look_text(l, "%s And %d more.", what, s->count - 1);
  // F8 is the way there by the keyboard. Tab would stop at places that nobody can foresee.
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "sign",
                                     .key = look_node_id(s->item),
                                     .label = said,
                                     .tip = said,
                                     .role = SPFX_UI_ROLE_BUTTON,
                                     .style = l->classes[LOOK_SIGN],
                                     .icon = SPFX_UI_ICON_PROBLEM,
                                     .text = s->count > 1 ? look_text(l, "%d", s->count) : NULL,
                                     .justify = SPFX_UI_CENTER,
                                     .text_align = SPFX_UI_CENTER,
                                     .gap = SPFX_UI_PT(2),
                                     .cursor = SPFX_UI_CURSOR_HAND,
                                     // The wheel and every other button are for the scene, also here.
                                     // Its click is taken by look_sign_at.
                                     .flags = SPFX_UI_PASSTHROUGH | SPFX_UI_TABULAR,
                                     .anchor = SPFX_UI_TOP_LEFT,
                                     .offset = {roundf(s->at.x), roundf(s->at.y)},
                                     .width = {.kind = SPFX_UI_SIZE_FIT, .min = SIGN},
                                     .height = SPFX_UI_PT(SIGN)});
  l->signs[l->sign_count++] = (look_sign){s->item, spfx_ui_last_id(l->ui)};
}

void canvas_signs(look *l) {
  if (l->placing.name[0] || !l->trouble_count || l->scene.w <= 0) return;
  sign *signs = look_keep(l, LOOK_SIGNS * sizeof(*signs));
  int count = find(l, signs);
  if (count > LOOK_SIGNS) return;
  qsort(signs, (size_t)count, sizeof(*signs), by_order);
  for (int i = 0; i < count; i++) {
    make_room(l, signs, i, &signs[i]);
    show(l, &signs[i]);
  }
}

const ses_item *look_sign_at(const look *l, spfx_vec2 pixel) {
  float k = look_pixels_per_point(l), x = pixel.x / k, y = pixel.y / k;
  for (int i = l->sign_count; i-- > 0;) { // The last one lies on top.
    spfx_rect r = spfx_ui_rect_of(l->ui, l->signs[i].box);
    if (x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h) return &l->signs[i].item;
  }
  return NULL;
}
