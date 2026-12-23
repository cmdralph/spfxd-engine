// Scenes coming, going, missing and arriving late.
#include "support.h"

#include <spfx/cooked.h>

static bool has(play *p, const char *name) {
  return spfx_find(spfx_app_world(p->app), (spfx_entity){0}, name).id != 0;
}

static void look_for_first(play *p) {
  p->count = has(p, "First");
}

TEST(the_first_scene_is_there_at_start) {
  play p;
  spfx_app_desc desc = play_prepare(&p);
  p.hooks.start = look_for_first;
  play_start(&p, &desc);
  CHECK_INT(p.starts, 1);
  CHECK_INT(p.count, 1);
  CHECK_INT(spfx_current_scene(p.app).value, FIRST_SCENE);
  play_close(&p);
}

TEST(a_scene_can_be_chosen_or_left_out) {
  play p;
  spfx_app_desc desc = play_prepare(&p);
  desc.scene = "scenes/second.scene";
  play_start(&p, &desc);
  CHECK(has(&p, "Second") && !has(&p, "First"));
  play_close(&p);

  desc = play_prepare(&p);
  desc.scene = "";
  play_start(&p, &desc);
  CHECK_INT(p.starts, 1);
  CHECK_INT(spfx_current_scene(p.app).value, 0);
  CHECK(!spfx_first_child(spfx_app_world(p.app), (spfx_entity){0}).id);
  play_close(&p);
}

static void change_scene(play *p) {
  if (p->ticks == 1) {
    CHECK(spfx_load_scene(p->app, "scenes/second.scene"));
    CHECK(has(p, "First")); // Not in the middle of a tick.
  }
}

TEST(a_new_scene_takes_the_place_of_the_old_one) {
  const double lengths[] = {1.0 / 60, 0.1};
  for (int i = 0; i < 2; i++) {
    play p;
    spfx_app_desc desc = play_prepare(&p);
    p.hooks.tick = change_scene;
    play_start(&p, &desc);
    for (int k = 0; k < 4; k++) spfx_app_update(p.app, lengths[i]);
    CHECK(has(&p, "Second") && !has(&p, "First"));
    CHECK_INT(p.starts, 1);
    CHECK_INT(spfx_current_scene(p.app).value, SECOND_SCENE);
    play_close(&p);
  }
}

static void clear_in_first_tick(play *p) {
  if (p->ticks == 1) spfx_load_scene(p->app, "");
  if (p->ticks == 2) p->count = has(p, "First") ? -1 : 1;
}

TEST(a_scene_that_is_ready_is_in_place_before_the_next_tick) {
  play p;
  spfx_app_desc desc = play_prepare(&p);
  p.hooks.tick = clear_in_first_tick;
  play_start(&p, &desc);
  spfx_app_update(p.app, 0.1); // Six ticks in one update.
  CHECK_INT(p.count, 1);
  play_close(&p);
}

static void settle(play *p) {
  for (int i = 0; i < 5; i++) spfx_app_update(p->app, 0.02);
}

TEST(ticks_wait_for_the_first_scene_and_what_it_needs) {
  play p;
  spfx_app_desc desc = play_prepare(&p);
  play_item(&p, PICTURE)->state = SPFX_LOAD_PENDING;
  play_start(&p, &desc);
  settle(&p);
  CHECK_INT(p.starts + p.ticks + p.frames, 0);
  play_item(&p, PICTURE)->state = SPFX_LOAD_READY;
  settle(&p);
  CHECK_INT(p.starts, 1);
  CHECK(p.ticks > 0 && has(&p, "First"));
  play_close(&p);
}

TEST(the_old_scene_runs_until_the_new_one_is_complete) {
  play p;
  spfx_app_desc desc = play_prepare(&p);
  play_item(&p, SECOND_SCENE)->state = SPFX_LOAD_PENDING;
  play_start(&p, &desc);
  CHECK(spfx_load_scene(p.app, "scenes/second.scene"));
  settle(&p);
  CHECK(has(&p, "First") && p.ticks == 6);
  play_item(&p, SECOND_SCENE)->state = SPFX_LOAD_READY;
  settle(&p);
  CHECK(has(&p, "Second"));
  play_close(&p);
}

TEST(a_scene_that_does_not_exist_changes_nothing) {
  play p;
  play_open(&p);
  CHECK(!spfx_load_scene(p.app, "scenes/thrid.scene"));
  CHECK_INT(p.reports.count, 1);
  p.reports = (reports){0};
  settle(&p);
  CHECK(has(&p, "First"));
  CHECK(spfx_load_scene(p.app, ""));
  spfx_app_update(p.app, 0);
  CHECK(!has(&p, "First"));
  play_close(&p);
}

TEST(a_damaged_scene_leaves_the_old_one) {
  play p;
  spfx_app_desc desc = play_prepare(&p);
  play_item(&p, SECOND_SCENE)->data.size -= 8;
  play_start(&p, &desc);
  spfx_load_scene(p.app, "scenes/second.scene");
  settle(&p);
  CHECK(p.reports.count > 0);
  p.reports = (reports){0};
  CHECK(has(&p, "First"));
  CHECK_INT(spfx_current_scene(p.app).value, FIRST_SCENE);
  play_close(&p);
}

TEST(a_first_scene_that_is_missing_still_starts_the_game) {
  play p;
  spfx_app_desc desc = play_prepare(&p);
  desc.scene = "scenes/nowhere.scene";
  play_start(&p, &desc);
  CHECK_INT(p.reports.count, 1);
  p.reports = (reports){0};
  spfx_app_update(p.app, 0.1);
  CHECK_INT(p.starts, 1);
  CHECK_INT(p.ticks, 6);
  play_close(&p);
}

TEST(a_changed_scene_is_mentioned_and_the_game_goes_on) {
  play p;
  play_open(&p);
  fake_announce(p.source, FIRST_SCENE); // Made again, with the same result.
  settle(&p);
  CHECK_INT(p.reports.count, 0);

  spfx_world *w = spfx_world_create(NULL);
  spfx_spawn(w, &(spfx_spawn_desc){.name = "New"});
  spfx_bytes bytes = spfx_cook(w, (spfx_entity){0}, ID(FIRST_SCENE), (spfx_allocator){0});
  fake_put(p.source, FIRST_SCENE, SPFX_LOAD_READY,
           make_blob(SPFX_BLOB_SCENE, FIRST_SCENE, NULL, 0, bytes.ptr, bytes.len));
  spfx_cooked_free((spfx_allocator){0}, bytes);
  spfx_world_destroy(w);
  for (int i = 0; i < 2; i++) {
    fake_announce(p.source, FIRST_SCENE);
    settle(&p);
  }
  play_expect(&p, "app.scene-changed"); // Once for each version.
  CHECK(has(&p, "First") && !has(&p, "New"));
  CHECK_INT(p.starts, 1);
  spfx_load_scene(p.app, "scenes/first.scene");
  settle(&p);
  CHECK(has(&p, "New") && !has(&p, "First"));
  play_close(&p);
}

// An editor changes a value and starts the game in the same moment.
TEST(a_scene_that_was_just_changed_starts_in_its_new_version) {
  play p;
  play_open(&p);
  spfx_load_scene(p.app, "");
  settle(&p);
  CHECK(!has(&p, "First"));
  spfx_world *w = spfx_world_create(NULL);
  spfx_spawn(w, &(spfx_spawn_desc){.name = "New"});
  spfx_bytes bytes = spfx_cook(w, (spfx_entity){0}, ID(FIRST_SCENE), (spfx_allocator){0});
  blob changed = make_blob(SPFX_BLOB_SCENE, FIRST_SCENE, NULL, 0, bytes.ptr, bytes.len);
  spfx_cooked_free((spfx_allocator){0}, bytes);
  spfx_world_destroy(w);
  fake_put(p.source, FIRST_SCENE, SPFX_LOAD_PENDING,
           changed); // Still being made, and the old one is at hand.
  fake_announce(p.source, FIRST_SCENE);
  CHECK(spfx_load_scene(p.app, "scenes/first.scene"));
  for (int i = 0; i < 3; i++) {
    spfx_app_update(p.app, 1.0 / 60);
    CHECK(!has(&p, "First") && !has(&p, "New"));
  }
  for (int i = 0; i < p.source->count; i++) p.source->items[i].state = SPFX_LOAD_READY;
  settle(&p);
  CHECK(has(&p, "New") && !has(&p, "First"));
  CHECK_INT(p.reports.count, 0);
  play_close(&p);
}
