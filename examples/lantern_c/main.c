// lantern [PROJECT FOLDER] [--graphics=metal|vulkan|opengl] [--capture=FILE.bmp [--ticks=N]]
//
// With a folder it plays the project in it, and saving a script or a picture changes the running game.
// Without one it plays the pack that lies beside the program.
#include "lantern.h"

int main(int argc, char **argv) {
  const char *root = NULL;
  for (int i = 1; i < argc && !root; i++)
    if (argv[i][0] != '-') root = argv[i];

  spfx_project *project = NULL;
  if (root) {
    // Playing writes nothing into the project; what it cooks goes to the user's cache.
    project = spfx_project_open(
        &(spfx_project_desc){.root = root, .workers = -1, .read_only = true, .watch = true});
    if (!project) return 1; // Already said why.
  }
  spfx_app_desc desc = lantern_desc(project);
  int code = spfx_run(argc, argv, &desc);
  spfx_project_close(project);
  return code;
}
