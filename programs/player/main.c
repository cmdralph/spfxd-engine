// Runs the pack beside it. Exporting a game copies this program and puts the game's pack next to it.
#include <spfx/app.h>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#endif

int main(int argc, char **argv) {
#ifdef _WIN32
  // The same bytes on every system: Windows would otherwise write each newline as two.
  _setmode(_fileno(stdout), _O_BINARY);
  _setmode(_fileno(stderr), _O_BINARY);
#endif
  return spfx_run(argc, argv, &(spfx_app_desc){.needs_pack = true});
}
