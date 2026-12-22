// Turning a project into something people can run without the engine installed.
#ifndef SPFX_TOOLS_EXPORT_H
#define SPFX_TOOLS_EXPORT_H

#include <spfx/tools/project.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct spfx_export_desc {
  const char
      *out_dir; // Any folder; made if it doesn't exist. An earlier export of the same game is replaced.
  // The prebuilt player program for the target. NULL: the file "player" beside the running program.
  const char *player;
} spfx_export_desc;

// Checks and cooks the project, then writes "<project name>.app": the player, the game's pack, Info.plist and
// an ad hoc signature, which is what lets it start on Apple silicon. Works from any system. The app is built
// beside its final place and moved there only once complete. False, reporting why and leaving an earlier
// export as it was, on any failure. Other people's Macs ask before opening an app that isn't notarized by
// Apple.
SPFX_API bool spfx_export_macos(spfx_project *project, const spfx_export_desc *desc);

#ifdef __cplusplus
}
#endif
#endif
