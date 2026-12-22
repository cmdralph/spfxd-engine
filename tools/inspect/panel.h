// The tuning panel as a UI build function, apart from the app that shows it, so that it can be driven with no
// window.
#ifndef INS_PANEL_H
#define INS_PANEL_H

#include "inspect/internal.h"

#include <spfx/ui_widgets.h>

typedef struct ins_panel {
  // Set by the program before each update.
  spfx_inspector *inspector;
  spfx_world *world;
  float width, height; // Of the surface, points.
  uint64_t now_ns;

  // The panel's own.
  bool open;
  spfx_entity chosen;
  spfx_id chosen_stable;
  uint64_t editing; // The row under the hand, whose "was" line waits until it is let go.
  char note[200];   // "Kept in player.scene", or why keeping failed.
  uint64_t note_until_ns;
  bool note_failed;
  size_t tried; // How many names were tried when the things were last listed.
} ins_panel;

// An spfx_ui_build_fn over an ins_panel. F1 opens and closes it.
void ins_panel_build(spfx_ui *ui, void *panel);

#endif
