// UI that a tool puts over a running game. Private to the engine and its tools.
#ifndef APP_OVERLAY_H
#define APP_OVERLAY_H

#include <spfx/app_ui.h>

// Builds more UI after the game's own, in the same surface as spfx_app_ui_screen, which is made if the game
// has none and may still be set by the game before or after. There's one overlay; another takes its place,
// and NULL removes it, also from inside a build. Meanwhile the surface is built at every update of the UI, so
// that live values stay right. Boxes at the top need ids the game doesn't use.
void app_ui_overlay(spfx_app *app, spfx_ui_build_fn build, void *user);

#endif
