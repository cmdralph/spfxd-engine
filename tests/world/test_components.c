#include "core_fixture.h"

// One field of every kind, each with a default that is not zero.
typedef struct every {
  spfx_id asset;
  spfx_entity entity;
  double f64;
  spfx_vec3 vec3;
  spfx_vec2 vec2;
  spfx_color color;
  spfx_rect rect;
  float f32;
  int32_t i32;
  uint32_t u32;
  uint32_t wide;
  uint8_t choice;
  bool flag;
  char text[10];
  int32_t list[3];
  uint32_t reserved_;
} every;

static const spfx_value_info every_values[] = {
    {.name = "none"}, {.name = "one", .value = 1}, {.name = "two", .value = 2}};
#define FIELD(k, member, ...)                                                                                \
  {.name = #member,                                                                                          \
   .kind = SPFX_KIND_##k,                                                                                    \
   .offset = offsetof(every, member),                                                                        \
   .size = sizeof(((every *)0)->member),                                                                     \
   __VA_ARGS__}
static const spfx_field_info every_fields[] = {
    FIELD(ASSET, asset, .asset = "image"),
    FIELD(ENTITY, entity, .flags = 0),
    FIELD(F64, f64, .flags = 0),
    FIELD(VEC3, vec3, .flags = 0),
    FIELD(VEC2, vec2, .flags = 0),
    FIELD(COLOR, color, .flags = 0),
    FIELD(RECT, rect, .flags = 0),
    FIELD(F32, f32, .flags = 0),
    FIELD(I32, i32, .flags = 0),
    FIELD(U32, u32, .flags = 0),
    FIELD(ENUM, wide, .values = every_values, .value_count = 3),
    FIELD(ENUM, choice, .values = every_values, .value_count = 3),
    FIELD(BOOL, flag, .flags = 0),
    FIELD(STRING, text, .flags = 0),
    {.name = "list", .kind = SPFX_KIND_I32, .offset = offsetof(every, list), .size = 4, .count = 3},
};
static const every every_defaults = {.asset = {11},
                                     .entity = {0},
                                     .f64 = 0.5,
                                     .vec3 = {1, 2, 3},
                                     .vec2 = {4, 5},
                                     .color = {1, 1, 1, 1},
                                     .rect = {0, 0, 1, 1},
                                     .f32 = 1.5f,
                                     .i32 = -7,
                                     .u32 = 9,
                                     .wide = 2,
                                     .choice = 1,
                                     .flag = true,
                                     .text = "hello",
                                     .list = {0, 0, 6}};
static const spfx_type_info every_info = {.name = "every",
                                          .size = sizeof(every),
                                          .align = 8,
                                          .fields = every_fields,
                                          .field_count = sizeof(every_fields) / sizeof(every_fields[0]),
                                          .defaults = &every_defaults};

// A type of one u32, for everything that only counts.
static spfx_type number_type(core *c, const char *name) {
  spfx_field_info field = {.name = "value", .kind = SPFX_KIND_U32};
  return spfx_registry_declare(spfx_world_registry(c->w),
                               &(spfx_type_info){.name = name, .fields = &field, .field_count = 1});
}
static uint32_t value_of(const core *c, spfx_entity e, spfx_type type) {
  const uint32_t *at = spfx_get(c->w, e, type);
  return at ? *at : UINT32_MAX;
}

// ---- Adding and reading ----

TEST(add_sets_replaces_and_leaves_alone) {
  core c;
  core_open(&c);
  spfx_entity e = spfx_spawn(c.w, NULL);
  CHECK(!spfx_sprite_has(c.w, e) && !spfx_sprite_get(c.w, e));
  spfx_sprite *s = spfx_sprite_add(c.w, e, &(spfx_sprite){.frame = 3, .hidden = true});
  CHECK(s == spfx_sprite_get(c.w, e));
  CHECK_INT(s->frame, 3);
  CHECK_NEAR(s->color.r, 1, 0); // Left zero, so white.
  s->frame = 4;
  CHECK(spfx_sprite_add(c.w, e, NULL) == s); // Already there: nothing changes.
  CHECK_INT(s->frame, 4);
  CHECK(spfx_sprite_add(c.w, e, &(spfx_sprite){.layer = 2}) == s); // Replaced whole.
  CHECK(s->frame == 0 && s->layer == 2 && !s->hidden);
  s->color = (spfx_color){0};
  CHECK_NEAR(spfx_sprite_get(c.w, e)->color.a, 0, 0); // edit stores what it is given.
  spfx_entity other = spfx_spawn(c.w, NULL);
  CHECK_NEAR(spfx_sprite_add(c.w, other, NULL)->color.g, 1, 0);
  spfx_sprite_add(c.w, other, spfx_sprite_get(c.w, e)); // From another row.
  CHECK_INT(spfx_sprite_get(c.w, other)->layer, 2);
  CHECK_INT(spfx_count(c.w, SPFX_TYPE_SPRITE), 2);
  spfx_sprite_remove(c.w, e);
  spfx_sprite_remove(c.w, e);
  CHECK(!spfx_sprite_has(c.w, e) && !spfx_sprite_get(c.w, e));
  CHECK_INT(spfx_count(c.w, SPFX_TYPE_SPRITE), 1);
  CHECK_INT(c.told, 0);
  core_close(&c);
}

TEST(a_zero_field_takes_its_default_whatever_its_kind) {
  core c;
  core_open(&c);
  spfx_type type = spfx_registry_declare(spfx_world_registry(c.w), &every_info);
  CHECK(type != 0);
  spfx_entity e = spfx_spawn(c.w, NULL);
  const every *made = spfx_add(c.w, e, type, &(every){0});
  CHECK(memcmp(made, &every_defaults, sizeof(every)) == 0);
  CHECK(memcmp(spfx_add(c.w, spfx_spawn(c.w, NULL), type, NULL), &every_defaults, sizeof(every)) == 0);

  every own = {.asset = {1},
               .entity = e,
               .f64 = 2,
               .vec3 = {0, 0, 9},
               .vec2 = {0, 8},
               .color = {0, 0, 0, 1},
               .rect = {1, 0, 0, 0},
               .f32 = 3,
               .i32 = 4,
               .u32 = 5,
               .wide = 1,
               .choice = 2,
               .flag = true,
               .text = "x",
               .list = {1, 0, 0}};
  spfx_add(c.w, e, type, &own);
  CHECK(memcmp(made, &own, sizeof(every)) == 0); // Nothing that was set is touched.
  own = (every){.i32 = 1};
  spfx_add(c.w, e, type, &own);
  CHECK(made->i32 == 1 && made->u32 == 9 && made->list[2] == 6 && strcmp(made->text, "hello") == 0);
  core_close(&c);
}

TEST(mistakes_report_once_and_give_a_zeroed_scratch_block) {
  core c;
  core_open(&c);
  spfx_entity dead = spfx_spawn(c.w, NULL), bare = spfx_spawn(c.w, NULL);
  spfx_despawn(c.w, dead);
  const spfx_entity gone[] = {dead, {0}};
  const char *const codes[] = {"world.dead-entity", "world.no-entity"};
  for (int i = 0; i < 2; i++) {
    CHECK(!spfx_get(c.w, gone[i], SPFX_TYPE_SPRITE) && !spfx_has(c.w, gone[i], SPFX_TYPE_SPRITE));
    CHECK_INT(spfx_components(c.w, gone[i], NULL, 0), 0);
    CHECK_INT(c.told, 0);
    for (int n = 0; n < 3; n++) {
      spfx_sprite *s = spfx_sprite_edit(c.w, gone[i]);
      CHECK_INT(s->frame, 0);
      memset(s, 0xff, sizeof(*s));
    }
    CHECK(core_told(&c, codes[i]));
    CHECK_INT(spfx_sprite_add(c.w, gone[i], &(spfx_sprite){.frame = 1})->frame, 0);
    CHECK(core_told(&c, codes[i]));
    spfx_sprite_remove(c.w, gone[i]);
    CHECK(core_told(&c, codes[i]));
  }
  CHECK_INT(spfx_sprite_edit(c.w, bare)->frame, 0);
  CHECK(core_told(&c, "world.missing-component"));
  CHECK(!spfx_sprite_has(c.w, bare));

  const spfx_type unknown[] = {0, 999, SPFX_MAX_TYPES, UINT16_MAX};
  for (int i = 0; i < BAS_COUNT(unknown); i++) {
    CHECK(!spfx_has(c.w, bare, unknown[i]) && !spfx_get(c.w, bare, unknown[i]));
    CHECK_INT(spfx_count(c.w, unknown[i]), 0);
    CHECK(!spfx_next(c.w, unknown[i], &(spfx_row){0}));
    CHECK(!spfx_page(c.w, unknown[i], 0, &(spfx_span){0}));
  }
  CHECK_INT(c.told, 0);
  for (int i = 0; i < BAS_COUNT(unknown); i++) CHECK(spfx_add(c.w, bare, unknown[i], NULL) != NULL);
  CHECK(core_told(&c, "world.unknown-type"));
  core_close(&c);
}

TEST(pointers_stay_put_while_thousands_are_added) {
  core c;
  core_open(&c);
  spfx_type type = number_type(&c, "number");
  enum { N = 10000 };
  static spfx_entity e[N];
  static uint32_t *at[N];
  spfx_world_tick_begin(c.w);
  for (int i = 0; i < N; i++) {
    e[i] = spfx_spawn(c.w, NULL);
    at[i] = spfx_add(c.w, e[i], type, &(uint32_t){(uint32_t)i + 1});
  }
  for (int i = 0; i < N; i += 2) spfx_remove(c.w, e[i], type);
  for (int i = 1; i < N; i += 2) CHECK(spfx_get(c.w, e[i], type) == at[i] && *at[i] == (uint32_t)i + 1);
  spfx_world_tick_end(c.w);
  for (int i = 0; i < N; i++) CHECK_INT(value_of(&c, e[i], type), i % 2 ? (uint32_t)i + 1 : UINT32_MAX);
  CHECK_INT(c.w->pools[type]->used, N / 2);
  uint32_t rows = 0;
  spfx_span span;
  for (uint32_t page = 0; spfx_page(c.w, type, page, &span); page++) {
    for (uint32_t i = 0; i < span.count; i++) {
      CHECK(!span.skip[i]);
      CHECK_INT(((const uint32_t *)span.data)[i], value_of(&c, span.entities[i], type));
    }
    rows += span.count;
  }
  CHECK_INT(rows, N / 2);
  core_close(&c);
}

TEST(a_transform_acts_like_a_component) {
  core c;
  core_open(&c);
  spfx_entity e = spfx_spawn(c.w, &(spfx_spawn_desc){.position = {1, 2, 3}});
  CHECK(spfx_has(c.w, e, SPFX_TYPE_TRANSFORM));
  const spfx_transform *t = spfx_get(c.w, e, SPFX_TYPE_TRANSFORM);
  CHECK_NEAR(t->position.y, 2, 0);
  spfx_add(c.w, e, SPFX_TYPE_TRANSFORM, &(spfx_transform){.position = {7, 0, 0}});
  CHECK_NEAR(t->position.x, 7, 0);
  CHECK_NEAR(t->scale.x, 1, 0);
  CHECK_NEAR(spfx_world_position(c.w, e).x, 7, 0);
  spfx_add(c.w, e, SPFX_TYPE_TRANSFORM, NULL);
  CHECK_NEAR(t->position.x, 7, 0);
  CHECK_INT(c.told, 0);
  spfx_remove(c.w, e, SPFX_TYPE_TRANSFORM);
  CHECK(core_told(&c, "world.remove-transform"));
  CHECK(spfx_has(c.w, e, SPFX_TYPE_TRANSFORM));
  core_close(&c);
}

TEST(components_are_listed_in_the_order_added) {
  core c;
  core_open(&c);
  spfx_entity e = spfx_spawn(c.w, NULL);
  spfx_type tags[20], out[32];
  char name[16];
  for (int i = 0; i < 20; i++) {
    snprintf(name, sizeof(name), "t%d", i);
    tags[i] = spfx_tag(c.w, name);
    spfx_add(c.w, e, tags[i], NULL);
  }
  spfx_remove(c.w, e, tags[2]);
  spfx_remove(c.w, e, tags[12]);
  CHECK_INT(spfx_components(c.w, e, out, 32), 19);
  CHECK_INT(out[0], SPFX_TYPE_TRANSFORM);
  for (int i = 0, at = 1; i < 20; i++)
    if (i != 2 && i != 12) CHECK_INT(out[at++], tags[i]);
  memset(out, 0, sizeof(out));
  CHECK_INT(spfx_components(c.w, e, out, 3), 19); // Never writes past max.
  CHECK(out[2] == tags[1] && !out[3]);
  core_close(&c);
}

// ---- Changing things inside a loop: section 4 of the design, row by row ----

TEST(loops_skip_what_goes_and_do_not_visit_what_comes) {
  core c;
  core_open(&c);
  spfx_type type = number_type(&c, "number");
  spfx_entity e[6];
  for (int i = 0; i < 6; i++) spfx_add(c.w, e[i] = spfx_spawn(c.w, NULL), type, &(uint32_t){(uint32_t)i + 1});
  int seen = 0;
  for (spfx_row row = {0}; spfx_next(c.w, type, &row); seen++) {
    if (row.entity.id == e[0].id) {
      spfx_despawn(c.w, e[1]);
      spfx_remove(c.w, e[2], type);
      CHECK(!spfx_alive(c.w, e[1]) && !spfx_get(c.w, e[1], type) && !spfx_has(c.w, e[2], type));
      spfx_entity born = spfx_spawn(c.w, NULL);
      spfx_add(c.w, born, type, &(uint32_t){100});
      CHECK_INT(value_of(&c, born, type), 100); // Usable at once.
    }
    CHECK(row.entity.id != e[1].id && row.entity.id != e[2].id);
    CHECK(*(const uint32_t *)row.data != 100);
    int inner = 0;
    for (spfx_row nested = {0}; spfx_next(c.w, type, &nested);) inner++;
    CHECK_INT(inner, 5);
  }
  CHECK_INT(seen, 4);
  CHECK_INT(spfx_count(c.w, type), 5);
  core_close(&c);
}

TEST(removing_and_adding_again_gives_the_same_row_reset) {
  core c;
  core_open(&c);
  spfx_entity e = spfx_spawn(c.w, NULL);
  spfx_sprite *s = spfx_sprite_add(c.w, e, &(spfx_sprite){.frame = 5, .layer = 6});
  spfx_sprite_remove(c.w, e);
  CHECK(spfx_sprite_add(c.w, e, NULL) == s);
  CHECK(s->frame == 0 && s->color.r == 1);
  s->frame = 8;
  spfx_sprite_remove(c.w, e);
  spfx_sprite_add(c.w, e, s); // The value is the removed row itself.
  CHECK_INT(spfx_sprite_get(c.w, e)->frame, 8);
  for (int i = 0; i < 1000; i++) { // The list of holes stays short.
    spfx_sprite_remove(c.w, e);
    spfx_sprite_add(c.w, e, NULL);
  }
  CHECK(c.w->pools[SPFX_TYPE_SPRITE]->holes.count < 20);
  core_tick(&c);
  CHECK(spfx_sprite_has(c.w, e));
  CHECK_INT(spfx_count(c.w, SPFX_TYPE_SPRITE), 1);
  CHECK_INT(c.w->pools[SPFX_TYPE_SPRITE]->used, 1);
  size_t types = spfx_components(c.w, e, NULL, 0);
  CHECK_INT(types, 2);
  core_close(&c);
}

TEST(a_loop_over_transforms_skips_entities_born_in_it) {
  core c;
  core_open(&c);
  spfx_entity first = spfx_spawn(c.w, NULL);
  for (int i = 0; i < 9; i++) spfx_spawn(c.w, NULL);
  spfx_entity off = spfx_spawn(c.w, &(spfx_spawn_desc){.off = true});
  for (spfx_row row = {.include_off = true}; spfx_next(c.w, SPFX_TYPE_TRANSFORM, &row);)
    if (row.entity.id != first.id && row.entity.id != off.id) spfx_despawn(c.w, row.entity);
  core_tick(&c); // Their slots are free now, and lie ahead of the next loop.
  int seen = 0;
  for (spfx_row row = {0}; spfx_next(c.w, SPFX_TYPE_TRANSFORM, &row); seen++) {
    CHECK(row.entity.id == first.id);
    CHECK(row.data == spfx_transform_get(c.w, first));
    for (int i = 0; i < 5; i++) spfx_spawn(c.w, NULL);
  }
  CHECK_INT(seen, 1);
  seen = 0;
  for (spfx_row row = {.include_off = true}; spfx_next(c.w, SPFX_TYPE_TRANSFORM, &row);) seen++;
  CHECK_INT(seen, 7);
  core_close(&c);
}

#ifdef NDEBUG
TEST(ending_a_tick_inside_a_loop_ends_the_loop) {
  core c;
  core_open(&c);
  spfx_type tag = spfx_tag(c.w, "t");
  for (int i = 0; i < 5; i++) spfx_spawn(c.w, &(spfx_spawn_desc){.tags = {tag}});
  int seen = 0;
  for (spfx_row row = {0}; spfx_next(c.w, tag, &row); seen++) core_tick(&c);
  CHECK_INT(seen, 1);
  spfx_world_tick_end(c.w); // Without a begin: ignored.
  CHECK_INT(spfx_world_tick(c.w), 1);
  core_close(&c);
}
#endif

typedef struct last_words {
  spfx_type kept, taken;
  int count;
  uint32_t sum;
} last_words;

static void read_the_dead(spfx_world *w, const void *payload, void *user) {
  spfx_entity e = ((const spfx_despawned *)payload)->entity;
  last_words *l = user;
  const uint32_t *value = spfx_get(w, e, l->kept);
  CHECK(value != NULL);
  if (value) l->sum += *value;
  CHECK(!spfx_get(w, e, l->taken)); // Removed before the entity went.
  CHECK(!spfx_has(w, e, l->kept));
  l->count++;
}

TEST(rows_of_the_dead_stay_readable_until_their_event_is_heard) {
  core c;
  core_open(&c);
  last_words l = {number_type(&c, "kept"), number_type(&c, "taken"), 0, 0};
  spfx_despawned_on(c.w, (spfx_entity){0}, read_the_dead, &l);
  spfx_entity e[60];
  uint32_t sum = 0;
  for (uint32_t i = 0; i < 60; i++) {
    e[i] = spfx_spawn(c.w, NULL);
    spfx_add(c.w, e[i], l.kept, &(uint32_t){i + 1});
    spfx_add(c.w, e[i], l.taken, &(uint32_t){i + 1});
  }
  // Rows go in every frame, so the ones that have to stay are moved around by each flush.
  for (int frame = 0; frame < 3; frame++) {
    spfx_world_frame_begin(c.w, 0);
    for (int i = frame; i < 60; i += 4) {
      sum += value_of(&c, e[i], l.kept);
      spfx_remove(c.w, e[i], l.taken);
      spfx_despawn(c.w, e[i]);
    }
    for (int i = 3 + frame * 8; i < 60; i += 24) spfx_remove(c.w, e[i], l.kept);
    spfx_world_frame_end(c.w);
    CHECK_INT(c.w->pools[l.taken]->used, 60 - 15 * (frame + 1));
  }
  core_tick(&c);
  CHECK_INT(l.count, 45);
  CHECK_INT(l.sum, sum);
  CHECK_INT(c.w->pools[l.kept]->used, spfx_count(c.w, l.kept));
  CHECK_INT(c.w->slots.live, 15);
  CHECK_INT(c.told, 0);
  core_close(&c);
}

enum { MODEL = 700, TYPES = 3 };
typedef struct model {
  spfx_entity e;
  bool alive, has[TYPES];
  uint32_t value[TYPES];
} model;

static void change(core *c, model *m, const spfx_type *types, uint32_t *random) {
  model *it = &m[core_random(random, MODEL)];
  int t = (int)core_random(random, TYPES);
  uint32_t what = core_random(random, 16), value = 1 + core_random(random, 1000000);
  if (!it->alive) {
    *it = (model){.e = spfx_spawn(c->w, NULL), .alive = true};
  } else if (what < 8) {
    spfx_add(c->w, it->e, types[t], &value);
    it->has[t] = true;
    it->value[t] = value;
  } else if (what < 10 && it->has[t]) {
    *(uint32_t *)spfx_edit(c->w, it->e, types[t]) = value;
    it->value[t] = value;
  } else if (what < 15) {
    spfx_remove(c->w, it->e, types[t]);
    it->has[t] = false;
  } else {
    spfx_despawn(c->w, it->e);
    it->alive = false;
  }
}

static void compare(core *c, const model *m, const spfx_type *types) {
  for (int t = 0; t < TYPES; t++) {
    uint32_t want = 0, seen = 0;
    for (int i = 0; i < MODEL; i++) {
      bool has = m[i].alive && m[i].has[t];
      want += has;
      CHECK_INT(spfx_has(c->w, m[i].e, types[t]), has);
      CHECK_INT(value_of(c, m[i].e, types[t]), has ? m[i].value[t] : UINT32_MAX);
    }
    for (spfx_row row = {0}; spfx_next(c->w, types[t], &row); seen++)
      CHECK(row.data == spfx_get(c->w, row.entity, types[t]));
    CHECK_INT(seen, want);
    CHECK_INT(spfx_count(c->w, types[t]), want);
  }
}

TEST(random_changes_during_loops_match_a_plain_model) {
  core c;
  core_open(&c);
  static model m[MODEL];
  memset(m, 0, sizeof(m));
  spfx_type types[TYPES] = {number_type(&c, "a"), number_type(&c, "b"), number_type(&c, "c")};
  uint32_t random = 3;
  for (int tick = 0; tick < 300; tick++) {
    spfx_world_tick_begin(c.w);
    static uint8_t visits[SPFX_MAX_TYPES];
    memset(visits, 0, sizeof(visits));
    int t = tick % TYPES;
    for (spfx_row row = {0}; spfx_next(c.w, types[t], &row);) {
      CHECK(spfx_has(c.w, row.entity, types[t])); // Never something removed earlier in the loop.
      CHECK(row.data == spfx_get(c.w, row.entity, types[t]));
      uint32_t slot = wld_slot_of(row.entity);
      if (slot < SPFX_MAX_TYPES) CHECK_INT(visits[slot]++, 0);
      for (int i = 0; i < 3; i++) change(&c, m, types, &random);
    }
    for (int i = 0; i < 100; i++) change(&c, m, types, &random);
    compare(&c, m, types);
    spfx_world_tick_end(c.w);
    compare(&c, m, types);
    for (int k = 0; k < TYPES; k++)
      if (c.w->pools[types[k]]) CHECK_INT(c.w->pools[types[k]]->used, spfx_count(c.w, types[k]));
  }
  CHECK_INT(c.told, 0);
  core_close(&c);
}

// ---- Tags and the registry ----

TEST(tags_are_components_without_data) {
  core c;
  core_open(&c);
  spfx_type enemy = spfx_tag(c.w, "enemy");
  CHECK(enemy >= 1024 && spfx_tag(c.w, "enemy") == enemy);
  CHECK_INT(spfx_type_named(c.w, "enemy"), enemy);
  CHECK_INT(spfx_type_named(c.w, "nobody"), 0);
  CHECK_INT(spfx_type_named(c.w, NULL), 0);
  spfx_entity e = spfx_spawn(c.w, &(spfx_spawn_desc){.tags = {enemy}});
  CHECK(spfx_has(c.w, e, enemy) && spfx_get(c.w, e, enemy));
  spfx_row row = {0};
  CHECK(spfx_next(c.w, enemy, &row) && row.entity.id == e.id && !row.data);
  spfx_span span;
  CHECK(spfx_page(c.w, enemy, 0, &span) && span.count == 1 && !span.data);
  spfx_remove(c.w, e, enemy);
  CHECK(!spfx_has(c.w, e, enemy) && !spfx_get(c.w, e, enemy));
  CHECK_INT(c.told, 0);
  CHECK_INT(spfx_tag(c.w, "sprite"), 0);
  CHECK(core_told(&c, "world.not-a-tag"));
  CHECK_INT(spfx_tag(c.w, ""), 0);
  CHECK(core_told(&c, "world.bad-name"));
  core_close(&c);
}

TEST(types_run_out_with_a_message) {
  core c;
  core_open(&c);
  char name[32];
  for (int i = 0; i < 3072; i++) {
    snprintf(name, sizeof(name), "tag_%d", i);
    CHECK_INT(spfx_tag(c.w, name), 1024 + i);
  }
  CHECK_INT(c.told, 0);
  CHECK_INT(spfx_tag(c.w, "one_more"), 0);
  CHECK(core_told(&c, "world.too-many-types"));
  CHECK_INT(spfx_registry_declare(spfx_world_registry(c.w), &(spfx_type_info){.name = "one_more"}), 0);
  CHECK(core_told(&c, "world.bad-type"));
  CHECK_INT(spfx_tag(c.w, "tag_3071"), 4095);
  int types = 0;
  for (spfx_type t = 0; (t = spfx_registry_next(spfx_world_registry(c.w), t));) types += t >= 1024;
  CHECK_INT(types, 3072);
  core_close(&c);
}

TEST(declare_lays_fields_out_like_a_struct) {
  core c;
  core_open(&c);
  const spfx_registry *r = spfx_world_registry(c.w);
  spfx_field_info fields[] = {{.name = "on", .kind = SPFX_KIND_BOOL},
                              {.name = "speed", .kind = SPFX_KIND_F64},
                              {.name = "word", .kind = SPFX_KIND_STRING, .size = 5},
                              {.name = "spots", .kind = SPFX_KIND_VEC2, .count = 2},
                              {.name = "last", .kind = SPFX_KIND_BOOL}};
  struct layout {
    bool on;
    double speed;
    char word[5];
    spfx_vec2 spots[2];
    bool last;
  } defaults = {.speed = 2.5, .word = "hey"};
  char name[] = "script:1", word[] = "word";
  fields[2].name = word;
  spfx_type type = spfx_registry_declare(
      spfx_world_registry(c.w),
      &(spfx_type_info){.name = name, .fields = fields, .field_count = 5, .defaults = &defaults});
  memset(name, '?', sizeof(name) - 1); // Everything was copied.
  memset(word, '?', sizeof(word) - 1);
  memset(&defaults, 0, sizeof(defaults));
  memset(fields, 0, sizeof(fields));
  const spfx_type_info *info = spfx_registry_type(r, type);
  CHECK(info != NULL);
  if (!info) return;
  CHECK_STR(info->name, "script:1");
  CHECK_STR(info->fields[2].name, "word");
  CHECK_INT(info->size, sizeof(struct layout));
  CHECK_INT(info->align, 8);
  CHECK_INT(info->fields[1].offset, offsetof(struct layout, speed));
  CHECK_INT(info->fields[2].offset, offsetof(struct layout, word));
  CHECK_INT(info->fields[3].offset, offsetof(struct layout, spots));
  CHECK_INT(info->fields[4].offset, offsetof(struct layout, last));
  const struct layout *made = spfx_add(c.w, spfx_spawn(c.w, NULL), type, NULL);
  CHECK_NEAR(made->speed, 2.5, 0);
  CHECK_STR(made->word, "hey");
  CHECK_INT(spfx_registry_find(r, "script:1"), type);
  core_close(&c);
}

TEST(invalid_descriptions_are_refused_and_change_nothing) {
  core c;
  core_open(&c);
  spfx_registry *r = spfx_world_registry(c.w);
  const spfx_value_info twice[] = {{.name = "a"}, {.name = "a", .value = 1}};
  const spfx_value_info no_zero[] = {{.name = "a", .value = 1}};
  const spfx_value_info big[] = {{.name = "a"}, {.name = "b", .value = 256}};
  const float nan_default = NAN;
  const uint8_t bad_bool = 2;
  const char open_text[4] = {'a', 'b', 'c', 'd'};
#define F(...)                                                                                               \
  (const spfx_field_info[]) {                                                                                \
    __VA_ARGS__                                                                                              \
  }
  const spfx_type_info bad[] = {
      {.name = NULL},
      {.name = ""},
      {.name = "line\nbreak"},
      {.name = "x", .field_count = 1},
      {.name = "x", .fields = F({.kind = SPFX_KIND_BOOL}), .field_count = 1},
      {.name = "x", .fields = F({.name = "a", .kind = SPFX_KIND_NONE}), .field_count = 1},
      {.name = "x", .fields = F({.name = "a", .kind = (spfx_kind)99}), .field_count = 1},
      {.name = "x", .fields = F({.name = "a", .kind = SPFX_KIND_U32, .size = 8}), .field_count = 1},
      {.name = "x", .fields = F({.name = "a", .kind = SPFX_KIND_STRING}), .field_count = 1},
      {.name = "x", .fields = F({.name = "a", .kind = SPFX_KIND_ASSET}), .field_count = 1},
      {.name = "x", .fields = F({.name = "a", .kind = SPFX_KIND_ENUM}), .field_count = 1},
      {.name = "x",
       .fields = F({.name = "a", .kind = SPFX_KIND_ENUM, .values = twice, .value_count = 2}),
       .field_count = 1},
      {.name = "x",
       .fields = F({.name = "a", .kind = SPFX_KIND_ENUM, .values = no_zero, .value_count = 1}),
       .field_count = 1},
      {.name = "x",
       .fields = F({.name = "a", .kind = SPFX_KIND_ENUM, .size = 1, .values = big, .value_count = 2}),
       .field_count = 1},
      {.name = "x",
       .fields = F({.name = "a", .kind = SPFX_KIND_BOOL}, {.name = "a", .kind = SPFX_KIND_BOOL}),
       .field_count = 2},
      {.name = "x", .fields = F({.name = "a", .kind = SPFX_KIND_U32, .count = UINT32_MAX}), .field_count = 1},
      {.name = "x", .fields = F({.name = "a", .kind = SPFX_KIND_STRING, .size = 4097}), .field_count = 1},
      {.name = "x", .size = 4097},
      {.name = "x", .size = 8, .align = 3},
      {.name = "x", .size = 6, .align = 4},
      {.name = "x",
       .size = 4,
       .fields = F({.name = "a", .kind = SPFX_KIND_U32, .offset = 4}),
       .field_count = 1},
      {.name = "x",
       .size = 8,
       .fields = F({.name = "a", .kind = SPFX_KIND_U32, .offset = 2}),
       .field_count = 1},
      {.name = "x",
       .size = 8,
       .fields = F({.name = "a", .kind = SPFX_KIND_U32}, {.name = "b", .kind = SPFX_KIND_BOOL, .offset = 3}),
       .field_count = 2},
      {.name = "x",
       .fields = F({.name = "a", .kind = SPFX_KIND_F32}),
       .field_count = 1,
       .defaults = &nan_default},
      {.name = "x",
       .fields = F({.name = "a", .kind = SPFX_KIND_BOOL}),
       .field_count = 1,
       .defaults = &bad_bool},
      {.name = "x",
       .fields = F({.name = "a", .kind = SPFX_KIND_STRING, .size = 4}),
       .field_count = 1,
       .defaults = open_text},
      {.name = "x", .id = 2000},
      {.name = "x", .id = 5000},
      {.name = "x", .id = 100},
      {.name = "sprite"},
      {.name = "transform", .fields = F({.name = "a", .kind = SPFX_KIND_BOOL}), .field_count = 1},
  };
#undef F
  for (int i = 0; i < BAS_COUNT(bad); i++) {
    if (spfx_registry_declare(r, &bad[i]) || !core_told(&c, "world.bad-type"))
      test_fail(__FILE__, __LINE__, "description %d was not refused properly", i);
  }
  spfx_field_info *many = calloc(257, sizeof(*many));
  char names[257][8];
  for (int i = 0; i < 257; i++) {
    snprintf(names[i], sizeof(names[i]), "f%d", i);
    many[i] = (spfx_field_info){.name = names[i], .kind = SPFX_KIND_BOOL};
  }
  CHECK(!spfx_registry_declare(r, &(spfx_type_info){.name = "x", .fields = many, .field_count = 257}));
  CHECK(core_told(&c, "world.bad-type"));
  // One bad type spoils the whole schema.
  const spfx_type_info mixed[] = {{.name = "good"}, {.name = "x", .size = 4097}};
  CHECK(!spfx_registry_add(r, &(spfx_schema){.types = mixed, .type_count = 2}));
  CHECK(core_told(&c, "world.bad-type"));
  const spfx_type_info same[] = {{.name = "good"}, {.name = "good"}};
  CHECK(!spfx_registry_add(r, &(spfx_schema){.types = same, .type_count = 2}));
  CHECK(core_told(&c, "world.bad-type"));
  CHECK_INT(spfx_registry_find(r, "good"), 0);
  CHECK_INT(spfx_registry_find(r, "x"), 0);
  CHECK(spfx_registry_declare(r, &(spfx_type_info){.name = "x", .fields = many, .field_count = 256}) != 0);
  CHECK_INT(c.told, 0);
  free(many);
  core_close(&c);
}

// ---- Changing what is registered ----

TEST(a_new_layout_converts_worlds_but_not_inside_a_tick) {
  core c;
  core_open(&c);
  spfx_registry *r = spfx_world_registry(c.w);
  spfx_type type = number_type(&c, "coin");
  spfx_entity e = spfx_spawn(c.w, NULL);
  spfx_add(c.w, e, type, &(uint32_t){77});
  const spfx_field_info fields[] = {{.name = "extra", .kind = SPFX_KIND_F64},
                                    {.name = "value", .kind = SPFX_KIND_U32}};
  const spfx_type_info changed = {.name = "coin", .fields = fields, .field_count = 2};
  uint32_t epoch = wld_registry_layout_epoch(r);

  spfx_world_tick_begin(c.w);
  CHECK_INT(spfx_registry_declare(r, &changed), 0);
  CHECK(core_told(&c, "world.bad-type"));
  CHECK_INT(value_of(&c, e, type), 77);
  CHECK(spfx_tag(c.w, "new_in_a_tick") != 0); // Adding is always fine,
  CHECK_INT(number_type(&c, "coin"), type);   // and so is the same thing again.
  spfx_world_tick_end(c.w);
  CHECK_INT(wld_registry_layout_epoch(r), epoch);

  CHECK_INT(spfx_registry_declare(r, &changed), type);
  CHECK(wld_registry_layout_epoch(r) != epoch);
  const struct {
    double extra;
    uint32_t value;
  } *now = spfx_get(c.w, e, type);
  CHECK(now && now->value == 77 && now->extra == 0);
  const spfx_type_info renamed = {
      .name = "gem", .was = (const char *const[]){"coin", NULL}, .fields = fields, .field_count = 2};
  CHECK_INT(spfx_registry_declare(r, &renamed), type);
  CHECK_INT(spfx_registry_find(r, "coin"), 0);
  CHECK(spfx_has(c.w, e, spfx_type_named(c.w, "gem")));
  CHECK_INT(c.told, 0);
  core_close(&c);
}

TEST(project_ids_may_move_between_builds) {
  core c;
  core_open(&c);
  spfx_registry *r = spfx_world_registry(c.w);
  const spfx_field_info field = {.name = "value", .kind = SPFX_KIND_U32};
#define T(n, i) {.name = n, .id = i, .fields = &field, .field_count = 1}
  const spfx_type_info before[] = {T("apple", 128), T("bear", 129), T("cat", 130)};
  CHECK(spfx_registry_add(r, &(spfx_schema){.types = before, .type_count = 3}));
  spfx_entity e = spfx_spawn(c.w, NULL), only_bear = spfx_spawn(c.w, NULL);
  for (uint32_t i = 0; i < 3; i++) spfx_add(c.w, e, (spfx_type)(128 + i), &i);
  spfx_add(c.w, only_bear, 129, &(uint32_t){50});
  spfx_remove(c.w, e, 129); // A hole that waits for the flush must follow, too.
  // ant is new, bear and cat trade places and apple is gone, though its data stays.
  const spfx_type_info after[] = {T("ant", 128), T("cat", 129), T("bear", 130)};
#undef T
  CHECK(spfx_registry_add(r, &(spfx_schema){.types = after, .type_count = 3}));
  CHECK_INT(spfx_type_named(c.w, "cat"), 129);
  CHECK_INT(spfx_type_named(c.w, "bear"), 130);
  spfx_type apple = spfx_type_named(c.w, "apple");
  CHECK(apple >= 1024);
  core_tick(&c);
  CHECK_INT(value_of(&c, e, 129), 2);
  CHECK_INT(value_of(&c, e, 130), UINT32_MAX);
  CHECK_INT(value_of(&c, only_bear, 130), 50);
  CHECK_INT(value_of(&c, e, apple), 0);
  CHECK(!spfx_has(c.w, e, 128));
  CHECK_INT(spfx_count(c.w, 130), 1);
  spfx_type list[4];
  CHECK_INT(spfx_components(c.w, e, list, 4), 3);
  CHECK(list[1] == apple && list[2] == 129);
  CHECK_INT(c.told, 0);
  core_close(&c);
}

static void call_nothing(spfx_world *w, const void *args, void *result) {
  (void)w, (void)args, (void)result;
}
static void count_event(spfx_world *w, const void *payload, void *user) {
  (void)w, (void)payload;
  ++*(int *)user;
}

TEST(events_and_functions_are_registered_and_replaced) {
  core c;
  core_open(&c);
  spfx_registry *r = spfx_world_registry(c.w);
  const spfx_event_info *despawned = spfx_registry_event(r, SPFX_EVENT_DESPAWNED);
  CHECK(despawned != NULL);
  if (despawned) CHECK_STR(despawned->name, "despawned");
  CHECK(!spfx_registry_event(r, 0) && !spfx_registry_event(r, 300) && !spfx_registry_function(r, 10000));

  const spfx_field_info fields[] = {{.name = "entity", .kind = SPFX_KIND_ENTITY},
                                    {.name = "amount", .kind = SPFX_KIND_U32, .offset = 8}};
  spfx_event_info hit = {.id = 128, .name = "hit", .size = 16, .field_count = 2, .fields = fields};
  spfx_function_info jump = {.name = "jump", .call = call_nothing};
  const spfx_schema schema = {.events = &hit, .event_count = 1, .functions = &jump, .function_count = 1};
  CHECK(spfx_registry_add(r, &schema));
  uint32_t functions = 0;
  while (spfx_registry_function(r, functions)) functions++;
  CHECK_STR(spfx_registry_function(r, functions - 1)->name, "jump");

  int count = 0;
  spfx_on(c.w, 128, (spfx_entity){0}, count_event, &count);
  const struct {
    spfx_entity entity;
    uint32_t amount, reserved_;
  } payload = {.amount = 1};
  spfx_send(c.w, 128, &payload);
  CHECK(spfx_registry_add(r, &schema)); // The same again: the queued event is still good.
  core_tick(&c);
  CHECK_INT(count, 1);
  spfx_send(c.w, 128, &payload);
  hit.field_count = 1;
  hit.size = 8;
  spfx_world_tick_begin(c.w);
  CHECK(!spfx_registry_add(r, &schema)); // The layout can't change inside a tick.
  CHECK(core_told(&c, "world.bad-type"));
  spfx_world_tick_end(c.w);
  CHECK_INT(count, 2);
  spfx_send(c.w, 128, &payload);
  CHECK(spfx_registry_add(r, &schema)); // Queued events of the old layout are dropped.
  core_tick(&c);
  CHECK_INT(count, 2);
  CHECK(!spfx_registry_function(r, functions)); // Replaced, not added.

  hit.id = SPFX_EVENT_DESPAWNED;
  CHECK(!spfx_registry_add(r, &schema));
  CHECK(core_told(&c, "world.bad-type"));
  hit.id = 129;
  hit.field_count = 0;
  CHECK(!spfx_registry_add(r, &schema));
  CHECK(core_told(&c, "world.bad-type"));
  jump.call = NULL;
  CHECK(!spfx_registry_add(r, &(spfx_schema){.functions = &jump, .function_count = 1}));
  CHECK(core_told(&c, "world.bad-type"));
  core_close(&c);
}
