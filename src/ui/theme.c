// Tokens, themes and style classes: from a name to a value under the current preferences.
#include "ui/internal.h"

#include <math.h>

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
    // Bright text on a dark ground looks thinner than it is. This brings both as close to the text of other
    // programs as it can.
    out->text_weight[mode] = mode == SPFX_UI_DARK || mode == SPFX_UI_DARK_CONTRAST ? 1.0f : 0.5f;
  }
  for (int density = 0; density < SPFX_UI_DENSITY_COUNT; density++)
    for (int i = 1; i < SPFX_UI_N_COUNT; i++) out->number[density][i] = numbers[i][density];
  for (int motion = 0; motion < 2; motion++)
    for (int i = 1; i < SPFX_UI_D_COUNT; i++) out->duration_ms[motion][i] = durations[i][motion];
  out->line_spacing = 1.4f;
}

// ---- The person's accent ----

static float luminance(spfx_color c) {
  const float v[3] = {c.r, c.g, c.b};
  float linear[3];
  for (int i = 0; i < 3; i++)
    linear[i] = v[i] <= 0.04045f ? v[i] / 12.92f : powf((v[i] + 0.055f) / 1.055f, 2.4f);
  return 0.2126f * linear[0] + 0.7152f * linear[1] + 0.0722f * linear[2];
}

static float contrast(spfx_color a, spfx_color b) {
  float x = luminance(a), y = luminance(b);
  return (BAS_MAX(x, y) + 0.05f) / (BAS_MIN(x, y) + 0.05f);
}

// The colour moved towards black (`end` 0) or white (1) by as little as gives it `least` contrast on every
// colour in `on`.
static spfx_color readable(spfx_color c, const spfx_color *on, int count, float end, float least) {
  for (int step = 0;; step++) {
    float part = (float)step / 50, worst = 100;
    spfx_color moved = {c.r + (end - c.r) * part, c.g + (end - c.g) * part, c.b + (end - c.b) * part, 1};
    for (int i = 0; i < count; i++) worst = BAS_MIN(worst, contrast(moved, on[i]));
    if (worst >= least || step == 50) return moved;
  }
}

// Whatever a person picked in the system has to work as text, as a line and as a fill.
static void apply_accent(ui_scheme *scheme, spfx_color accent) {
  spfx_color *c = scheme->colors;
  const spfx_color white = {1, 1, 1, 1}, black = {0, 0, 0, 1};
  const spfx_color surfaces[] = {c[SPFX_UI_C_SURFACE_0], c[SPFX_UI_C_SURFACE_1], c[SPFX_UI_C_SURFACE_2],
                                 c[SPFX_UI_C_SURFACE_POPUP]};
  float text = scheme->prefs.high_contrast ? 7.0f : 4.5f;
  spfx_color line = readable(accent, surfaces, BAS_COUNT(surfaces), scheme->prefs.dark ? 1.0f : 0.0f, text);
  c[SPFX_UI_C_ACCENT] = line;
  c[SPFX_UI_C_SELECTION] = (spfx_color){line.r, line.g, line.b, c[SPFX_UI_C_SELECTION].a};
  if (!scheme->prefs.high_contrast)
    c[SPFX_UI_C_FOCUS_RING] = line; // There the theme's is stronger than any accent.
  // A middling accent gets a little darker so that its text can be white, as on the system's own buttons.
  // That would turn a light one, such as yellow, brown, so there the text is black.
  bool light = contrast(accent, white) < 3;
  spfx_color on = light ? black : white;
  c[SPFX_UI_C_ON_ACCENT] = on;
  c[SPFX_UI_C_ACCENT_FILL] = readable(accent, &on, 1, light ? 1.0f : 0.0f, text);
}

// ---- What is in force ----

static void resolve_colors(ui_scheme *scheme) {
  const spfx_ui_prefs *prefs = &scheme->prefs;
  scheme->mode = prefs->high_contrast ? (prefs->dark ? SPFX_UI_DARK_CONTRAST : SPFX_UI_LIGHT_CONTRAST)
                                      : (prefs->dark ? SPFX_UI_DARK : SPFX_UI_LIGHT);
  memcpy(scheme->colors, scheme->theme.color[scheme->mode], sizeof(scheme->colors));
  if (prefs->accent.a > 0) apply_accent(scheme, prefs->accent);
}

static spfx_ui_prefs checked(const spfx_ui_prefs *prefs) {
  spfx_ui_prefs out = *prefs;
  if (out.density >= SPFX_UI_DENSITY_COUNT) out.density = SPFX_UI_COMFORTABLE;
  return out;
}

// Takes from the context what the surface has none of its own of.
static void scheme_complete(const spfx_ui *ui, ui_surface *s) {
  if (!s->own_theme && !s->own_prefs) return;
  if (!s->own_theme) s->scheme->theme = ui->usual.theme;
  if (!s->own_prefs) s->scheme->prefs = ui->usual.prefs;
  resolve_colors(s->scheme);
}

static void usual_changed(spfx_ui *ui) {
  resolve_colors(&ui->usual);
  for (uint32_t i = 0; i < UI_MAX_SURFACES; i++)
    if (ui->surfaces[i]) scheme_complete(ui, ui->surfaces[i]);
  ui_changed(ui);
}

void spfx_ui_set_theme(spfx_ui *ui, const spfx_ui_theme *theme) {
  ui->usual.theme = *theme;
  usual_changed(ui);
}

void spfx_ui_set_prefs(spfx_ui *ui, const spfx_ui_prefs *prefs) {
  ui->usual.prefs = checked(prefs);
  usual_changed(ui);
}

void ui_scheme_set(spfx_ui *ui, ui_surface *surface, const spfx_ui_theme *theme, const spfx_ui_prefs *prefs) {
  surface->own_theme = theme != NULL;
  surface->own_prefs = prefs != NULL;
  if ((theme || prefs) && !surface->scheme) surface->scheme = BAS_NEW(ui->allocator, ui_scheme);
  if (theme) surface->scheme->theme = *theme;
  if (prefs) surface->scheme->prefs = checked(prefs);
  scheme_complete(ui, surface);
  if (ui->building == surface) ui_scheme_use(ui, surface);
}

const ui_scheme *ui_scheme_of(const spfx_ui *ui, const ui_surface *surface) {
  return surface && (surface->own_theme || surface->own_prefs) ? surface->scheme : &ui->usual;
}

const ui_scheme *ui_scheme_use(spfx_ui *ui, const ui_surface *surface) {
  const ui_scheme *before = ui->scheme;
  ui->scheme = ui_scheme_of(ui, surface);
  return before;
}

spfx_color ui_color(const spfx_ui *ui, spfx_ui_color token) {
  return (unsigned)token < SPFX_UI_C_COUNT ? ui->scheme->colors[token] : (spfx_color){0};
}

float spfx_ui_points(const spfx_ui *ui, spfx_ui_number_token token) {
  if ((unsigned)token >= SPFX_UI_N_COUNT) return 0;
  float value = ui->scheme->theme.number[ui->scheme->prefs.density][token];
  return value > 0 ? BAS_MIN(value, 1e7f) : 0;
}

float ui_points(const spfx_ui *ui, spfx_ui_size size) {
  if (size.kind == SPFX_UI_SIZE_TOKEN) return spfx_ui_points(ui, (spfx_ui_number_token)size.token);
  return size.kind == SPFX_UI_SIZE_PT && size.value > 0 ? size.value : 0;
}

// ---- Style classes ----

#define INK(name) ((spfx_ui_ink){.token = SPFX_UI_C_##name})

// docs/design.md says what each is for.
void ui_styles_init(spfx_ui *ui) {
  resolve_colors(&ui->usual);
  ui->scheme = &ui->usual;
  const spfx_ui_look disabled = {.text = INK(TEXT_DISABLED)};
  const spfx_ui_style text = {
      .normal = {.text = INK(TEXT)}, .disabled = disabled, .text_size = SPFX_UI_TOKEN(TEXT_M)};
  // A fill says that this is a value which can be changed. Its quiet edge is a full one in high contrast.
  spfx_ui_style control = text;
  control.normal = (spfx_ui_look){.fill = INK(SURFACE_2), .text = INK(TEXT), .border = INK(BORDER)};
  control.radius = SPFX_UI_TOKEN(RADIUS_S);
  control.border_width = SPFX_UI_TOKEN(BORDER_W);

  // A button is an edge around a word, so that nobody takes it for a value.
  spfx_ui_style button = control;
  button.normal = (spfx_ui_look){.text = INK(TEXT), .border = INK(BORDER_FIELD)};
  button.disabled.border = INK(BORDER);
  button.pad_x = SPFX_UI_TOKEN(SPACE_M);
  button.weight = 500;
  spfx_ui_style primary = button;
  primary.normal = (spfx_ui_look){.fill = INK(ACCENT_FILL), .text = INK(ON_ACCENT)};
  primary.disabled = (spfx_ui_look){.fill = INK(SURFACE_2), .text = INK(TEXT_DISABLED)};
  spfx_ui_style danger = button;
  danger.normal.text = INK(DANGER);
  spfx_ui_style quiet = button;
  quiet.normal = (spfx_ui_look){.text = INK(TEXT)};
  quiet.disabled = disabled;
  quiet.pad_x = SPFX_UI_TOKEN(SPACE_S);

  spfx_ui_style field = control;
  field.hover.border = field.pressed.border = INK(BORDER_FIELD);
  field.pad_x = SPFX_UI_TOKEN(SPACE_S);

  spfx_ui_style panel = text;
  panel.normal.fill = INK(SURFACE_1);
  spfx_ui_style popup = text;
  popup.normal = (spfx_ui_look){.fill = INK(SURFACE_POPUP), .text = INK(TEXT), .border = INK(BORDER)};
  popup.border_width = SPFX_UI_TOKEN(BORDER_W);
  popup.radius = SPFX_UI_TOKEN(RADIUS_M);
  popup.pad_x = popup.pad_y = SPFX_UI_TOKEN(SPACE_XS);
  popup.shadow = SPFX_UI_TOKEN(SHADOW_BLUR);
  spfx_ui_style tooltip = popup;
  tooltip.radius = SPFX_UI_TOKEN(RADIUS_S);
  tooltip.pad_x = SPFX_UI_TOKEN(SPACE_S);
  tooltip.text_size = SPFX_UI_TOKEN(TEXT_S);
  tooltip.shadow = SPFX_UI_PT(8);

  spfx_ui_style heading = text;
  heading.text_size = SPFX_UI_TOKEN(TEXT_L);
  heading.weight = 600;
  spfx_ui_style muted = text;
  muted.normal.text = INK(TEXT_MUTED);
  spfx_ui_style changed = text;
  changed.normal.text = INK(CHANGED);
  spfx_ui_style selected = text;
  selected.normal.fill = INK(SELECTION);

  // Both weigh the same, so that choosing a tab doesn't move its neighbours.
  spfx_ui_style tab = quiet;
  tab.normal.text = INK(TEXT_MUTED);
  tab.radius = (spfx_ui_size){0};
  spfx_ui_style tab_active = tab;
  tab_active.normal = (spfx_ui_look){.text = INK(TEXT), .border = INK(ACCENT)};
  tab_active.border_width = SPFX_UI_PT(2);
  tab_active.edges = SPFX_UI_EDGE_BOTTOM;

  spfx_ui_style menu_item = quiet;
  menu_item.weight = 0;
  spfx_ui_style keycap = control;
  keycap.normal.text = INK(TEXT_MUTED);
  keycap.text_size = SPFX_UI_TOKEN(TEXT_S);
  keycap.pad_x = SPFX_UI_TOKEN(SPACE_XS);
  spfx_ui_style link = text;
  link.normal = (spfx_ui_look){.text = INK(ACCENT), .border = INK(BORDER)};
  link.hover.border = INK(ACCENT);
  link.border_width = SPFX_UI_TOKEN(BORDER_W);
  link.edges = SPFX_UI_EDGE_BOTTOM;

  // First in the order of the SPFX_UI_STYLE_ constants, then one that is only found by name.
  const struct {
    const char *name;
    const spfx_ui_style *style;
  } classes[] = {{"default", &text},    {"panel", &panel},     {"popup", &popup},
                 {"button", &button},   {"primary", &primary}, {"danger", &danger},
                 {"quiet", &quiet},     {"field", &field},     {"heading", &heading},
                 {"muted", &muted},     {"changed", &changed}, {"selected", &selected},
                 {"tooltip", &tooltip}, {"tab", &tab},         {"menu-item", &menu_item},
                 {"keycap", &keycap},   {"link", &link},       {"tab-active", &tab_active}};
  _Static_assert(sizeof(classes) / sizeof(classes[0]) == SPFX_UI_STYLE_BUILTIN_COUNT + 1, "one per class");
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
      [UI_W_BUTTON] = SPFX_UI_STYLE_BUTTON,   [UI_W_COMBO] = SPFX_UI_STYLE_FIELD,
      [UI_W_FIELD] = SPFX_UI_STYLE_FIELD,     [UI_W_NUMBER] = SPFX_UI_STYLE_FIELD,
      [UI_W_TAB] = SPFX_UI_STYLE_TAB,         [UI_W_MENU_ITEM] = SPFX_UI_STYLE_MENU_ITEM,
      [UI_W_POPUP] = SPFX_UI_STYLE_POPUP,     [UI_W_MENU] = SPFX_UI_STYLE_POPUP,
      [UI_W_TOOLTIP] = SPFX_UI_STYLE_TOOLTIP,
  };
  int style = node->decl.box.style;
  if (!style || style >= ui->styles.count) style = usual[node->decl.widget];
  return &ui->styles.items[style].style;
}
