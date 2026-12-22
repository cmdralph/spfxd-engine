// Materials, project settings and the schema the engine gives documents.
#include "support.h"

#include <spfx/tools/document.h>

typedef struct store {
  spfx_store *store;
  const spfx_doc_schema *schema;
  reports reports;
} store;

static void store_start(store *s) {
  *s = (store){.schema = prj_engine_schema_create((spfx_allocator){0})};
  CHECK(s->schema != NULL);
  s->store = spfx_store_create(&(spfx_store_desc){.schema = s->schema, .diag = report_sink(&s->reports)});
}

static void store_stop(store *s) {
  spfx_store_destroy(s->store);
  prj_engine_schema_destroy(s->schema);
}

static spfx_id load(store *s, const char *path, const char *text) {
  spfx_id doc = spfx_store_load(s->store, path, (spfx_id){0}, text, strlen(text));
  CHECK(doc.value != 0);
  return doc;
}

static spfx_id load_file(store *s, const char *path) {
  static char text[64 * 1024];
  FILE *file = fopen(path, "rb");
  CHECK(file != NULL);
  if (!file) return (spfx_id){0};
  size_t size = fread(text, 1, sizeof(text) - 1, file);
  fclose(file);
  text[size] = 0;
  return load(s, path, text);
}

static spfx_material_payload material(store *s, const char *body, reports *r) {
  char text[1024];
  snprintf(text, sizeof(text), "spfx = \"material 1\"\nid = \"1fv4dk79q9g8\"\n%s", body);
  spfx_id doc = load(s, "materials/a.material.toml", text);
  spfx_material_payload payload;
  imp_material_read(s->store, doc, "materials/a.material.toml", report_sink(r), &payload);
  return payload;
}

TEST(a_material_document_becomes_its_payload) {
  store s;
  store_start(&s);
  reports r = {0};
  spfx_material_payload m = material(&s,
                                     "base_color = \"#FF8000\"\nemissive = [2.0, 0.0, 0.5]\n"
                                     "roughness = 0.25\nmetallic = 1\ndouble_sided = true\ncutout = true\n"
                                     "base_color_map = \"@8j47e65gh2bh art/stone.png\"\n",
                                     &r);
  CHECK_INT(r.count, 0);
  CHECK_NEAR(m.color.r, 1, 0);
  CHECK_NEAR(m.color.g, 128 / 255.0, 1e-6);
  CHECK_NEAR(m.color.a, 1, 0);
  CHECK_NEAR(m.emissive.r, 2, 0);
  CHECK_NEAR(m.emissive.b, 0.5, 0);
  CHECK_NEAR(m.roughness, 0.25, 0);
  CHECK_NEAR(m.metallic, 1, 0);
  CHECK_INT(m.flags, SPFX_MATERIAL_DOUBLE_SIDED | SPFX_MATERIAL_CUTOUT);
  CHECK_INT(m.image.value, spfx_id_parse("8j47e65gh2bh").value);
  store_stop(&s);
}

TEST(a_material_may_use_a_picture_inside_a_model) {
  store s;
  store_start(&s);
  reports r = {0};
  spfx_material_payload m = material(&s, "base_color_map = \"@1h15g5e4g7x0:image/pic\"\n", &r);
  CHECK_INT(m.image.value, imp_part_id(spfx_id_parse("1h15g5e4g7x0"), "image/pic").value);
  store_stop(&s);
}

TEST(wrong_material_values_are_reported_and_get_their_defaults) {
  store s;
  store_start(&s);
  reports r = {0};
  spfx_material_payload m = material(&s,
                                     "base_color = \"red\"\nroughness = 1.5\nmetallic = \"yes\"\n"
                                     "cutout = 1\nbase_color_map = 3\n",
                                     &r);
  CHECK_INT(r.count, 5);
  CHECK(reported(&r, "import.material-value"));
  CHECK_NEAR(m.color.r, 1, 0);
  CHECK_NEAR(m.roughness, 0.8, 1e-6);
  CHECK_NEAR(m.metallic, 0, 0);
  CHECK_INT(m.flags, 0);
  CHECK_INT(m.image.value, 0);
  store_stop(&s);
}

typedef struct cooked_settings {
  spfx_settings_payload head;
  const uint8_t *data;
  spfx_bytes bytes;
} cooked_settings;

static bool cook(store *s, spfx_id doc, cooked_settings *out, reports *r) {
  *out = (cooked_settings){0};
  if (!imp_settings_cook(s->store, doc, "project.toml", (spfx_allocator){0}, report_sink(r), &out->bytes))
    return false;
  memcpy(&out->head, out->bytes.ptr, sizeof(out->head));
  out->data = out->bytes.ptr;
  return true;
}

static bool settings(store *s, const char *body, cooked_settings *out, reports *r) {
  size_t size = strlen(body) + 128;
  char *text = malloc(size);
  snprintf(text, size, "spfx = \"project 1\"\nid = \"59s346q3d25v\"\n%s", body);
  spfx_id doc = load(s, "project.toml", text);
  free(text);
  return cook(s, doc, out, r);
}

static void settings_free(cooked_settings *c) {
  bas_free(bas_allocator_or_default((spfx_allocator){0}), (void *)(uintptr_t)c->bytes.ptr, c->bytes.len);
}

static const char *string_at(const cooked_settings *c, uint32_t offset) {
  return (const char *)c->data + c->head.strings_offset + offset;
}

static spfx_settings_action action_at(const cooked_settings *c, uint32_t i) {
  spfx_settings_action a;
  memcpy(&a, c->data + c->head.actions_offset + i * sizeof(a), sizeof(a));
  return a;
}

static spfx_settings_binding binding_at(const cooked_settings *c, uint32_t i) {
  spfx_settings_binding b;
  memcpy(&b, c->data + c->head.bindings_offset + i * sizeof(b), sizeof(b));
  return b;
}

TEST(the_example_project_becomes_settings) {
  store s;
  store_start(&s);
  spfx_id doc = load_file(&s, "tests/data/projects/coin-cave/project.toml");
  CHECK_INT(s.reports.count, 0);
  reports r = {0};
  cooked_settings c;
  CHECK(cook(&s, doc, &c, &r));
  CHECK_INT(r.count, 0);
  CHECK_STR(string_at(&c, c.head.name), "Coin Cave");
  CHECK_INT(c.head.window_width, 1280);
  CHECK_INT(c.head.window_height, 720);
  CHECK_INT(c.head.tick_rate, 60);
  CHECK_NEAR(c.head.pixels_per_unit, 16, 0);
  CHECK_INT(c.head.start_scene.value, spfx_id_parse("2f5kznwj47ta").value);
  CHECK_INT(c.head.action_count, 3);
  CHECK_INT(c.head.binding_count, 10);
  CHECK_STR(string_at(&c, action_at(&c, 0).name), "move_left");
  CHECK_INT(action_at(&c, 0).binding_count, 4);
  CHECK_STR(string_at(&c, action_at(&c, 2).name), "jump");
  CHECK_INT(action_at(&c, 2).first_binding, 8);
  spfx_settings_binding stick = binding_at(&c, 3), expected;
  CHECK(imp_binding_parse("pad:left_x-", &expected));
  CHECK(!memcmp(&stick, &expected, sizeof(stick)));
  CHECK_INT(stick.sign, -1);
  CHECK_INT(c.head.strings_offset + c.head.strings_size, c.bytes.len);
  settings_free(&c);
  store_stop(&s);
}

TEST(a_project_that_says_nothing_has_usable_settings) {
  store s;
  store_start(&s);
  reports r = {0};
  cooked_settings c;
  CHECK(settings(&s, "", &c, &r));
  CHECK_INT(c.head.window_width, 1280);
  CHECK_INT(c.head.window_height, 720);
  CHECK_INT(c.head.tick_rate, 60);
  CHECK_NEAR(c.head.pixels_per_unit, 100, 0);
  CHECK_INT(c.head.start_scene.value, 0);
  CHECK_INT(c.head.action_count, 0);
  CHECK_STR(string_at(&c, c.head.name), "");
  settings_free(&c);
  store_stop(&s);
}

TEST(wrong_settings_are_reported_and_left_at_their_defaults) {
  store s;
  store_start(&s);
  reports r = {0};
  cooked_settings c;
  CHECK(settings(&s,
                 "window.size = [1280]\nworld.tick_rate = 0\nworld.pixels_per_unit = \"16\"\n"
                 "start_scene = \"level one\"\n\n[action.64f5v37e3s3e]\nname = \"jump\"\n"
                 "keys = [\"key:spce\", \"key:space\"]\n\n[action.08jt97kb6cq6]\nname = \"jump\"\n\n"
                 "[action.843dzvmxxqkf]\nkeys = []\n",
                 &c, &r));
  CHECK_INT(c.head.window_width, 1280);
  CHECK_INT(c.head.tick_rate, 60);
  CHECK_NEAR(c.head.pixels_per_unit, 100, 0);
  CHECK_INT(c.head.start_scene.value, 0);
  CHECK_INT(c.head.action_count, 1);
  CHECK_INT(c.head.binding_count, 1);
  CHECK_INT(r.count, 7); // Size, rate, pixels, scene, the key, the second "jump", the nameless one.
  CHECK_INT(r.errors, 0);
  settings_free(&c);
  store_stop(&s);
}

TEST(more_bindings_than_a_game_can_hold_are_refused) {
  store s;
  store_start(&s);
  size_t size = (size_t)SPFX_SETTINGS_MAX_BINDINGS * 12 + 256;
  char *body = malloc(size);
  size_t used = (size_t)snprintf(body, size, "[action.64f5v37e3s3e]\nname = \"a\"\nkeys = [");
  for (uint32_t i = 0; i <= SPFX_SETTINGS_MAX_BINDINGS; i++)
    used += (size_t)snprintf(body + used, size - used, "\"key:a\",");
  snprintf(body + used, size - used, "]\n");
  reports r = {0};
  cooked_settings c;
  CHECK(!settings(&s, body, &c, &r));
  CHECK_INT(r.errors, 1);
  CHECK(!c.bytes.ptr);
  free(body);
  store_stop(&s);
}

TEST(binding_names_parse_and_near_misses_are_suggested) {
  spfx_settings_binding b;
  CHECK(imp_binding_parse("key:a", &b));
  CHECK(imp_binding_parse("mouse:left", &b));
  CHECK(imp_binding_parse("pad:south", &b));
  CHECK(imp_binding_parse("pad:left_x+", &b));
  CHECK_INT(b.sign, 1);
  CHECK(!imp_binding_parse("pad:left_x", &b)); // A stick needs a direction.
  CHECK(!imp_binding_parse("key:", &b));
  CHECK(!imp_binding_parse("", &b));
  CHECK_STR(imp_binding_suggest("key:spce"), "key:space");
  CHECK(!imp_binding_suggest("something else entirely"));
}

// ---- The schema ----

static spfx_doc_field_rule rule_of(store *s, const char *type, const char *kind, const char *key) {
  spfx_doc_field_rule rule = {0};
  if (!s->schema->field(s->schema->user, type, kind, key, &rule))
    test_fail(__FILE__, __LINE__, "no rule for %s %s %s", type, kind, key);
  return rule;
}

TEST(the_schema_knows_the_components_the_world_has) {
  store s;
  store_start(&s);
  spfx_doc_field_rule rule = rule_of(&s, "scene", "entity", "transform.position");
  CHECK_INT(rule.type, SPFX_DOC_FIELD_VEC3);
  CHECK_STR(rule.default_value, "[0.0, 0.0, 0.0]");
  CHECK_INT(rule_of(&s, "scene", "entity", "light.color").type, SPFX_DOC_FIELD_COLOR);
  CHECK_INT(rule_of(&s, "scene", "entity", "light.kind").type, SPFX_DOC_FIELD_ENUM);
  CHECK_INT(rule_of(&s, "scene", "entity", "sprite.image").type, SPFX_DOC_FIELD_ASSET);
  CHECK_INT(rule_of(&s, "scene", "entity", "mesh.materials").type, SPFX_DOC_FIELD_LIST);
  CHECK_INT(rule_of(&s, "scene", "entity", "script.player.source").type, SPFX_DOC_FIELD_ASSET);
  CHECK_INT(rule_of(&s, "scene", "entity", "script.player.disabled").type, SPFX_DOC_FIELD_BOOL);
  CHECK_INT(rule_of(&s, "scene", "entity", "tags").type, SPFX_DOC_FIELD_LIST);
  const spfx_doc_schema *schema = s.schema;
  spfx_doc_field_rule unused;
  CHECK(!schema->field(schema->user, "scene", "entity", "light.nothing", &unused));
  CHECK(!schema->field(schema->user, "scene", "entity", "script.player.speed", &unused));
  CHECK(!schema->field(schema->user, "scene", "entity", "script.player.", &unused));
  // A bare name has a rule exactly when there is such a component.
  CHECK_INT(rule_of(&s, "scene", "entity", "light").type, SPFX_DOC_FIELD_ANY);
  CHECK_INT(rule_of(&s, "scene", "entity", "script.anything").type, SPFX_DOC_FIELD_ANY);
  CHECK(!schema->field(schema->user, "scene", "entity", "ligth", &unused));
  CHECK(!schema->field(schema->user, "scene", "entity", "script", &unused));
  CHECK(!schema->field(schema->user, "scene", "entity", "script.", &unused));
  CHECK(!schema->field(schema->user, "material", "", "light.color", &unused));
  CHECK(schema->object_kind(schema->user, "scene", "entity"));
  CHECK(schema->object_kind(schema->user, "project", "action"));
  CHECK(!schema->object_kind(schema->user, "scene", "action"));
  CHECK(!schema->object_kind(schema->user, "material", "entity"));
  // Fields are written in the order their component declares them.
  CHECK(rule_of(&s, "scene", "entity", "transform.position").order <
        rule_of(&s, "scene", "entity", "transform.scale").order);
  store_stop(&s);
}

TEST(the_example_project_loads_without_complaint) {
  store s;
  store_start(&s);
  load_file(&s, "tests/data/projects/coin-cave/project.toml");
  load_file(&s, "tests/data/projects/coin-cave/materials/stone.material.toml");
  load_file(&s, "tests/data/projects/coin-cave/scenes/level1.scene.toml");
  load_file(&s, "tests/data/projects/coin-cave/art/hero.png.meta.toml");
  load_file(&s, "tests/data/projects/coin-cave/models/knight.glb.meta.toml");
  if (s.reports.count) test_fail(__FILE__, __LINE__, "%s", s.reports.message);
  store_stop(&s);
}
