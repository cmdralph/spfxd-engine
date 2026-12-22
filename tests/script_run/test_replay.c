// The same seed and the same input give the same world, byte for byte.
#include "script_run/rig.h"

static bool held(void *user, const char *name, spfx_script_press press) {
  (void)name;
  return press == SPFX_SCRIPT_HELD && *(const int *)user % 7 < 3;
}

// Plays 200 ticks with some frames between them, reloading once on the way, and cooks what is left.
static spfx_bytes play(uint64_t seed, int frames, uint32_t *errors) {
  static const char source[] =
      "local fields = spfx.fields({ seen = spfx.state({}) }) local T = {}\n"
      "local names = {'red', 'green', 'blue'}\n"
      "function T.start(self) self.entity.x = math.random(100) self:run(function() while true do\n"
      "  wait(math.random()) self.turns += 1 self.entity.angle += math.random(-90, 90)\n"
      "  self.entity.name = names[math.random(#names)] .. self.turns end end)\n"
      " self:run(function() wait_until(function() return self.turns > 5 end) self.entity:add('ready') end) "
      "end\n"
      "function T.tick(self, dt) self.seen[#self.seen + 1] = self.entity.x\n"
      " if input.held('go') then self.speed += dt * math.random() end\n"
      " self.entity.x += self.speed * math.sin(time.now) local near = nearest('ready', self.entity.position, "
      "30)\n"
      " if near and near ~= self.entity and math.random(200) == 1 then near:despawn() end\n"
      " if #self.seen % 50 == 0 then self.entity:remove('ready') end end\n"
      "function T.frame(self) local _ = math.random() end return T";
  rig r;
  int tick = 0;
  rig_open_with(&r, NULL, (spfx_scripts_desc){.seed = seed, .host = {.user = &tick, .action = held}});
  payload_desc desc = {.id = 1, .fields = {NUMBER_FIELD("speed", 1), NUMBER_FIELD("turns", 0)}};
  CHECK(rig_load(&r, desc, source, NULL));
  for (int i = 0; i < 40; i++) rig_spawn(&r, "Unit", 1);
  for (; tick < 200; tick++) {
    if (tick == 100) CHECK(rig_load(&r, desc, source, NULL));
    rig_tick(&r, 1);
    for (int i = 0; i < frames; i++) rig_frame(&r);
  }
  for (int i = 0; i < BAS_MIN(r.count, BAS_COUNT(r.diags)); i++)
    *errors += r.diags[i].severity <= SPFX_WARNING;
  if (*errors) rig_dump(&r);
  spfx_bytes bytes = spfx_cook(r.world, (spfx_entity){0}, (spfx_id){0}, (spfx_allocator){0});
  rig_close(&r);
  return bytes;
}

TEST(replay_is_the_same_twice) {
  uint32_t errors = 0;
  // How many frames were drawn makes no difference: they have random numbers of their own.
  spfx_bytes runs[3] = {play(42, 0, &errors), play(42, 3, &errors), play(43, 0, &errors)};
  CHECK_INT(errors, 0);
  CHECK(runs[0].len > 1000);
  CHECK(runs[0].len == runs[1].len && !memcmp(runs[0].ptr, runs[1].ptr, runs[0].len));
  CHECK(runs[0].len != runs[2].len || memcmp(runs[0].ptr, runs[2].ptr, runs[0].len) != 0); // Another seed.
  for (int i = 0; i < 3; i++) spfx_cooked_free((spfx_allocator){0}, runs[i]);
}
