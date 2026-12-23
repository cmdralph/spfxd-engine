// Scene documents cooked through the project, and what a game loads from them.
#include "support.h"

#include <SDL3/SDL.h>

static const char EVERY_KIND[] =
    "\n[entity.59zt24mnpzx4]\nname = \"Camera\"\n"
    "transform.position = [1.0, 2.0, 3.0]\ntransform.rotation = [10.0, 20.0, 30.0]\n"
    "transform.scale = [2.0, 2.0, 2.0]\n"
    "camera.projection = \"orthographic\"\ncamera.fov = 45.0\ncamera.priority = -3\n"
    "camera.background = \"#336699\"\n"
    "\n[entity.25b9ee0zbgj0]\nname = \"Player\"\ntags = [\"hero\", \"loud\"]\n"
    "sprite.image = \"@" IMAGE_ID " art/hero.png\"\nsprite.region = [1.0, 2.0, 3.0, 4.0]\n"
    "sprite.size = [5.0, 6.0]\nsprite.frame = 7\nsprite.layer = -8\nsprite.flip_x = true\n"
    "mesh.materials = [\"@1fv4dk79q9g8\", \"@1h15g5e4g7x0:material/Wood\"]\n"
    "mesh.mesh = \"@1h15g5e4g7x0:mesh/Body\"\n"
    "script.player.source = \"@" SCRIPT_ID "\"\nscript.player.speed = 6.5\n"
    "script.player.target = \"#59zt24mnpzx4\"\nscript.player.note = \"hello\"\n"
    "script.player.disabled = true\n";

static const void *component(const view *v, const fixture *f, const char *object, const char *type) {
  spfx_entity e = spfx_find_stable(v->world, spfx_id_derive(f->scene, spfx_id_parse(object)));
  return spfx_get(v->world, e, spfx_registry_find(spfx_world_registry(v->world), type));
}

static const spfx_field_info *field_of(const view *v, const char *type, const char *name) {
  spfx_registry *registry = spfx_world_registry(v->world);
  const spfx_type_info *info = spfx_registry_type(registry, spfx_registry_find(registry, type));
  for (uint32_t i = 0; info && i < info->field_count; i++)
    if (!strcmp(info->fields[i].name, name)) return &info->fields[i];
  return NULL;
}

static void read_field(const view *v, const fixture *f, const char *object, const char *type,
                       const char *name, void *out, size_t size) {
  const unsigned char *data = component(v, f, object, type);
  const spfx_field_info *field = field_of(v, type, name);
  memset(out, 0, size);
  if (data && field)
    memcpy(out, data + field->offset, size);
  else
    test_fail(__FILE__, __LINE__, "no %s.%s", type, name);
}

#define CHECK_FIELD(type_, object, component_, name, ...)                                                    \
  do {                                                                                                       \
    type_ actual_, expected_ = __VA_ARGS__;                                                                  \
    read_field(v, &f, object, component_, name, &actual_, sizeof(actual_));                                  \
    if (memcmp(&actual_, &expected_, sizeof(actual_)))                                                       \
      test_fail(__FILE__, __LINE__, "%s.%s is wrong", component_, name);                                     \
  } while (0)

typedef struct two {
  float v[2];
} two;
typedef struct four {
  float v[4];
} four;

TEST(every_kind_of_field_reaches_the_cooked_scene) {
  fixture f;
  CHECK(fixture_start(&f, "kinds", EVERY_KIND));
  view *v = view_new(&f);
  CHECK(v->world != NULL);
  if (!v->world) return;
  if (v->reports.count) test_fail(__FILE__, __LINE__, "%s", v->reports.all);
  if (f.reports.count) test_fail(__FILE__, __LINE__, "%s", f.reports.all);

  const spfx_transform *t = spfx_transform_get(v->world, spfx_find(v->world, (spfx_entity){0}, "Camera"));
  CHECK(t != NULL);
  if (!t) return;
  CHECK_NEAR(t->position.y, 2, 0);
  CHECK_NEAR(t->rotation.z, 30, 0);
  CHECK_NEAR(t->scale.x, 2, 0);
  CHECK_FIELD(uint32_t, "59zt24mnpzx4", "camera", "projection", 1);
  CHECK_FIELD(float, "59zt24mnpzx4", "camera", "fov", 45.0f);
  CHECK_FIELD(int32_t, "59zt24mnpzx4", "camera", "priority", -3);
  CHECK_FIELD(four, "59zt24mnpzx4", "camera", "background",
              {{0x33 / 255.0f, 0x66 / 255.0f, 0x99 / 255.0f, 1}});
  CHECK_FIELD(float, "59zt24mnpzx4", "camera", "height", 10.0f); // Unset: the default.
  CHECK_FIELD(spfx_id, "25b9ee0zbgj0", "sprite", "image", spfx_id_parse(IMAGE_ID));
  CHECK_FIELD(four, "25b9ee0zbgj0", "sprite", "region", {{1, 2, 3, 4}});
  CHECK_FIELD(two, "25b9ee0zbgj0", "sprite", "size", {{5, 6}});
  CHECK_FIELD(uint32_t, "25b9ee0zbgj0", "sprite", "frame", 7);
  CHECK_FIELD(int32_t, "25b9ee0zbgj0", "sprite", "layer", -8);
  CHECK_FIELD(bool, "25b9ee0zbgj0", "sprite", "flip_x", true);
  spfx_id wood = imp_part_id(spfx_id_parse("1h15g5e4g7x0"), "material/Wood");
  spfx_id body = imp_part_id(spfx_id_parse("1h15g5e4g7x0"), "mesh/Body");
  CHECK_FIELD(spfx_id, "25b9ee0zbgj0", "mesh", "mesh", body);
  spfx_id materials[8];
  read_field(v, &f, "25b9ee0zbgj0", "mesh", "materials", materials, sizeof(materials));
  CHECK_INT(materials[0].value, spfx_id_parse("1fv4dk79q9g8").value);
  CHECK_INT(materials[1].value, wood.value);
  CHECK_INT(materials[2].value, 0);
  CHECK(component(v, &f, "25b9ee0zbgj0", "hero") != NULL);
  CHECK(component(v, &f, "25b9ee0zbgj0", "loud") != NULL);
  const char *script = "script:" SCRIPT_ID;
  CHECK_FIELD(float, "25b9ee0zbgj0", script, "speed", 6.5f);
  CHECK_FIELD(bool, "25b9ee0zbgj0", script, "disabled", true);
  CHECK_FIELD(spfx_id, "25b9ee0zbgj0", script, "source", spfx_id_parse(SCRIPT_ID));
  CHECK_FIELD(spfx_entity, "25b9ee0zbgj0", script, "target", spfx_find(v->world, (spfx_entity){0}, "Camera"));
  char note[16];
  read_field(v, &f, "25b9ee0zbgj0", script, "note", note, sizeof(note));
  CHECK_STR(note, "hello");

  blob cooked;
  CHECK(fixture_cook(&f, f.scene, &cooked));
  spfx_bytes live = spfx_cook(v->world, (spfx_entity){0}, f.scene, (spfx_allocator){0});
  CHECK_INT(cooked.payload.len, live.len);
  CHECK(cooked.payload.len == live.len && !memcmp(cooked.payload.ptr, live.ptr, live.len));
  spfx_cooked_free((spfx_allocator){0}, live);
  // What it shows is loaded with it.
  CHECK(blob_needs(&cooked, spfx_id_parse(IMAGE_ID)));
  CHECK(blob_needs(&cooked, spfx_id_parse(SCRIPT_ID)));
  CHECK(blob_needs(&cooked, body));
  CHECK(blob_needs(&cooked, wood));
  CHECK(blob_needs(&cooked, spfx_id_parse("1fv4dk79q9g8")));

  spfx_registry *registry = spfx_registry_create((spfx_allocator){0}, (spfx_diag_sink){0});
  scripts module = {0};
  CHECK(fixture_declare(&module, spfx_id_parse(SCRIPT_ID), registry) != 0);
  spfx_prefab *prefab = spfx_prefab_load(registry, cooked.payload, (spfx_diag_sink){0});
  CHECK(prefab != NULL);
  spfx_prefab_destroy(prefab);
  spfx_registry_destroy(registry);
  view_free(&f, v);
  fixture_stop(&f);
}

TEST(what_is_not_known_is_reported_and_skipped) {
  fixture f;
  CHECK(fixture_start(&f, "unknown",
                      "\n[entity.59zt24mnpzx4]\nname = \"Box\"\nrigid_body_2d = {}\n"
                      "box_collider_2d.size = [0.8, 1.6]\nlight.wattage = 60\nlight.range = 3.0\n"));
  reports_clear(&f.reports);
  view *v = view_new(&f);
  CHECK(v->world != NULL);
  if (!v->world) return;
  CHECK(reported(&f.reports, "import.scene-unknown-component"));
  CHECK(reported(&f.reports, "import.scene-unknown-field"));
  CHECK(strstr(f.reports.all, "\"Box\" has a part the engine doesn't know: \"rigid_body_2d\".") != NULL);
  CHECK(strstr(f.reports.all, "\"Box\" has a part the engine doesn't know: \"box_collider_2d\".") != NULL);
  CHECK(strstr(f.reports.all, "\"Box\" has a value the engine doesn't know: \"light.wattage\".") != NULL);
  CHECK_STR(f.reports.hint,
            "It may be misspelled or come from a newer version. It stays in the file but does nothing.");
  CHECK_INT(f.reports.errors, 0);
  CHECK_FIELD(float, "59zt24mnpzx4", "light", "range", 3.0f);
  blob cooked;
  reports_clear(&f.reports);
  CHECK(fixture_cook(&f, f.scene, &cooked));
  CHECK(cooked.payload.len > 0);
  // Whoever only cooks the scene reads the same.
  CHECK(strstr(f.reports.all, "has a value the engine doesn't know: \"light.wattage\".") != NULL);
  CHECK(strstr(f.reports.hint, "stays in the file") != NULL);
  view_free(&f, v);
  fixture_stop(&f);
}

TEST(wrong_values_are_reported_and_get_their_defaults) {
  fixture f;
  CHECK(fixture_start(&f, "wrong",
                      "\n[entity.59zt24mnpzx4]\nname = \"A/B\"\ncamera.fov = 500.0\n"
                      "camera.priority = 1.5\ncamera.projection = \"fisheye\"\nlight.range = 0.01\n"
                      "tags = [\"light\"]\n"
                      "script.lost.speed = 1.0\nscript.one.source = \"@" SCRIPT_ID "\"\n"
                      "script.two.source = \"@" SCRIPT_ID "\"\nscript.none.source = \"@3333333333ab\"\n"
                      "\n[entity.25b9ee0zbgj0]\nscript.player.source = \"@" SCRIPT_ID "\"\n"
                      "script.player.target = \"#3333333333ab\"\n"
                      "script.player.note = \"far too long to fit in it\"\n"));
  reports_clear(&f.reports);
  view *v = view_new(&f);
  CHECK(v->world != NULL);
  if (!v->world) return;
  CHECK_INT(f.reports.errors, 0);
  CHECK(reported(&f.reports, "import.scene-name"));
  CHECK(reported(&f.reports, "import.scene-value"));
  CHECK(reported(&f.reports, "import.scene-tag"));
  CHECK(reported(&f.reports, "import.scene-script"));
  CHECK(reported(&f.reports, "import.scene-missing"));
  CHECK(strstr(f.reports.all, "camera.fov") != NULL);
  CHECK(strstr(f.reports.all, "camera.priority") != NULL);
  CHECK(strstr(f.reports.all, "script.player.note") != NULL);
  CHECK(spfx_find(v->world, (spfx_entity){0}, "A-B").id != 0);
  CHECK_FIELD(float, "59zt24mnpzx4", "camera", "fov", 60.0f);
  CHECK_FIELD(int32_t, "59zt24mnpzx4", "camera", "priority", 0);
  CHECK_FIELD(uint32_t, "59zt24mnpzx4", "camera", "projection", 0);
  CHECK_FIELD(float, "59zt24mnpzx4", "light", "range", 0.01f); // The smallest one allowed.
  CHECK_FIELD(spfx_entity, "25b9ee0zbgj0", "script:" SCRIPT_ID, "target", {0});
  view_free(&f, v);
  fixture_stop(&f);
}

TEST(a_scene_with_prefabs_is_refused_and_says_where) {
  static const char *const USES[] = {
      "prefab = \"@777zxyyk596n prefabs/coin.prefab.toml\"",
      "inside.2penecfseczp.light.range = 4.0",
  };
  for (int i = 0; i < 2; i++) {
    char objects[512];
    snprintf(objects, sizeof(objects),
             "\n[entity.59zt24mnpzx4]\nname = \"A\"\n\n[entity.25b9ee0zbgj0]\nname = \"Coin\"\n%s\n",
             USES[i]);
    fixture f;
    CHECK(fixture_start(&f, "prefab", objects));
    reports_clear(&f.reports);
    blob cooked;
    CHECK(!fixture_cook(&f, f.scene, &cooked));
    CHECK(reported(&f.reports, "import.scene-prefab"));
    CHECK(strstr(f.reports.all, "this version has no prefabs") != NULL);
    CHECK(strstr(f.reports.all, "line 9") != NULL);
    reports_clear(&f.reports);
    view *v = view_new(&f);
    CHECK(v->world == NULL);
    CHECK(reported(&f.reports, "import.scene-prefab"));
    view_free(&f, v);
    // The file keeps the lines.
    char *text = spfx_store_write(f.store, f.scene, NULL);
    CHECK(text && strstr(text, USES[i]) != NULL);
    spfx_store_free(f.store, text);
    fixture_stop(&f);
  }
}

TEST(a_scene_without_the_script_module_leaves_scripts_out) {
  fixture f;
  CHECK(
      fixture_start(&f, "noscripts", "\n[entity.59zt24mnpzx4]\nscript.player.source = \"@" SCRIPT_ID "\"\n"));
  imp_set_script_declarer(f.project, NULL, NULL);
  reports_clear(&f.reports);
  view *v = view_new(&f);
  CHECK(v->world != NULL);
  if (!v->world) return;
  CHECK(reported(&f.reports, "import.scene-script"));
  CHECK(spfx_registry_find(spfx_world_registry(v->world), "script:" SCRIPT_ID) == 0);
  view_free(&f, v);
  fixture_stop(&f);
}

TEST(the_same_document_cooks_to_the_same_bytes) {
  fixture a, b;
  CHECK(fixture_start(&a, "same-a", EVERY_KIND));
  CHECK(fixture_start(&b, "same-b", EVERY_KIND));
  blob first, second;
  CHECK(fixture_cook(&a, a.scene, &first));
  CHECK(fixture_cook(&b, b.scene, &second));
  CHECK_INT(first.payload.len, second.payload.len);
  CHECK(first.payload.len == second.payload.len &&
        !memcmp(first.payload.ptr, second.payload.ptr, first.payload.len));
  CHECK_INT(first.need_count, second.need_count);
  fixture_stop(&a);
  fixture_stop(&b);
}

TEST(the_example_project_cooks_but_for_its_prefabs) {
  const char *out = SDL_getenv("SPFX_TEST_OUTPUT");
  char user[600];
  snprintf(user, sizeof(user), "%s/world_link-example-user-%llu", out ? out : ".",
           (unsigned long long)SDL_GetPerformanceCounter());
  fixture f = {0};
  f.project = spfx_project_open(&(spfx_project_desc){
      .root = "tests/data/projects/coin-cave", .user_dir = user, .workers = 0, .read_only = true});
  CHECK(f.project != NULL);
  if (!f.project) return;
  static const char *const COOKED[] = {"art/hero.png", "art/stone.png", "models/knight.glb",
                                       "materials/stone.material.toml", "project.toml"};
  for (size_t i = 0; i < sizeof(COOKED) / sizeof(COOKED[0]); i++) {
    spfx_id asset = spfx_project_find(f.project, COOKED[i]);
    blob cooked;
    if (!asset.value || !fixture_cook(&f, asset, &cooked))
      test_fail(__FILE__, __LINE__, "%s did not cook", COOKED[i]);
  }
  blob level;
  CHECK(!fixture_cook(&f, spfx_project_find(f.project, "scenes/level1.scene.toml"), &level));
  fixture_stop(&f);
}

static spfx_entity loaded(const spfx_world *world, const fixture *f, const char *object) {
  return spfx_find_stable(world, spfx_id_derive(f->scene, spfx_id_parse(object)));
}

TEST(a_switched_off_entity_is_cooked_off_with_what_is_below_it) {
  fixture f;
  CHECK(fixture_start(
      &f, "off",
      "\n[entity.59zt24mnpzx4]\nname = \"Lights\"\nactive = false\n"
      "\n[entity.5a7z3dj8fssz]\nname = \"Sun\"\nparent = \"59zt24mnpzx4\"\nlight.kind = \"sun\"\n"
      "\n[entity.1hy43kwjrp1x]\nname = \"Lamp\"\nparent = \"59zt24mnpzx4\"\nactive = false\n"
      "\n[entity.25b9ee0zbgj0]\nname = \"Player\"\nactive = true\n"));
  blob cooked;
  CHECK(fixture_cook(&f, f.scene, &cooked));
  // As a program without the editor loads it.
  spfx_world *world = spfx_world_create(NULL);
  spfx_prefab *scene = spfx_prefab_load(spfx_world_registry(world), cooked.payload, (spfx_diag_sink){0});
  CHECK(scene != NULL);
  spfx_instantiate(world, scene, NULL);
  CHECK(!spfx_active(world, loaded(world, &f, "59zt24mnpzx4")));
  CHECK(!spfx_active(world, loaded(world, &f, "5a7z3dj8fssz")));
  CHECK(!spfx_active(world, loaded(world, &f, "1hy43kwjrp1x")));
  CHECK(spfx_active(world, loaded(world, &f, "25b9ee0zbgj0")));
  // A child keeps its own value.
  spfx_set_active(world, loaded(world, &f, "59zt24mnpzx4"), true);
  CHECK(spfx_active(world, loaded(world, &f, "5a7z3dj8fssz")));
  CHECK(!spfx_active(world, loaded(world, &f, "1hy43kwjrp1x")));
  CHECK_INT(f.reports.errors, 0);
  spfx_prefab_destroy(scene);
  spfx_world_destroy(world);
  fixture_stop(&f);
}

TEST(an_active_that_is_no_bool_is_reported_and_the_entity_stays_on) {
  static const char *const WRONG[] = {"\"no\"", "0", "[false]"};
  for (int i = 0; i < 3; i++) {
    char objects[256];
    snprintf(objects, sizeof(objects), "\n[entity.59zt24mnpzx4]\nname = \"Lamp\"\nactive = %s\n", WRONG[i]);
    fixture f;
    CHECK(fixture_start(&f, "off-wrong", objects));
    reports_clear(&f.reports);
    view *v = view_new(&f);
    CHECK(v->world != NULL);
    if (!v->world) return;
    CHECK(spfx_active(v->world, loaded(v->world, &f, "59zt24mnpzx4")));
    CHECK(reported(&v->reports, "import.scene-active") || reported(&f.reports, "import.scene-active"));
    CHECK(strstr(v->reports.all, "Lamp") || strstr(f.reports.all, "Lamp"));
    CHECK(strstr(v->reports.all, "main.scene.toml") || strstr(f.reports.all, "main.scene.toml"));
    view_free(&f, v);
    fixture_stop(&f);
  }
}
