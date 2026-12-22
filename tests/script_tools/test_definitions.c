// project.d.luau: the parts made from the test's own component and functions, word for word.
#include "support.h"

static void expect_part(const char *text, const char *part) {
  if (!strstr(text, part)) test_fail(__FILE__, __LINE__, "the definitions lack\n%s", part);
}

TEST(definitions_describe_the_registry) {
  fixture *f = fixture_open();
  spfx_bytes data = spfx_script_definitions(f->env);
  spfx_allocator a = bas_allocator_or_default((spfx_allocator){0});
  char *text = bas_alloc_zero(a, data.len + 1);
  memcpy(text, data.ptr, data.len);

  expect_part(text, "\n-- An arm that lifts things.\n"
                    "declare extern type RobotArm with\n"
                    "    -- How fast it turns. In deg/s.\n"
                    "    speed: number\n"
                    "    -- In m/s.\n"
                    "    velocity: vector\n"
                    "    velocity_x: number\n"
                    "    velocity_y: number\n"
                    "    -- Two lines.\n"
                    "    area_x: number\n"
                    "    area_y: number\n"
                    "    area_w: number\n"
                    "    area_h: number\n"
                    "    mood: \"calm\" | \"angry\"\n"
                    "    label: string\n"
                    "    owner: Entity\n"
                    "    voice: AudioAsset\n"
                    "end\n");
  expect_part(text, "declare extern type AudioAsset with\nend\n");
  expect_part(text, "    read robot_arm: RobotArm?\n");
  expect_part(text, "        read robot_arm: RobotArm,\n");
  expect_part(text, "    function paint(self, color: Color): boolean\n");
  expect_part(text,
              "-- Shakes everything.\ndeclare function quake(strength: number, value_2: boolean): ()\n");
  expect_part(text, "\ndeclare extern type Sprite with\n");
  expect_part(text, "    read sprite: Sprite?\n");
  // The built-in wait stays the only one, and what belongs to the entity isn't a component.
  const char *wait = strstr(text, "function wait(");
  CHECK(wait && !strstr(wait + 1, "function wait("));
  CHECK(!strstr(text, "type Transform with"));
  CHECK(!strstr(text, "type Script with"));

  spfx_bytes again = spfx_script_definitions(f->env);
  CHECK(again.len == data.len && !memcmp(again.ptr, data.ptr, data.len));
  spfx_script_free(f->env, again);
  spfx_script_free(f->env, data);
  bas_free(a, text, data.len + 1);
  fixture_close(f);
}

TEST(names_from_a_project_cannot_break_the_definitions) {
  static const spfx_value_info odd[] = {{.name = "say \"hi\" \\"}};
  static const spfx_field_info fields[] = {
      {.name = "Not A Name", .kind = SPFX_KIND_F64},
      {.name = "choice", .kind = SPFX_KIND_ENUM, .values = odd, .value_count = 1},
      {.name = "thing", .kind = SPFX_KIND_ASSET, .asset = "strange } kind"},
  };
  static const char *const names[] = {"entity", "color", "a__b", "a_b", "x", "end", "Bad Name", "image"};
  fixture *f = fixture_open();
  for (int i = 0; i < BAS_COUNT(names); i++)
    CHECK(spfx_registry_declare(f->registry,
                                &(spfx_type_info){.name = names[i], .field_count = 3, .fields = fields}));
  size_t errors = fixture_check(
      f, "local e = nearest('a', vector.zero)\n"
         "if e and e.a__b and e.a_b and e.color and e.image and e.entity then e.x = 1 end\nreturn {}\n");
  for (int i = 0; i < f->count; i++) printf("  %d %s\n", f->seen[i].line, f->seen[i].message);
  CHECK_INT(errors, 0);
  fixture_close(f);
}
