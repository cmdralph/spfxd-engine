// Knowing when to read the outline again, when anything else, and whether one file is saved.
#include "support.h"

#include <SDL3/SDL_timer.h>
#include <spfx/sprite.h>
#include <spfx/transform.h>
#include <stdlib.h>

typedef struct seen {
  uint64_t all, rows;
} seen;

static seen now(rig *r) {
  ses_update(r->ses, 0);
  return (seen){ses_version(r->ses), ses_outline_version(r->ses)};
}

static void only_values(rig *r, seen *before, int line) {
  seen after = now(r);
  if (after.all == before->all || after.rows != before->rows)
    test_fail(__FILE__, line, "the version %s and the outline's %s",
              after.all == before->all ? "stayed" : "changed",
              after.rows == before->rows ? "stayed" : "changed");
  *before = after;
}

static void both(rig *r, seen *before, int line) {
  seen after = now(r);
  if (after.all == before->all || after.rows == before->rows)
    test_fail(__FILE__, line, "the version %s and the outline's %s",
              after.all == before->all ? "stayed" : "changed",
              after.rows == before->rows ? "stayed" : "changed");
  *before = after;
}

TEST(the_outline_version_keeps_still_when_only_a_value_changes) {
  rig r;
  rig_start(&r, "version-value");
  seen was = now(&r), again = now(&r);
  CHECK(again.all == was.all && again.rows == was.rows);
  select_only(&r, FOX);
  was = now(&r);
  ses_view_nudge(r.ses, 1, 0, false);
  only_values(&r, &was, __LINE__);
  CHECK(ses_undo(r.ses));
  only_values(&r, &was, __LINE__);
  // From outside.
  char *text = rig_read(&r, "scenes/one.scene.toml");
  char *at = strstr(text, "transform.position = [5.0, 0.0, 0.0]");
  CHECK(at != NULL);
  memcpy(at, "transform.position = [7.0, 0.0, 0.0]", 36);
  rig_write(&r, "scenes/one.scene.toml", text);
  for (int i = 0; i < 1000 && fabsf(world_of(&r, TREES).x - 7) > 1e-3f; i++) {
    ses_update(r.ses, 0.01f);
    SDL_Delay(5);
  }
  CHECK_NEAR(world_of(&r, TREES).x, 7, 1e-3);
  only_values(&r, &was, __LINE__);
  free(text);
  rig_end(&r);
}

TEST(the_outline_version_follows_what_the_rows_say) {
  rig r;
  rig_start(&r, "version-rows");
  seen was = now(&r);
  CHECK(ses_rename(r.ses, item_of(FOX), "Vixen"));
  both(&r, &was, __LINE__);
  CHECK(ses_create(r.ses, "empty", (ses_item){0}, NULL)); // A new row.
  both(&r, &was, __LINE__);
  CHECK(ses_delete_selection(r.ses));
  both(&r, &was, __LINE__);
  CHECK(ses_move_item(r.ses, item_of(FOX), (ses_item){0}, item_of(SUN))); // Order.
  both(&r, &was, __LINE__);
  CHECK(ses_move_item(r.ses, item_of(FOX), item_of(SUN), (ses_item){0})); // Parent.
  both(&r, &was, __LINE__);
  select_only(&r, ELM);
  was = now(&r);
  CHECK(ses_remove_component(r.ses, SPFX_TYPE_SPRITE)); // Kind.
  both(&r, &was, __LINE__);
  CHECK(ses_undo(r.ses));
  both(&r, &was, __LINE__);
  // A script.
  CHECK(spfx_doc_begin(r.ses->store, "Script"));
  CHECK(spfx_doc_set(r.ses->store, ses_at(r.ses, id_of(ELM)), "script.walker.source",
                     "\"@" WALKER " scripts/walker.luau\""));
  CHECK(ses_finish(r.ses));
  both(&r, &was, __LINE__);
  // A problem at a row.
  CHECK(spfx_doc_begin(r.ses->store, "Break"));
  CHECK(spfx_doc_set(r.ses->store, ses_at(r.ses, id_of(ELM)), "script.walker.sped", "1.0"));
  CHECK(ses_finish(r.ses));
  for (int i = 0; i < 1000 && !problems_with(&r, "sped", NULL); i++) {
    ses_update(r.ses, 0.01f);
    SDL_Delay(5);
  }
  both(&r, &was, __LINE__);
  rig_end(&r);
}

TEST(a_running_script_that_renames_something_changes_the_outline_version) {
  rig r;
  rig_start_with(&r, "version-play",
                 "\n[entity." FOX "]\nname = \"Fox\"\nscript.namer.source = \"@3pm5q1nxw1rn "
                 "scripts/namer.luau\"\n\n[entity." CAMERA "]\nname = \"Camera\"\n"
                 "transform.position = [0.0, 0.0, 10.0]\ncamera.projection = \"orthographic\"\n");
  rig_write(&r, "scripts/namer.luau",
            "-- spfx:id 3pm5q1nxw1rn\nlocal fields = spfx.fields({ age = 0 })\n"
            "local Namer = { fields = fields }\n"
            "function Namer.tick(self, dt)\n"
            "    self.age += 1\n"
            "    if self.age == 20 then self.entity.name = 'Renamed' end\n"
            "    if self.age == 40 then self.entity.active = false end\n"
            "end\nreturn Namer\n");
  rig_close(&r);
  rig_open(&r);
  rig_ready(&r);
  rig_play(&r);
  CHECK(ses_play_start(r.ses));
  rig_playing(&r);
  seen was = now(&r);
  rig_frames(&r, 2);
  only_values(&r, &was, __LINE__); // A tick may change any value.
  ses_row row = {0};
  rig_frames(&r, 30);
  CHECK(ses_children(r.ses, (ses_item){0}, &row, 1) >= 1);
  CHECK_STR(row.name, "Renamed");
  both(&r, &was, __LINE__);
  rig_frames(&r, 30);
  CHECK(ses_children(r.ses, (ses_item){0}, &row, 1) >= 1);
  CHECK(!row.active);
  both(&r, &was, __LINE__);
  // While paused nothing happens.
  ses_play_pause(r.ses, true);
  was = now(&r);
  rig_frames(&r, 10);
  seen paused = now(&r);
  CHECK(paused.all == was.all && paused.rows == was.rows);
  ses_play_stop(r.ses);
  rig_end(&r);
}

TEST(a_file_knows_whether_it_is_saved) {
  rig r;
  rig_start(&r, "file-unsaved");
  CHECK(!ses_file_unsaved(r.ses, id_of(SCENE)));
  CHECK(!ses_file_unsaved(r.ses, id_of(STONE)));
  CHECK(!ses_file_unsaved(r.ses, (spfx_id){0}));
  CHECK(ses_rename(r.ses, item_of(FOX), "Vixen"));
  CHECK(ses_file_unsaved(r.ses, id_of(SCENE)));
  CHECK(!ses_file_unsaved(r.ses, id_of(SECOND)));
  CHECK(ses_save(r.ses));
  CHECK(!ses_file_unsaved(r.ses, id_of(SCENE)));
  rig_end(&r);
}

TEST(the_time_of_a_game_stops_with_it) {
  rig r;
  rig_start(&r, "play-time");
  CHECK_NEAR(ses_play_time(r.ses), 0, 0);
  rig_play(&r);
  CHECK(ses_play_start(r.ses));
  rig_playing(&r);
  double started = ses_play_time(r.ses);
  rig_frames(&r, 30);
  double ran = ses_play_time(r.ses);
  CHECK_NEAR(ran - started, 0.5, 0.05);
  ses_play_pause(r.ses, true);
  rig_frames(&r, 2);
  double paused = ses_play_time(r.ses);
  rig_frames(&r, 30);
  CHECK_NEAR(ses_play_time(r.ses), paused, 1e-9);
  ses_play_step(r.ses);
  rig_frames(&r, 2);
  CHECK_NEAR(ses_play_time(r.ses) - paused, 1.0 / 60, 1e-4);
  ses_play_stop(r.ses);
  CHECK_NEAR(ses_play_time(r.ses), 0, 0);
  rig_end(&r);
}
