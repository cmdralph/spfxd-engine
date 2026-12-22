// Input when there is UI on screen, and drawing only when something changes.
#include "app/app.h"
#include "app/overlay.h"
#include "support.h"

#include "ui/internal.h"

#include <SDL3/SDL_thread.h>

typedef struct panel {
  spfx_ui *ui;
  bool blink;
  float target, value;
} panel;

// A button in the top left corner. The rest of the screen lets input through to the game.
static void build(spfx_ui *ui, void *user) {
  panel *s = user;
  spfx_ui_leaf(ui, &(spfx_ui_box){.id = "button",
                                  .flags = SPFX_UI_CLICKABLE,
                                  .width = SPFX_UI_PT(100),
                                  .height = SPFX_UI_PT(100)});
  s->value = spfx_ui_animate(ui, spfx_ui_last_id(ui), 0, s->target, SPFX_UI_D_MOVE);
  spfx_ui_leaf(
      ui, &(spfx_ui_box){
              .id = "moves", .text = "Moves", .flags = SPFX_UI_PASSTHROUGH, .offset = {s->value * 100, 120}});
  if (s->blink) ui_wake_at(ui, ui->now_ns + 500000000u); // As a text box does for its caret.
}

static bool add_panel(play *p, panel *s) {
  spfx_ui_surface screen =
      spfx_app_ui_screen(p->app, &(spfx_ui_surface_desc){.on_demand = true, .build = build, .user = s});
  s->ui = spfx_app_ui(p->app);
  CHECK(screen.id != 0);
  spfx_app_update(p->app, 0.02);
  return screen.id != 0;
}

TEST(the_ui_gets_input_first_and_releases_follow_their_press) {
  graphics_test g = {0};
  play p;
  panel s = {0};
  if (!graphics_next(&g) || !play_open_hidden(&p, &g) || !add_panel(&p, &s)) return;

  send_button(&p, SPFX_BUTTON_LEFT, true, 50, 50); // On the button, let go beside it.
  spfx_app_update(p.app, 0.02);
  CHECK(!spfx_button_held(p.app, SPFX_BUTTON_LEFT));
  CHECK(!spfx_action_held(p.app, "jump"));
  send_button(&p, SPFX_BUTTON_LEFT, false, 250, 150);
  spfx_app_update(p.app, 0.02);
  CHECK_INT(p.events[SPFX_EVENT_BUTTON_DOWN] + p.events[SPFX_EVENT_BUTTON_UP], 0);

  send_button(&p, SPFX_BUTTON_LEFT, true, 250, 150); // Beside it, let go on the button.
  spfx_app_update(p.app, 0.02);
  CHECK(spfx_action_held(p.app, "jump"));
  spfx_input_send(p.app, &(spfx_event){.kind = SPFX_EVENT_POINTER_MOVE, .position = {50, 50}});
  spfx_app_update(p.app, 0.02);
  CHECK_INT(p.events[SPFX_EVENT_POINTER_MOVE], 1); // The drag belongs to the game.
  send_button(&p, SPFX_BUTTON_LEFT, false, 50, 50);
  spfx_app_update(p.app, 0.02);
  CHECK(!spfx_button_held(p.app, SPFX_BUTTON_LEFT));
  CHECK_INT(p.events[SPFX_EVENT_BUTTON_UP], 1);
  play_close(&p);
}

TEST(a_stick_pushed_slowly_moves_the_focus_not_the_game) {
  graphics_test g = {0};
  play p;
  panel s = {0};
  if (!graphics_next(&g) || !play_open_hidden(&p, &g) || !add_panel(&p, &s)) return;
  spfx_ui_focus(s.ui, spfx_ui_find(s.ui, p.app->ui.screen, "button"));
  spfx_app_update(p.app, 0.02);
  app_pad *pad = &p.app->input.pads[0];
  for (int i = 1; i <= 10; i++)
    app_pads_axis(p.app, pad, SPFX_PAD_LEFT_Y, -0.1f * (float)i); // As real ones do.
  CHECK(p.app->input.ui_stick);
  CHECK_INT(p.app->input.nav, SPFX_UI_NAV_DOWN);
  CHECK_NEAR(spfx_pad_axis_value(p.app, SPFX_PAD_LEFT_Y), 0, 0);
  for (int i = 10; i >= 0; i--) app_pads_axis(p.app, pad, SPFX_PAD_LEFT_Y, -0.1f * (float)i);
  CHECK(!p.app->input.ui_stick);

  // A push that began in the game stays there, even if something gets the focus meanwhile.
  spfx_ui_focus(s.ui, (spfx_ui_id){0});
  spfx_app_update(p.app, 0.02);
  for (int i = 1; i <= 8; i++) app_pads_axis(p.app, pad, SPFX_PAD_LEFT_Y, -0.1f * (float)i);
  CHECK(spfx_pad_axis_value(p.app, SPFX_PAD_LEFT_Y) < -0.5f);
  spfx_ui_focus(s.ui, spfx_ui_find(s.ui, p.app->ui.screen, "button"));
  spfx_app_update(p.app, 0.02);
  app_pads_axis(p.app, pad, SPFX_PAD_LEFT_Y, -1);
  CHECK_NEAR(spfx_pad_axis_value(p.app, SPFX_PAD_LEFT_Y), -1, 1e-5);
  play_close(&p);
}

// ---- Typing ----

static char name[32];

static void build_field(spfx_ui *ui, void *user) {
  (void)user;
  spfx_ui_field(ui, "name", name, sizeof(name), NULL);
}

static void tap(play *p, spfx_key key) {
  send_key(p, key, true);
  spfx_app_update(p->app, 0.02);
  CHECK(!spfx_key_held(p->app, key));
  send_key(p, key, false);
  spfx_app_update(p->app, 0.02);
}

TEST(what_is_typed_into_a_field_stays_there) {
  graphics_test g = {0};
  play p;
  if (!graphics_next(&g) || !play_open_hidden(&p, &g)) return;
  spfx_ui_surface screen =
      spfx_app_ui_screen(p.app, &(spfx_ui_surface_desc){.on_demand = true, .build = build_field});
  spfx_ui *ui = spfx_app_ui(p.app);
  spfx_app_update(p.app, 0.02);
  send_key(&p, SPFX_KEY_RIGHT_SHIFT, true); // Down before anyone types: the game hears of its release.
  spfx_app_update(p.app, 0.02);
  CHECK(spfx_key_held(p.app, SPFX_KEY_RIGHT_SHIFT));
  spfx_ui_focus(ui, spfx_ui_find(ui, screen, "name"));
  for (int i = 0; i < 3; i++) spfx_app_update(p.app, 0.02);
  send_key(&p, SPFX_KEY_RIGHT_SHIFT, false);
  spfx_app_update(p.app, 0.02);
  CHECK(!spfx_key_held(p.app, SPFX_KEY_RIGHT_SHIFT));
  CHECK_INT(p.events[SPFX_EVENT_KEY_UP], 1);
  int downs = p.events[SPFX_EVENT_KEY_DOWN], ups = p.events[SPFX_EVENT_KEY_UP];
  tap(&p, SPFX_KEY_A);
  tap(&p, SPFX_KEY_PAD_8);
  tap(&p, SPFX_KEY_LEFT_SHIFT);
  CHECK_INT(p.events[SPFX_EVENT_KEY_DOWN], downs);
  CHECK_INT(p.events[SPFX_EVENT_KEY_UP], ups);
  spfx_ui_focus(ui, (spfx_ui_id){0});
  for (int i = 0; i < 3; i++) spfx_app_update(p.app, 0.02);
  send_key(&p, SPFX_KEY_PAD_8, true);
  spfx_app_update(p.app, 0.02);
  CHECK(spfx_key_held(p.app, SPFX_KEY_PAD_8)); // Nobody types any more.
  play_close(&p);
}

// ---- A tool's UI over the game's ----

typedef struct layer {
  spfx_app *app;
  const char *id;
  int builds;
  bool leave; // Removes itself while it's being built.
} layer;

static void build_layer(spfx_ui *ui, void *user) {
  layer *l = user;
  l->builds++;
  spfx_ui_leaf(ui, &(spfx_ui_box){.id = l->id, .text = l->id});
  if (l->leave) app_ui_overlay(l->app, NULL, NULL);
}

static bool shown(const play *p, const char *id) {
  return p->app->ui.screen.id && spfx_ui_find(p->app->ui.ui, p->app->ui.screen, id).id;
}

TEST(an_overlay_lies_over_the_games_ui) {
  graphics_test g = {0};
  play p;
  if (!graphics_next(&g) || !play_open_hidden(&p, &g)) return;
  layer game = {.id = "game"}, tool = {.app = p.app, .id = "tool"};
  app_ui_overlay(p.app, NULL, NULL); // There's none.
  CHECK(!p.app->ui.ui);

  app_ui_overlay(p.app, build_layer, &tool); // Before the game has any UI.
  spfx_app_update(p.app, 0.02);
  CHECK(shown(&p, "tool"));
  spfx_app_ui_screen(p.app, &(spfx_ui_surface_desc){.on_demand = true, .build = build_layer, .user = &game});
  spfx_app_update(p.app, 0.02);
  CHECK(shown(&p, "tool") && shown(&p, "game"));
  int builds = tool.builds;
  for (int i = 0; i < 10; i++) spfx_app_update(p.app, 0.02);
  CHECK_INT(tool.builds, builds + 10);

  app_ui_overlay(p.app, NULL, NULL);
  spfx_app_update(p.app, 0.02);
  CHECK(!shown(&p, "tool") && shown(&p, "game"));
  builds = game.builds;
  for (int i = 0; i < 10; i++) spfx_app_update(p.app, 0.02);
  CHECK_INT(game.builds, builds); // On demand again, as the game asked.

  tool.leave = true;
  app_ui_overlay(p.app, build_layer, &tool);
  for (int i = 0; i < 3; i++) spfx_app_update(p.app, 0.02);
  CHECK(!shown(&p, "tool") && shown(&p, "game"));
  play_close(&p);
}

TEST(an_overlay_alone_takes_its_surface_with_it) {
  graphics_test g = {0};
  play p;
  if (!graphics_next(&g) || !play_open_hidden(&p, &g)) return;
  layer tool = {.app = p.app, .id = "tool", .leave = true};
  app_ui_overlay(p.app, build_layer, &tool);
  for (int i = 0; i < 3; i++) spfx_app_update(p.app, 0.02);
  CHECK_INT(p.app->ui.screen.id, 0);
  tool.leave = false;
  app_ui_overlay(p.app, build_layer, &tool);
  spfx_app_update(p.app, 0.02);
  CHECK(shown(&p, "tool"));
  play_close(&p);
}

// ---- Drawing on demand ----

static bool open_tool(play *p, panel *s, const graphics_test *g) {
  spfx_app_desc desc = play_prepare(p);
  desc.headless = false;
  desc.hidden = true;
  desc.on_demand = true;
  desc.graphics = g->graphics;
  desc.tick = NULL; // Like an editor: a frame of its own, and a world that stands still.
  play_start(p, &desc);
  if (!p->app) return false;
  spfx_set_paused(p->app, true);
  return add_panel(p, s);
}

// Pictures drawn in this many updates of this length.
static int drawn_in(play *p, int updates, double seconds) {
  uint64_t before = p->app->pictures;
  for (int i = 0; i < updates; i++) spfx_app_update(p->app, seconds);
  return (int)(p->app->pictures - before);
}

TEST(an_idle_tool_draws_nothing) {
  for (graphics_test g = {0}; graphics_next(&g);) {
    play p;
    panel s = {0};
    if (!open_tool(&p, &s, &g)) continue;
    drawn_in(&p, 5, 0.1);
    int frames = p.frames;
    CHECK_INT(drawn_in(&p, 3000, 0.1), 0);
    CHECK_INT(p.frames, frames); // It isn't even asked.
    CHECK(app_idle(p.app));
    CHECK(app_rest_ns(p.app) >= 10000000u);
    play_close(&p);
  }
}

static int SDLCALL ask_from_elsewhere(void *app) {
  spfx_app_redraw(app);
  spfx_app_redraw(app);
  return 0;
}

TEST(input_redraws_and_assets_wake_a_tool_once) {
  graphics_test g = {0};
  play p;
  panel s = {0};
  if (!graphics_next(&g) || !open_tool(&p, &s, &g)) return;
  drawn_in(&p, 5, 0.1);
  spfx_input_send(p.app, &(spfx_event){.kind = SPFX_EVENT_POINTER_MOVE, .position = {250, 150}});
  CHECK_INT(app_rest_ns(p.app), 0);
  CHECK_INT(drawn_in(&p, 50, 0.1), 1);

  spfx_app_redraw(p.app);
  CHECK_INT(app_rest_ns(p.app), 0);
  CHECK_INT(drawn_in(&p, 50, 0.1), 1);
  SDL_WaitThread(SDL_CreateThread(ask_from_elsewhere, "redraw", p.app), NULL);
  CHECK_INT(drawn_in(&p, 50, 0.1), 1);

  fake_announce(p.source, MATERIAL); // As when its file was saved.
  int count = drawn_in(&p, 50, 0.1);
  CHECK(count >= 1 && count <= 3);

  spfx_step(p.app);
  CHECK_INT(drawn_in(&p, 50, 0.1), 1);
  play_close(&p);
}

TEST(what_moves_is_drawn_at_full_rate) {
  graphics_test g = {0};
  play p;
  panel s = {0};
  if (!graphics_next(&g) || !open_tool(&p, &s, &g)) return;
  drawn_in(&p, 5, 0.1);

  // A drag, on the UI and off it.
  for (int i = 0; i < 2; i++) {
    float x = i ? 250.0f : 50.0f;
    send_button(&p, SPFX_BUTTON_LEFT, true, x, 50);
    CHECK_INT(drawn_in(&p, 30, 1.0 / 60), 30);
    send_button(&p, SPFX_BUTTON_LEFT, false, x, 50);
    drawn_in(&p, 60, 1.0 / 60);
    CHECK_INT(drawn_in(&p, 60, 1.0 / 60), 0);
  }

  // A playing world.
  spfx_set_paused(p.app, false);
  CHECK_INT(drawn_in(&p, 30, 1.0 / 60), 30);
  spfx_set_paused(p.app, true);
  drawn_in(&p, 2, 1.0 / 60);
  CHECK_INT(drawn_in(&p, 60, 1.0 / 60), 0);

  // An animation of the UI, until it's there.
  s.target = 1;
  spfx_ui_invalidate(s.ui, (spfx_ui_surface){0});
  spfx_app_redraw(p.app);
  int drawn = 0;
  for (int i = 0; i < 2000 && s.value < 1; i++) {
    float before = s.value;
    int frames = p.frames;
    drawn += drawn_in(&p, 1, 1.0 / 240); // Not when nothing moved by as much as a pixel.
    CHECK_INT(p.frames, frames + 1);
    CHECK(s.value >= before);
    if (s.value < 1) CHECK_INT(app_rest_ns(p.app), 0);
  }
  CHECK_NEAR(s.value, 1, 1e-6);
  CHECK(drawn > 10);
  drawn_in(&p, 60, 1.0 / 60);
  CHECK_INT(drawn_in(&p, 60, 1.0 / 60), 0);
  play_close(&p);
}

TEST(a_caret_wakes_a_tool_only_when_it_blinks) {
  graphics_test g = {0};
  play p;
  panel s = {.blink = true};
  if (!graphics_next(&g) || !open_tool(&p, &s, &g)) return;
  drawn_in(&p, 5, 0.1);
  int frames = p.frames;
  for (int i = 0; i < 600; i++) {
    CHECK(app_rest_ns(p.app) <= 500000000u);
    spfx_app_update(p.app, 1.0 / 60);
  }
  frames = p.frames - frames; // Ten seconds, twice a second.
  if (frames < 18 || frames > 21) test_fail(__FILE__, __LINE__, "%d frames in ten seconds", frames);
  play_close(&p);
}

TEST(frames_hear_of_the_time_that_went_by_between_them) {
  graphics_test g = {0};
  play p;
  panel s = {0};
  if (!graphics_next(&g) || !open_tool(&p, &s, &g)) return;
  spfx_app_redraw(p.app);
  drawn_in(&p, 1, 0.01);
  p.frame_seconds = 0;
  drawn_in(&p, 10, 0.01);
  spfx_app_redraw(p.app);
  drawn_in(&p, 1, 0.01);
  CHECK_NEAR(p.frame_seconds, 0.11, 1e-5);
  play_close(&p);
}

// ---- What the person chose in their system ----
// Passed in by hand: a test must neither change the system's settings nor depend on them.

TEST(the_systems_choices_are_merged_kept_and_wake_a_tool_once) {
  graphics_test g = {0};
  if (!graphics_next(&g)) return;
  play p;
  spfx_app_desc desc = play_prepare(&p);
  desc.headless = false;
  desc.hidden = desc.on_demand = true;
  desc.tick = NULL;
  desc.scene = "";
  desc.graphics = g.graphics;
  play_start(&p, &desc);
  if (!p.app) return;
  spfx_ui_prefs prefs = {.dark = true, .accent = {1, 1, 1, 1}, .zoom = 1.5f, .text_scale = 2, .density = 1};
  spfx_app_ui_system_prefs(p.app, &prefs);
  CHECK(!prefs.dark && !prefs.high_contrast && !prefs.reduced_motion);
  CHECK_NEAR(prefs.accent.a, 0, 0);
  CHECK(prefs.zoom == 1.5f && prefs.text_scale == 2 && prefs.density == 1);

  // A hidden program doesn't ask, whatever it's told.
  p.app->system.changed = true;
  for (int i = 0; i < 10; i++) spfx_app_update(p.app, 0.05);
  spfx_app_ui_system_prefs(p.app, &prefs);
  CHECK(!prefs.dark && prefs.accent.a == 0);

  const app_prefs chosen = {.dark = true, .reduced_motion = true, .accent = {0.2f, 0.4f, 0.6f, 1}};
  uint64_t before = p.app->pictures;
  for (int i = 0; i < 10; i++) {
    app_prefs_take(p.app, &chosen); // Nothing new after the first time.
    spfx_app_update(p.app, 0.05);
  }
  CHECK_INT(p.app->pictures - before, 1);
  spfx_app_ui_system_prefs(p.app, &prefs);
  CHECK(prefs.dark && !prefs.high_contrast && prefs.reduced_motion);
  CHECK_NEAR(prefs.accent.b, 0.6, 1e-6);
  CHECK(prefs.zoom == 1.5f && prefs.text_scale == 2 && prefs.density == 1);
  play_close(&p);
}
