// A tool's surface over the game's: who is drawn, who gets input and whose look counts.
#include "app/app.h"
#include "app/overlay.h"
#include "support.h"

#include "ui/internal.h"

typedef struct layer {
  spfx_app *app;
  const char *id;
  float width;
  uint8_t cursor; // spfx_ui_cursor
  int builds, clicks;
  bool leave; // Removes itself while it's being built.
} layer;

// A button in the top left corner.
static void build_layer(spfx_ui *ui, void *user) {
  layer *l = user;
  l->builds++;
  l->clicks += spfx_ui_button(ui, l->id,
                              &(spfx_ui_box){.id = l->id,
                                             .cursor = l->cursor,
                                             .width = SPFX_UI_PT(l->width ? l->width : 100),
                                             .height = SPFX_UI_PT(60)});
  if (l->leave) app_ui_overlay(l->app, NULL, NULL, NULL);
}

static void show_game(play *p, layer *game) {
  spfx_app_ui_screen(p->app, &(spfx_ui_surface_desc){.on_demand = true, .build = build_layer, .user = game});
}

static bool shown(const play *p, const app_layer *layer, const char *id) {
  return layer->surface.id && spfx_ui_find(p->app->ui.ui, layer->surface, id).id;
}

static void run(play *p) {
  for (int i = 0; i < 4; i++) spfx_app_update(p->app, 0.2);
}

static uint64_t looks(const play *p, const app_layer *layer) {
  return ui_surface_list(p->app->ui.ui, layer->surface)->hash;
}

TEST(an_overlay_comes_and_goes) {
  graphics_test g = {0};
  play p;
  if (!graphics_next(&g) || !play_open_hidden(&p, &g)) return;
  const app_ui *u = &p.app->ui;
  layer game = {.id = "game"}, tool = {.app = p.app, .id = "tool"};
  app_ui_overlay(p.app, NULL, NULL, NULL); // There's none.
  CHECK(!u->ui);

  app_ui_overlay(p.app, build_layer, &tool, NULL); // Before the game has any UI.
  run(&p);
  CHECK(shown(&p, &u->tool, "tool"));
  CHECK_INT(u->game.surface.id, 0);
  show_game(&p, &game);
  run(&p);
  CHECK(shown(&p, &u->tool, "tool") && shown(&p, &u->game, "game"));
  int tools = tool.builds, games = game.builds;
  for (int i = 0; i < 10; i++) spfx_app_update(p.app, 0.02);
  CHECK_INT(tool.builds, tools + 10); // Live values.
  CHECK_INT(game.builds, games);      // On demand, as the game asked.

  app_ui_overlay(p.app, NULL, NULL, NULL);
  run(&p);
  CHECK_INT(u->tool.surface.id, 0);
  CHECK_INT(tool.builds, tools + 10);
  CHECK(shown(&p, &u->game, "game"));

  tool.leave = true;
  app_ui_overlay(p.app, build_layer, &tool, NULL);
  run(&p);
  CHECK_INT(u->tool.surface.id, 0);
  CHECK(shown(&p, &u->game, "game"));
  play_close(&p);
}

TEST(an_overlay_keeps_its_look_to_itself) {
  graphics_test g = {0};
  play p;
  if (!graphics_next(&g) || !play_open_hidden(&p, &g)) return;
  const app_ui *u = &p.app->ui;
  layer game = {.id = "game"}, tool = {.app = p.app, .id = "tool"};
  show_game(&p, &game);
  run(&p);
  uint64_t bright = looks(&p, &u->game);

  spfx_ui_prefs dark = {.dark = true};
  app_ui_overlay(p.app, build_layer, &tool, &dark);
  dark.dark = false; // It was copied.
  run(&p);
  uint64_t before = looks(&p, &u->tool);
  CHECK(looks(&p, &u->game) == bright);

  p.app->window.info.scale = 2; // As on moving to another screen and back.
  app_ui_resize(p.app);
  run(&p);
  CHECK(looks(&p, &u->tool) != before && looks(&p, &u->game) != bright);
  p.app->window.info.scale = 1;
  app_ui_resize(p.app);
  run(&p);
  CHECK(looks(&p, &u->tool) == before && looks(&p, &u->game) == bright);

  app_ui_overlay(p.app, build_layer, &tool, NULL); // Now it looks like the rest.
  run(&p);
  uint64_t plain = looks(&p, &u->tool);
  CHECK(plain != before);
  spfx_ui_set_prefs(u->ui, &(spfx_ui_prefs){.dark = true});
  run(&p);
  CHECK(looks(&p, &u->tool) == before && looks(&p, &u->game) != bright);
  play_close(&p);
}

TEST(a_games_own_look_outlives_a_resize) {
  graphics_test g = {0};
  play p;
  if (!graphics_next(&g) || !play_open_hidden(&p, &g)) return;
  layer game = {.id = "game"};
  show_game(&p, &game);
  run(&p);
  uint64_t bright = looks(&p, &p.app->ui.game);
  {
    spfx_ui_prefs prefs = {.dark = true};
    spfx_app_ui_screen(p.app, &(spfx_ui_surface_desc){.on_demand = true, .prefs = &prefs}); // Same build.
  }
  run(&p);
  uint64_t dark = looks(&p, &p.app->ui.game);
  CHECK(dark != bright);
  app_ui_resize(p.app);
  run(&p);
  CHECK(looks(&p, &p.app->ui.game) == dark);
  play_close(&p);
}

static void move(play *p, float x, float y) {
  spfx_input_send(p->app, &(spfx_event){.kind = SPFX_EVENT_POINTER_MOVE, .position = {x, y}});
  run(p);
}

static void click(play *p, float x, float y) {
  send_button(p, SPFX_BUTTON_LEFT, true, x, y);
  spfx_app_update(p->app, 0.02);
  send_button(p, SPFX_BUTTON_LEFT, false, x, y);
  spfx_app_update(p->app, 0.02);
}

TEST(an_overlay_takes_only_its_own_input) {
  graphics_test g = {0};
  play p;
  if (!graphics_next(&g) || !play_open_hidden(&p, &g)) return;
  const app_ui *u = &p.app->ui;
  layer game = {.id = "game", .width = 200, .cursor = SPFX_UI_CURSOR_HAND};
  layer tool = {.app = p.app, .id = "tool", .cursor = SPFX_UI_CURSOR_CROSSHAIR};
  show_game(&p, &game);
  app_ui_overlay(p.app, build_layer, &tool, NULL);
  run(&p);

  click(&p, 50, 30);
  CHECK_INT(tool.clicks, 1);
  CHECK_INT(game.clicks, 0);
  click(&p, 150, 30);
  CHECK_INT(tool.clicks, 1);
  CHECK_INT(game.clicks, 1);
  CHECK_INT(p.events[SPFX_EVENT_BUTTON_DOWN], 0);
  click(&p, 250, 150);
  CHECK_INT(p.events[SPFX_EVENT_BUTTON_DOWN], 1);
  CHECK_INT(p.events[SPFX_EVENT_BUTTON_UP], 1);

  send_button(&p, SPFX_BUTTON_LEFT, true, 150, 30); // A drag stays with whom it began.
  move(&p, 50, 30);
  send_button(&p, SPFX_BUTTON_LEFT, false, 50, 30);
  run(&p);
  CHECK_INT(tool.clicks, 1);
  CHECK_INT(game.clicks, 2);

  move(&p, 150, 30);
  CHECK(ui_surface_of(u->ui, u->game.surface)->hot && !ui_surface_of(u->ui, u->tool.surface)->hot);
  CHECK_INT(app_ui_cursor(p.app), SPFX_UI_CURSOR_HAND);
  move(&p, 50, 30);
  CHECK(!ui_surface_of(u->ui, u->game.surface)->hot && ui_surface_of(u->ui, u->tool.surface)->hot);
  CHECK_INT(app_ui_cursor(p.app), SPFX_UI_CURSOR_CROSSHAIR);
  move(&p, 250, 150);
  CHECK_INT(app_ui_cursor(p.app), SPFX_UI_CURSOR_ARROW);
  move(&p, 50, 30);
  app_ui_overlay(p.app, NULL, NULL, NULL);
  move(&p, 51, 30);
  CHECK_INT(app_ui_cursor(p.app), SPFX_UI_CURSOR_HAND);
  play_close(&p);
}

typedef struct entry {
  float y;
  char text[16];
} entry;

static void build_entry(spfx_ui *ui, void *user) {
  entry *e = user;
  spfx_ui_field(ui, "entry", e->text, sizeof(e->text),
                &(spfx_ui_field_desc){.box = {.offset = {0, e->y}, .width = SPFX_UI_PT(100)}});
}

static void type(play *p, const char *text) {
  spfx_input_send(p->app, &(spfx_event){.kind = SPFX_EVENT_TEXT, .text = text});
  run(p);
}

TEST(typing_goes_back_to_the_game_when_the_overlay_leaves) {
  graphics_test g = {0};
  play p;
  if (!graphics_next(&g) || !play_open_hidden(&p, &g)) return;
  entry game = {.y = 100}, tool = {.y = 0};
  spfx_app_ui_screen(p.app, &(spfx_ui_surface_desc){.on_demand = true, .build = build_entry, .user = &game});
  app_ui_overlay(p.app, build_entry, &tool, NULL);
  run(&p);
  CHECK(!app_ui_typing(p.app));
  click(&p, 20, 108);
  run(&p);
  CHECK(app_ui_typing(p.app));
  type(&p, "a");
  click(&p, 20, 8);
  run(&p);
  type(&p, "b");
  CHECK_STR(game.text, "a");
  CHECK_STR(tool.text, "b");
  app_ui_overlay(p.app, NULL, NULL, NULL);
  run(&p);
  CHECK(app_ui_typing(p.app));
  type(&p, "c");
  CHECK_STR(game.text, "ac");
  CHECK_INT(p.events[SPFX_EVENT_TEXT], 0);
  play_close(&p);
}
