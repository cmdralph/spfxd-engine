// New versions of running scripts: the table in docs/modules/scripting.md, section 8, row by row.
#include "script_run/rig.h"

// ---- What a file declares ----

TEST(load_state_and_need_wherever_the_table_is_kept) {
#define DECLARED "spfx.fields({ hits = spfx.state(0), sprite = spfx.need.sprite })"
  static const char *const files[] = {"local fields = " DECLARED " local T = { fields = fields }",
                                      "local fields = " DECLARED " local T = {}",
                                      "local T = {} local _ = " DECLARED " T.fields = 5"};
  for (int i = 0; i < BAS_COUNT(files); i++) {
    rig r;
    rig_open(&r);
    char source[1024];
    snprintf(
        source, sizeof(source),
        "%s function T.tick(self) self.hits += 1 self.sprite.layer = self.hits print(self.hits) end return T",
        files[i]);
    CHECK(rig_load(&r, (payload_desc){.id = 1, .needs = {"sprite"}}, source, NULL));
    spfx_entity e = rig_spawn(&r, "A", 1);
    rig_tick(&r, 2);
    CHECK_PRINTED(&r, "1 2");
    const spfx_sprite *sprite = spfx_get(r.world, e, spfx_type_named(r.world, "sprite"));
    CHECK(sprite && sprite->layer == 2);
    rig_close(&r);
  }
}

// ---- Scripts stopped by a limit ----

TEST(reload_runs_a_start_again_that_was_stopped) {
  rig r;
  rig_open_with(&r, NULL, (spfx_scripts_desc){.step_limit = 10000, .time_limit_ms = 20000});
  payload_desc desc = {.id = 1, .fields = {NUMBER_FIELD("loops", 0), NUMBER_FIELD("hp", 1)}};
  CHECK(rig_load(&r, desc,
                 "local T = {} function T.start(self) print('start', self.entity) self.hp += 1\n"
                 " self:run(function() while true do wait() print('old') end end)\n"
                 " while self.loops == 1 do end end return T",
                 NULL));
  spfx_entity all[3];
  for (int i = 0; i < 3; i++) all[i] = rig_spawn(&r, (const char *[]){"A", "B", "C"}[i], 1);
  rig_set_number(&r, all[1], 1, "loops", 1);
  rig_tick(&r, 1);
  CHECK_INT(rig_reports(&r, "script.too-long"), 1);
  r.count = 0;
  rig_tick(&r, 3);
  CHECK_QUIET(&r); // Stopped for all of them, and C has not begun.
  static const char fixed[] = "local T = {} function T.start(self) print('again', self.entity) end return T";
  CHECK(rig_load(&r, desc, fixed, NULL));
  CHECK_INT(rig_reports(&r, "script.start-not-run"), 1);
  CHECK(strstr(rig_find(&r, "script.start-not-run")->message, "1 object") != NULL); // A alone.
  r.count = 0;
  rig_tick(&r, 1);
  // B again, with its values but without the sequence its first try had begun. A's goes on.
  CHECK_PRINTED(&r, "again B again C old");
  CHECK_NEAR(rig_number(&r, all[1], 1, "hp"), 2, 0);
  CHECK(rig_load(&r, desc, fixed, NULL));
  r.count = 0;
  rig_tick(&r, 1);
  CHECK_PRINTED(&r, "old"); // Only once.
  rig_close(&r);
}

TEST(resume_runs_a_start_again_that_was_stopped) {
  rig r;
  rig_open_with(&r, NULL, (spfx_scripts_desc){.step_limit = 10000, .time_limit_ms = 20000});
  CHECK(rig_load(
      &r, (payload_desc){.id = 1, .fields = {NUMBER_FIELD("loops", 1)}},
      "local T = {} function T.start(self) wait() while self.loops == 1 do end print('ready') end return T",
      NULL));
  spfx_entity e = rig_spawn(&r, "A", 1);
  rig_tick(&r, 2);
  CHECK_INT(rig_reports(&r, "script.too-long"), 1);
  r.count = 0;
  rig_set_number(&r, e, 1, "loops", 0);
  spfx_scripts_resume(r.scripts, (spfx_id){1});
  rig_tick(&r, 2);
  CHECK_PRINTED(&r, "ready");
  rig_close(&r);
}
