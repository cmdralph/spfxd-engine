// The calls a program needs to show UI. They belong to module `app`, which can see platform, gfx and
// ui; ui itself can make neither a window nor a painter.
#ifndef SPFX_APP_UI_H
#define SPFX_APP_UI_H

#include <spfx/app.h>
#include <spfx/ui.h>

#ifdef __cplusplus
extern "C" {
#endif

// The app's UI context, made on first use with a painter and a host (clipboard, text input, cursor). NULL,
// with a diagnostic, if graphics are not available.
SPFX_API spfx_ui *spfx_app_ui(spfx_app *app);
// A surface covering the game window. The app keeps its size, scale and safe area, gives it input before the
// game, draws it after the frame and sleeps as long as the UI allows when the program has no tick or frame
// of its own. The size fields of `desc` are ignored. Zero, with a diagnostic, on failure.
SPFX_API spfx_ui_surface spfx_app_ui_screen(spfx_app *app, const spfx_ui_surface_desc *desc);
// Fills dark, high_contrast, reduced_motion and accent with what the person chose in their system, and leaves
// the rest. Cheap enough for every update; a change wakes an idle program. What the system can't say stays
// false, with a see-through accent.
SPFX_API void spfx_app_ui_system_prefs(spfx_app *app, spfx_ui_prefs *prefs);

#ifdef __cplusplus
}
#endif
#endif
