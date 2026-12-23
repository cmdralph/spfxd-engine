// What the tests of the Workbench share.
#ifndef BENCH_EDITOR_HELPERS_H
#define BENCH_EDITOR_HELPERS_H

#include "editor/support.h"

static inline spfx_rect rect(desk *d, const char *path) {
  spfx_rect r = {0};
  if (!desk_find(d, path, &r)) test_fail(__FILE__, __LINE__, "\"%s\" is not on the screen", path);
  return r;
}

static inline void redraw(desk *d) {
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_frames(d, 4);
}

static inline void say(desk *d, spfx_severity severity, const char *code, const char *text, int line) {
  spfx_diag_sink sink = ses_diag(d->ses);
  sink.fn(sink.user,
          &(spfx_diag){
              .severity = severity, .code = code, .message = text, .path = "scripts/fox.luau", .line = line});
}

static inline void print(desk *d, const char *text) {
  say(d, SPFX_NOTE, "script.print", text, 3);
}

#endif
