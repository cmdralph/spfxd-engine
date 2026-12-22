// The game is in the project: its scene, scripts and event sheets. C only answers what isn't part of the
// game, which here is leaving it.
#include "lantern.h"

#include <spfx/input.h>

static void on_event(spfx_app *app, void *state, const spfx_event *event) {
  (void)state;
  if (event->kind == SPFX_EVENT_KEY_DOWN && event->key == SPFX_KEY_ESCAPE) spfx_app_quit(app);
}

spfx_app_desc lantern_desc(spfx_project *project) {
  return (spfx_app_desc){
      .assets = project ? spfx_project_source(project) : NULL,
      .event = on_event,
  };
}
