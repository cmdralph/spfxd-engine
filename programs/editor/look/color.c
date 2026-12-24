// A colour: a swatch with its number, and a picker behind it. In the picker one square holds how strong and
// how bright, one strip which colour, one how opaque.
#include "look/parts.h"

#include <stdio.h>

#define PICKER_W 208.0f
#define SQUARE_H 132.0f
#define STRIP_H  16.0f

typedef look_hsv hsv;

static float larger(float a, float b) {
  return a > b ? a : b;
}
static float smaller(float a, float b) {
  return a < b ? a : b;
}
static float unit(float v) {
  return v < 0 ? 0 : v > 1 ? 1 : v;
}

static hsv to_hsv(spfx_color c) {
  float top = larger(c.r, larger(c.g, c.b)), low = smaller(c.r, smaller(c.g, c.b)), span = top - low;
  hsv out = {0, top > 0 ? span / top : 0, top};
  if (span <= 0) return out;
  float h = top == c.r ? (c.g - c.b) / span : top == c.g ? 2 + (c.b - c.r) / span : 4 + (c.r - c.g) / span;
  out.h = (h < 0 ? h + 6 : h) / 6;
  return out;
}

static spfx_color to_color(hsv c, float alpha) {
  float at = c.h * 6, part[3];
  static const float shift[3] = {5, 3, 1};
  for (int i = 0; i < 3; i++) {
    float k = fmodf(shift[i] + at, 6);
    part[i] = c.v - c.v * c.s * larger(0, smaller(1, smaller(k, 4 - k)));
  }
  return (spfx_color){part[0], part[1], part[2], alpha};
}

// ---- Drawing ----

typedef struct ink { // What a callback needs, kept so that it lasts until the picture is made.
  spfx_color color;
  hsv at;
} ink;

static void draw_swatch(spfx_ui_draw *draw, spfx_rect r, void *user) {
  const ink *i = user;
  spfx_color edge = spfx_ui_draw_color(draw, SPFX_UI_C_BORDER_FIELD);
  spfx_color solid = i->color;
  solid.a = 1;
  spfx_ui_draw_rect(draw, r, solid, 4, 1, edge);
  if (i->color.a >= 1) return;
  // How opaque it is shows as a bar along the lower edge.
  spfx_rect bar = {r.x + 1, r.y + r.h - 4, r.w - 2, 3};
  spfx_ui_draw_rect(draw, bar, spfx_ui_draw_color(draw, SPFX_UI_C_SURFACE_1), 0, 0, edge);
  bar.w *= unit(i->color.a);
  spfx_ui_draw_rect(draw, bar, edge, 0, 0, edge);
}

static void draw_ring(spfx_ui_draw *draw, float x, float y, spfx_color inside) {
  spfx_color white = spfx_ui_draw_color(draw, SPFX_UI_C_OVERLAY),
             dark = spfx_ui_draw_color(draw, SPFX_UI_C_OVERLAY_EDGE);
  spfx_ui_draw_rect(draw, (spfx_rect){x - 7, y - 7, 14, 14}, dark, 7, 0, dark);
  spfx_ui_draw_rect(draw, (spfx_rect){x - 6, y - 6, 12, 12}, inside, 6, 2, white);
}

static void draw_square(spfx_ui_draw *draw, spfx_rect r, void *user) {
  const ink *i = user;
  const spfx_color clear = {0, 0, 0, 0}, black = {0, 0, 0, 1}, white = {1, 1, 1, 1};
  spfx_ui_draw_gradient(draw, r, white, to_color((hsv){i->at.h, 1, 1}, 1), false);
  spfx_ui_draw_gradient(draw, r, clear, black, true);
  spfx_color inside = i->color;
  inside.a = 1;
  draw_ring(draw, r.x + i->at.s * r.w, r.y + (1 - i->at.v) * r.h, inside);
}

static void draw_hues(spfx_ui_draw *draw, spfx_rect r, void *user) {
  const ink *i = user;
  for (int part = 0; part < 6; part++) {
    spfx_rect piece = {r.x + r.w * (float)part / 6, r.y, r.w / 6, r.h};
    spfx_ui_draw_gradient(draw, piece, to_color((hsv){(float)part / 6, 1, 1}, 1),
                          to_color((hsv){(float)(part + 1) / 6, 1, 1}, 1), false);
  }
  draw_ring(draw, r.x + i->at.h * r.w, r.y + r.h / 2, to_color((hsv){i->at.h, 1, 1}, 1));
}

// ---- Picking ----

static ink *keep_ink(look *l, spfx_color color, hsv at) {
  ink *out = look_keep(l, sizeof(*out));
  *out = (ink){color, at};
  return out;
}

// A place in a box that follows the pointer. True while it is held, and once more when it is let go.
static bool follow(look *l, const char *name, const spfx_ui_box *box, spfx_vec2 *at, bool *done) {
  spfx_ui_box b = *box;
  b.id = name;
  b.label = name;
  b.flags = SPFX_UI_CLICKABLE;
  b.cursor = SPFX_UI_CURSOR_CROSSHAIR;
  spfx_ui_leaf(l->ui, &b);
  spfx_ui_id id = spfx_ui_last_id(l->ui);
  spfx_ui_signal s = spfx_ui_get_signal(l->ui, id);
  bool *held = spfx_ui_state(l->ui, id, sizeof(bool));
  if (!held || !(s.held || s.pressed || *held)) return false;
  spfx_rect r = spfx_ui_rect_of(l->ui, id);
  if (r.w > 0 && r.h > 0) *at = (spfx_vec2){unit(s.pointer.x / r.w), unit(s.pointer.y / r.h)};
  *done = *held && !s.held && !s.pressed;
  *held = !*done;
  return true;
}

static void picker(look *l, const look_prop *p, spfx_color now) {
  // A grey has no hue of its own, so the last one is remembered while the picker is open.
  hsv *kept = &l->picked, at = to_hsv(now);
  if (at.s > 0 && at.v > 0) kept->h = fabsf(at.h - kept->h) < 0.999f ? at.h : kept->h;
  if (at.v > 0) kept->s = at.s;
  at = (hsv){kept->h, kept->s, at.v};
  spfx_vec2 to;
  bool done = false, moved = false;
  if (follow(l, "How strong and how bright",
             &(spfx_ui_box){.width = SPFX_UI_PT(PICKER_W),
                            .height = SPFX_UI_PT(SQUARE_H),
                            .draw = draw_square,
                            .draw_user = keep_ink(l, now, at)},
             &to, &done)) {
    at.s = kept->s = to.x;
    at.v = 1 - to.y;
    moved = true;
  }
  if (follow(l, "Which color",
             &(spfx_ui_box){.width = SPFX_UI_PT(PICKER_W),
                            .height = SPFX_UI_PT(STRIP_H),
                            .draw = draw_hues,
                            .draw_user = keep_ink(l, now, at)},
             &to, &done)) {
    at.h = kept->h = to.x;
    moved = true;
  }
  if (moved) {
    spfx_color c = to_color(at, now.a);
    ses_property_set_parts(l->ses, &p->p, &c, 7, done ? SES_EDIT_DONE : SES_EDIT_LIVE); // Not how opaque.
  }
  double alpha = (double)now.a * 100;
  uint32_t phases =
      spfx_ui_number(l->ui, "Opaque", &alpha,
                     &(spfx_ui_number_desc){.box = {.width = SPFX_UI_PT(PICKER_W),
                                                    .flags = p->mixed_parts & 8 ? SPFX_UI_MIXED : 0},
                                            .max = 100,
                                            .step = 1,
                                            .prefix = "Opaque",
                                            .unit = "%"});
  if (phases & (SPFX_UI_EDIT_CHANGED | SPFX_UI_EDIT_COMMITTED | SPFX_UI_EDIT_CANCELLED)) {
    now.a = (float)alpha / 100;
    ses_property_set_parts(l->ses, &p->p, &now, 8,
                           phases & SPFX_UI_EDIT_CANCELLED   ? SES_EDIT_CANCEL
                           : phases & SPFX_UI_EDIT_COMMITTED ? SES_EDIT_DONE
                                                             : SES_EDIT_LIVE);
  }
}

static int byte_of(float v) {
  return (int)lroundf(unit(v) * 255);
}

void look_color(look *l, const look_prop *p, look_shape shape) {
  spfx_color now;
  memcpy(&now, p->value, sizeof(now));
  ink *shown = keep_ink(l, now, (hsv){0});
  float size = spfx_ui_points(l->ui, SPFX_UI_N_MARK);
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = p->p.key,
                                      .label = p->p.label,
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_XS),
                                      .width = shape == LOOK_IN_SENTENCE ? (spfx_ui_size){0} : SPFX_UI_GROW});
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "swatch",
                                     .label = look_text(l, "%s, choose", p->p.label),
                                     .role = SPFX_UI_ROLE_BUTTON,
                                     .flags = SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE,
                                     .cursor = SPFX_UI_CURSOR_HAND,
                                     .width = SPFX_UI_PT(size * 1.5f),
                                     .height = SPFX_UI_PT(size),
                                     .draw = draw_swatch,
                                     .draw_user = shown});
  if (spfx_ui_get_signal(l->ui, spfx_ui_last_id(l->ui)).activated) spfx_ui_popup_open(l->ui, "color");

  char text[16];
  if (now.a >= 1)
    snprintf(text, sizeof(text), "#%02x%02x%02x", byte_of(now.r), byte_of(now.g), byte_of(now.b));
  else
    snprintf(text, sizeof(text), "#%02x%02x%02x%02x", byte_of(now.r), byte_of(now.g), byte_of(now.b),
             byte_of(now.a));
  uint16_t style = shape == LOOK_IN_CELL       ? l->classes[p->live ? LOOK_CELL_CHANGED : LOOK_CELL]
                   : shape == LOOK_IN_SENTENCE ? l->classes[p->live ? LOOK_WORD_CHANGED : LOOK_WORD]
                                               : 0;
  uint32_t phases = spfx_ui_field(
      l->ui, "number", text, sizeof(text),
      &(spfx_ui_field_desc){
          .box = {.label = p->p.label,
                  .style = style,
                  .width = shape == LOOK_IN_SENTENCE ? SPFX_UI_PT(96) : SPFX_UI_GROW,
                  .height = shape == LOOK_IN_SENTENCE ? SPFX_UI_PT(LOOK_SAYS_H) : (spfx_ui_size){0},
                  .flags = SPFX_UI_TABULAR | (p->mixed ? SPFX_UI_MIXED : 0)},
          .select_all_on_focus = true});
  if (phases) {
    // It counts while it is typed, because a click in the scene takes the field away before it can say that
    // it is done. What isn't a colour yet, or no longer, changes nothing.
    char quoted[24];
    spfx_color to = now;
    snprintf(quoted, sizeof(quoted), "\"%s%s\"", text[0] == '#' ? "" : "#", text);
    if (!spfx_property_parse(&p->p, quoted, &to)) {
      look_untell(l, p);
      phases &= ~(uint32_t)SPFX_UI_EDIT_CHANGED;
    }
    look_tell(l, p, phases, &to, SES_WHOLE);
  }
  if (spfx_ui_popup_begin(l->ui, "color",
                          &(spfx_ui_box){.gap = LOOK_TOKEN(SPACE_S),
                                         .pad_x = LOOK_TOKEN(SPACE_M),
                                         .pad_y = LOOK_TOKEN(SPACE_M)})) {
    picker(l, p, now);
    spfx_ui_popup_end(l->ui);
  }
  spfx_ui_end(l->ui);
}
