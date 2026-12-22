// Ticks: what runs, in what order, and for which entities.
#include "script_run/rig.h"

TEST(schedule_start_runs_once_before_tick) {
  rig r;
  rig_open(&r);
  payload_desc desc = {.id = 1, .fields = {NUMBER_FIELD("started_at", -1), NUMBER_FIELD("ticks", 0)}};
  CHECK(rig_load(&r, desc,
                 "local T = {}\n"
                 "function T.start(self) self.started_at = self.ticks; self.entity.x = 10 end\n"
                 "function T.tick(self, dt) self.ticks += 1; self.entity.x += dt * 60 end\n"
                 "return T\n",
                 NULL));
  spfx_entity e = rig_spawn(&r, "Coin", 1);
  rig_tick(&r, 3);
  CHECK_NEAR(rig_number(&r, e, 1, "started_at"), 0, 0);
  CHECK_NEAR(rig_number(&r, e, 1, "ticks"), 3, 0);
  CHECK_NEAR(spfx_transform_get(r.world, e)->position.x, 13, 1e-5);
  CHECK_QUIET(&r);
  rig_close(&r);
}
