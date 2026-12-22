#include "core_fixture.h"

#define SAME(a, b) CHECK((a).id == (b).id)

static spfx_entity spawn(core *c, const char *name, spfx_entity parent) {
  return spfx_spawn(c->w, &(spfx_spawn_desc){.name = name, .parent = parent});
}
static spfx_entity none(void) {
  return (spfx_entity){0};
}

// ---- Handles ----

TEST(slots_are_reused_only_after_a_flush) {
  core c;
  core_open(&c);
  spfx_entity a = spfx_spawn(c.w, NULL);
  CHECK(a.id && spfx_alive(c.w, a));
  spfx_despawn(c.w, a);
  CHECK(!spfx_alive(c.w, a));
  spfx_entity b = spfx_spawn(c.w, NULL);
  CHECK(wld_slot_of(a) != wld_slot_of(b));
  core_tick(&c);
  spfx_entity again = spfx_spawn(c.w, NULL);
  CHECK_INT(wld_slot_of(again), wld_slot_of(a));
  CHECK(again.id != a.id);
  CHECK(!spfx_alive(c.w, a) && spfx_alive(c.w, again));
  CHECK_STR(spfx_entity_name(c.w, a), "");
  CHECK_INT(spfx_count(c.w, SPFX_TYPE_TRANSFORM), 2);
  CHECK_INT(c.told, 0);
  core_close(&c);
}

TEST(a_slot_whose_generation_would_wrap_is_retired) {
  core c;
  core_open(&c);
  uint32_t slot = wld_slot_of(spfx_spawn(c.w, NULL));
  c.w->slots.generations[slot] = UINT32_MAX;
  spfx_entity last = wld_handle_at(c.w, slot);
  CHECK(spfx_alive(c.w, last));
  spfx_despawn(c.w, last);
  core_tick(&c);
  for (int i = 0; i < 100; i++) CHECK(wld_slot_of(spfx_spawn(c.w, NULL)) != slot);
  CHECK(!spfx_alive(c.w, last));
  core_close(&c);
}

TEST(handles_of_another_world_are_told_apart) {
  core c = {0};
  spfx_registry *r = spfx_registry_create(core_allocator(&c), core_sink(&c));
  spfx_world_desc desc = {.allocator = core_allocator(&c), .registry = r, .diag = core_sink(&c)};
  spfx_world *a = spfx_world_create(&desc), *b = spfx_world_create(&desc);
  CHECK(spfx_world_registry(a) == r);
  spfx_entity in_a = spfx_spawn(a, NULL), in_b = spfx_spawn(b, NULL);
  CHECK(in_a.id != in_b.id);
  CHECK(!spfx_alive(b, in_a) && !spfx_alive(a, in_b));
  spfx_set_name(b, in_a, "x");
  CHECK(core_told(&c, "world.other-world"));
  // Serials come round again, but never to one that is in use.
  for (int i = 0; i < 600; i++) {
    spfx_world *other = spfx_world_create(&desc);
    CHECK(other->serial && other->serial != a->serial && other->serial != b->serial);
    spfx_world_destroy(other);
  }
  spfx_world_destroy(a);
  spfx_world_destroy(b);
  spfx_registry_destroy(r);
  CHECK_INT(c.bytes, 0);
}

TEST(a_full_world_refuses_to_spawn) {
  core c;
  core_open(&c);
  spfx_spawn(c.w, NULL);
  uint32_t used = c.w->slots.used;
  CHECK(wld_entities_fit(c.w, SPFX_MAX_ENTITIES - 1));
  CHECK(!wld_entities_fit(c.w, SPFX_MAX_ENTITIES));
  c.w->slots.used = SPFX_MAX_ENTITIES; // Filling it for real takes gigabytes.
  CHECK(!spfx_spawn(c.w, NULL).id);
  CHECK(core_told(&c, "world.too-many-entities"));
  c.w->slots.used = used;
  CHECK(spfx_spawn(c.w, NULL).id != 0);
  core_close(&c);
}

// ---- Names and ids ----

TEST(names_are_shared_checked_and_given_back) {
  core c;
  core_open(&c);
  spfx_entity a = spawn(&c, "Coin", none()), b = spawn(&c, "Coin", none());
  CHECK(spfx_entity_name(c.w, a) == spfx_entity_name(c.w, b));
  spfx_set_name(c.w, a, "Gem");
  CHECK_STR(spfx_entity_name(c.w, a), "Gem");
  CHECK_STR(spfx_entity_name(c.w, b), "Coin");
  spfx_set_name(c.w, a, spfx_entity_name(c.w, a));
  CHECK_STR(spfx_entity_name(c.w, a), "Gem");
  spfx_set_name(c.w, a, NULL);
  CHECK_STR(spfx_entity_name(c.w, a), "");
  CHECK_INT(c.told, 0);

  spfx_set_name(c.w, b, "a/b");
  CHECK(core_told(&c, "world.bad-name"));
  CHECK_STR(spfx_entity_name(c.w, b), "Coin");
  spfx_set_name(c.w, b, "\xff");
  CHECK(core_told(&c, "world.bad-name"));
  spfx_entity slashed = spawn(&c, "x/y", none());
  CHECK(core_told(&c, "world.bad-name"));
  CHECK(spfx_alive(c.w, slashed));
  CHECK_STR(spfx_entity_name(c.w, slashed), "");
  core_close(&c);
}

TEST(names_that_come_and_go_do_not_pile_up) {
  core c;
  core_open(&c);
  char name[400];
  long long settled = 0;
  for (int i = 0; i < 20000; i++) {
    snprintf(name, sizeof(name), "bullet_%d", i);
    spfx_entity e = spawn(&c, name, none());
    CHECK_STR(spfx_entity_name(c.w, e), name);
    spfx_despawn(c.w, e);
    if (i % 50 == 49) core_tick(&c);
    if (i == 5000) settled = c.bytes;
  }
  CHECK_INT(c.bytes, settled);
  // A huge name is not kept for later.
  memset(name, 'n', sizeof(name) - 1);
  name[sizeof(name) - 1] = 0;
  spfx_despawn(c.w, spawn(&c, name, none()));
  core_tick(&c);
  CHECK(c.bytes <= settled);
  core_close(&c);
}

TEST(find_follows_paths_and_takes_back_wrong_turns) {
  core c;
  core_open(&c);
  spfx_entity first = spawn(&c, "Player", none()), second = spawn(&c, "Player", none());
  spfx_entity arm = spawn(&c, "Arm", first);
  spawn(&c, "Glove", arm);
  spfx_entity hand = spawn(&c, "Hand", spawn(&c, "Arm", second));
  SAME(spfx_find(c.w, none(), "Player"), first);
  SAME(spfx_find(c.w, none(), "Player/Arm"), arm);
  SAME(spfx_find(c.w, none(), "Player/Arm/Hand"), hand);
  SAME(spfx_find(c.w, second, "Arm/Hand"), hand);
  SAME(spfx_find(c.w, first, "Arm/Hand"), none());
  static const char *const missing[] = {"",      "/",       "Hand",        "Play",        "Player/",
                                        "/Arm",  "Players", "Player//Arm", "Player/Arm/", "Player/Arm/Hand/x",
                                        "player"};
  for (int i = 0; i < BAS_COUNT(missing); i++) SAME(spfx_find(c.w, none(), missing[i]), none());
  SAME(spfx_find(c.w, none(), NULL), none());
  spfx_despawn(c.w, second);
  SAME(spfx_find(c.w, none(), "Player/Arm/Hand"), none());
  SAME(spfx_find(c.w, second, "Arm"), none());
  CHECK_INT(c.told, 0);
  core_close(&c);
}

TEST(stable_ids_are_unique) {
  core c;
  core_open(&c);
  spfx_id id = {42};
  spfx_entity a = spfx_spawn(c.w, &(spfx_spawn_desc){.stable_id = id});
  SAME(spfx_find_stable(c.w, id), a);
  spfx_entity b = spfx_spawn(c.w, &(spfx_spawn_desc){.stable_id = id});
  CHECK(core_told(&c, "world.taken-id"));
  CHECK_INT(spfx_stable_id(c.w, b).value, 0);
  SAME(spfx_find_stable(c.w, id), a);
  spfx_despawn(c.w, a);
  SAME(spfx_find_stable(c.w, id), none());
  CHECK_INT(spfx_stable_id(c.w, a).value, 0);
  a = spfx_spawn(c.w, &(spfx_spawn_desc){.stable_id = id}); // Free at once.
  core_tick(&c);
  SAME(spfx_find_stable(c.w, id), a);
  SAME(spfx_find_stable(c.w, (spfx_id){0}), none());
  core_close(&c);
}

// ---- The tree ----

TEST(siblings_keep_the_order_they_are_given) {
  core c;
  core_open(&c);
  spfx_entity root = spawn(&c, "root", none()), other = spawn(&c, "other", none());
  spfx_entity a = spawn(&c, "a", root), b = spawn(&c, "b", root), d = spawn(&c, "d", root);
  SAME(spfx_first_child(c.w, none()), root);
  SAME(spfx_next_sibling(c.w, root), other);
  SAME(spfx_parent(c.w, a), root);
  CHECK(spfx_set_parent_at(c.w, d, root, a, true, SPFX_SITE)); // d a b
  SAME(spfx_first_child(c.w, root), d);
  SAME(spfx_next_sibling(c.w, d), a);
  CHECK(spfx_set_parent_at(c.w, a, root, a, true, SPFX_SITE)); // Before itself: unchanged.
  SAME(spfx_next_sibling(c.w, d), a);
  SAME(spfx_next_sibling(c.w, a), b);
  CHECK(spfx_set_parent_at(c.w, d, root, none(), true, SPFX_SITE)); // a b d
  SAME(spfx_next_sibling(c.w, b), d);
  SAME(spfx_next_sibling(c.w, d), none());
  CHECK(spfx_tree_order(c.w, root) < spfx_tree_order(c.w, a));
  CHECK(spfx_tree_order(c.w, a) < spfx_tree_order(c.w, b));
  CHECK(spfx_tree_order(c.w, d) < spfx_tree_order(c.w, other));
  CHECK(spfx_set_parent(c.w, a, none())); // Last of the roots.
  SAME(spfx_parent(c.w, a), none());
  CHECK(spfx_tree_order(c.w, other) < spfx_tree_order(c.w, a));
  CHECK_INT(c.told, 0);
  CHECK(!spfx_set_parent_at(c.w, a, root, other, true, SPFX_SITE));
  CHECK(core_told(&c, "world.not-a-sibling"));
  SAME(spfx_parent(c.w, a), none());
  core_close(&c);
}

TEST(cycles_and_deep_trees_are_refused) {
  core c;
  core_open(&c);
  spfx_entity chain[SPFX_MAX_DEPTH + 1] = {{0}};
  for (uint32_t i = 1; i <= SPFX_MAX_DEPTH; i++) chain[i] = spawn(&c, NULL, chain[i - 1]);
  CHECK_INT(c.told, 0);
  CHECK(!spfx_set_parent(c.w, chain[1], chain[SPFX_MAX_DEPTH]));
  CHECK(core_told(&c, "world.parent-cycle"));
  CHECK(!spfx_set_parent(c.w, chain[1], chain[1]));
  CHECK(core_told(&c, "world.parent-cycle"));

  spfx_entity deeper = spawn(&c, NULL, chain[SPFX_MAX_DEPTH]);
  CHECK(core_told(&c, "world.too-deep"));
  SAME(spfx_parent(c.w, deeper), none());
  CHECK(!spfx_set_parent(c.w, deeper, chain[SPFX_MAX_DEPTH]));
  CHECK(core_told(&c, "world.too-deep"));
  spawn(&c, NULL, deeper);
  CHECK(!spfx_set_parent(c.w, deeper, chain[SPFX_MAX_DEPTH - 1])); // Its child would be too deep.
  CHECK(core_told(&c, "world.too-deep"));
  CHECK(spfx_set_parent(c.w, deeper, chain[SPFX_MAX_DEPTH - 2]));
  CHECK(spfx_set_parent(c.w, chain[100], none())); // Depths below a move follow it.
  CHECK(spfx_set_parent(c.w, chain[1], chain[200]));
  CHECK_INT(c.told, 0);
  core_close(&c);
}

TEST(switching_off_reaches_the_whole_subtree) {
  core c;
  core_open(&c);
  spfx_type tag = spfx_tag(c.w, "seen");
  spfx_entity top = spawn(&c, "top", none()), mid = spawn(&c, "mid", top), low = spawn(&c, "low", mid);
  spfx_add(c.w, low, tag, NULL);
  spfx_set_active(c.w, mid, false);
  spfx_set_active(c.w, top, false);
  CHECK(!spfx_active(c.w, top) && !spfx_active(c.w, mid) && !spfx_active(c.w, low));
  spfx_row skipping = {0}, all = {.include_off = true};
  CHECK(!spfx_next(c.w, tag, &skipping));
  CHECK(spfx_next(c.w, tag, &all));
  CHECK_INT(spfx_count(c.w, tag), 1);
  spfx_set_active(c.w, top, true);
  CHECK(spfx_active(c.w, top) && !spfx_active(c.w, low)); // mid is still off itself.
  spfx_entity born = spawn(&c, NULL, mid);
  spfx_add(c.w, born, tag, NULL);
  CHECK(!spfx_active(c.w, born));
  spfx_set_parent(c.w, low, top); // Leaves the part that is off.
  CHECK(spfx_active(c.w, low));
  skipping = (spfx_row){0};
  CHECK(spfx_next(c.w, tag, &skipping));
  SAME(skipping.entity, low);
  CHECK(!spfx_next(c.w, tag, &skipping));
  spfx_set_active(c.w, mid, true);
  CHECK(spfx_active(c.w, born));
  spfx_entity off = spfx_spawn(c.w, &(spfx_spawn_desc){.off = true, .tags = {tag}});
  CHECK(!spfx_active(c.w, off) && spfx_alive(c.w, off));
  CHECK_INT(c.told, 0);
  core_close(&c);
}

// ---- Despawning ----

TEST(despawning_takes_the_children_along) {
  core c;
  core_open(&c);
  spfx_entity keep = spawn(&c, "keep", none()), top = spawn(&c, "top", none()),
              last = spawn(&c, "last", none());
  spfx_entity child = spawn(&c, "child", top), grandchild = spawn(&c, "grandchild", child);
  spfx_despawn(c.w, top);
  spfx_despawn(c.w, top);
  spfx_despawn(c.w, child);
  spfx_despawn(c.w, none());
  CHECK(!spfx_alive(c.w, top) && !spfx_alive(c.w, child) && !spfx_alive(c.w, grandchild));
  SAME(spfx_next_sibling(c.w, keep), last);
  CHECK_INT(spfx_count(c.w, SPFX_TYPE_TRANSFORM), 2);
  core_tick(&c);
  spfx_despawn(c.w, top);
  CHECK_INT(c.told, 0);
  CHECK_INT(c.w->slots.live, 2);
  core_close(&c);
}

typedef struct heard {
  int count;
  char names[256];
  bool alive, edited;
  float x;
} heard;

static void on_despawned(spfx_world *w, const void *payload, void *user) {
  const spfx_despawned *event = payload;
  heard *h = user;
  h->count++;
  strncat(h->names, spfx_entity_name(w, event->entity), sizeof(h->names) - strlen(h->names) - 1);
  h->alive |= spfx_alive(w, event->entity);
  h->x = spfx_world_position(w, event->entity).x;
  h->edited |= spfx_get(w, event->entity, spfx_type_named(w, "sprite")) != NULL;
}

TEST(a_handler_can_read_what_was_despawned_in_a_frame) {
  core c;
  core_open(&c);
  heard h = {0};
  spfx_entity keep = spawn(&c, "keep", none());
  spfx_sprite_add(c.w, keep, NULL);
  spfx_entity top = spfx_spawn(c.w, &(spfx_spawn_desc){.name = "A", .position = {10, 0, 0}});
  spfx_entity child = spfx_spawn(c.w, &(spfx_spawn_desc){.name = "B", .parent = top, .position = {5, 0, 0}});
  spfx_sprite_add(c.w, child, NULL);
  spfx_sprite_add(c.w, spawn(&c, "after", none()), NULL);
  core_tick(&c);
  spfx_despawned_on(c.w, child, on_despawned, &h); // Only the child: its parent's slot is reclaimed first.
  for (int frame = 0; frame < 3; frame++) {
    spfx_world_frame_begin(c.w, 0.5f);
    if (!frame) spfx_despawn(c.w, top);
    CHECK_STR(spfx_entity_name(c.w, child), "");
    spfx_world_frame_end(c.w);
    spfx_spawn(c.w, &(spfx_spawn_desc){.position = {1000, 0, 0}}); // Takes the parent's slot.
  }
  CHECK_INT(h.count, 0);
  core_tick(&c);
  CHECK_INT(h.count, 1);
  CHECK_STR(h.names, "B");
  CHECK_NEAR(h.x, 15, 1e-4);
  CHECK(h.edited && !h.alive);
  core_tick(&c);
  CHECK_INT(h.count, 1);
  CHECK_INT(spfx_count(c.w, SPFX_TYPE_SPRITE), 2);
  CHECK_INT(c.w->pools[SPFX_TYPE_SPRITE]->used, 2);
  CHECK_INT(c.w->graveyard.count, 0);
  CHECK_INT(c.told, 0);
  core_close(&c);
}

static void on_despawned_spawn(spfx_world *w, const void *payload, void *user) {
  const spfx_despawned *event = payload;
  int *left = user;
  // Everything a handler may do to the storage under it.
  spfx_entity e = spfx_spawn(w, &(spfx_spawn_desc){.name = "again", .tags = {spfx_tag(w, "made")}});
  CHECK(e.id != event->entity.id && spfx_alive(w, e));
  CHECK_STR(spfx_entity_name(w, event->entity), "again");
  CHECK(!spfx_set_parent(w, e, event->entity)); // It is gone, so it can't become a parent.
  spfx_row row = {0};
  while (spfx_next(w, spfx_tag(w, "made"), &row)) CHECK(row.entity.id != event->entity.id);
  if ((*left)-- > 0) spfx_despawn(w, e);
}

TEST(handlers_may_spawn_and_despawn) {
  core c;
  core_open(&c);
  int left = 5;
  spfx_despawned_on(c.w, none(), on_despawned_spawn, &left);
  spfx_despawn(c.w, spawn(&c, "again", none()));
  core_tick(&c);
  CHECK_INT(left, -1);
  CHECK(core_told(&c, "world.dead-entity"));
  CHECK_INT(spfx_count(c.w, spfx_tag(c.w, "made")), 1);
  CHECK_INT(c.w->slots.live, 1);
  core_close(&c);
}

// ---- Diagnostics ----

TEST(a_mistake_is_told_once_with_its_line_and_culprit) {
  core c;
  core_open(&c);
  spfx_entity e = spfx_spawn(c.w, &(spfx_spawn_desc){.name = "Coin", .stable_id = {7}});
  spfx_sprite_add(c.w, e, NULL);
  spfx_despawn_at(c.w, e, "game/coins.c", 36);
  for (int i = 0; i < 100; i++) spfx_sprite_edit_at(c.w, e, "game/coins.c", 31)->frame = 2;
  CHECK(core_told(&c, "world.dead-entity"));
  CHECK_STR(c.message, "coins.c:31 wrote to the sprite of \"Coin\", which coins.c:36 despawned.");
  CHECK_STR(c.path, "game/coins.c");
  CHECK_INT(c.line, 31);
  core_tick(&c); // Remembered after the slot is reclaimed, too.
  spfx_set_name_at(c.w, e, "x", "game/coins.c", 40);
  CHECK_STR(c.message, "coins.c:40 named \"Coin\", which coins.c:36 despawned.");
  CHECK(core_told(&c, "world.dead-entity"));
  spfx_set_name_at(c.w, none(), "x", "game/coins.c", 40); // Another problem on the same line.
  CHECK(core_told(&c, "world.no-entity"));

  spfx_entity alive = spfx_spawn(c.w, &(spfx_spawn_desc){.name = "Door", .stable_id = {8}});
  spfx_sprite_edit_at(c.w, alive, "game/coins.c", 50);
  CHECK(core_told(&c, "world.missing-component"));
  CHECK_INT(c.object.value, 8);
  CHECK_STR(c.message, "coins.c:50 wrote to the sprite of \"Door\", which has none.");
  core_close(&c);
}

TEST(old_despawns_are_forgotten_not_mixed_up) {
  core c;
  core_open(&c);
  spfx_entity e = spawn(&c, "Old", none());
  spfx_despawn(c.w, e);
  for (int i = 0; i < 1000; i++) spfx_despawn(c.w, spawn(&c, "New", none()));
  spfx_set_name_at(c.w, e, "x", "a.c", 1);
  CHECK_STR(c.message, "a.c:1 named an entity that no longer exists.");
  core_close(&c);
}

TEST(an_author_replaces_the_c_line) {
  core c;
  core_open(&c);
  char path[] = "scripts/player.luau";
  spfx_author script = {.kind = SPFX_AUTHOR_SCRIPT, .path = path, .line = 12, .object = {99}};
  spfx_author before = spfx_author_begin(c.w, script);
  CHECK_INT(before.kind, SPFX_AUTHOR_NONE);
  memset(path, 'x', sizeof(path) - 1); // The world has its own copy.
  spfx_author outer = spfx_author_begin(c.w, (spfx_author){.kind = SPFX_AUTHOR_PHYSICS});
  CHECK_STR(outer.path, "scripts/player.luau");
  spfx_set_name(c.w, none(), "x");
  CHECK_STR(c.message, "Physics named no entity: the handle is zero.");
  CHECK(core_told(&c, "world.no-entity"));
  spfx_author_end(c.w, outer);
  spfx_set_name(c.w, none(), "x");
  CHECK_STR(c.message, "player.luau:12 named no entity: the handle is zero.");
  CHECK_STR(c.path, "scripts/player.luau");
  CHECK_INT(c.line, 12);
  CHECK_INT(c.object.value, 99);
  CHECK(core_told(&c, "world.no-entity"));
  spfx_author_end(c.w, before);
  spfx_set_name_at(c.w, none(), "x", "b.c", 3);
  CHECK_STR(c.message, "b.c:3 named no entity: the handle is zero.");
  core_close(&c);
}

TEST(a_flood_of_problems_stops) {
  core c;
  core_open(&c);
  for (int line = 1; line <= 10000; line++) spfx_set_name_at(c.w, none(), "x", "flood.c", line);
  CHECK_INT(c.told, 4097);
  CHECK_STR(c.code, "world.too-many-problems");
  long long bytes = c.bytes;
  char path[2048];
  for (int i = 0; i < 20000; i++) {
    memset(path, 'p', sizeof(path) - 1);
    snprintf(path, sizeof(path), "%d", i);
    path[strlen(path)] = 'p';
    path[sizeof(path) - 1] = 0;
    spfx_author_end(c.w, spfx_author_begin(c.w, (spfx_author){SPFX_AUTHOR_SHEET, path, 1, {0}}));
  }
  CHECK_INT(c.told, 4097);
  CHECK(c.bytes - bytes < 16 << 20);
  core_close(&c);
}

// ---- Clearing and steady state ----

TEST(an_empty_world_is_small) {
  core c;
  core_open(&c);
  CHECK(c.bytes < 100 * 1024);
  if (c.bytes >= 100 * 1024) printf("    %lld bytes\n", c.bytes);
  core_close(&c);
}

TEST(clearing_empties_the_world_and_keeps_its_memory) {
  core c;
  core_open(&c);
  heard h = {0};
  spfx_despawned_on(c.w, none(), on_despawned, &h);
  int calls = 0;
  spfx_entity old = {0};
  for (int round = 0; round < 4; round++) {
    if (round == 2) calls = c.calls;
    spfx_entity top = spfx_spawn(c.w, &(spfx_spawn_desc){.name = "top", .stable_id = {5}});
    CHECK_INT(spfx_stable_id(c.w, top).value, 5);
    for (int i = 0; i < 3000; i++) spfx_sprite_add(c.w, spawn(&c, "child", top), NULL);
    spfx_despawn(c.w, spfx_first_child(c.w, top)); // Something dying, and an event about it.
    old = top;
    spfx_world_clear(c.w);
    CHECK(!spfx_alive(c.w, old));
    CHECK(!spfx_first_child(c.w, none()).id);
    CHECK_INT(spfx_count(c.w, SPFX_TYPE_SPRITE), 0);
    CHECK_INT(spfx_count(c.w, SPFX_TYPE_TRANSFORM), 0);
    core_tick(&c);
  }
  CHECK_INT(c.calls, calls);
  CHECK_INT(h.count, 0);

  spfx_entity e = spawn(&c, NULL, none());
  spfx_world_tick_begin(c.w);
  spfx_world_clear(c.w);
  CHECK(core_told(&c, "world.clear-in-tick"));
  CHECK(spfx_alive(c.w, e));
  spfx_world_tick_end(c.w);
  CHECK_INT(spfx_world_tick(c.w), 5);
  core_close(&c);
}

TEST(a_steady_tick_with_churn_allocates_nothing) {
  core c;
  core_open(&c);
  heard h = {0};
  spfx_type tags[12];
  char name[32];
  for (int i = 0; i < BAS_COUNT(tags); i++) {
    snprintf(name, sizeof(name), "tag_%d", i);
    tags[i] = spfx_tag(c.w, name);
  }
  spfx_despawned_on(c.w, none(), on_despawned, &h);
  spfx_entity root = spawn(&c, "root", none());
  spfx_entity alive[600] = {{0}};
  int calls = 0;
  uint32_t random = 1;
  for (int tick = 0; tick < 600; tick++) {
    if (tick == 300) calls = c.calls;
    spfx_world_tick_begin(c.w);
    for (int i = tick % 3; i < BAS_COUNT(alive); i += 3) {
      spfx_despawn(c.w, alive[i]);
      snprintf(name, sizeof(name), "bullet_%d", tick * 1000 + i);
      alive[i] =
          spfx_spawn(c.w, &(spfx_spawn_desc){.name = name, .parent = root, .stable_id = {(uint64_t)i + 1}});
      spfx_sprite_add(c.w, alive[i], &(spfx_sprite){.frame = 3});
      for (int t = 0; t < BAS_COUNT(tags); t++) spfx_add(c.w, alive[i], tags[t], NULL);
      spfx_remove(c.w, alive[i], tags[core_random(&random, 12)]);
      spfx_move(c.w, alive[i], (spfx_vec3){1, 0, 0});
    }
    spfx_world_tick_end(c.w);
    spfx_world_frame_begin(c.w, 0.5f);
    spfx_world_frame_sync(c.w);
    spfx_world_frame_end(c.w);
    h.names[0] = 0;
  }
  CHECK_INT(c.calls, calls);
  CHECK(h.count > 100000);
  CHECK_INT(c.told, 0);
  core_close(&c);
}

// ---- A random tree against a plain model ----

enum { MODEL = 300 };
typedef struct model {
  spfx_entity e;
  int parent; // Index, or -1.
  bool alive, off;
  int birth; // Rises with every link, so siblings compare by it.
} model;

static bool model_active(const model *m, int i) {
  for (; i >= 0; i = m[i].parent)
    if (m[i].off) return false;
  return true;
}
static bool model_under(const model *m, int i, int top) {
  for (; i >= 0; i = m[i].parent)
    if (i == top) return true;
  return false;
}

static void compare_tree(core *c, const model *m) {
  int alive = 0;
  for (int i = 0; i < MODEL; i++) {
    CHECK_INT(spfx_alive(c->w, m[i].e), m[i].alive);
    if (!m[i].alive) continue;
    alive++;
    CHECK_INT(spfx_active(c->w, m[i].e), model_active(m, i));
    SAME(spfx_parent(c->w, m[i].e), m[i].parent < 0 ? none() : m[m[i].parent].e);
    if (m[i].parent >= 0) CHECK(spfx_tree_order(c->w, m[m[i].parent].e) < spfx_tree_order(c->w, m[i].e));
    int next = -1;
    for (int k = 0; k < MODEL; k++)
      if (m[k].alive && m[k].parent == m[i].parent && m[k].birth > m[i].birth &&
          (next < 0 || m[k].birth < m[next].birth))
        next = k;
    SAME(spfx_next_sibling(c->w, m[i].e), next < 0 ? none() : m[next].e);
    if (next >= 0) CHECK(spfx_tree_order(c->w, m[i].e) < spfx_tree_order(c->w, m[next].e));
  }
  CHECK_INT(spfx_count(c->w, SPFX_TYPE_TRANSFORM), alive);
}

TEST(random_trees_match_a_plain_model) {
  core c;
  core_open(&c);
  static model m[MODEL];
  memset(m, 0, sizeof(m));
  uint32_t random = 7;
  int births = 0;
  for (int step = 0; step < 12000; step++) {
    int i = (int)core_random(&random, MODEL), p = (int)core_random(&random, MODEL + MODEL / 4);
    if (p >= MODEL || !m[p].alive) p = -1;
    uint32_t what = core_random(&random, 10);
    if (!m[i].alive) {
      bool off = core_random(&random, 8) == 0;
      m[i] = (model){.alive = true, .off = off, .parent = p, .birth = ++births};
      m[i].e = spfx_spawn(c.w, &(spfx_spawn_desc){.parent = p < 0 ? none() : m[p].e, .off = off});
    } else if (what < 5) {
      bool legal = p < 0 || !model_under(m, p, i);
      CHECK_INT(spfx_set_parent_at(c.w, m[i].e, p < 0 ? none() : m[p].e, none(), what & 1, SPFX_SITE), legal);
      if (legal) m[i].parent = p, m[i].birth = ++births;
    } else if (what < 8) {
      m[i].off = !m[i].off;
      spfx_set_active(c.w, m[i].e, !m[i].off);
    } else if (core_random(&random, 3) == 0) {
      spfx_despawn(c.w, m[i].e);
      bool gone[MODEL];
      for (int k = 0; k < MODEL; k++) gone[k] = m[k].alive && model_under(m, k, i);
      for (int k = 0; k < MODEL; k++)
        if (gone[k]) m[k].alive = false;
    }
    if (step % 97 == 0) core_tick(&c);
    if (step % 200 == 0) compare_tree(&c, m);
  }
  compare_tree(&c, m);
  core_close(&c);
}
