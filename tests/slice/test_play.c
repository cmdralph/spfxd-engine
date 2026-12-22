// The sample played by the plain C program, without a window: the fox, the camera, the sheets.
#include "support.h"

// The highest the fox's feet get while jump is held for `held` ticks.
static float jump(game *g, int held) {
  float highest = 0;
  spfx_action_send(g->app, "jump", true);
  for (int tick = 0; tick < 90; tick++) {
    if (tick == held) spfx_action_send(g->app, "jump", false);
    game_ticks(g, 1);
    highest = fmaxf(highest, game_position(g, "Fox").y);
  }
  spfx_action_send(g->app, "jump", false);
  game_ticks(g, 2);
  return highest;
}

TEST(the_fox_runs_jumps_and_is_followed) {
  static game g;
  if (!game_start(&g, "runs", SPFX_GRAPHICS_AUTO, true)) return;
  CHECK_NEAR(game_position(&g, "Fox").x, -6, 0.001);
  CHECK_NEAR(game_position(&g, "Fox").y, 0, 0.001);
  CHECK_NEAR(game_position(&g, "Camera").x, -2, 0.001); // As far left as the level goes.

  spfx_action_send(g.app, "move_right", true);
  game_ticks(&g, 90);
  float x = game_position(&g, "Fox").x;
  CHECK(x > 1 && x < 3); // 1.5 s at 6 m/s, less the time to get going.
  CHECK_NEAR(game_fox(&g, "velocity_x"), 6, 0.001);
  CHECK(game_position(&g, "Camera").x > 0);
  CHECK(game_position(&g, "Camera").x < x + 1.5f); // It lags behind where it looks.
  spfx_action_send(g.app, "move_right", false);
  game_ticks(&g, 90);
  CHECK_NEAR(game_fox(&g, "velocity_x"), 0, 0.001);
  CHECK_NEAR(game_position(&g, "Camera").x, game_position(&g, "Fox").x, 0.05);

  game_put_fox(&g, -5, 0);
  float full = jump(&g, 90);
  CHECK_NEAR(full, 2.5, 0.2);
  CHECK_NEAR(game_position(&g, "Fox").y, 0, 0.001);
  float tap = jump(&g, 4);
  CHECK(tap > 0.4f && tap < full - 0.6f); // Letting go early is a lower jump.

  // A value changed while the game runs counts at once.
  game_set_fox(&g, "jump_height", 1);
  CHECK_NEAR(jump(&g, 90), 1, 0.15);
  slice_expect_only_the_sign(&g.files);
  game_close(&g);
}

TEST(a_jump_still_counts_just_off_a_ledge_and_just_before_landing) {
  static game g;
  if (!game_start(&g, "forgiving", SPFX_GRAPHICS_AUTO, true)) return;
  // Walk off the low ledge and jump a few ticks later.
  game_put_fox(&g, 0, 2);
  CHECK_NEAR(game_position(&g, "Fox").y, 2, 0.001);
  spfx_action_send(g.app, "move_right", true);
  int ticks = 0;
  while (game_fox(&g, "on_ground") != 0 && ticks++ < 60) game_ticks(&g, 1);
  game_ticks(&g, 3);
  spfx_action_send(g.app, "jump", true);
  game_ticks(&g, 2);
  CHECK(game_fox(&g, "velocity_y") > 0);
  spfx_action_send(g.app, "jump", false);
  spfx_action_send(g.app, "move_right", false);

  // Press while still falling, just above the ground.
  game_put_fox(&g, -5, 0);
  (void)jump(&g, 90);
  spfx_action_send(g.app, "jump", true);
  game_ticks(&g, 1);
  spfx_action_send(g.app, "jump", false);
  ticks = 0;
  while (!(game_fox(&g, "velocity_y") < 0 && game_position(&g, "Fox").y < 0.6f) && ticks++ < 120)
    game_ticks(&g, 1);
  spfx_action_send(g.app, "jump", true);
  float highest = 0;
  bool landed = false;
  for (int i = 0; i < 40; i++) {
    game_ticks(&g, 1);
    if (game_position(&g, "Fox").y < 0.001f) landed = true;
    if (landed) highest = fmaxf(highest, game_position(&g, "Fox").y);
  }
  CHECK(highest > 1.5f); // It jumped again by itself on touching the ground.
  spfx_action_send(g.app, "jump", false);
  game_close(&g);
}

TEST(a_coin_is_collected_by_the_event_sheet) {
  static game g;
  if (!game_start(&g, "coin", SPFX_GRAPHICS_AUTO, true)) return;
  CHECK_INT(game_fox(&g, "coins"), 0);
  CHECK(spfx_find(g.world, (spfx_entity){0}, "Coins/Path coin").id != 0);
  spfx_action_send(g.app, "move_right", true);
  int ticks = 0;
  while (game_position(&g, "Fox").x < 8 && ticks++ < 300) game_ticks(&g, 1);
  spfx_action_send(g.app, "move_right", false);
  CHECK_INT(game_fox(&g, "coins"), 1);
  CHECK(spfx_find(g.world, (spfx_entity){0}, "Coins/Path coin").id == 0);
  CHECK(spfx_find(g.world, (spfx_entity){0}, "Coins/Far coin").id != 0); // Only the one it touched.
  slice_expect_only_the_sign(&g.files);
  game_close(&g);
}

TEST(the_gate_stays_shut_until_the_fox_has_three_coins) {
  static game g;
  if (!game_start(&g, "gate", SPFX_GRAPHICS_AUTO, true)) return;
  game_set_fox(&g, "coins", 2);
  game_put_fox(&g, 9, 0);
  spfx_action_send(g.app, "move_right", true);
  game_ticks(&g, 90);
  CHECK(game_position(&g, "Fox").x < 11.1f); // The gate is in the way.
  CHECK_NEAR(game_position(&g, "Level/Gate").y, 1.5, 0.001);

  game_set_fox(&g, "coins", 3);
  game_ticks(&g, 150);
  CHECK_NEAR(game_position(&g, "Level/Gate").y, -1.5, 0.001); // Sunk into the ground.
  CHECK(game_position(&g, "Fox").x > 13);
  spfx_action_send(g.app, "move_right", false);
  slice_expect_only_the_sign(&g.files);
  game_close(&g);
}
