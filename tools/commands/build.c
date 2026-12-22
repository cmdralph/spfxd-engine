// The commands about a whole project: making one, checking and building it, command files and undo.
#include "commands/cmd.h"
#include "export/licenses.h"
#include "import/cook.h"
#include "os/os.h"

#include <spfx/tools/export.h>
#include <spfx/tools/script.h>

#include <SDL3/SDL_filesystem.h>
#include <stdio.h>

static void say(spfx_call *call, const char *format, ...) SPFX_PRINTF(2, 3);
static void say(spfx_call *call, const char *format, ...) {
  va_list args;
  va_start(args, format);
  spfx_call_print(call, bas_arena_vprintf(&call->arena, format, args));
  va_end(args);
}

static bool fail(spfx_call *call, const char *hint, const char *format, ...) SPFX_PRINTF(3, 4);
static bool fail(spfx_call *call, const char *hint, const char *format, ...) {
  va_list args;
  va_start(args, format);
  const char *message = bas_arena_vprintf(&call->arena, format, args);
  va_end(args);
  return spfx_call_fail(call, message, hint);
}

static spfx_project *need_project(spfx_call *call) {
  spfx_project *project = spfx_call_project(call);
  if (!project) {
    fail(call, "Run it in a project's folder, or give --project=<folder>.", "%s needs a project.",
         call->command->name);
  }
  return project;
}

// Where a path splits into the folder it is in and its own name. Both kinds of slash count on Windows.
static const char *file_name(const char *path) {
  const char *name = path;
  for (const char *c = path; *c; c++) {
#ifdef _WIN32
    if (*c == '\\') name = c + 1;
#endif
    if (*c == '/') name = c + 1;
  }
  return name;
}

// ---- new ----

#define START_SCENE "scenes/main.scene.toml"

// Opened like any other project, so the scene is written the way every later change is.
static bool add_start_scene(spfx_call *call, const char *folder) {
  spfx_project *project = spfx_project_open(
      &(spfx_project_desc){.root = folder, .diag = call->store->context.diag, .workers = 0});
  if (!project) return false;
  spfx_store *store = spfx_project_store(project);
  spfx_id settings = spfx_project_find(project, "project.toml");
  spfx_id scene = spfx_store_new(store, "scene", START_SCENE);
  bool ok = settings.value && scene.value && spfx_doc_begin(store, "New project");
  if (ok) {
    ok =
        cmd_fill_scene(store, scene, true) && spfx_doc_set_ref(store, (spfx_at){settings, {0}}, "start_scene",
                                                               &(spfx_ref){.asset = scene}, START_SCENE);
    if (ok)
      ok = spfx_doc_commit(store) && spfx_project_save(project);
    else
      spfx_doc_cancel(store);
  }
  spfx_project_close(project);
  return ok;
}

// ---- What "new" takes back ----

// All that making a project can put into its folder, the files before the folders that hold them. The
// engine's own cache, ".spfx", comes on top.
static const char *const NEW_PATHS[] = {
    "project.toml", ".gitignore", ".gitattributes", START_SCENE, "scenes", "prefabs", "sheets",
    "materials",    "art",        "models",         "scripts",
};
#define NEW_CACHE ".spfx"

typedef struct before_new {
  bool there[BAS_COUNT(NEW_PATHS)];
  bool cache;
  const char *missing[64]; // The folder and the parents it has yet to get, the deepest first.
  int missing_count;
} before_new;

static bool is_there(const tls_os *os, const char *folder, const char *path) {
  tls_os_info info;
  // Whatever can't be looked at counts as there, so that it is never removed.
  return os->info(os->user, folder, path, &info) != TLS_OS_NOT_FOUND;
}

static void look_before(spfx_call *call, const tls_os *os, const char *folder, before_new *before) {
  *before = (before_new){.cache = is_there(os, folder, NEW_CACHE)};
  for (int i = 0; i < BAS_COUNT(NEW_PATHS); i++) before->there[i] = is_there(os, folder, NEW_PATHS[i]);
  const char *path = folder;
  while (*path && before->missing_count < BAS_COUNT(before->missing) && !SDL_GetPathInfo(path, NULL)) {
    // Trailing slashes are not part of the folder's name.
    size_t end = strlen(path);
    while (end > 1 && (path[end - 1] == '/' || path[end - 1] == '\\')) end--;
    path = bas_arena_strdup(&call->arena, (spfx_str){path, end});
    size_t length = (size_t)(file_name(path) - path);
    while (length > 1 && (path[length - 1] == '/' || path[length - 1] == '\\')) length--;
    const char *parent = bas_arena_strdup(&call->arena, (spfx_str){path, length});
    // A link that leads nowhere has no target to show, and is there all the same: it was not made here.
    tls_os_info info;
    if (os->info(os->user, *parent ? parent : ".", file_name(path), &info) == TLS_OS_OK) break;
    before->missing[before->missing_count++] = path;
    if (strcmp(parent, path) == 0) break;
    path = parent;
  }
}

static void remove_cache(spfx_call *call, const tls_os *os, const char *folder) {
  spfx_allocator a = call->commands->allocator;
  tls_os_list list;
  if (os->list(os->user, folder, NEW_CACHE, NULL, a, &list) != TLS_OS_OK) return;
  // Sorted, so going backwards empties a folder before it is removed.
  for (int i = list.count - 1; i >= 0; i--) os->remove_path(os->user, folder, list.items[i].path);
  tls_os_list_free(&list);
  os->remove_path(os->user, folder, NEW_CACHE);
}

// Removes what wasn't there before. A folder goes only once it is empty, so nobody's file goes with it.
static void take_back(spfx_call *call, const tls_os *os, const char *folder, const before_new *before) {
  for (int i = 0; i < BAS_COUNT(NEW_PATHS); i++)
    if (!before->there[i]) os->remove_path(os->user, folder, NEW_PATHS[i]);
  if (!before->cache) remove_cache(call, os, folder);
  for (int i = 0; i < before->missing_count; i++) SDL_RemovePath(before->missing[i]);
}

// What would stop a new project half made is looked for before anything is made.
static bool may_make(spfx_call *call, const tls_os *os, const char *folder) {
  // A folder that holds a project already is refused by the making itself, and so is whatever stands in the
  // way of looking.
  tls_os_info info;
  if (!is_there(os, folder, "project.toml") && os->info(os->user, folder, START_SCENE, &info) == TLS_OS_OK) {
    return fail(call, "Make the project in another folder, or move that file away first.",
                "There is already a %s in %s, so no project was made.", START_SCENE, folder);
  }
  // The start scene is saved like any change, and saving keeps its notes in the engine's own folder.
  char user[4096];
  tls_os_status status = os->user_folder(os->user, user, sizeof(user));
  if (status == TLS_OS_OK) status = os->make_folders(os->user, user, "saves");
  if (status != TLS_OS_OK) {
    return fail(call, "Set SPFX_USER_DIR to a folder you may write to, then run this again.",
                "No project was made, because the folder for the engine's own data can't be used: %s.",
                tls_os_explain(status));
  }
  return true;
}

static bool run_new(spfx_call *call) {
  const char *folder = spfx_call_string(call, "folder"), *name = spfx_call_string(call, "name");
  if (!name) {
    // Trailing slashes are not part of the folder's name.
    size_t length = strlen(folder);
    while (length > 1 && (folder[length - 1] == '/' || folder[length - 1] == '\\')) length--;
    name = file_name(bas_arena_strdup(&call->arena, (spfx_str){folder, length}));
  }
  if (!*name || strcmp(name, ".") == 0 || strcmp(name, "..") == 0 || strcmp(name, "/") == 0)
    return fail(call, "Add a name, such as: spfx new . \"My Game\"", "A new project needs a name.");
  tls_os os = tls_os_system();
  if (!may_make(call, &os, folder)) return false;
  before_new before;
  look_before(call, &os, folder, &before);
  if (!spfx_project_create(folder, name, call->store->context.diag)) {
    take_back(call, &os, folder, &before);
    return false;
  }
  if (!add_start_scene(call, folder)) {
    take_back(call, &os, folder, &before);
    return fail(call, "Put right what is reported above, then run this again.",
                "No project was made, because its start scene could not be written.");
  }
  say(call, "Made the project %s in %s.", name, folder);
  return true;
}

// ---- check, id ----

// The errors in scripts and event sheets, which the project's own check does not look for.
static size_t check_code(spfx_call *call, spfx_project *project) {
  spfx_script_env *env = spfx_project_script_env(project);
  size_t count = spfx_project_assets(project, NULL, 0), errors = 0;
  spfx_id *assets = BAS_ARENA_ARRAY(&call->arena, spfx_id, count);
  spfx_project_assets(project, assets, count);
  // Sheets first: compiling one is what gives the environment the code to type-check.
  for (size_t i = 0; env && i < count; i++) {
    spfx_asset_info info;
    if (!spfx_project_asset(project, assets[i], &info) || info.missing || strcmp(info.type, "sheet"))
      continue;
    // Finding it loads it. A file that does not parse has been reported by the project's check.
    spfx_id sheet = spfx_project_find(project, info.path);
    spfx_bytes luau = {0}, payload = {0};
    if (spfx_store_state(call->store, sheet) != SPFX_DOC_OK) {
      assets[i] = (spfx_id){0};
    } else if (!spfx_sheet_compile(env, call->store, sheet, false, &luau, &payload)) {
      assets[i] = (spfx_id){0};
      errors++;
    }
    spfx_script_free(env, luau);
    spfx_script_free(env, payload);
  }
  for (size_t i = 0; env && i < count; i++) {
    spfx_asset_info info;
    if (!spfx_project_asset(project, assets[i], &info) || info.missing ||
        (strcmp(info.type, "script") && strcmp(info.type, "sheet")))
      continue;
    errors += spfx_script_check(env, assets[i]);
  }
  return errors;
}

typedef struct cook_tally {
  int running;
  size_t failed, warnings;
} cook_tally;

static void tally(spfx_project *project, cok_result *result, void *user) {
  cook_tally *count = user;
  count->running--;
  count->failed += !result->ok;
  for (int i = 0; i < result->notes.count; i++)
    count->warnings += result->notes.items[i].severity == SPFX_WARNING;
  cok_report_notes(project, result);
  cok_result_free(result);
}

// What only cooking finds, such as a damaged picture or a field in a scene that nothing reads. The cache
// keeps the warnings, so a file cooked before still says them.
static cook_tally check_by_cooking(spfx_project *project) {
  cook_tally count = {0};
  for (int i = 0; i < project->files.count; i++) {
    const prj_file *file = project->files.items[i];
    if (!cok_exists(project, file)) continue;
    count.running++;
    if (!cok_start(project, file, &(spfx_cook_target){0}, tally, &count)) count.running--;
  }
  cok_wait(project, &count.running);
  return count;
}

static bool run_check(spfx_call *call) {
  spfx_project *project = need_project(call);
  if (!project) return false;
  size_t errors = spfx_project_check(project);
  errors += check_code(call, project);
  // Only once those are gone: cooking would say many of them a second time.
  cook_tally cooking = {0};
  if (!errors) {
    cooking = check_by_cooking(project);
    errors = cooking.failed;
  }
  if (errors) {
    return fail(call, "Each one is listed above with what to do about it.",
                errors == 1 ? "The project has %zu problem." : "The project has %zu problems.", errors);
  }
  if (cooking.warnings)
    say(call,
        cooking.warnings == 1 ? "No errors, but %zu warning, listed above."
                              : "No errors, but %zu warnings, listed above.",
        cooking.warnings);
  else
    say(call, "No problems found.");
  return true;
}

static bool run_id(spfx_call *call) {
  double count = spfx_call_number(call, "count", 1);
  if (count < 1 || count > 1000) return fail(call, NULL, "count must be from 1 to 1000.");
  for (int i = 0; i < (int)count; i++) {
    spfx_id id = spfx_store_new_id(call->store);
    if (!id.value) return false;
    char text[SPFX_ID_TEXT_SIZE];
    spfx_id_format(id, text);
    say(call, "%s", text);
  }
  return true;
}

// ---- cook, pack, export ----

static bool run_cook(spfx_call *call) {
  spfx_project *project = need_project(call);
  if (!project) return false;
  size_t cooked = 0, failed = 0;
  if (!cok_cook_all(project, &(spfx_cook_target){0}, &cooked, &failed)) {
    return fail(call, "Each one is listed above with what to do about it.",
                failed == 1 ? "%zu file could not be cooked." : "%zu files could not be cooked.", failed);
  }
  say(call, cooked == 1 ? "Cooked %zu file." : "Cooked %zu files.", cooked);
  return true;
}

static bool run_pack(spfx_call *call) {
  spfx_project *project = need_project(call);
  if (!project) return false;
  const char *file = spfx_call_string(call, "file");
  spfx_cook_target target = {.release = spfx_call_number(call, "release", 0) != 0};
  if (!spfx_project_pack(project, &target, file)) return fail(call, NULL, "No pack was written.");
  say(call, "Packed the game into %s.", file);
  return true;
}

// NTFS has no mark that says a file is a program, and an app without it never starts: macOS would refuse what
// looks like a finished export.
#ifdef _WIN32
static const bool CAN_MARK_PROGRAMS = false;
#else
static const bool CAN_MARK_PROGRAMS = true;
#endif

static bool run_export(spfx_call *call) {
  spfx_project *project = need_project(call);
  if (!project) return false;
  if (!CAN_MARK_PROGRAMS) {
    return fail(
        call, "Export on a Mac or on Linux, where it works.",
        "Windows can't mark a file as a program, so macOS wouldn't start the app. Nothing was written.");
  }
  spfx_export_desc desc = {.out_dir = spfx_call_string(call, "folder"),
                           .player = spfx_call_string(call, "player")};
  if (!spfx_export_macos(project, &desc)) return fail(call, NULL, "The game was not exported.");
  say(call, "Exported the game into %s.", desc.out_dir);
  return true;
}

// ---- run ----

// Runs one line of a command file. False ends the file and takes back what the lines before it did.
static bool run_line(spfx_call *call, const char *line, int number) {
  int argc;
  const char **argv;
  const char *why;
  if (!cmd_split(&call->arena, line, &argc, &argv, &why))
    return fail(call, NULL, "Line %d can't be read: %s.", number, why);
  if (!argc) return true;
  const spfx_command *command = spfx_commands_find(call->commands, argv[0]);
  if (command &&
      (command->run == call->command->run || (command->flags & (SPFX_COMMAND_DISK | SPFX_COMMAND_WINDOW)))) {
    return fail(call, "Run it on its own, after this file.", "Line %d: %s can't be used in a command file.",
                number, command->name);
  }
  if (cmd_run(call->commands, call->context, call->store, argc, argv)) return true;
  return fail(call, NULL, "Line %d failed, so nothing in the file was done.", number);
}

static bool run_lines(spfx_call *call, char *text) {
  int number = 0, ran = 0;
  for (char *line = text; line;) {
    char *end = strchr(line, '\n');
    if (end) *end = 0;
    number++;
    while (*line == ' ' || *line == '\t') line++;
    if (*line && *line != '#' && *line != '\r') {
      if (!run_line(call, line, number)) return false;
      ran++;
    }
    line = end ? end + 1 : NULL;
  }
  say(call, ran == 1 ? "Ran %d command." : "Ran %d commands.", ran);
  return true;
}

static bool run_file(spfx_call *call) {
  const char *path = spfx_call_string(call, "file");
  const char *name = file_name(path);
  const char *folder =
      name == path ? "." : bas_arena_strdup(&call->arena, (spfx_str){path, (size_t)(name - path)});
  spfx_allocator a = call->commands->allocator;
  tls_os os = tls_os_system();
  tls_os_data data;
  tls_os_status status = os.read_file(os.user, folder, name, CMD_MAX_FILE, a, &data);
  if (status != TLS_OS_OK) return fail(call, NULL, "%s can't be read: %s.", path, tls_os_explain(status));
  bool done = false;
  if (strlen((const char *)data.bytes) != data.size) {
    fail(call, "Give a text file with one command on each line.", "%s is not a text file.", path);
  } else {
    char *text = (char *)data.bytes;
    if (strncmp(text, "\xef\xbb\xbf", 3) == 0) text += 3;
    done = run_lines(call, text);
  }
  tls_os_data_free(a, &data);
  return done;
}

// ---- undo, redo ----

static bool undo_enabled(const spfx_call *call) {
  return spfx_doc_undo_label(call->store, call->context->focus) != NULL;
}

static bool redo_enabled(const spfx_call *call) {
  return spfx_doc_redo_label(call->store, call->context->focus) != NULL;
}

static bool run_undo(spfx_call *call) {
  spfx_id focus = call->context->focus;
  const char *label = bas_arena_strdup(&call->arena, bas_str(spfx_doc_undo_label(call->store, focus)));
  if (!spfx_doc_undo(call->store, focus)) return false;
  say(call, "Undid %s.", label);
  return true;
}

static bool run_redo(spfx_call *call) {
  spfx_id focus = call->context->focus;
  const char *label = bas_arena_strdup(&call->arena, bas_str(spfx_doc_redo_label(call->store, focus)));
  if (!spfx_doc_redo(call->store, focus)) return false;
  say(call, "Redid %s.", label);
  return true;
}

// ---- licenses ----

// A line at a time, like every result.
static void print_text(spfx_call *call, const unsigned char *text, size_t size) {
  for (const char *line = (const char *)text, *end = line + size; line < end;) {
    const char *next = memchr(line, '\n', (size_t)(end - line));
    size_t length = (size_t)((next ? next : end) - line);
    spfx_call_print(call, bas_arena_strdup(&call->arena, (spfx_str){line, length}));
    line += length + 1;
  }
}

static bool run_licenses(spfx_call *call) {
  print_text(call, exp_licenses_runtime, exp_licenses_runtime_size);
  print_text(call, exp_licenses_tools, exp_licenses_tools_size);
  return true;
}

// ---- The table ----

static const spfx_command new_command = {
    .name = "new",
    .title = "New project",
    .summary = "Creates a project with a start scene in a folder.",
    .example = "\"My Game\"",
    .params = {{"folder", SPFX_PARAM_FILE, false, "Where to make it. It is created if it isn't there."},
               {"name", SPFX_PARAM_STRING, true, "What the game is called. Left out: the folder's name."}},
    .flags = SPFX_COMMAND_DISK,
    .run = run_new,
};

static const spfx_command check_command = {
    .name = "check",
    .title = "Check project",
    .summary = "Finds damaged files, missing references and script errors.",
    .example = "",
    .run = run_check,
};

static const spfx_command id_command = {
    .name = "id",
    .title = "New ID",
    .summary = "Prints new IDs for files written by hand.",
    .example = "3",
    .params = {{"count", SPFX_PARAM_INT, true, "How many, from 1 to 1000. Left out: one."}},
    .flags = SPFX_COMMAND_HIDDEN,
    .run = run_id,
};

static const spfx_command licenses_command = {
    .name = "licenses",
    .title = "Licences",
    .summary = "Prints the licences of all that this program contains.",
    .example = "",
    .run = run_licenses,
};

static const spfx_command cook_command = {
    .name = "cook",
    .title = "Cook assets",
    .summary = "Prepares source files the way the game loads them.",
    .example = "",
    .run = run_cook,
};

static const spfx_command pack_command = {
    .name = "pack",
    .title = "Pack game",
    .summary = "Writes everything the game needs into one file.",
    .example = "game.spfxpack",
    .params = {{"file", SPFX_PARAM_FILE, false, "The pack to write."},
               {"release", SPFX_PARAM_BOOL, true, "true to leave out names only the editor needs."}},
    .flags = SPFX_COMMAND_DISK,
    .run = run_pack,
};

static const spfx_command export_command = {
    .name = "export",
    .title = "Export for macOS",
    .summary = "Makes a macOS app that runs without the engine.",
    .example = "export",
    .params = {{"folder", SPFX_PARAM_FILE, false, "The folder the app goes into."},
               {"player", SPFX_PARAM_FILE, true, "The macOS player to use. Left out: the one beside spfx."}},
    .flags = SPFX_COMMAND_DISK,
    .run = run_export,
};

static const spfx_command run_command = {
    .name = "run",
    .title = "Run command file",
    .summary = "Runs a file of commands. It does not start the game.",
    .example = "commands.txt",
    .params = {{"file", SPFX_PARAM_FILE, false,
                "One command on each line; lines starting with # are notes."}},
    .flags = SPFX_COMMAND_EDITS,
    .run = run_file,
};

static const spfx_command undo_command = {
    .name = "undo",
    .title = "Undo",
    .summary = "Takes back the last change.",
    .shortcut = "mod+z",
    .example = "",
    .flags = SPFX_COMMAND_WINDOW,
    .enabled = undo_enabled,
    .run = run_undo,
};

static const spfx_command redo_command = {
    .name = "redo",
    .title = "Redo",
    .summary = "Makes the change that was taken back again.",
    .shortcut = "mod+shift+z",
    .example = "",
    .flags = SPFX_COMMAND_WINDOW,
    .enabled = redo_enabled,
    .run = run_redo,
};

const spfx_command *const cmd_build_commands[] = {
    &new_command, &check_command, &id_command,   &cook_command,          &pack_command,     &export_command,
    &run_command, &undo_command,  &redo_command, &cmd_scene_new_command, &licenses_command,
};
const int cmd_build_command_count = BAS_COUNT(cmd_build_commands);
