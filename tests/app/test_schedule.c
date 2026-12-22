// When ticks and frames happen, and in which order.
#include "app/app.h"
#include "support.h"

#include <spfx/blob.h>

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_iostream.h>
#include <spfx/sprite.h>
#include <spfx/transform.h>

TEST(ticks_follow_the_time_given) {
  play p;
  play_open(&p);
  for (int i = 0; i < 6000; i++) {
    int before = p.ticks;
    spfx_app_update(p.app, 1.0 / 60);
    if (p.ticks != before + 1) test_fail(__FILE__, __LINE__, "update %d ran %d ticks", i, p.ticks - before);
  }
  CHECK_INT(p.frames, 6000);
  CHECK_NEAR(spfx_time(p.app), 100, 1e-9);
  play_close(&p);
}

TEST(ticks_and_frames_are_independent) {
  play p;
  play_open(&p);
  for (int i = 0; i < 240; i++) spfx_app_update(p.app, 1.0 / 240);
  CHECK_INT(p.ticks, 60);
  CHECK_INT(p.frames, 240);
  for (int i = 0; i < 10; i++) spfx_app_update(p.app, 0.1);
  CHECK_INT(p.ticks, 120);
  CHECK_INT(p.frames, 250);
  play_close(&p);
}

TEST(a_long_break_is_not_made_up_for) {
  play p;
  play_open(&p);
  const double odd[] = {8 * 3600.0, -5, (double)NAN, (double)INFINITY, 0};
  const int ticks[] = {15, 0, 0, 0, 0};
  for (int i = 0; i < 5; i++) {
    p.ticks = 0;
    spfx_app_update(p.app, odd[i]);
    CHECK_INT(p.ticks, ticks[i]);
  }
  play_close(&p);
}

TEST(one_update_keeps_its_order) {
  play p;
  play_open(&p);
  send_key(&p, SPFX_KEY_X, true);
  spfx_app_update(p.app, 0.034);
  spfx_app_quit(p.app);
  CHECK(!spfx_app_update(p.app, 0));
  spfx_app_destroy(p.app);
  p.app = NULL;
  CHECK_STR(p.log, "settffx");
  play_close(&p);
}

TEST(pausing_stops_ticks_only) {
  play p;
  play_open(&p);
  spfx_step(p.app); // Not paused: does nothing.
  spfx_set_paused(p.app, true);
  CHECK(spfx_is_paused(p.app));
  for (int i = 0; i < 5; i++) spfx_app_update(p.app, 0.1);
  CHECK_INT(p.ticks, 0);
  CHECK_INT(p.frames, 5);
  spfx_step(p.app);
  spfx_step(p.app); // Still one.
  spfx_app_update(p.app, 0.1);
  spfx_app_update(p.app, 0.1);
  CHECK_INT(p.ticks, 1);
  spfx_set_paused(p.app, false);
  p.ticks = 0;
  spfx_app_update(p.app, 0.05); // The time while paused isn't made up for, but a tick is due at once.
  CHECK_INT(p.ticks, 4);
  play_close(&p);
}

// ---- What is drawn between ticks ----

static float drawn_at;

static spfx_entity runner(play *p) {
  return spfx_find(spfx_app_world(p->app), (spfx_entity){0}, "First");
}

static void run(play *p) {
  spfx_move(spfx_app_world(p->app), runner(p), SPFX_VEC3(1, 0, 0));
}

static void measure_drawn(play *p) {
  drawn_at = spfx_render_position(spfx_app_world(p->app), runner(p)).x;
}

static void open_running(play *p) {
  spfx_app_desc desc = play_prepare(p);
  p->hooks = (play_hooks){.tick = run, .frame = measure_drawn};
  play_start(p, &desc);
}

static void pause_at_once(play *p) {
  spfx_set_paused(p->app, true);
}

TEST(a_paused_program_without_a_screen_rests) {
  play p;
  spfx_app_desc desc = play_prepare(&p);
  p.hooks.tick = pause_at_once;
  play_start(&p, &desc);
  spfx_app_update(p.app, 0.1); // Six ticks are due and the first one pauses.
  CHECK_INT(p.ticks, 1);
  for (int i = 0; i < 10; i++) {
    CHECK(app_rest_ns(p.app) >= 10000000u);
    spfx_app_update(p.app, 0.01);
  }
  spfx_step(p.app);
  CHECK_INT(app_rest_ns(p.app), 0);
  spfx_app_update(p.app, 0);
  CHECK_INT(p.ticks, 2);
  p.hooks.tick = NULL;
  spfx_set_paused(p.app, false);
  spfx_app_update(p.app, 0);
  CHECK(p.ticks <= 3); // What was due before the pause isn't made up for after it.
  play_close(&p);
}

TEST(frames_lie_between_the_last_two_ticks) {
  play p;
  open_running(&p);
  spfx_app_update(p.app, 2.5 / 60); // Two ticks, and half of the third.
  CHECK_NEAR(drawn_at, 1.5, 1e-4);
  spfx_app_update(p.app, 0.25 / 60);
  CHECK_NEAR(drawn_at, 1.75, 1e-4);
  play_close(&p);
}

TEST(a_step_shows_the_tick_and_going_on_never_jumps_back) {
  play p;
  open_running(&p);
  spfx_app_update(p.app, 2.5 / 60);
  spfx_set_paused(p.app, true);
  spfx_app_update(p.app, 0.1);
  CHECK_NEAR(drawn_at, 1.5, 1e-4); // Pausing changes nothing on screen.
  spfx_step(p.app);
  spfx_app_update(p.app, 0.1);
  CHECK_NEAR(drawn_at, 3, 1e-4);
  spfx_set_paused(p.app, false);
  float before = drawn_at;
  for (int i = 0; i < 20; i++) {
    spfx_app_update(p.app, 0.2 / 60);
    if (drawn_at < before - 1e-4f)
      test_fail(__FILE__, __LINE__, "went back from %g to %g", (double)before, (double)drawn_at);
    before = drawn_at;
  }
  play_close(&p);
}

// ---- Changes from outside ----

static void check_size(play *p) {
  spfx_world *w = spfx_app_world(p->app);
  p->count = (int)spfx_sprite_get(w, spfx_find(w, (spfx_entity){0}, "Picture"))->size.x;
}

TEST(a_field_changed_from_outside_counts_in_the_next_tick) {
  play p;
  spfx_app_desc desc = play_prepare(&p);
  p.hooks.tick = check_size;
  play_start(&p, &desc);
  spfx_app_update(p.app, 1.0 / 60);
  CHECK_INT(p.count, 2);
  spfx_world *w = spfx_app_world(p.app);
  spfx_sprite_edit(w, spfx_find(w, (spfx_entity){0}, "Picture"))->size.x = 7;
  spfx_app_update(p.app, 1.0 / 60);
  CHECK_INT(p.count, 7);
  CHECK_INT(p.starts, 1);
  play_close(&p);
}

// ---- The program's life ----

static void need_zeroes(spfx_app *app, void *state) {
  (void)app;
  const uint8_t *bytes = state;
  for (int i = 0; i < 100000; i++)
    if (bytes[i]) test_fail(__FILE__, __LINE__, "byte %d isn't zero", i);
  memset(state, 1, 100000);
}

TEST(state_is_zeroed_and_handed_to_callbacks) {
  play p;
  spfx_app_desc full = play_prepare(&p);
  play_start(&p, &(spfx_app_desc){.headless = true,
                                  .scene = "",
                                  .state_size = 100000,
                                  .start = need_zeroes,
                                  .workers = -1,
                                  .assets = full.assets,
                                  .allocator = full.allocator,
                                  .diag = full.diag});
  CHECK(spfx_app_update(p.app, 0.1));
  play_close(&p);
}

TEST(apps_come_and_go) {
  for (int i = 0; i < 25; i++) {
    play p;
    spfx_app_desc desc = play_prepare(&p);
    desc.workers = i % 3 ? -1 : 2;
    play_start(&p, &desc);
    spfx_app_update(p.app, 0.02);
    play_close(&p);
  }
  spfx_app_destroy(NULL);
}

TEST(a_damaged_pack_beside_the_program_stops_it) {
  char path[1024];
  snprintf(path, sizeof(path), "%sgame.spfxpack", SDL_GetBasePath());
  CHECK(SDL_SaveFile(path, "not a pack", 10));
  play p;
  spfx_app_desc desc = play_prepare(&p);
  desc.assets = NULL;
  CHECK(!spfx_app_create(&desc));
  CHECK(SDL_RemovePath(path));
  CHECK_INT(p.reports.count, 1);
  CHECK_INT(p.starts, 0);
  p.reports = (reports){0};
  desc.scene = "";
  play_start(&p, &desc); // Without a pack there are simply no assets.
  CHECK(spfx_app_update(p.app, 0.02));
  play_close(&p);
}

TEST(a_program_that_needs_its_pack_does_not_start_without_it) {
  const char *folder = SDL_GetBasePath();
  char path[1024];
  snprintf(path, sizeof(path), "%sgame.spfxpack", folder);
  play p;
  spfx_app_desc desc = play_prepare(&p);
  desc.assets = NULL;
  desc.scene = "";
  desc.needs_pack = true;
  char *argv[] = {(char *)(uintptr_t)"game"};
  CHECK_INT(spfx_run(1, argv, &desc), 1);
  CHECK(strstr(p.reports.message, "\"game.spfxpack\"") && strstr(p.reports.message, folder));
  CHECK(strstr(p.reports.hint, "Install the game again") != NULL);
  play_expect(&p, "app.no-pack");
  CHECK_INT(p.starts, 0);

  spfx_pack_header empty = {.magic = SPFX_PACK_MAGIC, .version = SPFX_PACK_VERSION};
  CHECK(SDL_SaveFile(path, &empty, sizeof(empty)));
  play_start(&p, &desc);
  CHECK(SDL_RemovePath(path));
  CHECK_INT(p.starts, 1);
  play_close(&p);

  // A source of the program's own does as well.
  desc = play_prepare(&p);
  desc.needs_pack = true;
  play_start(&p, &desc);
  play_close(&p);
}

TEST(a_steady_update_allocates_nothing) {
  play p;
  play_open(&p);
  for (int i = 0; i < 20; i++) {
    send_key(&p, SPFX_KEY_SPACE, i % 2 == 0);
    spfx_app_update(p.app, 1.0 / 60);
  }
  int calls = p.heap.calls;
  for (int i = 0; i < 100; i++) {
    send_key(&p, SPFX_KEY_SPACE, i % 2 == 0);
    spfx_app_update(p.app, 1.0 / 60);
  }
  CHECK_INT(p.heap.calls, calls);
  play_close(&p);
}
