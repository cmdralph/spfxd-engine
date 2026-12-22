// The finished programs, as a person starts them: `lantern` on the project folder, and the exported app.
#include "support.h"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_process.h>
#include <SDL3/SDL_stdinc.h>
#include <spfx/tools/export.h>
#include <stdlib.h>

// The exit code of a program, and what it printed. home: where it keeps its cache, so that a test leaves
// nothing in the person's own folders.
static int run(const char *const *args, const char *home, char *printed, size_t size) {
  SDL_Environment *environment = SDL_CreateEnvironment(true);
  SDL_SetEnvironmentVariable(environment, "HOME", home, true);
  SDL_SetEnvironmentVariable(environment, "CFFIXED_USER_HOME", home, true);
  SDL_SetEnvironmentVariable(environment, "XDG_DATA_HOME", home, true);
  SDL_PropertiesID properties = SDL_CreateProperties();
  SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)(uintptr_t)args);
  SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, environment);
  SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
  SDL_SetBooleanProperty(properties, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
  SDL_Process *process = SDL_CreateProcessWithProperties(properties);
  SDL_DestroyProperties(properties);
  int status = -1;
  printed[0] = 0;
  if (process) {
    char *text = SDL_ReadProcess(process, NULL, &status);
    snprintf(printed, size, "%s", text ? text : "");
    SDL_free(text);
    SDL_DestroyProcess(process);
  }
  SDL_DestroyEnvironment(environment);
  return status;
}

// The `lantern` program, which is built beside this test.
static void lantern_path(char *out, size_t size) {
  snprintf(out, size, "%slantern", SDL_GetBasePath());
}

// Runs `program [project] --capture=... --ticks=30` and returns the picture's bytes; NULL if it failed.
static void *captured(slice *s, const char *program, const char *project, const char *name, size_t *size) {
  static char printed[16384];
  char picture[1200], wanted[1300];
  snprintf(picture, sizeof(picture), "%s/%s.bmp", s->folder, name);
  snprintf(wanted, sizeof(wanted), "--capture=%s", picture);
  const char *args[] = {program, wanted, "--ticks=30", project, NULL};
  int status = run(args, s->user, printed, sizeof(printed));
  if (status != 0 || strstr(printed, "Error:")) {
    test_fail(__FILE__, __LINE__, "%s ended with %d and said:\n%s", program, status, printed);
    return NULL;
  }
  void *bytes = SDL_LoadFile(picture, size);
  if (!bytes) test_fail(__FILE__, __LINE__, "%s saved no picture", program);
  return bytes;
}

TEST(the_c_program_says_when_the_scene_cannot_load) {
  static slice s;
  if (!slice_copy(&s, "no-scene") ||
      !slice_edit(&s, "scenes/dusk.scene.toml", "spfx = \"scene 1\"", "spfx = \"scene"))
    return;
  static char printed[16384];
  char program[1200], picture[1200], wanted[1300];
  lantern_path(program, sizeof(program));
  snprintf(picture, sizeof(picture), "%s/nothing.bmp", s.folder);
  snprintf(wanted, sizeof(wanted), "--capture=%s", picture);
  const char *args[] = {program, s.root, wanted, NULL};
  CHECK_INT(run(args, s.user, printed, sizeof(printed)), 1);
  CHECK(strstr(printed, "scenes/dusk.scene.toml") != NULL);
}

// The command line program, built beside this test. Returns its exit code.
static int spfx(slice *s, char *printed, size_t size, const char *command, const char *argument) {
  char program[1200], project[1300];
  snprintf(program, sizeof(program), "%sspfx", SDL_GetBasePath());
  snprintf(project, sizeof(project), "--project=%s", s->root);
  const char *args[] = {program, project, command, argument, NULL};
  return run(args, s->user, printed, size);
}

TEST(the_command_line_checks_and_packs_the_sample_as_it_is) {
  static slice s;
  if (!slice_copy(&s, "command-line")) return;
  static char printed[16384];
  CHECK_INT(spfx(&s, printed, sizeof(printed), "check", NULL), 0);
  CHECK(strstr(printed, "sprite.colour") != NULL); // The signpost's mistake is there to be found.
  char pack[1200];
  snprintf(pack, sizeof(pack), "%s/game.spfxpack", s.folder);
  CHECK_INT(spfx(&s, printed, sizeof(printed), "pack", pack), 0);
  SDL_PathInfo info;
  CHECK(SDL_GetPathInfo(pack, &info));

  // A name the sheet does not have is found, and the file is named.
  if (!slice_edit(&s, "sheets/gate.sheet.toml", "fox.coins >= coins_needed", "fox.coins >= coins_neded"))
    return;
  CHECK_INT(spfx(&s, printed, sizeof(printed), "check", NULL), 1);
  CHECK(strstr(printed, "sheets/gate.sheet.toml") != NULL);
  CHECK(strstr(printed, "coins_neded") != NULL);
}

#ifdef __APPLE__ // A Mac app can only be started on a Mac. The commands' tests export on every system.
TEST(the_exported_app_is_signed_and_draws_what_the_c_program_draws) {
  static slice s;
  if (!slice_copy(&s, "export") || !slice_open(&s, false)) return;
  char out[1100], app[1400], program[1500];
  snprintf(out, sizeof(out), "%s/out", s.folder);
  CHECK(spfx_export_macos(s.project, &(spfx_export_desc){.out_dir = out}));
  slice_expect_only_the_sign(&s);
  slice_close(&s);

  snprintf(app, sizeof(app), "%s/Lantern Hollow.app", out);
  snprintf(program, sizeof(program), "%s/Contents/MacOS/Lantern Hollow", app);
  static char printed[16384];
  const char *verify[] = {"/usr/bin/codesign", "--verify", "--deep", "--strict", app, NULL};
  int status = run(verify, s.user, printed, sizeof(printed));
  CHECK_INT(status, 0);
  if (status) fputs(printed, stderr);

  size_t size = 0, expected_size = 0;
  void *exported = captured(&s, program, NULL, "exported", &size);
  char lantern[1200];
  lantern_path(lantern, sizeof(lantern));
  void *expected = captured(&s, lantern, s.root, "played", &expected_size);
  if (exported && expected) {
    CHECK_INT(size, expected_size);
    CHECK(size == expected_size && !memcmp(exported, expected, size));
  }
  SDL_free(exported);
  SDL_free(expected);
}
#endif
