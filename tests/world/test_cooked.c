// Cooking, loading and placing scenes. test_cooked_damage.c has the hostile files.
#include "test.h"
#include "world/cooked_fixture.h"

typedef struct heard {
  int count, errors;
  char code[32], message[1024];
  uint64_t asset;
} heard;

static void hear(void *user, const spfx_diag *diag) {
  heard *h = user;
  h->count++;
  h->errors += diag->severity == SPFX_ERROR;
  h->asset = diag->asset.value;
  snprintf(h->code, sizeof(h->code), "%s", diag->code);
  snprintf(h->message, sizeof(h->message), "%s", diag->message);
}

typedef struct stage {
  heard log;
  spfx_registry *registry;
  spfx_world *w;
} stage;

static void stage_open(stage *s) {
  *s = (stage){0};
  s->registry = spfx_registry_create((spfx_allocator){0}, (spfx_diag_sink){hear, &s->log});
  fixture_declare(s->registry);
  s->w = spfx_world_create(&(spfx_world_desc){.registry = s->registry, .diag = {hear, &s->log}});
}

static void stage_close(stage *s) {
  spfx_world_destroy(s->w);
  spfx_registry_destroy(s->registry);
}

static spfx_prefab *load(stage *s, spfx_bytes blob) {
  return spfx_prefab_load(s->registry, blob, (spfx_diag_sink){hear, &s->log});
}

static spfx_bytes cook(spfx_world *w, spfx_entity root, uint64_t asset) {
  return spfx_cook(w, root, (spfx_id){asset}, (spfx_allocator){0});
}

static void uncook(spfx_bytes blob) {
  spfx_cooked_free((spfx_allocator){0}, blob);
}

static bool same_bytes(spfx_bytes a, spfx_bytes b) {
  return a.len == b.len && a.len > 0 && !memcmp(a.ptr, b.ptr, a.len);
}

// A prefab of the fixture's hero and the two entities below it.
static spfx_prefab *hero_prefab(stage *s, uint64_t asset) {
  spfx_world *w = spfx_world_create(&(spfx_world_desc){.registry = s->registry, .diag = {hear, &s->log}});
  spfx_entity hero = fixture_fill(w);
  kitchen *k = spfx_edit(w, hero, spfx_type_named(w, "kitchen"));
  k->others[2] = (spfx_entity){0}; // The lamp is not part of the prefab.
  spfx_bytes blob = cook(w, hero, asset);
  spfx_prefab *prefab = load(s, blob);
  uncook(blob);
  spfx_world_destroy(w);
  return prefab;
}

TEST(cooked_round_trip) {
  stage a, b;
  stage_open(&a);
  stage_open(&b);
  fixture_fill(a.w);
  spfx_bytes first = cook(a.w, (spfx_entity){0}, 42);
  CHECK(first.len > 0);
  spfx_prefab *prefab = load(&b, first);
  CHECK(prefab != NULL);
  spfx_entity hero = spfx_instantiate(b.w, prefab, NULL);
  CHECK(hero.id && hero.id == spfx_find(b.w, (spfx_entity){0}, "Hero").id);
  spfx_bytes second = cook(b.w, (spfx_entity){0}, 42);
  CHECK(same_bytes(first, second));
  CHECK_INT(a.log.count, 0);
  CHECK_INT(b.log.count, 0);

  spfx_entity hand = spfx_find(b.w, hero, "Hand"), ring = spfx_find(b.w, hero, "Hand/Ring");
  spfx_entity lamp = spfx_find(b.w, (spfx_entity){0}, "Lamp");
  CHECK_INT(spfx_stable_id(b.w, hero).value, 100);
  CHECK_INT(spfx_stable_id(b.w, ring).value, 0);
  CHECK(spfx_active(b.w, hero) && !spfx_active(b.w, hand) && !spfx_active(b.w, ring));
  CHECK_NEAR(spfx_transform_get(b.w, hero)->rotation.y, 370, 0);
  CHECK_NEAR(spfx_transform_get(b.w, lamp)->scale.x, 0, 0);
  CHECK(spfx_has(b.w, hand, spfx_type_named(b.w, "coin")));
  const kitchen *k = spfx_get(b.w, hero, spfx_type_named(b.w, "kitchen"));
  CHECK(k != NULL);
  if (k) {
    CHECK(k->target.id == ring.id && k->others[0].id == hero.id && !k->others[1].id);
    CHECK(k->others[2].id == lamp.id);
    CHECK_NEAR(k->number, 0.1, 0);
    CHECK_INT(k->score, 4000000000u);
    CHECK_INT(k->mode, 70000);
    CHECK_STR(k->label, "tea \xe2\x82\xac");
    CHECK_INT(k->cache, 77); // Run-time only: the default, not what it held.
    CHECK(k->on && k->state == 5);
  }
  spfx_prefab_destroy(prefab);
  uncook(first);
  uncook(second);
  stage_close(&a);
  stage_close(&b);
}

TEST(cooked_bytes_depend_on_state_only) {
  stage a, b;
  stage_open(&a);
  stage_open(&b);
  // The second world has another history: other slots, other type ids, rubbish in padding and after texts.
  spfx_tag(b.w, "earlier");
  spfx_entity junk[20];
  for (int i = 0; i < 20; i++) junk[i] = spfx_spawn(b.w, &(spfx_spawn_desc){.name = "junk"});
  for (int i = 0; i < 20; i += 2) spfx_despawn(b.w, junk[i]);
  spfx_world_tick_begin(b.w);
  spfx_world_tick_end(b.w);
  fixture_fill(a.w);
  spfx_entity hero = fixture_fill(b.w);
  for (int i = 1; i < 20; i += 2) spfx_despawn(b.w, junk[i]);
  kitchen *k = spfx_edit(b.w, hero, spfx_type_named(b.w, "kitchen"));
  size_t end = offsetof(kitchen, on) + 1, len = strlen(k->label) + 1;
  memset((char *)k + end, 0xaa, sizeof(kitchen) - end);
  memset(k->label + len, 'x', sizeof(k->label) - len);
  k->cache = 99;
  spfx_bytes first = cook(a.w, (spfx_entity){0}, 0), second = cook(b.w, (spfx_entity){0}, 0);
  CHECK(same_bytes(first, second));
  uncook(first);
  uncook(second);
  stage_close(&a);
  stage_close(&b);
}

TEST(cooked_part_of_a_world) {
  stage s;
  stage_open(&s);
  spfx_entity hero = fixture_fill(s.w), hand = spfx_find(s.w, hero, "Hand");
  spfx_bytes blob = cook(s.w, hero, 7);
  // The hero points at the lamp, which is not below it.
  CHECK_INT(s.log.count, 1);
  CHECK_STR(s.log.code, "cook.reference");
  spfx_prefab *prefab = load(&s, blob);
  spfx_entity copy = spfx_instantiate(s.w, prefab, NULL);
  const kitchen *k = spfx_get(s.w, copy, spfx_type_named(s.w, "kitchen"));
  CHECK(k && !k->others[2].id && k->target.id == spfx_find(s.w, copy, "Hand/Ring").id);
  spfx_prefab_destroy(prefab);
  uncook(blob);

  blob = cook(s.w, hand, 7); // Not a root in this world, but in the blob.
  prefab = load(&s, blob);
  copy = spfx_instantiate(s.w, prefab, NULL);
  CHECK(copy.id && !spfx_parent(s.w, copy).id);
  spfx_prefab_destroy(prefab);
  uncook(blob);

  spfx_despawn(s.w, hand);
  s.log = (heard){0};
  blob = cook(s.w, hand, 7);
  CHECK(!blob.ptr && !blob.len);
  CHECK_STR(s.log.code, "cook.dead");
  uncook(blob);
  stage_close(&s);
}

TEST(cooked_empty_world) {
  stage s;
  stage_open(&s);
  spfx_bytes blob = cook(s.w, (spfx_entity){0}, 0);
  spfx_prefab *prefab = load(&s, blob);
  CHECK(prefab != NULL);
  CHECK(!spfx_instantiate(s.w, prefab, NULL).id);
  CHECK_INT(spfx_prefab_assets(prefab, NULL, 0), 0);
  CHECK_INT(s.log.count, 0);
  spfx_prefab_destroy(prefab);
  spfx_prefab_destroy(NULL);
  uncook(blob);
  stage_close(&s);
}

TEST(cooked_values_that_cannot_be_saved) {
  stage s;
  stage_open(&s);
  spfx_entity e = spfx_spawn(s.w, &(spfx_spawn_desc){.name = "Bad"});
  spfx_add(s.w, e, spfx_type_named(s.w, "patrol"), &(patrol){.speed = NAN});
  spfx_bytes blob = cook(s.w, e, 0);
  CHECK_INT(s.log.count, 1);
  CHECK_STR(s.log.code, "cook.value");
  CHECK(strstr(s.log.message, "speed") && strstr(s.log.message, "Bad"));
  uncook(blob);
  spfx_transform_edit(s.w, e)->position.y = INFINITY;
  blob = cook(s.w, e, 0);
  CHECK_STR(s.log.code, "cook.transform");
  s.log = (heard){0};
  spfx_prefab *prefab = load(&s, blob); // The file itself is clean.
  CHECK(prefab != NULL);
  CHECK_INT(s.log.count, 0);
  spfx_prefab_destroy(prefab);
  uncook(blob);
  stage_close(&s);
}

TEST(prefab_description_overrides_the_first_root) {
  stage s;
  stage_open(&s);
  spfx_prefab *prefab = hero_prefab(&s, 7);
  spfx_type fresh = spfx_tag(s.w, "fresh");
  spfx_entity room = spfx_spawn(s.w, &(spfx_spawn_desc){.name = "Room"});
  spfx_entity plain = spfx_instantiate(s.w, prefab, &(spfx_spawn_desc){.parent = room});
  CHECK(spfx_parent(s.w, plain).id == room.id);
  CHECK_STR(spfx_entity_name(s.w, plain), "Hero");
  CHECK_NEAR(spfx_transform_get(s.w, plain)->position.z, 3, 0);
  spfx_spawn_desc desc = {.name = "Boss",
                          .position = {0, 9, 0},
                          .rotation = {0, 0, 45},
                          .scale = {3, 3, 3},
                          .tags = {fresh},
                          .off = true};
  spfx_entity e = spfx_instantiate(s.w, prefab, &desc);
  const spfx_transform *t = spfx_transform_get(s.w, e);
  CHECK_STR(spfx_entity_name(s.w, e), "Boss");
  CHECK(t && t->position.x == 0 && t->position.y == 9 && t->rotation.z == 45 && t->scale.x == 3);
  CHECK(!spfx_active(s.w, e));
  CHECK(spfx_has(s.w, e, fresh) && spfx_has(s.w, e, spfx_type_named(s.w, "coin")));
  CHECK(!spfx_has(s.w, spfx_find(s.w, e, "Hand"), fresh));
  // References stay inside each instance.
  spfx_type kitchens = spfx_type_named(s.w, "kitchen");
  const kitchen *one = spfx_get(s.w, plain, kitchens), *two = spfx_get(s.w, e, kitchens);
  CHECK(one && one->others[0].id == plain.id);
  CHECK(two && two->others[0].id == e.id && two->target.id == spfx_find(s.w, e, "Hand/Ring").id);
  CHECK_INT(s.log.count, 0);
  spfx_prefab_destroy(prefab);
  CHECK(spfx_alive(s.w, e)); // Entities outlive the prefab.
  stage_close(&s);
}

// Places the same prefab in several ways and writes down every id.
static int place_some(uint64_t out[16]) {
  stage s;
  stage_open(&s);
  spfx_prefab *prefab = hero_prefab(&s, 7);
  int n = 0;
  for (int i = 0; i < 4; i++) {
    spfx_spawn_desc desc = {.stable_id = {5000}};
    spfx_entity e = spfx_instantiate(s.w, prefab, i == 3 ? &desc : NULL);
    out[n++] = spfx_stable_id(s.w, e).value;
    out[n++] = spfx_stable_id(s.w, spfx_find(s.w, e, "Hand")).value;
    out[n++] = spfx_stable_id(s.w, spfx_find(s.w, e, "Hand/Ring")).value;
    CHECK(spfx_find_stable(s.w, (spfx_id){out[n - 3]}).id == e.id);
  }
  CHECK_INT(s.log.count, 0);
  // An id that is taken is refused, as when spawning.
  spfx_entity again = spfx_instantiate(s.w, prefab, &(spfx_spawn_desc){.stable_id = {5000}});
  CHECK(again.id && spfx_stable_id(s.w, again).value != 5000);
  CHECK_INT(s.log.count, 1);
  spfx_prefab_destroy(prefab);
  stage_close(&s);
  return n;
}

TEST(prefab_stable_ids) {
  uint64_t first[16], second[16];
  int n = place_some(first);
  CHECK_INT(place_some(second), n);
  CHECK(!memcmp(first, second, sizeof(first[0]) * (size_t)n)); // The same in every run.
  // The first instance keeps the blob's ids. The entity that has none stays without.
  CHECK_INT(first[0], 100);
  CHECK_INT(first[1], 101);
  CHECK_INT(first[2], 0);
  CHECK(first[3] && first[4] && !first[5]);
  // With an id for the instance, everything in it has one.
  CHECK_INT(first[9], 5000);
  CHECK(first[10] && first[11]);
  for (int i = 0; i < n; i++) {
    for (int k = 0; k < i; k++) CHECK(!first[i] || first[i] != first[k]);
  }
}

TEST(prefab_ids_follow_the_asset) {
  // The same crate in the same place has the same ids, whatever was placed before it.
  uint64_t hands[3];
  for (int i = 0; i < 3; i++) {
    stage s;
    stage_open(&s);
    spfx_prefab *prefab = hero_prefab(&s, i == 2 ? 8 : 7);
    if (i == 1) spfx_instantiate(s.w, prefab, NULL);
    spfx_entity e = spfx_instantiate(s.w, prefab, &(spfx_spawn_desc){.stable_id = {5000}});
    hands[i] = spfx_stable_id(s.w, spfx_find(s.w, e, "Hand")).value;
    spfx_prefab_destroy(prefab);
    stage_close(&s);
  }
  CHECK(hands[0] == hands[1]);
  CHECK(hands[0] != hands[2]);
}

TEST(prefab_assets_are_listed_once) {
  stage s;
  stage_open(&s);
  fixture_fill(s.w);
  spfx_bytes blob = cook(s.w, (spfx_entity){0}, 0);
  spfx_prefab *prefab = load(&s, blob);
  spfx_asset_use uses[8] = {0};
  CHECK_INT(spfx_prefab_assets(prefab, NULL, 0), 3);
  CHECK_INT(spfx_prefab_assets(prefab, uses, 1), 3);
  CHECK(uses[0].id.value && !uses[1].id.value);
  CHECK_INT(spfx_prefab_assets(prefab, uses, 8), 3);
  int images = 0, meshes = 0;
  for (int i = 0; i < 3; i++) {
    if (!uses[i].kind) continue;
    images += !strcmp(uses[i].kind, "image") && (uses[i].id.value == 0x111 || uses[i].id.value == 0x333);
    meshes += !strcmp(uses[i].kind, "mesh") && uses[i].id.value == 0x222;
  }
  CHECK_INT(images, 2);
  CHECK_INT(meshes, 1);
  CHECK_INT(spfx_prefab_assets(NULL, uses, 8), 0);
  spfx_prefab_destroy(prefab);
  uncook(blob);
  stage_close(&s);
}

TEST(prefab_all_or_nothing) {
  stage s;
  stage_open(&s);
  spfx_prefab *prefab = hero_prefab(&s, 7); // Three entities.
  spfx_entity e = spfx_spawn(s.w, NULL);
  uint32_t used = s.w->slots.used, live = s.w->slots.live;
  // Pretend that the world has room for two more: really filling it would take gigabytes.
  s.w->slots.used = s.w->slots.live = SPFX_MAX_ENTITIES - 2;
  CHECK(!spfx_instantiate(s.w, prefab, NULL).id);
  CHECK_INT(s.w->slots.used, SPFX_MAX_ENTITIES - 2);
  s.w->slots.used = used;
  s.w->slots.live = live;
  CHECK_STR(s.log.code, "prefab.full");
  CHECK_INT(spfx_count(s.w, spfx_type_named(s.w, "patrol")), 0);
  CHECK(spfx_first_child(s.w, (spfx_entity){0}).id == e.id && !spfx_next_sibling(s.w, e).id);

  // Three levels do not fit below level 254, and do below level 253.
  for (int i = 1; i < 254; i++) e = spfx_spawn(s.w, &(spfx_spawn_desc){.parent = e});
  s.log = (heard){0};
  CHECK(!spfx_instantiate(s.w, prefab, &(spfx_spawn_desc){.parent = e}).id);
  CHECK_STR(s.log.code, "prefab.depth");
  CHECK(!spfx_first_child(s.w, e).id);
  CHECK(spfx_instantiate(s.w, prefab, &(spfx_spawn_desc){.parent = spfx_parent(s.w, e)}).id);
  spfx_prefab_destroy(prefab);
  stage_close(&s);
}

TEST(prefab_wrong_use_is_reported) {
  stage s, other;
  stage_open(&s);
  stage_open(&other);
  CHECK(!spfx_instantiate(s.w, NULL, NULL).id);
  CHECK_STR(s.log.code, "prefab.missing");
  spfx_prefab *prefab = hero_prefab(&other, 7);
  CHECK(!spfx_instantiate(s.w, prefab, NULL).id);
  CHECK_STR(s.log.code, "prefab.registry");
  spfx_prefab_destroy(prefab);
  stage_close(&s);
  stage_close(&other);
}

// ---- Layouts that changed since cooking ----

typedef struct new_patrol {
  int32_t turns;
  double pace;
} new_patrol;

static void declare_new_patrol(spfx_registry *registry, const char *name) {
  static const char *const was_speed[] = {"speed", NULL}, *const was_patrol[] = {"patrol", NULL};
  static const new_patrol defaults = {.turns = 3};
  static const spfx_field_info fields[] = {
      {.name = "turns", .kind = SPFX_KIND_I32, .offset = offsetof(new_patrol, turns), .size = 4},
      {.name = "pace",
       .was = was_speed,
       .kind = SPFX_KIND_F64,
       .offset = offsetof(new_patrol, pace),
       .size = 8}};
  spfx_registry_declare(registry, &(spfx_type_info){.name = name,
                                                    .was = strcmp(name, "patrol") ? was_patrol : NULL,
                                                    .size = sizeof(new_patrol),
                                                    .align = 8,
                                                    .fields = fields,
                                                    .field_count = 2,
                                                    .defaults = &defaults});
}

TEST(cooked_old_layouts_load_into_new_code) {
  stage a, b = {0};
  stage_open(&a);
  fixture_fill(a.w);
  spfx_bytes blob = cook(a.w, (spfx_entity){0}, 42);
  // The new code renamed `patrol` and its field, dropped `coin`, and kept three fields of `kitchen`: a choice
  // with new names and numbers, a longer list, and a number that is a text now.
  b.registry = spfx_registry_create((spfx_allocator){0}, (spfx_diag_sink){hear, &b.log});
  b.w = spfx_world_create(&(spfx_world_desc){.registry = b.registry, .diag = {hear, &b.log}});
  declare_new_patrol(b.registry, "walk");
  static const char *const was_huge[] = {"huge", NULL};
  const spfx_value_info modes[] = {{"giant", was_huge, 1}, {"slow", NULL, 0}};
  const spfx_field_info fields[] = {
      {.name = "mode", .kind = SPFX_KIND_ENUM, .offset = 0, .size = 1, .values = modes, .value_count = 2},
      {.name = "others", .kind = SPFX_KIND_ENTITY, .offset = 8, .size = 8, .count = 4},
      {.name = "lives", .kind = SPFX_KIND_STRING, .offset = 40, .size = 8}};
  spfx_registry_declare(
      b.registry,
      &(spfx_type_info){.name = "kitchen", .size = 48, .align = 8, .fields = fields, .field_count = 3});
  CHECK_INT(b.log.count, 0);
  spfx_prefab *prefab = load(&b, blob);
  CHECK(prefab != NULL);
  CHECK_INT(b.log.errors, 0);
  CHECK(b.log.count > 1); // The dropped fields and the dropped type.
  CHECK_INT(b.log.asset, 42);
  spfx_entity hero = spfx_instantiate(b.w, prefab, NULL);
  const new_patrol *walk = spfx_get(b.w, hero, spfx_type_named(b.w, "walk"));
  CHECK(walk && walk->pace == 1.5 && walk->turns == 3);
  const unsigned char *k = spfx_get(b.w, hero, spfx_type_named(b.w, "kitchen"));
  CHECK(k != NULL);
  if (k) {
    CHECK_INT(k[0], 1);
    CHECK(!memcmp(k + 8, &hero, 8));
    CHECK_STR((const char *)k + 40, "-5");
  }
  spfx_prefab_destroy(prefab);
  uncook(blob);
  stage_close(&a);
  stage_close(&b);
}

static spfx_type declare_gone(spfx_registry *registry) {
  static const int32_t defaults = 6;
  static const spfx_field_info field = {.name = "left", .kind = SPFX_KIND_I32, .size = 4};
  return spfx_registry_declare(
      registry,
      &(spfx_type_info){
          .name = "gone", .size = 4, .align = 4, .fields = &field, .field_count = 1, .defaults = &defaults});
}

TEST(cooked_unknown_type_is_left_out) {
  stage s, t;
  stage_open(&s);
  stage_open(&t);
  spfx_entity e = spfx_spawn(s.w, &(spfx_spawn_desc){.name = "E"});
  spfx_add(s.w, e, declare_gone(s.registry), &(int32_t){8});
  spfx_bytes blob = cook(s.w, e, 42);
  spfx_prefab *prefab = load(&t, blob);
  CHECK(prefab != NULL);
  CHECK_INT(t.log.count, 1);
  CHECK_INT(t.log.errors, 0);
  CHECK_STR(t.log.code, "cooked.unknown-type");
  CHECK(strstr(t.log.message, "gone"));
  spfx_entity before = spfx_instantiate(t.w, prefab, NULL);
  CHECK(spfx_alive(t.w, before));
  CHECK_INT(spfx_type_named(t.w, "gone"), 0);
  // The script that declares it arrives later.
  spfx_type late = declare_gone(t.registry);
  spfx_entity after = spfx_instantiate(t.w, prefab, NULL);
  const int32_t *left = spfx_get(t.w, after, late);
  CHECK(left && *left == 8);
  CHECK(!spfx_has(t.w, before, late));
  spfx_prefab_destroy(prefab);
  uncook(blob);
  stage_close(&s);
  stage_close(&t);
}

// An entity with the tag "gone", cooked by a world of its own.
static spfx_bytes tagged_blob(void) {
  stage s;
  stage_open(&s);
  spfx_type tag = spfx_tag(s.w, "gone");
  spfx_entity e = spfx_spawn(s.w, &(spfx_spawn_desc){.name = "E", .tags = {tag}});
  spfx_bytes blob = cook(s.w, e, 42);
  stage_close(&s);
  return blob;
}

static int count_types(const spfx_registry *registry) {
  int count = 0;
  for (spfx_type t = 0; (t = spfx_registry_next(registry, t)) != 0;) count++;
  return count;
}

TEST(cooked_tags_need_no_declaration) {
  stage s;
  stage_open(&s);
  spfx_bytes blob = tagged_blob();
  spfx_prefab *prefab = load(&s, blob);
  CHECK(prefab != NULL);
  int types = count_types(s.registry);
  spfx_world_tick_begin(s.w); // Games place prefabs while they run.
  spfx_entity e = spfx_instantiate(s.w, prefab, NULL);
  spfx_type tag = spfx_type_named(s.w, "gone");
  CHECK(tag && spfx_has(s.w, e, tag));
  spfx_world_tick_end(s.w);
  CHECK_INT(count_types(s.registry), types + 1);
  // Known from now on, here and in every world with this registry.
  spfx_world *other = spfx_world_create(&(spfx_world_desc){.registry = s.registry, .diag = {hear, &s.log}});
  CHECK(spfx_has(other, spfx_instantiate(other, prefab, NULL), tag));
  CHECK(spfx_has(s.w, spfx_instantiate(s.w, prefab, NULL), tag));
  CHECK_INT(spfx_count(s.w, tag), 2);
  CHECK_INT(count_types(s.registry), types + 1);
  CHECK_INT(s.log.count, 0);
  spfx_world_destroy(other);
  spfx_prefab_destroy(prefab);
  uncook(blob);
  stage_close(&s);
}

TEST(cooked_tag_whose_name_has_data_here) {
  // Known before loading, or only after it: either way the entity gets the component with its defaults.
  for (int late = 0; late < 2; late++) {
    stage s;
    stage_open(&s);
    spfx_bytes blob = tagged_blob();
    if (!late) declare_gone(s.registry);
    spfx_prefab *prefab = load(&s, blob);
    if (late) declare_gone(s.registry);
    spfx_entity e = spfx_instantiate(s.w, prefab, NULL);
    const int32_t *left = spfx_get(s.w, e, spfx_type_named(s.w, "gone"));
    CHECK(left && *left == 6);
    CHECK_INT(s.log.count, 0);
    spfx_prefab_destroy(prefab);
    uncook(blob);
    stage_close(&s);
  }
}

TEST(cooked_tag_without_room_for_it) {
  stage s;
  stage_open(&s);
  spfx_bytes blob = tagged_blob();
  spfx_prefab *prefab = load(&s, blob);
  char name[16];
  for (int i = 0; !s.log.count && i < (int)SPFX_MAX_TYPES; i++) {
    snprintf(name, sizeof(name), "tag %d", i);
    spfx_tag(s.w, name);
  }
  spfx_world *w = spfx_world_create(&(spfx_world_desc){.registry = s.registry, .diag = {hear, &s.log}});
  s.log = (heard){0};
  spfx_entity e = spfx_instantiate(w, prefab, NULL);
  CHECK_STR(s.log.code, "world.too-many-types");
  CHECK_INT(s.log.count, 1);
  CHECK(spfx_alive(w, e)); // Only the tag is missing.
  CHECK_INT(spfx_components(w, e, NULL, 0), 1);
  spfx_world_destroy(w);
  spfx_prefab_destroy(prefab);
  uncook(blob);
  stage_close(&s);
}

TEST(prefab_rebinds_after_a_reload) {
  stage s;
  stage_open(&s);
  spfx_prefab *prefab = hero_prefab(&s, 7);
  declare_new_patrol(s.registry, "patrol");
  spfx_entity e = spfx_instantiate(s.w, prefab, NULL);
  const new_patrol *now = spfx_get(s.w, e, spfx_type_named(s.w, "patrol"));
  CHECK(now && now->pace == 1.5 && now->turns == 3);
  now = spfx_get(s.w, spfx_find(s.w, e, "Hand/Ring"), spfx_type_named(s.w, "patrol"));
  CHECK(now && now->pace == 2.5);
  CHECK_INT(s.log.count, 0);
  spfx_prefab_destroy(prefab);
  stage_close(&s);
}

TEST(prefab_rebinding_says_what_it_costs) {
  stage s;
  stage_open(&s);
  spfx_prefab *prefab = hero_prefab(&s, 7);
  const spfx_field_info speed = {.name = "speed", .kind = SPFX_KIND_VEC3, .size = 12};
  spfx_registry_declare(
      s.registry,
      &(spfx_type_info){.name = "patrol", .size = 12, .align = 4, .fields = &speed, .field_count = 1});
  CHECK_INT(s.log.count, 0);
  CHECK(spfx_instantiate(s.w, prefab, NULL).id);
  CHECK_INT(s.log.count, 1);
  CHECK_STR(s.log.code, "cooked.value");
  CHECK(spfx_instantiate(s.w, prefab, NULL).id); // Once per reload.
  CHECK_INT(s.log.count, 1);
  spfx_prefab_destroy(prefab);
  stage_close(&s);
}
