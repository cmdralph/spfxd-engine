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

// ---- The engine's own entries ----

static void do_nothing(spfx_world *w, const void *args, void *result) {
  (void)w, (void)args, (void)result;
}

static const spfx_function_info *function_named(const spfx_registry *r, const char *name) {
  const spfx_function_info *f;
  for (uint32_t i = 0; (f = spfx_registry_function(r, i)) != NULL; i++)
    if (!strcmp(f->name, name)) return f;
  return NULL;
}

TEST(a_project_schema_cannot_replace_an_engine_function) {
  core c;
  core_open(&c);
  spfx_registry *r = spfx_world_registry(c.w);
  const spfx_function_info *move = function_named(r, "move");
  CHECK(move != NULL);
  if (!move) return;
  spfx_function_info same = *move, mine = {.name = "move", .call = do_nothing};
  CHECK(spfx_registry_add(r, &(spfx_schema){.functions = &same, .function_count = 1}));
  move = function_named(r, "move");
  CHECK(!spfx_registry_add(r, &(spfx_schema){.functions = &mine, .function_count = 1}));
  CHECK(core_told(&c, "world.bad-type"));
  CHECK(function_named(r, "move") == move);
  CHECK(move->param_count > 0 && move->call != do_nothing);
  core_close(&c);
}

TEST(a_project_schema_cannot_change_an_engine_default) {
  core c;
  core_open(&c);
  spfx_registry *r = spfx_world_registry(c.w);
  spfx_type_info sprite = *spfx_registry_type(r, spfx_registry_find(r, "sprite"));
  CHECK(spfx_registry_add(r, &(spfx_schema){.types = &sprite, .type_count = 1}));
  sprite = *spfx_registry_type(r, spfx_registry_find(r, "sprite"));
  unsigned char zero[SPFX_MAX_COMPONENT_SIZE] = {0};
  CHECK(sprite.defaults != NULL);
  sprite.defaults = zero;
  bool changed = spfx_registry_add(r, &(spfx_schema){.types = &sprite, .type_count = 1});
  if (changed) { // An enum without a zero choice would be refused for another reason.
    CHECK(!"the engine's defaults were replaced");
    return;
  }
  CHECK(core_told(&c, "world.bad-type"));
  CHECK(strstr(c.message, "belongs to the engine") != NULL);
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

// A blob of one entity holding `value` in a type made for the purpose, cooked by a registry of its own.
static spfx_bytes blob_with(const char *name, const char *field, float value) {
  spfx_registry *r = spfx_registry_create((spfx_allocator){0}, (spfx_diag_sink){0});
  spfx_type type = declare_one(r, name, NULL, field, NULL, 0, 0);
  spfx_world *w = spfx_world_create(&(spfx_world_desc){.registry = r});
  spfx_add(w, spfx_spawn(w, NULL), type, &value);
  spfx_bytes blob = spfx_cook(w, (spfx_entity){0}, (spfx_id){9}, (spfx_allocator){0});
  spfx_world_destroy(w);
  spfx_registry_destroy(r);
  return blob;
}

static float placed_value(core *c, spfx_prefab *prefab, const char *type) {
  spfx_entity e = spfx_instantiate(c->w, prefab, NULL);
  const float *value = spfx_get(c->w, e, spfx_type_named(c->w, type));
  return value ? *value : -1;
}

static spfx_prefab *load_blob(core *c, spfx_bytes blob) {
  spfx_prefab *prefab = spfx_prefab_load(spfx_world_registry(c->w), blob, core_sink(c));
  spfx_cooked_free((spfx_allocator){0}, blob);
  CHECK(prefab != NULL);
  return prefab;
}

TEST(a_loaded_prefab_learns_that_a_field_was_renamed) {
  core c;
  core_open(&c);
  spfx_registry *r = spfx_world_registry(c.w);
  declare_one(r, "patrol", NULL, "pace", NULL, 1, 0);
  spfx_prefab *prefab = load_blob(&c, blob_with("patrol", "speed", 7));
  CHECK_NEAR(placed_value(&c, prefab, "patrol"), 1, 0);
  static const char *const was[] = {"speed", NULL};
  spfx_world_tick_begin(c.w); // Only what a prefab would read changes, so nothing has to wait.
  CHECK(declare_one(r, "patrol", NULL, "pace", was, 1, 0) != 0);
  CHECK_NEAR(placed_value(&c, prefab, "patrol"), 7, 0);
  spfx_world_tick_end(c.w);
  spfx_prefab_destroy(prefab);
  core_close(&c);
}

TEST(advice_about_a_lost_field_fits_who_declared_it) {
  core c;
  core_open(&c);
  spfx_registry *r = spfx_world_registry(c.w);
  static const char *const names[] = {"patrol", "script:000000000w03"};
  for (int i = 0; i < 2; i++) {
    declare_one(r, names[i], NULL, "pace", NULL, 1, 0);
    c.told = 0;
    spfx_prefab *prefab = load_blob(&c, blob_with(names[i], "speed", 7));
    placed_value(&c, prefab, names[i]);
    CHECK(core_told(&c, "cooked.unknown-field"));
    // Nobody who writes event sheets can list an old name.
    CHECK((strstr(c.hint, "\"was\"") == NULL) == (i == 1));
    CHECK((strstr(c.hint, "Set the value again") != NULL) == (i == 1));
    spfx_prefab_destroy(prefab);
  }
  core_close(&c);
}

TEST(a_loaded_prefab_finds_a_type_that_arrives_under_a_new_name) {
  core c;
  core_open(&c);
  spfx_prefab *prefab = load_blob(&c, blob_with("speedy", "speed", 7));
  CHECK_NEAR(placed_value(&c, prefab, "fast"), -1, 0);
  static const char *const was[] = {"speedy", NULL};
  declare_one(spfx_world_registry(c.w), "fast", was, "speed", NULL, 1, 0);
  CHECK_NEAR(placed_value(&c, prefab, "fast"), 7, 0);
  spfx_prefab_destroy(prefab);
  core_close(&c);
}

TEST(a_loaded_prefab_returns_to_a_type_when_its_old_name_is_taken_again) {
  core c;
  core_open(&c);
  spfx_registry *r = spfx_world_registry(c.w);
  static const char *const was[] = {"speedy", NULL};
  declare_one(r, "fast", was, "speed", NULL, 1, 0);
  spfx_prefab *prefab = load_blob(&c, blob_with("speedy", "speed", 7));
  CHECK_NEAR(placed_value(&c, prefab, "fast"), 7, 0);
  declare_one(r, "speedy", NULL, "speed", NULL, 1, 0);
  CHECK_NEAR(placed_value(&c, prefab, "speedy"), 7, 0);
  spfx_prefab_destroy(prefab);
  core_close(&c);
}

TEST(a_loaded_prefab_takes_changed_defaults_and_transient_flags) {
  core c;
  core_open(&c);
  spfx_registry *r = spfx_world_registry(c.w);
  declare_one(r, "patrol", NULL, "pace", NULL, 3, 0);
  spfx_prefab *prefab = load_blob(&c, blob_with("patrol", "speed", 7)); // Has no pace.
  CHECK_NEAR(placed_value(&c, prefab, "patrol"), 3, 0);
  declare_one(r, "patrol", NULL, "pace", NULL, 9, 0);
  CHECK_NEAR(placed_value(&c, prefab, "patrol"), 9, 0);
  spfx_prefab_destroy(prefab);

  prefab = load_blob(&c, blob_with("patrol", "pace", 7));
  CHECK_NEAR(placed_value(&c, prefab, "patrol"), 7, 0);
  declare_one(r, "patrol", NULL, "pace", NULL, 9, SPFX_FIELD_TRANSIENT);
  CHECK_NEAR(placed_value(&c, prefab, "patrol"), 9, 0);
  spfx_prefab_destroy(prefab);
  core_close(&c);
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

// ---- Loops, pages and reports ----

TEST(a_loop_does_not_visit_rows_that_come_back_during_it) {
  core c;
  core_open(&c);
  spfx_type burning = spfx_tag(c.w, "burning");
  spfx_entity row_of[4];
  for (int i = 0; i < 4; i++) row_of[i] = spfx_spawn(c.w, &(spfx_spawn_desc){.tags = {burning}});
  spfx_world_tick_begin(c.w);
  for (int i = 1; i < 4; i++) spfx_remove(c.w, row_of[i], burning);
  int visited = 0;
  for (spfx_row row = {0}; spfx_next(c.w, burning, &row); visited++)
    for (int i = 0; i < 3; i++)
      if (row_of[i].id == row.entity.id) spfx_add(c.w, row_of[i + 1], burning, NULL);
  CHECK_INT(visited, 1);
  CHECK_INT(spfx_count(c.w, burning), 2);
  visited = 0;
  for (spfx_row row = {0}; spfx_next(c.w, burning, &row);) visited++;
  CHECK_INT(visited, 2); // A loop that starts afterwards sees it.
  spfx_world_tick_end(c.w);
  visited = 0;
  for (spfx_row row = {0}; spfx_next(c.w, burning, &row);) visited++;
  CHECK_INT(visited, 2);
  core_close(&c);
}

TEST(asking_for_the_pages_of_transforms_is_reported) {
  core c;
  core_open(&c);
  spfx_spawn(c.w, NULL);
  spfx_span span;
  CHECK(!spfx_page(c.w, SPFX_TYPE_TRANSFORM, 0, &span));
  CHECK(core_told(&c, "world.no-pages"));
  core_close(&c);
}

TEST(different_mistakes_without_a_line_are_each_told) {
  core c;
  core_open(&c);
  spfx_entity a = spfx_spawn(c.w, &(spfx_spawn_desc){.name = "Coin"});
  spfx_entity b = spfx_spawn(c.w, &(spfx_spawn_desc){.name = "Gem"});
  spfx_despawn_at(c.w, a, NULL, 0);
  spfx_despawn_at(c.w, b, NULL, 0);
  spfx_world_position(c.w, a);
  CHECK(core_told(&c, "world.dead-entity"));
  spfx_world_position(c.w, b);
  CHECK(core_told(&c, "world.dead-entity"));
  CHECK_INT(spfx_despawned_on(c.w, b, count_only, NULL).id, 0);
  CHECK(core_told(&c, "world.dead-entity"));
  spfx_world_position(c.w, b); // The same again is still told once.
  CHECK_INT(c.told, 0);

  blow sent = {0};
  spfx_send(c.w, 200, &sent);
  CHECK(core_told(&c, "world.unknown-event"));
  spfx_send(c.w, 201, &sent);
  CHECK(core_told(&c, "world.unknown-event"));
  core_close(&c);
}

TEST(a_spawn_with_a_bad_value_names_its_line) {
  core c;
  core_open(&c);
  const spfx_spawn_desc bad = {.position = {NAN, 0, 0}};
  spfx_spawn_at(c.w, &bad, "game.c", 10);
  CHECK(core_told(&c, "world.non-finite"));
  CHECK_STR(c.path, "game.c");
  CHECK_INT(c.line, 10);
  spfx_spawn_at(c.w, &bad, "game.c", 11);
  CHECK(core_told(&c, "world.non-finite"));
  CHECK_INT(c.line, 11);
  core_close(&c);
}

// ---- Mistakes that release builds step over ----

#ifdef NDEBUG
static void leave(spfx_world *w, const void *payload, void *user) {
  (void)payload;
  ++*(int *)user;
  spfx_world_destroy(w);
}

TEST(destroying_a_world_in_one_of_its_handlers_is_refused) {
  core c;
  core_open(&c);
  int calls = 0;
  spfx_despawned_on(c.w, (spfx_entity){0}, leave, &calls);
  spfx_despawn(c.w, spfx_spawn(c.w, NULL));
  spfx_despawn(c.w, spfx_spawn(c.w, NULL));
  core_tick(&c);
  CHECK_INT(calls, 2);
  CHECK(core_told(&c, "world.destroy-in-handler"));
  core_close(&c);
}

TEST(destroying_a_registry_before_its_world_is_refused) {
  core c = {0};
  spfx_registry *r = spfx_registry_create(core_allocator(&c), core_sink(&c));
  c.w = spfx_world_create(
      &(spfx_world_desc){.allocator = core_allocator(&c), .registry = r, .diag = core_sink(&c)});
  spfx_registry_destroy(r);
  CHECK(core_told(&c, "world.registry-in-use"));
  CHECK(spfx_type_named(c.w, "sprite") != 0);
  spfx_world_destroy(c.w);
  spfx_registry_destroy(r);
  CHECK_INT(c.bytes, 0);
}
#endif
