// The document commands: what each one does, how arguments are found, and that a refusal changes nothing.
#include "rig.h"

#ifndef _WIN32
#include <unistd.h>
#endif

TEST(command_set_writes_values_as_people_type_them) {
  rig r;
  rig_start(&r, "set-values");
  CHECK(run(&r, "set scenes/level1.scene.toml Lights/Torch light.range 8.5"));
  CHECK_STR(value_of(&r, "Lights/Torch", "light.range"), "8.5");
  CHECK(strstr(r.seen.printed, "Set light.range of Torch to 8.5.") != NULL);
  CHECK(run(&r, "set scenes/level1.scene.toml Lights/Torch transform.position \"[4.0, 2.0, 0.5]\""));
  CHECK_STR(value_of(&r, "Lights/Torch", "transform.position"), "[4.0, 2.0, 0.5]");
  // A colour and a name need no quotes, although neither is a TOML value without them.
  CHECK(run(&r, "set scenes/level1.scene.toml Lights/Torch light.color #00ff00"));
  CHECK_STR(value_of(&r, "Lights/Torch", "light.color"), "\"#00ff00\"");
  CHECK(run(&r, "set scenes/level1.scene.toml Lights/Torch name \"Big lamp\""));
  CHECK_STR(value_of(&r, "Lights/Big lamp", "name"), "\"Big lamp\"");
  // The file's own settings are the object ".".
  spfx_id settings = spfx_project_find(r.project, "project.toml");
  CHECK(run(&r, "set project.toml . world.pixels_per_unit 32"));
  CHECK_STR(spfx_doc_get(r.store, (spfx_at){settings, {0}}, "world.pixels_per_unit"), "32.0");
  CHECK_INT(r.seen.errors, 0);
  rig_stop(&r);
}

TEST(command_set_takes_files_by_path) {
  rig r;
  rig_start(&r, "set-paths");
  CHECK(run(&r, "set scenes/level1.scene.toml Player sprite.image art/coin.png"));
  spfx_ref ref;
  CHECK(spfx_doc_get_ref(r.store, at(&r, "Player"), "sprite.image", &ref));
  CHECK(ref.asset.value == spfx_project_find(r.project, "art/coin.png").value);
  CHECK(run(&r, "set scenes\\level1.scene.toml Player script.player.source scripts/coin.luau"));
  CHECK(spfx_doc_get_ref(r.store, at(&r, "Player"), "script.player.source", &ref));
  CHECK(ref.asset.value == spfx_project_find(r.project, "scripts/coin.luau").value);
  CHECK(run(&r, "set scenes/level1.scene.toml Statue mesh.mesh models/knight.glb:mesh/Body"));
  CHECK(spfx_doc_get_ref(r.store, at(&r, "Statue"), "mesh.mesh", &ref));
  CHECK_STR(ref.part, "mesh/Body");

  char *before = text_of(&r, r.scene);
  CHECK(!run(&r, "set scenes/level1.scene.toml Player sprite.image art/nothing.png"));
  CHECK(strstr(r.seen.text, "There is no file \"art/nothing.png\"") != NULL);
  char *after = text_of(&r, r.scene);
  CHECK_STR(after, before);
  SDL_free(before);
  SDL_free(after);
  rig_stop(&r);
}

// Every one of these is wrong in some way, and must say so and leave every file as it was.
TEST(command_refusals_change_nothing) {
  static const struct {
    const char *line, *code, *says;
  } bad[] = {
      {"", "command.usage", "No command"},
      {"nothing", "command.unknown", "no command \"nothing\""},
      {"set \"abc", "command.usage", "quote"},
      {"set scenes/level1.scene.toml Lights/Torch light.range", "command.usage", "needs <value>"},
      {"set scenes/level1.scene.toml Lights/Torch light.range 8 9", "command.usage", "doesn't take \"9\""},
      {"set scenes/level1.scene.toml Player key=name value=a value=b", "command.usage", "given twice"},
      {"set scenes/none.scene.toml Player name x", "command.no-file", "no file"},
      {"set @nonsense Player name x", "command.no-file", "no file"},
      {"set art/hero.png Player name x", "document.not-found", "Player"},
      {"set scenes/level1.scene.toml Nobody name x", "document.not-found", "Nobody"},
      {"set scenes/level1.scene.toml Player light.range abc", "command.failed", "not a value"},
      {"set scenes/level1.scene.toml Lights/Torch light.range true", "document.bad-value", "light.range"},
      {"set scenes/level1.scene.toml Lights/Torch light.rnage 2", "command.failed", "no field called"},
      {"set scenes/level1.scene.toml Lights/Torch ligth.range 2", "command.failed", "no component"},
      {"set scenes/level1.scene.toml Lights/Torch colour 2", "command.failed", "no field called"},
      {"set scenes/level1.scene.toml Player parent x", "document.reserved-key", "parent"},
      {"unset scenes/level1.scene.toml Player light.range", "command.failed", "no value of its own"},
      {"component.add scenes/level1.scene.toml Statue ligth", "command.failed", "no component"},
      {"component.remove scenes/level1.scene.toml Statue light", "command.failed", "has no light"},
      {"component.add scenes/level1.scene.toml . light", "command.failed", "not an entity"},
      {"entity.add scenes/level1.scene.toml a/b", "command.failed", "can't be a name"},
      {"entity.add scenes/level1.scene.toml #x", "command.failed", "can't be a name"},
      {"entity.add scenes/level1.scene.toml \"\"", "command.failed", "can't be a name"},
      {"entity.add scenes/level1.scene.toml X parent=Nobody", "document.not-found", "Nobody"},
      {"entity.remove scenes/level1.scene.toml .", "command.failed", "not an entity"},
      {"entity.move scenes/level1.scene.toml Lights parent=Lights/Torch", "document.edit-refused", "below"},
      {"entity.move scenes/level1.scene.toml Statue first=maybe", "command.usage", "true or false"},
      {"entity.move scenes/level1.scene.toml Statue after=Camera first=true", "command.failed", "two"},
      {"entity.move scenes/level1.scene.toml Statue parent=Lights after=Camera", "command.failed",
       "not below"},
      {"entity.move scenes/level1.scene.toml Statue after=Statue", "command.failed", "after itself"},
      {"entity.rename scenes/level1.scene.toml Statue a/b", "command.failed", "can't be a name"},
      {"id 0", "command.failed", "1 to 1000"},
      {"id many", "command.usage", "whole number"},
      {"id 1.5", "command.usage", "whole number"},
  };
  rig r;
  rig_start(&r, "refusals");
  char *before = text_of(&r, r.scene);
  for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
    bool done = run(&r, bad[i].line);
    if (done || !strstr(r.seen.codes, bad[i].code) || !strstr(r.seen.text, bad[i].says)) {
      test_fail(__FILE__, __LINE__, "\"%s\" gave %s [%s] %s", bad[i].line, done ? "true" : "false",
                r.seen.codes, r.seen.text);
    }
    char *after = text_of(&r, r.scene);
    CHECK_STR(after, before);
    SDL_free(after);
    CHECK(!spfx_doc_step_open(r.store));
  }
  CHECK(spfx_doc_undo_label(r.store, (spfx_id){0}) == NULL);
  SDL_free(before);
  rig_stop(&r);
}

TEST(command_usage_names_the_arguments) {
  rig r;
  rig_start(&r, "usage");
  CHECK(!run(&r, "entity.add"));
  CHECK(strstr(r.seen.text, "Usage: spfx entity.add <doc> <name> [parent]") != NULL);
  rig_stop(&r);
}

TEST(command_takes_the_focus_and_selection) {
  rig r;
  rig_start(&r, "selection");
  spfx_id selection[2] = {at(&r, "Lights/Torch").object, at(&r, "Lights/Sun").object};
  r.context.focus = r.scene;
  r.context.selection = selection;
  r.context.selection_count = 2;
  // Neither a file nor an object: both selected lights change.
  CHECK(run(&r, "set light.range 3"));
  CHECK_STR(value_of(&r, "Lights/Torch", "light.range"), "3.0");
  CHECK_STR(value_of(&r, "Lights/Sun", "light.range"), "3.0");
  CHECK_STR(spfx_doc_undo_label(r.store, r.scene), "Set value");
  CHECK(run(&r, "undo"));
  CHECK_STR(value_of(&r, "Lights/Torch", "light.range"), "6.0");
  CHECK_STR(value_of(&r, "Lights/Sun", "light.range"), "(unset)");

  // An object but no file.
  CHECK(run(&r, "set Player name Hero"));
  CHECK_STR(value_of(&r, "Hero", "name"), "\"Hero\"");
  CHECK(!run(&r, "entity.rename Twice"));
  CHECK(strstr(r.seen.text, "Only one entity") != NULL);
  // Components are added to all of them.
  CHECK(run(&r, "component.add camera"));
  CHECK(spfx_doc_has_component(r.store, at(&r, "Lights/Sun"), "camera"));
  CHECK(spfx_doc_has_component(r.store, at(&r, "Lights/Torch"), "camera"));
  CHECK(run(&r, "component.add camera"));
  CHECK(strstr(r.seen.printed, "Torch already has camera.") != NULL);
  CHECK(run(&r, "component.remove camera"));
  CHECK(!spfx_doc_has_component(r.store, at(&r, "Lights/Sun"), "camera"));
  CHECK(run(&r, "unset light.color"));

  // What is selected belongs to the focused file, not to another one that is named.
  CHECK(!run(&r, "set doc=prefabs/coin.prefab.toml key=name value=x"));
  CHECK(strstr(r.seen.text, "needs <object>") != NULL);

  // A parent and its child selected together go in one step.
  selection[0] = at(&r, "Lights").object;
  selection[1] = at(&r, "Lights/Torch").object;
  CHECK(run(&r, "entity.remove"));
  CHECK(spfx_doc_kind(r.store, (spfx_at){r.scene, selection[0]}) == NULL);
  CHECK(spfx_doc_kind(r.store, (spfx_at){r.scene, selection[1]}) == NULL);
  CHECK(run(&r, "undo"));
  CHECK(spfx_doc_kind(r.store, (spfx_at){r.scene, selection[1]}) != NULL);

  // With nothing selected there is no object to take, so the words run out.
  r.context.selection_count = 0;
  CHECK(!run(&r, "set name x"));
  CHECK(strstr(r.seen.codes, "command.usage") != NULL);
  r.context.focus = (spfx_id){0};
  CHECK(!run(&r, "set Player name x"));
  CHECK(strstr(r.seen.text, "needs <value>") != NULL);
  rig_stop(&r);
}

TEST(command_entities_are_added_moved_and_removed) {
  rig r;
  rig_start(&r, "entities");
  CHECK(run(&r, "entity.add scenes/level1.scene.toml \"Lamp \xc3\xbc\" parent=Lights"));
  spfx_at lamp = at(&r, "Lights/Lamp \xc3\xbc");
  CHECK(strstr(r.seen.printed, "Added Lamp \xc3\xbc (#") != NULL);
  CHECK(run(&r, "entity.move scenes/level1.scene.toml \"Lights/Lamp \xc3\xbc\""));
  CHECK_INT(spfx_doc_parent(r.store, lamp).value, 0);
  CHECK(run(&r, "entity.move scenes/level1.scene.toml \"Lamp \xc3\xbc\" parent=Lights first=true"));
  spfx_id children[8];
  CHECK_INT(spfx_doc_children(r.store, at(&r, "Lights"), children, 8), 3);
  CHECK(children[0].value == lamp.object.value);
  CHECK(run(&r, "entity.move scenes/level1.scene.toml \"Lights/Lamp \xc3\xbc\" after=Lights/Torch"));
  CHECK_INT(spfx_doc_children(r.store, at(&r, "Lights"), children, 8), 3);
  CHECK(children[2].value == lamp.object.value);
  CHECK(run(&r, "entity.move scenes/level1.scene.toml Lights/Sun parent=."));
  CHECK_INT(spfx_doc_parent(r.store, at(&r, "Sun")).value, 0);
  CHECK(run(&r, "entity.rename scenes/level1.scene.toml Sun Moon"));
  CHECK(strstr(r.seen.printed, "Renamed Sun to Moon.") != NULL);
  CHECK(run(&r, "entity.remove scenes/level1.scene.toml Lights"));
  CHECK_INT(spfx_doc_find(r.store, r.scene, "Moon").doc.value, r.scene.value);
  CHECK_INT(r.seen.errors, 0);
  rig_stop(&r);
}

TEST(command_file_is_one_step_or_nothing) {
  rig r;
  rig_start(&r, "batch");
  char path[1100], line[1200];
  snprintf(path, sizeof(path), "%s/edits.txt", r.root);
  snprintf(line, sizeof(line), "run \"%s\"", path);
  write_text(path, "\xef\xbb\xbf# two changes\r\n"
                   "\r\n"
                   "  set scenes/level1.scene.toml Player name \"The Hero\"\r\n"
                   "entity.add scenes/level1.scene.toml Flag\n");
  char *before = text_of(&r, r.scene);
  CHECK(run(&r, line));
  CHECK(strstr(r.seen.printed, "Ran 2 commands.") != NULL);
  at(&r, "Flag");
  at(&r, "The Hero");
  CHECK_STR(spfx_doc_undo_label(r.store, (spfx_id){0}), "Run command file");
  CHECK(run(&r, "undo"));
  char *after = text_of(&r, r.scene);
  CHECK_STR(after, before);
  SDL_free(after);

  static const struct {
    const char *text, *says;
  } bad[] = {
      {"set scenes/level1.scene.toml Player name A\nset scenes/level1.scene.toml Nobody name B\n", "Line 2"},
      {"entity.add scenes/level1.scene.toml Flag\nexport build\n", "can't be used in a command file"},
      {"entity.add scenes/level1.scene.toml Flag\nundo\n", "can't be used in a command file"},
      {"entity.add scenes/level1.scene.toml Flag\nrun edits.txt\n", "can't be used in a command file"},
      {"entity.add scenes/level1.scene.toml Flag\nnew other\n", "can't be used in a command file"},
      {"entity.add scenes/level1.scene.toml Flag\nbogus\n", "Line 2 failed"},
      {"entity.add scenes/level1.scene.toml Flag\nset \"open\n", "Line 2 can't be read"},
  };
  for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
    write_text(path, bad[i].text);
    CHECK(!run(&r, line));
    if (!strstr(r.seen.text, bad[i].says)) test_fail(__FILE__, __LINE__, "case %zu said %s", i, r.seen.text);
    after = text_of(&r, r.scene);
    CHECK_STR(after, before);
    SDL_free(after);
    CHECK(!spfx_doc_step_open(r.store));
  }
  CHECK(SDL_SaveFile(path, "a\0b", 3));
  CHECK(!run(&r, line));
  CHECK(strstr(r.seen.text, "not a text file") != NULL);
  CHECK(!run(&r, "run nowhere.txt"));
  CHECK(strstr(r.seen.text, "can't be read") != NULL);
  SDL_free(before);
  rig_stop(&r);
}

TEST(command_undo_and_redo_need_something_to_do) {
  rig r;
  rig_start(&r, "undo");
  CHECK(!spfx_command_enabled(r.commands, &r.context, "undo"));
  CHECK(!spfx_command_enabled(r.commands, &r.context, "redo"));
  CHECK(spfx_command_enabled(r.commands, &r.context, "set"));
  CHECK(!spfx_command_enabled(r.commands, &r.context, "bogus"));
  CHECK(!run(&r, "undo"));
  CHECK(strstr(r.seen.codes, "command.disabled") != NULL);
  CHECK(run(&r, "entity.add scenes/level1.scene.toml Flag"));
  CHECK(spfx_command_enabled(r.commands, &r.context, "undo"));
  CHECK(run(&r, "undo"));
  CHECK(strstr(r.seen.printed, "Undid Add entity.") != NULL);
  CHECK(spfx_command_enabled(r.commands, &r.context, "redo"));
  CHECK(run(&r, "redo"));
  CHECK(strstr(r.seen.printed, "Redid Add entity.") != NULL);
  at(&r, "Flag");
  rig_stop(&r);
}

TEST(command_runs_on_a_bare_store) {
  seen s = {0};
  spfx_store *store = spfx_store_create(&(spfx_store_desc){.diag = {seen_diag, &s}});
  char *text = read_text("tests/data/projects/coin-cave/scenes/level1.scene.toml");
  spfx_id scene = spfx_store_load(store, "scenes/level1.scene.toml", (spfx_id){0}, text, strlen(text));
  SDL_free(text);
  spfx_commands *commands = spfx_commands_create((spfx_allocator){0});
  spfx_command_context context = {.store = store, .print = seen_line, .print_user = &s};
  CHECK(spfx_command_run(commands, &context, "set scenes/level1.scene.toml Player name Solo"));
  CHECK(spfx_doc_find(store, scene, "Solo").object.value != 0);
  // Without a project there are no files to find by path, and no building.
  CHECK(!spfx_command_run(commands, &context, "set scenes/other.scene.toml Solo name x"));
  CHECK(!spfx_command_run(commands, &context, "check"));
  CHECK(!spfx_command_run(commands, &context, "cook"));
  CHECK(!spfx_command_run(commands, &context, "pack x.spfxpack"));
  CHECK(!spfx_command_run(commands, &context, "export build"));
  CHECK(strstr(s.text, "needs a project") != NULL);
  // Nor any store at all.
  context = (spfx_command_context){.print = seen_line, .print_user = &s};
  s.printed[0] = 0;
  CHECK(spfx_command_run(commands, &context, "id 2"));
  CHECK_INT(strlen(s.printed), 26);
  spfx_commands_destroy(commands);
  spfx_store_destroy(store);
}

// Selected entities from several parents each go first among their own neighbours.
TEST(command_entity_move_first_keeps_each_parents_order) {
  rig r;
  rig_start(&r, "move-first");
  static const char *const made[] = {"A", "B"};
  for (int i = 0; i < 2; i++) {
    char line[200];
    snprintf(line, sizeof(line), "entity.add scenes/level1.scene.toml %s", made[i]);
    CHECK(run(&r, line));
    for (int k = 1; k <= 3; k++) {
      snprintf(line, sizeof(line), "entity.add scenes/level1.scene.toml %s%d parent=%s", made[i], k, made[i]);
      CHECK(run(&r, line));
    }
  }
  spfx_id selection[] = {at(&r, "A/A2").object, at(&r, "B/B2").object, at(&r, "A/A3").object,
                         at(&r, "B/B3").object};
  r.context.focus = r.scene;
  r.context.selection = selection;
  r.context.selection_count = 4;
  CHECK(run(&r, "entity.move first=true"));
  static const char *const order[2][3] = {{"A/A2", "A/A3", "A/A1"}, {"B/B2", "B/B3", "B/B1"}};
  for (int i = 0; i < 2; i++) {
    spfx_id children[3];
    CHECK_INT(spfx_doc_children(r.store, at(&r, made[i]), children, 3), 3);
    for (int k = 0; k < 3; k++) CHECK_INT(children[k].value, at(&r, order[i][k]).object.value);
  }
  rig_stop(&r);
}

TEST(command_set_refuses_an_unknown_project_setting) {
  rig r;
  rig_start(&r, "unknown-setting");
  CHECK(!run(&r, "set project.toml . start_scen scenes/level1.scene.toml"));
  CHECK(strstr(r.seen.text, "start_scen") != NULL);
  CHECK(run(&r, "set project.toml . export.always \"[]\""));
  CHECK(run(&r, "set project.toml . window.size \"[640, 480]\""));
  // Input actions are settings too.
  CHECK(!run(&r, "set project.toml jump kyes \"[]\""));
  CHECK(strstr(r.seen.text, "kyes") != NULL);
  CHECK(run(&r, "set project.toml jump keys \"[]\""));
  CHECK(run(&r, "set project.toml jump name leap"));
  rig_stop(&r);
}

// One that is in the file already is kept and can be changed, and check points it out.
TEST(command_check_warns_about_an_unknown_project_setting) {
  rig r;
  rig_start(&r, "unknown-setting-check");
  spfx_commands_destroy(r.commands);
  spfx_project_close(r.project);
  char full[1200];
  snprintf(full, sizeof(full), "%s/project.toml", r.root);
  char *text = read_text(full), changed[4096];
  snprintf(changed, sizeof(changed),
           "start_scen = \"x\"\n%s\n[action.1a000000000a]\nname = \"run\"\nkyes = []\n",
           strchr(text, '\n') + 1);
  char whole[4200];
  snprintf(whole, sizeof(whole), "%.*s%s", (int)(strchr(text, '\n') + 1 - text), text, changed);
  write_text(full, whole);
  SDL_free(text);
  r.project = open_project(r.root, &r.seen);
  r.store = spfx_project_store(r.project);
  r.commands = spfx_commands_create((spfx_allocator){0});
  r.context.project = r.project;
  CHECK(run(&r, "check"));
  CHECK(strstr(r.seen.codes, "project.unknown-setting") != NULL);
  CHECK(strstr(r.seen.text, "start_scen") != NULL);
  CHECK(strstr(r.seen.text, "kyes") != NULL);
  CHECK(run(&r, "set project.toml . start_scen 5"));
  rig_stop(&r);
}

TEST(command_set_of_a_name_says_the_old_name) {
  rig r;
  rig_start(&r, "set-name");
  CHECK(run(&r, "set scenes/level1.scene.toml Statue name Monument"));
  CHECK_STR(r.seen.printed, "Set name of Statue to Monument.\n");
  rig_stop(&r);
}

static int times(const char *text, const char *words) {
  int count = 0;
  for (const char *at = text; (at = strstr(at, words)) != NULL; at += strlen(words)) count++;
  return count;
}

// Opening the project said it; the check counts it and doesn't say it again.
TEST(command_check_says_each_problem_once) {
  rig r;
  rig_start(&r, "check-once");
  spfx_commands_destroy(r.commands);
  spfx_project_close(r.project);
  char from[1200], to[1200];
  snprintf(from, sizeof(from), "%s/scenes/level1.scene.toml", r.root);
  snprintf(to, sizeof(to), "%s/scenes/level1 copy.scene.toml", r.root);
  CHECK(SDL_CopyFile(from, to));
#ifndef _WIN32
  snprintf(to, sizeof(to), "%s/linked.toml", r.root);
  CHECK_INT(symlink("project.toml", to), 0);
#endif
  seen_clear(&r.seen);
  r.project = open_project(r.root, &r.seen);
  r.commands = spfx_commands_create((spfx_allocator){0});
  r.context.project = r.project;
  CHECK(!spfx_command_run(r.commands, &r.context, "check"));
  CHECK_INT(times(r.seen.codes, "project.repeated-id"), 1);
#ifndef _WIN32
  CHECK_INT(times(r.seen.codes, "project.link"), 1);
#endif
  CHECK(strstr(r.seen.text, "The project has 1 problem.") != NULL);
  // Once per command, not once for as long as the project is open: asking again lists them again.
  for (int i = 0; i < 2; i++) {
    seen_clear(&r.seen);
    CHECK(!spfx_command_run(r.commands, &r.context, "check"));
    CHECK_INT(times(r.seen.codes, "project.repeated-id"), 1);
#ifndef _WIN32
    CHECK_INT(times(r.seen.codes, "project.link"), 1);
#endif
  }
  rig_stop(&r);
}
