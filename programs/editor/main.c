// The editor: opens a project and shows its scene. `editor [PROJECT FOLDER] [--look=canvas|bench|pages]
// [--light|--dark]`, and what spfx_run understands, such as --capture=FILE.bmp.
//
// The arrangement and the window's size are as they were left. An option wins for this time, and a picture is
// taken with neither, so that it is the same everywhere.
#include "look/look.h"

#include <spfx/app.h>
#include <spfx/tools/project.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct editor {
  ses_session *session;
  look *look;
  int width, height; // Of the window when it was last one of its own.
} editor;

#define SETTINGS "editor"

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

static void stop(spfx_app *app, void *state) {
  editor *e = state;
  spfx_window_info window = spfx_get_window(app);
  if (window.width <= 0 || window.fullscreen || window.minimized) return; // The screen's size, or none.
  e->width = window.width;
  e->height = window.height;
}

static void as_text(const look_kept *kept, int width, int height, char *out, size_t capacity) {
  size_t length = look_kept_write(kept, out, capacity);
  if (length < capacity) look_window_write(width, height, out + length, capacity - length);
}

// Writes what is arranged now, if it is not what it was at the start. What only an option asked for stays as
// it was kept.
static void remember(const editor *e, const look_kept *kept, const look_kept *at_start, int width, int height,
                     bool way_given, bool shade_given) {
  look_kept now;
  look_get_kept(e->look, &now);
  char was[2048], is[2048];
  as_text(at_start, width, height, was, sizeof(was));
  as_text(&now, e->width, e->height, is, sizeof(is));
  if (!strcmp(was, is)) return;
  if (way_given && now.way == at_start->way) now.way = kept->way;
  if (shade_given && now.shade == at_start->shade) now.shade = kept->shade;
  as_text(&now, e->width, e->height, is, sizeof(is));
  spfx_settings_write(SETTINGS, is, (spfx_diag_sink){0});
}

static const char usage[] = "Use: editor [PROJECT FOLDER] [--look=canvas|bench|pages] [--light|--dark]\n"
                            "Without a folder, it opens the project in the current one.\n";

static int refuse(const char *arg) {
  fprintf(stderr, "The option \"%s\" makes no sense.\n%s", arg, usage);
  return 1;
}

// spfx_run reads these itself, and says nothing about options it doesn't know.
static bool for_the_app(const char *arg) {
  static const char *const names[] = {"--graphics=", "--ticks=", "--scale="};
  for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
    if (!strncmp(arg, names[i], strlen(names[i]))) return true;
  return false;
}

int main(int argc, char **argv) {
  look_desc look = {.way = LOOK_CANVAS};
  const char *project = ".";
  bool capture = false, way_given = false, shade_given = false;
  for (int i = 1; i < argc; i++) {
    const char *arg = argv[i];
    if (!strcmp(arg, "--help") || !strcmp(arg, "-h")) {
      fputs(usage, stdout);
      return 0;
    }
    if (!strncmp(arg, "--look=", 7)) {
      if (!look_way_named(arg + 7, &look.way)) return refuse(arg);
      way_given = true;
    } else if (!strcmp(arg, "--light")) {
      look.shade = LOOK_LIGHT;
      shade_given = true;
    } else if (!strcmp(arg, "--dark")) {
      look.shade = LOOK_DARK;
      shade_given = true;
    } else if (!strncmp(arg, "--capture=", 10)) {
      capture = true;
    } else if (arg[0] != '-') {
      project = arg;
    } else if (!for_the_app(arg)) {
      return refuse(arg);
    }
  }
  editor e = {.session = ses_open(&(ses_desc){.project = project, .forget_unsaved = capture})};
  if (!e.session) return 1; // It has said why.
  look_kept kept = {0};
  int width = 1440, height = 900;
  if (!capture) {
    char text[65536 + 1];
    spfx_settings_read(SETTINGS, text, sizeof(text), (spfx_diag_sink){0});
    look_kept_read(text, &kept);
    look_window_read(text, &width, &height);
    if (!way_given) look.way = kept.way;
    if (!shade_given) look.shade = kept.shade;
    look.kept = &kept;
  }
  look.session = e.session;
  e.look = look_create(&look);
  e.width = width;
  e.height = height;
  look_kept at_start;
  look_get_kept(e.look, &at_start);
  int code = spfx_run(argc, argv,
                      &(spfx_app_desc){.title = ses_project_name(e.session),
                                       .width = width,
                                       .height = height,
                                       .assets = ses_assets(e.session),
                                       .scene = "",
                                       .user = &e,
                                       .start = start,
                                       .event = event,
                                       .frame = frame,
                                       .stop = stop,
                                       .manual_views = true,
                                       .on_demand = true,
                                       .diag = ses_diag(e.session)});
  if (!capture && !code) remember(&e, &kept, &at_start, width, height, way_given, shade_given);
  look_destroy(e.look);
  ses_close(e.session);
  return code;
}
