// From the final layout to a draw list: what each box looks like in its state, and the drawing functions that
// callbacks use. Everything here ends up on whole device pixels, so edges are sharp at any scale.
#include "ui/icons.h"
#include "ui/internal.h"
#include "ui/widgets.h"

#define RADIUS_MAX 4096.0f // Pixels. More than any box needs, and small enough to compute with.
#define WIDTH_MAX  63.0f   // Pixels of a border or line, stored in quarters in a byte.

// Scrollbars, from the design: points, and shares of TEXT_MUTED.
#define BAR_WIDTH    6.0f // At rest. Under the pointer it fills the SCROLLBAR token but for the margin.
#define BAR_MARGIN   2.0f
#define BAR_REST     0.35f
#define BAR_REACTING 0.6f

#define LINK_LINE  2.0f      // From the baseline to a link's line.
#define DASHES_MAX 100000.0f // Pieces of one path.

// ---- Colours ----

static float share(float v) {
  return v > 0 ? BAS_MIN(v, 1.0f) : 0; // Zero for NaN.
}

static uint8_t to_byte(float v) {
  return (uint8_t)(share(v) * 255.0f + 0.5f);
}

static void store_color(const spfx_ui_draw *draw, uint8_t out[4], spfx_color c) {
  out[0] = to_byte(c.r);
  out[1] = to_byte(c.g);
  out[2] = to_byte(c.b);
  out[3] = to_byte(c.a * draw->alpha);
}

// Colours are blended as they are displayed, like everything in the UI.
static spfx_color weighted(spfx_color a, float weight_a, spfx_color b, float weight_b) {
  float alpha = weight_a + weight_b;
  if (!(alpha > 0)) return (spfx_color){0};
  return (spfx_color){(a.r * weight_a + b.r * weight_b) / alpha, (a.g * weight_a + b.g * weight_b) / alpha,
                      (a.b * weight_a + b.b * weight_b) / alpha, alpha};
}

static spfx_color over(spfx_color top, spfx_color under) {
  return weighted(top, top.a, under, under.a * (1 - top.a));
}

static spfx_color mix(spfx_color from, spfx_color to, float t) {
  if (t <= 0) return from;
  return t >= 1 ? to : weighted(from, from.a * (1 - t), to, to.a * t);
}

// ---- Quads ----

static float to_px(const spfx_ui_draw *draw, float points) {
  return points * draw->surface->scale;
}

// NULL if none of it shows. Good until the next quad.
static ui_quad *push(spfx_ui_draw *draw, ui_quad_kind kind, const float rect[4]) {
  const uint16_t *clip = draw->clip;
  // Written so that NaN shows nothing.
  if (!(rect[2] > rect[0]) || !(rect[3] > rect[1]) || !(draw->alpha > 0)) return NULL;
  if (!(rect[2] > (float)clip[0]) || !(rect[3] > (float)clip[1]) || !(rect[0] < (float)clip[2]) ||
      !(rect[1] < (float)clip[3]))
    return NULL;
  ui_surface *s = draw->surface;
  if (!s->cmds.count) BAS_PUSH(draw->ui->allocator, &s->cmds, (ui_cmd){0});
  ui_quad quad = {.kind = (uint8_t)kind};
  memcpy(quad.rect, rect, sizeof(quad.rect));
  memcpy(quad.clip, clip, sizeof(quad.clip));
  BAS_PUSH(draw->ui->allocator, &s->quads, quad);
  s->cmds.items[s->cmds.count - 1].count++;
  return &s->quads.items[s->quads.count - 1];
}

// The rectangle on whole pixels. What has a size keeps at least one, so a thin line never vanishes.
static void snap(const spfx_ui_draw *draw, spfx_rect r, float out[4]) {
  out[0] = roundf(to_px(draw, r.x));
  out[1] = roundf(to_px(draw, r.y));
  out[2] = roundf(to_px(draw, r.x + r.w));
  out[3] = roundf(to_px(draw, r.y + r.h));
  if (r.w > 0 && out[2] <= out[0]) out[2] = out[0] + 1;
  if (r.h > 0 && out[3] <= out[1]) out[3] = out[1] + 1;
}

// Whole pixels, at least one if there is a border at all.
static float border_px(const spfx_ui_draw *draw, float points) {
  return points > 0 ? BAS_MIN(BAS_MAX(roundf(to_px(draw, points)), 1.0f), WIDTH_MAX) : 0;
}

static void round_corners(ui_quad *quad, float radius_px) {
  float most = BAS_MIN(quad->rect[2] - quad->rect[0], quad->rect[3] - quad->rect[1]) / 2;
  float radius = radius_px > 0 ? BAS_MIN(BAS_MIN(radius_px, most), RADIUS_MAX) : 0;
  for (int i = 0; i < 4; i++) quad->radius[i] = radius;
}

static ui_quad *push_box(spfx_ui_draw *draw, const float rect[4], spfx_color fill, float radius_px,
                         float border, spfx_color edge) {
  bool edged = border > 0 && edge.a > 0;
  if (!(fill.a > 0) && !edged) return NULL;
  ui_quad *quad = push(draw, UI_QUAD_BOX, rect);
  if (!quad) return NULL;
  store_color(draw, quad->color, fill);
  store_color(draw, quad->color2, fill);
  round_corners(quad, radius_px);
  if (!edged) return quad;
  store_color(draw, quad->border_color, edge);
  quad->border = (uint8_t)(border * 4);
  return quad;
}

static void push_shadow(spfx_ui_draw *draw, const float rect[4], float radius_px, float spread_px) {
  spfx_color color = ui_color(draw->ui, SPFX_UI_C_SHADOW);
  float spread = roundf(BAS_MIN(spread_px, 255.0f)), down = roundf(spread / 4);
  if (!(spread >= 1) || !(color.a > 0)) return;
  float at[4] = {rect[0], rect[1] + down, rect[2], rect[3] + down};
  float reach[4] = {at[0] - spread, at[1] - spread, at[2] + spread, at[3] + spread};
  ui_quad *quad = push(draw, UI_QUAD_SHADOW, reach);
  if (!quad) return;
  memcpy(quad->rect, at, sizeof(quad->rect)); // The shader adds the spread again.
  store_color(draw, quad->color, color);
  round_corners(quad, radius_px);
  quad->softness = (uint8_t)spread;
  quad->border = (uint8_t)down;
}

static void push_line(spfx_ui_draw *draw, const float ends[4], float width_px, spfx_color color) {
  float out = width_px / 2 + 1; // One more pixel for the soft edge.
  float rect[4] = {floorf(BAS_MIN(ends[0], ends[2]) - out), floorf(BAS_MIN(ends[1], ends[3]) - out),
                   ceilf(BAS_MAX(ends[0], ends[2]) + out), ceilf(BAS_MAX(ends[1], ends[3]) + out)};
  ui_quad *quad = push(draw, UI_QUAD_LINE, rect);
  if (!quad) return;
  store_color(draw, quad->color, color);
  memcpy(quad->radius, ends, sizeof(quad->radius));
  quad->softness = (uint8_t)(width_px * 4 + 0.5f);
}

static void push_image(spfx_ui_draw *draw, spfx_texture texture, const float rect[4], const float uv[4],
                       float radius_px, spfx_color tint) {
  if (!texture.id || !(tint.a > 0)) return;
  ui_surface *s = draw->surface;
  ui_quad *quad = push(draw, UI_QUAD_IMAGE, rect);
  if (!quad) return;
  store_color(draw, quad->color, tint);
  for (int i = 0; i < 4; i++) quad->uv[i] = (uint16_t)(share(uv[i]) * 65535.0f + 0.5f);
  round_corners(quad, radius_px);
  // Quads that need no texture are drawn with whichever is bound.
  ui_cmd *cmd = &s->cmds.items[s->cmds.count - 1];
  if (!cmd->image.id) cmd->image = texture;
  if (cmd->image.id == texture.id) return;
  cmd->count--;
  ui_cmd next = {.image = texture, .first = cmd->first + cmd->count, .count = 1};
  BAS_PUSH(draw->ui->allocator, &s->cmds, next);
}

static void store_uv(ui_quad *quad, const txt_glyph *g) {
  quad->uv[0] = g->u;
  quad->uv[1] = g->v;
  quad->uv[2] = (uint16_t)(g->u + g->uw);
  quad->uv[3] = (uint16_t)(g->v + g->vh);
}

static void push_layout(spfx_ui_draw *draw, const txt_layout *layout, float x, float y, spfx_color color) {
  if (!(color.a > 0) || !(draw->alpha > 0) || !isfinite(x) || !isfinite(y)) return;
  spfx_allocator a = draw->ui->allocator;
  txt_glyph few[512], *glyphs = few, *many = NULL;
  int count = txt_layout_glyphs(draw->ui->text, layout, x, y, few, BAS_COUNT(few)), room = 0;
  if (count > BAS_COUNT(few)) {
    room = count;
    glyphs = many = BAS_NEW_ARRAY(a, txt_glyph, room);
    // The second look can empty the atlas and begin again, and then find fewer.
    count = BAS_MIN(txt_layout_glyphs(draw->ui->text, layout, x, y, many, room), room);
  }
  // Most of what a screen draws is letters, so what they share is worked out once.
  ui_quad letter = {.kind = UI_QUAD_GLYPH};
  memcpy(letter.clip, draw->clip, sizeof(letter.clip));
  store_color(draw, letter.color, color);
  float clip[4];
  for (int i = 0; i < 4; i++) clip[i] = (float)draw->clip[i];
  ui_surface *s = draw->surface;
  if (!s->cmds.count) BAS_PUSH(a, &s->cmds, (ui_cmd){0});
  BAS_RESERVE(a, &s->quads, s->quads.count + count);
  int before = s->quads.count;
  for (int i = 0; i < count; i++) {
    const txt_glyph *g = &glyphs[i];
    float right = g->x + g->w, bottom = g->y + g->h;
    if (!(right > clip[0]) || !(bottom > clip[1]) || !(g->x < clip[2]) || !(g->y < clip[3])) continue;
    ui_quad *quad = &s->quads.items[s->quads.count++];
    *quad = letter;
    quad->rect[0] = g->x;
    quad->rect[1] = g->y;
    quad->rect[2] = right;
    quad->rect[3] = bottom;
    store_uv(quad, g);
  }
  s->cmds.items[s->cmds.count - 1].count += (uint32_t)(s->quads.count - before);
  if (many) BAS_FREE_ARRAY(a, many, room);
}

// ---- Drawing for callbacks ----

void spfx_ui_draw_rect(spfx_ui_draw *draw, spfx_rect rect, spfx_color fill, float radius, float border_width,
                       spfx_color border) {
  float r[4];
  snap(draw, rect, r);
  push_box(draw, r, fill, to_px(draw, radius), border_px(draw, border_width), border);
}

void spfx_ui_draw_gradient(spfx_ui_draw *draw, spfx_rect rect, spfx_color from, spfx_color to, bool down) {
  float r[4];
  snap(draw, rect, r);
  ui_quad *quad = push(draw, UI_QUAD_BOX, r);
  if (!quad) return;
  store_color(draw, quad->color, from);
  store_color(draw, quad->color2, to);
  quad->softness = !down;
}

// A position across a line of this width at which the line covers whole pixels instead of two halves.
static float sharpen(float at, float width) {
  return roundf(at - width / 2) + width / 2;
}

static spfx_vec2 point_px(const spfx_ui_draw *draw, spfx_vec2 p, float level_width) {
  spfx_vec2 out = {to_px(draw, p.x), to_px(draw, p.y)};
  if (level_width > 0) out = (spfx_vec2){sharpen(out.x, level_width), sharpen(out.y, level_width)};
  return out;
}

void spfx_ui_draw_path(spfx_ui_draw *draw, const spfx_vec2 *points, int count, float width, spfx_color color,
                       float dash, float space) {
  if (!(width > 0) || !(color.a > 0) || count < 1) return;
  float w = BAS_MIN(BAS_MAX(to_px(draw, width), 1.0f), WIDTH_MAX), length = 0;
  bool level = true; // Every piece is, so all of them can sit on whole pixels and still meet.
  for (int i = 1; i < count; i++) {
    level = level && (points[i].x == points[i - 1].x || points[i].y == points[i - 1].y);
    length += to_px(draw, hypotf(points[i].x - points[i - 1].x, points[i].y - points[i - 1].y));
  }
  if (!isfinite(length)) return;
  if (level) w = roundf(w);
  // The round ends belong to a dash, so it is as long as asked for and the space stays open.
  float on = BAS_MAX(to_px(draw, dash) - w, 0.0f), period = on + w + BAS_MAX(to_px(draw, space), 0.0f);
  bool dashed = dash > 0 && space > 0 && length / period < DASHES_MAX;
  spfx_vec2 a = point_px(draw, points[0], level ? w : 0);
  if (count == 1) push_line(draw, (float[4]){a.x, a.y, a.x, a.y}, w, color);
  float phase = 0; // How far into a dash and the space after it the piece begins.
  for (int i = 1; i < count; i++) {
    spfx_vec2 b = point_px(draw, points[i], level ? w : 0);
    float piece = hypotf(b.x - a.x, b.y - a.y);
    if (!dashed) {
      push_line(draw, (float[4]){a.x, a.y, b.x, b.y}, w, color);
    } else if (piece > 0) {
      float dx = (b.x - a.x) / piece, dy = (b.y - a.y) / piece;
      for (int k = 0; (float)k * period - phase < piece; k++) {
        float start = (float)k * period - phase, from = BAS_MAX(start, 0.0f), to = BAS_MIN(start + on, piece);
        if (to >= from)
          push_line(draw, (float[4]){a.x + dx * from, a.y + dy * from, a.x + dx * to, a.y + dy * to}, w,
                    color);
      }
      phase = fmodf(phase + piece, period);
    }
    a = b;
  }
}

void spfx_ui_draw_line(spfx_ui_draw *draw, spfx_vec2 a, spfx_vec2 b, float width, spfx_color color) {
  spfx_ui_draw_path(draw, (spfx_vec2[2]){a, b}, 2, width, color, 0, 0);
}

void spfx_ui_draw_image(spfx_ui_draw *draw, spfx_texture texture, spfx_rect rect, spfx_rect uv,
                        spfx_color tint) {
  float r[4], part[4] = {uv.x, uv.y, uv.x + uv.w, uv.y + uv.h};
  if (uv.w == 0 && uv.h == 0) {
    part[0] = part[1] = 0;
    part[2] = part[3] = 1;
  }
  snap(draw, rect, r);
  push_image(draw, texture, r, part, 0, tint);
}

float spfx_ui_draw_text(spfx_ui_draw *draw, spfx_vec2 position, const char *utf8, float size,
                        spfx_color color) {
  const spfx_ui *ui = draw->ui;
  if (!utf8 || !(size > 0)) return 0;
  float points = size * (ui->scheme->prefs.text_scale > 0 ? ui->scheme->prefs.text_scale : 1);
  points = BAS_MIN(BAS_MAX(points, 1.0f), 1000.0f);
  const txt_layout *layout = txt_layout_get(ui->text, &(txt_layout_desc){.text = bas_str(utf8),
                                                                         .font = {ui->scheme->theme.font},
                                                                         .px = points * draw->surface->scale,
                                                                         .points = points});
  ui_draw_layout(draw, layout, position, color);
  return txt_layout_size(layout).width / draw->surface->scale;
}

spfx_color spfx_ui_draw_color(const spfx_ui_draw *draw, spfx_ui_color token) {
  return ui_color(draw->ui, token);
}

void ui_draw_layout(spfx_ui_draw *draw, const txt_layout *layout, spfx_vec2 top_left, spfx_color color) {
  push_layout(draw, layout, roundf(to_px(draw, top_left.x)), roundf(to_px(draw, top_left.y)), color);
}

static void fill_icon(void *user, int w, int h, uint8_t *coverage) {
  (void)h;
  ui_icon_coverage(*(const spfx_ui_icon *)user, w, coverage);
}

void spfx_ui_draw_icon(spfx_ui_draw *draw, spfx_ui_icon icon, spfx_vec2 position, float size,
                       spfx_color color) {
  if ((unsigned)icon >= SPFX_UI_ICON_COUNT || icon == SPFX_UI_ICON_NONE || !(color.a > 0)) return;
  float side = roundf(to_px(draw, size)), x = roundf(to_px(draw, position.x));
  float y = roundf(to_px(draw, position.y));
  if (!(side >= 1) || !(side <= 65535)) return;
  int px = (int)BAS_MIN(side, (float)UI_ICON_MAX_PX); // Larger ones are drawn at that size and scaled.
  uint64_t key = bas_hash_u64((uint64_t)icon << 32 | (uint64_t)px);
  txt_glyph at;
  if (!txt_atlas_picture(draw->ui->text, key, px, px, fill_icon, &icon, &at)) return;
  ui_quad *quad = push(draw, UI_QUAD_GLYPH, (float[4]){x, y, x + side, y + side});
  if (!quad) return;
  store_color(draw, quad->color, color);
  store_uv(quad, &at);
  quad->shape = 1; // The extra weight is for letters.
}

void ui_draw_icon(spfx_ui_draw *draw, spfx_ui_icon icon, spfx_rect rect, spfx_color color) {
  float side = BAS_MIN(rect.w, rect.h);
  spfx_vec2 at = {rect.x + (rect.w - side) / 2, rect.y + (rect.h - side) / 2};
  spfx_ui_draw_icon(draw, icon, at, side, color);
}

// ---- What a box looks like ----

typedef struct look {
  spfx_color fill, text, border;
} look;

static spfx_color ink(const spfx_ui *ui, spfx_ui_ink ink, spfx_color otherwise) {
  if (ink.token) return ui_color(ui, (spfx_ui_color)ink.token);
  return ink.color.a > 0 ? ink.color : otherwise;
}

static look look_in(const spfx_ui *ui, const spfx_ui_look *l, look otherwise) {
  return (look){ink(ui, l->fill, otherwise.fill), ink(ui, l->text, otherwise.text),
                ink(ui, l->border, otherwise.border)};
}

static look blend(look from, look to, float t) {
  return (look){mix(from.fill, to.fill, t), mix(from.text, to.text, t), mix(from.border, to.border, t)};
}

// Where typing goes is always worth showing; other boxes show the focus only to those who use keys.
static bool shows_focus(const ui_surface *s, const ui_node *node) {
  bool typed_in = node->decl.widget == UI_W_FIELD || node->decl.widget == UI_W_NUMBER;
  return s->focus == node->id && (s->focus_visible || typed_in);
}

static bool is_link(const ui_node *node) {
  return node->decl.box.style == SPFX_UI_STYLE_LINK;
}

// The look under the pointer: the style's own, or the normal one under the theme's washes.
static look react(const spfx_ui_draw *draw, const ui_node *node, const spfx_ui_style *style, look normal) {
  const spfx_ui *ui = draw->ui;
  look hover = normal, press = normal, out = normal;
  if (!is_link(node)) { // Words in a sentence don't become a button; their line answers.
    hover.fill = over(ui_color(ui, SPFX_UI_C_HOVER), normal.fill);
    press.fill = over(ui_color(ui, SPFX_UI_C_PRESSED), normal.fill);
  }
  if (node->hover_t > 0) out = blend(out, look_in(ui, &style->hover, hover), node->hover_t);
  // Holding the button in a field selects text, which has to stay readable for as long as that takes.
  if (node->press_t > 0 && node->decl.widget != UI_W_FIELD && !is_link(node))
    out = blend(out, look_in(ui, &style->pressed, press), node->press_t);
  // One strong edge at a time: the ring is that edge now.
  if (style->normal.border.token && !is_link(node) && shows_focus(draw->surface, node))
    out.border = ui_color(ui, SPFX_UI_C_BORDER);
  return out;
}

static look look_of(const spfx_ui_draw *draw, const ui_node *node, spfx_color inherited) {
  const spfx_ui *ui = draw->ui;
  const spfx_ui_style *style = ui_style_of(ui, node);
  ui_widget widget = (ui_widget)node->decl.widget;
  look l = look_in(ui, &style->normal, (look){.text = inherited});
  if ((node->decl.state & UI_IS_SELECTED) && widget != UI_W_TAB) // Tabs show it with a line.
    l.fill = over(ink(ui, ui->styles.items[SPFX_UI_STYLE_SELECTED].style.normal.fill, l.fill), l.fill);
  if (node->disabled) return look_in(ui, &style->disabled, l);
  // A check box answers with its square and a slider with its handle, and a plain box doesn't answer at all.
  if (!(node->decl.box.flags & SPFX_UI_CLICKABLE) || widget == UI_W_CHECKBOX || widget == UI_W_SLIDER)
    return l;
  return react(draw, node, style, l);
}

static void draw_checkbox(spfx_ui_draw *draw, const ui_node *node, spfx_rect at, spfx_color text) {
  const spfx_ui *ui = draw->ui;
  const spfx_ui_style *field = &ui->styles.items[SPFX_UI_STYLE_FIELD].style;
  const spfx_ui_style *primary = &ui->styles.items[SPFX_UI_STYLE_PRIMARY].style;
  bool mixed = node->decl.box.flags & SPFX_UI_MIXED;
  bool on = mixed || (node->decl.state & UI_IS_CHECKED);
  look square = look_in(ui, &field->normal, (look){.text = text});
  if (node->disabled) {
    square = look_in(ui, &field->disabled, square);
  } else {
    // An empty square has nothing but its edge to be found by.
    square.border = ui_color(ui, SPFX_UI_C_BORDER_FIELD);
    if (on) square = look_in(ui, &primary->normal, (look){.text = text});
    square = react(draw, node, on ? primary : field, square);
  }
  spfx_ui_draw_rect(draw, at, square.fill, spfx_ui_points(ui, SPFX_UI_N_RADIUS_S),
                    ui_points(ui, field->border_width), square.border);
  if (on) ui_draw_icon(draw, mixed ? SPFX_UI_ICON_DASH : SPFX_UI_ICON_CHECK, at, square.text);
}

// ---- One box ----

static void clip_to(spfx_ui_draw *draw, spfx_rect r) {
  float px[4];
  snap(draw, r, px);
  for (int i = 0; i < 4; i++)
    draw->clip[i] = (uint16_t)(px[i] > 0 ? BAS_MIN(px[i], 65535.0f) : 0.0f); // Zero for NaN.
}

static void clip_further(spfx_ui_draw *draw, spfx_rect r) {
  spfx_ui_draw inner = *draw;
  clip_to(&inner, r);
  for (int i = 0; i < 2; i++) {
    draw->clip[i] = BAS_MAX(draw->clip[i], inner.clip[i]);
    draw->clip[i + 2] = BAS_MIN(draw->clip[i + 2], inner.clip[i + 2]);
  }
}

static bool shows(const ui_node *node) {
  const spfx_rect *r = &node->rect, *c = &node->clip;
  return r->w > 0 && r->h > 0 && c->w > 0 && c->h > 0 && r->x < c->x + c->w && r->y < c->y + c->h &&
         r->x + r->w > c->x && r->y + r->h > c->y;
}

static bool clips(const ui_node *node) {
  return node->decl.box.flags & (SPFX_UI_CLIP | SPFX_UI_SCROLL_X | SPFX_UI_SCROLL_Y);
}

static void draw_node(spfx_ui_draw *draw, ui_node *node, const look *l) {
  spfx_ui *ui = draw->ui;
  const spfx_ui_box *box = &node->decl.box;
  const spfx_ui_style *style = ui_style_of(ui, node);
  float rect[4], radius = to_px(draw, ui_points(ui, style->radius));
  clip_to(draw, node->clip);
  snap(draw, node->rect, rect);
  push_shadow(draw, rect, radius, to_px(draw, ui_points(ui, style->shadow)));
  float border = border_px(draw, ui_points(ui, style->border_width));
  bool tab = node->decl.widget == UI_W_TAB, link = is_link(node);
  if (tab) radius = to_px(draw, spfx_ui_points(ui, SPFX_UI_N_RADIUS_S));
  ui_quad *quad = push_box(draw, rect, l->fill, radius, link ? 0 : border, l->border);
  if (quad) quad->shape = style->edges & 15;
  if (quad && tab) quad->radius[2] = quad->radius[3] = 0; // It stands on its line.
  push_image(draw, box->image, rect, (float[4]){0, 0, 1, 1}, radius, (spfx_color){1, 1, 1, 1});
  if (clips(node)) clip_further(draw, node->rect); // What it holds itself, like its children.
  spfx_ui_draw custom = *draw;
  if (box->draw) box->draw(&custom, node->rect, box->draw_user);
  custom = *draw;
  // A splitter is a hairline that shows a wider one under the pointer.
  if (node->decl.widget != UI_W_SPLITTER) clip_further(&custom, node->rect);
  if (node->decl.paint) node->decl.paint(&custom, node);

  if (!box->icon && !box->text) return;
  spfx_rect icon, text;
  ui_content_of(ui, draw->surface, node, &icon, &text);
  if (box->icon && node->decl.widget == UI_W_CHECKBOX)
    draw_checkbox(draw, node, icon, l->text);
  else
    ui_draw_icon(draw, (spfx_ui_icon)box->icon, icon, l->text);
  const txt_layout *layout = ui_text_of(ui, draw->surface, node);
  if (!layout) return;
  if (link) { // Under the letters, so that it doesn't cut through a "g". It belongs to the words, not to the
              // box.
    txt_size size = txt_layout_size(layout);
    float left = roundf(to_px(draw, text.x)), right = left + ceilf(size.width);
    float y = roundf(to_px(draw, text.y)) + roundf(size.height - size.line_height + size.ascent) +
              roundf(to_px(draw, LINK_LINE));
    push_box(draw, (float[4]){left, y, right, y + border}, l->border, 0, 0, l->border);
  }
  ui_draw_layout(draw, layout, (spfx_vec2){text.x, text.y}, l->text);
}

// ---- Over its children ----

static void draw_scrollbar(spfx_ui_draw *draw, const ui_node *node, int axis) {
  const spfx_ui *ui = draw->ui;
  spfx_rect track, thumb;
  if (!(node->bar_t > 0) || !ui_scrollbar(ui, node, axis, &track, &thumb)) return;
  float hot = node->bar_hot_t[axis];
  float room = BAS_MAX((axis == UI_X ? track.h : track.w) - BAR_MARGIN, 1.0f);
  float rest = BAS_MIN(BAR_WIDTH, room), width = rest + (room - rest) * hot;
  if (axis == UI_X)
    thumb = (spfx_rect){thumb.x + BAR_MARGIN, track.y + room - width, thumb.w - 2 * BAR_MARGIN, width};
  else
    thumb = (spfx_rect){track.x + room - width, thumb.y + BAR_MARGIN, width, thumb.h - 2 * BAR_MARGIN};
  spfx_color color = ui_color(ui, SPFX_UI_C_TEXT_MUTED);
  color.a *= (BAR_REST + (BAR_REACTING - BAR_REST) * hot) * node->bar_t;
  spfx_ui_draw_rect(draw, thumb, color, RADIUS_MAX, 0, (spfx_color){0});
}

// What the focus ring goes round, in points.
typedef struct ring {
  spfx_rect around;
  float corner, gap[2]; // The gap is for each axis.
  bool on_line;         // Ends at the lower edge and covers the line there.
} ring;

static ring ring_of(const spfx_ui_draw *draw, ui_node *node) {
  spfx_ui *ui = draw->ui;
  const ui_surface *s = draw->surface;
  const spfx_ui_style *style = ui_style_of(ui, node);
  ring r = {.around = node->rect, .corner = ui_points(ui, style->radius)};
  // Boxes without a shape of their own get the corners of all other controls.
  if (!(r.corner > 0)) r.corner = spfx_ui_points(ui, SPFX_UI_N_RADIUS_S);
  // On a fill of nearly its own colour the ring would only make the box look larger.
  bool filled = style->normal.fill.token == SPFX_UI_C_ACCENT_FILL;
  spfx_rect label;
  switch (node->decl.widget) {
  case UI_W_CHECKBOX: // Its label would touch a ring around all of it.
    ui_content_of(ui, s, node, &r.around, &label);
    filled = (node->decl.state & UI_IS_CHECKED) || (node->decl.box.flags & SPFX_UI_MIXED);
    break;
  case UI_W_SLIDER:
    if (!ui_slider_handle(ui, node, &r.around)) break;
    r.corner = r.around.w / 2;
    filled = true;
    break;
  case UI_W_TABS:
    for (uint32_t c = node->first_child; c; c = ui_at(s, c)->next) {
      const ui_node *tab = ui_at(s, c);
      if (!(tab->decl.state & UI_IS_SELECTED)) continue;
      r.around = tab->rect;
      r.on_line = true;
    }
    break;
  default: break;
  }
  if (filled) r.gap[UI_X] = r.gap[UI_Y] = 1;
  if (is_link(node)) r.gap[UI_X] = 2; // The box ends where the words do.
  return r;
}

// Just outside the box, or inside it where that would be cut off or lie on the next row.
static void draw_focus(spfx_ui_draw *draw, ui_node *node) {
  float r[4], width = border_px(draw, spfx_ui_points(draw->ui, SPFX_UI_N_FOCUS_W)), radius = 0;
  spfx_color color = ui_color(draw->ui, SPFX_UI_C_FOCUS_RING);
  if (node->decl.widget == UI_W_ROW || node->decl.widget == UI_W_TREE_ROW) {
    snap(draw, node->rect, r);
    push_box(draw, r, (spfx_color){0}, to_px(draw, ui_points(draw->ui, ui_style_of(draw->ui, node)->radius)),
             width, color);
    return;
  }
  ring shape = ring_of(draw, node);
  snap(draw, shape.around, r);
  const uint16_t *clip = draw->clip;
  for (int i = 0; i < 2; i++) {
    float out = width + (shape.gap[i] > 0 ? border_px(draw, shape.gap[i]) : 0);
    if (r[i] - out >= (float)clip[i]) r[i] -= out;
    if (r[i + 2] + out <= (float)clip[i + 2] && !(i == UI_Y && shape.on_line)) r[i + 2] += out;
    radius = to_px(draw, shape.corner) + out;
  }
  ui_quad *quad = push_box(draw, r, (spfx_color){0}, radius, width, color);
  if (quad && shape.on_line) quad->radius[2] = quad->radius[3] = 0;
}

static void finish_node(spfx_ui_draw *draw, ui_node *node) {
  bool focus = shows_focus(draw->surface, node);
  if ((!(node->bar_t > 0) && !focus && !node->decl.over) || !shows(node)) return;
  clip_to(draw, node->clip);
  if (node->decl.over) {
    spfx_ui_draw above = *draw; // It may clip further.
    node->decl.over(&above, node);
  }
  draw_scrollbar(draw, node, UI_X);
  draw_scrollbar(draw, node, UI_Y);
  if (focus) draw_focus(draw, node);
}

// ---- The whole list ----

// Eight words side by side, which a processor does at once, instead of each waiting for the one before: a
// full screen has more than half a megabyte of quads.
static uint64_t hash_quads(const ui_quad *quads, uint32_t count) {
  enum { LANES = sizeof(ui_quad) / sizeof(uint64_t) };
  uint64_t lanes[LANES] = {1, 2, 3, 4, 5, 6, 7, 8};
  for (uint32_t i = 0; i < count; i++) {
    uint64_t words[LANES];
    memcpy(words, &quads[i], sizeof(words));
    for (int k = 0; k < LANES; k++) {
      lanes[k] = (lanes[k] ^ words[k]) * 0x9e3779b97f4a7c15u;
      lanes[k] ^= lanes[k] >> 32;
    }
  }
  return bas_hash(lanes, sizeof(lanes), count);
}

static uint64_t hash_list(const ui_draw_list *list) {
  uint64_t hash = hash_quads(list->quads, list->quad_count);
  hash = bas_hash(list->cmds, sizeof(ui_cmd) * list->cmd_count, hash);
  const float rest[] = {(float)list->width, (float)list->height, list->text_weight};
  return bas_hash(rest, sizeof(rest), hash);
}

static void draw_scrim(spfx_ui_draw *draw) {
  spfx_rect all = {0, 0, draw->surface->size.x, draw->surface->size.y};
  clip_to(draw, all);
  spfx_ui_draw_rect(draw, all, ui_color(draw->ui, SPFX_UI_C_SCRIM), 0, 0, (spfx_color){0});
}

void ui_record(spfx_ui *ui, ui_surface *surface) {
  // The boxes around the current one, which are finished after what they hold.
  ui_node *open[UI_MAX_DEPTH + 4]; // The root, the overlay and a popup come on top of the limit.
  int depth = 0;
  spfx_ui_draw draw = {.ui = ui, .surface = surface, .alpha = 1};
  surface->quads.count = surface->cmds.count = 0;
  const uint32_t *painted = ui_painted(surface);
  for (int i = 0; i < surface->order.count; i++) {
    ui_node *node = ui_at(surface, painted[i]);
    while (depth && !ui_within(node, open[depth - 1])) {
      draw.alpha = open[--depth]->alpha;
      finish_node(&draw, open[depth]);
    }
    // A heading comes after its section is finished, so what is inherited is kept on the boxes themselves.
    const ui_node *parent = node->parent ? ui_at(surface, node->parent) : NULL;
    draw.alpha = (parent ? parent->alpha : 1) * node->shown_t * (1 - share(node->decl.box.fade));
    look l = look_of(&draw, node, parent ? parent->ink : ui_color(ui, SPFX_UI_C_TEXT));
    bool popup = surface->overlay && node->parent == surface->overlay;
    if (popup && (node->decl.box.flags & SPFX_UI_MODAL)) draw_scrim(&draw);
    if (shows(node)) draw_node(&draw, node, &l);
    BAS_ASSERT(depth < BAS_COUNT(open), "Boxes are nested deeper than ui_open allows.");
    node->ink = l.text;
    node->alpha = draw.alpha;
    open[depth++] = node;
  }
  while (depth) {
    draw.alpha = open[--depth]->alpha;
    finish_node(&draw, open[depth]);
  }

  surface->list = (ui_draw_list){.quads = surface->quads.items,
                                 .quad_count = (uint32_t)surface->quads.count,
                                 .cmds = surface->cmds.items,
                                 .cmd_count = (uint32_t)surface->cmds.count,
                                 .width = (int)surface->desc.width,
                                 .height = (int)surface->desc.height,
                                 .text_weight = ui->scheme->theme.text_weight[ui->scheme->mode]};
  surface->list.hash = hash_list(&surface->list);
}
