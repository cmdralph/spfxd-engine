// Calls from C into scripts, also from inside a script that is calling C.
#include "script_run/rig.h"

typedef struct late_call {
  rig r;
  spfx_entity made, by;
  bool ok;
} late_call;

// What a program does that spawns a thing and lets its script set it up, all in one call from a script.
static bool spawn_and_call(void *user, const char *name, spfx_script_press press) {
  (void)press;
  late_call *c = user;
  if (c->made.id) return false;
  c->made = rig_spawn(&c->r, "New", strtoull(name, NULL, 10));
  c->ok = spfx_script_call(c->r.scripts, c->made, (spfx_id){strtoull(name, NULL, 10)}, "init", NULL, 0, NULL);
  return true;
}

static void open_late(late_call *c) {
  *c = (late_call){0};
  rig_open_with(&c->r, NULL, (spfx_scripts_desc){.host = {.user = c, .action = spawn_and_call}});
  static const char thing[] = "local T = {} function T.init(self) print('init', self.entity) end\n"
                              "function T.start(self) print('start', self.entity) end\n"
                              "function T.tick(self) print('tick', self.entity) end\n"
                              "function T.frame(self) print('frame', self.entity) end return T";
  CHECK(rig_load(&c->r, (payload_desc){.id = 2, .order = 1, .path = "scripts/thing.luau"}, thing, NULL));
}

TEST(call_on_an_entity_made_in_this_tick) {
  // The caller runs before the called script, or is it itself; from `tick` or from `start`.
  static const char *const callers[] = {
      "local T = {} function T.tick(self) if not self.done then self.done = true input.pressed('2') end end "
      "return T",
      "local T = {} function T.start(self) input.pressed('2') end return T",
      "local T = {} function T.frame(self) if not self.done then self.done = true input.pressed('2') end end "
      "return T"};
  for (int i = 0; i < BAS_COUNT(callers); i++) {
    late_call c;
    open_late(&c);
    CHECK(rig_load(&c.r, (payload_desc){.id = 1, .fields = {{.name = "done", .kind = SPFX_KIND_BOOL}}},
                   callers[i], NULL));
    rig_spawn(&c.r, "Old", 2);
    c.by = rig_spawn(&c.r, "Caller", 1);
    rig_tick(&c.r, 1);
    if (i == 2) {
      c.r.count = 0;
      rig_frame(&c.r);
    }
    CHECK(c.ok);
    // It runs at once and joins the others at the next tick or frame.
    CHECK_PRINTED(&c.r, i == 0   ? "start Old start New init New tick Old"
                        : i == 1 ? "start New init New start Old tick Old"
                                 : "start New init New frame Old frame New");
    rig_tick(&c.r, 1);
    CHECK_PRINTED(&c.r, "tick Old tick New");
    rig_close(&c.r);
  }
}

TEST(call_on_a_new_entity_of_the_script_that_runs) {
  late_call c;
  open_late(&c);
  CHECK(rig_load(&c.r, (payload_desc){.id = 3, .order = 2, .path = "scripts/self.luau"},
                 "local T = {} function T.init(self) print('init', self.entity) end\n"
                 "function T.tick(self) print('tick', self.entity) input.pressed('3') end return T",
                 NULL));
  rig_spawn(&c.r, "Old", 3);
  rig_tick(&c.r, 1);
  CHECK(c.ok);
  CHECK_PRINTED(&c.r, "tick Old init New");
  rig_tick(&c.r, 1);
  CHECK_PRINTED(&c.r, "tick Old tick New");
  rig_close(&c.r);
}
