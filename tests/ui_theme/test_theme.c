// The rules of docs/modules/ui.md section 8, for the built-in theme and for any accent a person may pick.
#include "test.h"
#include "ui/internal.h"

static const char *const color_names[SPFX_UI_C_COUNT] = {
#define NAME(name, a, b, c, d) [SPFX_UI_C_##name] = #name,
    SPFX_UI_COLOR_TOKENS(NAME)
#undef NAME
};
static const spfx_ui_color surfaces[] = {SPFX_UI_C_SURFACE_0, SPFX_UI_C_SURFACE_1, SPFX_UI_C_SURFACE_2,
                                         SPFX_UI_C_SURFACE_POPUP};

static double channel(double v) {
  return v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4);
}
static double light(spfx_color c) {
  return 0.2126 * channel((double)c.r) + 0.7152 * channel((double)c.g) + 0.0722 * channel((double)c.b);
}
static spfx_color over(spfx_color a, spfx_color b) {
  return (spfx_color){a.r * a.a + b.r * (1 - a.a), a.g * a.a + b.g * (1 - a.a), a.b * a.a + b.b * (1 - a.a),
                      1};
}

static void check(const spfx_color *c, spfx_ui_color text, spfx_color ground, double least,
                  const char *where) {
  double a = light(over(c[text], ground)), b = light(ground);
  double ratio = (fmax(a, b) + 0.05) / (fmin(a, b) + 0.05);
  if (ratio < least)
    test_fail(__FILE__, __LINE__, "%s on %s is %.2f, below %.1f", color_names[text], where, ratio, least);
}

TEST(every_mode_can_be_read) {
  static const spfx_ui_color read[] = {SPFX_UI_C_TEXT,       SPFX_UI_C_TEXT_MUTED,  SPFX_UI_C_ACCENT,
                                       SPFX_UI_C_DANGER,     SPFX_UI_C_WARNING,     SPFX_UI_C_SUCCESS,
                                       SPFX_UI_C_CHANGED,    SPFX_UI_C_AXIS_X,      SPFX_UI_C_AXIS_Y,
                                       SPFX_UI_C_AXIS_Z,     SPFX_UI_C_SYN_KEYWORD, SPFX_UI_C_SYN_STRING,
                                       SPFX_UI_C_SYN_NUMBER, SPFX_UI_C_SYN_COMMENT, SPFX_UI_C_SYN_TYPE};
  static const spfx_ui_color seen[] = {SPFX_UI_C_FOCUS_RING, SPFX_UI_C_BORDER_FIELD};
  static const spfx_ui_color washes[] = {SPFX_UI_C_HOVER, SPFX_UI_C_PRESSED, SPFX_UI_C_SELECTION};
  spfx_ui_theme theme;
  spfx_ui_theme_default(&theme);
  for (int mode = 0; mode < SPFX_UI_MODE_COUNT; mode++) {
    const spfx_color *c = theme.color[mode];
    double least = mode >= SPFX_UI_LIGHT_CONTRAST ? 7 : 4.5;
    for (int s = 0; s < BAS_COUNT(surfaces); s++) {
      spfx_color ground = c[surfaces[s]];
      const char *where = color_names[surfaces[s]];
      for (int i = 0; i < BAS_COUNT(read); i++) check(c, read[i], ground, least, where);
      for (int i = 0; i < BAS_COUNT(seen); i++) check(c, seen[i], ground, 3, where);
      for (int i = 0; i < BAS_COUNT(washes); i++) {
        check(c, SPFX_UI_C_TEXT, over(c[washes[i]], ground), least, color_names[washes[i]]);
        check(c, SPFX_UI_C_TEXT_MUTED, over(c[washes[i]], ground), 4.5, color_names[washes[i]]);
      }
    }
    check(c, SPFX_UI_C_ON_ACCENT, c[SPFX_UI_C_ACCENT_FILL], least, "ACCENT_FILL");
    check(c, SPFX_UI_C_DANGER, c[SPFX_UI_C_DANGER_WASH], least, "DANGER_WASH");
    check(c, SPFX_UI_C_CHANGED, c[SPFX_UI_C_CHANGED_WASH], least, "CHANGED_WASH");
  }
}

static spfx_ui *open(void) {
  spfx_ui *ui = spfx_ui_create(&(spfx_ui_desc){.bundled_fonts_only = true});
  if (!ui) test_fail(__FILE__, __LINE__, "The context couldn't be made.");
  return ui;
}

TEST(any_accent_can_be_read) {
  static const uint32_t accents[] = {0x007AFFFF, 0x953D96FF, 0xF74F9EFF, 0xE0383EFF,
                                     0xF7821BFF, 0xFFC726FF, 0x62BA46FF, 0x989898FF, // macOS
                                     0x000000FF, 0xFFFFFFFF, 0xFFFF00FF, 0x0000FFFF};
  spfx_ui *ui = open();
  if (!ui) return;
  for (int i = 0; i < BAS_COUNT(accents); i++) {
    for (int mode = 0; mode < SPFX_UI_MODE_COUNT; mode++) {
      bool strong = mode >= SPFX_UI_LIGHT_CONTRAST;
      spfx_ui_set_prefs(ui, &(spfx_ui_prefs){.dark = mode == SPFX_UI_DARK || mode == SPFX_UI_DARK_CONTRAST,
                                             .high_contrast = strong,
                                             .accent = SPFX_UI_RGBA(accents[i])});
      double least = strong ? 7 : 4.5;
      for (int s = 0; s < BAS_COUNT(surfaces); s++)
        check(ui->scheme->colors, SPFX_UI_C_ACCENT, ui->scheme->colors[surfaces[s]], least,
              color_names[surfaces[s]]);
      check(ui->scheme->colors, SPFX_UI_C_ON_ACCENT, ui->scheme->colors[SPFX_UI_C_ACCENT_FILL], least,
            "ACCENT_FILL");
    }
  }
  // The usual blue keeps white text, and yellow stays yellow with black text.
  spfx_ui_set_prefs(ui, &(spfx_ui_prefs){.accent = SPFX_UI_RGBA(0x007AFFFF)});
  CHECK_NEAR(ui_color(ui, SPFX_UI_C_ON_ACCENT).r, 1, 0);
  spfx_ui_set_prefs(ui, &(spfx_ui_prefs){.accent = SPFX_UI_RGBA(0xFFC726FF)});
  CHECK_NEAR(ui_color(ui, SPFX_UI_C_ON_ACCENT).r, 0, 0);
  CHECK_NEAR(ui_color(ui, SPFX_UI_C_ACCENT_FILL).r, 1, 0.01);
  spfx_ui_destroy(ui);
}

TEST(preferences_come_and_go) {
  spfx_ui *ui = open();
  if (!ui) return;
  spfx_ui_theme theme;
  spfx_ui_theme_default(&theme);
  spfx_ui_set_prefs(ui, &(spfx_ui_prefs){.dark = true, .accent = SPFX_UI_RGBA(0xE0383EFF)});
  spfx_ui_set_prefs(ui, &(spfx_ui_prefs){.dark = true});
  CHECK(memcmp(ui->scheme->colors, theme.color[SPFX_UI_DARK], sizeof(ui->scheme->colors)) == 0);
  theme.color[SPFX_UI_DARK][SPFX_UI_C_TEXT] = (spfx_color){0.5f, 0.25f, 0.125f, 1};
  spfx_ui_set_theme(ui, &theme);
  CHECK_NEAR(ui_color(ui, SPFX_UI_C_TEXT).g, 0.25, 0);
  CHECK_NEAR(ui_color(ui, SPFX_UI_C_COUNT).a, 0, 0);
  CHECK_NEAR(ui_color(ui, (spfx_ui_color)-1).a, 0, 0);
  spfx_ui_destroy(ui);
}

TEST(classes_have_their_names) {
  spfx_ui *ui = open();
  if (!ui) return;
  CHECK_INT(spfx_ui_style_find(ui, "panel"), SPFX_UI_STYLE_PANEL);
  CHECK_INT(spfx_ui_style_find(ui, "selected"), SPFX_UI_STYLE_SELECTED);
  CHECK_INT(spfx_ui_style_find(ui, "tooltip"), SPFX_UI_STYLE_TOOLTIP);
  CHECK_INT(spfx_ui_style_find(ui, "menu-item"), SPFX_UI_STYLE_MENU_ITEM);
  CHECK_INT(spfx_ui_style_find(ui, "link"), SPFX_UI_STYLE_LINK);
  CHECK(spfx_ui_style_find(ui, "tab-active") >= SPFX_UI_STYLE_BUILTIN_COUNT);
  CHECK_INT(spfx_ui_style_find(ui, "no such class"), 0);
  // The two looks of a tab take the same room.
  const spfx_ui_style *tab = &ui->styles.items[SPFX_UI_STYLE_TAB].style;
  const spfx_ui_style *active = &ui->styles.items[spfx_ui_style_find(ui, "tab-active")].style;
  CHECK_INT(tab->weight, active->weight);
  CHECK(memcmp(&tab->pad_x, &active->pad_x, sizeof(tab->pad_x)) == 0);
  spfx_ui_destroy(ui);
}

TEST(values_and_buttons_look_different) {
  spfx_ui *ui = open();
  if (!ui) return;
  const ui_node choice = {.decl.widget = UI_W_COMBO};
  const spfx_ui_style *field = &ui->styles.items[SPFX_UI_STYLE_FIELD].style;
  CHECK(ui_style_of(ui, &choice) == field);
  CHECK_INT(field->normal.fill.token, SPFX_UI_C_SURFACE_2);
  CHECK_INT(ui->styles.items[SPFX_UI_STYLE_BUTTON].style.normal.fill.token, SPFX_UI_C_NONE);
  CHECK_INT(ui->styles.items[SPFX_UI_STYLE_BUTTON].style.normal.border.token, SPFX_UI_C_BORDER_FIELD);
  // Switched off, a button that never had an edge doesn't get one.
  static const int bare[] = {SPFX_UI_STYLE_QUIET, SPFX_UI_STYLE_TAB, SPFX_UI_STYLE_MENU_ITEM};
  for (int i = 0; i < BAS_COUNT(bare); i++)
    CHECK_INT(ui->styles.items[bare[i]].style.disabled.border.token, SPFX_UI_C_NONE);
  spfx_ui_theme theme;
  spfx_ui_theme_default(&theme);
  for (int mode = 0; mode < SPFX_UI_MODE_COUNT; mode++)
    CHECK(memcmp(&theme.color[mode][SPFX_UI_C_SURFACE_1], &theme.color[mode][SPFX_UI_C_SURFACE_2],
                 sizeof(spfx_color)) != 0);
  spfx_ui_destroy(ui);
}
