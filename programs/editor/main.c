// The editor: opens a project and shows its scene. `editor [PROJECT FOLDER] [--look=canvas|bench|pages]
// [--light|--dark]`, and what spfx_run understands, such as --capture=FILE.bmp.
#include "look/look.h"

#include <spfx/app.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct editor {
  ses_session *session;
  look *look;
} editor;

static void start(spfx_app *app, void *state) {
  editor *e = state;
  if (!ses_attach(e->session, app) || !look_start(e->look, app)) spfx_app_quit(app);
}

static void event(spfx_app *app, void *state, const spfx_event *event) {
  (void)app;
  look_event(((editor *)state)->look, event);
}

static void frame(spfx_app *app, void *state, float dt) {
  (void)app;
  look_frame(((editor *)state)->look, dt);
}

static int refuse(const char *arg) {
  fprintf(stderr,
          "The option \"%s\" makes no sense.\n"
          "Use: editor [PROJECT FOLDER] [--look=canvas|bench|pages] [--light|--dark]\n",
          arg);
  return 1;
}

int main(int argc, char **argv) {
  look_desc look = {.way = LOOK_CANVAS};
  const char *project = ".";
  bool capture =
      false; // A picture depends on what is in the project alone, so that it is the same everywhere.
  for (int i = 1; i < argc; i++) {
    const char *arg = argv[i];
    if (!strncmp(arg, "--look=", 7)) {
      if (!look_way_named(arg + 7, &look.way)) return refuse(arg);
    } else if (!strcmp(arg, "--light")) {
      look.shade = LOOK_LIGHT;
    } else if (!strcmp(arg, "--dark")) {
      look.shade = LOOK_DARK;
    } else if (!strncmp(arg, "--capture=", 10)) {
      capture = true;
    } else if (arg[0] != '-') {
      project = arg;
    }
  }
  editor e = {.session = ses_open(&(ses_desc){.project = project, .forget_unsaved = capture})};
  if (!e.session) return 1; // It has said why.
  look.session = e.session;
  e.look = look_create(&look);
  int code = spfx_run(argc, argv,
                      &(spfx_app_desc){.title = ses_project_name(e.session),
                                       .width = 1440,
                                       .height = 900,
                                       .assets = ses_assets(e.session),
                                       .scene = "",
                                       .user = &e,
                                       .start = start,
                                       .event = event,
                                       .frame = frame,
                                       .manual_views = true,
                                       .on_demand = true,
                                       .diag = ses_diag(e.session)});
  look_destroy(e.look);
  ses_close(e.session);
  return code;
}
