// Tokens, themes and style classes: from a name to a value under the current preferences.
#include "ui/internal.h"

// ---- Theme ----

void spfx_ui_theme_default(spfx_ui_theme *out) {
  static const uint32_t colors[SPFX_UI_C_COUNT][SPFX_UI_MODE_COUNT] = {
#define COLOR(name, light, dark, light_contrast, dark_contrast)                                              \
  [SPFX_UI_C_##name] = {light, dark, light_contrast, dark_contrast},
      SPFX_UI_COLOR_TOKENS(COLOR)
#undef COLOR
  };
  static const float numbers[SPFX_UI_N_COUNT][SPFX_UI_DENSITY_COUNT] = {
#define NUMBER(name, comfortable, compact, touch) [SPFX_UI_N_##name] = {comfortable, compact, touch},
      SPFX_UI_NUMBER_TOKENS(NUMBER)
#undef NUMBER
  };
  static const uint16_t durations[SPFX_UI_D_COUNT][2] = {
#define DURATION(name, normal, reduced) [SPFX_UI_D_##name] = {normal, reduced},
      SPFX_UI_DURATION_TOKENS(DURATION)
#undef DURATION
  };
  *out = (spfx_ui_theme){0};
  for (int mode = 0; mode < SPFX_UI_MODE_COUNT; mode++) {
    for (int i = 1; i < SPFX_UI_C_COUNT; i++) out->color[mode][i] = SPFX_UI_RGBA(colors[i][mode]);
    out->text_weight[mode] = 0.5f;
  }
  for (int density = 0; density < SPFX_UI_DENSITY_COUNT; density++)
    for (int i = 1; i < SPFX_UI_N_COUNT; i++) out->number[density][i] = numbers[i][density];
  for (int motion = 0; motion < 2; motion++)
    for (int i = 1; i < SPFX_UI_D_COUNT; i++) out->duration_ms[motion][i] = durations[i][motion];
}

void spfx_ui_set_theme(spfx_ui *ui, const spfx_ui_theme *theme) {
  ui->theme = *theme;
  ui_changed(ui);
}

void spfx_ui_set_prefs(spfx_ui *ui, const spfx_ui_prefs *prefs) {
  ui->prefs = *prefs;
  if (ui->prefs.density >= SPFX_UI_DENSITY_COUNT) ui->prefs.density = SPFX_UI_COMFORTABLE;
  ui_changed(ui);
}

spfx_color ui_color(const spfx_ui *ui, spfx_ui_color token) {
  if ((unsigned)token >= SPFX_UI_C_COUNT) return (spfx_color){0};
  int mode = (ui->prefs.dark ? SPFX_UI_DARK : SPFX_UI_LIGHT) +
             (ui->prefs.high_contrast ? SPFX_UI_LIGHT_CONTRAST - SPFX_UI_LIGHT : 0);
  return ui->theme.color[mode][token];
}

float spfx_ui_points(const spfx_ui *ui, spfx_ui_number_token token) {
  if ((unsigned)token >= SPFX_UI_N_COUNT) return 0;
  float value = ui->theme.number[ui->prefs.density][token];
  return value > 0 ? BAS_MIN(value, 1e7f) : 0;
}

float ui_points(const spfx_ui *ui, spfx_ui_size size) {
  if (size.kind == SPFX_UI_SIZE_TOKEN) return spfx_ui_points(ui, (spfx_ui_number_token)size.token);
  return size.kind == SPFX_UI_SIZE_PT && size.value > 0 ? size.value : 0;
}

// ---- Style classes ----

#define INK(name)   ((spfx_ui_ink){.token = SPFX_UI_C_##name})
#define TEXT_SIZE_M SPFX_UI_TOKEN(TEXT_M)

void ui_styles_init(spfx_ui *ui) {
  const spfx_ui_look disabled = {.text = INK(TEXT_DISABLED)};
  const spfx_ui_style control = {
      .normal = {.fill = INK(SURFACE_2), .text = INK(TEXT), .border = INK(BORDER_FIELD)},
      .disabled = disabled,
      .radius = SPFX_UI_TOKEN(RADIUS_S),
      .border_width = SPFX_UI_TOKEN(BORDER_W),
      .pad_x = SPFX_UI_TOKEN(SPACE_S),
      .text_size = TEXT_SIZE_M,
  };
  spfx_ui_style plain = {.normal = {.text = INK(TEXT)}, .disabled = disabled, .text_size = TEXT_SIZE_M};

  spfx_ui_style panel = plain, popup = plain, primary = control, danger = control, quiet = control;
  spfx_ui_style field = control, heading = plain, muted = plain, changed = plain, selected = plain;
  panel.normal.fill = INK(SURFACE_1);
  popup.normal.fill = INK(SURFACE_POPUP);
  popup.normal.border = INK(BORDER);
  popup.border_width = SPFX_UI_TOKEN(BORDER_W);
  popup.radius = SPFX_UI_TOKEN(RADIUS_M);
  popup.shadow = SPFX_UI_TOKEN(SHADOW_BLUR);
  primary.normal = (spfx_ui_look){.fill = INK(ACCENT_FILL), .text = INK(ON_ACCENT)};
  danger.normal.text = INK(DANGER);
  quiet.normal = (spfx_ui_look){.text = INK(TEXT)};
  field.pad_x = SPFX_UI_TOKEN(SPACE_XS);
  heading.text_size = SPFX_UI_TOKEN(TEXT_L);
  heading.weight = 600;
  muted.normal.text = INK(TEXT_MUTED);
  changed.normal.text = INK(CHANGED);
  selected.normal.fill = INK(SELECTION);
  spfx_ui_style tooltip = popup, tab = quiet, menu_item = quiet, keycap = muted, link = plain;
  tooltip.radius = SPFX_UI_TOKEN(RADIUS_S);
  tooltip.pad_x = tooltip.pad_y = SPFX_UI_TOKEN(SPACE_XS);
  keycap.text_size = SPFX_UI_TOKEN(TEXT_S);
  link.normal.text = INK(ACCENT);

  // In the order of the SPFX_UI_STYLE_ constants.
  const struct {
    const char *name;
    const spfx_ui_style *style;
  } classes[] = {{"default", &plain},   {"panel", &panel},     {"popup", &popup},
                 {"button", &control},  {"primary", &primary}, {"danger", &danger},
                 {"quiet", &quiet},     {"field", &field},     {"heading", &heading},
                 {"muted", &muted},     {"changed", &changed}, {"selected", &selected},
                 {"tooltip", &tooltip}, {"tab", &tab},         {"menu-item", &menu_item},
                 {"keycap", &keycap},   {"link", &link}};
  _Static_assert(sizeof(classes) / sizeof(classes[0]) == SPFX_UI_STYLE_BUILTIN_COUNT, "one entry per class");
  for (int i = 0; i < BAS_COUNT(classes); i++)
    BAS_PUSH(ui->allocator, &ui->styles,
             (ui_style_entry){bas_hash_str(bas_str(classes[i].name)), *classes[i].style});
}

uint16_t spfx_ui_style_find(const spfx_ui *ui, const char *name) {
  uint64_t hash = bas_hash_str(bas_str(name));
  for (int i = 0; i < ui->styles.count; i++)
    if (ui->styles.items[i].name_hash == hash) return (uint16_t)i;
  return 0;
}

uint16_t spfx_ui_style_set(spfx_ui *ui, const char *name, const spfx_ui_style *style) {
  if (!name || !name[0]) return 0;
  uint64_t hash = bas_hash_str(bas_str(name));
  int i = 0;
  while (i < ui->styles.count && ui->styles.items[i].name_hash != hash) i++;
  if (i == ui->styles.count) {
    if (i >= UI_MAX_STYLES) {
      bas_report(ui->diag,
                 (spfx_diag){.severity = SPFX_ERROR,
                             .code = "ui.too-many-styles",
                             .hint = "Replace style classes by using the same name again."},
                 "The style class \"%s\" wasn't added, because there are already 1,024.", name);
      return 0;
    }
    BAS_PUSH(ui->allocator, &ui->styles, (ui_style_entry){.name_hash = hash});
  }
  // A build function may set its classes every time; only a difference draws everything again.
  if (memcmp(&ui->styles.items[i].style, style, sizeof(*style)) != 0) {
    memcpy(&ui->styles.items[i].style, style, sizeof(*style));
    ui_changed(ui);
  }
  return (uint16_t)i;
}

const spfx_ui_style *ui_style_of(const spfx_ui *ui, const ui_node *node) {
  static const uint8_t usual[UI_W_COUNT] = {
      [UI_W_BUTTON] = SPFX_UI_STYLE_BUTTON,   [UI_W_COMBO] = SPFX_UI_STYLE_BUTTON,
      [UI_W_FIELD] = SPFX_UI_STYLE_FIELD,     [UI_W_NUMBER] = SPFX_UI_STYLE_FIELD,
      [UI_W_TAB] = SPFX_UI_STYLE_TAB,         [UI_W_MENU_ITEM] = SPFX_UI_STYLE_MENU_ITEM,
      [UI_W_POPUP] = SPFX_UI_STYLE_POPUP,     [UI_W_MENU] = SPFX_UI_STYLE_POPUP,
      [UI_W_TOOLTIP] = SPFX_UI_STYLE_TOOLTIP,
  };
  int style = node->decl.box.style;
  if (!style || style >= ui->styles.count) style = usual[node->decl.widget];
  return &ui->styles.items[style].style;
}
