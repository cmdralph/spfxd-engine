// Scenes whose entities have scripts, and scripts that change while the game runs.
#include "app/app.h"
#include "support.h"

#include "script_run/rig.h"

#include <spfx/cooked.h>
#include <spfx/transform.h>

enum { WALKER = 70, SCRIPTED_SCENE = 71, OTHER = 72 };

static const char walk[] = "local T = {}\n"
                           "function T.tick(self, dt) self.entity.x += self.speed end\n"
                           "return T\n";
static const char walk_back[] = "local T = {}\n"
                                "function T.tick(self, dt) self.entity.x -= self.speed end\n"
                                "return T\n";
static const char broken[] = "error('on purpose')\n";

static const payload_desc walker = {.id = WALKER, .fields = {NUMBER_FIELD("speed", 1)}};

static void put_script(play *p, const char *source) {
  spfx_bytes payload = rig_build(walker, source);
  fake_put(p->source, WALKER, SPFX_LOAD_READY,
           make_blob(SPFX_BLOB_SCRIPT, WALKER, NULL, 0, payload.ptr, payload.len));
  play_item(p, WALKER)->path = "scripts/walker.luau";
  free((void *)(uintptr_t)payload.ptr);
}

// One entity, "Walker", with the script and a speed of 2.
static void put_scripted_scene(play *p) {
  rig r;
  rig_open(&r);
  CHECK(rig_load(&r, walker, walk, NULL));
  spfx_entity e = rig_spawn(&r, "Walker", WALKER);
  spfx_script_value two = {.kind = SPFX_KIND_F64, .as.number = 2};
  CHECK(spfx_script_set(r.scripts, e, ID(WALKER), "speed", &two));
  spfx_bytes bytes = spfx_cook(r.world, (spfx_entity){0}, ID(SCRIPTED_SCENE), (spfx_allocator){0});
  const uint64_t needs[] = {WALKER};
  fake_put(p->source, SCRIPTED_SCENE, SPFX_LOAD_READY,
           make_blob(SPFX_BLOB_SCENE, SCRIPTED_SCENE, needs, 1, bytes.ptr, bytes.len));
  play_item(p, SCRIPTED_SCENE)->path = "scenes/scripted.scene";
  spfx_cooked_free((spfx_allocator){0}, bytes);
  CHECK_QUIET(&r);
  rig_close(&r);
}

static void open_scripted(play *p, const char *source) {
  spfx_app_desc desc = play_prepare(p);
  put_script(p, source);
  put_scripted_scene(p);
  desc.scene = "scenes/scripted.scene";
  play_start(p, &desc);
}

static float walked(play *p) {
  spfx_world *w = spfx_app_world(p->app);
  spfx_entity e = spfx_find(w, (spfx_entity){0}, "Walker");
  CHECK(e.id != 0);
  return e.id ? spfx_transform_get(w, e)->position.x : -1;
}

TEST(a_scene_brings_its_scripts) {
  play p;
  open_scripted(&p, walk);
  spfx_app_update(p.app, 3.0 / 60);
  CHECK_NEAR(walked(&p), 6, 1e-5); // Three ticks at the scene's speed, not the script's own.
  play_close(&p);
}

TEST(a_program_finds_its_scripts_by_path) {
  play p;
  open_scripted(&p, walk);
  CHECK_INT(spfx_app_graphics(p.app), SPFX_GRAPHICS_AUTO); // It's headless.
  spfx_id script = spfx_find_script(p.app, "scripts/walker.luau");
  CHECK_INT(script.value, WALKER);
  spfx_entity e = spfx_find(spfx_app_world(p.app), (spfx_entity){0}, "Walker");
  spfx_script_value ten = {.kind = SPFX_KIND_F64, .as.number = 10};
  CHECK(spfx_script_set(spfx_app_scripts(p.app), e, script, "speed", &ten));
  CHECK_INT(p.reports.count, 0);
  CHECK(!spfx_find_script(p.app, "scripts/nobody.luau").value);
  CHECK(strstr(p.reports.message, "scripts/nobody.luau") != NULL);
  p.reports = (reports){0};
  play_close(&p);
}

TEST(scripts_see_the_apps_input) {
  play p;
  open_scripted(&p, "local T = {}\n"
                    "function T.tick(self, dt)\n"
                    "  if input.pressed('jump') then self.entity.x += 100 end\n"
                    "  self.entity.x += input.axis('left', 'right')\n"
                    "end\n"
                    "return T\n");
  send_key(&p, SPFX_KEY_SPACE, true);
  spfx_app_update(p.app, 3.0 / 60);
  CHECK_NEAR(walked(&p), 100, 1e-5); // Pressed in one tick only.
  send_key(&p, SPFX_KEY_A, true);
  spfx_app_update(p.app, 2.0 / 60);
  CHECK_NEAR(walked(&p), 98, 1e-5);
  play_close(&p);
}

TEST(a_changed_script_goes_on_from_where_the_game_is) {
  play p;
  open_scripted(&p, walk);
  spfx_app_update(p.app, 3.0 / 60);
  put_script(&p, walk_back);
  fake_announce(p.source, WALKER);
  spfx_app_update(p.app, 1.0 / 60);
  CHECK_NEAR(walked(&p), 4, 1e-5);
  CHECK_INT(p.starts, 1);
  play_close(&p);
}

TEST(a_field_of_a_script_changed_from_outside_counts_in_the_next_tick) {
  play p;
  open_scripted(&p, walk);
  spfx_world *w = spfx_app_world(p.app);
  spfx_entity e = spfx_find(w, (spfx_entity){0}, "Walker");
  spfx_script_value ten = {.kind = SPFX_KIND_F64, .as.number = 10};
  CHECK(spfx_script_set(spfx_app_scripts(p.app), e, ID(WALKER), "speed", &ten));
  spfx_app_update(p.app, 1.0 / 60);
  CHECK_NEAR(walked(&p), 10, 1e-5);
  play_close(&p);
}

TEST(a_scene_whose_script_was_broken_starts_over_once_it_is_mended) {
  play p;
  open_scripted(&p, broken);
  play_expect(&p, "script.error"); // And nothing about a type the scene has and the game doesn't.
  CHECK_INT(p.starts, 1);          // The game runs, without the script.
  spfx_app_update(p.app, 3.0 / 60);
  CHECK_NEAR(walked(&p), 0, 0);
  put_script(&p, walk);
  fake_announce(p.source, WALKER);
  spfx_app_update(p.app, 1.0 / 60); // Puts the scene in place anew.
  spfx_app_update(p.app, 1.0 / 60);
  CHECK(walked(&p) >= 2);
  CHECK_INT(p.starts, 1);
  play_close(&p);
}

TEST(a_wrong_repair_does_not_start_the_scene_over) {
  play p;
  open_scripted(&p, broken);
  play_expect(&p, "script.error");
  spfx_world *w = spfx_app_world(p.app);
  spfx_entity e = spfx_find(w, (spfx_entity){0}, "Walker");
  put_script(&p, "local T = {}\nerror('still broken')\n");
  fake_announce(p.source, WALKER);
  for (int i = 0; i < 3; i++) spfx_app_update(p.app, 1.0 / 60);
  play_expect(&p, "script.error");
  CHECK(spfx_alive(w, e));
  play_close(&p);
}

static void put_other(play *p, const char *source) {
  spfx_bytes payload = rig_build((payload_desc){.id = OTHER}, source);
  fake_put(p->source, OTHER, SPFX_LOAD_READY,
           make_blob(SPFX_BLOB_SCRIPT, OTHER, NULL, 0, payload.ptr, payload.len));
  free((void *)(uintptr_t)payload.ptr);
}

// Cooked while the second script couldn't be read, so the scene needs it but nothing has it.
static void put_scene_without_other(play *p, const char *other) {
  rig r;
  rig_open(&r);
  CHECK(rig_load(&r, walker, walk, NULL));
  rig_spawn(&r, "Walker", WALKER);
  rig_spawn(&r, other, 0);
  spfx_bytes bytes = spfx_cook(r.world, (spfx_entity){0}, ID(SCRIPTED_SCENE), (spfx_allocator){0});
  const uint64_t needs[] = {WALKER, OTHER};
  fake_put(p->source, SCRIPTED_SCENE, SPFX_LOAD_READY,
           make_blob(SPFX_BLOB_SCENE, SCRIPTED_SCENE, needs, 2, bytes.ptr, bytes.len));
  play_item(p, SCRIPTED_SCENE)->path = "scenes/scripted.scene";
  spfx_cooked_free((spfx_allocator){0}, bytes);
  rig_close(&r);
}

TEST(a_script_nothing_in_the_scene_has_does_not_start_it_over) {
  play p;
  spfx_app_desc desc = play_prepare(&p);
  put_script(&p, walk);
  put_other(&p, "return {}\n");
  put_scene_without_other(&p, "Other");
  desc.scene = "scenes/scripted.scene";
  play_start(&p, &desc);
  spfx_app_update(p.app, 3.0 / 60);
  CHECK_NEAR(walked(&p), 3, 1e-5);

  // As when a script is saved: it comes again, and so does the scene, which is still the same.
  put_script(&p, walk_back);
  fake_announce(p.source, WALKER);
  fake_announce(p.source, SCRIPTED_SCENE);
  for (int i = 0; i < 2; i++) spfx_app_update(p.app, 1.0 / 60);
  CHECK_NEAR(walked(&p), 1, 1e-5);

  // A scene that really changed is still mentioned.
  put_scene_without_other(&p, "Another");
  fake_announce(p.source, SCRIPTED_SCENE);
  spfx_app_update(p.app, 1.0 / 60);
  play_expect(&p, "app.scene-changed");
  CHECK_NEAR(walked(&p), 0, 1e-5);
  play_close(&p);
}

TEST(a_script_that_failed_at_first_is_attached_once_it_is_mended) {
  play p;
  spfx_app_desc desc = play_prepare(&p);
  put_script(&p, walk);
  put_scripted_scene(&p);
  fake_put(p.source, WALKER, SPFX_LOAD_FAILED, (blob){0});
  desc.scene = "scenes/scripted.scene";
  play_start(&p, &desc);
  spfx_app_update(p.app, 3.0 / 60);
  CHECK_NEAR(walked(&p), 0, 0);
  CHECK_INT(p.reports.count, 0); // The source has said why.
  put_script(&p, walk);
  fake_announce(p.source, WALKER);
  spfx_app_update(p.app, 0);
  spfx_app_update(p.app, 3.0 / 60);
  CHECK_NEAR(walked(&p), 6, 1e-5);
  CHECK_INT(p.starts, 1);
  play_close(&p);
}

TEST(a_healthy_script_changes_while_another_is_missing) {
  play p;
  open_scripted(&p, walk);
  put_other(&p, broken);
  put_scene_without_other(&p, "Other");
  fake_announce(p.source, SCRIPTED_SCENE);
  spfx_app_update(p.app, 0);
  p.reports = (reports){0}; // That the scene changed.
  CHECK(spfx_load_scene(p.app, "scenes/scripted.scene"));
  for (int i = 0; i < 5; i++) spfx_app_update(p.app, 0);
  play_expect(&p, "script.error");
  spfx_app_update(p.app, 3.0 / 60);
  CHECK_NEAR(walked(&p), 3, 1e-5);
  put_script(&p, walk_back);
  fake_announce(p.source, WALKER);
  for (int i = 0; i < 2; i++) spfx_app_update(p.app, 1.0 / 60);
  CHECK_NEAR(walked(&p), 1, 1e-5); // The new code, from where the game was.
  play_close(&p);
}

TEST(a_changed_script_wakes_a_tool) {
  graphics_test g = {0};
  if (!graphics_next(&g)) return;
  play p;
  spfx_app_desc desc = play_prepare(&p);
  put_script(&p, walk);
  put_scripted_scene(&p);
  desc.scene = "scenes/scripted.scene";
  desc.headless = false;
  desc.hidden = desc.on_demand = true;
  desc.graphics = g.graphics;
  desc.tick = NULL;
  play_start(&p, &desc);
  if (!p.app) return;
  spfx_set_paused(p.app, true);
  for (int i = 0; i < 10; i++) spfx_app_update(p.app, 0.05);
  p.reports = (reports){0}; // That the scene has no camera.
  uint64_t before = p.app->pictures;
  for (int i = 0; i < 20; i++) spfx_app_update(p.app, 0.05);
  CHECK_INT(p.app->pictures - before, 0);
  put_script(&p, walk_back);
  fake_announce(p.source, WALKER);
  for (int i = 0; i < 20; i++) spfx_app_update(p.app, 0.05);
  CHECK_INT(p.app->pictures - before, 1);
  play_close(&p);
}
