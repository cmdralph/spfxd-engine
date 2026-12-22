// Icons as coverage, for the glyph atlas. Internal to src/ui.
#ifndef UI_ICONS_H
#define UI_ICONS_H

#include "base/base.h"
#include <spfx/ui_icons.h>

#define UI_ICON_MAX_PX 256

// Draws an icon `px` pixels square, at most UI_ICON_MAX_PX, into px * px bytes of coverage, top row first.
// Lines are fitted to the pixels of this size, so draw each size anew instead of scaling. False for an
// unknown icon, which leaves the picture empty, and for a size out of range, which leaves it alone.
bool ui_icon_coverage(spfx_ui_icon icon, int px, uint8_t *coverage);

#endif
