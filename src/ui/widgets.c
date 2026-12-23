// The controls that hold no edit of their own: labels, buttons, check boxes, bars, images, dividers, drop
// down choices, tabs and splitters. Also what all the control files share.
#include "ui/widgets.h"

#include <stdlib.h>

#define COMBO_MEASURED 256 // Items looked at to find how wide a choice list is.

// ---- Shared by the controls ----

void *ui_widget_state(spfx_ui *ui, ui_node *node, size_t size, void (*drop)(spfx_ui *, void *)) {
  if (node->widget && node->widget_free == drop) return node->widget;
  if (node->widget_free) node->widget_free(ui, node->widget);
  node->widget = bas_alloc_zero(ui->allocator, size);
  node->widget_free = drop;
  return node->widget;
}

bool ui_declared_disabled(const spfx_ui *ui) {
  if (!ui->building || ui->ignored) return true;
  for (int d = ui->depth; d >= 0; d--) {
    const ui_node *n = ui_at(ui->building, ui->stack[d]);
    if ((n->decl.box.flags & SPFX_UI_DISABLED) || n->decl.box.fade >= 1) return true;
    // A popup stands by itself, whatever it was opened from.
    if (n->decl.widget == UI_W_POPUP || n->decl.widget == UI_W_MENU) break;
  }
  return false;
}

spfx_ui_box ui_box_or_empty(const spfx_ui_box *box) {
  return box ? *box : (spfx_ui_box){0};
}

void ui_default_size(spfx_ui_size *size, spfx_ui_size fallback, float min) {
  if (size->kind != SPFX_UI_SIZE_FIT) return;
  fallback.min = size->min > 0 ? size->min : min;
  fallback.max = size->max;
  *size = fallback;
}

spfx_color ui_ink(const spfx_ui *ui, spfx_ui_ink ink, spfx_ui_color fallback) {
  if (ink.token) return ui_color(ui, (spfx_ui_color)ink.token);
  return ink.color.a > 0 ? ink.color : ui_color(ui, fallback);
}

uint16_t ui_class(const spfx_ui *ui, const char *name, uint16_t fallback) {
  uint16_t found = spfx_ui_style_find(ui, name);
  return found ? found : fallback;
}

static const txt_layout *line_of(spfx_ui *ui, const ui_surface *surface, const ui_node *node,
                                 const char *text, float max_width) {
  const spfx_ui_style *style = ui_style_of(ui, node);
  uint32_t box = node->decl.box.flags, flags = 0;
  bool mono = box & SPFX_UI_MONOSPACE;
  if (mono) flags |= TXT_MONOSPACE;
  if (box & SPFX_UI_TABULAR) flags |= TXT_TABULAR;
  if (box & SPFX_UI_SHOW_CONTROLS) flags |= TXT_SHOW_CONTROLS;
  float points = ui_text_points(ui, node);
  txt_layout_desc desc = {
      .text = bas_str(text ? text : ""),
      .font = {style->font ? style->font
               : mono      ? ui->scheme->theme.mono_font
                           : ui->scheme->theme.font},
      .px = points * surface->scale,
      .points = points,
      .weight = style->weight,
      .flags = max_width > 0 ? flags | TXT_ELLIPSIS : flags,
      .max_width = max_width,
  };
  return txt_layout_get(ui->text, &desc);
}

const txt_layout *ui_plain_text(spfx_ui *ui, const ui_surface *surface, const ui_node *node,
                                const char *text) {
  return line_of(ui, surface, node, text, 0);
}

const txt_layout *ui_cut_text(spfx_ui *ui, const ui_surface *surface, const ui_node *node, const char *text,
                              float width) {
  const txt_layout *whole = line_of(ui, surface, node, text, 0);
  float room = floorf(width * surface->scale + 0.5f);
  if (ceilf(txt_layout_size(whole).width) <= room) return whole;
  return line_of(ui, surface, node, text, BAS_MAX(room, 1.0f));
}

spfx_color ui_muted(const spfx_ui *ui, const ui_node *node) {
  return ui_color(ui, node->disabled ? SPFX_UI_C_TEXT_DISABLED : SPFX_UI_C_TEXT_MUTED);
}

void ui_clip(spfx_ui_draw *draw, spfx_rect area) {
  float scale = draw->surface->scale;
  float edges[4] = {area.x, area.y, area.x + area.w, area.y + area.h};
  for (int i = 0; i < 4; i++) {
    float px = floorf(edges[i] * scale + 0.5f);
    uint16_t at = (uint16_t)(px > 0 ? BAS_MIN(px, 65535.0f) : 0.0f); // Zero for NaN.
    draw->clip[i] = i < 2 ? BAS_MAX(draw->clip[i], at) : BAS_MIN(draw->clip[i], at);
  }
}

float ui_text_span(spfx_ui *ui, const ui_surface *surface, const ui_node *node, const char *text) {
  if (!text || !text[0]) return 0;
  return ceilf(txt_layout_size(ui_plain_text(ui, surface, node, text)).width) / surface->scale;
}

bool ui_fits_text(spfx_ui_size width) {
  return width.kind == SPFX_UI_SIZE_FIT && width.min > 0;
}

static float padding_across(const spfx_ui *ui, const ui_node *node) {
  spfx_ui_size pad = node->decl.box.pad_x;
  if (pad.kind != SPFX_UI_SIZE_PT && pad.kind != SPFX_UI_SIZE_TOKEN) pad = ui_style_of(ui, node)->pad_x;
  return 2 * ui_points(ui, pad);
}

void ui_keep_room(const spfx_ui *ui, ui_node *node, float content) {
  spfx_ui_size *w = &node->decl.box.width;
  if (w->kind == SPFX_UI_SIZE_PT || w->kind == SPFX_UI_SIZE_TOKEN) return;
  float need = content + padding_across(ui, node);
  if (w->max > 0) need = BAS_MIN(need, w->max);
  w->min = BAS_MAX(w->min, need);
}

void ui_fit_width(const spfx_ui *ui, ui_node *node, float content, float *kept, bool editing) {
  float width = content + padding_across(ui, node);
  *kept = editing ? BAS_MAX(*kept, width) : width;
  spfx_ui_size *w = &node->decl.box.width;
  *w = (spfx_ui_size){.kind = SPFX_UI_SIZE_PT, .value = *kept, .min = w->min, .max = w->max};
}

void ui_draw_track(spfx_ui_draw *draw, spfx_rect r, float filled, spfx_color rest, spfx_color fill,
                   bool outlined) {
  spfx_ui *ui = draw->ui;
  if (outlined) {
    float edge = spfx_ui_points(ui, SPFX_UI_N_BORDER_W);
    spfx_ui_draw_rect(draw, r, ui_color(ui, SPFX_UI_C_SURFACE_1), r.h / 2, edge,
                      ui_color(ui, SPFX_UI_C_BORDER));
    r = (spfx_rect){r.x + edge, r.y + edge, r.w - 2 * edge, r.h - 2 * edge};
    filled = BAS_MIN(filled - edge, r.w);
  } else {
    spfx_ui_draw_rect(draw, r, rest, r.h / 2, 0, rest);
  }
  if (filled > 0) spfx_ui_draw_rect(draw, (spfx_rect){r.x, r.y, filled, r.h}, fill, r.h / 2, 0, fill);
}

// The small letter of a capital, else the letter itself: the alphabets that have two cases and whose two lie
// a fixed way apart.
static uint32_t small_letter(uint32_t c) {
  static const struct {
    uint32_t first, last, add;
    bool pairs; // Capital and small alternate, the capital first.
  } ranges[] = {{'A', 'Z', 32, false},     {0xC0, 0xD6, 32, false},   {0xD8, 0xDE, 32, false},
                {0x100, 0x137, 1, true},   {0x139, 0x148, 1, true},   {0x14A, 0x177, 1, true},
                {0x179, 0x17E, 1, true},   {0x386, 0x386, 38, false}, {0x388, 0x38A, 37, false},
                {0x38C, 0x38C, 64, false}, {0x38E, 0x38F, 63, false}, {0x391, 0x3A1, 32, false},
                {0x3A3, 0x3AB, 32, false}, {0x400, 0x40F, 80, false}, {0x410, 0x42F, 32, false},
                {0x460, 0x481, 1, true},   {0x48A, 0x4BF, 1, true},   {0x531, 0x556, 48, false}};
  if (c == 0x3C2) return 0x3C3; // The Greek s that ends a word.
  for (int i = 0; i < BAS_COUNT(ranges); i++) {
    if (c < ranges[i].first || c > ranges[i].last) continue;
    if (ranges[i].pairs && (c - ranges[i].first) % 2) return c;
    return c + ranges[i].add;
  }
  return c;
}

bool ui_starts_with(const char *text, spfx_str start) {
  spfx_str name = bas_str(text);
  size_t at = 0, i = 0;
  while (i < start.len) {
    if (at >= name.len) return false;
    if (small_letter(bas_utf8_next(name, &at)) != small_letter(bas_utf8_next(start, &i))) return false;
  }
  return true;
}

void ui_part(spfx_ui *ui, spfx_ui_box box) {
  box.role = SPFX_UI_ROLE_HIDDEN;
  ui_open(ui, &box, UI_W_BOX, NULL);
  ui_close(ui);
}

void ui_part_text(spfx_ui *ui, const ui_node *whole, spfx_ui_box box) {
  float own = whole->decl.box.text_size;
  if (!(box.text_size > 0)) box.text_size = own > 0 ? own : ui_points(ui, ui_style_of(ui, whole)->text_size);
  ui_part(ui, box);
}

// ---- Label, button, check box ----

void spfx_ui_label(spfx_ui *ui, const char *text, const spfx_ui_box *given) {
  spfx_ui_box box = ui_box_or_empty(given);
  box.text = text;
  ui_open(ui, &box, UI_W_LABEL, NULL);
  ui_close(ui);
}

bool spfx_ui_button(spfx_ui *ui, const char *text, const spfx_ui_box *given) {
  spfx_ui_box box = ui_box_or_empty(given);
  box.flags |= SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE;
  box.text = text;
  if (box.text_align == SPFX_UI_START) box.text_align = SPFX_UI_CENTER;
  ui_default_size(&box.height, SPFX_UI_TOKEN(CONTROL_H), 0);
  ui_node *n = ui_open(ui, &box, UI_W_BUTTON, text);
  // A button never shortens its word: a row that lacks room wraps or scrolls instead.
  if (n->id && !(box.flags & SPFX_UI_WRAP) && text)
    ui_keep_room(ui, n, (float)ui_text_width(ui, ui->building, n));
  bool hit = n->id && ui_signal_of(ui->building, n).activated && !ui_declared_disabled(ui);
  ui_close(ui);
  return hit;
}

bool spfx_ui_checkbox(spfx_ui *ui, const char *text, bool *value, const spfx_ui_box *given) {
  spfx_ui_box box = ui_box_or_empty(given);
  box.flags |= SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE;
  box.text = text;
  box.icon = SPFX_UI_ICON_CHECK; // Where the square goes; the record draws it for its state.
  ui_default_size(&box.height, SPFX_UI_TOKEN(CONTROL_H), 0);
  ui_node *n = ui_open(ui, &box, UI_W_CHECKBOX, text);
  bool changed = false;
  if (n->id && value) {
    bool mixed = box.flags & SPFX_UI_MIXED;
    if (ui_signal_of(ui->building, n).activated && !ui_declared_disabled(ui)) {
      *value = mixed || !*value;
      changed = true;
    }
    if (*value && (!mixed || changed)) n->decl.state = UI_IS_CHECKED;
  }
  ui_close(ui);
  return changed;
}

// ---- Progress, image, spacer, separator ----

typedef struct ui_progress {
  float fraction;
} ui_progress;

static void progress_drop(spfx_ui *ui, void *state) {
  BAS_DELETE(ui->allocator, (ui_progress *)state);
}

static void progress_paint(spfx_ui_draw *draw, const ui_node *n) {
  const ui_progress *d = n->widget;
  spfx_ui *ui = draw->ui;
  bool own = n->decl.box.style, outlined = ui->scheme->prefs.high_contrast && !own;
  spfx_color track = ui_color(ui, SPFX_UI_C_BORDER);
  spfx_color fill = ui_color(ui, outlined ? SPFX_UI_C_ACCENT_FILL : SPFX_UI_C_ACCENT);
  if (own) { // A health bar's colours come from its class.
    const spfx_ui_style *style = ui_style_of(ui, n);
    track = ui_ink(ui, style->normal.fill, SPFX_UI_C_BORDER);
    fill = ui_ink(ui, style->normal.text, SPFX_UI_C_ACCENT);
  }
  if (n->disabled) fill = ui_color(ui, SPFX_UI_C_TEXT_DISABLED);
  ui_draw_track(draw, n->rect, n->rect.w * d->fraction, track, fill, outlined);
}

void spfx_ui_progress(spfx_ui *ui, const char *name, float fraction, const spfx_ui_box *given) {
  spfx_ui_box box = ui_box_or_empty(given);
  box.text = NULL;
  ui_default_size(&box.width, SPFX_UI_GROW, UI_CONTROL_MIN_W);
  ui_default_size(&box.height, SPFX_UI_PT(UI_PROGRESS_H), 0);
  ui_node *n = ui_open(ui, &box, UI_W_PROGRESS, name);
  if (n->id) {
    ui_progress *d = ui_widget_state(ui, n, sizeof(*d), progress_drop);
    d->fraction = fraction > 0 ? BAS_MIN(fraction, 1.0f) : 0; // Zero for NaN.
    n->decl.value = bas_arena_printf(ui->arena, "%d%%", (int)lroundf(d->fraction * 100));
    n->decl.paint = progress_paint;
  }
  ui_close(ui);
}

typedef struct ui_image {
  spfx_texture texture;
  spfx_rect uv;
} ui_image;

static void image_drop(spfx_ui *ui, void *state) {
  BAS_DELETE(ui->allocator, (ui_image *)state);
}

static void image_paint(spfx_ui_draw *draw, const ui_node *n) {
  const ui_image *d = n->widget;
  spfx_ui_draw_image(draw, d->texture, n->rect, d->uv, (spfx_color){1, 1, 1, 1});
}

void spfx_ui_image(spfx_ui *ui, const char *name, spfx_texture texture, spfx_rect uv,
                   const spfx_ui_box *given) {
  spfx_ui_box box = ui_box_or_empty(given);
  box.text = NULL;
  bool whole = uv.w == 0 && uv.h == 0;
  if (whole) box.image = texture;
  if (!name || !name[0]) box.role = SPFX_UI_ROLE_HIDDEN;
  ui_node *n = ui_open(ui, &box, UI_W_IMAGE, name);
  if (n->id && !whole) {
    ui_image *d = ui_widget_state(ui, n, sizeof(*d), image_drop);
    *d = (ui_image){texture, uv};
    n->decl.paint = image_paint;
  }
  ui_close(ui);
}

// The layout of the box that the next one goes into.
static uint8_t layout_here(const spfx_ui *ui) {
  if (!ui->building || ui->ignored) return SPFX_UI_COLUMN;
  return ui_at(ui->building, ui->stack[ui->depth])->decl.box.layout;
}

void spfx_ui_spacer(spfx_ui *ui) {
  spfx_ui_box box = {0};
  if (layout_here(ui) == SPFX_UI_ROW)
    box.width = SPFX_UI_GROW;
  else
    box.height = SPFX_UI_GROW;
  ui_open(ui, &box, UI_W_SPACER, NULL);
  ui_close(ui);
}

static void line_paint(spfx_ui_draw *draw, const ui_node *n) {
  spfx_color color = ui_color(draw->ui, SPFX_UI_C_BORDER);
  spfx_ui_draw_rect(draw, n->rect, color, 0, 0, color);
}

void spfx_ui_separator(spfx_ui *ui) {
  spfx_ui_box box = {.flags = SPFX_UI_PASSTHROUGH};
  if (layout_here(ui) == SPFX_UI_ROW) {
    box.width = SPFX_UI_TOKEN(BORDER_W);
    box.height = SPFX_UI_GROW;
  } else {
    box.width = SPFX_UI_GROW;
    box.height = SPFX_UI_TOKEN(BORDER_W);
  }
  ui_node *n = ui_open(ui, &box, UI_W_SEPARATOR, NULL);
  if (n->id) n->decl.paint = line_paint;
  ui_close(ui);
}

// ---- Choices: what a test or a screen reader sets ----

// The item that `text` names, or -1: a title, or a number counted from 0.
static int choice_of(const char *text, const char *const *items, int count) {
  if (!text) return -1;
  for (int i = 0; i < count; i++)
    if (items[i] && strcmp(items[i], text) == 0) return i;
  char *end;
  long at = strtol(text, &end, 10);
  return end != text && !*end && at >= 0 && at < count ? (int)at : -1;
}

// What a performed action makes of the choice `now`.
static int acted(const ui_event *ev, int now, const char *const *items, int count) {
  int to = now;
  if (ev->action == SPFX_UI_ACT_SET_VALUE) to = choice_of(ev->e.text, items, count);
  if (ev->action == SPFX_UI_ACT_INCREMENT) to = BAS_MIN(BAS_MAX(now, -1), count - 2) + 1;
  if (ev->action == SPFX_UI_ACT_DECREMENT) to = BAS_MAX(BAS_MIN(now, count), 1) - 1;
  return to >= 0 && to < count ? to : now;
}

static const uint16_t choice_actions =
    1u << SPFX_UI_ACT_SET_VALUE | 1u << SPFX_UI_ACT_INCREMENT | 1u << SPFX_UI_ACT_DECREMENT;

// ---- Drop down choice ----

// The open list of a combo. Returns the row that was picked, or -1.
static int combo_list(spfx_ui *ui, ui_node *combo, const char *name, const char *const *items, int count,
                      int current, uint64_t popup) {
  ui_surface *s = ui->building;
  float row_h = (float)ui_row_height(ui, s, (spfx_ui_size){0});
  float pad = spfx_ui_points(ui, UI_XS);
  float beside =
      spfx_ui_points(ui, SPFX_UI_N_MARK) + spfx_ui_points(ui, UI_XS) + 2 * (spfx_ui_points(ui, UI_S) + pad);
  float wide = combo->rect.w;
  for (int i = 0; i < BAS_MIN(count, COMBO_MEASURED); i++)
    wide = BAS_MAX(wide, ui_text_span(ui, s, combo, items[i]) + beside);
  wide = BAS_MIN(wide, UI_MENU_MAX_W);
  float room = ui_popup_room(ui, s, UI_Y) - 2 * pad;
  float high = BAS_MIN((float)count * row_h, BAS_MAX(room, row_h));

  int picked = -1;
  if (!ui_popup_box(ui, "items", &(spfx_ui_box){.width = SPFX_UI_PT(wide)}, UI_W_POPUP)) return picked;
  spfx_ui_list_begin(ui, name, &(spfx_ui_list_desc){.box = {.height = SPFX_UI_PT(high)}, .count = count});
  if (!ui->ignored && ui_at(s, ui->stack[ui->depth])->born == ui->pass) ui_list_start(ui, current);
  int64_t i;
  while (spfx_ui_list_next(ui, &i)) {
    ui_node *row = ui_at(s, ui->stack[ui->depth]);
    const char *item = items[i] ? items[i] : "";
    if (ui_signal_of(s, row).activated) picked = (int)i;
    row->decl.box.label = bas_arena_strdup(ui->arena, bas_str(item));
    if (i == current) row->decl.state |= UI_IS_CHECKED;
    ui_part(ui, (spfx_ui_box){.width = SPFX_UI_TOKEN(MARK),
                              .icon = i == current ? SPFX_UI_ICON_CHECK : SPFX_UI_ICON_NONE});
    ui_part_text(ui, row, (spfx_ui_box){.text = item, .width = SPFX_UI_GROW});
  }
  spfx_ui_list_end(ui);
  if (picked >= 0) ui_popup_pop_to(s, ui_popup_index(s, popup));
  spfx_ui_popup_end(ui);
  return picked;
}

bool spfx_ui_combo(spfx_ui *ui, const char *name, int *index, const char *const *items, int count,
                   const spfx_ui_box *given) {
  spfx_ui_box box = ui_box_or_empty(given);
  box.flags |= SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE | SPFX_UI_CLIP;
  box.layout = SPFX_UI_ROW;
  box.align = SPFX_UI_CENTER;
  box.text = NULL;
  uint8_t icon = box.icon;
  box.icon = SPFX_UI_ICON_NONE;
  if (box.gap.kind == SPFX_UI_SIZE_FIT) box.gap = UI_TOKEN_SIZE(UI_XS);
  bool fits = ui_fits_text(box.width);
  if (!fits) ui_default_size(&box.width, SPFX_UI_GROW, UI_CONTROL_MIN_W);
  ui_default_size(&box.height, SPFX_UI_TOKEN(CONTROL_H), 0);
  ui_node *n = ui_open(ui, &box, UI_W_COMBO, name);
  if (!n->id || !index) {
    ui_close(ui);
    return false;
  }
  ui_surface *s = ui->building;
  if (!items) count = 0;
  count = BAS_MAX(count, 0);
  bool disabled = ui_declared_disabled(ui), mixed = box.flags & SPFX_UI_MIXED;
  int before = mixed ? -1 : *index, chosen = before; // Where values differ, picking any of them is a change.
  uint64_t popup = ui_popup_id(ui, "items");
  if (disabled && ui_popup_index(s, popup) >= 0) ui_popup_pop_to(s, ui_popup_index(s, popup));
  if (!disabled && count && ui_signal_of(s, n).activated)
    ui_popup_show(ui, popup, UI_PLACE_BELOW, n->id, n->rect);
  const ui_event *ev = disabled ? NULL : ui_event_of(ui, n);
  if (ev && ev->action) chosen = acted(ev, chosen, items, count);
  bool open = ui_popup_index(s, popup) >= 0;
  if (open) {
    int picked = combo_list(ui, n, name, items, count, chosen, popup);
    if (picked >= 0) chosen = picked;
    open = picked < 0;
  }
  bool changed = chosen != before;
  if (changed) *index = chosen;

  bool dash = mixed && !changed;
  const char *current = !dash && *index >= 0 && *index < count && items[*index] ? items[*index] : "";
  n->decl.value = bas_arena_strdup(ui->arena, bas_str(current));
  n->decl.actions |= choice_actions;
  n->decl.state = open ? UI_IS_EXPANDED : UI_IS_COLLAPSED;
  if (icon) ui_part(ui, (spfx_ui_box){.icon = icon});
  ui_part_text(ui, n,
               (spfx_ui_box){.text = dash ? NULL : current,
                             .icon = dash ? SPFX_UI_ICON_DASH : SPFX_UI_ICON_NONE,
                             .width = fits ? (spfx_ui_size){0} : SPFX_UI_GROW});
  if (fits) ui_part(ui, (spfx_ui_box){.width = SPFX_UI_GROW}); // Keeps the chevron at the end.
  ui_part(ui, (spfx_ui_box){.icon = SPFX_UI_ICON_CHEVRON_DOWN, .style = SPFX_UI_STYLE_MUTED});
  ui_close(ui);
  return changed;
}

// ---- Tabs ----

static void tab_paint(spfx_ui_draw *draw, const ui_node *n) {
  spfx_color color = ui_color(draw->ui, n->disabled ? SPFX_UI_C_TEXT_DISABLED : SPFX_UI_C_ACCENT);
  spfx_rect r = n->rect;
  spfx_ui_draw_rect(draw, (spfx_rect){r.x, r.y + r.h - UI_ACCENT_LINE, r.w, UI_ACCENT_LINE}, color, 0, 0,
                    color);
}

bool spfx_ui_tabs(spfx_ui *ui, const char *name, int *active, const char *const *titles, int count,
                  const spfx_ui_box *given) {
  spfx_ui_box box = ui_box_or_empty(given);
  box.flags |= SPFX_UI_FOCUSABLE;
  box.layout = SPFX_UI_ROW;
  box.text = NULL;
  ui_default_size(&box.height, SPFX_UI_TOKEN(CONTROL_H), 0);
  ui_node *n = ui_open(ui, &box, UI_W_TABS, name);
  if (!n->id || !active || !titles) {
    ui_close(ui);
    return false;
  }
  ui_surface *s = ui->building;
  count = BAS_MAX(count, 0);
  bool disabled = ui_declared_disabled(ui);
  int chosen = *active;
  const ui_event *ev = disabled || !count ? NULL : ui_event_of(ui, n);
  if (ev && ev->action) {
    chosen = acted(ev, chosen, titles, count);
  } else if (ev) {
    bool key = ev->e.type == SPFX_UI_EVENT_KEY_DOWN, pad = ev->e.type == SPFX_UI_EVENT_NAV;
    if ((key && ev->e.key == SPFX_UI_KEY_LEFT) || (pad && ev->e.nav == SPFX_UI_NAV_LEFT))
      chosen = BAS_MAX(BAS_MIN(chosen, count), 1) - 1;
    if ((key && ev->e.key == SPFX_UI_KEY_RIGHT) || (pad && ev->e.nav == SPFX_UI_NAV_RIGHT))
      chosen = BAS_MIN(BAS_MAX(chosen, -1), count - 2) + 1;
  }
  for (int i = 0; i < count; i++) {
    spfx_ui_box tab = {.key = (uint64_t)i + 1,
                       .text = titles[i] ? titles[i] : "",
                       .height = SPFX_UI_GROW,
                       .pad_x = UI_TOKEN_SIZE(UI_S),
                       .flags = SPFX_UI_CLICKABLE,
                       .text_align = SPFX_UI_CENTER};
    ui_node *t = ui_open(ui, &tab, UI_W_TAB, titles[i]);
    if (t->id && !disabled && ui_signal_of(s, t).activated) chosen = i;
    ui_close(ui);
  }
  bool changed = chosen != *active;
  if (changed) *active = chosen;

  // Their looks are set once it is known which one is active.
  uint16_t on = spfx_ui_style_find(ui, "tab-active");
  uint16_t off = on ? SPFX_UI_STYLE_TAB : SPFX_UI_STYLE_MUTED;
  if (!on) on = SPFX_UI_STYLE_TAB;
  int i = 0;
  for (uint32_t c = n->first_child; c; c = ui_at(s, c)->next, i++) {
    ui_node *t = ui_at(s, c);
    t->decl.box.style = i == *active ? on : off;
    t->decl.position = i + 1;
    t->decl.set_size = count;
    if (i != *active) continue;
    t->decl.state = UI_IS_SELECTED;
    t->decl.paint = tab_paint;
  }
  if (*active >= 0 && *active < count && titles[*active])
    n->decl.value = bas_arena_strdup(ui->arena, bas_str(titles[*active]));
  n->decl.actions |= choice_actions;
  ui_close(ui);
  return changed;
}

// ---- Splitter ----

typedef struct ui_split {
  float start; // The size when the drag began.
  bool dragging;
} ui_split;

static void split_drop(spfx_ui *ui, void *state) {
  BAS_DELETE(ui->allocator, (ui_split *)state);
}

static void split_paint(spfx_ui_draw *draw, const ui_node *n) {
  spfx_ui *ui = draw->ui;
  const ui_surface *s = draw->surface;
  spfx_rect r = n->rect;
  spfx_color color = ui_color(ui, SPFX_UI_C_BORDER);
  bool lit = !n->disabled && (s->hot == n->id || s->active == n->id);
  if (!lit) {
    spfx_ui_draw_rect(draw, r, color, 0, 0, color);
    return;
  }
  color = ui_color(ui, SPFX_UI_C_ACCENT);
  if (r.w < r.h)
    r = (spfx_rect){r.x + (r.w - UI_ACCENT_LINE) / 2, r.y, UI_ACCENT_LINE, r.h};
  else
    r = (spfx_rect){r.x, r.y + (r.h - UI_ACCENT_LINE) / 2, r.w, UI_ACCENT_LINE};
  spfx_ui_draw_rect(draw, r, color, 0, 0, color);
}

static float within(float v, float min, float max) {
  return v > max ? BAS_MAX(max, min) : v >= min ? v : min;
}

// How far a key, pad or performed action moves the divider towards the end, in steps.
static int split_step(const ui_event *ev, bool across) {
  const spfx_ui_event *e = &ev->e;
  if (e->type == SPFX_UI_EVENT_KEY_DOWN)
    return e->key == (across ? SPFX_UI_KEY_RIGHT : SPFX_UI_KEY_DOWN) ? 1
           : e->key == (across ? SPFX_UI_KEY_LEFT : SPFX_UI_KEY_UP)  ? -1
                                                                     : 0;
  if (e->type == SPFX_UI_EVENT_NAV)
    return e->nav == (across ? SPFX_UI_NAV_RIGHT : SPFX_UI_NAV_DOWN) ? 1
           : e->nav == (across ? SPFX_UI_NAV_LEFT : SPFX_UI_NAV_UP)  ? -1
                                                                     : 0;
  return 0;
}

static bool cancels_drag(const ui_event *ev) {
  return ev && ((ev->e.type == SPFX_UI_EVENT_KEY_DOWN && ev->e.key == SPFX_UI_KEY_ESCAPE) ||
                (ev->e.type == SPFX_UI_EVENT_NAV && ev->e.nav == SPFX_UI_NAV_CANCEL));
}

void spfx_ui_splitter(spfx_ui *ui, const char *name, spfx_ui_align panel, float *size, float min, float max) {
  bool across = layout_here(ui) == SPFX_UI_ROW; // A vertical line that moves sideways.
  spfx_ui_box box = {
      .flags = SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE,
      .width = across ? SPFX_UI_TOKEN(BORDER_W) : SPFX_UI_GROW,
      .height = across ? SPFX_UI_GROW : SPFX_UI_TOKEN(BORDER_W),
      .cursor = across ? SPFX_UI_CURSOR_RESIZE_X : SPFX_UI_CURSOR_RESIZE_Y,
  };
  ui_node *n = ui_open(ui, &box, UI_W_SPLITTER, name);
  if (!n->id || !size) {
    ui_close(ui);
    return;
  }
  ui_surface *s = ui->building;
  ui_split *d = ui_widget_state(ui, n, sizeof(*d), split_drop);
  bool disabled = ui_declared_disabled(ui);
  float towards_end = panel == SPFX_UI_END ? -1.0f : 1.0f;
  spfx_ui_signal signal = ui_signal_of(s, n);
  const ui_event *ev = disabled ? NULL : ui_event_of(ui, n);
  if (!disabled && signal.pressed) {
    d->start = *size;
    d->dragging = true;
  }
  if (d->dragging && cancels_drag(ev)) {
    *size = d->start;
    d->dragging = false;
    ui_release_pointer(ui, s);
  } else if (d->dragging && !disabled && signal.dragging) {
    *size = within(d->start + towards_end * (across ? signal.drag.x : signal.drag.y), min, max);
  } else if (ev) {
    float step = ev->e.mods & SPFX_UI_MOD_SHIFT ? 1.0f : spfx_ui_points(ui, SPFX_UI_N_SPACE_M);
    double to;
    if (ev->action == SPFX_UI_ACT_INCREMENT)
      *size = within(*size + step, min, max);
    else if (ev->action == SPFX_UI_ACT_DECREMENT)
      *size = within(*size - step, min, max);
    else if (ev->action == SPFX_UI_ACT_SET_VALUE && ev->e.text && ui_expr_eval(bas_str(ev->e.text), &to))
      *size = within((float)to, min, max);
    else if (!ev->action && split_step(ev, across))
      *size = within(*size + towards_end * (float)split_step(ev, across) * step, min, max);
  }
  if (disabled || (!signal.held && !signal.pressed) || (s->commit_edit && s->editing == n->id))
    d->dragging = false;
  // While it is dragged it counts as edited, so that Escape reaches it and not a game or a popup.
  if (d->dragging)
    s->editing = n->id;
  else if (s->editing == n->id)
    s->editing = 0;

  n->decl.keys = across ? UI_KEYS_X : UI_KEYS_Y;
  n->decl.actions |= choice_actions;
  n->decl.cancels = d->dragging;
  n->decl.grab = UI_SPLIT_GRAB;
  n->decl.value = bas_arena_printf(ui->arena, "%g", (double)*size);
  n->decl.paint = split_paint;
  ui_close(ui);
}
