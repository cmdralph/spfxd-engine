// The live link: whatever happens to the document, the linked world holds what a fresh one would.
#include "assets/assets.h"
#include "project/project.h"
#include "support.h"

#include <SDL3/SDL.h>
#include <stdlib.h>

static const char SCENE[] =
    "\n[entity.59zt24mnpzx4]\nname = \"Camera\"\ntransform.position = [0.0, 2.0, 10.0]\n"
    "camera.projection = \"orthographic\"\n"
    "\n[entity.1hy43kwjrp1x]\nname = \"Lights\"\n"
    "\n[entity.5a7z3dj8fssz]\nname = \"Sun\"\nparent = \"1hy43kwjrp1x\"\nlight.kind = \"sun\"\n"
    "\n[entity.25b9ee0zbgj0]\nname = \"Player\"\ntags = [\"hero\"]\n"
    "sprite.image = \"@" IMAGE_ID "\"\nscript.player.source = \"@" SCRIPT_ID "\"\n"
    "script.player.speed = 6.5\nscript.player.target = \"#5a7z3dj8fssz\"\n";

static spfx_at at_of(const fixture *f, const char *object) {
  return (spfx_at){f->scene, spfx_id_parse(object)};
}

static spfx_entity entity_of(const view *v, const fixture *f, const char *object) {
  return spfx_find_stable(v->world, spfx_id_derive(f->scene, spfx_id_parse(object)));
}

static const spfx_transform *transform_of(const view *v, const fixture *f, const char *object) {
  return spfx_transform_get(v->world, entity_of(v, f, object));
}

// How many entities hang below this one.
static int count_entities(const spfx_world *world, spfx_entity above) {
  int count = 0;
  for (spfx_entity e = spfx_first_child(world, above); e.id; e = spfx_next_sibling(world, e))
    count += 1 + count_entities(world, e);
  return count;
}

TEST(a_drag_is_followed_before_it_ends) {
  fixture f;
  CHECK(fixture_start(&f, "drag", SCENE));
  view *v = view_new(&f);
  CHECK(v->world != NULL);
  if (!v->world) return;
  CHECK(spfx_doc_begin(f.store, "Move"));
  for (int i = 1; i <= 3; i++) {
    float position[3] = {(float)i, 2, 10};
    CHECK(spfx_doc_set_floats(f.store, at_of(&f, "59zt24mnpzx4"), "transform.position", position, 3));
    CHECK_NEAR(transform_of(v, &f, "59zt24mnpzx4")->position.x, i, 0);
  }
  CHECK(spfx_doc_commit(f.store));
  CHECK(spfx_doc_undo(f.store, (spfx_id){0}));
  CHECK_NEAR(transform_of(v, &f, "59zt24mnpzx4")->position.x, 0, 0);
  CHECK(spfx_doc_redo(f.store, (spfx_id){0}));
  CHECK_NEAR(transform_of(v, &f, "59zt24mnpzx4")->position.x, 3, 0);
  CHECK_FRESH(&f, v, "a drag");
  view_free(&f, v);
  fixture_stop(&f);
}

TEST(a_field_change_keeps_what_the_game_changed) {
  fixture f;
  CHECK(fixture_start(&f, "keep", SCENE));
  view *v = view_new(&f);
  if (!v->world) return;
  spfx_entity camera = entity_of(v, &f, "59zt24mnpzx4");
  spfx_transform_edit(v->world, camera)->scale = (spfx_vec3){4, 4, 4};
  float position[3] = {7, 0, 0};
  CHECK(spfx_doc_set_floats(f.store, at_of(&f, "59zt24mnpzx4"), "transform.position", position, 3));
  CHECK_NEAR(spfx_transform_get(v->world, camera)->position.x, 7, 0);
  CHECK_NEAR(spfx_transform_get(v->world, camera)->scale.x, 4, 0);
  view_free(&f, v);
  fixture_stop(&f);
}

TEST(an_unknown_field_is_mentioned_when_it_comes_back) {
  fixture f;
  CHECK(fixture_start(&f, "misspelt",
                      "\n[entity.59zt24mnpzx4]\nname = \"Lamp\"\nlight.wattage = 60\nlight.range = 3.0\n"
                      "light.colour = \"red\"\n"
                      "\n[entity.25b9ee0zbgj0]\nname = \"Player\"\n"
                      "script.player.source = \"@" SCRIPT_ID "\"\nscript.player.sped = 6.5\n"));
  view *v = view_new(&f);
  if (!v->world) return;
  spfx_at lamp = at_of(&f, "59zt24mnpzx4"), player = at_of(&f, "25b9ee0zbgj0");
  reports_clear(&f.reports);
  CHECK(spfx_doc_set(f.store, lamp, "light.wattage", NULL));
  CHECK(spfx_doc_set_float(f.store, lamp, "light.range", 4));
  CHECK_INT(f.reports.count, 0); // Neither says anything about the other lines.
  CHECK(spfx_doc_undo(f.store, (spfx_id){0}));
  CHECK_INT(f.reports.count, 0);
  CHECK(spfx_doc_undo(f.store, (spfx_id){0}));
  CHECK_INT(f.reports.count, 1);
  CHECK(strstr(f.reports.all, "light.wattage") != NULL);

  reports_clear(&f.reports);
  CHECK(spfx_doc_set(f.store, player, "script.player.sped", NULL));
  CHECK_INT(f.reports.count, 0);
  CHECK(spfx_doc_undo(f.store, (spfx_id){0}));
  CHECK_INT(f.reports.count, 1);
  CHECK(strstr(f.reports.all, "script.player.sped") != NULL);
  view_free(&f, v);
  fixture_stop(&f);
}

TEST(entities_come_go_and_move_with_their_objects) {
  fixture f;
  CHECK(fixture_start(&f, "tree", SCENE));
  view *v = view_new(&f);
  if (!v->world) return;
  CHECK_INT(count_entities(v->world, (spfx_entity){0}), 4);

  CHECK(spfx_doc_remove(f.store, at_of(&f, "1hy43kwjrp1x"))); // With its child.
  CHECK_INT(count_entities(v->world, (spfx_entity){0}), 2);
  CHECK_FRESH(&f, v, "removing a parent");
  CHECK(spfx_doc_undo(f.store, (spfx_id){0}));
  CHECK_INT(count_entities(v->world, (spfx_entity){0}), 4);
  CHECK_FRESH(&f, v, "bringing it back"); // The script points at the sun again.

  spfx_at added = spfx_doc_add(f.store, at_of(&f, "1hy43kwjrp1x"), "entity", (spfx_id){0});
  CHECK(added.object.value != 0);
  CHECK_INT(count_entities(v->world, (spfx_entity){0}), 5);
  CHECK(spfx_doc_set_string(f.store, added, "name", "Lamp"));
  CHECK_FRESH(&f, v, "adding");

  CHECK(spfx_doc_move(f.store, at_of(&f, "25b9ee0zbgj0"), spfx_id_parse("1hy43kwjrp1x"), added.object));
  CHECK_FRESH(&f, v, "moving under a parent");
  CHECK(spfx_doc_move(f.store, at_of(&f, "25b9ee0zbgj0"), (spfx_id){0}, spfx_id_parse("59zt24mnpzx4")));
  CHECK_FRESH(&f, v, "moving back out");
  CHECK(spfx_doc_undo(f.store, (spfx_id){0}));
  CHECK_FRESH(&f, v, "undoing the move");
  view_free(&f, v);
  fixture_stop(&f);
}

TEST(an_outside_change_is_followed) {
  fixture f;
  CHECK(fixture_start(&f, "outside", SCENE));
  view *v = view_new(&f);
  if (!v->world) return;
  char text[4096];
  scene_text(text, sizeof(text),
             "\n[entity.1hy43kwjrp1x]\nname = \"Lamps\"\n"
             "\n[entity.59zt24mnpzx4]\nname = \"Camera\"\nparent = \"1hy43kwjrp1x\"\ncamera = {}\n"
             "\n[entity.7s3c4dwa7n36]\nname = \"New\"\nlight.range = 3.0\ntags = [\"hero\", \"new\"]\n");
  CHECK_INT(spfx_store_reload(f.store, f.scene, text, strlen(text)), 0);
  CHECK_INT(count_entities(v->world, (spfx_entity){0}), 3);
  CHECK(!spfx_alive(v->world, entity_of(v, &f, "25b9ee0zbgj0")));
  CHECK_FRESH(&f, v, "reloading");
  view_free(&f, v);
  fixture_stop(&f);
}

TEST(a_script_that_changes_is_declared_again) {
  fixture f;
  CHECK(fixture_start(&f, "script", SCENE));
  view *v = view_new(&f);
  if (!v->world) return;
  spfx_type type = spfx_registry_find(spfx_world_registry(v->world), "script:" SCRIPT_ID);
  CHECK(type != 0);
  CHECK(spfx_has(v->world, entity_of(v, &f, "25b9ee0zbgj0"), type));

  spfx_at player = at_of(&f, "25b9ee0zbgj0");
  CHECK(spfx_doc_set_string(f.store, player, "script.player.source", "@" OTHER_ID));
  CHECK(!spfx_has(v->world, entity_of(v, &f, "25b9ee0zbgj0"), type));
  CHECK_FRESH(&f, v, "choosing another script");
  CHECK(spfx_doc_undo(f.store, (spfx_id){0}));
  CHECK(spfx_has(v->world, entity_of(v, &f, "25b9ee0zbgj0"), type));
  CHECK_FRESH(&f, v, "undoing it");

  spfx_id script = spfx_id_parse(SCRIPT_ID);
  CHECK(spfx_project_find(f.project, "scripts/player.luau").value == script.value);
  f.scripts.extra = true;
  int before = f.scripts.declared;
  CHECK(spfx_doc_set_string(f.store, (spfx_at){.doc = script}, "text", "-- player, with more\n"));
  CHECK(f.scripts.declared > before);
  CHECK_FRESH(&f, v, "editing the script");

  // The script module may only know the new fields by the time the project takes the edit in.
  f.scripts.extra = false;
  CHECK(spfx_doc_set_string(f.store, (spfx_at){.doc = script}, "text", "-- player, again\n"));
  f.scripts.extra = true;
  spfx_project_update(f.project);
  CHECK_FRESH(&f, v, "the update after editing the script");
  view_free(&f, v);
  fixture_stop(&f);
}

TEST(a_script_that_is_repaired_comes_back) {
  fixture f;
  CHECK(fixture_start(&f, "repair", SCENE));
  f.scripts.broken = true;
  view *v = view_new(&f);
  if (!v->world) return;
  CHECK(reported(&f.reports, "import.scene-script"));
  CHECK(spfx_registry_find(spfx_world_registry(v->world), "script:" SCRIPT_ID) == 0);
  spfx_id script = spfx_project_find(f.project, "scripts/player.luau");
  f.scripts.broken = false;
  CHECK(spfx_doc_set_string(f.store, (spfx_at){.doc = script}, "text", "-- player, repaired\n"));
  spfx_type type = spfx_registry_find(spfx_world_registry(v->world), "script:" SCRIPT_ID);
  CHECK(type != 0);
  CHECK(spfx_has(v->world, entity_of(v, &f, "25b9ee0zbgj0"), type));
  CHECK_FRESH(&f, v, "repairing the script");
  view_free(&f, v);
  fixture_stop(&f);
}

static void look_again(const fixture *f) {
  prj_sync(f->project, (const char *const[]){""}, 1);
  spfx_project_update(f->project);
}

TEST(a_scene_file_that_returns_is_followed_again) {
  fixture f;
  CHECK(fixture_start(&f, "returns", SCENE));
  view *v = view_new(&f);
  if (!v->world) return;
  char path[700], text[4096];
  snprintf(path, sizeof(path), "%s/scenes/main.scene.toml", f.root);
  for (int i = 0; i < 2; i++) {
    CHECK(SDL_RemovePath(path));
    look_again(&f);
    // The game goes on with what it has.
    CHECK(count_entities(v->world, (spfx_entity){0}) > 0);
    scene_text(text, sizeof(text),
               i ? SCENE
                 : "\n[entity.59zt24mnpzx4]\nname = \"Camera\"\ncamera = {}\n"
                   "\n[entity.7s3c4dwa7n36]\nname = \"New\"\nlight.range = 3.0\n");
    fixture_write(&f, "scenes/main.scene.toml", text, strlen(text));
    look_again(&f);
    CHECK_INT(count_entities(v->world, (spfx_entity){0}), i ? 4 : 2);
    CHECK_FRESH(&f, v, "the file came back");
    float position[3] = {(float)i + 5, 2, 10};
    CHECK(spfx_doc_set_floats(f.store, at_of(&f, "59zt24mnpzx4"), "transform.position", position, 3));
    CHECK_NEAR(transform_of(v, &f, "59zt24mnpzx4")->position.x, i + 5, 0);
    CHECK_FRESH(&f, v, "an edit after that");
    CHECK(spfx_project_save(f.project));
    look_again(&f);
  }
  view_free(&f, v);
  fixture_stop(&f);
}

TEST(a_world_linked_twice_holds_the_scene_once) {
  fixture f;
  CHECK(fixture_start(&f, "twice", SCENE));
  view *v = view_new(&f);
  if (!v->world) return;
  spfx_entity own = spfx_spawn(v->world, &(spfx_spawn_desc){.name = "Made by the game"});
  CHECK_INT(count_entities(v->world, (spfx_entity){0}), 5);
  CHECK(spfx_project_link(f.project, f.scene, v->world));
  CHECK_INT(count_entities(v->world, (spfx_entity){0}), 5);
  CHECK(spfx_alive(v->world, own));
  spfx_despawn(v->world, own);
  CHECK_FRESH(&f, v, "linking again");
  view_free(&f, v);
  fixture_stop(&f);
}

TEST(an_unlinked_world_is_left_alone) {
  fixture f;
  CHECK(fixture_start(&f, "unlink", SCENE));
  view *v = view_new(&f), *other = view_new(&f);
  if (!v->world || !other->world) return;
  spfx_project_unlink(f.project, v->world);
  float position[3] = {9, 9, 9};
  CHECK(spfx_doc_set_floats(f.store, at_of(&f, "59zt24mnpzx4"), "transform.position", position, 3));
  CHECK_NEAR(transform_of(v, &f, "59zt24mnpzx4")->position.x, 0, 0);
  CHECK_NEAR(transform_of(other, &f, "59zt24mnpzx4")->position.x, 9, 0);
  spfx_project_unlink(f.project, v->world); // Twice does nothing.
  view_free(&f, other);
  view_free(&f, v);
  fixture_stop(&f);
}

TEST(only_a_scene_can_be_linked) {
  fixture f;
  CHECK(fixture_start(&f, "not", SCENE));
  spfx_world *world = spfx_world_create(NULL);
  reports_clear(&f.reports);
  CHECK(!spfx_project_link(f.project, spfx_id_parse(SCRIPT_ID), world));
  CHECK(reported(&f.reports, "link.not-a-scene"));
  CHECK(!spfx_project_link(f.project, spfx_id_parse("3333333333ab"), world));
  CHECK(!spfx_project_link(f.project, f.scene, NULL));
  CHECK_INT(count_entities(world, (spfx_entity){0}), 0);
  spfx_world_destroy(world);
  fixture_stop(&f);
}

// ---- Random edits ----

typedef struct random_state {
  uint64_t state;
} random_state;

static uint32_t pick(random_state *r, uint32_t limit) {
  r->state ^= r->state << 13;
  r->state ^= r->state >> 7;
  r->state ^= r->state << 17;
  return (uint32_t)((r->state >> 16) % limit);
}

#define MOST_OBJECTS 64

// Every object of the scene.
static size_t objects_of(const fixture *f, spfx_id *out) {
  size_t count = spfx_doc_children(f->store, (spfx_at){.doc = f->scene}, out, MOST_OBJECTS);
  if (count > MOST_OBJECTS) count = MOST_OBJECTS;
  for (size_t i = 0; i < count; i++) {
    size_t more = spfx_doc_children(f->store, (spfx_at){f->scene, out[i]}, out + count, MOST_OBJECTS - count);
    count += more > MOST_OBJECTS - count ? MOST_OBJECTS - count : more;
  }
  return count;
}

static void set_field(fixture *f, random_state *r, spfx_at at) {
  static const struct {
    const char *key, *values[4];
  } FIELDS[] = {
      {"name", {"\"A\"", "\"B\"", "\"Torch\"", NULL}},
      {"tags", {"[\"hero\"]", "[\"hero\", \"loud\"]", "[]", NULL}},
      {"transform.position", {"[1.0, 2.0, 3.0]", "[-4.0, 0.0, 0.5]", "\"nonsense\"", NULL}},
      {"transform.rotation", {"[0.0, 90.0, 0.0]", "[45.0, 0.0, 0.0]", "[0.0, 0.0, 0.0]", NULL}},
      {"light.range", {"3.0", "12.5", "-1.0", NULL}},
      {"light.color", {"\"#ff0000\"", "\"#00ff0080\"", "[0.5, 0.5, 0.5]", NULL}},
      {"light.kind", {"\"spot\"", "\"sun\"", "\"candle\"", NULL}},
      {"light.intensity", {"2.0", "3.0", "4.0", NULL}},
      {"camera.fov", {"40.0", "90.0", "500.0", NULL}},
      {"sprite.image", {"\"@" IMAGE_ID "\"", "\"@" IMAGE_ID ":frame/1\"", "\"\"", NULL}},
      {"sprite.layer", {"3", "-2", "100000", NULL}},
      {"mystery.value", {"1", "2", "3", NULL}},
      {"script.player.source", {"\"@" SCRIPT_ID "\"", "\"@" OTHER_ID "\"", "\"@3333333333ab\"", NULL}},
      {"script.player.speed", {"1.0", "2.5", "\"fast\"", NULL}},
      {"script.player.target", {"\"#59zt24mnpzx4\"", "\"#5a7z3dj8fssz\"", "\"#25b9ee0zbgj0\"", NULL}},
      {"script.other.source", {"\"@" OTHER_ID "\"", "\"@" SCRIPT_ID "\"", "\"\"", NULL}},
      {"script.other.disabled", {"true", "false", "true", NULL}},
      {"script.other.note", {"\"hi\"", "\"there\"", "\"far too long to fit in it\"", NULL}},
  };
  uint32_t field = pick(r, (uint32_t)(sizeof(FIELDS) / sizeof(FIELDS[0])));
  (void)spfx_doc_set(f->store, at, FIELDS[field].key, FIELDS[field].values[pick(r, 4)]);
}

static void change(fixture *f, random_state *r, char *snapshot, size_t snapshot_size) {
  spfx_id objects[MOST_OBJECTS];
  size_t count = objects_of(f, objects);
  spfx_at at = {f->scene, count ? objects[pick(r, (uint32_t)count)] : (spfx_id){0}};
  spfx_id other = count && pick(r, 3) ? objects[pick(r, (uint32_t)count)] : (spfx_id){0};
  switch (pick(r, 12)) {
  case 0:
    if (count < 24) (void)spfx_doc_add(f->store, (spfx_at){f->scene, other}, "entity", (spfx_id){0});
    break;
  case 1:
    if (count > 3) (void)spfx_doc_remove(f->store, at);
    break;
  case 2: (void)spfx_doc_move(f->store, at, other, (spfx_id){0}); break;
  case 3: (void)spfx_doc_move(f->store, at, spfx_doc_parent(f->store, at), other); break;
  case 4: {
    static const char *const COMPONENTS[] = {"light", "camera", "sprite", "environment"};
    const char *component = COMPONENTS[pick(r, 4)];
    if (spfx_doc_has_component(f->store, at, component))
      (void)spfx_doc_remove_component(f->store, at, component);
    else
      (void)spfx_doc_add_component(f->store, at, component);
    break;
  }
  case 5: (void)spfx_doc_undo(f->store, (spfx_id){0}); break;
  case 6: (void)spfx_doc_redo(f->store, (spfx_id){0}); break;
  case 7:
    // A step of several edits, sometimes thrown away.
    (void)spfx_doc_begin(f->store, "Several");
    for (uint32_t i = 0; i < 3; i++) set_field(f, r, at);
    (void)spfx_doc_add(f->store, at, "entity", (spfx_id){0});
    if (pick(r, 2))
      spfx_doc_cancel(f->store);
    else
      (void)spfx_doc_commit(f->store);
    break;
  case 8: {
    // Another program puts back an older text.
    size_t size = 0;
    char *now = spfx_store_write(f->store, f->scene, &size);
    if (!now) break;
    spfx_store_saved(f->store, f->scene, now, size);
    if (snapshot[0]) (void)spfx_store_reload(f->store, f->scene, snapshot, strlen(snapshot));
    if (pick(r, 2) && size < snapshot_size) memcpy(snapshot, now, size + 1);
    spfx_store_free(f->store, now);
    break;
  }
  default: set_field(f, r, at); break;
  }
}

TEST(after_any_edits_the_linked_world_equals_a_fresh_one) {
  for (uint64_t seed = 1; seed <= 6; seed++) {
    fixture f;
    CHECK(fixture_start(&f, "random", SCENE));
    view *v = view_new(&f);
    if (!v->world) return;
    random_state r = {seed * 0x9e3779b97f4a7c15u};
    static char snapshot[64 * 1024];
    char *start = spfx_store_write(f.store, f.scene, NULL);
    snprintf(snapshot, sizeof(snapshot), "%s", start);
    spfx_store_free(f.store, start);
    for (int step = 0; step < 150; step++) {
      // Reports are not the point here, and there are a great many.
      reports_clear(&f.reports);
      reports_clear(&v->reports);
      change(&f, &r, snapshot, sizeof(snapshot));
      char after[64];
      snprintf(after, sizeof(after), "step %d of seed %llu", step, (unsigned long long)seed);
      view *fresh = view_new(&f);
      spfx_allocator heap = {0};
      spfx_bytes a = spfx_cook(v->world, (spfx_entity){0}, f.scene, heap);
      spfx_bytes b = spfx_cook(fresh->world, (spfx_entity){0}, f.scene, heap);
      bool same = a.ptr && b.ptr && a.len == b.len && !memcmp(a.ptr, b.ptr, a.len);
      spfx_cooked_free(heap, a);
      spfx_cooked_free(heap, b);
      view_free(&f, fresh);
      if (!same) {
        CHECK_FRESH(&f, v, after); // Says what differs; one failure is enough.
        break;
      }
    }
    view_free(&f, v);
    fixture_stop(&f);
  }
}

// ---- Parts of models ----

#define ARCH_ID "3a0h5c8d3g1q"

static void listen(void *user, const spfx_diag *diag) {
  reports *r = user;
  r->count++;
  size_t used = strlen(r->codes);
  snprintf(r->codes + used, sizeof(r->codes) - used, "%s ", diag->code);
}

// Loads a part of the model as a renderer does, and says how that ended and how far right it reaches.
static ast_state load_part(fixture *f, const char *part, reports *r, float *right) {
  spfx_assets *assets =
      ast_create(&(ast_desc){.source = spfx_project_source(f->project), .diag = {listen, r}});
  const ast_mesh *mesh = ast_get_mesh(assets, spfx_id_derive_name(spfx_id_parse(ARCH_ID), part));
  Uint64 end = SDL_GetTicks() + 10000;
  while (mesh->state == AST_LOADING && SDL_GetTicks() < end) {
    spfx_project_update(f->project);
    ast_update(assets, true);
    SDL_Delay(1);
  }
  for (int i = 0; i < 20; i++) { // Nothing more may come after that.
    spfx_project_update(f->project);
    ast_update(assets, true);
  }
  ast_state state = mesh->state;
  if (right) *right = mesh->max.x;
  ast_destroy(assets);
  return state;
}

static void put_model(const fixture *f, bool damaged) {
  char folder[600];
  snprintf(folder, sizeof(folder), "%s/models", f->root);
  SDL_CreateDirectory(folder);
  size_t size = 0;
  void *model = SDL_LoadFile("examples/lantern/models/arch.glb", &size);
  CHECK(model != NULL);
  fixture_write(f, "models/arch.glb", model, damaged ? size / 2 : size);
  SDL_free(model);
  static const char sidecar[] = "spfx = \"asset 1\"\nid = \"" ARCH_ID "\"\n";
  fixture_write(f, "models/arch.glb.meta.toml", sidecar, sizeof(sidecar) - 1);
  look_again(f);
}

static const char ARCH[] = "\n[entity.59zt24mnpzx4]\nname = \"Arch\"\n"
                           "mesh.mesh = \"@" ARCH_ID ":mesh/arch models/arch.glb\"\n";

TEST(a_model_that_was_never_cooked_is_not_missing) {
  for (int linked = 0; linked < 2; linked++) {
    fixture f;
    CHECK(fixture_start(&f, "model", ARCH));
    put_model(&f, false);
    reports_clear(&f.reports);
    view *v = linked ? view_new(&f) : NULL;
    reports r = {0};
    CHECK_INT(load_part(&f, "mesh/arch", &r, NULL), AST_READY);
    CHECK_STR(r.codes, "");
    CHECK_STR(f.reports.all, "");
    CHECK_INT(load_part(&f, "mesh/none", &r, NULL), AST_FAILED);
    CHECK_STR(r.codes, "asset.missing ");
    if (v) view_free(&f, v);
    fixture_stop(&f);
  }
}

// Moves the model's first point, which lies at the start of the second chunk.
static void widen_model(const fixture *f, float x) {
  char path[600];
  snprintf(path, sizeof(path), "%s/models/arch.glb", f->root);
  size_t size = 0;
  uint8_t *model = SDL_LoadFile(path, &size);
  uint32_t text = 0;
  if (model && size > 28) memcpy(&text, model + 12, sizeof(text));
  bool whole = text && 28 + (size_t)text + sizeof(x) <= size;
  CHECK(whole);
  if (whole) {
    memcpy(model + 28 + text, &x, sizeof(x));
    fixture_write(f, "models/arch.glb", model, size);
  }
  SDL_free(model);
}

TEST(a_model_cooked_last_time_is_not_missing) {
  for (int round = 0; round < 4; round++) {
    bool linked = round & 1, edited = round & 2;
    fixture f;
    CHECK(fixture_start(&f, "again", ARCH));
    put_model(&f, false);
    reports r = {0};
    float right = 0;
    view *v = linked ? view_new(&f) : NULL;
    CHECK_INT(load_part(&f, "mesh/arch", &r, &right), AST_READY);
    CHECK_NEAR(right, 1.88f, 0.001f);
    if (v) view_free(&f, v);
    fixture_stop(&f);

    if (edited) widen_model(&f, 5);
    reports_clear(&f.reports);
    CHECK(fixture_reopen(&f));
    v = linked ? view_new(&f) : NULL;
    CHECK_INT(load_part(&f, "mesh/arch", &r, &right), AST_READY);
    CHECK_NEAR(right, edited ? 5.0f : 1.88f, 0.001f);
    CHECK_STR(r.codes, "");
    CHECK_STR(f.reports.all, "");
    if (v) view_free(&f, v);
    fixture_stop(&f);
  }
}

TEST(a_damaged_model_is_reported_once_and_ends_the_wait) {
  fixture f;
  CHECK(fixture_start(&f, "broken", ARCH));
  put_model(&f, true);
  reports_clear(&f.reports);
  view *v = view_new(&f);
  reports r = {0};
  CHECK_INT(load_part(&f, "mesh/arch", &r, NULL), AST_FAILED);
  CHECK_STR(r.codes, "");
  CHECK_INT(f.reports.count, 1);
  CHECK(strstr(f.reports.message, "models/arch.glb") != NULL);
  put_model(&f, false);
  CHECK_INT(load_part(&f, "mesh/arch", &r, NULL), AST_READY);
  CHECK_STR(r.codes, "");
  CHECK_INT(f.reports.count, 1);
  view_free(&f, v);
  fixture_stop(&f);
}

// ---- The same every time ----

enum { CROWD = 24 };

// Has a scene's file go and come back twice, and writes down which entity each object got then. The places of
// the first ones are given out again only after a frame.
static void refill(spfx_entity out[CROWD]) {
  char objects[4096] = "", ids[CROWD][SPFX_ID_TEXT_SIZE], path[700], text[8192];
  size_t used = 0;
  for (int i = 0; i < CROWD; i++) {
    spfx_id_format((spfx_id){(uint64_t)(i * 7 % CROWD + 1) * 0x9e3779b97f4a7c15u >> 8}, ids[i]);
    used += (size_t)snprintf(objects + used, sizeof(objects) - used, "\n[entity.%s]\nname = \"E%d\"\n",
                             ids[i], i);
  }
  fixture f;
  CHECK(fixture_start(&f, "order", objects));
  view *v = view_new(&f);
  snprintf(path, sizeof(path), "%s/scenes/main.scene.toml", f.root);
  scene_text(text, sizeof(text), objects);
  for (int round = 0; round < 2; round++) {
    CHECK(SDL_RemovePath(path));
    look_again(&f);
    fixture_write(&f, "scenes/main.scene.toml", text, strlen(text));
    look_again(&f);
    spfx_world_frame_begin(v->world, 1);
    spfx_world_frame_sync(v->world);
    spfx_world_frame_end(v->world);
  }
  for (int i = 0; i < CROWD; i++) {
    out[i] = entity_of(v, &f, ids[i]);
    CHECK(out[i].id != 0);
  }
  view_free(&f, v);
  fixture_stop(&f);
}

TEST(a_refilled_world_is_the_same_every_time) {
  spfx_entity first[CROWD], again[CROWD];
  refill(first);
  for (int run = 0; run < 3; run++) {
    refill(again);
    CHECK(!memcmp(first, again, sizeof(first)));
  }
}

TEST(switching_off_is_followed_live) {
  fixture f;
  CHECK(fixture_start(&f, "off-live", SCENE));
  view *v = view_new(&f);
  if (!v->world) return;
  spfx_at lights = at_of(&f, "1hy43kwjrp1x"), sun = at_of(&f, "5a7z3dj8fssz");
#define ON(object) spfx_active(v->world, entity_of(v, &f, object))
  CHECK(spfx_doc_set(f.store, lights, "active", "false"));
  CHECK(!ON("1hy43kwjrp1x") && !ON("5a7z3dj8fssz") && ON("25b9ee0zbgj0"));
  CHECK_FRESH(&f, v, "switching off");
  CHECK(spfx_doc_undo(f.store, (spfx_id){0}));
  CHECK(ON("1hy43kwjrp1x") && ON("5a7z3dj8fssz"));
  CHECK_FRESH(&f, v, "undoing it");
  CHECK(spfx_doc_redo(f.store, (spfx_id){0}));
  CHECK(!ON("1hy43kwjrp1x"));
  CHECK(spfx_doc_set(f.store, sun, "active", "false"));
  CHECK(spfx_doc_set(f.store, lights, "active", NULL));
  CHECK(ON("1hy43kwjrp1x") && !ON("5a7z3dj8fssz"));
  CHECK_FRESH(&f, v, "a child with its own value");
  // Removed and brought back, it is off again.
  CHECK(spfx_doc_remove(f.store, lights));
  CHECK(spfx_doc_undo(f.store, (spfx_id){0}));
  CHECK(ON("1hy43kwjrp1x") && !ON("5a7z3dj8fssz"));
  CHECK_FRESH(&f, v, "bringing it back");
#undef ON
  CHECK(!spfx_doc_set(f.store, sun, "active", "\"no\""));
  view_free(&f, v);
  fixture_stop(&f);
}
