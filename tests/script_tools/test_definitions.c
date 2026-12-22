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
  static const char *const names[] = {"entity",   "color", "a__b",        "a_b",         "x",    "end",
                                      "Bad Name", "image", "audio_asset", "other_asset", "paint"};
  fixture *f = fixture_open();
  for (int i = 0; i < BAS_COUNT(names); i++)
    CHECK(spfx_registry_declare(f->registry,
                                &(spfx_type_info){.name = names[i], .field_count = 3, .fields = fields}));
  size_t errors = fixture_check(
      f, "local e = nearest('a', vector.zero)\n"
         "if e and e.a__b and e.a_b and e.color and e.image and e.other_asset then e.x = 1 end\nreturn {}\n");
  for (int i = 0; i < f->count; i++) printf("  %d %s\n", f->seen[i].line, f->seen[i].message);
  CHECK_INT(errors, 0);
  // paint is a component here and a function of every entity: both can be reached.
  CHECK_INT(fixture_check(f, "local fields = spfx.fields({ paint = spfx.need.paint })\n"
                             "type Self = typeof(fields)\nlocal M = { fields = fields }\n"
                             "function M.start(self: Self)\n  self.entity:paint(color.red)\n"
                             "  self.paint.choice = 'say \"hi\" \\\\'\nend\nreturn M\n"),
            0);
  for (int i = 0; i < f->count; i++) printf("  %d %s\n", f->seen[i].line, f->seen[i].message);
  fixture_close(f);
}

// Sheets spell names through these, so they have to agree with the text above.
TEST(sheets_get_the_same_names) {
  fixture *f = fixture_open();
  bas_arena arena;
  bas_arena_init(&arena, bas_allocator_or_default((spfx_allocator){0}), 0);
  CHECK_STR(sct_component_type(&arena, "robot_arm"), "RobotArm");
  CHECK_STR(sct_component_type(&arena, "color"), "Component_color");
  CHECK_STR(sct_component_type(&arena, "audio_asset"), "Component_audio_asset");
  spfx_str text = sct_definitions(f->registry, NULL, 0, &arena);
  size_t count;
  const char *const *components = sct_components(f->registry, &arena, &count);
  CHECK(count > 1);
  for (size_t i = 0; i < count; i++)
    expect_part(text.ptr, bas_arena_printf(&arena, "    read %s: %s?\n", components[i],
                                           sct_component_type(&arena, components[i])));
  for (const char *const *name = sct_entity_members(); *name; name++)
    if (!strstr(text.ptr, bas_arena_printf(&arena, " %s: ", *name)))
      expect_part(text.ptr, bas_arena_printf(&arena, "function %s(self", *name));

  const spfx_function_info *function;
  int offered = 0;
  for (uint32_t i = 0; (function = spfx_registry_function(f->registry, i)); i++) {
    bool method;
    if (!sct_function_offered(function, &method)) {
      if (!strcmp(function->name, "paint") || !strcmp(function->name, "quake"))
        test_fail(__FILE__, __LINE__, "%s isn't offered", function->name);
      continue;
    }
    offered++;
    CHECK(strcmp(function->name, "wait") != 0);
    expect_part(text.ptr, bas_arena_printf(&arena, method ? "    function %s(self" : "declare function %s(",
                                           function->name));
  }
  CHECK(offered >= 2);
  bas_arena_free(&arena);
  fixture_close(f);
}
