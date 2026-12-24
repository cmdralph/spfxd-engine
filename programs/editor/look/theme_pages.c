// Pages: ink on a warm white, with green for links. Text is larger and lines are further apart, because this
// is read and not scanned (docs/design/pages.md).
#include "look/parts.h"

void look_theme_pages(spfx_ui_theme *theme) {
  static const struct {
    uint16_t token;
    uint32_t light, dark;
  } colors[] = {
      {SPFX_UI_C_SURFACE_0, 0xF3F1ECFF, 0x121413FF},  {SPFX_UI_C_SURFACE_1, 0xFDFCF9FF, 0x1A1C1BFF},
      {SPFX_UI_C_SURFACE_2, 0xEFECE4FF, 0x282B29FF},  {SPFX_UI_C_SURFACE_POPUP, 0xFFFFFFFF, 0x262927FF},
      {SPFX_UI_C_BORDER, 0xDDD8CCFF, 0x353937FF},     {SPFX_UI_C_BORDER_FIELD, 0x7F796DFF, 0x7D827EFF},
      {SPFX_UI_C_TEXT, 0x1F1C18FF, 0xECE8DFFF},       {SPFX_UI_C_TEXT_MUTED, 0x575148FF, 0xBBB7ADFF},
      {SPFX_UI_C_ACCENT, 0x1B6246FF, 0x8FD3AEFF},     {SPFX_UI_C_ACCENT_FILL, 0x1F1C18FF, 0xECE8DFFF},
      {SPFX_UI_C_ON_ACCENT, 0xFDFCF9FF, 0x1A1C1BFF},  {SPFX_UI_C_SELECTION, 0x1B62461F, 0x8FD3AE2B},
      {SPFX_UI_C_FOCUS_RING, 0x1B6246FF, 0x8FD3AEFF},
  };
  for (size_t i = 0; i < LOOK_COUNT(colors); i++) {
    theme->color[SPFX_UI_LIGHT][colors[i].token] = SPFX_UI_RGBA(colors[i].light);
    theme->color[SPFX_UI_DARK][colors[i].token] = SPFX_UI_RGBA(colors[i].dark);
  }
  float *n = theme->number[SPFX_UI_COMFORTABLE];
  n[SPFX_UI_N_TEXT_M] = 15;
  n[SPFX_UI_N_TEXT_L] = 17;
  n[SPFX_UI_N_TEXT_XL] = 26;
  n[SPFX_UI_N_TEXT_S] = 13;
  n[SPFX_UI_N_ROW_H] = 30;
  n[SPFX_UI_N_CONTROL_H] = 28;
  n[SPFX_UI_N_BAR_H] = 48;
  n[SPFX_UI_N_MARK] = 18;
  n[SPFX_UI_N_LABEL_W] = 140;
  theme->line_spacing = LOOK_PAGE_LINE;
}
