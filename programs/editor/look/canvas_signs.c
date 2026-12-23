// The signs of problems in the scene, at the things that have them.
#include "look/canvas.h"

#define SIGN 24.0f // Its disc.
#define EDGE 4.0f  // A sign keeps this far from the view's edges, as long as its thing is in view.
#define MOST 20    // More would hide the scene. The pill counts them all.
#define KNOW 64    // So many things are looked at to find out whether there are more.

typedef struct sign {
  ses_item item;
  spfx_vec2 at; // Its upper left corner in the window, in points.
  size_t first; // The problem that its tooltip says.
  int count;
} sign;

// One for each thing in view. More than MOST: too many to show.
static int find(look *l, sign *signs) {
  int things = 0, seen = 0;
  for (size_t i = 0; i < l->problem_count; i++) {
    const ses_problem *p = &l->problems[i];
    uint64_t id = look_node_id(p->item);
    if (p->severity == SPFX_NOTE || !id) continue;
    int same = 0;
    while (same < things && look_node_id(signs[same].item) != id) same++;
    if (same == KNOW) return KNOW;
    if (same == things) signs[things++] = (sign){.item = p->item, .first = i};
    signs[same].count++;
  }
  float k = look_pixels_per_point(l);
  spfx_rect view = l->scene;
  for (int i = 0; i < things; i++) {
    ses_outline_shape shape;
    if (!ses_view_shape(l->ses, signs[i].item, &shape)) continue;
    spfx_rect r = {shape.bounds.x / k, shape.bounds.y / k, shape.bounds.w / k, shape.bounds.h / k};
    if (r.x >= view.x + view.w || r.y >= view.y + view.h || r.x + r.w <= view.x || r.y + r.h <= view.y)
      continue;
    sign s = signs[i];
    s.at.x = canvas_clamp(r.x + r.w - SIGN / 2, view.x + EDGE, view.x + view.w - EDGE - SIGN);
    s.at.y = canvas_clamp(r.y - SIGN / 2, view.y + EDGE, view.y + view.h - EDGE - SIGN);
    signs[seen++] = s;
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
                                     .flags = SPFX_UI_CLICKABLE | SPFX_UI_TABULAR,
                                     .anchor = SPFX_UI_TOP_LEFT,
                                     .offset = {roundf(s->at.x), roundf(s->at.y)},
                                     .width = {.kind = SPFX_UI_SIZE_FIT, .min = SIGN},
                                     .height = SPFX_UI_PT(SIGN)});
  if (!spfx_ui_get_signal(l->ui, spfx_ui_last_id(l->ui)).activated) return;
  l->wanted = s->item;
  look_ask(l, LOOK_DO_CHOOSE, 0);
}

void canvas_signs(look *l) {
  if (l->placing.name[0] || !l->trouble_count || l->scene.w <= 0) return;
  sign *signs = look_keep(l, KNOW * sizeof(*signs));
  int count = find(l, signs);
  for (int i = 0; i < count && count <= MOST; i++) show(l, &signs[i]);
}
