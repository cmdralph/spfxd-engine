// The spfx program itself: exit status, messages, quoting and what ends up on disk.
#include "../commands/project_fixture.h"

#ifndef _WIN32
#include <sys/stat.h>
#endif

// Runs a copy of spfx in a folder with these arguments and collects everything it prints. Returns its exit
// status.
static int spfx_at_path(const char *program, const char *folder, const char *const *arguments, char *out,
                        size_t size) {
  const char *args[16] = {program};
  int count = 0;
  while (arguments[count]) args[count + 1] = arguments[count], count++;
  SDL_Environment *environment = SDL_GetEnvironment();
  char user[1024];
  snprintf(user, sizeof(user), "%s/cli-user", SDL_getenv("SPFX_TEST_OUTPUT"));
  SDL_SetEnvironmentVariable(environment, "SPFX_USER_DIR", user, true);

  SDL_PropertiesID properties = SDL_CreateProperties();
  SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)(uintptr_t)args);
  SDL_SetStringProperty(properties, SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING, folder);
  SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
  SDL_SetBooleanProperty(properties, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
  SDL_Process *process = SDL_CreateProcessWithProperties(properties);
  SDL_DestroyProperties(properties);
  out[0] = 0;
  int status = -1;
  if (!process) {
    test_fail(__FILE__, __LINE__, "spfx can't be started: %s", SDL_GetError());
    return status;
  }
  char *printed = SDL_ReadProcess(process, NULL, &status);
  if (printed) snprintf(out, size, "%s", printed);
  // The same bytes on every system, so what reads the output never meets Windows' line ends.
  CHECK(!strchr(out, '\r'));
  SDL_free(printed);
  SDL_DestroyProcess(process);
  return status;
}

// The same with the spfx that stands beside this program.
static int spfx(const char *folder, const char *const *arguments, char *out, size_t size) {
  char program[1024];
  snprintf(program, sizeof(program), "%sspfx", SDL_GetBasePath());
  return spfx_at_path(program, folder, arguments, out, size);
}

#define SPFX(folder, ...) spfx(folder, (const char *const[]){__VA_ARGS__, NULL}, out, sizeof(out))
#define SAYS(text)                                                                                           \
  do {                                                                                                       \
    if (!strstr(out, text)) test_fail(__FILE__, __LINE__, "expected \"%s\" in: %s", text, out);              \
  } while (0)

TEST(cli_help_reads_well) {
  char out[8192], folder[1024];
  fresh_folder("cli-help", folder);
  CHECK_INT(SPFX(folder, "help"), 0);
  SAYS("Usage: spfx [--project=<folder>] <command> [arguments]");
  SAYS("  entity.add        Adds an empty entity to a scene or prefab.\n");
  SAYS("  run               Runs a file of commands. It does not start the game.\n");
  CHECK(strstr(out, "  undo ") == NULL);
  for (char *line = out; line;) {
    char *end = strchr(line, '\n');
    CHECK((end ? (size_t)(end - line) : strlen(line)) <= 90);
    line = end ? end + 1 : NULL;
  }
  CHECK_INT(SPFX(folder, "help", "set"), 0);
  SAYS("Usage: spfx set <doc> <object> <key> <value>\n");
  SAYS("  value      Text, a number, a list such as \"[1, 2, 3]\", or a file's path.\n");
  SAYS("Example:\n  spfx set scenes/level1.scene.toml Lights/Torch light.range 8\n");
  CHECK_INT(SPFX(folder, "entity.add", "--help"), 0);
  SAYS("Usage: spfx entity.add <doc> <name> [parent]");
  CHECK_INT(SPFX(folder, "help", "undo"), 0);
  SAYS("It works only in the editor.");
  CHECK_INT(SPFX(folder, "help", "--markdown"), 0);
  SAYS("# Commands\n\n## check\n");
  CHECK_INT(SPFX(folder, "--version"), 0);
  SAYS("spfx 0.1.0");
  CHECK_INT(SPFX(folder, "--help"), 0);
}

TEST(cli_licenses_needs_no_project) {
  char out[1 << 16], folder[1024];
  fresh_folder("cli-licenses", folder);
  CHECK_INT(SPFX(folder, "licenses"), 0);
  SAYS("The licences of the software and the font in this program.");
}

TEST(cli_wrong_command_lines_exit_with_two) {
  char out[8192], folder[1024];
  fresh_folder("cli-wrong", folder);
  CHECK_INT(spfx(folder, (const char *const[]){NULL}, out, sizeof(out)), 2);
  SAYS("Commands:");
  CHECK_INT(SPFX(folder, "frobnicate"), 2);
  SAYS("You typed \"frobnicate\".");
  SAYS("spfx help");
  CHECK_INT(SPFX(folder, "help", "frobnicate"), 2);
  CHECK_INT(SPFX(folder, "--nope", "check"), 2);
  SAYS("no option \"--nope\"");
  CHECK_INT(SPFX(folder, "undo"), 2);
  SAYS("only in the editor");
  CHECK_INT(SPFX(folder, "id", "1", "2"), 2);
  SAYS("Usage: spfx id [count]");
}

TEST(cli_needs_a_project_where_it_matters) {
  char out[8192], folder[1024];
  fresh_folder("cli-none", folder);
  CHECK_INT(SPFX(folder, "check"), 1);
  SAYS("There is no project here.");
  CHECK_INT(SPFX(folder, "--project=missing", "check"), 1);
  CHECK_INT(SPFX(folder, "id", "3"), 0);
  CHECK_INT(strlen(out), 3 * 13);
  CHECK_INT(SPFX(folder, "new", "My Game"), 0);
  SAYS("Made the project My Game in My Game.");
  char path[1200];
  snprintf(path, sizeof(path), "%s/My Game/project.toml", folder);
  CHECK(SDL_GetPathInfo(path, NULL));
  CHECK_INT(SPFX(folder, "-C", "My Game", "check"), 0);
  SAYS("No problems found.");
}

TEST(cli_changes_are_saved_and_failures_are_not) {
  char out[8192], root[1024], path[1200], sub[1200];
  fresh_project("cli-edit", root);
  snprintf(path, sizeof(path), "%s/scenes/level1.scene.toml", root);
  snprintf(sub, sizeof(sub), "%s/scenes", root);

  // From a folder inside the project, with arguments that hold spaces, quotes and other letters.
  CHECK_INT(SPFX(sub, "entity.add", "scenes/level1.scene.toml", "Say \"\xc3\xa4\" \xf0\x9f\x8e\xae"), 0);
  SAYS("Added Say \"\xc3\xa4\"");
  char *saved = read_text(path);
  CHECK(strstr(saved, "Say \\\"\xc3\xa4\\\" \xf0\x9f\x8e\xae") != NULL);

  CHECK_INT(SPFX(root, "set", "scenes/level1.scene.toml", "Player", "light.range", "abc"), 1);
  SAYS("Error: \"abc\" is not a value.");
  CHECK_INT(SPFX(root, "set", "scenes/level1.scene.toml", "Player"), 2);
  SAYS("Usage: spfx set <doc> <object> <key> <value>");
  CHECK_INT(SPFX(root, "entity.remove", "scenes/level1.scene.toml", "Nobody"), 1);
  SAYS("There is no object \"Nobody\".");
  char *after = read_text(path);
  CHECK_STR(after, saved);
  SDL_free(after);
  SDL_free(saved);

  snprintf(sub, sizeof(sub), "%s/edits.txt", root);
  write_text(sub, "set scenes/level1.scene.toml Player name Hero\nbogus\n");
  CHECK_INT(SPFX(root, "run", "edits.txt"), 1);
  SAYS("Line 2 failed, so nothing in the file was done.");
  saved = read_text(path);
  CHECK(strstr(saved, "Hero") == NULL);
  SDL_free(saved);
  write_text(sub, "set scenes/level1.scene.toml Player name Hero\n");
  CHECK_INT(SPFX(root, "run", "edits.txt"), 0);
  saved = read_text(path);
  CHECK(strstr(saved, "name = \"Hero\"") != NULL);
  SDL_free(saved);

  // The sample's physics components are not in this version: warnings, which do not fail the check.
  CHECK_INT(SPFX(root, "check"), 0);
  SAYS("rigid_body_2d");
  SAYS("No errors, but ");
  CHECK_INT(SPFX(root, "pack", "game.spfxpack"), 0);
  snprintf(sub, sizeof(sub), "%s/game.spfxpack", root);
  CHECK(SDL_GetPathInfo(sub, NULL));
}

// What is beside spfx decides this, so the test runs a copy in a folder of its own. On Windows the command
// refuses before it looks for a player.
#ifndef _WIN32
TEST(cli_export_says_which_player_is_needed) {
  char out[8192], root[1024], folder[1100], original[1100], copy[1200], player[1200], into[1200], app[1300],
      named[1300];
  fresh_project("cli-player", root);
  snprintf(folder, sizeof(folder), "%s/../bin", root);
  CHECK(SDL_CreateDirectory(folder));
  snprintf(original, sizeof(original), "%sspfx", SDL_GetBasePath());
  snprintf(copy, sizeof(copy), "%s/spfx", folder);
  CHECK(SDL_CopyFile(original, copy));
  CHECK_INT(chmod(copy, 0755), 0);
  snprintf(into, sizeof(into), "%s/../out", root);
  snprintf(app, sizeof(app), "%s/Coin Cave.app", into);
  const char *const export[] = {"export", into, NULL};

  CHECK_INT(spfx_at_path(copy, root, export, out, sizeof(out)), 1);
  SAYS("There is no macOS player beside spfx");
  SAYS("Build the player on a Mac, then name it with player=<file>.");
  CHECK(!SDL_GetPathInfo(app, NULL));

  snprintf(player, sizeof(player), "%s/player", folder);
  write_text(player, "a program for another system");
  CHECK_INT(spfx_at_path(copy, root, export, out, sizeof(out)), 1);
  SAYS("isn't a macOS program.");
  SAYS("Build the player on a Mac, then name it with player=<file>.");
  CHECK(!SDL_GetPathInfo(app, NULL));

  // What the hint says to do works.
  write_fake_program(player);
  snprintf(named, sizeof(named), "player=%s", player);
  const char *const with_player[] = {"export", into, named, NULL};
  CHECK_INT(spfx_at_path(copy, root, with_player, out, sizeof(out)), 0);
  CHECK(SDL_GetPathInfo(app, NULL));
}
#endif
