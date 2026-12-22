// What a second registration leaves standing: subscriptions, prefabs, lists taken from them and the engine's
// own entries. Also what a mistake says when the same kind of mistake was already told.
#include "test.h"
#include "world/cooked_fixture.h"
#include "world/core_fixture.h"

// ---- Declaring ----

TEST(a_changed_copy_of_a_registered_type_can_be_declared) {
  core c;
  core_open(&c);
  spfx_registry *r = spfx_world_registry(c.w);
  const spfx_field_info field = {.name = "speed", .kind = SPFX_KIND_F32};
  spfx_type type =
      spfx_registry_declare(r, &(spfx_type_info){.name = "patrol", .fields = &field, .field_count = 1});
  CHECK(type != 0);
  spfx_type_info again = *spfx_registry_type(r, type);
  again.version = 2;
  CHECK_INT(spfx_registry_declare(r, &again), type);
  CHECK_INT(spfx_registry_type(r, type)->version, 2);
  core_close(&c);
}

// ---- Prefabs loaded before a registration ----

static spfx_type declare_one(spfx_registry *r, const char *name, const char *const *type_was,
                             const char *field, const char *const *field_was, float initial, uint32_t flags) {
  const spfx_field_info info = {.name = field, .was = field_was, .kind = SPFX_KIND_F32, .flags = flags};
  return spfx_registry_declare(
      r, &(spfx_type_info){
             .name = name, .was = type_was, .fields = &info, .field_count = 1, .defaults = &initial});
}

static spfx_prefab *load_blob(core *c, spfx_bytes blob) {
  spfx_prefab *prefab = spfx_prefab_load(spfx_world_registry(c->w), blob, core_sink(c));
  spfx_cooked_free((spfx_allocator){0}, blob);
  CHECK(prefab != NULL);
  return prefab;
}

TEST(the_asset_kinds_of_a_prefab_outlive_a_change_of_layout) {
  core c;
  core_open(&c);
  spfx_registry *r = spfx_world_registry(c.w);
  fixture_declare(r);
  fixture_fill(c.w);
  spfx_prefab *prefab = load_blob(&c, spfx_cook(c.w, (spfx_entity){0}, (spfx_id){5}, (spfx_allocator){0}));
  spfx_asset_use before[8], after[8];
  size_t count = spfx_prefab_assets(prefab, before, 8);
  CHECK_INT(count, 3);
  declare_one(r, "patrol", NULL, "pace", NULL, 1, 0);
  CHECK(spfx_instantiate(c.w, prefab, NULL).id != 0);
  CHECK_INT(spfx_prefab_assets(prefab, after, 8), count);
  for (size_t i = 0; i < count && i < 8; i++) {
    CHECK(before[i].kind == after[i].kind); // One copy of each kind, however often it is bound.
    CHECK(!strcmp(before[i].kind, "image") || !strcmp(before[i].kind, "mesh"));
  }
  spfx_prefab_destroy(prefab);
  core_close(&c);
}
