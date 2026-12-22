// What a second registration leaves standing: subscriptions, prefabs, lists taken from them and the engine's
// own entries. Also what a mistake says when the same kind of mistake was already told.
#include "test.h"
#include "world/cooked_fixture.h"
#include "world/core_fixture.h"

// ---- Events whose ids move ----

typedef struct blow {
  spfx_entity entity;
  uint32_t amount, reserved_;
} blow;

static const spfx_field_info blow_fields[] = {
    {.name = "entity", .kind = SPFX_KIND_ENTITY},
    {.name = "amount", .kind = SPFX_KIND_U32, .offset = 8},
};

static spfx_event_info blow_event(spfx_event_type id, const char *name) {
  return (spfx_event_info){
      .id = id, .name = name, .size = sizeof(blow), .field_count = 2, .fields = blow_fields};
}
static spfx_event_info bare_event(spfx_event_type id, const char *name) {
  return (spfx_event_info){.id = id, .name = name, .size = 8, .field_count = 1, .fields = blow_fields};
}

static bool add_events(core *c, const spfx_event_info *events, uint32_t count) {
  return spfx_registry_add(spfx_world_registry(c->w), &(spfx_schema){.events = events, .event_count = count});
}

typedef struct tally {
  int calls;
  uint32_t sum;
} tally;

static void add_up(spfx_world *w, const void *payload, void *user) {
  (void)w;
  tally *t = user;
  t->calls++;
  t->sum += ((const blow *)payload)->amount;
}

static void count_only(spfx_world *w, const void *payload, void *user) {
  (void)w, (void)payload;
  ++*(int *)user;
}

TEST(subscriptions_follow_their_event_to_its_new_id) {
  core c;
  core_open(&c);
  spfx_event_info before = blow_event(128, "hit");
  CHECK(add_events(&c, &before, 1));
  spfx_entity e = spfx_spawn(c.w, NULL);
  tally any = {0}, own = {0};
  spfx_subscription first = spfx_on(c.w, 128, (spfx_entity){0}, add_up, &any);
  spfx_subscription mine = spfx_on(c.w, 128, e, add_up, &own);
  blow sent = {.entity = e, .amount = 5};
  spfx_send(c.w, 128, &sent); // Waits for a tick while the ids move.

  const spfx_event_info after[] = {bare_event(128, "alarm"), blow_event(129, "hit")};
  CHECK(add_events(&c, after, 2));
  int alarms = 0;
  spfx_on(c.w, 128, (spfx_entity){0}, count_only, &alarms);
  spfx_send(c.w, 128, &e);
  core_tick(&c);
  CHECK_INT(any.calls, 1);
  CHECK_INT(any.sum, 5);
  CHECK_INT(own.calls, 1);
  CHECK_INT(alarms, 1);

  spfx_send(c.w, 129, &sent);
  core_tick(&c);
  CHECK_INT(any.sum, 10);
  CHECK_INT(own.sum, 10);
  CHECK_INT(spfx_on(c.w, 129, (spfx_entity){0}, add_up, &any).id, first.id);
  CHECK_INT(spfx_on(c.w, 129, e, add_up, &own).id, mine.id);
  spfx_off(c.w, first);
  spfx_off(c.w, mine);
  spfx_send(c.w, 129, &sent);
  core_tick(&c);
  CHECK_INT(any.calls, 2);
  CHECK_INT(own.calls, 2);
  CHECK_INT(c.told, 0);
  core_close(&c);
}

TEST(subscriptions_end_when_another_event_takes_their_id) {
  core c;
  core_open(&c);
  spfx_event_info door = blow_event(128, "door"), quake = bare_event(128, "quake");
  CHECK(add_events(&c, &door, 1));
  spfx_entity e = spfx_spawn(c.w, NULL);
  int calls = 0;
  spfx_subscription any = spfx_on(c.w, 128, (spfx_entity){0}, count_only, &calls);
  spfx_on(c.w, 128, e, count_only, &calls);
  blow sent = {.entity = e};
  spfx_send(c.w, 128, &sent);
  CHECK(add_events(&c, &quake, 1));
  CHECK(spfx_on(c.w, 128, (spfx_entity){0}, count_only, &calls).id != any.id);
  spfx_off_all(c.w);
  CHECK(add_events(&c, &door, 1));
  spfx_on(c.w, 128, e, count_only, &calls);
  CHECK(add_events(&c, &quake, 1));
  spfx_send(c.w, 128, &e);
  core_tick(&c);
  CHECK_INT(calls, 0);
  CHECK_INT(c.told, 0);
  core_close(&c);
}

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
