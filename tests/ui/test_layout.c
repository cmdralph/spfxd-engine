// Every rule of docs/modules/ui.md, "Layout". Text widths come from the font, so tests with text compare
// boxes with each other instead of with numbers.
#include "ui_fixture.h"

#include <spfx/ui_widgets.h>

static void run(ui_fixture *f, float width, float height, float scale, spfx_ui_build_fn build) {
  ui_fixture_open_with(
      f, &(spfx_ui_desc){0},
      &(spfx_ui_surface_desc){.width = width, .height = height, .scale = scale, .build = build, .user = f});
  ui_step(f);
}

#define FILL .width = SPFX_UI_GROW, .height = SPFX_UI_GROW

static void build_sizes(spfx_ui *ui, void *user) {
  (void)user;
  spfx_ui_begin(ui, UI_BOX(.id = "row", FILL, .layout = SPFX_UI_ROW, .pad_x = SPFX_UI_PT(10),
                           .pad_y = SPFX_UI_PT(5), .gap = SPFX_UI_PT(4)));
  spfx_ui_leaf(ui, UI_BOX(.id = "pt", .width = SPFX_UI_PT(50), .height = SPFX_UI_PT(20)));
  spfx_ui_leaf(ui, UI_BOX(.id = "token", .width = SPFX_UI_TOKEN(LABEL_W), .height = SPFX_UI_TOKEN(ROW_H)));
  spfx_ui_leaf(ui, UI_BOX(.id = "percent", .width = SPFX_UI_PERCENT(25), .height = SPFX_UI_PERCENT(50)));
  spfx_ui_leaf(ui, UI_BOX(.id = "one", FILL));
  spfx_ui_leaf(ui, UI_BOX(.id = "three", .width = {.kind = SPFX_UI_SIZE_GROW, .value = 3},
                          .height = {.kind = SPFX_UI_SIZE_GROW, .max = 30}));
  spfx_ui_begin(ui, UI_BOX(.id = "fit", .pad_x = SPFX_UI_PT(3), .pad_y = SPFX_UI_PT(2)));
  spfx_ui_leaf(ui, UI_BOX(.width = SPFX_UI_PT(10), .height = SPFX_UI_PT(11)));
  spfx_ui_leaf(ui, UI_BOX(.width = SPFX_UI_PT(20), .height = SPFX_UI_PT(12)));
  spfx_ui_end(ui);
  spfx_ui_end(ui);
}

TEST(each_kind_of_size) {
  ui_fixture f;
  run(&f, 620, 110, 1, build_sizes);
  // 600 inside the padding, less five gaps, 50, 112, 150 and 26 leaves 242 to share 1 to 3:
  // 60.5 and 181.5, whose edges are rounded to 334..395 and 399..580.
  CHECK_RECT(ui_rect_at(&f, "row/pt"), 10, 5, 50, 20);
  CHECK_RECT(ui_rect_at(&f, "row/token"), 64, 5, 112, 26);
  CHECK_RECT(ui_rect_at(&f, "row/percent"), 180, 5, 150, 50);
  CHECK_RECT(ui_rect_at(&f, "row/one"), 334, 5, 61, 100);
  CHECK_RECT(ui_rect_at(&f, "row/three"), 399, 5, 181, 30);
  CHECK_RECT(ui_rect_at(&f, "row/fit"), 584, 5, 26, 27);
  spfx_ui_set_prefs(f.ui, &(spfx_ui_prefs){.density = SPFX_UI_TOUCH});
  ui_step(&f);
  CHECK_RECT(ui_rect_at(&f, "row/token"), 64, 5, 150, 44);
  ui_fixture_close(&f);
}

static void build_bounds(spfx_ui *ui, void *user) {
  (void)user;
  spfx_ui_begin(ui, UI_BOX(.id = "row", FILL, .layout = SPFX_UI_ROW));
  spfx_ui_leaf(ui, UI_BOX(.id = "low", .width = {.kind = SPFX_UI_SIZE_GROW, .max = 40}));
  spfx_ui_leaf(ui, UI_BOX(.id = "high", .width = {.kind = SPFX_UI_SIZE_GROW, .min = 180}));
  spfx_ui_leaf(ui, UI_BOX(.id = "a", .width = SPFX_UI_GROW));
  spfx_ui_leaf(ui, UI_BOX(.id = "b", .width = SPFX_UI_GROW));
  spfx_ui_end(ui);
  // Inside a parent that fits its content, a share of the space counts only with its least.
  spfx_ui_begin(ui, UI_BOX(.id = "tight", .layout = SPFX_UI_ROW, .anchor = SPFX_UI_BOTTOM_LEFT));
  spfx_ui_leaf(ui, UI_BOX(.width = SPFX_UI_PT(30), .height = SPFX_UI_PT(10)));
  spfx_ui_leaf(ui, UI_BOX(.width = {.kind = SPFX_UI_SIZE_GROW, .min = 12}, .height = SPFX_UI_GROW));
  spfx_ui_leaf(ui, UI_BOX(.width = {.kind = SPFX_UI_SIZE_PERCENT, .value = 0, .min = 5}));
  spfx_ui_end(ui);
}

TEST(bounds_settle_before_the_rest_is_shared) {
  ui_fixture f;
  run(&f, 400, 100, 1, build_bounds);
  CHECK_RECT(ui_rect_at(&f, "low"), 0, 0, 40, 0);
  CHECK_RECT(ui_rect_at(&f, "high"), 40, 0, 180, 0);
  CHECK_RECT(ui_rect_at(&f, "a"), 220, 0, 90, 0);
  CHECK_RECT(ui_rect_at(&f, "b"), 310, 0, 90, 0);
  CHECK_RECT(ui_rect_at(&f, "tight"), 0, 90, 47, 10);
  ui_fixture_close(&f);
}

static void build_nonsense(spfx_ui *ui, void *user) {
  (void)user;
  spfx_ui_size nan_size = {.kind = SPFX_UI_SIZE_PT, .value = NAN, .min = -INFINITY, .max = NAN};
  spfx_ui_begin(ui, UI_BOX(.id = "nan", .width = nan_size, .height = SPFX_UI_PT(-5), .gap = nan_size,
                           .pad_x = nan_size, .offset = {NAN, INFINITY}, .text_size = NAN, .text = "x"));
  spfx_ui_leaf(ui, UI_BOX(.width = {.kind = 99, .token = 65535, .value = 4},
                          .height = {.kind = SPFX_UI_SIZE_GROW, .value = INFINITY}, .layout = 200,
                          .align = 77, .justify = 99, .anchor = 250, .role = 255, .icon = 255, .cursor = 255,
                          .fade = NAN, .style = 65535));
  spfx_ui_end(ui);
  spfx_ui_leaf(ui, UI_BOX(.id = "token", .width = {.kind = SPFX_UI_SIZE_TOKEN, .token = 60000}));
}

TEST(sizes_that_make_no_sense_count_as_zero) {
  ui_fixture f;
  run(&f, 100, 100, 1, build_nonsense);
  spfx_rect r = ui_rect_at(&f, "nan");
  CHECK(r.w == 0 && r.h == 0 && isfinite(r.x) && isfinite(r.y));
  CHECK_NEAR(ui_rect_at(&f, "token").w, 0, 0);
  ui_dump_of(&f);
  ui_fixture_close(&f);
}

static float overflow_width;
static void build_overflow(spfx_ui *ui, void *user) {
  (void)user;
  spfx_ui_begin(ui, UI_BOX(.id = "row", .width = SPFX_UI_PT(overflow_width), .layout = SPFX_UI_ROW));
  spfx_ui_leaf(ui, UI_BOX(.id = "fixed", .width = SPFX_UI_PT(60), .height = SPFX_UI_PT(10)));
  spfx_ui_leaf(ui, UI_BOX(.id = "grow", .width = {.kind = SPFX_UI_SIZE_GROW, .min = 15}));
  spfx_ui_leaf(ui, UI_BOX(.id = "text", .text = "A rather long piece of text"));
  spfx_ui_begin(ui, UI_BOX(.id = "panel", .layout = SPFX_UI_ROW));
  spfx_ui_leaf(ui, UI_BOX(.width = SPFX_UI_PT(80), .height = SPFX_UI_PT(10)));
  spfx_ui_end(ui);
  spfx_ui_end(ui);
}

TEST(what_gives_way_first_when_space_is_short) {
  ui_fixture f;
  overflow_width = 1000;
  run(&f, 1000, 100, 1, build_overflow);
  float text = ui_rect_at(&f, "text").w;
  CHECK(text > 50);
  CHECK_NEAR(ui_rect_at(&f, "grow").w, 1000 - 60 - 80 - text, 1);

  overflow_width = 60 + 15 + 80 + 40; // The growing box first, then the text.
  ui_step(&f);
  CHECK_NEAR(ui_rect_at(&f, "grow").w, 15, 0.01);
  CHECK_NEAR(ui_rect_at(&f, "text").w, 40, 0.01);
  CHECK_NEAR(ui_rect_at(&f, "panel").w, 80, 0.01);

  overflow_width = 60 + 15 + 13 + 30; // Text keeps the width of one letter, then containers give way.
  ui_step(&f);
  CHECK_NEAR(ui_rect_at(&f, "text").w, 13, 0.01);
  CHECK_NEAR(ui_rect_at(&f, "panel").w, 30, 0.01);

  overflow_width = 20; // Points never do.
  ui_step(&f);
  CHECK_NEAR(ui_rect_at(&f, "fixed").w, 60, 0.01);
  CHECK_NEAR(ui_rect_at(&f, "panel").w, 0, 0.01);
  ui_fixture_close(&f);
}

static float paragraph_width;
static float paragraph_height;
static void build_paragraph(spfx_ui *ui, void *user) {
  (void)user;
  spfx_ui_begin(ui,
                UI_BOX(.id = "column", .width = SPFX_UI_PT(paragraph_width),
                       .height = paragraph_height > 0 ? SPFX_UI_PT(paragraph_height) : (spfx_ui_size){0}));
  spfx_ui_leaf(ui, UI_BOX(.id = "text", .flags = SPFX_UI_WRAP,
                          .text = "Several words that need more than one line when the column is narrow."));
  spfx_ui_leaf(ui, UI_BOX(.id = "below", .height = SPFX_UI_PT(10), .width = SPFX_UI_GROW));
  spfx_ui_end(ui);
}

TEST(wrapped_text_is_as_tall_as_its_width_makes_it) {
  ui_fixture f;
  paragraph_width = 2000;
  paragraph_height = 0;
  run(&f, 2000, 1000, 1, build_paragraph);
  float line = ui_rect_at(&f, "text").h, wide = ui_rect_at(&f, "text").w;
  CHECK(line > 0);
  paragraph_width = floorf(wide / 2) + 20;
  ui_step(&f);
  spfx_rect text = ui_rect_at(&f, "text");
  CHECK(text.h > line * 1.5f && text.w <= paragraph_width);
  CHECK_NEAR(ui_rect_at(&f, "below").y, text.h, 0.01);
  CHECK_NEAR(ui_rect_at(&f, "column").h, text.h + 10, 0.01);
  // Too little height leaves whole lines, never less than one.
  paragraph_width = floorf(wide / 6) + 20;
  ui_step(&f);
  CHECK(ui_rect_at(&f, "text").h > line * 4);
  paragraph_height = line * 2.5f + 10;
  ui_step(&f);
  ui_node *n = ui_node_by_id(ui_inner(&f), ui_id_at(&f, "text").id);
  CHECK_INT(n->text_lines, 2);
  CHECK_NEAR(ui_rect_at(&f, "column/below").h, 10, 0.01);
  paragraph_height = 11;
  ui_step(&f);
  CHECK_NEAR(ui_rect_at(&f, "text").h, line, 1.01);
  ui_fixture_close(&f);
}

static void build_stack(spfx_ui *ui, void *user) {
  (void)user;
  static const char *const names[] = {"0", "1", "2", "3", "4", "5", "6", "7", "8"};
  spfx_ui_begin(ui, UI_BOX(.id = "stack", FILL, .layout = SPFX_UI_STACK, .pad_x = SPFX_UI_PT(10)));
  for (int i = 0; i < 9; i++)
    spfx_ui_leaf(ui, UI_BOX(.id = names[i], .anchor = (uint8_t)i, .width = SPFX_UI_PT(20),
                            .height = SPFX_UI_PT(10), .offset = {1, 2}));
  spfx_ui_leaf(ui, UI_BOX(.id = "all", FILL));
  spfx_ui_leaf(ui, UI_BOX(.id = "half", .width = SPFX_UI_PERCENT(50), .height = SPFX_UI_PERCENT(50),
                          .anchor = SPFX_UI_MIDDLE));
  spfx_ui_end(ui);
}

TEST(a_stack_places_by_anchor_and_offset) {
  ui_fixture f;
  run(&f, 220, 100, 1, build_stack);
  char path[16] = "stack/0";
  for (int i = 0; i < 9; i++) {
    path[6] = (char)('0' + i);
    CHECK_RECT(ui_rect_at(&f, path), 11 + (i % 3) * 90, 2 + (i / 3) * 45, 20, 10);
  }
  CHECK_RECT(ui_rect_at(&f, "all"), 10, 0, 200, 100);
  CHECK_RECT(ui_rect_at(&f, "half"), 60, 25, 100, 50);
  ui_fixture_close(&f);
}

static uint8_t justify, align;
static void build_aligned(spfx_ui *ui, void *user) {
  (void)user;
  spfx_ui_begin(ui, UI_BOX(FILL, .layout = SPFX_UI_ROW, .justify = justify, .align = align));
  spfx_ui_leaf(ui, UI_BOX(.id = "a", .width = SPFX_UI_PT(20), .height = SPFX_UI_PT(10)));
  spfx_ui_begin(ui, UI_BOX(.id = "b"));
  spfx_ui_leaf(ui, UI_BOX(.width = SPFX_UI_PT(30), .height = SPFX_UI_PT(20)));
  spfx_ui_end(ui);
  spfx_ui_end(ui);
}

TEST(alignment_along_and_across) {
  ui_fixture f;
  run(&f, 100, 60, 1, build_aligned);
  CHECK_RECT(ui_rect_at(&f, "a"), 0, 0, 20, 10);
  CHECK_RECT(ui_rect_at(&f, "b"), 20, 0, 30, 20);
  justify = align = SPFX_UI_CENTER;
  ui_step(&f);
  CHECK_RECT(ui_rect_at(&f, "a"), 25, 25, 20, 10);
  CHECK_RECT(ui_rect_at(&f, "b"), 45, 20, 30, 20);
  justify = align = SPFX_UI_END;
  ui_step(&f);
  CHECK_RECT(ui_rect_at(&f, "a"), 50, 50, 20, 10);
  justify = SPFX_UI_BETWEEN;
  align = SPFX_UI_STRETCH;
  ui_step(&f);
  CHECK_RECT(ui_rect_at(&f, "a"), 0, 0, 20, 10); // Points stay as they are.
  CHECK_RECT(ui_rect_at(&f, "b"), 70, 0, 30, 60);
  justify = align = 0;
  ui_fixture_close(&f);
}

static void build_flow(spfx_ui *ui, void *user) {
  (void)user;
  spfx_ui_begin(ui, UI_BOX(.id = "flow", .width = SPFX_UI_GROW, .layout = SPFX_UI_ROW, .flags = SPFX_UI_WRAP,
                           .gap = SPFX_UI_PT(5), .align = SPFX_UI_CENTER));
  static const char *const names[] = {"a", "b", "c", "d"};
  for (int i = 0; i < 4; i++)
    spfx_ui_leaf(ui, UI_BOX(.id = names[i], .width = SPFX_UI_PT(i == 3 ? 150 : 40),
                            .height = SPFX_UI_PT(i == 1 ? 20 : 10)));
  spfx_ui_end(ui);
}

TEST(a_wrapping_row_starts_new_lines) {
  ui_fixture f;
  run(&f, 100, 100, 1, build_flow);
  CHECK_RECT(ui_rect_at(&f, "a"), 0, 5, 40, 10);
  CHECK_RECT(ui_rect_at(&f, "b"), 45, 0, 40, 20);
  CHECK_RECT(ui_rect_at(&f, "c"), 0, 25, 40, 10);
  CHECK_RECT(ui_rect_at(&f, "d"), 0, 40, 150, 10); // Too wide for any line, so it has its own.
  CHECK_RECT(ui_rect_at(&f, "flow"), 0, 0, 100, 50);
  ui_fixture_close(&f);
}

static void build_sentence(spfx_ui *ui, void *user) {
  (void)user;
  spfx_ui_begin(
      ui, UI_BOX(.id = "sentence", .width = SPFX_UI_GROW, .layout = SPFX_UI_ROW, .flags = SPFX_UI_WRAP));
  spfx_ui_leaf(ui, UI_BOX(.id = "small", .text = "Wait", .text_size = 10));
  spfx_ui_leaf(ui, UI_BOX(.id = "large", .text = "3", .text_size = 30));
  spfx_ui_begin(ui, UI_BOX(.id = "field", .height = SPFX_UI_PT(60), .pad_y = SPFX_UI_PT(4),
                           .layout = SPFX_UI_ROW, .align = SPFX_UI_CENTER));
  spfx_ui_leaf(ui, UI_BOX(.width = SPFX_UI_PT(5), .height = SPFX_UI_PT(5)));
  spfx_ui_leaf(ui, UI_BOX(.id = "value", .text = "seconds", .text_size = 13));
  spfx_ui_end(ui);
  spfx_ui_end(ui);
}

static double baseline_of(ui_fixture *f, const char *path) {
  ui_node *n = ui_node_by_id(ui_inner(f), ui_id_at(f, path).id);
  spfx_rect icon, text;
  ui_content_of(f->ui, ui_inner(f), n, &icon, &text);
  return (double)(text.y + txt_layout_size(ui_text_of(f->ui, ui_inner(f), n)).ascent);
}

TEST(a_wrapping_row_lines_up_its_text) {
  ui_fixture f;
  run(&f, 400, 200, 1, build_sentence);
  double base = baseline_of(&f, "small");
  CHECK(base > 20);
  CHECK_NEAR(baseline_of(&f, "large"), base, 1.01); // Each is rounded to whole pixels.
  CHECK_NEAR(baseline_of(&f, "value"), base, 1.01);
  spfx_rect row = ui_rect_at(&f, "sentence"), field = ui_rect_at(&f, "field");
  CHECK(field.y >= 0 && field.y + field.h <= row.h + 0.01f);
  ui_fixture_close(&f);
}

// Fields, numbers and combos draw their value themselves, in the middle of the box, and declare no text.
static const ui_widget self_drawn[] = {UI_W_FIELD, UI_W_NUMBER, UI_W_COMBO};

static void build_values(spfx_ui *ui, void *user) {
  float size = *(float *)user;
  spfx_ui_begin(
      ui, UI_BOX(.id = "sentence", .width = SPFX_UI_GROW, .layout = SPFX_UI_ROW, .flags = SPFX_UI_WRAP));
  spfx_ui_leaf(ui, UI_BOX(.id = "words", .text = "jumps", .text_size = 13));
  spfx_ui_leaf(ui, UI_BOX(.id = "like", .text = "0", .text_size = size)); // As tall as the values.
  for (int i = 0; i < BAS_COUNT(self_drawn); i++) {
    ui_open(ui,
            UI_BOX(.key = (uint64_t)i + 1, .label = "Value", .text_size = size, .width = SPFX_UI_PT(40),
                   .height = SPFX_UI_TOKEN(CONTROL_H)),
            self_drawn[i], NULL);
    ui_close(ui);
  }
  spfx_ui_end(ui);
}

TEST(values_in_a_sentence_stand_on_its_baseline) {
  for (float size = 9; size <= 20; size += 11) {
    ui_fixture f;
    ui_fixture_open(&f, 400, 200, build_values, &size);
    ui_step(&f);
    double base = baseline_of(&f, "words");
    ui_node *like = ui_node_by_id(ui_inner(&f), ui_id_at(&f, "like").id);
    txt_size line = txt_layout_size(ui_text_of(f.ui, ui_inner(&f), like));
    for (int i = 0; i < BAS_COUNT(self_drawn); i++) {
      char path[16];
      snprintf(path, sizeof(path), "Value#%d", i);
      spfx_rect r = ui_rect_at(&f, path);
      CHECK_NEAR(r.y + (r.h - line.height) / 2 + line.ascent, base, 1.01);
    }
    ui_fixture_close(&f);
  }
}

TEST(values_make_room_for_larger_text) {
  ui_fixture f;
  float size = 13;
  ui_fixture_open(&f, 400, 400, build_values, &size);
  ui_step(&f);
  CHECK_NEAR(ui_rect_at(&f, "Value").h, 26, 0.01);
  spfx_ui_set_prefs(f.ui, &(spfx_ui_prefs){.text_scale = 3});
  ui_step(&f);
  float line = ui_rect_at(&f, "like").h;
  CHECK(line > 40);
  for (int i = 0; i < BAS_COUNT(self_drawn); i++) {
    char path[16];
    snprintf(path, sizeof(path), "Value#%d", i);
    CHECK(ui_rect_at(&f, path).h >= line - 0.01f);
  }
  ui_fixture_close(&f);
}

typedef struct mixed_line {
  uint8_t align;
  float words, big; // Text sizes. 0: leaves that one out.
} mixed_line;

static void build_mixed_line(spfx_ui *ui, void *user) {
  const mixed_line *m = user;
  spfx_ui_begin(ui, UI_BOX(.id = "row", .width = SPFX_UI_GROW, .layout = SPFX_UI_ROW, .align = m->align,
                           .flags = SPFX_UI_WRAP));
  if (m->words > 0) spfx_ui_leaf(ui, UI_BOX(.id = "words", .text = "Jump", .text_size = m->words));
  if (m->big > 0) spfx_ui_leaf(ui, UI_BOX(.id = "big", .text = "Jump", .text_size = m->big));
  ui_open(ui,
          UI_BOX(.id = "icon", .icon = SPFX_UI_ICON_UNDO, .width = SPFX_UI_PT(16), .height = SPFX_UI_PT(16)),
          UI_W_BUTTON, NULL);
  ui_close(ui);
  ui_open(ui, UI_BOX(.id = "slider", .width = SPFX_UI_PT(60), .height = SPFX_UI_PT(26)), UI_W_SLIDER, NULL);
  ui_close(ui);
  if (m->words > 0) {
    ui_open(ui, UI_BOX(.id = "field", .width = SPFX_UI_PT(60), .height = SPFX_UI_PT(26)), UI_W_FIELD, NULL);
    ui_close(ui);
    ui_open(ui, UI_BOX(.id = "number", .width = SPFX_UI_PT(60), .height = SPFX_UI_PT(26)), UI_W_NUMBER, NULL);
    ui_close(ui);
  }
  spfx_ui_leaf(ui, UI_BOX(.id = "rule", .width = SPFX_UI_PT(1), .height = SPFX_UI_GROW));
  spfx_ui_leaf(ui, UI_BOX(.id = "next", .width = SPFX_UI_PT(390), .height = SPFX_UI_PT(10)));
  spfx_ui_end(ui);
}

TEST(boxes_without_text_are_centred_on_the_capitals) {
  const float scales[] = {1, 1.5f, 2};
  for (int k = 0; k < 6; k++) {
    mixed_line m = {.words = 13, .big = k < 3 ? 0 : 30};
    float points = scales[k % 3];
    double scale = (double)points;
    ui_fixture f;
    ui_fixture_open_with(&f, &(spfx_ui_desc){0},
                         &(spfx_ui_surface_desc){.width = 400 * points,
                                                 .height = 200 * points,
                                                 .scale = points,
                                                 .build = build_mixed_line,
                                                 .user = &m});
    ui_step(&f);
    // Of the largest text in the line.
    ui_node *n = ui_node_by_id(ui_inner(&f), ui_id_at(&f, m.big > 0 ? "big" : "words").id);
    txt_size size = txt_layout_size(ui_text_of(f.ui, ui_inner(&f), n));
    spfx_rect mark, text;
    ui_content_of(f.ui, ui_inner(&f), n, &mark, &text);
    double base = (double)text.y * scale + (double)size.ascent; // Pixels.
    CHECK(size.capitals > 5);
    const char *boxes[] = {"icon", "slider"};
    for (int i = 0; i < 2; i++) {
      spfx_rect r = ui_rect_at(&f, boxes[i]);
      double top = (double)r.y * scale;
      CHECK_NEAR(top + (double)r.h * scale / 2, base - (double)size.capitals / 2, 0.51);
      CHECK_NEAR(top, round(top), 0.001);
    }
    spfx_rect rule = ui_rect_at(&f, "rule"), next = ui_rect_at(&f, "next");
    CHECK_NEAR(rule.y, 0, 0.01);
    CHECK_NEAR(next.y, rule.h, 0.01);
    const char *all[] = {"words", "icon", "slider", "field", "number"};
    for (int i = 0; i < 5; i++) {
      spfx_rect r = ui_rect_at(&f, all[i]);
      CHECK(r.y >= -0.001f && r.y + r.h <= next.y + 0.001f);
    }
    ui_fixture_close(&f);
  }
}

TEST(boxes_in_a_line_without_text_are_centred_on_each_other) {
  ui_fixture f;
  mixed_line m = {0};
  ui_fixture_open(&f, 400, 200, build_mixed_line, &m);
  ui_step(&f);
  CHECK_RECT(ui_rect_at(&f, "slider"), 16, 0, 60, 26);
  CHECK_RECT(ui_rect_at(&f, "icon"), 0, 5, 16, 16);
  CHECK_RECT(ui_rect_at(&f, "next"), 0, 26, 390, 10);
  m = (mixed_line){.words = 13, .align = SPFX_UI_END}; // Asked for, so it wins.
  ui_step(&f);
  CHECK_NEAR(ui_rect_at(&f, "icon").y, 10, 0.01);
  spfx_rect words = ui_rect_at(&f, "words");
  CHECK_NEAR(words.y + words.h, 26, 0.01);
  ui_fixture_close(&f);
}

static void build_glued(spfx_ui *ui, void *user) {
  bool glue = *(bool *)user;
  spfx_ui_begin(ui, UI_BOX(.id = "row", .width = SPFX_UI_GROW, .gap = SPFX_UI_PT(5), .layout = SPFX_UI_ROW,
                           .flags = SPFX_UI_WRAP));
  spfx_ui_leaf(ui, UI_BOX(.id = "a", .width = SPFX_UI_PT(50), .height = SPFX_UI_PT(10)));
  spfx_ui_leaf(ui, UI_BOX(.id = "b", .width = SPFX_UI_PT(40), .height = SPFX_UI_PT(10)));
  spfx_ui_leaf(ui, UI_BOX(.id = "stop", .width = SPFX_UI_PT(8), .height = SPFX_UI_PT(10),
                          .flags = glue ? SPFX_UI_GLUE : 0));
  spfx_ui_end(ui);
}

TEST(a_glued_box_moves_with_the_one_before) {
  bool glue = false;
  ui_fixture f;
  ui_fixture_open(&f, 100, 100, build_glued, &glue);
  ui_step(&f);
  CHECK_RECT(ui_rect_at(&f, "b"), 55, 0, 40, 10); // They fit, and the full stop goes to the next line.
  CHECK_RECT(ui_rect_at(&f, "stop"), 0, 15, 8, 10);
  glue = true;
  spfx_ui_invalidate(f.ui, f.surface);
  ui_step(&f);
  CHECK_RECT(ui_rect_at(&f, "b"), 0, 15, 40, 10);
  CHECK_RECT(ui_rect_at(&f, "stop"), 40, 15, 8, 10);
  ui_fixture_close(&f);
}

static void build_bars(spfx_ui *ui, void *user) {
  (void)user;
  spfx_ui_begin(ui, UI_BOX(.id = "top", .width = SPFX_UI_GROW, .flags = SPFX_UI_SAFE_AREA));
  spfx_ui_begin(ui, UI_BOX(.id = "nested", .width = SPFX_UI_GROW, .flags = SPFX_UI_SAFE_AREA));
  spfx_ui_leaf(ui, UI_BOX(.id = "content", .width = SPFX_UI_GROW, .height = SPFX_UI_PT(20)));
  spfx_ui_end(ui);
  spfx_ui_end(ui);
  spfx_ui_begin(ui, UI_BOX(.id = "bottom", .width = SPFX_UI_GROW, .flags = SPFX_UI_SAFE_AREA,
                           .anchor = SPFX_UI_BOTTOM));
  spfx_ui_leaf(ui, UI_BOX(.id = "button", .width = SPFX_UI_GROW, .height = SPFX_UI_PT(10)));
  spfx_ui_end(ui);
  spfx_ui_begin(ui, UI_BOX(.id = "middle", .width = SPFX_UI_PT(50), .flags = SPFX_UI_SAFE_AREA,
                           .anchor = SPFX_UI_MIDDLE));
  spfx_ui_leaf(ui, UI_BOX(.width = SPFX_UI_PT(10), .height = SPFX_UI_PT(10)));
  spfx_ui_end(ui);
}

TEST(safe_area_pads_by_what_a_box_overlaps) {
  ui_fixture f;
  ui_fixture_open_with(
      &f, &(spfx_ui_desc){0},
      &(spfx_ui_surface_desc){
          .width = 400, .height = 800, .scale = 2, .safe_area = {10, 88, 390, 644}, .build = build_bars});
  ui_step(&f);
  CHECK_RECT(ui_rect_at(&f, "top"), 0, 0, 200, 64); // 44 for the notch and 20 for the content, once.
  CHECK_RECT(ui_rect_at(&f, "content"), 5, 44, 195, 20);
  CHECK_RECT(ui_rect_at(&f, "bottom"), 0, 356, 200, 44);
  CHECK_RECT(ui_rect_at(&f, "button"), 5, 356, 195, 10);
  CHECK_RECT(ui_rect_at(&f, "middle"), 75, 195, 50, 10);
  ui_fixture_close(&f);
}

static void build_thirds(spfx_ui *ui, void *user) {
  (void)user;
  spfx_ui_begin(ui, UI_BOX(.id = "row", FILL, .layout = SPFX_UI_ROW));
  for (uint64_t i = 1; i <= 7; i++) {
    spfx_ui_begin(ui, UI_BOX(.key = i, .width = SPFX_UI_GROW, .height = SPFX_UI_PT(10.3f)));
    spfx_ui_leaf(ui, UI_BOX(FILL));
    spfx_ui_end(ui);
  }
  spfx_ui_end(ui);
  spfx_ui_begin(ui, UI_BOX(.id = "tall"));
  for (uint64_t i = 1; i <= 1000; i++)
    spfx_ui_leaf(ui, UI_BOX(.key = i, .width = SPFX_UI_PT(5), .height = SPFX_UI_PT(10.3f)));
  spfx_ui_end(ui);
}

TEST(edges_lie_on_pixels_without_gaps_or_drift) {
  static const float scales[] = {1, 1.25f, 1.5f, 1.75f, 2, 3};
  for (int k = 0; k < BAS_COUNT(scales); k++) {
    ui_fixture f;
    double scale = (double)scales[k];
    run(&f, 1001, 500, scales[k], build_thirds);
    ui_surface *s = ui_inner(&f);
    const ui_node *row = ui_node_by_id(s, ui_id_at(&f, "row").id);
    double edge = 0;
    for (uint32_t i = row->first_child; i; i = ui_at(s, i)->next) {
      const ui_node *n = ui_at(s, i), *inner = ui_at(s, n->first_child);
      double x0 = (double)n->rect.x * scale, x1 = (double)(n->rect.x + n->rect.w) * scale;
      CHECK_NEAR(x0, edge, 0.001);
      CHECK_NEAR(x1, round(x1), 0.001);
      CHECK_NEAR(inner->rect.x, n->rect.x, 0);
      CHECK_NEAR(inner->rect.w, n->rect.w, 0);
      edge = round(x1);
    }
    CHECK_NEAR(edge, 1001, 0);
    const ui_node *tall = ui_node_by_id(s, ui_id_at(&f, "tall").id);
    const ui_node *last = ui_at(s, tall->last_child);
    // A thousand rounded heights would be off by hundreds of pixels.
    CHECK_NEAR((double)last->rect.y, 999 * (double)10.3f, 0.51 / scale + 0.001);
    ui_fixture_close(&f);
  }
}

static void build_text_row(spfx_ui *ui, void *user) {
  (void)user;
  spfx_ui_leaf(ui, UI_BOX(.id = "row", .text = "Row", .height = SPFX_UI_TOKEN(ROW_H)));
  spfx_ui_leaf(ui, UI_BOX(.id = "icon", .text = "Row", .icon = SPFX_UI_ICON_CHECK));
}

TEST(rows_grow_with_larger_text) {
  ui_fixture f;
  run(&f, 200, 200, 1, build_text_row);
  CHECK_NEAR(ui_rect_at(&f, "row").h, 26, 0.01);
  CHECK_NEAR(ui_rect_at(&f, "icon").w, ui_rect_at(&f, "row").w + 16 + 4, 0.01);
  CHECK_NEAR(ui_row_height(f.ui, ui_inner(&f), (spfx_ui_size){0}), 26, 0);
  spfx_ui_set_prefs(f.ui, &(spfx_ui_prefs){.text_scale = 3});
  ui_step(&f);
  CHECK(ui_rect_at(&f, "row").h > 40);
  CHECK(ui_row_height(f.ui, ui_inner(&f), (spfx_ui_size){0}) >= (double)ui_rect_at(&f, "row").h);
  ui_fixture_close(&f);
}

static void build_text_bars(spfx_ui *ui, void *user) {
  (void)user;
  static const char *const titles[] = {"Scene", "Game"};
  static const spfx_ui_menu_item items[] = {{.command = 1, .label = "Open"},
                                            {.command = 2, .label = "Close"}};
  static const spfx_ui_menu_item menus[] = {{.label = "File", .items = items, .count = 2}};
  int active = 0;
  spfx_ui_begin(ui, UI_BOX(.id = "all", .layout = SPFX_UI_COLUMN, .align = SPFX_UI_START));
  spfx_ui_leaf(ui, UI_BOX(.id = "row", .text = "Row", .height = SPFX_UI_TOKEN(ROW_H)));
  spfx_ui_menu_bar(ui, menus, 1);
  spfx_ui_tabs(ui, "Views", &active, titles, 2, NULL);
  spfx_ui_begin(ui, UI_BOX(.id = "tools", .layout = SPFX_UI_ROW, .height = SPFX_UI_TOKEN(CONTROL_H),
                           .pad_y = SPFX_UI_PT(4)));
  spfx_ui_button(ui, "Play", NULL);
  spfx_ui_end(ui);
  spfx_ui_begin(ui, UI_BOX(.id = "list", .height = SPFX_UI_TOKEN(ROW_H), .flags = SPFX_UI_SCROLL_Y));
  spfx_ui_leaf(ui, UI_BOX(.id = "long", .height = SPFX_UI_PT(200)));
  spfx_ui_end(ui);
  spfx_ui_end(ui);
}

TEST(bars_and_items_that_hold_text_in_other_boxes_grow_with_it) {
  static const float scales[] = {1, 2};
  for (int round = 0; round < 2; round++) {
    ui_fixture f;
    run(&f, 400, 400, 1, build_text_bars);
    spfx_ui_set_prefs(f.ui, &(spfx_ui_prefs){.text_scale = scales[round]});
    ui_step(&f);
    ui_surface *s = ui_inner(&f);
    float least = ui_rect_at(&f, "all/row").h;
    CHECK(round ? least > 30 : least == 26);
    int seen[UI_W_COUNT] = {0};
    for (int i = 0; i < s->order.count; i++) { // Open the menu.
      const ui_node *n = ui_at(s, s->order.items[i]);
      if (n->decl.widget == UI_W_MENU_ITEM) ui_click(&f, n->rect.x + 5, n->rect.y + 5);
    }
    ui_step(&f);
    ui_step(&f);
    for (int i = 0; i < s->order.count; i++) {
      const ui_node *n = ui_at(s, s->order.items[i]);
      ui_widget w = (ui_widget)n->decl.widget;
      if (w != UI_W_MENU_BAR && w != UI_W_MENU_ITEM && w != UI_W_TABS && w != UI_W_TAB && w != UI_W_BUTTON)
        continue;
      CHECK(n->rect.h >= least - 0.01f && n->rect.h <= least + 1);
      seen[w]++;
    }
    CHECK(seen[UI_W_MENU_BAR] == 1 && seen[UI_W_MENU_ITEM] >= 2 && seen[UI_W_TABS] == 1);
    CHECK_NEAR(ui_rect_at(&f, "all/tools").h, least, 0.01); // Its padding gives way first.
    CHECK_NEAR(ui_rect_at(&f, "all/list").h, 26, 0.01);     // What scrolls has no need to grow.
    ui_fixture_close(&f);
  }
}

static void build_icon_buttons(spfx_ui *ui, void *user) {
  (void)user;
  spfx_ui_size own = SPFX_UI_PT(30);
  const struct {
    ui_widget widget;
    spfx_ui_box box;
  } made[] = {
      {UI_W_BUTTON, {.id = "text", .text = "Play"}},
      {UI_W_BUTTON, {.id = "icon", .icon = SPFX_UI_ICON_PLAY}},
      {UI_W_BUTTON, {.id = "both", .text = "Play", .icon = SPFX_UI_ICON_PLAY}},
      {UI_W_BUTTON, {.id = "own", .text = "Play", .icon = SPFX_UI_ICON_PLAY, .pad_x = own}},
      {UI_W_CHECKBOX, {.id = "check", .text = "Play", .icon = SPFX_UI_ICON_CHECK, .pad_x = own}},
  };
  for (int i = 0; i < BAS_COUNT(made); i++) {
    ui_open(ui, &made[i].box, made[i].widget, NULL);
    ui_close(ui);
  }
}

TEST(an_icon_sits_closer_to_the_edge_of_its_button) {
  ui_fixture f;
  run(&f, 400, 300, 1, build_icon_buttons);
  spfx_ui_style style = {.pad_x = SPFX_UI_PT(30), .text_size = SPFX_UI_PT(13)};
  spfx_ui_style_set(f.ui, "button", &style);
  ui_step(&f);
  float text = ui_rect_at(&f, "text").w - 60;
  CHECK(text > 10);
  CHECK_NEAR(ui_rect_at(&f, "icon").w, 60 + 16, 0.01);
  CHECK_NEAR(ui_rect_at(&f, "both").w, 8 + 16 + 4 + text + 30, 0.01);
  CHECK_NEAR(ui_rect_at(&f, "own").w, 30 + 16 + 4 + text + 30, 0.01);
  CHECK_NEAR(ui_rect_at(&f, "check").w, 30 + 16 + 8 + text + 30, 0.01);
  spfx_rect icon, words;
  ui_content_of(f.ui, ui_inner(&f), ui_node_by_id(ui_inner(&f), ui_id_at(&f, "both").id), &icon, &words);
  CHECK_NEAR(icon.x, 8, 0.01);
  style.pad_x = SPFX_UI_PT(2); // A game's narrow buttons don't get wider.
  spfx_ui_style_set(f.ui, "button", &style);
  ui_step(&f);
  CHECK_NEAR(ui_rect_at(&f, "both").w, 2 + 16 + 4 + text + 2, 0.01);
  ui_fixture_close(&f);
}

static void build_lines(spfx_ui *ui, void *user) {
  (void)user;
  spfx_ui_leaf(ui, UI_BOX(.id = "one", .text = "One line", .text_size = 10));
  spfx_ui_leaf(ui, UI_BOX(.id = "many", .text = "a\nb\nc", .text_size = 10, .flags = SPFX_UI_WRAP));
}

TEST(the_theme_spaces_the_lines_of_a_paragraph) {
  ui_fixture f;
  run(&f, 200, 300, 1, build_lines);
  float one = ui_rect_at(&f, "one").h;
  spfx_ui_theme theme;
  spfx_ui_theme_default(&theme);
  theme.line_spacing = 3;
  spfx_ui_set_theme(f.ui, &theme);
  ui_step(&f);
  CHECK_NEAR(ui_rect_at(&f, "many").h, 90, 0.01);
  CHECK_NEAR(ui_rect_at(&f, "one").h, one, 0.01);
  ui_fixture_close(&f);
}

TEST(zoom_leaves_fewer_points) {
  ui_fixture f;
  run(&f, 400, 200, 2, build_thirds);
  CHECK_NEAR(ui_rect_at(&f, "row").w, 200, 0.01);
  spfx_ui_set_prefs(f.ui, &(spfx_ui_prefs){.zoom = 2});
  ui_step(&f);
  CHECK_NEAR(ui_rect_at(&f, "row").w, 100, 0.01);
  ui_fixture_close(&f);
}
