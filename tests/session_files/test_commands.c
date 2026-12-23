// Commands, other programs that files open in, and what a sheet of events reads like.
#include "session/support.h"

#include <SDL3/SDL.h>
#include <stdlib.h>

// ---- Commands ----

TEST(typing_undo_without_an_open_scene_changes_nothing) {
  rig r;
  rig_start(&r, "undo-nowhere");
  CHECK(spfx_doc_set(r.ses->store, (spfx_at){id_of(SCENE), id_of(FOX)}, "name", "\"Vixen\""));
  CHECK(ses_open_scene(r.ses, id_of(SECOND)));
  CHECK(ses_save(r.ses));
  rig_remove(&r, "scenes/two.scene.toml");
  wait_for(&r, "is gone", 1);
  CHECK(!ses_run(r.ses, "undo", NULL, NULL));
  CHECK(!ses_run(r.ses, "redo", NULL, NULL));
  CHECK(!ses_unsaved(r.ses));
  CHECK(ses_open_scene(r.ses, id_of(SCENE)));
  CHECK(ses_run(r.ses, "undo", NULL, NULL));
  CHECK(ses_unsaved(r.ses));
  rig_end(&r);
}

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
  SDL_unsetenv_unsafe("SPFX_EDITOR");
  rig_end(&r);
}
#endif

TEST(an_editor_that_is_not_there_is_said) {
  rig r;
  rig_start(&r, "no-editor");
  CHECK(SDL_setenv_unsafe("SPFX_EDITOR", "/no/such/program {file}", 1) == 0);
  CHECK_STR(ses_wanted_editor(r.ses), "/no/such/program {file}"); // Also set while the program runs.
  CHECK(!ses_open_outside(r.ses, id_of(WALKER), 0));
  CHECK_INT(problems_with(&r, "No program could be started", NULL), 1);
  SDL_unsetenv_unsafe("SPFX_EDITOR");
  CHECK(ses_wanted_editor(r.ses) == NULL);
  rig_end(&r);
}

TEST(a_word_for_a_batch_file_holds_nothing_that_cmd_would_expand) {
  CHECK(ses_batch_can_take("C:\\games\\my game (2)\\scripts\\a&b^c.luau:7"));
  CHECK(ses_batch_can_take("-g"));
  CHECK(!ses_batch_can_take("C:\\%TEMP%\\walker.luau"));
  CHECK(!ses_batch_can_take("a\" & del b & \".luau"));
  CHECK(!ses_batch_can_take("!path!.luau"));
  CHECK(!ses_batch_can_take("two\nlines"));
}

// ---- Event sheets ----

#define RULES "5s9vfeb62khg"

TEST(a_sheet_reads_as_sentences) {
  rig r;
  rig_start(&r, "sheet");
  rig_write(&r, "sheets/rules.sheet.toml",
            "spfx = \"sheet 1\"\nid = \"" RULES "\"\n"
            "\n[variable.000000000v01]\nname = \"score\"\nvalue = 0\n"
            "\n[row.1111111111r1]\n"
            "\n[do.222222222a01]\nparent = \"1111111111r1\"\nop = \"add\"\ntarget = \"score\"\nvalue = 1\n"
            "\n[if.222222222c01]\nparent = \"1111111111r1\"\nop = \"compare\"\nleft = \"score\"\n"
            "is = \"<\"\nright = \"7\"\n"
            "\n[row.1111111111r2]\nparent = \"1111111111r1\"\n"
            "\n[row.1111111111r3]\n");
  rig_close(&r);
  rig_open(&r);
  ses_sheet_line line[8] = {0};
  static const struct {
    const char *object;
    ses_sheet_part part;
    int row;
  } wanted[] = {
      {"1111111111r1", SES_SHEET_ROW, 1},
      {"222222222c01", SES_SHEET_CONDITION, 1}, // Before what then happens, though later in the file.
      {"222222222a01", SES_SHEET_ACTION, 1},
      {"1111111111r2", SES_SHEET_ROW, 2},
      {"1111111111r3", SES_SHEET_ROW, 3}};
  CHECK_INT(ses_sheet(r.ses, id_of(RULES), line, 8), 5);
  for (int i = 0; i < 5; i++) {
    CHECK_INT(line[i].at.doc.value, id_of(RULES).value);
    CHECK_INT(line[i].at.object.value, id_of(wanted[i].object).value);
    CHECK_INT(line[i].part, wanted[i].part);
    CHECK_INT(line[i].row, wanted[i].row);
    CHECK_INT(line[i].problems, 0);
  }
  CHECK(strstr(line[1].sentence, "score") != NULL && strstr(line[1].sentence, "7") != NULL);
  CHECK_STR(line[4].sentence, "Always: do nothing yet.");
  // Problems count where they are: at a block, or at the row whose number is all that's known.
  spfx_diag d = {.severity = SPFX_ERROR, .code = "sheet.wrong", .message = "Wrong.", .asset = id_of(RULES)};
  spfx_diag_sink sink = ses_diag(r.ses);
  d.object = id_of("222222222a01");
  sink.fn(sink.user, &d);
  d.object = (spfx_id){0};
  d.line = 3;
  sink.fn(sink.user, &d);
  CHECK_INT(ses_sheet(r.ses, id_of(RULES), line, 8), 5);
  for (int i = 0; i < 5; i++) CHECK_INT(line[i].problems, i == 2 || i == 4);
  // Fewer lines than there are, and what isn't a sheet.
  CHECK_INT(ses_sheet(r.ses, id_of(RULES), line, 2), 5);
  CHECK_INT(ses_sheet(r.ses, id_of(RULES), NULL, 0), 5);
  CHECK_INT(ses_sheet(r.ses, id_of(SCENE), line, 8), 0);
  CHECK_INT(ses_sheet(r.ses, (spfx_id){0}, line, 8), 0);
  rig_end(&r);
}
