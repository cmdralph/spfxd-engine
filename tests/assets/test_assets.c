// The cache without a graphics card: states, placeholders, changes, needs and turns.
#include "support.h"

#include <spfx/world.h>

typedef struct fixture {
  heap memory;
  reports said;
  fake *source;
  spfx_assets *assets;
} fixture;

static void begin(fixture *t) {
  *t = (fixture){.source = fake_create()};
  t->assets = ast_create(&(ast_desc){
      .source = &t->source->source, .allocator = heap_allocator(&t->memory), .diag = report_sink(&t->said)});
}

static void end(fixture *t) {
  ast_destroy(t->assets);
  fake_destroy(t->source);
  CHECK_INT(t->memory.bytes, 0);
}

static bool no_change(spfx_assets *assets) {
  spfx_id id;
  spfx_blob_type type;
  return !ast_next_change(assets, &id, &type);
}

TEST(nothing_named_gives_the_defaults) {
  fixture t;
  begin(&t);
  const ast_image *image = ast_get_image(t.assets, ID(0));
  const ast_mesh *mesh = ast_get_mesh(t.assets, ID(0));
  const ast_material *material = ast_get_material(t.assets, ID(0));
  CHECK(image->state == AST_READY && image->width == 1 && image->height == 1);
  CHECK(mesh->state == AST_READY && mesh->part_count == 0);
  CHECK(material->state == AST_READY && material->image.value == 0);
  CHECK_NEAR(material->color.r, 1, 0);
  CHECK_NEAR(material->roughness, 0.8, 1e-6);
  ast_state state = AST_READY;
  CHECK(!ast_get_scene(t.assets, ID(0), &state) && state == AST_FAILED);
  ast_update(t.assets, true);
  CHECK_INT(t.source->gets, 0);
  CHECK_INT(t.said.count, 0);
  end(&t);
}

TEST(an_image_is_a_placeholder_until_it_arrives) {
  fixture t;
  begin(&t);
  fake_put(t.source, 5, SPFX_LOAD_PENDING, (blob){0});
  const ast_image *image = ast_get_image(t.assets, ID(5));
  CHECK(image->state == AST_LOADING && image->width && image->height);
  for (int i = 0; i < 3; i++) ast_update(t.assets, false);
  CHECK_INT(t.source->gets, 3);
  CHECK(image->state == AST_LOADING);
  uint32_t version = image->version;

  fake_put(t.source, 5, SPFX_LOAD_READY, image_blob(5, 30, 20, 1));
  CHECK(image->state == AST_LOADING); // Nothing changes between updates.
  ast_update(t.assets, false);
  CHECK(ast_get_image(t.assets, ID(5)) == image);
  CHECK(image->state == AST_READY && image->version > version);
  CHECK_INT(image->width, 30);
  CHECK_INT(image->height, 20);
  CHECK(no_change(t.assets)); // The first arrival is no change.

  int gets = t.source->gets;
  ast_update(t.assets, false);
  CHECK_INT(t.source->gets, gets);
  CHECK_INT(t.said.count, 0);
  end(&t);
}

TEST(a_missing_asset_is_reported_once_and_can_still_come) {
  fixture t;
  begin(&t);
  const ast_image *image = ast_get_image(t.assets, ID(7));
  const ast_mesh *mesh = ast_get_mesh(t.assets, ID(8));
  const ast_material *material = ast_get_material(t.assets, ID(9));
  for (int i = 0; i < 4; i++) {
    ast_update(t.assets, false);
    ast_get_image(t.assets, ID(7));
  }
  CHECK_INT(t.said.count, 3);
  CHECK_STR(t.said.code, "asset.missing");
  CHECK(image->state == AST_FAILED && image->width > 1);
  CHECK(mesh->state == AST_FAILED && !mesh->part_count);
  CHECK(material->state == AST_FAILED && material->color.r > 0.99f);

  fake_put(t.source, 7, SPFX_LOAD_READY, image_blob(7, 4, 4, 1));
  fake_announce(t.source, 7);
  ast_update(t.assets, false);
  CHECK(image->state == AST_READY && image->width == 4);
  spfx_id id;
  spfx_blob_type type;
  CHECK(ast_next_change(t.assets, &id, &type) && id.value == 7 && type == SPFX_BLOB_TEXTURE);
  CHECK(no_change(t.assets));
  end(&t);
}

// The source has said why, so a second message would only hide the first.
TEST(a_source_that_fails_is_left_to_say_why) {
  fixture t;
  begin(&t);
  fake_put(t.source, 3, SPFX_LOAD_FAILED, (blob){0});
  const ast_material *material = ast_get_material(t.assets, ID(3));
  ast_update(t.assets, false);
  ast_update(t.assets, false);
  CHECK_INT(t.said.count, 0);
  CHECK(material->state == AST_FAILED);
  end(&t);
}

TEST(a_damaged_or_missing_new_version_leaves_the_old_one) {
  fixture t;
  begin(&t);
  fake_put(t.source, 5, SPFX_LOAD_READY, mesh_blob(5, 10));
  const ast_mesh *mesh = ast_get_mesh(t.assets, ID(5));
  ast_update(t.assets, true);
  CHECK(mesh->state == AST_READY);
  uint32_t version = mesh->version;
  const ast_mesh_part *parts = mesh->parts;

  blob damaged = mesh_blob(5, 12);
  damaged.size -= 2;
  fake_put(t.source, 5, SPFX_LOAD_READY, damaged);
  fake_announce(t.source, 5);
  ast_update(t.assets, true);
  CHECK_INT(t.said.count, 1);
  fake_put(t.source, 5, SPFX_LOAD_UNKNOWN, (blob){0});
  fake_announce(t.source, 5);
  ast_update(t.assets, true);
  CHECK_INT(t.said.count, 2);
  CHECK(mesh->state == AST_READY && mesh->version == version && mesh->parts == parts);
  CHECK_INT(mesh->parts[0].index_count, 24);
  CHECK(no_change(t.assets));

  fake_put(t.source, 5, SPFX_LOAD_READY, mesh_blob(5, 20));
  fake_announce(t.source, 5);
  ast_update(t.assets, true);
  CHECK(mesh->version > version && mesh->parts[0].index_count == 54);
  CHECK(!no_change(t.assets));
  end(&t);
}

TEST(a_wrong_type_is_a_placeholder_and_one_report) {
  fixture t;
  begin(&t);
  fake_put(t.source, 5, SPFX_LOAD_READY, mesh_blob(5, 3));
  const ast_image *image = ast_get_image(t.assets, ID(5));
  ast_update(t.assets, true);
  for (int i = 0; i < 3; i++) {
    CHECK(ast_get_image(t.assets, ID(5)) == image);
    ast_update(t.assets, true);
  }
  CHECK_INT(t.said.count, 1);
  CHECK_STR(t.said.code, "asset.wrong-type");
  CHECK_STR(t.said.message, "An asset is used as a picture, but it's a mesh.");
  CHECK(image->state == AST_FAILED && image->width > 1);
  const ast_mesh *mesh = ast_get_mesh(t.assets, ID(5));
  CHECK(mesh->state == AST_READY && mesh->part_count == 1);
  ast_state state = AST_READY;
  CHECK(!ast_get_payload(t.assets, ID(5), SPFX_BLOB_SCRIPT, &state).len && state == AST_FAILED);
  CHECK_INT(t.said.count, 2);

  // It becomes a picture after all.
  fake_put(t.source, 5, SPFX_LOAD_READY, image_blob(5, 8, 9, 0));
  fake_announce(t.source, 5);
  ast_update(t.assets, true);
  CHECK(image->state == AST_READY && image->height == 9);
  CHECK(mesh->state == AST_FAILED && !mesh->part_count);
  end(&t);
}

TEST(preload_follows_needs_even_in_circles) {
  fixture t;
  begin(&t);
  uint64_t to_b[] = {2, 3}, to_a[] = {1};
  fake_put(t.source, 1, SPFX_LOAD_READY, make_blob(SPFX_BLOB_SCRIPT, 1, to_b, 2, "one", 3));
  fake_put(t.source, 2, SPFX_LOAD_READY, make_blob(SPFX_BLOB_SCRIPT, 2, to_a, 1, "two", 3));
  fake_put(t.source, 3, SPFX_LOAD_READY, material_blob(3, 4));
  fake_put(t.source, 4, SPFX_LOAD_PENDING, (blob){0});
  spfx_id first[] = {ID(1), ID(0)};
  CHECK(ast_preload(t.assets, first, 0));
  CHECK(!ast_preload(t.assets, first, 2));
  ast_update(t.assets, false);
  CHECK(!ast_preload(t.assets, first, 2)); // The picture behind the material isn't there.
  CHECK(ast_get_material(t.assets, ID(3))->state == AST_READY);

  // A failure counts as arrived: the game must not wait for ever.
  fake_put(t.source, 4, SPFX_LOAD_FAILED, (blob){0});
  ast_update(t.assets, false);
  CHECK(ast_preload(t.assets, first, 2));
  CHECK(ast_get_image(t.assets, ID(4))->state == AST_FAILED);
  CHECK_INT(t.said.count, 0);
  end(&t);
}

TEST(payloads_are_handed_out_as_they_are) {
  fixture t;
  begin(&t);
  fake_put(t.source, 1, SPFX_LOAD_READY, make_blob(SPFX_BLOB_SCRIPT, 1, NULL, 0, "print()", 7));
  fake_put(t.source, 2, SPFX_LOAD_READY, make_blob(SPFX_BLOB_SETTINGS, 2, NULL, 0, NULL, 0));
  ast_state state = AST_READY;
  CHECK(!ast_get_payload(t.assets, ID(1), SPFX_BLOB_SCRIPT, &state).len && state == AST_LOADING);
  ast_get_payload(t.assets, ID(2), SPFX_BLOB_SETTINGS, NULL);
  ast_update(t.assets, false);
  spfx_bytes script = ast_get_payload(t.assets, ID(1), SPFX_BLOB_SCRIPT, &state);
  CHECK(state == AST_READY && script.len == 7 && !memcmp(script.ptr, "print()", 7));
  CHECK(!ast_get_payload(t.assets, ID(2), SPFX_BLOB_SETTINGS, &state).len && state == AST_READY);

  fake_put(t.source, 1, SPFX_LOAD_READY, make_blob(SPFX_BLOB_SCRIPT, 1, NULL, 0, "new", 3));
  fake_announce(t.source, 1);
  ast_update(t.assets, false);
  script = ast_get_payload(t.assets, ID(1), SPFX_BLOB_SCRIPT, &state);
  CHECK(script.len == 3 && !memcmp(script.ptr, "new", 3));
  end(&t);
}

TEST(changes_come_in_order_and_once_each) {
  fixture t;
  begin(&t);
  for (uint64_t id = 1; id <= 4; id++) {
    fake_put(t.source, id, SPFX_LOAD_READY, material_blob(id, 0));
    ast_get_material(t.assets, ID(id));
  }
  ast_update(t.assets, false);
  CHECK(no_change(t.assets));
  uint64_t order[] = {3, 1, 3, 99, 2};
  for (int i = 0; i < 5; i++) {
    fake_announce(t.source, order[i]);
    if (i == 1) ast_update(t.assets, false);
  }
  ast_update(t.assets, false);
  uint64_t expected[] = {3, 1, 2};
  for (int i = 0; i < 3; i++) {
    spfx_id id = {0};
    spfx_blob_type type;
    CHECK(ast_next_change(t.assets, &id, &type));
    CHECK_INT(id.value, expected[i]);
  }
  CHECK(no_change(t.assets));
  end(&t);
}

TEST(thousands_of_small_assets_are_spread_but_all_arrive) {
  fixture t;
  begin(&t);
  for (uint64_t id = 1; id <= FAKE_MAX; id++) {
    fake_put(t.source, id, SPFX_LOAD_READY, material_blob(id, 0));
    ast_get_material(t.assets, ID(id));
  }
  ast_update(t.assets, false);
  CHECK(ast_get_material(t.assets, ID(1))->state == AST_READY);
  CHECK(ast_get_material(t.assets, ID(FAKE_MAX))->state == AST_LOADING);
  int updates = 1;
  while (ast_get_material(t.assets, ID(FAKE_MAX))->state == AST_LOADING && updates < 100) {
    ast_update(t.assets, false);
    updates++;
  }
  CHECK(updates > 1 && updates < 10);
  CHECK_INT(t.source->gets, FAKE_MAX);
  end(&t);
}

TEST(all_takes_in_everything_there_is_at_once) {
  fixture t;
  begin(&t);
  for (uint64_t id = 1; id < 1000; id++) fake_put(t.source, id, SPFX_LOAD_READY, material_blob(id, id + 1));
  fake_put(t.source, 1000, SPFX_LOAD_READY, mesh_blob(1000, 100000));
  spfx_id first = ID(1);
  ast_preload(t.assets, &first, 1);
  ast_update(t.assets, true);
  CHECK(ast_preload(t.assets, &first, 1));
  CHECK(ast_get_mesh(t.assets, ID(1000))->wide);
  end(&t);
}

TEST(a_steady_frame_allocates_nothing) {
  fixture t;
  begin(&t);
  fake_put(t.source, 1, SPFX_LOAD_READY, material_blob(1, 2));
  fake_put(t.source, 2, SPFX_LOAD_READY, image_blob(2, 16, 16, 0));
  fake_put(t.source, 3, SPFX_LOAD_PENDING, (blob){0});
  spfx_id ids[] = {ID(1), ID(3), ID(4)};
  int calls = 0;
  for (int frame = 0; frame < 10; frame++) {
    if (frame == 3) calls = t.memory.calls;
    ast_update(t.assets, false);
    ast_preload(t.assets, ids, 3);
    ast_get_material(t.assets, ID(1));
    ast_get_image(t.assets, ID(2));
    ast_get_image(t.assets, ID(3));
    ast_get_mesh(t.assets, ID(4));
  }
  CHECK_INT(t.memory.calls, calls);
  end(&t);
}

TEST(finding_names_a_near_match) {
  fixture t;
  begin(&t);
  fake_put(t.source, 6, SPFX_LOAD_PENDING, (blob){0});
  t.source->items[0].path = "art/hero.png";
  CHECK_INT(ast_find(t.assets, "art/hero.png").value, 6);
  CHECK_INT(t.said.count, 0);
  const char *near[] = {"./art/hero.png", "art\\hero.png", "/Art/Hero.PNG"};
  for (int i = 0; i < 3; i++) {
    CHECK_INT(ast_find(t.assets, near[i]).value, 0);
    CHECK_INT(t.said.count, i + 1);
    CHECK_STR(t.said.hint, "Did you mean \"art/hero.png\"?");
  }
  CHECK_INT(ast_find(t.assets, "art/villain.png").value, 0);
  CHECK(!strstr(t.said.hint, "Did you mean"));
  CHECK_INT(ast_find(t.assets, "").value, 0);
  CHECK_INT(ast_find(t.assets, NULL).value, 0);
  char longer[2000];
  memset(longer, 'A', sizeof(longer));
  longer[sizeof(longer) - 1] = 0;
  CHECK_INT(ast_find(t.assets, longer).value, 0);
  end(&t);
}

TEST(without_a_source_everything_is_missing) {
  reports said = {0};
  spfx_assets *assets = ast_create(&(ast_desc){.diag = report_sink(&said)});
  const ast_image *image = ast_get_image(assets, ID(1));
  ast_update(assets, true);
  CHECK(image->state == AST_FAILED);
  CHECK_INT(ast_find(assets, "x").value, 0);
  CHECK_INT(said.count, 2);
  ast_destroy(assets);
  ast_destroy(NULL);
}

TEST(a_scene_is_loaded_and_replaced_with_its_registry) {
  heap memory = {0};
  reports said = {0};
  spfx_registry *registry = spfx_registry_create(heap_allocator(&memory), report_sink(&said));
  spfx_world *world = spfx_world_create(&(spfx_world_desc){.registry = registry});
  spfx_bytes cooked = spfx_cook(world, (spfx_entity){0}, ID(5), heap_allocator(&memory));
  CHECK(cooked.len > 0);
  fake *source = fake_create();
  spfx_assets *assets = ast_create(&(ast_desc){.source = &source->source,
                                               .registry = registry,
                                               .allocator = heap_allocator(&memory),
                                               .diag = report_sink(&said)});
  fake_put(source, 5, SPFX_LOAD_READY, make_blob(SPFX_BLOB_SCENE, 5, NULL, 0, cooked.ptr, cooked.len));
  ast_state state;
  CHECK(!ast_get_scene(assets, ID(5), &state) && state == AST_LOADING);
  ast_update(assets, false);
  spfx_prefab *scene = ast_get_scene(assets, ID(5), &state);
  CHECK(scene && state == AST_READY);

  CHECK(ast_get_scene(assets, ID(5), NULL) == scene);

  // Damaged or empty: the old scene stays, and the world module says what is wrong, once.
  for (int i = 0; i < 2; i++) {
    said.count = 0;
    size_t size = i ? 0 : cooked.len - 1;
    fake_put(source, 5, SPFX_LOAD_READY, make_blob(SPFX_BLOB_SCENE, 5, NULL, 0, cooked.ptr, size));
    fake_announce(source, 5);
    ast_update(assets, false);
    CHECK(ast_get_scene(assets, ID(5), &state) == scene && state == AST_READY);
    int count = said.count;
    CHECK(count > 0);
    CHECK(ast_get_scene(assets, ID(5), NULL) == scene);
    CHECK_INT(said.count, count);
  }
  // Even after reading it again.
  said.count = 0;
  ast_forget_scenes(assets);
  CHECK(ast_get_scene(assets, ID(5), &state) && state == AST_READY);
  CHECK_INT(said.count, 0);

  fake_put(source, 5, SPFX_LOAD_READY, make_blob(SPFX_BLOB_SCENE, 5, NULL, 0, cooked.ptr, cooked.len));
  fake_announce(source, 5);
  ast_update(assets, false);
  CHECK(ast_get_scene(assets, ID(5), &state) && state == AST_READY);
  CHECK(!no_change(assets));

  spfx_cooked_free(heap_allocator(&memory), cooked);
  ast_destroy(assets);
  spfx_world_destroy(world);
  spfx_registry_destroy(registry);
  fake_destroy(source);
  CHECK_INT(memory.bytes, 0);
}

TEST(a_scene_that_never_was_good_fails_once_until_it_changes) {
  fixture t;
  begin(&t); // Without a registry no scene can be read.
  fake_put(t.source, 5, SPFX_LOAD_READY, make_blob(SPFX_BLOB_SCENE, 5, NULL, 0, "bad", 3));
  ast_get_scene(t.assets, ID(5), NULL);
  ast_update(t.assets, false);
  CHECK_INT(t.said.count, 0); // Nobody has looked yet.
  ast_state state = AST_READY;
  for (int i = 0; i < 3; i++) CHECK(!ast_get_scene(t.assets, ID(5), &state) && state == AST_FAILED);
  CHECK_INT(t.said.count, 1);
  CHECK_STR(t.said.code, "asset.no-registry");
  ast_forget_scenes(t.assets);
  CHECK(!ast_get_scene(t.assets, ID(5), &state) && state == AST_FAILED);
  CHECK_INT(t.said.count, 2);
  end(&t);
}

// Script types appear only once the scripts are loaded, which is after the scene has arrived.
TEST(a_scene_keeps_the_fields_of_types_that_come_after_it) {
  const spfx_field_info fields[] = {{.name = "coins", .kind = SPFX_KIND_U32, .size = 4}};
  const spfx_type_info script = {.name = "script:test", .field_count = 1, .fields = fields};
  reports said = {0};
  spfx_registry *author = spfx_registry_create((spfx_allocator){0}, report_sink(&said));
  spfx_type type = spfx_registry_declare(author, &script);
  CHECK(type);
  spfx_world *world = spfx_world_create(&(spfx_world_desc){.registry = author});
  uint32_t coins = 7;
  spfx_add(world, spfx_spawn(world, NULL), type, &coins);
  spfx_bytes cooked = spfx_cook(world, (spfx_entity){0}, ID(5), (spfx_allocator){0});
  spfx_world_destroy(world);
  spfx_registry_destroy(author);

  spfx_registry *registry = spfx_registry_create((spfx_allocator){0}, report_sink(&said));
  world = spfx_world_create(&(spfx_world_desc){.registry = registry});
  fake *source = fake_create();
  spfx_assets *assets =
      ast_create(&(ast_desc){.source = &source->source, .registry = registry, .diag = report_sink(&said)});
  fake_put(source, 5, SPFX_LOAD_READY, make_blob(SPFX_BLOB_SCENE, 5, NULL, 0, cooked.ptr, cooked.len));
  spfx_id id = ID(5);
  ast_preload(assets, &id, 1);
  ast_update(assets, true);
  CHECK(ast_preload(assets, &id, 1));
  CHECK_INT(said.count, 0); // Not read yet, so nothing was unknown.

  type = spfx_registry_declare(registry, &script);
  for (int round = 0; round < 2; round++) { // As it arrived, and read again.
    spfx_prefab *scene = ast_get_scene(assets, id, NULL);
    CHECK(scene);
    spfx_entity root = scene ? spfx_instantiate(world, scene, NULL) : (spfx_entity){0};
    const uint32_t *value = spfx_get(world, root, type);
    CHECK(value && *value == 7);
    ast_forget_scenes(assets);
  }
  CHECK_INT(said.count, 0);
  ast_destroy(assets);
  spfx_world_destroy(world);
  spfx_registry_destroy(registry);
  spfx_cooked_free((spfx_allocator){0}, cooked);
  fake_destroy(source);
}

TEST(needs_that_could_not_be_loaded_are_listed) {
  fixture t;
  begin(&t);
  uint64_t scene[] = {2, 3, 4, 5, 6};
  fake_put(t.source, 1, SPFX_LOAD_READY, make_blob(SPFX_BLOB_SCENE, 1, scene, 5, "x", 1));
  fake_put(t.source, 2, SPFX_LOAD_FAILED, (blob){0});
  fake_put(t.source, 3, SPFX_LOAD_READY, material_blob(3, 7)); // Its picture, 7, isn't known.
  fake_put(t.source, 4, SPFX_LOAD_PENDING, (blob){0});
  fake_put(t.source, 5, SPFX_LOAD_READY, make_blob(SPFX_BLOB_SCRIPT, 99, NULL, 0, "a", 1)); // Damaged.
  fake_put(t.source, 6, SPFX_LOAD_READY, make_blob(SPFX_BLOB_SCRIPT, 6, NULL, 0, "a", 1));
  spfx_id found[8] = {0};
  CHECK_INT(ast_list_needs(t.assets, ID(1), SPFX_BLOB_NONE, found, 8), 0); // Loading isn't failing.
  ast_update(t.assets, true);
  CHECK_INT(ast_list_needs(t.assets, ID(1), SPFX_BLOB_NONE, found, 8), 3);
  CHECK_INT(found[0].value + found[1].value + found[2].value, 2 + 5 + 7);
  CHECK_INT(t.said.count, 2); // The unknown one and the damaged one. The source spoke for the other.
  fake_put(t.source, 2, SPFX_LOAD_READY, make_blob(SPFX_BLOB_SCRIPT, 2, NULL, 0, "b", 1));
  fake_announce(t.source, 2);
  ast_update(t.assets, true);
  CHECK_INT(ast_list_needs(t.assets, ID(1), SPFX_BLOB_NONE, NULL, 0), 2);
  // A new version that fails takes nothing away.
  fake_put(t.source, 2, SPFX_LOAD_FAILED, (blob){0});
  fake_announce(t.source, 2);
  ast_update(t.assets, true);
  CHECK_INT(ast_list_needs(t.assets, ID(1), SPFX_BLOB_NONE, NULL, 0), 2);
  end(&t);
}

TEST(needs_are_listed_by_type_once_each) {
  fixture t;
  begin(&t);
  uint64_t scene[] = {2, 3, 4}, first[] = {3, 4}, second[] = {1, 2, 9};
  fake_put(t.source, 1, SPFX_LOAD_READY, make_blob(SPFX_BLOB_SCENE, 1, scene, 3, "x", 1));
  fake_put(t.source, 2, SPFX_LOAD_READY, make_blob(SPFX_BLOB_SCRIPT, 2, first, 2, "a", 1));
  fake_put(t.source, 3, SPFX_LOAD_READY, make_blob(SPFX_BLOB_SCRIPT, 3, second, 3, "b", 1));
  fake_put(t.source, 4, SPFX_LOAD_READY, material_blob(4, 0));
  fake_put(t.source, 9, SPFX_LOAD_PENDING, (blob){0});
  spfx_id found[4] = {0};
  CHECK_INT(ast_list_needs(t.assets, ID(1), SPFX_BLOB_SCRIPT, found, 4), 0); // Nothing has arrived.
  ast_update(t.assets, true);
  CHECK_INT(ast_list_needs(t.assets, ID(1), SPFX_BLOB_SCRIPT, found, 4), 2);
  CHECK(found[0].value + found[1].value == 5 && found[0].value != found[1].value && !found[2].value);
  CHECK_INT(ast_list_needs(t.assets, ID(2), SPFX_BLOB_SCRIPT, found, 4), 2); // Itself included.
  CHECK_INT(ast_list_needs(t.assets, ID(1), SPFX_BLOB_MATERIAL, found, 4), 1);
  CHECK_INT(ast_list_needs(t.assets, ID(1), SPFX_BLOB_MESH, found, 4), 0);
  CHECK_INT(ast_list_needs(t.assets, ID(1), SPFX_BLOB_NONE, found, 4), 0);
  CHECK_INT(ast_list_needs(t.assets, ID(0), SPFX_BLOB_SCRIPT, found, 4), 0);
  spfx_id one[2] = {{0}, {77}};
  CHECK_INT(ast_list_needs(t.assets, ID(1), SPFX_BLOB_SCRIPT, one, 1), 2);
  CHECK(one[0].value && one[1].value == 77);
  CHECK_INT(ast_list_needs(t.assets, ID(1), SPFX_BLOB_SCRIPT, NULL, 0), 2);
  end(&t);
}
