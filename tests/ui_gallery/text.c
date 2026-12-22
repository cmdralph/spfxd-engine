// Text in every size, icons beside it, what custom drawing looks like, and all icons.
#include "page.h"

#define SAMPLE "Player speed 240 px/s — Jump buffering (fi) Wave AVATAR"

static void sizes(spfx_ui *ui) {
  static const spfx_ui_number_token tokens[] = {SPFX_UI_N_TEXT_S, SPFX_UI_N_TEXT_M, SPFX_UI_N_TEXT_L,
                                                SPFX_UI_N_TEXT_XL, SPFX_UI_N_TEXT_XXL};
  for (int i = 0; i < BAS_COUNT(tokens); i++)
    spfx_ui_label(ui, SAMPLE, BOX(.icon = SPFX_UI_ICON_LIGHT, .text_size = spfx_ui_points(ui, tokens[i])));
}

static void weights(spfx_ui *ui) {
  static const struct {
    const char *name;
    uint16_t weight;
  } all[] = {{"400 to read", 400}, {"500 to press", 500}, {"600 for names", 600}};
  spfx_ui_begin(ui, BOX(.id = "weights", .layout = SPFX_UI_ROW, .gap = SPFX_UI_TOKEN(SPACE_XL)));
  for (int i = 0; i < BAS_COUNT(all); i++) {
    uint16_t style = spfx_ui_style_set(ui, all[i].name,
                                       &(spfx_ui_style){.normal = {.text = {.token = SPFX_UI_C_TEXT}},
                                                        .text_size = SPFX_UI_TOKEN(TEXT_M),
                                                        .weight = all[i].weight});
    spfx_ui_label(ui, all[i].name, BOX(.style = style));
  }
  spfx_ui_label(ui, "Muted beside it", BOX(.style = SPFX_UI_STYLE_MUTED));
  spfx_ui_label(ui, "Changed", BOX(.style = SPFX_UI_STYLE_CHANGED, .icon = SPFX_UI_ICON_HISTORY));
  spfx_ui_label(ui, "0123 1111", BOX(.flags = SPFX_UI_TABULAR));
  spfx_ui_label(ui, "0123 8888", BOX(.flags = SPFX_UI_TABULAR));
  spfx_ui_end(ui);
}

static void paragraphs(spfx_ui *ui) {
  spfx_ui_begin(ui, BOX(.id = "paragraphs", .layout = SPFX_UI_ROW, .gap = SPFX_UI_TOKEN(SPACE_XL)));
  spfx_ui_label(ui,
                "The gate has no picture. gate.png was moved or deleted. Choose another one, or put the file "
                "back where it was, and this message goes away by itself.",
                BOX(.width = SPFX_UI_PT(280), .flags = SPFX_UI_WRAP));
  spfx_ui_label(ui, "One line that is longer than the room it has been given", BOX(.width = SPFX_UI_PT(200)));
  spfx_ui_begin(ui, BOX(.id = "sentence", .layout = SPFX_UI_ROW, .width = SPFX_UI_PT(300),
                        .flags = SPFX_UI_WRAP, .gap = SPFX_UI_TOKEN(SPACE_XS)));
  static double height = 2.5;
  spfx_ui_label(ui, "When you press Jump, the fox jumps", NULL);
  spfx_ui_number(ui, "height", &height, &(spfx_ui_number_desc){.box = {.width = {.min = 1}}, .unit = "m"});
  spfx_ui_label(ui, "high", NULL);
  spfx_ui_label(ui, ",", BOX(.flags = SPFX_UI_GLUE));
  spfx_ui_label(ui, "as long as it stands on the ground.", BOX(.flags = SPFX_UI_WRAP));
  spfx_ui_end(ui);
  spfx_ui_end(ui);
}

// Boxes without text in a sentence: each stands centred on the height of the capitals beside it.
static void controls_in_a_sentence(spfx_ui *ui, const char *id, float size) {
  static double glow = 40;
  uint16_t swatch = spfx_ui_style_set(
      ui, "swatch",
      &(spfx_ui_style){.normal = {.fill = {.token = SPFX_UI_C_ACCENT}}, .radius = SPFX_UI_TOKEN(RADIUS_S)});
  spfx_ui_begin(ui, BOX(.id = id, .layout = SPFX_UI_ROW, .width = SPFX_UI_PT(420), .flags = SPFX_UI_WRAP,
                        .gap = SPFX_UI_TOKEN(SPACE_XS)));
  spfx_ui_label(ui, "The Lantern glows", BOX(.text_size = size));
  spfx_ui_slider(ui, "Glow", &glow, 0, 100, BOX(.width = SPFX_UI_PT(72)));
  spfx_ui_label(ui, "bright, shines", BOX(.text_size = size));
  spfx_ui_button(ui, NULL, BOX(.icon = SPFX_UI_ICON_LIGHT, .label = "Light"));
  spfx_ui_label(ui, "when on and is painted", BOX(.text_size = size));
  spfx_ui_leaf(ui, BOX(.id = "swatch", .label = "Color", .style = swatch, .width = SPFX_UI_TOKEN(MARK),
                       .height = SPFX_UI_TOKEN(MARK)));
  spfx_ui_label(ui, "this color.", BOX(.text_size = size));
  spfx_ui_end(ui);
}

static void sentences(spfx_ui *ui) {
  spfx_ui_begin(ui, BOX(.id = "mixed", .layout = SPFX_UI_ROW, .gap = SPFX_UI_TOKEN(SPACE_XL)));
  controls_in_a_sentence(ui, "plain", spfx_ui_points(ui, SPFX_UI_N_TEXT_M));
  controls_in_a_sentence(ui, "large", spfx_ui_points(ui, SPFX_UI_N_TEXT_L));
  spfx_ui_end(ui);
}

static void draw_icons(spfx_ui_draw *draw, spfx_rect rect, void *user) {
  (void)user;
  spfx_color color = spfx_ui_draw_color(draw, SPFX_UI_C_TEXT);
  for (int i = 1; i < SPFX_UI_ICON_COUNT; i++) {
    float x = rect.x + (float)((i - 1) % 26) * 34, y = rect.y + (float)((i - 1) / 26) * 34;
    spfx_ui_draw_icon(draw, (spfx_ui_icon)i, (spfx_vec2){x, y}, 16, color);
    spfx_ui_draw_icon(draw, (spfx_ui_icon)i, (spfx_vec2){x, y + 76}, 24, color);
  }
}

static void draw_overlay(spfx_ui_draw *draw, spfx_rect rect, void *user) {
  (void)user;
  spfx_color line = spfx_ui_draw_color(draw, SPFX_UI_C_OVERLAY);
  spfx_color edge = spfx_ui_draw_color(draw, SPFX_UI_C_OVERLAY_EDGE);
  spfx_vec2 arc[33], frame[5];
  spfx_ui_draw_gradient(draw, rect, SPFX_UI_RGBA(0x24324AFF), SPFX_UI_RGBA(0xD98F4EFF), true);
  for (int i = 0; i < 33; i++) {
    float t = (float)i / 32;
    arc[i] = (spfx_vec2){rect.x + 20 + t * 180, rect.y + rect.h - 20 - 4 * t * (1 - t) * (rect.h - 40)};
  }
  spfx_ui_draw_path(draw, arc, 33, 3.5f, edge, 0, 0);
  spfx_ui_draw_path(draw, arc, 33, 1.5f, line, 6, 5);
  const float x = rect.x + 240, y = rect.y + 20, w = 120, h = rect.h - 40;
  const spfx_vec2 corners[] = {{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}, {x, y}};
  memcpy(frame, corners, sizeof(frame));
  spfx_ui_draw_path(draw, frame, 5, 3.5f, edge, 0, 0);
  spfx_ui_draw_path(draw, frame, 5, 1.5f, line, 0, 0);
  for (int i = 0; i < 4; i++)
    spfx_ui_draw_rect(draw, (spfx_rect){frame[i].x - 4, frame[i].y - 4, 8, 8}, line, 4, 1, edge);
  spfx_ui_draw_text(draw, (spfx_vec2){x + w + 16, y}, "Fox", 13, line);
}

static void surfaces(spfx_ui *ui) {
  static const uint16_t styles[] = {SPFX_UI_STYLE_PANEL, SPFX_UI_STYLE_POPUP, SPFX_UI_STYLE_TOOLTIP,
                                    SPFX_UI_STYLE_SELECTED};
  static const char *const names[] = {"Panel", "Popup", "Tooltip", "Selected"};
  spfx_ui_begin(ui, BOX(.id = "surfaces", .layout = SPFX_UI_ROW, .gap = SPFX_UI_TOKEN(SPACE_XL),
                        .height = SPFX_UI_PT(110), .align = SPFX_UI_CENTER));
  for (int i = 0; i < BAS_COUNT(styles); i++)
    spfx_ui_label(ui, names[i],
                  BOX(.style = styles[i], .width = SPFX_UI_PT(90), .height = SPFX_UI_PT(60),
                      .pad_x = SPFX_UI_TOKEN(SPACE_S)));
  spfx_ui_leaf(ui, BOX(.id = "overlay", .draw = draw_overlay, .width = SPFX_UI_PT(430),
                       .height = SPFX_UI_PT(110), .flags = SPFX_UI_CLIP));
  spfx_ui_end(ui);
}

void build_text_page(spfx_ui *ui, void *user) {
  (void)user;
  uint16_t window =
      spfx_ui_style_set(ui, "window", &(spfx_ui_style){.normal = {.fill = {.token = SPFX_UI_C_SURFACE_0}}});
  spfx_ui_begin(ui, BOX(.id = "page", .style = window, .width = SPFX_UI_GROW, .height = SPFX_UI_GROW,
                        .pad_x = SPFX_UI_TOKEN(SPACE_XL), .pad_y = SPFX_UI_TOKEN(SPACE_XL),
                        .gap = SPFX_UI_TOKEN(SPACE_L)));
  sizes(ui);
  weights(ui);
  paragraphs(ui);
  sentences(ui);
  surfaces(ui);
  spfx_ui_leaf(ui, BOX(.id = "icons", .draw = draw_icons, .width = SPFX_UI_GROW, .height = SPFX_UI_PT(150)));
  spfx_ui_end(ui);
}
