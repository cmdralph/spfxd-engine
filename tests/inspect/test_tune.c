// Tuning while the game runs: limits, the list of changes, restarts, discarding and a game that writes back.
#include "support.h"

TEST(tuning_writes_at_once_and_lists_what_was_before) {
  fixture *f = fixture_open();
  CHECK(fixture_tune_float(f, f->fox, "feel.speed", 7.5f));
  CHECK_NEAR(fixture_read(f, f->fox)->speed, 7.5, 0);
  CHECK(fixture_tune_float(f, f->fox, "feel.speed", 8));

  spfx_tuned changes[4];
  CHECK_INT(fixture_changes(f, changes, 4), 1);
  CHECK_STR(changes[0].before, "4.0");
  CHECK_STR(changes[0].now, "8.0");
  CHECK_INT(changes[0].entity.value, FOX_ID.value);
  CHECK_STR(changes[0].entity_name, "Fox");
  CHECK_STR(changes[0].property.label, "Running speed");
  CHECK_STR(changes[0].property.key, "feel.speed");
  CHECK_STR(changes[0].cannot_keep, "There is no project to keep it in.");

  CHECK(fixture_tune_float(f, f->fox, "feel.speed", 4)); // Back to the old value: no change.
  CHECK_INT(fixture_changes(f, changes, 4), 0);
  CHECK(fixture_tune_float(f, f->fox, "feel.speed", 4)); // Nothing to remember.
  CHECK_INT(fixture_changes(f, changes, 4), 0);
  fixture_close(f);
}

TEST(tuned_values_stay_within_what_the_field_takes) {
  fixture *f = fixture_open();
  CHECK(fixture_tune_float(f, f->fox, "feel.speed", 100));
  CHECK_NEAR(fixture_read(f, f->fox)->speed, 20, 0);

  uint32_t lives = 50;
  CHECK(spfx_tune(f->inspector, f->world, f->fox, fixture_property(f, f->fox, "feel.lives"), &lives));
  CHECK_INT(fixture_read(f, f->fox)->lives, 9);
  int32_t balance = -100;
  CHECK(spfx_tune(f->inspector, f->world, f->fox, fixture_property(f, f->fox, "feel.balance"), &balance));
  CHECK_INT(fixture_read(f, f->fox)->balance, -5);
  double gravity = 1000;
  CHECK(spfx_tune(f->inspector, f->world, f->fox, fixture_property(f, f->fox, "feel.gravity"), &gravity));
  CHECK_NEAR(fixture_read(f, f->fox)->gravity, 100, 0);
  spfx_vec2 kick = {3, -3};
  CHECK(spfx_tune(f->inspector, f->world, f->fox, fixture_property(f, f->fox, "feel.kick"), &kick));
  CHECK_NEAR(fixture_read(f, f->fox)->kick.x, 1, 0);
  CHECK_NEAR(fixture_read(f, f->fox)->kick.y, -1, 0);
  int32_t slots[3] = {-1, 50, 500};
  CHECK(spfx_tune(f->inspector, f->world, f->fox, fixture_property(f, f->fox, "feel.slots"), slots));
  CHECK_INT(fixture_read(f, f->fox)->slots[0], 0);
  CHECK_INT(fixture_read(f, f->fox)->slots[2], 100);
  // What is seen is what a file can hold.
  spfx_color tint = {0.5f, 2, -1, 1};
  CHECK(spfx_tune(f->inspector, f->world, f->fox, fixture_property(f, f->fox, "feel.tint"), &tint));
  CHECK_NEAR(fixture_read(f, f->fox)->tint.r, 128.0f / 255.0f, 0);
  CHECK_NEAR(fixture_read(f, f->fox)->tint.g, 1, 0);
  char title[16] = "quick";
  title[7] = 'x'; // Left over after the end.
  CHECK(spfx_tune(f->inspector, f->world, f->fox, fixture_property(f, f->fox, "feel.title"), title));
  CHECK_STR(fixture_read(f, f->fox)->title, "quick");
  CHECK_INT(fixture_read(f, f->fox)->title[7], 0);
  CHECK_INT(f->warnings, 0);
  fixture_close(f);
}

TEST(a_value_no_file_can_hold_is_refused) {
  fixture *f = fixture_open();
  CHECK(!fixture_tune_float(f, f->fox, "feel.speed", NAN));
  uint32_t mood = 7;
  CHECK(!spfx_tune(f->inspector, f->world, f->fox, fixture_property(f, f->fox, "feel.mood"), &mood));
  char title[16];
  memset(title, 'a', sizeof(title));
  CHECK(!spfx_tune(f->inspector, f->world, f->fox, fixture_property(f, f->fox, "feel.title"), title));
  CHECK_INT(f->warnings, 3);
  CHECK(strstr(f->last_diag, "Title of Fox"));
  CHECK_NEAR(fixture_read(f, f->fox)->speed, 4, 0);
  CHECK_INT(fixture_changes(f, NULL, 0), 0);
  fixture_close(f);
}

TEST(a_gone_entity_or_component_cannot_be_tuned) {
  fixture *f = fixture_open();
  spfx_property speed = *fixture_property(f, f->fox, "feel.speed");
  float value = 5;
  spfx_remove(f->world, f->fox, f->feel);
  CHECK(!spfx_tune(f->inspector, f->world, f->fox, &speed, &value));
  spfx_despawn(f->world, f->fox);
  CHECK(!spfx_tune(f->inspector, f->world, f->fox, &speed, &value));
  CHECK(!spfx_tune(f->inspector, f->world, (spfx_entity){0}, &speed, &value));
  CHECK_INT(fixture_changes(f, NULL, 0), 0);
  fixture_close(f);
}

TEST(a_restart_gets_the_changes_again_and_only_for_the_same_entity) {
  fixture *f = fixture_open();
  CHECK(fixture_tune_float(f, f->fox, "feel.speed", 9));
  uint32_t mood = 1;
  CHECK(spfx_tune(f->inspector, f->world, f->fox, fixture_property(f, f->fox, "feel.mood"), &mood));

  // The scene starts again: everything is made anew with the values from its files.
  spfx_world_clear(f->world);
  spfx_tune_update(f->inspector, f->world); // Nothing there yet.
  spfx_tuned changes[4];
  CHECK_INT(fixture_changes(f, changes, 4), 2); // The list outlives what it was made on.
  spfx_entity other = fixture_spawn(f, (spfx_id){0xbeef});
  f->fox = fixture_spawn(f, FOX_ID);
  spfx_tune_update(f->inspector, f->world);
  CHECK_NEAR(fixture_read(f, f->fox)->speed, 9, 0);
  CHECK_INT(fixture_read(f, f->fox)->mood, 1);
  CHECK_NEAR(fixture_read(f, other)->speed, 4, 0);

  // Once: a game that changes it afterwards keeps its own value.
  fixture_feel(f, f->fox)->speed = 2;
  spfx_tune_update(f->inspector, f->world);
  CHECK_NEAR(fixture_read(f, f->fox)->speed, 2, 0);
  fixture_close(f);
}

TEST(the_component_may_arrive_after_the_entity) {
  fixture *f = fixture_open();
  CHECK(fixture_tune_float(f, f->fox, "feel.speed", 9));
  spfx_world_clear(f->world);
  f->fox = spfx_spawn(f->world, &(spfx_spawn_desc){.name = "Fox", .stable_id = FOX_ID});
  spfx_tune_update(f->inspector, f->world);
  spfx_add(f->world, f->fox, f->feel, NULL);
  spfx_tune_update(f->inspector, f->world);
  CHECK_NEAR(fixture_read(f, f->fox)->speed, 9, 0);
  fixture_close(f);
}

TEST(a_change_to_a_thing_made_while_playing_is_not_carried_over) {
  fixture *f = fixture_open();
  spfx_entity spark = fixture_spawn(f, (spfx_id){0});
  CHECK(fixture_tune_float(f, spark, "feel.speed", 9));
  spfx_tuned change;
  CHECK_INT(fixture_changes(f, &change, 1), 1);
  CHECK_INT(change.entity.value, 0);
  CHECK(change.cannot_keep);
  spfx_world_clear(f->world);
  spfx_entity next = fixture_spawn(f, (spfx_id){0});
  spfx_tune_update(f->inspector, f->world);
  CHECK_NEAR(fixture_read(f, next)->speed, 4, 0);
  CHECK(fixture_tune_float(f, next, "feel.speed", 6));
  CHECK_INT(fixture_changes(f, NULL, 0), 2); // Two different things.
  fixture_close(f);
}

TEST(a_redefined_type_keeps_the_change_on_its_field) {
  fixture *f = fixture_open();
  spfx_property speed = *fixture_property(f, f->fox, "feel.speed");
  float value = 9;
  CHECK(spfx_tune(f->inspector, f->world, f->fox, &speed, &value));
  fixture_redefine_feel(f, true); // A script gained a field: everything after it moved.
  spfx_tune_update(f->inspector, f->world);
  value = 10;
  CHECK(spfx_tune(f->inspector, f->world, f->fox, &speed, &value)); // The property from before.
  CHECK_NEAR(*(const float *)spfx_property_get(f->world, f->fox, &speed), 10, 0);
  CHECK_INT(fixture_changes(f, NULL, 0), 1);

  spfx_world_clear(f->world);
  f->fox = spfx_spawn(f->world, &(spfx_spawn_desc){.name = "Fox", .stable_id = FOX_ID});
  spfx_add(f->world, f->fox, f->feel, NULL);
  spfx_tune_update(f->inspector, f->world);
  CHECK_NEAR(*(const float *)spfx_property_get(f->world, f->fox, &speed), 10, 0);

  fixture_redefine_feel(f, false); // The field itself goes.
  spfx_tune_update(f->inspector, f->world);
  CHECK(!spfx_tune(f->inspector, f->world, f->fox, &speed, &value));
  spfx_tuned change;
  CHECK_INT(fixture_changes(f, &change, 1), 1);
  CHECK_STR(change.now, "10.0");
  CHECK(change.cannot_keep);
  spfx_tune_discard(f->inspector, f->world, 0); // Nowhere to put it back, and nothing breaks.
  CHECK_INT(fixture_changes(f, NULL, 0), 0);
  fixture_close(f);
}

TEST(a_game_that_sets_the_value_every_tick_is_not_fought) {
  fixture *f = fixture_open();
  CHECK(fixture_tune_float(f, f->fox, "feel.speed", 9));
  for (int tick = 0; tick < 3; tick++) {
    fixture_feel(f, f->fox)->speed = 1; // As a script's tick would.
    spfx_tune_update(f->inspector, f->world);
    CHECK_NEAR(fixture_read(f, f->fox)->speed, 1, 0);
  }
  spfx_tuned change;
  CHECK_INT(fixture_changes(f, &change, 1), 1);
  CHECK_STR(change.now, "9.0"); // What the person chose is what stays listed and is kept.
  CHECK(f->inspector->changes.items[0]->replaced);
  fixture_feel(f, f->fox)->speed = 9;
  spfx_tune_update(f->inspector, f->world);
  CHECK(!f->inspector->changes.items[0]->replaced);
  fixture_close(f);
}

TEST(discarding_puts_the_old_values_back) {
  fixture *f = fixture_open();
  CHECK(fixture_tune_float(f, f->fox, "feel.speed", 9));
  uint32_t mood = 2;
  CHECK(spfx_tune(f->inspector, f->world, f->fox, fixture_property(f, f->fox, "feel.mood"), &mood));
  double jump = 4;
  CHECK(spfx_tune(f->inspector, f->world, f->fox,
                  fixture_property(f, f->fox, "script.script.jump_height"), &jump));
  CHECK_INT(fixture_changes(f, NULL, 0), 3);

  spfx_tune_discard(f->inspector, f->world, 0);
  CHECK_NEAR(fixture_read(f, f->fox)->speed, 4, 0);
  CHECK_INT(fixture_read(f, f->fox)->mood, 2);
  spfx_tune_discard(f->inspector, f->world, 7); // There is no such change.
  CHECK_INT(fixture_changes(f, NULL, 0), 2);
  spfx_tune_discard(f->inspector, f->world, SPFX_TUNED_ALL);
  CHECK_INT(fixture_read(f, f->fox)->mood, 0);
  CHECK_NEAR(*(const double *)spfx_property_get(f->world, f->fox,
                                                fixture_property(f, f->fox, "script.script.jump_height")),
             2.5, 0);
  CHECK_INT(fixture_changes(f, NULL, 0), 0);

  // With no world running there is nothing to put back.
  CHECK(fixture_tune_float(f, f->fox, "feel.speed", 9));
  spfx_tune_discard(f->inspector, NULL, 0);
  CHECK_INT(fixture_changes(f, NULL, 0), 0);
  CHECK_NEAR(fixture_read(f, f->fox)->speed, 9, 0);
  fixture_close(f);
}

TEST(references_to_entities_survive_a_restart) {
  fixture *f = fixture_open();
  spfx_entity gate = spfx_spawn(f->world, &(spfx_spawn_desc){.name = "Gate", .stable_id = {0x9a7e}});
  CHECK(spfx_tune(f->inspector, f->world, f->fox, fixture_property(f, f->fox, "feel.friend"), &gate));
  spfx_tuned change;
  CHECK_INT(fixture_changes(f, &change, 1), 1);
  CHECK_STR(change.before, "\"\"");
  CHECK(change.now[1] == '#');

  spfx_world_clear(f->world);
  gate = spfx_spawn(f->world, &(spfx_spawn_desc){.name = "Gate", .stable_id = {0x9a7e}});
  f->fox = fixture_spawn(f, FOX_ID);
  spfx_tune_update(f->inspector, f->world);
  CHECK_INT(fixture_read(f, f->fox)->friend.id, gate.id);
  fixture_close(f);
}
