// What scripts print: when, where and how often, over two plays, and how it goes away again.
#include "support.h"

#include <time.h>

#define TALKER_ID "3pm5q1nxw1rn"

static const char PLAYED[] =
    "\n[entity." FOX "]\nname = \"Fox\"\nscript.talker.source = \"@" TALKER_ID " scripts/talker.luau\"\n"
    "\n[entity." CAMERA "]\nname = \"Camera\"\ntransform.position = [0.0, 0.0, 10.0]\n"
    "camera.projection = \"orthographic\"\ncamera.height = 18.75\n";

static const char TALKER[] = "-- spfx:id " TALKER_ID "\nlocal Talker = {}\n"
                             "function Talker.start(self)\n    print(\"Good evening\")\nend\n"
                             "function Talker.tick(self, dt)\n    print(\"Step\")\nend\n"
                             "return Talker\n";

static void start(rig *r, const char *name) {
  rig_start_with(r, name, PLAYED);
  rig_write(r, "scripts/talker.luau", TALKER);
  rig_close(r);
  rig_open(r);
  rig_ready(r);
  rig_play(r);
}

static void play(rig *r) {
  CHECK(ses_play_start(r->ses));
  rig_playing(r);
}

// How many printed lines say this, and the last of them.
static int printed(rig *r, const char *what, bool earlier, ses_problem *out) {
  ses_problem all[16];
  size_t count = ses_problems(r->ses, all, 16);
  int found = 0;
  for (size_t i = 0; i < count && i < 16; i++)
    if (all[i].printed && all[i].earlier == earlier && !strcmp(all[i].what, what)) {
      *out = all[i];
      found++;
    }
  return found;
}

TEST(a_printed_line_says_when_where_and_how_often) {
  rig r;
  start(&r, "printed-line");
  play(&r);
  rig_frames(&r, 60);
  ses_problem line;
  CHECK_INT(printed(&r, "Good evening", false, &line), 1);
  CHECK_INT(line.count, 1);
  CHECK_NEAR(line.time, 0, 0.05);
  CHECK_STR(line.where, "talker.luau, line 4");
  CHECK_INT(printed(&r, "Step", false, &line), 1);
  CHECK(line.count > 30);
  CHECK(line.time > 0.5 && line.time <= ses_play_time(r.ses));
  CHECK_INT(line.line, 7);
  rig_end(&r);
}

TEST(what_the_play_before_printed_stays_for_one_more_play) {
  rig r;
  start(&r, "printed-twice");
  play(&r);
  rig_frames(&r, 60);
  ses_play_stop(r.ses);
  ses_problem line;
  CHECK_INT(printed(&r, "Step", false, &line), 1); // Still the last play's.
  int before = line.count;
  play(&r);
  CHECK_INT(printed(&r, "Good evening", true, &line), 1);
  CHECK_INT(printed(&r, "Good evening", false, &line), 1);
  CHECK_NEAR(line.time, 0, 0.05); // Not counted from the play before.
  rig_frames(&r, 10);
  ses_problem old;
  CHECK_INT(printed(&r, "Step", true, &old), 1);
  CHECK_INT(old.count, before);
  CHECK_INT(printed(&r, "Step", false, &line), 1);
  CHECK(line.count < before);
  CHECK(line.key != old.key);
  ses_play_stop(r.ses);
  play(&r);
  CHECK_INT(printed(&r, "Good evening", true, &line), 1); // Of the second play. The first one's is gone.
  CHECK_INT(printed(&r, "Good evening", false, &line), 1);
  rig_end(&r);
}

TEST(printed_lines_can_be_cleared_and_problems_stay) {
  rig r;
  start(&r, "printed-clear");
  CHECK(!ses_clear_notes(r.ses));
  play(&r);
  rig_frames(&r, 5);
  ses_problem line;
  CHECK_INT(printed(&r, "Step", false, &line), 1);
  spfx_diag_sink diag = ses_diag(r.ses);
  diag.fn(diag.user, &(spfx_diag){.severity = SPFX_ERROR, .code = "test.wrong", .message = "It broke."});
  size_t count = ses_problems(r.ses, NULL, 0);
  uint64_t version = ses_version(r.ses);
  CHECK(ses_clear_notes(r.ses));
  CHECK(ses_version(r.ses) != version);
  CHECK_INT(ses_problems(r.ses, NULL, 0), (int)count - 2);
  CHECK_INT(printed(&r, "Step", false, &line), 0);
  rig_frames(&r, 5);
  CHECK_INT(printed(&r, "Step", false, &line), 1); // The game goes on printing.
  CHECK(line.count <= 6);
  rig_end(&r);
}

static bool noted(rig *r, const char *what, ses_problem *out) {
  ses_problem all[16];
  size_t count = ses_problems(r->ses, all, 16);
  for (size_t i = 0; i < count && i < 16; i++)
    if (all[i].severity == SPFX_NOTE && !all[i].printed && !strcmp(all[i].what, what)) {
      *out = all[i];
      return true;
    }
  return false;
}

TEST(only_what_a_script_printed_is_a_printed_line) {
  rig r;
  start(&r, "printed-notes");
  play(&r);
  rig_frames(&r, 5);
  spfx_diag_sink diag = ses_diag(r.ses);
  diag.fn(diag.user, &(spfx_diag){.severity = SPFX_NOTE,
                                  .code = "script.field-removed",
                                  .message = "This field is gone.",
                                  .hint = "Its values stay in the scene."});
  diag.fn(diag.user, &(spfx_diag){.severity = SPFX_NOTE,
                                  .code = "gfx.software-driver",
                                  .message = "The processor draws the graphics, which is slow."});
  ses_problem note, line;
  CHECK(noted(&r, "This field is gone.", &note));
  CHECK_STR(note.hint, "Its values stay in the scene.");
  CHECK_INT(printed(&r, "This field is gone.", false, &line), 0);
  ses_play_stop(r.ses);
  play(&r); // It was about the play before, which is no longer spoken of but for what it printed.
  CHECK(!noted(&r, "This field is gone.", &note));
  CHECK_INT(printed(&r, "Good evening", true, &line), 1);
  CHECK(noted(&r, "The processor draws the graphics, which is slow.", &note));
  ses_play_stop(r.ses);
  diag.fn(diag.user,
          &(spfx_diag){.severity = SPFX_NOTE, .code = "save.backup", .message = "A copy was made."});
  CHECK(ses_can_clear_notes(r.ses));
  CHECK(ses_clear_notes(r.ses));
  CHECK(!noted(&r, "A copy was made.", &note));
  CHECK_INT(printed(&r, "Good evening", false, &line), 0);
  CHECK(noted(&r, "The processor draws the graphics, which is slow.", &note)); // As true as before.
  CHECK(!ses_can_clear_notes(r.ses));
  rig_end(&r);
}

static int minute_now(void) {
  time_t now = time(NULL);
  struct tm local;
#ifdef _WIN32
  localtime_s(&local, &now);
#else
  localtime_r(&now, &local);
#endif
  return local.tm_hour * 60 + local.tm_min;
}

TEST(a_play_knows_the_time_of_day_it_began) {
  rig r;
  start(&r, "printed-clock");
  CHECK_INT(ses_played_at(r.ses), -1);
  int before = minute_now();
  play(&r);
  int at = ses_played_at(r.ses), after = minute_now();
  CHECK(at == before || at == after);
  ses_play_stop(r.ses);
  CHECK_INT(ses_played_at(r.ses), at);
  rig_end(&r);
}
