// UI that a tool puts over a running game. Private to the engine and its tools.
#ifndef APP_OVERLAY_H
#define APP_OVERLAY_H

#include <spfx/app_ui.h>

// Puts a surface of its own over the game's: `prefs` is its look, copied, and NULL means the UI context's. It
// is drawn last and gets input first, and what it doesn't take reaches the game's UI and the game. Keys go to
// a box of the overlay while one has the focus. There's one overlay; another takes its place, and NULL
// removes it, also from inside a build. It's built at every update of the UI, so that live values stay right.
void app_ui_overlay(spfx_app *app, spfx_ui_build_fn build, void *user, const spfx_ui_prefs *prefs);

#endif
