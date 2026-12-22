// The draw list: which quads a screen becomes, in which colours, where, and in how many calls.
#include "test.h"
#include "ui/internal.h"

#include <spfx/ui_widgets.h>

#define BOX(...)      (&(spfx_ui_box){__VA_ARGS__})
#define GROW_BOTH     .width = SPFX_UI_GROW, .height = SPFX_UI_GROW
#define SIZE_PT(w, h) .width = SPFX_UI_PT(w), .height = SPFX_UI_PT(h)

typedef struct screen {
  spfx_ui *ui;
  spfx_ui_surface surface;
  uint64_t now;
  int allocations;
} screen;

static void *count_memory(void *user, void *ptr, size_t old_size, size_t new_size) {
  screen *s = user;
  if (new_size) s->allocations++;
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  return heap.fn(heap.user, ptr, old_size, new_size);
}

static void open_screen(screen *s, spfx_ui_build_fn build, void *user, spfx_ui_surface_desc desc) {
  *s = (screen){.now = 1000000000};
  s->ui = spfx_ui_create(&(spfx_ui_desc){.allocator = {count_memory, s}, .bundled_fonts_only = true});
  if (!(desc.width > 0)) desc.width = desc.height = 200;
  desc.build = build;
  desc.user = user;
  s->surface = spfx_ui_surface_create(s->ui, &desc);
}

static const ui_draw_list *draw_after(screen *s, uint64_t ms) {
  s->now += ms * 1000000;
  spfx_ui_update(s->ui, s->now);
  return ui_surface_list(s->ui, s->surface);
}

static const ui_draw_list *draw(screen *s) {
  return draw_after(s, 16);
}

// Lets fades reach their end: they begin with the update that notices, and one long step finishes them.
static const ui_draw_list *settle(screen *s) {
  draw(s);
  draw_after(s, 1000);
  return draw(s);
}

static int count_kind(const ui_draw_list *list, ui_quad_kind kind) {
  int n = 0;
  for (uint32_t i = 0; i < list->quad_count; i++) n += list->quads[i].kind == kind;
  return n;
}

// The n-th quad of a kind. A test that asks for one that isn't there fails and gets an empty one.
static const ui_quad *quad_of(const ui_draw_list *list, ui_quad_kind kind, int n) {
  static const ui_quad none = {0};
  for (uint32_t i = 0; i < list->quad_count; i++)
    if (list->quads[i].kind == kind && n-- == 0) return &list->quads[i];
  test_fail(__FILE__, __LINE__, "There is no such quad of kind %d among %u", (int)kind, list->quad_count);
  return &none;
}

static void check_quad(int line, const ui_quad *q, float x0, float y0, float x1, float y1) {
  const float *r = q->rect;
  if (r[0] != x0 || r[1] != y0 || r[2] != x1 || r[3] != y1)
    test_fail(__FILE__, line, "The quad is at %g %g %g %g, expected %g %g %g %g", (double)r[0], (double)r[1],
              (double)r[2], (double)r[3], (double)x0, (double)y0, (double)x1, (double)y1);
}
#define CHECK_QUAD(...) check_quad(__LINE__, __VA_ARGS__)

static void check_color(int line, const uint8_t got[4], spfx_color want) {
  const float values[4] = {want.r, want.g, want.b, want.a};
  for (int i = 0; i < 4; i++)
    if (fabs(got[i] - (double)values[i] * 255) > 1.01) {
      test_fail(__FILE__, line, "The color is %d %d %d %d, expected %g %g %g %g", got[0], got[1], got[2],
                got[3], (double)want.r * 255, (double)want.g * 255, (double)want.b * 255,
                (double)want.a * 255);
      return;
    }
}
#define CHECK_COLOR(got, want) check_color(__LINE__, got, want)

static const spfx_color fill = {0.2f, 0.4f, 0.6f, 1}, other = {0.9f, 0.1f, 0.1f, 1};

// ---- Hashes and calls ----

typedef struct words {
  const char *text;
  uint64_t image[3];
} words;

static void some_words(spfx_ui *ui, void *user) {
  const words *w = user;
  spfx_ui_begin(ui, BOX(.id = "panel", .style = SPFX_UI_STYLE_PANEL, GROW_BOTH));
  for (int i = 0; i < 3; i++)
    spfx_ui_leaf(ui, BOX(.key = (uint64_t)i + 1, .text = w->text, .image = {w->image[i]},
                         .icon = SPFX_UI_ICON_PLAY, SIZE_PT(100, 20)));
  spfx_ui_end(ui);
}

TEST(equal_screens_have_equal_hashes) {
  screen a, b;
  words one = {.text = "Speed"}, two = {.text = "Speed"};
  open_screen(&a, some_words, &one, (spfx_ui_surface_desc){0});
  open_screen(&b, some_words, &two, (spfx_ui_surface_desc){0});
  uint64_t first = draw(&a)->hash;
  CHECK(first && first == draw(&b)->hash);
  CHECK(first == draw(&a)->hash);
  two.text = "Speec";
  CHECK(first != draw(&b)->hash);
  two.text = "Speed";
  CHECK(first == draw(&b)->hash);
  spfx_ui_set_prefs(b.ui, &(spfx_ui_prefs){.dark = true});
  CHECK(first != draw(&b)->hash);
  spfx_ui_destroy(a.ui);
  spfx_ui_destroy(b.ui);
}

TEST(only_a_change_asks_for_a_redraw) {
  screen s;
  words w = {.text = "Speed"};
  open_screen(&s, some_words, &w, (spfx_ui_surface_desc){0});
  CHECK(spfx_ui_update(s.ui, 1).redraw);
  CHECK(!spfx_ui_update(s.ui, 2).redraw);
  w.text = "Jump";
  CHECK(spfx_ui_update(s.ui, 3).redraw);
  CHECK(!spfx_ui_update(s.ui, 4).redraw);
  spfx_ui_destroy(s.ui);
}

TEST(only_another_picture_starts_a_new_call) {
  screen s;
  words w = {.text = "Speed"};
  open_screen(&s, some_words, &w, (spfx_ui_surface_desc){0});
  const ui_draw_list *list = draw(&s);
  CHECK_INT(list->cmd_count, 1);
  CHECK_INT(list->cmds[0].image.id, 0);
  CHECK_INT(list->cmds[0].count, list->quad_count);
  CHECK_INT(count_kind(list, UI_QUAD_GLYPH), 3 * 6); // Letters and an icon.
  CHECK_INT(count_kind(list, UI_QUAD_BOX), 1);

  for (int i = 0; i < 3; i++) w.image[i] = 7;
  list = draw(&s);
  CHECK_INT(list->cmd_count, 1);
  CHECK_INT(list->cmds[0].image.id, 7);
  w.image[1] = 8;
  list = draw(&s);
  CHECK_INT(list->cmd_count, 3);
  uint32_t next = 0;
  for (uint32_t i = 0; i < list->cmd_count; i++) {
    CHECK_INT(list->cmds[i].first, next);
    CHECK_INT(list->cmds[i].image.id, i == 1 ? 8 : 7);
    next += list->cmds[i].count;
  }
  CHECK_INT(next, list->quad_count);
  spfx_ui_destroy(s.ui);
}

TEST(a_steady_screen_takes_no_memory) {
  screen s;
  words w = {.text = "Speed", .image = {1, 2, 3}};
  open_screen(&s, some_words, &w, (spfx_ui_surface_desc){0});
  for (int i = 0; i < 4; i++) draw(&s);
  s.allocations = 0;
  for (int i = 0; i < 1000; i++) draw(&s);
  CHECK_INT(s.allocations, 0);
  spfx_ui_destroy(s.ui);
}

static void long_text(spfx_ui *ui, void *user) {
  spfx_ui_leaf(ui, BOX(.text = user, .flags = SPFX_UI_WRAP, .width = SPFX_UI_GROW));
}

TEST(a_long_text_shows_every_letter) {
  char text[2001];
  for (int i = 0; i < 2000; i++) text[i] = i % 10 == 9 ? ' ' : "nopqrstuv"[i % 9];
  text[2000] = 0;
  screen s;
  open_screen(&s, long_text, text, (spfx_ui_surface_desc){.width = 800, .height = 800});
  CHECK_INT(count_kind(draw(&s), UI_QUAD_GLYPH), 1800);
  spfx_ui_destroy(s.ui);
}

// ---- Places ----

static uint16_t boxed(spfx_ui *ui, const char *name, float border) {
  return spfx_ui_style_set(ui, name,
                           &(spfx_ui_style){.normal = {.fill = {.color = fill}, .border = {.color = other}},
                                            .border_width = SPFX_UI_PT(border),
                                            .radius = SPFX_UI_PT(4)});
}

static void row_of_boxes(spfx_ui *ui, void *user) {
  (void)user;
  uint16_t style = boxed(ui, "edged", 1);
  spfx_ui_begin(ui, BOX(.id = "row", .layout = SPFX_UI_ROW, SIZE_PT(100, 21)));
  for (int i = 0; i < 7; i++) spfx_ui_leaf(ui, BOX(.key = (uint64_t)i + 1, .style = style, GROW_BOTH));
  spfx_ui_end(ui);
}

TEST(boxes_stay_on_whole_pixels_at_any_scale) {
  const float scales[] = {1, 1.25f, 1.5f, 1.75f, 2, 3};
  for (int k = 0; k < BAS_COUNT(scales); k++) {
    screen s;
    open_screen(&s, row_of_boxes, NULL,
                (spfx_ui_surface_desc){.width = 400, .height = 100, .scale = scales[k]});
    const ui_draw_list *list = draw(&s);
    float edge = 0;
    for (int i = 0; i < 7; i++) {
      const ui_quad *q = quad_of(list, UI_QUAD_BOX, i);
      CHECK_NEAR(q->rect[0], edge, 0); // Where the one before ended.
      for (int j = 0; j < 4; j++) CHECK_NEAR(q->rect[j], roundf(q->rect[j]), 0);
      CHECK_INT(q->border, 4 * (int)BAS_MAX(roundf(scales[k]), 1.0f));
      CHECK_NEAR(q->radius[0], 4 * scales[k], 0.001);
      edge = q->rect[2];
    }
    CHECK_NEAR(edge, roundf(100 * scales[k]), 0);
    spfx_ui_destroy(s.ui);
  }
}

static void clipped(spfx_ui *ui, void *user) {
  (void)user;
  uint16_t style = boxed(ui, "plain", 0);
  spfx_ui_begin(ui, BOX(.id = "window", .flags = SPFX_UI_CLIP, .layout = SPFX_UI_STACK, SIZE_PT(50, 40)));
  spfx_ui_leaf(ui, BOX(.id = "part", .style = style, .offset = {30, 10}, SIZE_PT(100, 10)));
  spfx_ui_leaf(ui, BOX(.id = "gone", .style = style, .offset = {60, 10}, SIZE_PT(100, 10)));
  spfx_ui_end(ui);
}

TEST(what_a_box_cuts_off_is_not_drawn) {
  screen s;
  open_screen(&s, clipped, NULL, (spfx_ui_surface_desc){0});
  const ui_draw_list *list = draw(&s);
  CHECK_INT(list->quad_count, 1);
  CHECK_INT(list->cmd_count, 1);
  const ui_quad *q = quad_of(list, UI_QUAD_BOX, 0);
  CHECK_QUAD(q, 30, 10, 130, 20);
  CHECK(q->clip[0] == 0 && q->clip[1] == 0 && q->clip[2] == 50 && q->clip[3] == 40);
  spfx_ui_destroy(s.ui);
}

// ---- States ----

typedef struct control_state {
  uint32_t flags;
  float fade;
} control_state;

static void one_control(spfx_ui *ui, void *user) {
  const control_state *c = user;
  uint16_t style =
      spfx_ui_style_set(ui, "control",
                        &(spfx_ui_style){.normal = {.fill = {.color = fill}, .text = {.color = other}},
                                         .disabled = {.text = {.token = SPFX_UI_C_TEXT_DISABLED}},
                                         .radius = SPFX_UI_PT(4)});
  uint16_t bare = spfx_ui_style_set(ui, "bare", &(spfx_ui_style){0});
  spfx_ui_begin(ui, BOX(.id = "control", .style = style, .offset = {20, 20}, .fade = c->fade,
                        .flags = SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE | c->flags, SIZE_PT(60, 30)));
  spfx_ui_leaf(ui, BOX(.text = "l", .style = bare));
  spfx_ui_end(ui);
}

static spfx_color washed(const screen *s, spfx_ui_color wash) {
  spfx_color w = ui_color(s->ui, wash);
  return (spfx_color){fill.r + (w.r - fill.r) * w.a, fill.g + (w.g - fill.g) * w.a,
                      fill.b + (w.b - fill.b) * w.a, 1};
}

static void feed(screen *s, spfx_ui_event e) {
  spfx_ui_feed(s->ui, s->surface, &e);
}

TEST(hover_and_press_wash_the_fill_and_fade) {
  screen s;
  control_state c = {0};
  open_screen(&s, one_control, &c, (spfx_ui_surface_desc){0});
  CHECK_COLOR(quad_of(draw(&s), UI_QUAD_BOX, 0)->color, fill);
  feed(&s, (spfx_ui_event){.type = SPFX_UI_EVENT_POINTER_MOVE, .x = 40, .y = 30});
  draw(&s);
  int between = quad_of(draw_after(&s, 40), UI_QUAD_BOX, 0)->color[0];
  const uint8_t *end = quad_of(settle(&s), UI_QUAD_BOX, 0)->color;
  CHECK_COLOR(end, washed(&s, SPFX_UI_C_HOVER));
  CHECK(between < 51 && between > end[0]); // On its way there.
  feed(&s, (spfx_ui_event){.type = SPFX_UI_EVENT_POINTER_DOWN, .x = 40, .y = 30});
  CHECK_COLOR(quad_of(settle(&s), UI_QUAD_BOX, 0)->color, washed(&s, SPFX_UI_C_PRESSED));
  spfx_ui_destroy(s.ui);
}

TEST(text_takes_the_color_of_the_box_around_it) {
  screen s;
  control_state c = {0};
  open_screen(&s, one_control, &c, (spfx_ui_surface_desc){0});
  CHECK_COLOR(quad_of(draw(&s), UI_QUAD_GLYPH, 0)->color, other);
  c.flags = SPFX_UI_DISABLED;
  const ui_draw_list *list = draw(&s);
  CHECK_COLOR(quad_of(list, UI_QUAD_GLYPH, 0)->color, ui_color(s.ui, SPFX_UI_C_TEXT_DISABLED));
  CHECK_COLOR(quad_of(list, UI_QUAD_BOX, 0)->color, fill);
  // The pointer changes nothing about a disabled box.
  feed(&s, (spfx_ui_event){.type = SPFX_UI_EVENT_POINTER_MOVE, .x = 40, .y = 30});
  CHECK_COLOR(quad_of(settle(&s), UI_QUAD_BOX, 0)->color, fill);
  spfx_ui_destroy(s.ui);
}

TEST(a_faded_box_fades_with_all_it_holds) {
  screen s;
  control_state c = {.fade = 0.25f};
  open_screen(&s, one_control, &c, (spfx_ui_surface_desc){0});
  const ui_draw_list *list = draw(&s);
  CHECK_NEAR(quad_of(list, UI_QUAD_BOX, 0)->color[3], 191, 1);
  CHECK_NEAR(quad_of(list, UI_QUAD_GLYPH, 0)->color[3], 191, 1);
  c.fade = 1;
  CHECK_INT(draw(&s)->quad_count, 0);
  spfx_ui_destroy(s.ui);
}

static void press_tab(screen *s) {
  feed(s, (spfx_ui_event){.type = SPFX_UI_EVENT_KEY_DOWN, .key = SPFX_UI_KEY_TAB});
}

TEST(the_focus_ring_lies_around_the_box_and_only_for_keys) {
  screen s;
  control_state c = {0};
  open_screen(&s, one_control, &c, (spfx_ui_surface_desc){.on_demand = true});
  CHECK_INT(count_kind(draw(&s), UI_QUAD_BOX), 1);
  press_tab(&s);
  const ui_draw_list *list = draw(&s);
  CHECK_INT(count_kind(list, UI_QUAD_BOX), 2);
  const ui_quad *ring = quad_of(list, UI_QUAD_BOX, 1);
  float w = spfx_ui_points(s.ui, SPFX_UI_N_FOCUS_W);
  CHECK_QUAD(ring, 20 - w, 20 - w, 80 + w, 50 + w);
  CHECK_NEAR(ring->radius[0], 4 + w, 0.001);
  CHECK_INT(ring->border, (int)w * 4);
  CHECK_INT(ring->color[3], 0);
  CHECK_COLOR(ring->border_color, ui_color(s.ui, SPFX_UI_C_FOCUS_RING));
  CHECK(ring == &list->quads[list->quad_count - 1]); // Over what the box holds.
  spfx_ui_destroy(s.ui);
}

static void focused_row(spfx_ui *ui, void *user) {
  (void)user;
  uint16_t bare = spfx_ui_style_set(ui, "bare", &(spfx_ui_style){0});
  spfx_ui_begin(ui, BOX(.id = "list", .flags = SPFX_UI_CLIP, SIZE_PT(80, 60)));
  const spfx_ui_box row = {.style = bare,
                           .flags = SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE,
                           .width = SPFX_UI_GROW,
                           .height = SPFX_UI_PT(20)};
  ui_open(ui, &row, UI_W_ROW, "row")->decl.state |= UI_IS_SELECTED;
  ui_close(ui);
  ui_open(ui, &row, UI_W_BOX, "wide");
  ui_close(ui);
  spfx_ui_end(ui);
}

TEST(the_focus_ring_stays_where_it_can_be_seen) {
  screen s;
  open_screen(&s, focused_row, NULL, (spfx_ui_surface_desc){.on_demand = true});
  draw(&s);
  press_tab(&s);
  const ui_draw_list *list = draw(&s);
  CHECK_COLOR(quad_of(list, UI_QUAD_BOX, 0)->color, ui_color(s.ui, SPFX_UI_C_SELECTION));
  CHECK_QUAD(quad_of(list, UI_QUAD_BOX, 1), 0, 0, 80, 20); // Inside a row.
  press_tab(&s);
  float w = spfx_ui_points(s.ui, SPFX_UI_N_FOCUS_W);
  // Its left and right lie on the edge of the list, which would cut the ring off.
  CHECK_QUAD(quad_of(draw(&s), UI_QUAD_BOX, 1), 0, 20 - w, 80, 40 + w);
  spfx_ui_destroy(s.ui);
}

typedef struct check_state {
  uint8_t state;
  uint32_t flags;
} check_state;

static void a_checkbox(spfx_ui *ui, void *user) {
  const check_state *c = user;
  const spfx_ui_box box = {.icon = SPFX_UI_ICON_CHECK, .text = "On", .flags = SPFX_UI_CLICKABLE | c->flags};
  ui_open(ui, &box, UI_W_CHECKBOX, "On")->decl.state |= c->state;
  ui_close(ui);
}

TEST(a_check_box_shows_its_state) {
  screen s;
  check_state c = {0};
  open_screen(&s, a_checkbox, &c, (spfx_ui_surface_desc){0});
  const ui_draw_list *list = draw(&s);
  const ui_quad *square = quad_of(list, UI_QUAD_BOX, 0);
  float side = spfx_ui_points(s.ui, SPFX_UI_N_MARK);
  CHECK_NEAR(square->rect[2] - square->rect[0], side, 0);
  CHECK_NEAR(square->rect[3] - square->rect[1], side, 0);
  CHECK_INT(count_kind(list, UI_QUAD_GLYPH), 2); // Only the label.
  uint8_t off[4];
  memcpy(off, square->color, 4);

  c.state = UI_IS_CHECKED;
  list = draw(&s);
  CHECK_INT(count_kind(list, UI_QUAD_GLYPH), 3);
  CHECK(memcmp(quad_of(list, UI_QUAD_BOX, 0)->color, off, 4) != 0);
  const ui_quad *check = quad_of(list, UI_QUAD_GLYPH, 0);
  CHECK_INT(check->shape, 1);
  uint16_t check_at = check->uv[0];
  c = (check_state){.flags = SPFX_UI_MIXED};
  list = draw(&s);
  CHECK_INT(count_kind(list, UI_QUAD_GLYPH), 3);
  CHECK(quad_of(list, UI_QUAD_GLYPH, 0)->uv[0] != check_at); // A dash.
  spfx_ui_destroy(s.ui);
}

TEST(the_ring_of_a_check_box_keeps_off_its_label_and_its_fill) {
  screen s;
  check_state c = {.flags = SPFX_UI_FOCUSABLE};
  open_screen(&s, a_checkbox, &c, (spfx_ui_surface_desc){.on_demand = true});
  draw(&s);
  press_tab(&s);
  float w = spfx_ui_points(s.ui, SPFX_UI_N_FOCUS_W);
  for (int on = 0; on < 2; on++) {
    c.state = on ? UI_IS_CHECKED : 0;
    spfx_ui_invalidate(s.ui, s.surface);
    const ui_draw_list *list = draw(&s);
    const ui_quad *square = quad_of(list, UI_QUAD_BOX, 0), *ring = quad_of(list, UI_QUAD_BOX, 1);
    // A pixel lies between the ring and a square that is filled in nearly the same colour.
    CHECK_NEAR(ring->rect[2] - square->rect[2], w + (float)on, 0);
    CHECK(ring->rect[2] < quad_of(list, UI_QUAD_GLYPH, on)->rect[0]);
    CHECK_INT(ring->border, (int)w * 4);
    if (!on) CHECK_COLOR(square->border_color, ui_color(s.ui, SPFX_UI_C_BORDER)); // The ring is its edge now.
  }
  spfx_ui_destroy(s.ui);
}

static void a_slider_and_a_field(spfx_ui *ui, void *user) {
  (void)user;
  const spfx_ui_box box = {.style = SPFX_UI_STYLE_FIELD, .flags = SPFX_UI_CLICKABLE, SIZE_PT(100, 30)};
  ui_open(ui, &box, UI_W_SLIDER, "slider");
  ui_close(ui);
  ui_open(ui, &box, UI_W_FIELD, "field");
  ui_close(ui);
}

TEST(a_wash_never_hides_a_track_or_text_being_selected) {
  screen s;
  open_screen(&s, a_slider_and_a_field, NULL, (spfx_ui_surface_desc){0});
  draw(&s);
  spfx_color rest = ui_color(s.ui, SPFX_UI_C_SURFACE_2);
  feed(&s, (spfx_ui_event){.type = SPFX_UI_EVENT_POINTER_MOVE, .x = 50, .y = 15});
  CHECK_COLOR(quad_of(settle(&s), UI_QUAD_BOX, 0)->color, rest);
  feed(&s, (spfx_ui_event){.type = SPFX_UI_EVENT_POINTER_MOVE, .x = 50, .y = 45});
  uint8_t hovered[4];
  memcpy(hovered, quad_of(settle(&s), UI_QUAD_BOX, 1)->color, 4);
  feed(&s, (spfx_ui_event){.type = SPFX_UI_EVENT_POINTER_DOWN, .x = 50, .y = 45});
  CHECK(memcmp(quad_of(settle(&s), UI_QUAD_BOX, 1)->color, hovered, 4) == 0);
  spfx_ui_destroy(s.ui);
}

static void a_link(spfx_ui *ui, void *user) {
  (void)user;
  spfx_ui_button(ui, "Why", BOX(.style = SPFX_UI_STYLE_LINK, .offset = {20, 20}));
}

TEST(a_link_answers_with_the_line_under_its_words) {
  screen s;
  open_screen(&s, a_link, NULL, (spfx_ui_surface_desc){.on_demand = true});
  const ui_draw_list *list = draw(&s);
  CHECK_INT(count_kind(list, UI_QUAD_BOX), 1); // Nothing but the line.
  const ui_quad line = *quad_of(list, UI_QUAD_BOX, 0), *word = quad_of(list, UI_QUAD_GLYPH, 0);
  CHECK_NEAR(line.rect[1], word->rect[3] + 2, 1); // "W" stands on the baseline.
  CHECK_NEAR(line.rect[3] - line.rect[1], 1, 0);
  CHECK_COLOR(line.color, ui_color(s.ui, SPFX_UI_C_BORDER));
  CHECK(quad_of(list, UI_QUAD_BOX, 0) < word); // Letters that reach below it stay whole.
  spfx_ui_event at = {.type = SPFX_UI_EVENT_POINTER_MOVE, .x = 26, .y = 32};
  feed(&s, at);
  list = settle(&s);
  CHECK_INT(count_kind(list, UI_QUAD_BOX), 1);
  CHECK_COLOR(quad_of(list, UI_QUAD_BOX, 0)->color, ui_color(s.ui, SPFX_UI_C_ACCENT));
  at.type = SPFX_UI_EVENT_POINTER_DOWN;
  feed(&s, at);
  CHECK_COLOR(quad_of(settle(&s), UI_QUAD_BOX, 0)->color, ui_color(s.ui, SPFX_UI_C_ACCENT));
  spfx_ui_destroy(s.ui);
}

static void a_slider(spfx_ui *ui, void *user) {
  spfx_ui_slider(ui, "slider", user, 0, 1, BOX(.offset = {20, 20}, .width = SPFX_UI_PT(100)));
}

static void some_tabs(spfx_ui *ui, void *user) {
  static const char *const titles[] = {"Rules", "Log"};
  spfx_ui_tabs(ui, "tabs", user, titles, 2, BOX(.offset = {20, 20}));
}

TEST(the_ring_goes_round_the_part_that_moves) {
  screen s;
  double value = 0.5;
  open_screen(&s, a_slider, &value, (spfx_ui_surface_desc){.on_demand = true});
  draw(&s);
  press_tab(&s);
  const ui_draw_list *list = draw(&s);
  const ui_quad *ring = &list->quads[list->quad_count - 1];
  float around = spfx_ui_points(s.ui, SPFX_UI_N_MARK) + 2 * (spfx_ui_points(s.ui, SPFX_UI_N_FOCUS_W) + 1);
  CHECK_NEAR(ring->rect[2] - ring->rect[0], around, 0);
  CHECK_NEAR((ring->rect[0] + ring->rect[2]) / 2, 70, 0);
  CHECK_NEAR(ring->radius[0], around / 2, 0.001);
  spfx_ui_destroy(s.ui);

  int active = 1;
  open_screen(&s, some_tabs, &active, (spfx_ui_surface_desc){.on_demand = true});
  draw(&s);
  press_tab(&s);
  list = draw(&s);
  ring = &list->quads[list->quad_count - 1];
  CHECK_COLOR(ring->border_color, ui_color(s.ui, SPFX_UI_C_FOCUS_RING));
  CHECK(ring->rect[0] > 40 && ring->rect[2] < 120); // Not round the first one.
  CHECK(ring->radius[0] > 0 && ring->radius[3] == 0);
  CHECK_NEAR(ring->rect[3], 20 + spfx_ui_points(s.ui, SPFX_UI_N_CONTROL_H), 0); // Covers the line.
  spfx_ui_destroy(s.ui);
}

static void a_field(spfx_ui *ui, void *user) {
  (void)user;
  const spfx_ui_box box = {.flags = SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE, SIZE_PT(100, 30)};
  ui_open(ui, &box, UI_W_FIELD, "field");
  ui_close(ui);
}

static void a_button(spfx_ui *ui, void *user) {
  (void)user;
  spfx_ui_button(ui, "Keep", NULL);
}

TEST(a_control_has_one_strong_edge_at_a_time) {
  screen s;
  open_screen(&s, a_field, NULL, (spfx_ui_surface_desc){.on_demand = true});
  draw(&s);
  feed(&s, (spfx_ui_event){.type = SPFX_UI_EVENT_POINTER_MOVE, .x = 50, .y = 15});
  CHECK_COLOR(quad_of(settle(&s), UI_QUAD_BOX, 0)->border_color, ui_color(s.ui, SPFX_UI_C_BORDER_FIELD));
  press_tab(&s);
  const ui_draw_list *list = settle(&s);
  CHECK_COLOR(quad_of(list, UI_QUAD_BOX, 0)->border_color, ui_color(s.ui, SPFX_UI_C_BORDER));
  CHECK_COLOR(quad_of(list, UI_QUAD_BOX, 1)->border_color, ui_color(s.ui, SPFX_UI_C_FOCUS_RING));
  spfx_ui_destroy(s.ui);

  open_screen(&s, a_button, NULL, (spfx_ui_surface_desc){.on_demand = true});
  CHECK_COLOR(quad_of(draw(&s), UI_QUAD_BOX, 0)->border_color, ui_color(s.ui, SPFX_UI_C_BORDER_FIELD));
  press_tab(&s);
  CHECK_COLOR(quad_of(draw(&s), UI_QUAD_BOX, 0)->border_color, ui_color(s.ui, SPFX_UI_C_BORDER));
  spfx_ui_destroy(s.ui);
}

static void scrolling(spfx_ui *ui, void *user) {
  (void)user;
  uint16_t style = boxed(ui, "plain", 0);
  spfx_ui_begin(ui, BOX(.id = "view", .flags = SPFX_UI_SCROLL_Y, SIZE_PT(100, 100)));
  spfx_ui_leaf(ui, BOX(.id = "tall", .style = style, SIZE_PT(100, 400)));
  spfx_ui_end(ui);
}

TEST(a_scrollbar_shows_while_it_is_of_use) {
  screen s;
  open_screen(&s, scrolling, NULL, (spfx_ui_surface_desc){0});
  CHECK_INT(settle(&s)->quad_count, 1);
  feed(&s, (spfx_ui_event){.type = SPFX_UI_EVENT_POINTER_MOVE, .x = 40, .y = 30});
  const ui_draw_list *list = settle(&s);
  CHECK_INT(list->quad_count, 2);
  const ui_quad *thumb = quad_of(list, UI_QUAD_BOX, 1);
  CHECK(thumb->rect[2] <= 98 && thumb->rect[0] >= 90);
  CHECK_NEAR(thumb->rect[3] - thumb->rect[1], 25, 5); // A quarter of the content is in view.
  float width = thumb->rect[2] - thumb->rect[0];
  uint8_t strength = thumb->color[3];
  feed(&s, (spfx_ui_event){.type = SPFX_UI_EVENT_POINTER_MOVE, .x = 95, .y = 10});
  thumb = quad_of(settle(&s), UI_QUAD_BOX, 1);
  CHECK(thumb->rect[2] - thumb->rect[0] > width && thumb->color[3] > strength);
  feed(&s, (spfx_ui_event){.type = SPFX_UI_EVENT_POINTER_LEAVE});
  CHECK_INT(settle(&s)->quad_count, 1);
  spfx_ui_destroy(s.ui);
}

static void floating(spfx_ui *ui, void *user) {
  bool *open = user;
  uint16_t style =
      spfx_ui_style_set(ui, "floating",
                        &(spfx_ui_style){.normal = {.fill = {.color = fill}, .border = {.color = other}},
                                         .shadow = SPFX_UI_PT(12),
                                         .border_width = SPFX_UI_PT(1),
                                         .edges = SPFX_UI_EDGE_LEFT});
  uint64_t id = ui_popup_id(ui, "dialog");
  if (*open) ui_popup_push(ui, ui->building, id, true);
  *open = false;
  if (ui_popup_index(ui->building, id) < 0) return;
  ui_open(ui, BOX(.id = "dialog", .style = style, .flags = SPFX_UI_MODAL, SIZE_PT(60, 40)), UI_W_POPUP,
          "dialog");
  ui_close(ui);
}

TEST(a_dialog_dims_the_rest_and_casts_a_shadow) {
  screen s;
  bool open = true;
  open_screen(&s, floating, &open, (spfx_ui_surface_desc){0});
  const ui_draw_list *list = settle(&s);
  CHECK_INT(list->quad_count, 3);
  const ui_quad *scrim = quad_of(list, UI_QUAD_BOX, 0), *box = quad_of(list, UI_QUAD_BOX, 1);
  const ui_quad *shadow = quad_of(list, UI_QUAD_SHADOW, 0);
  CHECK(scrim < shadow && shadow < box);
  CHECK_QUAD(scrim, 0, 0, 200, 200);
  CHECK_COLOR(scrim->color, ui_color(s.ui, SPFX_UI_C_SCRIM));
  CHECK_INT(shadow->softness, 12);
  CHECK_INT(shadow->border, 3);
  CHECK_NEAR(shadow->rect[1], box->rect[1] + 3, 0);
  CHECK_INT(box->shape, SPFX_UI_EDGE_LEFT);
  spfx_ui_destroy(s.ui);
}

// ---- Drawing functions ----

static void draw_shapes(spfx_ui_draw *draw_to, spfx_rect rect, void *user) {
  (void)rect;
  const spfx_vec2 corner[] = {{10, 10}, {30, 10}, {30, 30}};
  spfx_ui_draw_line(draw_to, (spfx_vec2){10, 5}, (spfx_vec2){50, 5}, 1, fill);
  spfx_ui_draw_path(draw_to, corner, 3, 2, fill, 6, 4);
  spfx_ui_draw_gradient(draw_to, (spfx_rect){0, 40, 20, 10}, fill, other, false);
  spfx_ui_draw_rect(draw_to, (spfx_rect){10.2f, 60, 0.1f, 14}, fill, 0, 0, (spfx_color){0}); // A caret.
  spfx_ui_draw_image(draw_to, (spfx_texture){5}, (spfx_rect){0, 80, 10, 10}, (spfx_rect){0.5f, 0, 0.5f, 1},
                     (spfx_color){1, 1, 1, 1});
  *(float *)user = spfx_ui_draw_text(draw_to, (spfx_vec2){50, 100}, "Hill", 13, fill);
}

static void draw_nonsense(spfx_ui_draw *draw_to, spfx_rect rect, void *user) {
  (void)rect;
  (void)user;
  const spfx_vec2 far_apart[] = {{0, 0}, {1e30f, 0}, {NAN, 5}};
  spfx_ui_draw_rect(draw_to, (spfx_rect){NAN, 0, 10, 10}, fill, NAN, NAN, fill);
  spfx_ui_draw_rect(draw_to, (spfx_rect){0, 0, -10, 10}, fill, 0, 0, fill);
  spfx_ui_draw_rect(draw_to, (spfx_rect){0, 0, 10, 10}, (spfx_color){0}, 0, 0, fill);
  spfx_ui_draw_path(draw_to, far_apart, 3, 1, fill, 1, 1);
  spfx_ui_draw_path(draw_to, far_apart, 0, 1, fill, 0, 0);
  spfx_ui_draw_line(draw_to, far_apart[0], far_apart[0], -1, fill);
  spfx_ui_draw_text(draw_to, (spfx_vec2){INFINITY, 0}, "x", 13, fill);
  spfx_ui_draw_text(draw_to, (spfx_vec2){0, 0}, NULL, 13, fill);
  spfx_ui_draw_icon(draw_to, (spfx_ui_icon)200, (spfx_vec2){0, 0}, 16, fill);
  spfx_ui_draw_icon(draw_to, SPFX_UI_ICON_PLAY, (spfx_vec2){0, 0}, NAN, fill);
  spfx_ui_draw_image(draw_to, (spfx_texture){0}, (spfx_rect){0, 0, 10, 10}, (spfx_rect){0}, fill);
}

typedef struct drawing {
  spfx_ui_draw_fn fn;
  float width;
} drawing;

static void custom(spfx_ui *ui, void *user) {
  drawing *d = user;
  spfx_ui_leaf(ui, BOX(.id = "custom", .draw = d->fn, .draw_user = &d->width, GROW_BOTH));
}

TEST(programs_draw_their_own_shapes) {
  screen s;
  drawing d = {.fn = draw_shapes};
  open_screen(&s, custom, &d, (spfx_ui_surface_desc){0});
  const ui_draw_list *list = draw(&s);
  // One point wide and level: it covers one row of pixels, not two halves.
  const ui_quad *line = quad_of(list, UI_QUAD_LINE, 0);
  CHECK_NEAR(line->radius[1] - floorf(line->radius[1]), 0.5, 0);
  CHECK_INT(line->softness, 4);
  // 40 points in steps of 10 make four dashes.
  CHECK_INT(count_kind(list, UI_QUAD_LINE), 1 + 4);
  const ui_quad *dash = quad_of(list, UI_QUAD_LINE, 2);
  CHECK_NEAR(dash->radius[0], 20, 0.01);
  CHECK_NEAR(dash->radius[2], 24, 0.01); // Its round ends add the width of two.
  CHECK_NEAR(quad_of(list, UI_QUAD_LINE, 4)->radius[1], 20, 0.01);

  const ui_quad *gradient = quad_of(list, UI_QUAD_BOX, 0);
  CHECK_COLOR(gradient->color, fill);
  CHECK_COLOR(gradient->color2, other);
  CHECK_INT(gradient->softness, 1);
  CHECK_QUAD(quad_of(list, UI_QUAD_BOX, 1), 10, 60, 11, 74); // Never thinner than a pixel.
  const ui_quad *image = quad_of(list, UI_QUAD_IMAGE, 0);
  CHECK(image->uv[0] == 32768 && image->uv[1] == 0 && image->uv[2] == 65535 && image->uv[3] == 65535);
  CHECK_INT(count_kind(list, UI_QUAD_GLYPH), 4);
  CHECK(d.width > 15 && d.width < 30);
  spfx_ui_destroy(s.ui);
}

TEST(nonsense_draws_nothing) {
  screen s;
  drawing d = {.fn = draw_nonsense};
  open_screen(&s, custom, &d, (spfx_ui_surface_desc){0});
  CHECK_INT(draw(&s)->quad_count, 0);
  spfx_ui_destroy(s.ui);
}
