// How the plain C program sets the game up. main.c runs it, and the acceptance test drives the same
// description by hand.
#ifndef LANTERN_H
#define LANTERN_H

#include <spfx/app.h>
#include <spfx/tools/project.h>

// The app that plays Lantern Hollow. project: the open project folder, which then stays open as long as the
// app; NULL plays the pack beside the program.
spfx_app_desc lantern_desc(spfx_project *project);

#endif
