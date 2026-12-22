// Canvas: warm and quiet, so that the panels belong to the lantern's light and not to the sky behind them.
// The accent is amber, so what was changed while playing is a cool blue-green instead
// (docs/design/canvas.md).
#include "look/parts.h"

void look_theme_canvas(spfx_ui_theme *theme) {
  static const struct {
    uint16_t token;
    uint32_t light, dark;
  } colors[] = {
      {SPFX_UI_C_SURFACE_0, 0xF6F4F0FF, 0x17151CFF},    {SPFX_UI_C_SURFACE_1, 0xFFFFFFFF, 0x211F28FF},
      {SPFX_UI_C_SURFACE_2, 0xF0EEE9FF, 0x2E2B37FF},    {SPFX_UI_C_SURFACE_POPUP, 0xFFFFFFFF, 0x2A2832FF},
      {SPFX_UI_C_BORDER, 0xE0DCD4FF, 0x3D3947FF},       {SPFX_UI_C_BORDER_FIELD, 0x7F7A73FF, 0x857F90FF},
      {SPFX_UI_C_TEXT, 0x221D17FF, 0xEFEAE2FF},         {SPFX_UI_C_TEXT_MUTED, 0x544D46FF, 0xBDB6AEFF},
      {SPFX_UI_C_ACCENT, 0x8A4B00FF, 0xF5C07AFF},       {SPFX_UI_C_ACCENT_FILL, 0xF0A63CFF, 0xE9A34AFF},
      {SPFX_UI_C_ON_ACCENT, 0x231400FF, 0x1F1302FF},    {SPFX_UI_C_SELECTION, 0xF0A63C40, 0xF5C07A26},
      {SPFX_UI_C_FOCUS_RING, 0x8A4B00FF, 0xF5C07AFF},   {SPFX_UI_C_CHANGED, 0x00606CFF, 0x86D3DEFF},
      {SPFX_UI_C_CHANGED_WASH, 0xDDF1F3FF, 0x1F3338FF}, {SPFX_UI_C_WARNING, 0x7A4A00FF, 0xF5C07AFF},
  };
  for (size_t i = 0; i < LOOK_COUNT(colors); i++) {
    theme->color[SPFX_UI_LIGHT][colors[i].token] = SPFX_UI_RGBA(colors[i].light);
    theme->color[SPFX_UI_DARK][colors[i].token] = SPFX_UI_RGBA(colors[i].dark);
  }
}
