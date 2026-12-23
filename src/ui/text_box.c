// What a box holds itself: an icon and text. Its size, its place in the box, and how it gives way.
#include "ui/internal.h"

float ui_text_points(const spfx_ui *ui, const ui_node *node) {
  float size = node->decl.box.text_size;
  if (!(size > 0)) size = ui_points(ui, ui_style_of(ui, node)->text_size);
  if (!(size > 0)) size = spfx_ui_points(ui, SPFX_UI_N_TEXT_M);
  float scale = ui->scheme->prefs.text_scale > 0 ? ui->scheme->prefs.text_scale : 1;
  return BAS_MIN(BAS_MAX(size * scale, 1.0f), 1000.0f);
}

static txt_layout_desc describe(const spfx_ui *ui, const ui_surface *surface, const ui_node *node,
                                const char *text) {
  const spfx_ui_box *box = &node->decl.box;
  const spfx_ui_style *style = ui_style_of(ui, node);
  bool mono = box->flags & SPFX_UI_MONOSPACE;
  float points = ui_text_points(ui, node);
  uint32_t flags = TXT_ELLIPSIS;
  if (mono) flags |= TXT_MONOSPACE;
  if (box->flags & SPFX_UI_TABULAR) flags |= TXT_TABULAR;
  if (box->flags & SPFX_UI_SHOW_CONTROLS) flags |= TXT_SHOW_CONTROLS;
  return (txt_layout_desc){
      .text = bas_str(text),
      .font = {style->font ? style->font
               : mono      ? ui->scheme->theme.mono_font
                           : ui->scheme->theme.font},
      .px = points * surface->scale,
      .points = points,
      .weight = style->weight,
      .flags = flags,
  };
}

const txt_layout *ui_text_of(spfx_ui *ui, const ui_surface *surface, ui_node *node) {
  const spfx_ui_box *box = &node->decl.box;
  if (!box->text) return NULL;
  if (node->text && node->text_frame == ui->frame) return node->text;
  txt_layout_desc desc = describe(ui, surface, node, box->text);
  desc.max_width = node->text_limit;
  desc.max_lines = node->text_lines;
  if (box->flags & SPFX_UI_WRAP) { // A single line keeps the font's height, which rows are made for.
    desc.flags |= TXT_WRAP;
    desc.line_height = ui->scheme->theme.line_spacing * desc.px;
  }
  node->text = txt_layout_get(ui->text, &desc);
  node->text_frame = ui->frame;
  return node->text;
}

static bool draws_value(const ui_node *node) {
  uint8_t widget = node->decl.widget;
  return !node->decl.box.text && (widget == UI_W_FIELD || widget == UI_W_NUMBER || widget == UI_W_COMBO);
}

// Without any text there is still a line to measure, so the value may change without moving anything.
static txt_size value_size(spfx_ui *ui, const ui_surface *surface, const ui_node *node) {
  txt_layout_desc desc = describe(ui, surface, node, "");
  return txt_layout_size(txt_layout_get(ui->text, &desc));
}

double ui_value_height(spfx_ui *ui, const ui_surface *surface, const ui_node *node) {
  return draws_value(node) ? (double)value_size(ui, surface, node).line_height / (double)surface->scale : 0;
}

static void limit(ui_node *node, float width, int lines) {
  if (node->text_limit == width && node->text_lines == lines) return;
  node->text_limit = width;
  node->text_lines = lines;
  node->text = NULL;
}

// The icon's side and the space after it.
static void icon_size(const spfx_ui *ui, const ui_node *node, double *side, double *space) {
  const spfx_ui_box *box = &node->decl.box;
  // A check box has its focus ring around the square, which needs room beside the label.
  spfx_ui_number_token apart = node->decl.widget == UI_W_CHECKBOX ? SPFX_UI_N_SPACE_S : SPFX_UI_N_SPACE_XS;
  *side = box->icon ? (double)spfx_ui_points(ui, SPFX_UI_N_MARK) : 0;
  *space = box->icon && box->text ? (double)spfx_ui_points(ui, apart) : 0;
}

double ui_text_width(spfx_ui *ui, const ui_surface *surface, ui_node *node) {
  if (!node->decl.box.text && !node->decl.box.icon) return 0;
  double side, space;
  icon_size(ui, node, &side, &space);
  limit(node, 0, 0);
  const txt_layout *text = ui_text_of(ui, surface, node);
  // Whole pixels, so that rounding the box's edges never leaves less than the text needs.
  double width = text ? ceil((double)txt_layout_size(text).width) / (double)surface->scale : 0;
  return side + space + width;
}

double ui_text_height(spfx_ui *ui, const ui_surface *surface, ui_node *node, double width, double *least) {
  *least = 0;
  if (!node->decl.box.text && !node->decl.box.icon) return 0;
  double side, space, scale = (double)surface->scale;
  icon_size(ui, node, &side, &space);
  *least = side;
  const txt_layout *text = ui_text_of(ui, surface, node);
  if (!text) return side;
  double room = (width - side - space) * scale;
  // Half a pixel of tolerance keeps sums of fractions from cutting text that fits.
  if (room + 0.5 < ceil((double)txt_layout_size(text).width)) {
    limit(node, (float)BAS_MAX(floor(room + 0.01), 1.0), 0);
    text = ui_text_of(ui, surface, node);
  }
  txt_size size = txt_layout_size(text);
  *least = BAS_MAX(side, ceil((double)size.line_height) / scale);
  return BAS_MAX(side, ceil((double)size.height) / scale);
}

void ui_text_cut(spfx_ui *ui, const ui_surface *surface, ui_node *node, double height) {
  const txt_layout *text = ui_text_of(ui, surface, node);
  if (!text) return;
  txt_size size = txt_layout_size(text);
  double room = height * (double)surface->scale;
  if (size.lines <= 1 || size.line_height <= 0 || (double)size.height <= room + 0.5) return;
  int lines = (int)((room + 0.5) / (double)size.line_height);
  limit(node, node->text_limit, BAS_MAX(lines, 1));
}

// One line sits in the middle of its box; a paragraph starts at the top.
static bool in_middle(const ui_node *node) {
  return !(node->decl.box.flags & SPFX_UI_WRAP) && !node->first_child;
}

bool ui_text_base(spfx_ui *ui, const ui_surface *surface, ui_node *node, double height) {
  double scale = (double)surface->scale, top;
  txt_size size;
  if (draws_value(node)) { // In the middle of the whole box, whatever its padding.
    size = value_size(ui, surface, node);
    top = (height - (double)size.line_height / scale) / 2;
  } else {
    const txt_layout *text = ui_text_of(ui, surface, node);
    if (!text) return false;
    size = txt_layout_size(text);
    double room = height - node->pad[UI_Y][0] - node->pad[UI_Y][1];
    top = node->pad[UI_Y][0] + (in_middle(node) ? (room - (double)size.height / scale) / 2 : 0);
  }
  node->base = BAS_MAX(top + (double)size.ascent / scale, 0.0);
  node->capitals = (double)size.capitals / scale;
  return true;
}

void ui_content_of(spfx_ui *ui, const ui_surface *surface, ui_node *node, spfx_rect *icon, spfx_rect *text) {
  *icon = *text = (spfx_rect){0};
  double side, space, scale = (double)surface->scale;
  icon_size(ui, node, &side, &space);
  const txt_layout *layout = ui_text_of(ui, surface, node);
  double width = 0, height = 0;
  if (layout) {
    txt_size size = txt_layout_size(layout);
    width = (double)size.width / scale;
    height = (double)size.height / scale;
  }
  double left = (double)node->rect.x + node->pad[UI_X][0], top = (double)node->rect.y + node->pad[UI_Y][0];
  double free_x = (double)node->rect.w - node->pad[UI_X][0] - node->pad[UI_X][1] - side - space - width;
  double inner_y = (double)node->rect.h - node->pad[UI_Y][0] - node->pad[UI_Y][1];
  left -= node->scroll[UI_X];
  top -= node->scroll[UI_Y];
  if (free_x > 0 && node->decl.box.text_align == SPFX_UI_CENTER) left += free_x / 2;
  if (free_x > 0 && node->decl.box.text_align == SPFX_UI_END) left += free_x;
  bool middle = in_middle(node);
  double text_top = top + (middle ? (inner_y - height) / 2 : 0);
  double icon_top = middle ? top + (inner_y - side) / 2 : top;
#define PIXEL(v) (float)(floor((v) * scale + 0.5) / scale)
  if (side > 0) *icon = (spfx_rect){PIXEL(left), PIXEL(icon_top), (float)side, (float)side};
  if (layout) *text = (spfx_rect){PIXEL(left + side + space), PIXEL(text_top), (float)width, (float)height};
#undef PIXEL
}

double ui_row_height(const spfx_ui *ui, const ui_surface *surface, spfx_ui_size height) {
  if (height.kind != SPFX_UI_SIZE_PT && height.kind != SPFX_UI_SIZE_TOKEN) height = SPFX_UI_TOKEN(ROW_H);
  double points = (double)ui_points(ui, height), scale = (double)surface->scale;
  if (height.kind == SPFX_UI_SIZE_TOKEN && ui->scheme->prefs.text_scale > 0)
    points =
        BAS_MAX(points, (double)(spfx_ui_points(ui, SPFX_UI_N_TEXT_M) * ui->scheme->prefs.text_scale) * 1.5);
  return BAS_MAX(floor(points * scale + 0.5), 1.0) / scale;
}
