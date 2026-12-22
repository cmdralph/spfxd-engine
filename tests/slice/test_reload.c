// Saving a script while the game runs, well or badly, and starting with a broken one.
#include "support.h"

#include <SDL3/SDL_timer.h>
#include <spfx/sprite.h>

#define IDLE_FRAME "self.sprite.frame = math.floor(time.now * 2) % 2"

static uint32_t fox_frame(game *g) {
  const spfx_sprite *sprite = spfx_sprite_get(g->world, game_find(g, "Fox"));
  return sprite ? sprite->frame : UINT32_MAX;
}

// Runs the game as the loop would, in real time, until the condition or for at most `limit` ms. How fast a
// change arrives is measured by bench/reload.c, alone on the machine: a test must not depend on how busy it
// is.
static void run_until_frame(game *g, uint32_t frame, uint64_t limit) {
  uint64_t start = SDL_GetTicksNS(), last = start;
  while (fox_frame(g) != frame && SDL_GetTicksNS() - start < limit * 1000000u) {
    SDL_Delay(1);
    uint64_t now = SDL_GetTicksNS();
    spfx_app_update(g->app, (double)(now - last) * 1e-9);
    last = now;
  }
}

// The watcher needs a moment before it reports what happens to a folder.
static void settle(game *g) {
  for (int i = 0; i < 100; i++) {
    spfx_app_update(g->app, 1.0 / 600);
    SDL_Delay(5);
  }
}

TEST(a_saved_script_changes_the_running_game_without_losing_its_state) {
  static game g;
  if (!game_start(&g, "reload", SPFX_GRAPHICS_AUTO, true)) return;
  game_put_fox(&g, -3, 0);
  game_set_fox(&g, "coins", 2);
  settle(&g);
  spfx_entity fox = game_find(&g, "Fox");
  if (!slice_edit(&g.files, "scripts/fox.luau", IDLE_FRAME, "self.sprite.frame = 5")) return;
  run_until_frame(&g, 5, WAIT_MS);
  CHECK_INT(fox_frame(&g), 5);
  CHECK(game_find(&g, "Fox").id == fox.id); // The scene did not start over.
  CHECK_INT(game_fox(&g, "coins"), 2);
  CHECK_NEAR(game_position(&g, "Fox").x, -3, 0.001);
  slice_expect_only_the_sign(&g.files);
  game_close(&g);
}

TEST(a_broken_save_is_one_message_and_the_old_code_keeps_running) {
  static game g;
  if (!game_start(&g, "broken", SPFX_GRAPHICS_AUTO, true)) return;
  settle(&g);
  int before = slice_count(&g.files, SPFX_ERROR);
  // Line 3 of the new text is where it stops making sense.
  if (!slice_edit(&g.files, "scripts/fox.luau", "--!strict\n", "--!strict\nlocal =\n")) return;
  for (uint64_t end = SDL_GetTicks() + WAIT_MS;
       slice_count(&g.files, SPFX_ERROR) == before && SDL_GetTicks() < end;)
    run_until_frame(&g, UINT32_MAX - 1, 100);
  run_until_frame(&g, UINT32_MAX - 1, 300); // No second message may follow.
  CHECK_INT(slice_count(&g.files, SPFX_ERROR) - before, 1);
  const heard *h = NULL;
  for (int i = 0; i < g.files.count && i < MOST_HEARD; i++)
    if (g.files.all[i].severity == SPFX_ERROR) h = &g.files.all[i];
  CHECK(h != NULL);
  if (h) {
    CHECK_STR(h->path, "scripts/fox.luau");
    CHECK_INT(h->line, 3);
  }

  // Everything goes on, the fox by its old code.
  spfx_action_send(g.app, "move_right", true);
  game_ticks(&g, 60);
  spfx_action_send(g.app, "move_right", false);
  CHECK(game_position(&g, "Fox").x > -2);
  CHECK(game_position(&g, "Camera").x > -2);

  // Mended, the new code is taken.
  if (!slice_edit(&g.files, "scripts/fox.luau", "--!strict\nlocal =\n", "--!strict\n") ||
      !slice_edit(&g.files, "scripts/fox.luau", IDLE_FRAME, "self.sprite.frame = 5"))
    return;
  game_ticks(&g, 60);
  run_until_frame(&g, 5, WAIT_MS);
  CHECK_INT(fox_frame(&g), 5);
  game_close(&g);
}

TEST(one_broken_script_leaves_the_rest_of_the_scene_running) {
  static game g;
  g = (game){0};
  if (!slice_copy(&g.files, "broken-start") ||
      !slice_edit(&g.files, "scripts/lantern.luau", "--!strict\n", "--!strict\nlocal =\n") ||
      !game_run(&g, SPFX_GRAPHICS_AUTO, true))
    return;
  const heard *h = NULL;
  for (int i = 0; i < g.files.count && i < MOST_HEARD; i++)
    if (g.files.all[i].severity == SPFX_ERROR && !strcmp(g.files.all[i].path, "scripts/lantern.luau"))
      h = &g.files.all[i];
  CHECK(h != NULL);
  if (h) CHECK_INT(h->line, 3);
  spfx_action_send(g.app, "move_right", true);
  game_ticks(&g, 60);
  spfx_action_send(g.app, "move_right", false);
  CHECK(game_position(&g, "Fox").x > -2); // The fox's own script runs.
  if (g.files.count && game_position(&g, "Fox").x <= -2) slice_print(&g.files);
  game_close(&g);
}
