// Exporting the sample project. The bundle is checked on every system with a stand-in for the player; on
// macOS the real player is exported too, judged by Apple's tool and started.
#include "../commands/project_fixture.h"

#include <spfx/tools/export.h>

#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

typedef struct rig {
  char root[1024], folder[1100], out[1200], player[1200];
  seen seen;
  spfx_project *project;
} rig;

// A fresh project with an output folder and a stand-in player. edit changes project.toml before it is opened.
static void rig_start(rig *r, const char *name, const char *find, const char *replace) {
  memset(r, 0, sizeof(*r));
  fresh_project(name, r->root);
  snprintf(r->folder, sizeof(r->folder), "%s/..", r->root);
  snprintf(r->out, sizeof(r->out), "%s/my out \xc3\xa4", r->folder);
  snprintf(r->player, sizeof(r->player), "%s/player", r->folder);
  write_fake_program(r->player);
  if (find) {
    char path[1200];
    snprintf(path, sizeof(path), "%s/project.toml", r->root);
    char *text = read_text(path), *found = strstr(text, find), *edited = NULL;
    CHECK(found != NULL);
    if (found) {
      SDL_asprintf(&edited, "%.*s%s%s", (int)(found - text), text, replace, found + strlen(find));
      write_text(path, edited);
      SDL_free(edited);
    }
    SDL_free(text);
  }
  r->project = open_project(r->root, &r->seen);
  CHECK(r->project != NULL);
}

static bool export_with(rig *r, const char *player) {
  seen_clear(&r->seen);
  return spfx_export_macos(r->project, &(spfx_export_desc){.out_dir = r->out, .player = player});
}

static bool export_done(rig *r) {
  bool done = export_with(r, r->player);
  if (!done) fprintf(stderr, "[%s] %s", r->seen.codes, r->seen.text);
  return done;
}

// Whether a path below the output folder exists.
static bool exists(const rig *r, const char *path) {
  char full[2048];
  snprintf(full, sizeof(full), "%s/%s", r->out, path);
  return SDL_GetPathInfo(full, NULL);
}

static char *out_text(const rig *r, const char *path) {
  char full[2048];
  snprintf(full, sizeof(full), "%s/%s", r->out, path);
  return read_text(full);
}

// What stands directly in the output folder, such as "Coin Cave.app": nothing else may be left behind.
static int entries(const rig *r) {
  int count = 0, top = 0;
  char **files = SDL_GlobDirectory(r->out, NULL, 0, &count);
  for (int i = 0; i < count; i++) top += strchr(files[i], '/') == NULL;
  SDL_free(files);
  return top;
}

static void rig_stop(rig *r) {
  spfx_project_close(r->project);
}

TEST(export_writes_the_whole_bundle) {
  rig r;
  rig_start(&r, "export-bundle", NULL, NULL);
  CHECK(export_done(&r));
  CHECK_INT(entries(&r), 1);
  CHECK(exists(&r, "Coin Cave.app/Contents/Info.plist"));
  CHECK(exists(&r, "Coin Cave.app/Contents/MacOS/Coin Cave"));
  CHECK(exists(&r, "Coin Cave.app/Contents/Resources/game.spfxpack"));
  CHECK(exists(&r, "Coin Cave.app/Contents/_CodeSignature/CodeResources"));
  char *plist = out_text(&r, "Coin Cave.app/Contents/Info.plist");
  CHECK(strstr(plist, "<string>com.example.coincave</string>") != NULL);
  CHECK(strstr(plist, "<string>Coin Cave</string>") != NULL);
  SDL_free(plist);
#ifndef _WIN32
  char program[2048];
  snprintf(program, sizeof(program), "%s/Coin Cave.app/Contents/MacOS/Coin Cave", r.out);
  struct stat info;
  CHECK_INT(stat(program, &info), 0);
  CHECK_INT(info.st_mode & 0777, 0755);
#endif
  rig_stop(&r);
}

TEST(export_replaces_an_earlier_one_of_the_same_game) {
  rig r;
  rig_start(&r, "export-again", NULL, NULL);
  CHECK(export_done(&r));
  // A file that the new app doesn't have goes with the old one.
  char path[2048];
  snprintf(path, sizeof(path), "%s/Coin Cave.app/Contents/Resources/old.txt", r.out);
  write_text(path, "old");
  CHECK(export_done(&r));
  CHECK_INT(entries(&r), 1);
  CHECK(!exists(&r, "Coin Cave.app/Contents/Resources/old.txt"));
  CHECK(exists(&r, "Coin Cave.app/Contents/Resources/game.spfxpack"));
  rig_stop(&r);
}

TEST(export_that_fails_leaves_the_earlier_app_alone) {
  rig r;
  rig_start(&r, "export-fails", NULL, NULL);
  CHECK(export_done(&r));
  char *before = out_text(&r, "Coin Cave.app/Contents/_CodeSignature/CodeResources");
  char path[2048];
  snprintf(path, sizeof(path), "%s/Coin Cave.app/Contents/Resources/kept.txt", r.out);
  write_text(path, "kept");

  char text_player[1300];
  snprintf(text_player, sizeof(text_player), "%s/text", r.folder);
  write_text(text_player, "this is no program");
  CHECK(!export_with(&r, text_player));
  CHECK(r.seen.errors > 0);
  CHECK(strstr(r.seen.text, "The game was not") == NULL); // That is the command's line, not the export's.
  snprintf(text_player, sizeof(text_player), "%s/missing", r.folder);
  CHECK(!export_with(&r, text_player));
  CHECK(strstr(r.seen.codes, "export.player") != NULL);

  CHECK_INT(entries(&r), 1);
  CHECK(exists(&r, "Coin Cave.app/Contents/Resources/kept.txt"));
  char *after = out_text(&r, "Coin Cave.app/Contents/_CodeSignature/CodeResources");
  CHECK_STR(after, before);
  SDL_free(after);
  SDL_free(before);
  rig_stop(&r);
}

TEST(export_never_replaces_what_it_did_not_make) {
  rig r;
  rig_start(&r, "export-in-the-way", NULL, NULL);
  char path[2048];
  snprintf(path, sizeof(path), "%s/Coin Cave.app", r.out);
  CHECK(SDL_CreateDirectory(path));
  snprintf(path, sizeof(path), "%s/Coin Cave.app/notes.txt", r.out);
  write_text(path, "mine");
  CHECK(!export_with(&r, r.player));
  CHECK(strstr(r.seen.codes, "export.in-the-way") != NULL);
  CHECK_INT(entries(&r), 1);
  char *kept = out_text(&r, "Coin Cave.app/notes.txt");
  CHECK_STR(kept, "mine");
  SDL_free(kept);

  // Another game's app with the same name, and then a plain file.
  snprintf(path, sizeof(path), "%s/Coin Cave.app/Contents", r.out);
  CHECK(SDL_CreateDirectory(path));
  snprintf(path, sizeof(path), "%s/Coin Cave.app/Contents/Info.plist", r.out);
  write_text(path, "<key>CFBundleIdentifier</key>\n\t<string>com.other.game</string>");
  CHECK(!export_with(&r, r.player));
  CHECK(exists(&r, "Coin Cave.app/notes.txt"));
  snprintf(path, sizeof(path), "%s/Coin Cave.app", r.out);
  remove_tree(path);
  write_text(path, "a file");
  CHECK(!export_with(&r, r.player));
  CHECK_INT(entries(&r), 1);
  rig_stop(&r);
}

#ifndef _WIN32
TEST(export_follows_no_link_out_of_the_folder) {
  rig r;
  rig_start(&r, "export-link", NULL, NULL);
  char target[1300], link[2048], inside[1400];
  snprintf(target, sizeof(target), "%s/elsewhere", r.folder);
  snprintf(inside, sizeof(inside), "%s/precious.txt", target);
  CHECK(SDL_CreateDirectory(target));
  write_text(inside, "precious");
  CHECK(SDL_CreateDirectory(r.out));
  snprintf(link, sizeof(link), "%s/Coin Cave.app", r.out);
  CHECK_INT(symlink(target, link), 0);
  CHECK(!export_with(&r, r.player));
  char *kept = read_text(inside);
  CHECK_STR(kept, "precious");
  SDL_free(kept);
  CHECK_INT(entries(&r), 1);

  // A link inside an earlier export is removed with it, and what it points at stays.
  CHECK_INT(unlink(link), 0);
  CHECK(export_done(&r));
  snprintf(link, sizeof(link), "%s/Coin Cave.app/Contents/Resources/out", r.out);
  CHECK_INT(symlink(target, link), 0);
  CHECK(export_done(&r));
  CHECK(!exists(&r, "Coin Cave.app/Contents/Resources/out"));
  kept = read_text(inside);
  CHECK_STR(kept, "precious");
  SDL_free(kept);
  CHECK_INT(entries(&r), 1);
  rig_stop(&r);
}
#endif

#define AWKWARD "Tom's \"\xc3\x9c\" \xf0\x9f\x8e\xae: a/b & <c>."

TEST(export_takes_any_name) {
  rig r;
  rig_start(&r, "export-name", "name = \"Coin Cave\"",
            "name = \"Tom's \\\"\xc3\x9c\\\" \xf0\x9f\x8e\xae: a/b & <c>.\"");
  CHECK(export_done(&r));
#define AS_FILE "Tom's '\xc3\x9c' \xf0\x9f\x8e\xae- a-b & (c)"
  // The program is named plainly once the name leaves ASCII.
  CHECK(exists(&r, AS_FILE ".app/Contents/MacOS/game"));
  char *plist = out_text(&r, AS_FILE ".app/Contents/Info.plist");
  CHECK(strstr(plist, "<string>Tom&apos;s &quot;\xc3\x9c&quot; \xf0\x9f\x8e\xae: a/b &amp; "
                      "&lt;c&gt;.</string>") != NULL);
  SDL_free(plist);
  rig_stop(&r);
}

TEST(export_checks_the_identifier) {
  rig r;
  rig_start(&r, "export-bad-id", "com.example.coincave", "com.example coin cave");
  CHECK(!export_with(&r, r.player));
  CHECK(strstr(r.seen.codes, "export.identifier") != NULL);
  CHECK(!exists(&r, "Coin Cave.app"));
  rig_stop(&r);
  // Without one, the project's ID makes an identifier of its own.
  rig_start(&r, "export-no-id", "export.macos.bundle_id = \"com.example.coincave\"\n", "");
  CHECK(export_done(&r));
  char *plist = out_text(&r, "Coin Cave.app/Contents/Info.plist");
  CHECK(strstr(plist, "<string>spfxd.game.59s346q3d25v</string>") != NULL);
  SDL_free(plist);
  rig_stop(&r);
}

TEST(export_reports_a_folder_it_cannot_use) {
  rig r;
  rig_start(&r, "export-no-folder", NULL, NULL);
  write_text(r.out, "a file where the folder should be");
  CHECK(!export_with(&r, r.player));
  CHECK(strstr(r.seen.codes, "export.write") != NULL);
  r.out[0] = 0;
  CHECK(!export_with(&r, r.player));
  CHECK(!spfx_export_macos(NULL, NULL));
  rig_stop(&r);
}

#ifdef __APPLE__
// Runs a program, showing what it printed. A program that printed an error counts as failed even if it says
// it did not: the player draws an empty picture when its scene will not load.
static int command(const char *const *args) {
  SDL_PropertiesID properties = SDL_CreateProperties();
  SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)(uintptr_t)args);
  SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
  SDL_SetBooleanProperty(properties, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
  SDL_Process *process = SDL_CreateProcessWithProperties(properties);
  SDL_DestroyProperties(properties);
  if (!process) return -1;
  int status = -1;
  char *printed = SDL_ReadProcess(process, NULL, &status);
  if (printed && *printed) fputs(printed, stderr);
  if (printed && strstr(printed, "Error:")) status = -1;
  SDL_free(printed);
  SDL_DestroyProcess(process);
  return status;
}

// The player beside the test program, exported, verified and started for a few ticks without a window on
// screen. Accented and unusual names have their own trouble with signatures.
TEST(export_passes_codesign_and_starts) {
  static const struct {
    const char *setting, *app, *program;
  } NAMES[] = {{"name = \"Coin Cave\"", "Coin Cave", "Coin Cave"},
               {"name = \"Tom's M\xc3\xbcnze \xf0\x9f\x8e\xae (2)\"",
                "Tom's M\xc3\xbcnze \xf0\x9f\x8e\xae (2)", "game"}};
  for (size_t i = 0; i < sizeof(NAMES) / sizeof(NAMES[0]); i++) {
    rig r;
    rig_start(&r, "export-real", "name = \"Coin Cave\"", NAMES[i].setting);
    CHECK(export_with(&r, NULL));
    if (r.seen.errors) fprintf(stderr, "%s", r.seen.text);
    char app[2048], program[2100], plist[2100], capture[1300], wanted[1400];
    snprintf(app, sizeof(app), "%s/%s.app", r.out, NAMES[i].app);
    snprintf(program, sizeof(program), "%s/Contents/MacOS/%s", app, NAMES[i].program);
    snprintf(plist, sizeof(plist), "%s/Contents/Info.plist", app);
    CHECK_INT(
        command((const char *const[]){"/usr/bin/codesign", "--verify", "--deep", "--strict", app, NULL}), 0);
    CHECK_INT(command((const char *const[]){"/usr/bin/plutil", "-lint", "-s", plist, NULL}), 0);
    snprintf(capture, sizeof(capture), "%s/picture.bmp", r.folder);
    snprintf(wanted, sizeof(wanted), "--capture=%s", capture);
    CHECK_INT(command((const char *const[]){program, wanted, "--ticks=3", NULL}), 0);
    CHECK(SDL_GetPathInfo(capture, NULL));
    rig_stop(&r);
  }
}
#endif
