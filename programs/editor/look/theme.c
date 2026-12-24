// The editor's appearance: the tokens of the current arrangement and the classes that only the editor needs.
// Together with theme_canvas.c and theme_pages.c this is the one place with colours and sizes.
#include "look/parts.h"

#define INK(name) ((spfx_ui_ink){.token = SPFX_UI_C_##name})
#define HEADING   20.0f // Between the name and the sentences of a page.

static void set(look *l, look_class which, const char *name, spfx_ui_style style) {
  l->classes[which] = spfx_ui_style_set(l->ui, name, &style);
}

static void set_classes(look *l) {
  const bool bench = l->way == LOOK_BENCH;
  // With high contrast, a fill alone must not be all that tells something apart.
  const bool edges = l->prefs.high_contrast;
  const spfx_ui_look off = {.text = INK(TEXT_DISABLED)};
  const spfx_ui_style text = {
      .normal = {.text = INK(TEXT)}, .disabled = off, .text_size = SPFX_UI_TOKEN(TEXT_M)};

  spfx_ui_style window = text;
  window.normal.fill = INK(SURFACE_0);
  set(l, LOOK_WINDOW, "look-window", window);
  spfx_ui_style side = text;
  side.normal.fill = INK(SURFACE_1);
  side.hover = side.pressed = side.normal; // A panel takes clicks, but is nothing to click.
  set(l, LOOK_SIDE, "look-side", side);
  spfx_ui_style floating = text;
  floating.normal = (spfx_ui_look){.fill = INK(SURFACE_1), .text = INK(TEXT), .border = INK(BORDER)};
  floating.hover = floating.pressed = floating.normal;
  floating.border_width = SPFX_UI_TOKEN(BORDER_W);
  floating.radius = SPFX_UI_TOKEN(RADIUS_M);
  floating.shadow = SPFX_UI_TOKEN(SHADOW_BLUR);
  set(l, LOOK_FLOAT, "look-float", floating);

  spfx_ui_style sheet = side; // Only the line above it: its other sides are the window's.
  sheet.normal.border = INK(BORDER);
  sheet.hover = sheet.pressed = sheet.normal;
  sheet.border_width = SPFX_UI_TOKEN(BORDER_W);
  sheet.edges = SPFX_UI_EDGE_TOP;
  set(l, LOOK_SHEET, "look-sheet", sheet);

  spfx_ui_style cell = text;
  cell.radius = SPFX_UI_TOKEN(RADIUS_S);
  cell.border_width = SPFX_UI_TOKEN(BORDER_W);
  cell.pad_x = SPFX_UI_TOKEN(SPACE_S);
  cell.hover = (spfx_ui_look){.fill = INK(SURFACE_2), .border = INK(BORDER_FIELD)};
  cell.pressed = cell.hover;
  set(l, LOOK_CELL, "look-cell", cell);
  spfx_ui_style cell_changed = cell;
  cell_changed.normal.text = INK(CHANGED);
  cell_changed.weight = 600;
  set(l, LOOK_CELL_CHANGED, "look-cell-changed", cell_changed);

  // In a sentence a value weighs as much as the words. Its fill is all that says it can be changed.
  spfx_ui_style word = text;
  if (l->way == LOOK_PAGES) word.text_size = SPFX_UI_TOKEN(TEXT_L);
  word.normal = (spfx_ui_look){.fill = INK(SURFACE_2), .text = INK(TEXT)};
  word.hover.border = word.pressed.border = INK(BORDER_FIELD);
  if (edges) word.normal.border = INK(BORDER_FIELD);
  word.radius = SPFX_UI_TOKEN(RADIUS_S);
  word.border_width = SPFX_UI_TOKEN(BORDER_W);
  word.pad_x = SPFX_UI_PT(6);
  set(l, LOOK_WORD, "look-word", word);
  spfx_ui_style word_changed = word;
  word_changed.normal = (spfx_ui_look){.fill = INK(CHANGED_WASH), .text = INK(CHANGED)};
  if (edges) word_changed.normal.border = INK(CHANGED);
  set(l, LOOK_WORD_CHANGED, "look-word-changed", word_changed);

  spfx_ui_style row = text;
  row.hover.fill = INK(HOVER);
  row.pressed.fill = INK(PRESSED);
  row.radius = bench ? (spfx_ui_size){0} : SPFX_UI_TOKEN(RADIUS_S);
  set(l, LOOK_ROW, "look-row", row);
  spfx_ui_style chosen = row;
  chosen.normal.fill = chosen.hover.fill = chosen.pressed.fill = INK(SELECTION);
  if (edges) {
    chosen.normal.border = chosen.hover.border = chosen.pressed.border = INK(ACCENT);
    chosen.border_width = SPFX_UI_TOKEN(BORDER_W);
  }
  set(l, LOOK_ROW_CHOSEN, "look-row-chosen", chosen);
  spfx_ui_style hovered = row;
  hovered.normal.fill = INK(HOVER);
  set(l, LOOK_ROW_HOVERED, "look-row-hovered", hovered);

  spfx_ui_style changed = text;
  changed.normal.fill = INK(CHANGED_WASH);
  changed.radius = bench ? (spfx_ui_size){0} : SPFX_UI_TOKEN(RADIUS_S);
  if (edges) {
    changed.normal.border = INK(CHANGED);
    changed.border_width = SPFX_UI_TOKEN(BORDER_W);
  }
  set(l, LOOK_CHANGED, "look-changed", changed);
  spfx_ui_style trouble = changed;
  trouble.normal.fill = INK(DANGER_WASH);
  if (edges) trouble.normal.border = INK(DANGER);
  set(l, LOOK_TROUBLE, "look-trouble", trouble);

  spfx_ui_style band = text;
  band.normal.fill = INK(SURFACE_2);
  set(l, LOOK_BAND, "look-band", band);

  spfx_ui_style name = text;
  name.text_size = SPFX_UI_TOKEN(TEXT_XL);
  name.weight = 600;
  set(l, LOOK_NAME, "look-name", name);
  spfx_ui_style heading = text; // By its size: the bundled font has one weight.
  heading.text_size = SPFX_UI_PT(HEADING);
  set(l, LOOK_HEADING, "look-heading", heading);
  spfx_ui_style strong = text;
  strong.weight = 600;
  set(l, LOOK_STRONG, "look-strong", strong);
  spfx_ui_style small = text;
  small.normal.text = INK(TEXT_MUTED);
  small.text_size = SPFX_UI_TOKEN(TEXT_S);
  set(l, LOOK_SMALL, "look-small", small);
  spfx_ui_style alarm = text;
  alarm.normal.text = INK(DANGER);
  set(l, LOOK_ALARM, "look-alarm", alarm);
  spfx_ui_style dot = text;
  dot.normal.text = INK(ACCENT);
  dot.hover.fill = INK(HOVER);
  dot.radius = SPFX_UI_TOKEN(RADIUS_S);
  set(l, LOOK_DOT, "look-dot", dot);

  spfx_ui_style faint = dot;
  faint.normal.text = INK(TEXT_MUTED);
  faint.hover.text = faint.pressed.text = INK(TEXT);
  set(l, LOOK_FAINT, "look-faint", faint);
  spfx_ui_style alarm_button = dot;
  alarm_button.normal.text = INK(DANGER);
  alarm_button.pad_x = SPFX_UI_TOKEN(SPACE_S);
  set(l, LOOK_ALARM_BUTTON, "look-alarm-button", alarm_button);

  spfx_ui_style sign = text; // On any picture, so its edge sets it off from what is behind it.
  sign.normal = (spfx_ui_look){.fill = INK(DANGER), .text = INK(SURFACE_1), .border = INK(SURFACE_1)};
  sign.hover = sign.pressed = sign.normal;
  sign.hover.border = sign.pressed.border = INK(TEXT);
  sign.border_width = SPFX_UI_PT(1.5f);
  sign.radius = SPFX_UI_PT(12);
  sign.pad_x = SPFX_UI_PT(3);
  sign.weight = 600;
  set(l, LOOK_SIGN, "look-sign", sign);

  // Stop stands where Play stood and must not look like the thing to press next.
  spfx_ui_style stop = text;
  stop.normal = (spfx_ui_look){.fill = INK(SURFACE_2), .text = INK(TEXT), .border = INK(BORDER_FIELD)};
  stop.border_width = SPFX_UI_TOKEN(BORDER_W);
  stop.radius = SPFX_UI_TOKEN(RADIUS_S);
  stop.pad_x = SPFX_UI_TOKEN(SPACE_M);
  stop.weight = 500;
  set(l, LOOK_STOP, "look-stop", stop);
}

void look_theme(look *l) {
  l->stale_theme = false;
  spfx_ui_theme theme;
  spfx_ui_theme_default(&theme);
  if (l->way == LOOK_CANVAS) look_theme_canvas(&theme);
  if (l->way == LOOK_PAGES) look_theme_pages(&theme);
  spfx_ui_set_theme(l->ui, &theme);
  set_classes(l);

  spfx_ui_prefs prefs = l->prefs;
  prefs.dark = l->shade == LOOK_DARK || (l->shade == LOOK_AS_SYSTEM && prefs.dark);
  prefs.density = l->way == LOOK_BENCH ? SPFX_UI_COMPACT : SPFX_UI_COMFORTABLE;
  // The accent carries the character of the other two.
  if (l->way != LOOK_BENCH) prefs.accent = (spfx_color){0};
  prefs.zoom = l->zoom;
  spfx_ui_set_prefs(l->ui, &prefs);

  int mode = (prefs.dark ? SPFX_UI_DARK : SPFX_UI_LIGHT) +
             (prefs.high_contrast ? SPFX_UI_LIGHT_CONTRAST - SPFX_UI_LIGHT : 0);
  spfx_set_title_bar(l->app, theme.color[mode][SPFX_UI_C_SURFACE_1], prefs.dark);

  ses_feel *feel = ses_view_feel(l->ses);
  feel->drag_start = 4;
  feel->empty_pans = l->way == LOOK_CANVAS;
  feel->zoom_settle = prefs.reduced_motion ? 0 : 0.04f;
}
