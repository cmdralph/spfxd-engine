// The registry as a whole, every command's example, and the commands about a whole project.
#include "rig.h"

#include "project/project.h"

#ifdef _WIN32
#include <direct.h>
#define change_folder  _chdir
#define current_folder _getcwd
#else
#include <sys/stat.h>
#include <unistd.h>
#define change_folder  chdir
#define current_folder getcwd
#endif

// The export command refuses where the program in the app could not be marked as one.
#ifdef _WIN32
static const bool CAN_MARK_PROGRAMS = false;
#else
static const bool CAN_MARK_PROGRAMS = true;
#endif
#define REFUSAL "Windows can't mark a file as a program, so macOS wouldn't start the app."

// Where the rig's folder is: commands that write files are given paths from the working folder.
static void folder_of(const rig *r, char out[1024]) {
  snprintf(out, 1024, "%s", r->root);
  *strrchr(out, '/') = 0;
}

// The example of every command does what it says, and whatever changes documents can be taken back to the
// byte and made again.
TEST(command_every_example_runs_and_undoes) {
  spfx_commands *all = spfx_commands_create((spfx_allocator){0});
  size_t count = spfx_commands_count(all);
  CHECK_INT(count, 19);
  for (size_t i = 0; i < count; i++) {
    const spfx_command *command = spfx_commands_at(all, i);
    rig r;
    rig_start(&r, "examples");
    char folder[1024], path[1100], line[1200], home[1024];
    folder_of(&r, folder);
    snprintf(path, sizeof(path), "%s/commands.txt", folder);
    write_text(path, "entity.add scenes/level1.scene.toml Flag\n");
    snprintf(path, sizeof(path), "%s/player", folder);
    write_fake_program(path);
    CHECK(current_folder(home, sizeof(home)) != NULL);
    CHECK_INT(change_folder(folder), 0);

    bool edits = command->flags & SPFX_COMMAND_EDITS;
    if (command->flags & SPFX_COMMAND_WINDOW) {
      CHECK(run(&r, "entity.add scenes/level1.scene.toml Flag"));
      if (strcmp(command->name, "redo") == 0) CHECK(run(&r, "undo"));
      r.context.focus = r.scene;
    }
    char *before = text_of(&r, r.scene);
    // The player beside this test program is checked by the export tests; here any program will do.
    snprintf(line, sizeof(line), "%s %s%s", command->name, command->example,
             strcmp(command->name, "export") == 0 ? " player=player" : "");
    if (!CAN_MARK_PROGRAMS && strcmp(command->name, "export") == 0) {
      CHECK(!run(&r, line));
      CHECK(strstr(r.seen.text, REFUSAL) != NULL);
    } else if (!run(&r, line)) {
      test_fail(__FILE__, __LINE__, "\"%s\" failed: [%s] %s", line, r.seen.codes, r.seen.text);
    }
    // It changes no scene there was, so it has a test of its own.
    if (edits && strcmp(command->name, "scene.new") != 0) {
      char *after = text_of(&r, r.scene);
      CHECK(strcmp(after, before) != 0);
      r.context.focus = r.scene;
      CHECK(run(&r, "undo"));
      char *undone = text_of(&r, r.scene);
      CHECK_STR(undone, before);
      CHECK(run(&r, "redo"));
      char *redone = text_of(&r, r.scene);
      CHECK_STR(redone, after);
      SDL_free(after);
      SDL_free(undone);
      SDL_free(redone);
    }
    SDL_free(before);
    CHECK_INT(change_folder(home), 0);
    rig_stop(&r);
  }
  spfx_commands_destroy(all);
}

// The document a command made, which is no file until it is saved.
static spfx_id document_at(rig *r, const char *path) {
  spfx_id ids[64];
  size_t count = spfx_store_documents(r->store, ids, 64);
  for (size_t i = 0; i < count && i < 64; i++)
    if (strcmp(spfx_store_path(r->store, ids[i]), path) == 0) return ids[i];
  return (spfx_id){0};
}

TEST(command_scene_new_adds_a_filled_scene) {
  rig r;
  rig_start(&r, "scene-new");
  CHECK(run(&r, "scene.new scenes\\level2.scene.toml"));
  spfx_id scene = document_at(&r, "scenes/level2.scene.toml");
  CHECK(scene.value != 0);
  if (!scene.value) return;
  char *made = text_of(&r, scene);
  CHECK(strstr(made, "name = \"Camera\"") != NULL);
  CHECK(strstr(made, "camera.projection = \"orthographic\"") != NULL);
  CHECK(strstr(made, "camera.background = \"#3e4a61\"") != NULL);
  // Only a new project's first scene has things in it.
  CHECK(strstr(made, "sprite.") == NULL);
  r.context.focus = scene;
  CHECK(run(&r, "undo"));
  char *undone = text_of(&r, scene);
  CHECK(strstr(undone, "[entity.") == NULL);
  CHECK(run(&r, "redo"));
  char *redone = text_of(&r, scene);
  CHECK_STR(redone, made);
  SDL_free(made);
  SDL_free(undone);
  SDL_free(redone);
  CHECK(spfx_project_save(r.project));
  CHECK(spfx_project_find(r.project, "scenes/level2.scene.toml").value == scene.value);
  rig_stop(&r);
}

TEST(command_scene_new_refuses_a_bad_or_taken_path) {
  rig r;
  rig_start(&r, "scene-new-refused");
  static const char *const LINES[][2] = {
      {"scene.new scenes/level1.scene.toml", "There is already a file scenes/level1.scene.toml."},
      {"scene.new scenes/level2.toml", "is not a scene's path."},
      {"scene.new scenes/.scene.toml", "is not a scene's path."},
      {"scene.new ../outside.scene.toml", "is not a scene's path."},
      {"scene.new /tmp/outside.scene.toml", "is not a scene's path."},
  };
  spfx_id ids[64];
  size_t before = spfx_store_documents(r.store, ids, 64);
  for (size_t i = 0; i < sizeof(LINES) / sizeof(LINES[0]); i++) {
    CHECK(!run(&r, LINES[i][0]));
    if (!strstr(r.seen.text, LINES[i][1]))
      test_fail(__FILE__, __LINE__, "\"%s\" said %s", LINES[i][0], r.seen.text);
  }
  CHECK_INT(spfx_store_documents(r.store, ids, 64), before);
  // Twice in a row: the first is not a file yet, and still takes the path.
  CHECK(run(&r, "scene.new scenes/level2.scene.toml"));
  CHECK(!run(&r, "scene.new scenes/level2.scene.toml"));
  rig_stop(&r);
}

// An allocator that counts what is not yet given back.
static void *counting_heap(void *user, void *memory, size_t old_size, size_t new_size) {
  (void)old_size;
  int *live = user;
  if (!new_size) {
    if (memory) --*live;
    free(memory);
    return NULL;
  }
  if (!memory) ++*live;
  return realloc(memory, new_size);
}

TEST(command_every_one_is_described) {
  spfx_commands *all = spfx_commands_create((spfx_allocator){0});
  const char *previous = "";
  for (size_t i = 0; i < spfx_commands_count(all); i++) {
    const spfx_command *command = spfx_commands_at(all, i);
    CHECK(strcmp(previous, command->name) < 0);
    previous = command->name;
    CHECK(command->title && *command->title);
    // Titles are read on screen in sentence case.
    for (const char *word = strchr(command->title, ' '); word; word = strchr(word + 1, ' '))
      if (word[1] >= 'A' && word[1] <= 'Z' && strncmp(word + 1, "ID", 2) != 0)
        test_fail(__FILE__, __LINE__, "\"%s\" is not in sentence case", command->title);
    CHECK(command->summary && command->summary[strlen(command->summary) - 1] == '.');
    CHECK(strlen(command->summary) <= 60); // One line of "spfx help".
    for (int p = 0; p < SPFX_COMMAND_PARAMS && command->params[p].name; p++)
      CHECK(command->params[p].help && *command->params[p].help);
    CHECK(spfx_commands_find(all, command->name) == command);
  }
  CHECK(spfx_commands_at(all, spfx_commands_count(all)) == NULL);
  CHECK(spfx_commands_find(all, "zzz") == NULL);
  CHECK(spfx_commands_find(all, NULL) == NULL);

  char *docs = spfx_commands_write_docs(all, (spfx_allocator){0});
  CHECK(docs != NULL);
  CHECK(strstr(docs, "## entity.add\n\nAdd entity. Adds an empty entity") != NULL);
  CHECK(strstr(docs, "spfx entity.add <doc> <name> [parent]") != NULL);
  CHECK(strstr(docs, "| `name` | What to call it. |") != NULL);
  CHECK(strstr(docs, "Example: `spfx set scenes/level1.scene.toml Lights/Torch light.range 8`") != NULL);
  CHECK(strstr(docs, "Only in the editor.") != NULL);
  free(docs); // The C heap's, as a caller without an allocator expects. Windows is where that can differ.
  // With one, the text is all that stays allocated, and it is the allocator's to take back.
  int live = 0;
  spfx_allocator counting = {counting_heap, &live};
  docs = spfx_commands_write_docs(all, counting);
  CHECK(docs != NULL);
  CHECK_INT(live, 1);
  if (docs) counting.fn(counting.user, docs, strlen(docs) + 1, 0);
  CHECK_INT(live, 0);
  spfx_commands_destroy(all);
}

// A command as a game's C module would add it: edits, then maybe changes its mind.
static bool run_stamp(spfx_call *call) {
  spfx_at player = spfx_call_object(call, "object");
  double times = spfx_call_number(call, "times", 1);
  double loud = spfx_call_number(call, "loud", 0);
  char line[128];
  snprintf(line, sizeof(line), "%g %g %s", times, loud, spfx_call_string(call, "object"));
  spfx_call_print(call, line);
  if (!spfx_doc_set_string(spfx_call_store(call), player, "name", "Stamped")) return false;
  CHECK(spfx_call_project(call) != NULL);
  CHECK(spfx_call_id(call, "doc").value != 0);
  CHECK(spfx_call_string(call, "bogus") == NULL);
  if (loud) return spfx_call_fail(call, "Too loud.", "Turn it down.");
  return true;
}

TEST(command_added_by_a_module_behaves_like_the_others) {
  static const spfx_command stamp = {
      .name = "stamp",
      .title = "Stamp",
      .summary = "Stamps.",
      .example = "",
      .params = {{"doc", SPFX_PARAM_DOC, false, "Where."},
                 {"object", SPFX_PARAM_OBJECT, false, "What."},
                 {"times", SPFX_PARAM_FLOAT, true, "How often."},
                 {"loud", SPFX_PARAM_BOOL, true, "How."}},
      .flags = SPFX_COMMAND_EDITS,
      .run = run_stamp,
  };
  rig r;
  rig_start(&r, "module");
  CHECK(spfx_commands_add(r.commands, &stamp));
  CHECK(!spfx_commands_add(r.commands, &stamp));
  spfx_command broken = stamp;
  broken.name = "other";
  broken.example = NULL;
  CHECK(!spfx_commands_add(r.commands, &broken));
  broken.example = "";
  broken.run = NULL;
  CHECK(!spfx_commands_add(r.commands, &broken));
  CHECK(!spfx_commands_add(r.commands, NULL));

  char *before = text_of(&r, r.scene);
  CHECK(!run(&r, "stamp scenes/level1.scene.toml Player 2.5 yes"));
  CHECK(strstr(r.seen.text, "Too loud.\nTurn it down.") != NULL);
  CHECK(strstr(r.seen.printed, "2.5 1 Player") != NULL);
  char *after = text_of(&r, r.scene);
  CHECK_STR(after, before);
  CHECK(!run(&r, "stamp scenes/level1.scene.toml Player inf"));
  CHECK(strstr(r.seen.text, "must be a number") != NULL);
  CHECK(run(&r, "stamp scenes/level1.scene.toml Player"));
  at(&r, "Stamped");
  SDL_free(before);
  SDL_free(after);
  rig_stop(&r);
}

TEST(command_new_names_the_project) {
  char folder[1024], line[1400], path[1400];
  fresh_folder("new", folder);
  char user[1100];
  snprintf(user, sizeof(user), "%s/user", folder);
  SDL_setenv_unsafe("SPFX_USER_DIR", user, 1);
  seen s = {0};
  spfx_store *store = spfx_store_create(&(spfx_store_desc){.diag = {seen_diag, &s}});
  spfx_commands *commands = spfx_commands_create((spfx_allocator){0});
  spfx_command_context context = {.store = store, .print = seen_line, .print_user = &s};

  snprintf(line, sizeof(line), "new \"%s/Caf\xc3\xa9 \xf0\x9f\x8e\xae/\"", folder);
  CHECK(spfx_command_run(commands, &context, line));
  snprintf(path, sizeof(path), "%s/Caf\xc3\xa9 \xf0\x9f\x8e\xae/project.toml", folder);
  char *settings = read_text(path);
  CHECK(strstr(settings, "name = \"Caf\xc3\xa9 \xf0\x9f\x8e\xae\"") != NULL);
  CHECK(strstr(settings, "scenes/main.scene.toml") != NULL);
  SDL_free(settings);
  snprintf(path, sizeof(path), "%s/Caf\xc3\xa9 \xf0\x9f\x8e\xae/scenes/main.scene.toml", folder);
  char *scene = read_text(path);
  CHECK(strstr(scene, "name = \"Camera\"") && strstr(scene, "name = \"Ground\"") &&
        strstr(scene, "name = \"Square\""));
  SDL_free(scene);

  CHECK(!spfx_command_run(commands, &context, line)); // It holds a project already.
  snprintf(line, sizeof(line), "new \"%s/two\" \"Second Game\"", folder);
  CHECK(spfx_command_run(commands, &context, line));
  CHECK(strstr(s.printed, "Made the project Second Game in ") != NULL);
  s.text[0] = 0;
  CHECK(!spfx_command_run(commands, &context, "new ."));
  CHECK(strstr(s.text, "needs a name") != NULL);
  CHECK(!spfx_command_run(commands, &context, "new /"));
  spfx_commands_destroy(commands);
  spfx_store_destroy(store);
}

static bool there(const char *folder, const char *path) {
  char full[1500];
  snprintf(full, sizeof(full), "%s/%s", folder, path);
  return SDL_GetPathInfo(full, NULL);
}

// A "new" that can't finish takes back what it made and nothing else, and never tells a person to delete a
// folder that may hold their files.
TEST(command_new_that_fails_leaves_only_what_was_there) {
  char folder[1024], line[1400], path[1400], user[1100];
  fresh_folder("new-fails", folder);
  seen s = {0};
  spfx_store *store = spfx_store_create(&(spfx_store_desc){.diag = {seen_diag, &s}});
  spfx_commands *commands = spfx_commands_create((spfx_allocator){0});
  spfx_command_context context = {.store = store, .print = seen_line, .print_user = &s};

  // A scene of theirs where the start scene goes.
  snprintf(user, sizeof(user), "%s/user", folder);
  SDL_setenv_unsafe("SPFX_USER_DIR", user, 1);
  snprintf(path, sizeof(path), "%s/have/scenes", folder);
  CHECK(SDL_CreateDirectory(path));
  snprintf(path, sizeof(path), "%s/have/scenes/main.scene.toml", folder);
  write_text(path, "mine\n");
  snprintf(line, sizeof(line), "new \"%s/have\" \"My Game\"", folder);
  CHECK(!spfx_command_run(commands, &context, line));
  CHECK(strstr(s.text, "scenes/main.scene.toml") != NULL);
  CHECK(strstr(s.text, "Delete") == NULL);
  char *kept = read_text(path);
  CHECK_STR(kept, "mine\n");
  SDL_free(kept);
  snprintf(path, sizeof(path), "%s/have", folder);
  CHECK(!there(path, "project.toml") && !there(path, ".gitignore") && !there(path, "art"));

  // A user folder that can't be used: nothing is made, and the same command works once it is put right.
  snprintf(user, sizeof(user), "%s/not-a-folder", folder);
  write_text(user, "x");
  SDL_setenv_unsafe("SPFX_USER_DIR", user, 1);
  s.text[0] = 0;
  snprintf(line, sizeof(line), "new \"%s/deeper/fresh\" \"My Game\"", folder);
  CHECK(!spfx_command_run(commands, &context, line));
  CHECK(strstr(s.text, "Delete") == NULL);
  CHECK(!there(folder, "deeper"));
  snprintf(user, sizeof(user), "%s/user", folder);
  SDL_setenv_unsafe("SPFX_USER_DIR", user, 1);
  CHECK(spfx_command_run(commands, &context, line));

#ifndef _WIN32
  // A failure after most of it was made: their folder takes no files, so the scene can't be written.
  snprintf(path, sizeof(path), "%s/late/scenes", folder);
  CHECK(SDL_CreateDirectory(path));
  snprintf(path, sizeof(path), "%s/late/notes.txt", folder);
  write_text(path, "mine\n");
  snprintf(path, sizeof(path), "%s/late/scenes", folder);
  CHECK_INT(chmod(path, 0500), 0);
  s.text[0] = 0;
  snprintf(line, sizeof(line), "new \"%s/late\" \"My Game\"", folder);
  CHECK(!spfx_command_run(commands, &context, line));
  CHECK_INT(chmod(path, 0700), 0);
  CHECK(strstr(s.text, "Delete") == NULL);
  snprintf(path, sizeof(path), "%s/late", folder);
  CHECK(there(path, "notes.txt") && there(path, "scenes"));
  static const char *const MADE[] = {"project.toml", ".gitignore", ".gitattributes", ".spfx",
                                     "prefabs",      "sheets",     "materials",      "art",
                                     "models",       "scripts"};
  for (int i = 0; i < BAS_COUNT(MADE); i++)
    if (there(path, MADE[i])) test_fail(__FILE__, __LINE__, "%s was left behind", MADE[i]);
  CHECK(spfx_command_run(commands, &context, line));

  // A link of theirs that leads nowhere is not something that was made here.
  snprintf(path, sizeof(path), "%s/dangling", folder);
  CHECK_INT(symlink("nowhere/at-all", path), 0);
  snprintf(line, sizeof(line), "new \"%s/dangling\" \"My Game\"", folder);
  CHECK(!spfx_command_run(commands, &context, line));
  struct stat link;
  CHECK_INT(lstat(path, &link), 0);

  // A file where the folder for the scenes goes is not a start scene that is there already.
  snprintf(path, sizeof(path), "%s/blocked", folder);
  CHECK(SDL_CreateDirectory(path));
  snprintf(path, sizeof(path), "%s/blocked/scenes", folder);
  write_text(path, "mine\n");
  s.text[0] = 0;
  snprintf(line, sizeof(line), "new \"%s/blocked\" \"My Game\"", folder);
  CHECK(!spfx_command_run(commands, &context, line));
  CHECK(strstr(s.text, "already a scenes/main.scene.toml") == NULL);
  snprintf(path, sizeof(path), "%s/blocked", folder);
  CHECK(there(path, "scenes") && !there(path, "project.toml") && !there(path, "art"));
#endif
  spfx_commands_destroy(commands);
  spfx_store_destroy(store);
}

// Whoever follows an example must not get the game among the project's files and into the next commit.
TEST(command_export_example_stays_out_of_the_project) {
  spfx_commands *all = spfx_commands_create((spfx_allocator){0});
  const spfx_command *export = spfx_commands_find(all, "export");
  CHECK(export != NULL);
  CHECK(export && prj_ignored(export->example));
  spfx_commands_destroy(all);
}

// The pack goes over an earlier pack and over nothing else: a slip of the Tab key must not cost a scene.
TEST(command_pack_replaces_only_an_earlier_pack) {
  rig r;
  rig_start(&r, "pack-in-the-way");
  char folder[1024], line[1400], scene[1200], pack[1200];
  folder_of(&r, folder);
  snprintf(pack, sizeof(pack), "%s/game.spfxpack", folder);
  snprintf(line, sizeof(line), "pack \"%s\"", pack);
  CHECK(run(&r, line));
  CHECK(run(&r, line));

  snprintf(scene, sizeof(scene), "%s/scenes/level1.scene.toml", r.root);
  char *before = read_text(scene);
  snprintf(line, sizeof(line), "pack \"%s\"", scene);
  CHECK(!run(&r, line));
  CHECK(strstr(r.seen.codes, "pack.in-the-way") != NULL);
  char *after = read_text(scene);
  CHECK_STR(after, before);
  SDL_free(before);
  SDL_free(after);

  // Too short to hold the mark.
  write_text(pack, "SP");
  snprintf(line, sizeof(line), "pack \"%s\"", pack);
  CHECK(!run(&r, line));
  CHECK(strstr(r.seen.codes, "pack.in-the-way") != NULL);
  rig_stop(&r);
}

TEST(command_build_reports_a_broken_project) {
  char root[1024], path[1200], line[1400];
  fresh_project("broken", root);
  snprintf(path, sizeof(path), "%s/scenes/level1.scene.toml", root);
  char *text = read_text(path);
  char *broken = NULL;
  SDL_asprintf(&broken,
               "%s\n[entity.3zzzzzzzzzzz]\nname = \"Lost\"\nsprite.image = \"@7zzzzzzzzzzz gone.png\"\n",
               text);
  write_text(path, broken);
  SDL_free(text);
  SDL_free(broken);

  rig r = {0};
  r.project = open_project(root, &r.seen);
  r.commands = spfx_commands_create((spfx_allocator){0});
  r.context = (spfx_command_context){.project = r.project, .print = seen_line, .print_user = &r.seen};
  CHECK(!run(&r, "check"));
  CHECK(strstr(r.seen.text, "The project has 1 problem.") != NULL);
  snprintf(line, sizeof(line), "pack \"%s/game.spfxpack\"", root);
  CHECK(!run(&r, line));
  CHECK(strstr(r.seen.text, "No pack was written.") != NULL);
  snprintf(path, sizeof(path), "%s/game.spfxpack", root);
  CHECK(!SDL_GetPathInfo(path, NULL));
  snprintf(line, sizeof(line), "export \"%s/out\"", root);
  CHECK(!run(&r, line));
  if (CAN_MARK_PROGRAMS)
    CHECK(strstr(r.seen.codes, "export.check") != NULL);
  else
    CHECK(strstr(r.seen.text, REFUSAL) != NULL);
  snprintf(path, sizeof(path), "%s/out", root);
  CHECK(!SDL_GetPathInfo(path, NULL));
  rig_stop(&r);
}

// An app that can't start must never look finished.
TEST(command_export_writes_nothing_where_the_app_could_not_start) {
  rig r;
  rig_start(&r, "export-unmarked");
  char folder[1024], player[1100], out[1100], line[2300];
  folder_of(&r, folder);
  snprintf(player, sizeof(player), "%s/player", folder);
  write_fake_program(player);
  snprintf(out, sizeof(out), "%s/out", folder);
  snprintf(line, sizeof(line), "export \"%s\" player=\"%s\"", out, player);
  CHECK(run(&r, line) == CAN_MARK_PROGRAMS);
  if (!CAN_MARK_PROGRAMS) {
    CHECK(strstr(r.seen.text, REFUSAL " Nothing was written.") != NULL);
    CHECK(strstr(r.seen.text, "Export on a Mac or on Linux, where it works.") != NULL);
  }
  CHECK(SDL_GetPathInfo(out, NULL) == CAN_MARK_PROGRAMS);
  rig_stop(&r);
}

typedef struct page {
  char text[1 << 18];
  size_t used;
} page;

static void page_line(void *user, const char *line) {
  page *p = user;
  if (p->used < sizeof(p->text))
    p->used += (size_t)snprintf(p->text + p->used, sizeof(p->text) - p->used, "%s\n", line);
}

// The program holds more than a game does, and says all of it, with or without a project.
TEST(command_licenses_prints_what_the_program_contains) {
  page *printed = SDL_calloc(1, sizeof(*printed));
  spfx_commands *commands = spfx_commands_create((spfx_allocator){0});
  spfx_command_context context = {.print = page_line, .print_user = printed};
  CHECK(spfx_command_run(commands, &context, "licenses"));
  // What every game carries, and what only the tools are made with.
  static const char *const HOLDS[] = {"\nSPFXD Engine (MIT)\n",
                                      "\nsdl ",
                                      "Sam Lantinga",
                                      "The FreeType Project LICENSE",
                                      "\ntomlc17 ",
                                      "\ncgltf ",
                                      "Johannes Kuhlmann",
                                      "Serge A. Zaitsev", // His jsmn is inside cgltf.h.
                                      "\nslang ",
                                      "Yann Collet"};
  for (size_t i = 0; i < sizeof(HOLDS) / sizeof(HOLDS[0]); i++)
    if (!strstr(printed->text, HOLDS[i])) test_fail(__FILE__, __LINE__, "\"%s\" is missing", HOLDS[i]);
  CHECK(printed->used < sizeof(printed->text));
  spfx_commands_destroy(commands);
  SDL_free(printed);
}

TEST(command_check_reports_a_script_with_a_type_error) {
  rig r;
  rig_start(&r, "script-error");
  CHECK(run(&r, "check"));
  char path[1100];
  snprintf(path, sizeof(path), "%s/scripts/broken.luau", r.root);
  write_text(path, "local speed: number = \"fast\"\nreturn {}\n");
  spfx_project_update(r.project);
  spfx_project_close(r.project);
  r.project = open_project(r.root, &r.seen);
  r.context.project = r.project;
  r.store = spfx_project_store(r.project);
  CHECK(!run(&r, "check"));
  CHECK(strstr(r.seen.text, "The project has 1 problem.") != NULL);
  rig_stop(&r);
}

TEST(command_check_reports_a_sheet_that_cannot_work) {
  rig r;
  rig_start(&r, "sheet-error");
  char path[1100];
  snprintf(path, sizeof(path), "%s/sheets/broken.sheet.toml", r.root);
  write_text(path, "spfx = \"sheet 1\"\nid = \"3zzzzzzzzzzz\"\n\n[row.3zzzzzzzzzz1]\non = \"nonsense\"\n");
  spfx_project_close(r.project);
  r.project = open_project(r.root, &r.seen);
  r.context.project = r.project;
  r.store = spfx_project_store(r.project);
  CHECK(!run(&r, "check"));
  CHECK(strstr(r.seen.text, "The project has 1 problem.") != NULL);
  rig_stop(&r);
}

TEST(command_check_lists_what_only_cooking_finds) {
  rig r;
  rig_start(&r, "check-warnings");
  // The sample's physics components are not in this version, so it has warnings of its own.
  CHECK(run(&r, "component.remove scenes/level1.scene.toml Player rigid_body_2d"));
  CHECK(run(&r, "component.remove scenes/level1.scene.toml Player box_collider_2d"));
  CHECK(spfx_project_save(r.project));
  CHECK(run(&r, "check"));
  CHECK(strstr(r.seen.printed, "No problems found.") != NULL);
  CHECK(spfx_doc_set(r.store, at(&r, "Player"), "sprite.colour", "\"#ff0000\""));
  // The second time the scene comes from the cache.
  for (int i = 0; i < 2; i++) {
    CHECK(run(&r, "check"));
    CHECK(strstr(r.seen.codes, "import.scene-unknown-field") != NULL);
    CHECK(strstr(r.seen.text, "sprite.colour") != NULL);
    CHECK(strstr(r.seen.printed, "No errors, but 1 warning, listed above.") != NULL);
  }
  // A picture that is no picture fails the check.
  char path[1100];
  snprintf(path, sizeof(path), "%s/art/hero.png", r.root);
  write_text(path, "not a picture");
  spfx_project_close(r.project);
  r.project = open_project(r.root, &r.seen);
  r.context.project = r.project;
  r.store = spfx_project_store(r.project);
  CHECK(!run(&r, "check"));
  CHECK(strstr(r.seen.text, "The project has 1 problem.") != NULL);
  rig_stop(&r);
}

TEST(command_cook_reports_a_damaged_source) {
  char root[1024], path[1200];
  fresh_project("damaged-source", root);
  snprintf(path, sizeof(path), "%s/art/coin.png", root);
  write_text(path, "not a picture");
  rig r = {0};
  r.project = open_project(root, &r.seen);
  r.commands = spfx_commands_create((spfx_allocator){0});
  r.context = (spfx_command_context){.project = r.project, .print = seen_line, .print_user = &r.seen};
  CHECK(!run(&r, "cook"));
  CHECK(strstr(r.seen.text, "1 file could not be cooked.") != NULL);
  CHECK(strstr(r.seen.text, "coin.png") != NULL || r.seen.errors >= 2);
  rig_stop(&r);
}
