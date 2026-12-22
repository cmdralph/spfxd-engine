// The token table and the theme that holds its values.
//
// Public because styles and custom drawing name tokens, and a theme is plain data that the editor and games
// copy and change. Editor code never writes a literal colour or size.
//
// The values are a starting point until a visual direction is chosen; the names are the design. A test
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
  X(SURFACE_0,     0xF4F4F5FF, 0x18181BFF, 0xFFFFFFFF, 0x000000FF) /* window */ \
  X(SURFACE_1,     0xFFFFFFFF, 0x202024FF, 0xFFFFFFFF, 0x000000FF) /* panel */ \
  X(SURFACE_2,     0xEDEDF0FF, 0x2A2A30FF, 0xFFFFFFFF, 0x0A0A0AFF) /* field, control */ \
  X(SURFACE_POPUP, 0xFFFFFFFF, 0x2C2C32FF, 0xFFFFFFFF, 0x000000FF) \
  X(SCRIM,         0x00000052, 0x00000080, 0x000000A6, 0x000000BF) \
  X(SHADOW,        0x00000033, 0x00000066, 0x00000000, 0x00000000) \
  X(BORDER,        0xD9DADFFF, 0x3A3C42FF, 0x000000FF, 0xFFFFFFFF) /* dividers */ \
  X(BORDER_FIELD,  0x7E818AFF, 0x777A83FF, 0x000000FF, 0xFFFFFFFF) /* edges of controls */ \
  X(TEXT,          0x18181BFF, 0xEDEDEFFF, 0x000000FF, 0xFFFFFFFF) \
  X(TEXT_MUTED,    0x55565EFF, 0xA8A9B2FF, 0x1F1F1FFF, 0xE0E0E0FF) \
  X(TEXT_DISABLED, 0x9A9AA3FF, 0x6E6E78FF, 0x595959FF, 0xA0A0A0FF) \
  X(ACCENT,        0x2A5FD0FF, 0x6A97FFFF, 0x0033AAFF, 0x8FB8FFFF) /* system accent wins */ \
  X(ON_ACCENT,     0xFFFFFFFF, 0x0B1020FF, 0xFFFFFFFF, 0x000000FF) \
  X(HOVER,         0x0000000F, 0xFFFFFF14, 0x0000001F, 0xFFFFFF2E) /* washes over a fill */ \
  X(PRESSED,       0x0000001F, 0xFFFFFF26, 0x00000033, 0xFFFFFF40) \
  X(SELECTION,     0x2A5FD033, 0x6A97FF47, 0x0033AA26, 0x8FB8FF40) \
  X(FOCUS_RING,    0x2A5FD0FF, 0x8FB0FFFF, 0x000000FF, 0xFFFF00FF) \
  X(DANGER,        0xB4232AFF, 0xFF857DFF, 0x8B0000FF, 0xFF9E98FF) \
  X(WARNING,       0x835500FF, 0xE3B341FF, 0x5C3A00FF, 0xFFD666FF) \
  X(SUCCESS,       0x1A7034FF, 0x5FCB76FF, 0x0A4D1CFF, 0x7EE695FF) \
  X(CHANGED,       0x6D33C4FF, 0xC3A3FFFF, 0x4B0F9EFF, 0xD1B3FFFF) /* differs from default */ \
  X(AXIS_X,        0xB8303CFF, 0xFF7F88FF, 0x8B0000FF, 0xFF9E98FF) \
  X(AXIS_Y,        0x33701AFF, 0x8BD05AFF, 0x1F4F00FF, 0xA6FF6BFF) \
  X(AXIS_Z,        0x2158C0FF, 0x7AA8FAFF, 0x00358FFF, 0x8FBCFFFF) \
  X(SYN_KEYWORD,   0x8A2BB8FF, 0xD3A4F3FF, 0x5B0A85FF, 0xE3BFFFFF) \
  X(SYN_STRING,    0x1A7034FF, 0x8FD18AFF, 0x0A4D1CFF, 0xB6F0B0FF) \
  X(SYN_NUMBER,    0x8F4500FF, 0xF0A868FF, 0x6B3300FF, 0xFFC999FF) \
  X(SYN_COMMENT,   0x5E6168FF, 0x9A9DA6FF, 0x333333FF, 0xC8C8C8FF) \
  X(SYN_TYPE,      0x006470FF, 0x6FD3DCFF, 0x00434AFF, 0xA6F2F9FF)

// name, comfortable, compact, touch. Points.
#define SPFX_UI_NUMBER_TOKENS(X) \
  X(SPACE_XS,    2,   1,   4) \
  X(SPACE_S,     4,   3,   8) \
  X(SPACE_M,     8,   6,  12) \
  X(SPACE_L,    16,  12,  20) \
  X(SPACE_XL,   24,  18,  32) \
  X(CONTROL_H,  26,  22,  44) \
  X(ROW_H,      24,  20,  44) \
  X(INDENT,     16,  12,  20) \
  X(MARK,       16,  14,  20) /* check boxes, chevrons */ \
  X(SCROLLBAR,  10,   8,   6) \
  X(RADIUS_S,    4,   3,   8) \
  X(RADIUS_M,    8,   6,  12) \
  X(BORDER_W,    1,   1,   1) \
  X(FOCUS_W,     2,   2,   3) \
  X(TEXT_S,     11,  11,  13) \
  X(TEXT_M,     13,  12,  16) \
  X(TEXT_L,     16,  15,  20) \
  X(TEXT_XL,    22,  20,  28) \
  X(LABEL_W,   130, 110, 160) /* aligned forms without a grid */

// name, normal, reduced motion. Milliseconds. Movement stops under reduced motion; short fades stay.
#define SPFX_UI_DURATION_TOKENS(X) \
  X(HOVER,      80,  80) \
  X(FADE,      120,  80) \
  X(MOVE,      160,   0) \
  X(PANEL,     220,   0) \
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

// One complete look. Start from spfx_ui_theme_default and change entries; the three visual directions of
// Phase 1 are three of these.
typedef struct spfx_ui_theme {
  spfx_color color[SPFX_UI_MODE_COUNT][SPFX_UI_C_COUNT];
  float number[SPFX_UI_DENSITY_COUNT][SPFX_UI_N_COUNT];
  uint16_t duration_ms[2][SPFX_UI_D_COUNT]; // [0] normal, [1] reduced motion.
  float text_weight[SPFX_UI_MODE_COUNT];    // Glyph coverage boost k (docs/modules/ui.md, "Text").
  uint16_t font, mono_font;                 // From spfx_ui_font_add; 0: the system's.
} spfx_ui_theme;

#endif
