// Exporting the sample project. The bundle is checked on every system with a stand-in for the player; on
// macOS the real player is exported too, judged by Apple's tool and started.
#include "../commands/project_fixture.h"
#include "os/os.h"

#include <spfx/tools/command.h>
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

static SDL_EnumerationResult SDLCALL count_entry(void *count, const char *folder, const char *name) {
  (void)folder, (void)name;
  ++*(int *)count;
  return SDL_ENUM_CONTINUE;
}

// What stands directly in the output folder, such as "Coin Cave.app": nothing else may be left behind. Listed
// one folder deep, because the names of a deeper listing are joined with either slash, by system.
static int entries(const rig *r) {
  int count = 0;
  SDL_EnumerateDirectory(r->out, count_entry, &count);
  return count;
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

// Characters that no file name may hold can come along when a name is pasted: the file goes without them.
TEST(export_leaves_out_of_the_file_name_what_no_name_may_hold) {
  rig r;
  // U+0085 and U+009F are control characters; U+FFFE, U+FDD0 and U+10FFFF are no characters at all.
  rig_start(&r, "export-odd-name", "name = \"Coin Cave\"",
            "name = \"Co\xc2\x85in\xc2\x9f\xef\xbf\xbe \xef\xb7\x90""Ca\xf4\x8f\xbf\xbfve\"");
  CHECK(export_done(&r));
  CHECK(exists(&r, "Coin Cave.app/Contents/MacOS/Coin Cave"));
  rig_stop(&r);
}

// What the system still refuses is the name's doing, and the hint has to say so. U+0378 stands for nothing yet,
// which some file systems refuse.
TEST(export_blames_the_name_for_a_name_the_disk_refuses) {
  rig r;
  rig_start(&r, "export-refused-name", "name = \"Coin Cave\"", "name = \"Coin \xcd\xb8\"");
  if (!export_with(&r, r.player)) {
    CHECK(strstr(r.seen.text, "name in project.toml") != NULL);
    CHECK(strstr(r.seen.text, "space left on the disk") == NULL);
  }
  rig_stop(&r);
}

typedef struct spelled {
  const char *name;
  int exact, all;
} spelled;

static SDL_EnumerationResult SDLCALL find_spelling(void *user, const char *folder, const char *name) {
  (void)folder;
  spelled *found = user;
  found->all++;
  found->exact += strcmp(name, found->name) == 0;
  return SDL_ENUM_CONTINUE;
}

// A disk that ignores letter case keeps the spelling an entry has, unless the export sees to it.
TEST(export_spells_the_app_as_the_game_is_now_called) {
  rig r;
  rig_start(&r, "export-respelled", "name = \"Coin Cave\"", "name = \"coin cave \xc3\xa4\"");
  CHECK(export_done(&r));
  spfx_project_close(r.project);
  char path[1200];
  snprintf(path, sizeof(path), "%s/project.toml", r.root);
  char *text = read_text(path), *name = strstr(text, "coin cave");
  CHECK(name != NULL);
  if (name) {
    memcpy(name, "Coin Cave", 9);
    write_text(path, text);
  }
  SDL_free(text);
  r.project = open_project(r.root, &r.seen);
  CHECK(export_done(&r));
  spelled found = {"Coin Cave \xc3\xa4.app", 0, 0};
  CHECK(SDL_EnumerateDirectory(r.out, find_spelling, &found));
  CHECK_INT(found.exact, 1);
  // Where letter case tells files apart, the earlier app is another one and stays.
  snprintf(path, sizeof(path), "%s/coin cave \xc3\xa4.app", r.out);
  tls_os_info first, second;
  tls_os os = tls_os_system();
  CHECK_INT(os.info(os.user, r.out, "coin cave \xc3\xa4.app", &first) == TLS_OS_OK &&
                    os.info(os.user, r.out, "Coin Cave \xc3\xa4.app", &second) == TLS_OS_OK &&
                    first.file != second.file
                ? 2
                : 1,
            found.all);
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

// Runs a program and keeps what it printed, which is also shown.
static int program_run(const char *const *args, char *out, size_t size) {
  SDL_PropertiesID properties = SDL_CreateProperties();
  SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)(uintptr_t)args);
  SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
  SDL_SetBooleanProperty(properties, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
  SDL_Process *process = SDL_CreateProcessWithProperties(properties);
  SDL_DestroyProperties(properties);
  out[0] = 0;
  if (!process) return -1;
  int status = -1;
  char *printed = SDL_ReadProcess(process, NULL, &status);
  if (printed) snprintf(out, size, "%s", printed);
  if (printed && *printed) fputs(printed, stderr);
  SDL_free(printed);
  SDL_DestroyProcess(process);
  return status;
}

// The player in the app is other people's work too, so their licences go inside it, sealed like the rest.
TEST(export_carries_the_licences_of_what_the_game_contains) {
  rig r;
  rig_start(&r, "export-licences", NULL, NULL);
  CHECK(export_done(&r));
  char path[2048];
  snprintf(path, sizeof(path), "%s/Coin Cave.app/Contents/Resources/Licenses.txt", r.out);
  char *text = read_text(path);
  // Each dependency that ships: its heading, and a line out of its own licence.
  static const char *const HOLDS[][2] = {
      {"\nSPFXD Engine (MIT)\n", "MIT License"},
      {"\nsdl ", "Sam Lantinga"},
      {"\nsdl ", "Signal 11 Software"}, // Parts of a dependency that come from others.
      {"\nsdl ", "Adrien Descamps"},
      {"\nharfbuzz ", "Copyright (c) Microsoft Corporation."},
      {"\nluau ", "Roblox Corporation"},
      {"\nluau ", "Lua.org, PUC-Rio"},
      {"\nfreetype ", "The FreeType Project LICENSE"},
      {"\nharfbuzz ", "HarfBuzz is licensed under the so-called \"Old MIT\" license."},
      {"\nsheenbidi ", "This product includes software developed by Muhammad Tayyab Akram."},
      {"\nlibunibreak ", "Wu Yongwei"},
      {"\nRoboto, the built-in font (Apache-2.0)\n", "TERMS AND CONDITIONS FOR USE"},
  };
  for (size_t i = 0; i < sizeof(HOLDS) / sizeof(HOLDS[0]); i++)
    for (int part = 0; part < 2; part++)
      if (!strstr(text, HOLDS[i][part])) test_fail(__FILE__, __LINE__, "\"%s\" is missing", HOLDS[i][part]);
  // What only the tools are made with stays out.
  static const char *const NOT[] = {"\ntomlc17 ", "\nwuffs ", "\ncgltf ",         "\nspirv-cross ",
                                    "\nslang ",   "CK Tan",   "Johannes Kuhlmann"};
  for (size_t i = 0; i < sizeof(NOT) / sizeof(NOT[0]); i++)
    if (strstr(text, NOT[i])) test_fail(__FILE__, __LINE__, "\"%s\" is not part of a game", NOT[i]);
  CHECK(!strchr(text, '\r'));
  SDL_free(text);
  snprintf(path, sizeof(path), "%s/Coin Cave.app/Contents/_CodeSignature/CodeResources", r.out);
  char *sealed = read_text(path);
  CHECK(strstr(sealed, "Resources/Licenses.txt") != NULL);
  SDL_free(sealed);
  rig_stop(&r);
}

// Runs the part of the build that puts the licences together, on a list of the test's own. What it printed
// comes back on one line, however CMake laid it out.
static int compose(const char *script, char *out, size_t size) {
  int status = program_run((const char *const[]){"cmake", "-P", script, NULL}, out, size);
  size_t kept = 0;
  for (size_t i = 0; out[i]; i++) {
    bool blank = out[i] == ' ' || out[i] == '\n' || out[i] == '\r';
    if (!blank)
      out[kept++] = out[i];
    else if (kept && out[kept - 1] != ' ')
      out[kept++] = ' ';
  }
  out[kept] = 0;
  return status;
}

TEST(export_licences_stop_the_build_when_a_listed_file_is_not_there) {
  char root[1024], path[2048], script[1100], source[1024], out[4096];
  fresh_folder("licence-list", root);
  char *current = SDL_GetCurrentDirectory(); // The tests run in the source folder.
  snprintf(source, sizeof(source), "%s", current);
  SDL_free(current);
  for (char *c = source; *c; c++)
    if (*c == '\\') *c = '/';
  snprintf(path, sizeof(path), "%s/one/docs", root);
  CHECK(SDL_CreateDirectory(path));
  snprintf(path, sizeof(path), "%s/deps.json", root);
  write_text(path, "{\"packages\": [{\"name\": \"one\", \"version\": \"1.0\", \"license\": \"MIT\", "
                   "\"ships\": \"runtime\", \"license_files\": [\"LICENSE\", \"docs/TERMS\"]}]}");
  // Characters that CMake reads as its own must come through as they are.
  snprintf(path, sizeof(path), "%s/one/LICENSE", root);
  write_text(path, "a;b @c@ ${d} [e \\f\r\n");
  snprintf(path, sizeof(path), "%s/one/docs/TERMS", root);
  write_text(path, "the second file");
  snprintf(script, sizeof(script), "%s/compose.cmake", root);
  char *written = NULL;
  SDL_asprintf(&written,
               // Without a version, an older CMake reads variables by the rules of CMake 2.
               "cmake_minimum_required(VERSION 3.25)\n"
               "include(\"%s/cmake/SpfxLicenses.cmake\")\nset(SPFX_LICENSE_FOLDER_one \"%s/one\")\n"
               "spfx_license_sections(\"%s/deps.json\" runtime text)\n"
               "file(CONFIGURE OUTPUT \"%s/out.txt\" CONTENT \"@text@\" @ONLY NEWLINE_STYLE UNIX)\n",
               source, root, root, root);
  write_text(script, written);
  SDL_free(written);

  CHECK_INT(compose(script, out, sizeof(out)), 0);
  snprintf(path, sizeof(path), "%s/out.txt", root);
  char *text = read_text(path);
  CHECK(strstr(text, "\none 1.0 (MIT)\n") != NULL);
  CHECK(strstr(text, "a;b @c@ ${d} [e \\f\n") != NULL);
  CHECK(strstr(text, "the second file\n") != NULL);
  SDL_free(text);

  // A notice that stands inside a source file: only the comment that holds it is taken.
  snprintf(path, sizeof(path), "%s/one/code.h", root);
  write_text(path, "/* first */\nint a;\n/*\n * Copyright (c) Somebody Else\n * Keep this; please.\n */\nint b;\n");
  snprintf(path, sizeof(path), "%s/deps.json", root);
  char *list = read_text(path), *files = list ? strstr(list, "\"LICENSE\"") : NULL, *with = NULL;
  CHECK(files != NULL);
  SDL_asprintf(&with, "%.*s\"code.h#Copyright (c) Somebody Else\", %s", (int)(files - list), list, files);
  write_text(path, with);
  CHECK_INT(compose(script, out, sizeof(out)), 0);
  snprintf(path, sizeof(path), "%s/out.txt", root);
  text = read_text(path);
  CHECK(strstr(text, "Keep this; please.") != NULL);
  CHECK(!strstr(text, "int a;") && !strstr(text, "int b;") && !strstr(text, "first"));
  SDL_free(text);
  // Words that are in no comment stop the build, as a missing file does.
  snprintf(path, sizeof(path), "%s/one/code.h", root);
  write_text(path, "/* first */\nCopyright (c) Somebody Else\n");
  CHECK(compose(script, out, sizeof(out)) != 0);
  CHECK(strstr(out, "no comment of code.h holds \"Copyright (c) Somebody Else\"") != NULL);
  snprintf(path, sizeof(path), "%s/deps.json", root);
  write_text(path, list);
  SDL_free(list);
  SDL_free(with);

  snprintf(path, sizeof(path), "%s/one/docs/TERMS", root);
  CHECK(SDL_RemovePath(path));
  CHECK(compose(script, out, sizeof(out)) != 0);
  CHECK(
      strstr(out, "deps/deps.json lists docs/TERMS as a licence of one, but its package has no such file.") !=
      NULL);
}

// Only a Mac builds a macOS player. Elsewhere what stands beside the program is a Linux one, or on Windows
// nothing of that name.
#ifdef __APPLE__
static const bool MAC_PLAYER_BESIDE = true;
#else
static const bool MAC_PLAYER_BESIDE = false;
#endif

TEST(export_without_a_named_player_needs_a_mac_one_beside_it) {
  rig r;
  rig_start(&r, "export-beside", NULL, NULL);
  CHECK(export_with(&r, NULL) == MAC_PLAYER_BESIDE);
  if (!MAC_PLAYER_BESIDE) {
    CHECK(strstr(r.seen.codes, "export.player") != NULL);
    CHECK(strstr(r.seen.text, "There is no macOS player beside spfx") != NULL);
    CHECK(strstr(r.seen.text, "Build the player on a Mac, then name it with player=<file>.") != NULL);
  }
  CHECK(exists(&r, "Coin Cave.app") == MAC_PLAYER_BESIDE);
  rig_stop(&r);
}

// The player is run on every system, without a window: it refuses the option before it needs one.
TEST(export_player_writes_plain_line_ends) {
  char program[1100], out[4096];
  snprintf(program, sizeof(program), "%splayer", SDL_GetBasePath());
  CHECK_INT(program_run((const char *const[]){program, "--ticks=3", NULL}, out, sizeof(out)), 1);
  CHECK(strstr(out, "--ticks") != NULL);
  CHECK(strchr(out, '\n') != NULL);
  CHECK(!strchr(out, '\r'));
}

#ifdef __APPLE__
// A program that printed an error counts as failed even if it says it did not: the player draws an empty
// picture when its scene will not load.
static int command(const char *const *args) {
  char out[8192];
  int status = program_run(args, out, sizeof(out));
  return strstr(out, "Error:") ? -1 : status;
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
// The colour at a point of the first scene's picture, given in metres from the middle of a 10 m high view.
static bool colour_at(SDL_Surface *picture, float x, float y, Uint8 out[3]) {
  float per_metre = picture ? (float)picture->h / 10.0f : 0;
  return picture &&
         SDL_ReadSurfacePixel(picture, picture->w / 2 + (int)(x * per_metre),
                              picture->h / 2 - (int)(y * per_metre), &out[0], &out[1], &out[2], NULL);
}

// The square stands on the ground under the sky, and is the one warm thing.
static void shows_the_first_scene(const char *path) {
  SDL_Surface *picture = SDL_LoadBMP(path);
  Uint8 sky[3] = {0}, square[3] = {0}, ground[3] = {0};
  CHECK(colour_at(picture, -4.0f, 1.0f, sky));
  CHECK(colour_at(picture, 0.0f, -1.0f, square));
  CHECK(colour_at(picture, -4.0f, -3.0f, ground));
  CHECK(square[0] > square[1] && square[1] > square[2]);
  CHECK(sky[2] > sky[0] && ground[2] > ground[0]);
  CHECK(ground[2] > sky[2]);
  SDL_DestroySurface(picture);
}

// A new project works as it is, with no file written by hand: new, check, pack, export, play.
TEST(export_of_a_new_project_runs) {
  char folder[1024], root[1100], user[1100], line[2600], app[1400], program[1500], pack[1500];
  fresh_folder("export-new", folder);
  snprintf(user, sizeof(user), "%s/user", folder);
  SDL_setenv_unsafe("SPFX_USER_DIR", user, 1);
  snprintf(root, sizeof(root), "%s/Fresh", folder);
  seen s = {0};
  spfx_store *store = spfx_store_create(&(spfx_store_desc){.diag = {seen_diag, &s}});
  spfx_commands *commands = spfx_commands_create((spfx_allocator){0});
  spfx_command_context context = {.store = store, .print = seen_line, .print_user = &s};
  snprintf(line, sizeof(line), "new \"%s\"", root);
  CHECK(spfx_command_run(commands, &context, line));

  spfx_project *project = open_project(root, &s);
  CHECK(project != NULL);
  context = (spfx_command_context){.project = project, .print = seen_line, .print_user = &s};
  CHECK(spfx_command_run(commands, &context, "check"));
  snprintf(line, sizeof(line), "pack \"%s/fresh.spfxpack\"", folder);
  CHECK(spfx_command_run(commands, &context, line));
  snprintf(line, sizeof(line), "export \"%s\"", folder);
  CHECK(spfx_command_run(commands, &context, line));
  if (s.errors) fprintf(stderr, "%s", s.text);
  CHECK_INT(s.errors, 0);
  spfx_project_close(project);
  spfx_commands_destroy(commands);
  spfx_store_destroy(store);

  snprintf(app, sizeof(app), "%s/Fresh.app", folder);
  snprintf(program, sizeof(program), "%s/Contents/MacOS/Fresh", app);
  CHECK_INT(command((const char *const[]){"/usr/bin/codesign", "--verify", "--deep", "--strict", app, NULL}),
            0);
  char capture[1100], wanted[1200], out[8192];
  snprintf(capture, sizeof(capture), "%s/picture.bmp", folder);
  snprintf(wanted, sizeof(wanted), "--capture=%s", capture);
  const char *const play[] = {program, wanted, "--ticks=3", NULL};
  CHECK_INT(command(play), 0);
  shows_the_first_scene(capture);

  // Without its pack it says which file it wanted and where, and does not start.
  snprintf(pack, sizeof(pack), "%s/Contents/Resources/game.spfxpack", app);
  CHECK(SDL_RemovePath(pack));
  CHECK(SDL_RemovePath(capture));
  CHECK_INT(program_run(play, out, sizeof(out)), 1);
  CHECK(strstr(out, "there is no file \"game.spfxpack\" in the folder ") != NULL);
  CHECK(strstr(out, "Fresh.app/Contents/Resources") != NULL);
  CHECK(!SDL_GetPathInfo(capture, NULL));
}
#endif
