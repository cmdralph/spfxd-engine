// The token table and the theme that holds its values.
//
// Public because styles and custom drawing name tokens, and a theme is plain data that the editor and games
// copy and change. Editor code never writes a literal colour or size.
//
// These values are the neutral look that games start from; docs/design.md says how each token is used. A test
// checks the contrast pairs listed in docs/modules/ui.md, and these values pass it.
#ifndef SPFX_UI_TOKENS_H
#define SPFX_UI_TOKENS_H

#include <spfx/base.h>

// A token value as written below (0xRRGGBBAA) to a colour.
#define SPFX_UI_RGBA(hex)                                                                                    \
  ((spfx_color){(float)(((hex) >> 24) & 0xff) / 255.0f, (float)(((hex) >> 16) & 0xff) / 255.0f,              \
                (float)(((hex) >> 8) & 0xff) / 255.0f, (float)((hex) & 0xff) / 255.0f})

// name, light, dark, light high contrast, dark high contrast. 0xRRGGBBAA, sRGB, straight alpha.
// clang-format off
#define SPFX_UI_COLOR_TOKENS(X) \
  X(SURFACE_0,     0xF1F1EFFF, 0x17181AFF, 0xFFFFFFFF, 0x000000FF) /* window */ \
  X(SURFACE_1,     0xFBFBFAFF, 0x1E1F22FF, 0xFFFFFFFF, 0x000000FF) /* panel */ \
  X(SURFACE_2,     0xECECE9FF, 0x2A2B2FFF, 0xFFFFFFFF, 0x0A0A0AFF) /* field, button */ \
  X(SURFACE_POPUP, 0xFFFFFFFF, 0x292A2EFF, 0xFFFFFFFF, 0x000000FF) \
  X(SCRIM,         0x14161A52, 0x00000080, 0x000000A6, 0x000000BF) \
  X(SHADOW,        0x14161A33, 0x00000073, 0x00000000, 0x00000000) \
  X(BORDER,        0xDCDCD8FF, 0x36383DFF, 0x000000FF, 0xFFFFFFFF) /* dividers, quiet edges */ \
  X(BORDER_FIELD,  0x7D8086FF, 0x7D8189FF, 0x000000FF, 0xFFFFFFFF) /* edges that must be seen, 3:1 */ \
  X(TEXT,          0x1A1B1DFF, 0xE9E9E7FF, 0x000000FF, 0xFFFFFFFF) \
  X(TEXT_MUTED,    0x54575CFF, 0xB4B6BCFF, 0x1F1F1FFF, 0xE0E0E0FF) \
  X(TEXT_DISABLED, 0x9A9CA0FF, 0x6C6F76FF, 0x595959FF, 0xA0A0A0FF) \
  X(ACCENT,        0x0A5CC9FF, 0x76B1FFFF, 0x0033AAFF, 0x8FB8FFFF) /* lines, links, focus; system accent wins */ \
  X(ACCENT_FILL,   0x0A5CC9FF, 0x1D66C7FF, 0x0033AAFF, 0x8FB8FFFF) /* filled buttons, checked boxes */ \
  X(ON_ACCENT,     0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0x000000FF) \
  X(HOVER,         0x0000000D, 0xFFFFFF12, 0x0000001F, 0xFFFFFF2E) /* washes over a fill */ \
  X(PRESSED,       0x0000001A, 0xFFFFFF1F, 0x00000033, 0xFFFFFF40) \
  X(SELECTION,     0x0A5CC926, 0x4E95F23D, 0x0033AA26, 0x8FB8FF40) \
  X(FOCUS_RING,    0x0A5CC9FF, 0x76B1FFFF, 0x000000FF, 0xFFFF00FF) \
  X(DANGER,        0xA8201AFF, 0xFF9A91FF, 0x8B0000FF, 0xFF9E98FF) \
  X(DANGER_WASH,   0xFBE7E5FF, 0x3B2523FF, 0xFFFFFFFF, 0x000000FF) /* fill behind a problem */ \
  X(WARNING,       0x7A4A00FF, 0xEFBB62FF, 0x5C3A00FF, 0xFFD666FF) \
  X(SUCCESS,       0x1A6B33FF, 0x6ACB80FF, 0x0A4D1CFF, 0x7EE695FF) \
  X(CHANGED,       0x7A4A00FF, 0xEFBB62FF, 0x5C3A00FF, 0xFFD666FF) /* tried while playing, not kept */ \
  X(CHANGED_WASH,  0xFBEFD6FF, 0x38301FFF, 0xFFFFFFFF, 0x000000FF) /* fill behind it */ \
  X(OVERLAY,       0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF) /* lines over the scene, whatever is under them */ \
  X(OVERLAY_EDGE,  0x14161AB3, 0x14161AB3, 0x000000FF, 0x000000FF) /* the dark edge that makes them visible */ \
  X(AXIS_X,        0xB02833FF, 0xFF8A92FF, 0x8B0000FF, 0xFF9E98FF) \
  X(AXIS_Y,        0x2F6A17FF, 0x8BD05AFF, 0x1F4F00FF, 0xA6FF6BFF) \
  X(AXIS_Z,        0x1F55BBFF, 0x82AEFBFF, 0x00358FFF, 0x8FBCFFFF) \
  X(SYN_KEYWORD,   0x8A2BB8FF, 0xD3A4F3FF, 0x5B0A85FF, 0xE3BFFFFF) \
  X(SYN_STRING,    0x1A6B33FF, 0x8FD18AFF, 0x0A4D1CFF, 0xB6F0B0FF) \
  X(SYN_NUMBER,    0x8A4200FF, 0xF0A868FF, 0x6B3300FF, 0xFFC999FF) \
  X(SYN_COMMENT,   0x5A5D63FF, 0xA2A5AEFF, 0x333333FF, 0xC8C8C8FF) \
  X(SYN_TYPE,      0x00606CFF, 0x6FD3DCFF, 0x00434AFF, 0xA6F2F9FF)

// name, comfortable, compact, touch. Points.
#define SPFX_UI_NUMBER_TOKENS(X) \
  X(SPACE_XS,    4,   3,   6) \
  X(SPACE_S,     8,   6,  12) \
  X(SPACE_M,    12,   9,  16) \
  X(SPACE_L,    16,  12,  20) \
  X(SPACE_XL,   24,  18,  32) \
  X(CONTROL_H,  26,  22,  44) \
  X(ROW_H,      26,  22,  44) \
  X(BAR_H,      40,  34,  56) /* a toolbar with controls in it */ \
  X(INDENT,     16,  12,  20) \
  X(MARK,       16,  14,  20) /* icons, check boxes, chevrons */ \
  X(SCROLLBAR,  10,   8,   6) \
  X(RADIUS_S,    5,   4,   8) /* controls */ \
  X(RADIUS_M,   10,   8,  14) /* popups and floating panels */ \
  X(BORDER_W,    1,   1,   1) \
  X(FOCUS_W,     2,   2,   3) \
  X(SHADOW_BLUR, 24, 18,  28) \
  X(TEXT_S,     12,  11,  14) \
  X(TEXT_M,     13,  12,  16) \
  X(TEXT_L,     15,  14,  19) \
  X(TEXT_XL,    20,  18,  26) \
  X(TEXT_XXL,   30,  26,  36) \
  X(LABEL_W,   112,  96, 150) /* aligned forms without a grid */

// name, normal, reduced motion. Milliseconds. Movement stops under reduced motion; short fades stay.
#define SPFX_UI_DURATION_TOKENS(X) \
  X(HOVER,      80,  80) \
  X(FADE,      120,  80) \
  X(MOVE,      160,   0) \
  X(PANEL,     200,   0) \
  X(TIP_DELAY, 500, 500)
// clang-format on

#define SPFX_UI_ENUM_COLOR_(name, a, b, c, d) SPFX_UI_C_##name,
#define SPFX_UI_ENUM_NUMBER_(name, a, b, c)   SPFX_UI_N_##name,
#define SPFX_UI_ENUM_DURATION_(name, a, b)    SPFX_UI_D_##name,

typedef enum spfx_ui_color {
  SPFX_UI_C_NONE = 0,
  SPFX_UI_COLOR_TOKENS(SPFX_UI_ENUM_COLOR_) SPFX_UI_C_COUNT
} spfx_ui_color;

typedef enum spfx_ui_number_token {
  SPFX_UI_N_NONE = 0,
  SPFX_UI_NUMBER_TOKENS(SPFX_UI_ENUM_NUMBER_) SPFX_UI_N_COUNT
} spfx_ui_number_token;

typedef enum spfx_ui_duration {
  SPFX_UI_D_NONE = 0, // Instant.
  SPFX_UI_DURATION_TOKENS(SPFX_UI_ENUM_DURATION_) SPFX_UI_D_COUNT
} spfx_ui_duration;

#undef SPFX_UI_ENUM_COLOR_
#undef SPFX_UI_ENUM_NUMBER_
#undef SPFX_UI_ENUM_DURATION_

typedef enum spfx_ui_mode {
  SPFX_UI_LIGHT = 0,
  SPFX_UI_DARK,
  SPFX_UI_LIGHT_CONTRAST,
  SPFX_UI_DARK_CONTRAST,
  SPFX_UI_MODE_COUNT
} spfx_ui_mode;

typedef enum spfx_ui_density {
  SPFX_UI_COMFORTABLE = 0,
  SPFX_UI_COMPACT,
  SPFX_UI_TOUCH,
  SPFX_UI_DENSITY_COUNT
} spfx_ui_density;

// One complete look. Start from spfx_ui_theme_default and change entries.
typedef struct spfx_ui_theme {
  spfx_color color[SPFX_UI_MODE_COUNT][SPFX_UI_C_COUNT];
  float number[SPFX_UI_DENSITY_COUNT][SPFX_UI_N_COUNT];
  uint16_t duration_ms[2][SPFX_UI_D_COUNT]; // [0] normal, [1] reduced motion.
  float text_weight[SPFX_UI_MODE_COUNT];    // Glyph coverage boost k (docs/modules/ui.md, "Text").
  float line_spacing;                       // Of wrapped text, times its size. 0: the font's own.
  uint16_t font, mono_font;                 // From spfx_ui_font_add; 0: the system's.
} spfx_ui_theme;

#endif
