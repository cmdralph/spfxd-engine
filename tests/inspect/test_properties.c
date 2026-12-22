// What the inspector lists, and by which words.
#include "support.h"

static int index_of(const fixture *f, const char *key) {
  for (size_t i = 0; i < f->count; i++) {
    if (!strcmp(f->properties[i].key, key)) return (int)i;
  }
  return -1;
}

TEST(lists_the_transform_first_and_then_each_component) {
  fixture *f = fixture_open();
  const spfx_property *position = fixture_property(f, f->fox, "transform.position");
  CHECK_INT(position - f->properties, 0);
  CHECK_STR(position->component, "Transform");
  CHECK_STR(position->label, "Position");
  CHECK_STR(position->unit, "m");
  CHECK_INT(index_of(f, "transform.rotation"), 1);
  CHECK_INT(index_of(f, "transform.scale"), 2);
  CHECK(index_of(f, "sprite.color") > 2);
  CHECK(index_of(f, "feel.speed") > index_of(f, "sprite.color"));
  CHECK(index_of(f, "feel.heavy") == index_of(f, "feel.speed") + 13);
  CHECK_INT(index_of(f, "feel.secret"), -1);           // Hidden.
  CHECK_INT(index_of(f, "script.script.started"), -1); // Only while running.
  CHECK_INT(index_of(f, "script.script.source"), -1);
  CHECK(index_of(f, "script.script.jump_height") > 0);

  spfx_property few[2];
  CHECK_INT(spfx_inspect(f->inspector, f->world, f->fox, few, 2), f->count);
  CHECK_STR(few[1].key, "transform.rotation");
  CHECK_INT(spfx_inspect(f->inspector, f->world, f->fox, NULL, 0), f->count);
  CHECK_INT(spfx_inspect(f->inspector, f->world, (spfx_entity){0}, few, 2), 0);
  fixture_close(f);
}

TEST(properties_carry_their_words_units_ranges_and_choices) {
  fixture *f = fixture_open();
  const spfx_property *speed = fixture_property(f, f->fox, "feel.speed");
  CHECK_STR(speed->component, "Game feel");
  CHECK_STR(speed->label, "Running speed");
  CHECK_STR(speed->unit, "m/s");
  CHECK_STR(speed->says, "Runs at {}");
  CHECK_NEAR(speed->max, 20, 0);
  CHECK_NEAR(speed->step, 0.5, 0);
  CHECK_INT(speed->type, f->feel);
  CHECK_INT(speed->info->kind, SPFX_KIND_F32);

  const spfx_property *mood = fixture_property(f, f->fox, "feel.mood");
  CHECK_STR(mood->label, "Mood");
  CHECK_STR(mood->choices[2], "Bored");
  CHECK(!mood->unit && !mood->doc);

  const spfx_property *filter = fixture_property(f, f->fox, "sprite.filter");
  CHECK_STR(filter->component, "Sprite");
  CHECK_STR(filter->choices[1], "Sharp pixels");

  const spfx_property *jump = fixture_property(f, f->fox, "script.script.jump_height");
  CHECK_STR(jump->label, "Jump height");
  CHECK_STR(jump->unit, "m");
  CHECK_STR(jump->says, "Jumps {} high");
  CHECK_NEAR(jump->min, 0, 0);
  CHECK_NEAR(jump->max, 10, 0);
  CHECK_STR(fixture_property(f, f->fox, "script.script.direction")->choices[1], "Right");
  CHECK_STR(fixture_property(f, f->fox, "script.script.disabled")->label, "Disabled");
  fixture_close(f);
}

TEST(without_a_script_environment_scripts_have_names_only) {
  fixture *f = fixture_open();
  spfx_inspector *bare = spfx_inspector_create(&(spfx_inspector_desc){0});
  spfx_property properties[64];
  size_t count = spfx_inspect(bare, f->world, f->fox, properties, 64);
  bool found = false;
  for (size_t i = 0; i < count; i++) {
    if (strcmp(properties[i].key, "script.script.jump_height") != 0) continue;
    found = true;
    CHECK_STR(properties[i].label, "Jump height");
    CHECK(!properties[i].unit && !properties[i].says);
    CHECK_NEAR(properties[i].max, 0, 0);
  }
  CHECK(found);
  spfx_inspector_destroy(bare);
  spfx_inspector_destroy(NULL);
  fixture_close(f);
}

TEST(a_property_reads_the_value_wherever_the_field_is_now) {
  fixture *f = fixture_open();
  spfx_property speed = *fixture_property(f, f->fox, "feel.speed");
  CHECK_NEAR(*(const float *)spfx_property_get(f->world, f->fox, &speed), 4, 0);
  fixture_redefine_feel(f, true);
  CHECK_NEAR(*(const float *)spfx_property_get(f->world, f->fox, &speed), 4, 0);
  fixture_redefine_feel(f, false);
  CHECK(!spfx_property_get(f->world, f->fox, &speed));
  spfx_despawn(f->world, f->fox);
  CHECK(!spfx_property_get(f->world, f->fox, &speed));
  fixture_close(f);
}
