// Problems as one line each, repairs, commands and other programs.
#include "support.h"

#include <SDL3/SDL.h>
#include <stdlib.h>

#define CLUMSY_ID "3pm5q1nxw1rn"

static size_t list(rig *r, ses_problem *out, size_t max) {
  ses_update(r->ses, 0);
  return ses_problems(r->ses, out, max);
}

TEST(the_same_problem_is_one_line_with_a_count) {
  rig r;
  rig_start(&r, "count");
  spfx_diag_sink sink = ses_diag(r.ses);
  spfx_diag d = {.severity = SPFX_ERROR,
                 .code = "script.error",
                 .message = "You used `.x` on something that is nil.",
                 .path = "scripts/walker.luau",
                 .asset = id_of(WALKER),
                 .line = 12};
  for (int i = 0; i < 500; i++) {
    char message[64];
    snprintf(message, sizeof(message), "It broke at %d.", i); // Other words, same place.
    d.message = message;
    sink.fn(sink.user, &d);
  }
  ses_problem p[4];
  CHECK_INT(list(&r, p, 4), 1);
  CHECK_INT(p[0].count, 500);
  CHECK_STR(p[0].what, "It broke at 499.");
  CHECK_STR(p[0].where, "walker.luau, line 12");
  CHECK_INT(p[0].line, 12);
  CHECK(p[0].hint == NULL && p[0].fix == NULL);
  uint64_t key = p[0].key;
  d.line = 13;
  d.message = "Something else.";
  sink.fn(sink.user, &d);
  CHECK_INT(list(&r, p, 4), 2);
  CHECK_INT(p[0].key, key);
  CHECK(p[1].key != key);
  // What is printed differs by its words, wherever it comes from.
  d = (spfx_diag){.severity = SPFX_NOTE, .code = "script.print", .asset = id_of(WALKER), .line = 3};
  d.message = "one";
  sink.fn(sink.user, &d);
  sink.fn(sink.user, &d);
  d.message = "two";
  sink.fn(sink.user, &d);
  CHECK_INT(list(&r, p, 4), 4);
  CHECK_INT(p[2].count, 2);
  CHECK_INT(p[2].severity, SPFX_NOTE);
  CHECK_STR(p[3].what, "two");
  rig_end(&r);
}

TEST(a_flood_of_different_problems_ends_somewhere) {
  rig r;
  rig_start(&r, "flood");
  spfx_diag_sink sink = ses_diag(r.ses);
  spfx_diag d = {.severity = SPFX_ERROR, .code = "script.error", .message = "Broken.", .asset = id_of(WALKER)};
  sink.fn(sink.user, &d);
  for (int i = 0; i < 3000; i++) {
    char message[64];
    snprintf(message, sizeof(message), "line %d", i);
    sink.fn(sink.user, &(spfx_diag){.severity = SPFX_NOTE, .code = "script.print", .message = message});
  }
  CHECK(ses_problems(r.ses, NULL, 0) <= 1000);
  CHECK_INT(problems_with(&r, "Broken.", NULL), 1); // Errors outlive what was printed.
  rig_end(&r);
}

TEST(a_script_that_fails_in_every_tick_is_one_line) {
  rig r;
  rig_start_with(&r, "failing",
                 "\n[entity." FOX "]\nname = \"Fox\"\nscript.clumsy.source = \"@" CLUMSY_ID
                 " scripts/clumsy.luau\"\n"
                 "\n[entity." OAK "]\nname = \"Oak\"\nscript.clumsy.source = \"@" CLUMSY_ID
                 " scripts/clumsy.luau\"\n");
  rig_write(&r, "scripts/clumsy.luau",
            "-- spfx:id " CLUMSY_ID "\nlocal Clumsy = {}\n\nfunction Clumsy.start(self)\n"
            "    print(\"here\")\nend\n\nfunction Clumsy.tick(self, dt)\n    error(\"I fell.\")\nend\n\n"
            "return Clumsy\n");
  rig_close(&r);
  rig_open(&r);
  rig_ready(&r);
  rig_play(&r);
  char *before = scene_text(&r);
  CHECK(ses_play_start(r.ses));
  for (int i = 0; i < 2000 && ses_play_state(r.ses) != SES_PLAYING; i++) rig_frames(&r, 1);
  Uint64 end = SDL_GetTicks() + 2500; // The runtime counts what repeats once a second.
  while (SDL_GetTicks() < end) {
    rig_frames(&r, 10);
    SDL_Delay(10);
  }
  ses_problem fell = {0}, here = {0};
  CHECK_INT(problems_with(&r, "I fell.", &fell), 1);
  CHECK(fell.count > 100);
  CHECK_STR(fell.where, "clumsy.luau, line 9");
  CHECK_INT(fell.severity, SPFX_ERROR);
  CHECK_INT(problems_with(&r, "here", &here), 1);
  CHECK_INT(here.count, 2);
  CHECK_INT(here.severity, SPFX_NOTE);
  CHECK_INT(problems_with(&r, "The same thing happened", NULL), 0);
  CHECK_INT(problems_with(&r, "Called from", NULL), 0);
  ses_row row = {0};
  CHECK(ses_row_of(r.ses, fell.item, &row));
  CHECK_INT(row.problems, 1);
  ses_play_stop(r.ses);
  CHECK_INT(problems_with(&r, "I fell.", NULL), 1); // To be read after the game.
  char *after = scene_text(&r);
  CHECK_STR(after, before);
  free(after);
  free(before);
  CHECK(ses_play_start(r.ses)); // The next play starts with a clean list.
  CHECK_INT(problems_with(&r, "I fell.", NULL), 0);
  rig_end(&r);
}

// ---- Missing files ----

TEST(a_missing_file_can_be_replaced_by_a_similar_one) {
  rig r;
  rig_start_with(&r, "fix",
                 "\n[entity." FOX "]\nname = \"Fox\"\nsprite.image = \"@3pm5q1nxw1rn art/stones.png\"\n"
                 "\n[entity." OAK "]\nname = \"Oak\"\nsprite.image = \"@2vgs9zm5h3bv art/waterfall.png\"\n");
  char *before = scene_text(&r);
  ses_problem p[4] = {0};
  CHECK_INT(list(&r, p, 4), 2);
  size_t fox = p[0].item.id.value == id_of(FOX).value ? 0 : 1;
  CHECK_STR(p[fox].where, "one, Fox");
  CHECK_STR(p[fox].fix, "Use stone.png");
  CHECK(p[fox].hint != NULL);
  CHECK(p[1 - fox].fix == NULL); // Nothing is close enough to a waterfall.
  CHECK(!ses_fix_problem(r.ses, 1 - fox));
  CHECK(!ses_fix_problem(r.ses, 99));
  ses_row row = {0};
  CHECK(ses_row_of(r.ses, item_of(FOX), &row));
  CHECK_INT(row.problems, 1);
  CHECK(ses_go_to_problem(r.ses, fox));
  CHECK_STR(only_selected(&r), "Fox");
  CHECK(!ses_go_to_problem(r.ses, 99));
  CHECK(ses_fix_problem(r.ses, fox));
  CHECK_INT(list(&r, p, 4), 1);
  CHECK(ses_row_of(r.ses, item_of(FOX), &row));
  CHECK_INT(row.problems, 0);
  CHECK_UNDO(&r, before, "Use stone.png");
  CHECK(ses_undo(r.ses));
  CHECK_INT(list(&r, p, 4), 2); // Undone, it is missing again.
  free(before);
  rig_end(&r);
}

TEST(a_file_that_comes_back_solves_its_problem) {
  rig r;
  rig_start(&r, "back");
  char *stone = NULL;
  size_t size = 0;
  char path[1024];
  snprintf(path, sizeof(path), "%s/art/stone.png", r.root);
  stone = SDL_LoadFile(path, &size);
  char *meta = rig_read(&r, "art/stone.png.meta.toml");
  rig_remove(&r, "art/stone.png");
  rig_remove(&r, "art/stone.png.meta.toml");
  size_t count = 0;
  for (int i = 0; i < 1000 && count != 3; i++) {
    ses_update(r.ses, 0.01f);
    count = problems_with(&r, "isn't in the project", NULL);
    SDL_Delay(5);
  }
  CHECK_INT(count, 3); // Fox, Oak and Elm.
  rig_write(&r, "art/stone.png.meta.toml", meta);
  CHECK(SDL_SaveFile(path, stone, size));
  for (int i = 0; i < 1000 && count != 0; i++) {
    ses_update(r.ses, 0.01f);
    count = problems_with(&r, "isn't in the project", NULL);
    SDL_Delay(5);
  }
  CHECK_INT(count, 0);
  SDL_free(stone);
  free(meta);
  rig_end(&r);
}

TEST(a_warning_goes_when_its_line_is_repaired) {
  rig r;
  rig_start_with(&r, "repair",
                 "\n[entity." FOX "]\nname = \"Fox\"\nlight.energy = -4.0\ncamera.height = 5.0\n");
  ses_problem bad = {0};
  CHECK_INT(problems_with(&r, "light.energy", &bad), 1);
  CHECK_STR(bad.where, "one, Fox");
  CHECK(bad.line > 0);
  spfx_property p;
  select_only(&r, FOX);
  CHECK(property_of(&r, "camera.height", &p));
  CHECK(ses_property_set(r.ses, &p, &(float){6}, SES_EDIT_DONE));
  CHECK_INT(problems_with(&r, "light.energy", NULL), 1); // Another line of the same thing.
  CHECK(property_of(&r, "light.energy", &p));
  CHECK(ses_property_set(r.ses, &p, &(float){2}, SES_EDIT_DONE));
  CHECK_INT(problems_with(&r, "light.energy", NULL), 0);
  CHECK(ses_undo(r.ses));
  CHECK_INT(problems_with(&r, "light.energy", NULL), 1);
  rig_end(&r);
}

// ---- Commands ----

typedef struct printed {
  char text[512];
} printed;

static void take_line(void *user, const char *line) {
  printed *p = user;
  size_t used = strlen(p->text);
  snprintf(p->text + used, sizeof(p->text) - used, "%s\n", line);
}

static bool fails(spfx_call *call) {
  return spfx_call_fail(call, "It can't be done.", NULL);
}

static bool tells(spfx_call *call) {
  spfx_at at = spfx_call_object(call, "thing");
  char id[SPFX_ID_TEXT_SIZE];
  spfx_id_format(at.object, id);
  spfx_call_print(call, id);
  return true;
}

TEST(commands_work_on_the_selection) {
  static const spfx_command tell = {.name = "test.tell",
                                    .title = "Tell",
                                    .summary = "Prints the selected thing.",
                                    .example = "",
                                    .params = {{"thing", SPFX_PARAM_OBJECT, false, "What to tell."}},
                                    .run = tells};
  static const spfx_command fail = {.name = "test.fail",
                                    .title = "Fail",
                                    .summary = "Fails.",
                                    .example = "",
                                    .flags = SPFX_COMMAND_EDITS,
                                    .run = fails};
  rig r;
  rig_start(&r, "commands");
  CHECK(spfx_commands_add(ses_commands(r.ses), &tell));
  CHECK(spfx_commands_add(ses_commands(r.ses), &fail));
  select_only(&r, OAK);
  printed p = {0};
  CHECK(ses_run(r.ses, "  test.tell", take_line, &p));
  CHECK_STR(p.text, OAK "\n");
  CHECK(!ses_run(r.ses, "test.fail", NULL, NULL));
  CHECK(ses_undo_label(r.ses) == NULL);
  CHECK(!ses_run(r.ses, "test.nothing", NULL, NULL));
  CHECK(!ses_run(r.ses, "", NULL, NULL));
  CHECK(!ses_run(r.ses, NULL, NULL, NULL));
  // A drag in progress ends before the command begins its own step.
  press(&r, 400, 300);
  move(&r, 432, 300);
  CHECK(ses_run(r.ses, "test.tell", NULL, NULL));
  CHECK_STR(ses_undo_label(r.ses), "Move Fox");
  rig_play(&r);
  CHECK(ses_play_start(r.ses));
  CHECK(!ses_run(r.ses, "test.fail", NULL, NULL));
  CHECK_INT(problems_with(&r, "isn't possible while playing", NULL), 1);
  rig_end(&r);
}

// ---- Other programs ----

#ifndef _WIN32
TEST(opens_scripts_in_the_named_editor) {
  rig r;
  rig_start(&r, "editor");
  char script[1100], told[1100], command[2400];
  snprintf(script, sizeof(script), "%s/editor.sh", r.base);
  snprintf(told, sizeof(told), "%s/told.txt", r.base);
  static const char body[] = "#!/bin/sh\nprintf '%s|' \"$@\" > \"$1.part\"\nmv \"$1.part\" \"$1\"\n";
  CHECK(SDL_SaveFile(script, body, sizeof(body) - 1));
  snprintf(command, sizeof(command), "/bin/sh \"%s\" \"%s\" -g {file}:{line} \"two words\"", script, told);
  CHECK(SDL_setenv_unsafe("SPFX_EDITOR", command, 1) == 0);
  CHECK(ses_open_outside(r.ses, id_of(WALKER), 7));
  char *text = NULL;
  for (int i = 0; i < 1000 && !text; i++) {
    text = SDL_LoadFile(told, NULL);
    if (!text) SDL_Delay(5);
  }
  char wanted[2400];
  snprintf(wanted, sizeof(wanted), "%s|-g|%s/scripts/walker.luau:7|two words|", told, r.root);
  CHECK_STR(text, wanted);
  SDL_free(text);
  // Nothing but text that a person writes, and nothing that isn't there.
  CHECK(!ses_open_outside(r.ses, id_of(STONE), 0));
  CHECK(!ses_open_outside(r.ses, id_of(SCENE), 0));
  CHECK(!ses_open_outside(r.ses, (spfx_id){0}, 0));
  CHECK(SDL_setenv_unsafe("SPFX_EDITOR", "/no/such/program {file}", 1) == 0);
  CHECK(!ses_open_outside(r.ses, id_of(WALKER), 0));
  CHECK_INT(problems_with(&r, "No program could be started", NULL), 1);
  SDL_unsetenv_unsafe("SPFX_EDITOR");
  rig_end(&r);
}
#endif
