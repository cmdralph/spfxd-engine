// Turning one layout into another: every row of docs/modules/world.md section 16, first on plain rows and
// then in live worlds through the registry.
#include "test.h"
#include "world/wld_cooked.h"

#include <float.h>

#define FIELD(struct_type, member, kind_)                                                                    \
  .name = #member, .kind = (kind_), .offset = offsetof(struct_type, member)
#define NAMES(...)                                                                                           \
  (const char *const[]) {                                                                                    \
    __VA_ARGS__, NULL                                                                                        \
  }

static spfx_type_info type_of(const spfx_field_info *fields, uint32_t count, uint32_t size,
                              const void *defaults) {
  return (spfx_type_info){.name = "thing",
                          .size = size,
                          .align = 8,
                          .fields = fields,
                          .field_count = count,
                          .defaults = defaults};
}

// Converts one row the way the loader does and returns what was lost.
static wld_convert_report convert(const spfx_type_info *from, const void *in, const spfx_type_info *to,
                                  void *out) {
  wld_convert_report report = {0};
  wld_plan *plan = wld_plan_make(bas_allocator_or_default((spfx_allocator){0}), from, to);
  memset(out, 0, to->size);
  if (to->defaults) memcpy(out, to->defaults, to->size);
  wld_plan_apply(plan, in, out, &report);
  wld_plan_free(plan);
  return report;
}

// Converts a single value of one kind to another. `out` starts as the default.
static wld_convert_report convert_value(spfx_kind from, uint32_t from_size, const void *in, spfx_kind to,
                                        uint32_t to_size, void *out) {
  unsigned char defaults[64] = {0};
  memcpy(defaults, out, to_size);
  spfx_field_info a = {.name = "v", .kind = from, .size = from_size};
  spfx_field_info b = {.name = "v", .kind = to, .size = to_size};
  spfx_type_info old_type = type_of(&a, 1, from_size, NULL), new_type = type_of(&b, 1, to_size, defaults);
  return convert(&old_type, in, &new_type, out);
}

TEST(convert_added_and_removed_fields) {
  typedef struct old_row {
    float speed, gone;
  } old_row;
  typedef struct new_row {
    int32_t lives;
    float speed;
  } new_row;
  spfx_field_info a[] = {{FIELD(old_row, speed, SPFX_KIND_F32), .size = 4},
                         {FIELD(old_row, gone, SPFX_KIND_F32), .size = 4}};
  spfx_field_info b[] = {{FIELD(new_row, lives, SPFX_KIND_I32), .size = 4},
                         {FIELD(new_row, speed, SPFX_KIND_F32), .size = 4}};
  new_row defaults = {.lives = 3, .speed = 1};
  spfx_type_info from = type_of(a, 2, sizeof(old_row), NULL), to = type_of(b, 2, sizeof(new_row), &defaults);
  new_row out;
  wld_convert_report report = convert(&from, &(old_row){.speed = 7, .gone = 9}, &to, &out);
  CHECK_INT(out.lives, 3);
  CHECK_NEAR(out.speed, 7, 0);
  CHECK_INT(report.lost, 0);

  wld_plan *plan = wld_plan_make(bas_allocator_or_default((spfx_allocator){0}), &from, &to);
  uint32_t next = 0;
  const spfx_field_info *gone = wld_plan_dropped(plan, &next);
  CHECK(gone && !strcmp(gone->name, "gone"));
  CHECK(!wld_plan_dropped(plan, &next));
  CHECK(!wld_plan_is_copy(plan));
  wld_plan_free(plan);
}

TEST(convert_renamed_fields) {
  typedef struct row {
    float a, b;
  } row;
  // `speed` became `pace`, and `mass` is still called that.
  spfx_field_info old_fields[] = {{.name = "speed", .kind = SPFX_KIND_F32, .offset = 0, .size = 4},
                                  {.name = "mass", .kind = SPFX_KIND_F32, .offset = 4, .size = 4}};
  spfx_field_info new_fields[] = {
      {.name = "mass", .kind = SPFX_KIND_F32, .offset = 0, .size = 4},
      {.name = "pace", .was = NAMES("velocity", "speed"), .kind = SPFX_KIND_F32, .offset = 4, .size = 4}};
  spfx_type_info from = type_of(old_fields, 2, 8, NULL), to = type_of(new_fields, 2, 8, NULL);
  row out;
  CHECK_INT(convert(&from, &(row){5, 6}, &to, &out).lost, 0);
  CHECK_NEAR(out.a, 6, 0);
  CHECK_NEAR(out.b, 5, 0);

  // A new `speed` beside the renamed one: the old value stays with the name it had.
  spfx_field_info both[] = {
      {.name = "pace", .was = NAMES("speed"), .kind = SPFX_KIND_F32, .offset = 0, .size = 4},
      {.name = "speed", .kind = SPFX_KIND_F32, .offset = 4, .size = 4}};
  row defaults = {1, 2};
  spfx_type_info two = type_of(both, 2, 8, &defaults);
  CHECK_INT(convert(&from, &(row){5, 6}, &two, &out).lost, 0);
  CHECK_NEAR(out.a, 1, 0);
  CHECK_NEAR(out.b, 5, 0);
}

TEST(convert_enum_values_by_name) {
  spfx_value_info old_values[] = {{"walk", NULL, 0}, {"run", NULL, 1}, {"swim", NULL, 2}, {"fly", NULL, 9}};
  spfx_value_info new_values[] = {
      {"idle", NULL, 0}, {"dive", NAMES("swim"), 1}, {"run", NULL, 2}, {"walk", NULL, 300}};
  spfx_field_info a = {
      .name = "v", .kind = SPFX_KIND_ENUM, .size = 1, .values = old_values, .value_count = 4};
  spfx_field_info b = {
      .name = "v", .kind = SPFX_KIND_ENUM, .size = 4, .values = new_values, .value_count = 4};
  uint32_t fallback = 2, out;
  spfx_type_info from = type_of(&a, 1, 1, NULL), to = type_of(&b, 1, 4, &fallback);
  CHECK_INT(convert(&from, &(uint8_t){0}, &to, &out).lost, 0);
  CHECK_INT(out, 300);
  CHECK_INT(convert(&from, &(uint8_t){1}, &to, &out).lost, 0);
  CHECK_INT(out, 2);
  CHECK_INT(convert(&from, &(uint8_t){2}, &to, &out).lost, 0);
  CHECK_INT(out, 1);
  wld_convert_report report = convert(&from, &(uint8_t){9}, &to, &out); // Removed.
  CHECK_INT(report.lost, 1);
  CHECK_INT(out, 2);
  CHECK_STR(report.first_field, "v");
  CHECK_STR(report.first_value, "\"fly\"");
  CHECK_INT(convert(&from, &(uint8_t){77}, &to, &out).lost, 1); // Never existed.
  CHECK_INT(out, 2);
}

TEST(convert_numbers) {
  int32_t i = 0;
  uint32_t u = 0;
  float f = 0;
  double d = 0;
  bool b = false;
  CHECK_INT(convert_value(SPFX_KIND_F64, 8, &(double){-7.9}, SPFX_KIND_I32, 4, &i).lost, 0);
  CHECK_INT(i, -7);
  wld_convert_report report = convert_value(SPFX_KIND_F64, 8, &(double){3e9}, SPFX_KIND_I32, 4, &i);
  CHECK_INT(report.lost, 1);
  CHECK_INT(i, INT32_MAX);
  CHECK_STR(report.first_value, "3e+09");
  CHECK(strstr(report.first_fate, "limited"));
  CHECK_INT(convert_value(SPFX_KIND_F64, 8, &(double){-3e9}, SPFX_KIND_I32, 4, &i).lost, 1);
  CHECK_INT(i, INT32_MIN);
  CHECK_INT(convert_value(SPFX_KIND_I32, 4, &(int32_t){-1}, SPFX_KIND_U32, 4, &u).lost, 1);
  CHECK_INT(u, 0);
  CHECK_INT(convert_value(SPFX_KIND_F32, 4, &(float){-0.5f}, SPFX_KIND_U32, 4, &u).lost, 0);
  CHECK_INT(u, 0);
  CHECK_INT(convert_value(SPFX_KIND_U32, 4, &(uint32_t){UINT32_MAX}, SPFX_KIND_F64, 8, &d).lost, 0);
  CHECK_NEAR(d, 4294967295.0, 0);
  CHECK_INT(convert_value(SPFX_KIND_F64, 8, &(double){1e300}, SPFX_KIND_F32, 4, &f).lost, 1);
  CHECK_NEAR(f, FLT_MAX, 0);
  CHECK_INT(convert_value(SPFX_KIND_BOOL, 1, &(bool){true}, SPFX_KIND_F32, 4, &f).lost, 0);
  CHECK_NEAR(f, 1, 0);
  CHECK_INT(convert_value(SPFX_KIND_F32, 4, &(float){0.5f}, SPFX_KIND_BOOL, 1, &b).lost, 0);
  CHECK(b);
}

TEST(convert_checks_values_even_without_a_change) {
  // The default stays wherever the old bytes are no value of their kind.
  float f = 4;
  CHECK_INT(convert_value(SPFX_KIND_F32, 4, &(float){NAN}, SPFX_KIND_F32, 4, &f).lost, 1);
  CHECK_NEAR(f, 4, 0);
  double d = 5;
  CHECK_INT(convert_value(SPFX_KIND_F64, 8, &(double){(double)INFINITY}, SPFX_KIND_F64, 8, &d).lost, 1);
  CHECK_NEAR(d, 5, 0);
  uint8_t b = 1;
  CHECK_INT(convert_value(SPFX_KIND_BOOL, 1, &(uint8_t){7}, SPFX_KIND_BOOL, 1, &b).lost, 1);
  CHECK_INT(b, 1);
  spfx_vec3 v = {1, 1, 1};
  CHECK_INT(convert_value(SPFX_KIND_VEC3, 12, &(spfx_vec3){2, NAN, 3}, SPFX_KIND_VEC3, 12, &v).lost, 1);
  CHECK_NEAR(v.x, 2, 0);
  CHECK_NEAR(v.y, 1, 0);
  CHECK_NEAR(v.z, 3, 0);
}

TEST(convert_vectors_share_leading_parts) {
  spfx_color color = {9, 9, 9, 1};
  CHECK_INT(convert_value(SPFX_KIND_VEC3, 12, &(spfx_vec3){1, 2, 3}, SPFX_KIND_COLOR, 16, &color).lost, 0);
  CHECK_NEAR(color.b, 3, 0);
  CHECK_NEAR(color.a, 1, 0);
  spfx_vec2 v = {0, 0};
  CHECK_INT(convert_value(SPFX_KIND_RECT, 16, &(spfx_rect){1, 2, 3, 4}, SPFX_KIND_VEC2, 8, &v).lost, 0);
  CHECK_NEAR(v.y, 2, 0);
}

TEST(convert_text) {
  char text[8] = "default";
  CHECK_INT(convert_value(SPFX_KIND_BOOL, 1, &(bool){true}, SPFX_KIND_STRING, 8, text).lost, 0);
  CHECK_STR(text, "true");
  CHECK_INT(convert_value(SPFX_KIND_I32, 4, &(int32_t){-123456}, SPFX_KIND_STRING, 8, text).lost, 0);
  CHECK_STR(text, "-123456");
  CHECK_INT(convert_value(SPFX_KIND_F32, 4, &(float){0.1f}, SPFX_KIND_STRING, 8, text).lost, 0);
  CHECK_STR(text, "0.1");
  // Half a number would be another number, so one that does not fit is lost whole.
  memcpy(text, "default", 8);
  CHECK_INT(convert_value(SPFX_KIND_I32, 4, &(int32_t){-1234567}, SPFX_KIND_STRING, 8, text).lost, 1);
  CHECK_STR(text, "default");

  // Shrinking cuts between characters: the euro sign takes three bytes.
  char small[5] = "";
  wld_convert_report report =
      convert_value(SPFX_KIND_STRING, 8, "ab\xe2\x82\xac!", SPFX_KIND_STRING, 5, small);
  CHECK_INT(report.lost, 1);
  CHECK_STR(small, "ab");
  CHECK(strstr(report.first_fate, "cut"));
  // No terminator, and bytes that are not text.
  CHECK_INT(convert_value(SPFX_KIND_STRING, 4, "abcd", SPFX_KIND_STRING, 8, text).lost, 1);
  CHECK_STR(text, "abcd");
  CHECK_INT(convert_value(SPFX_KIND_STRING, 5,
                          "ab\xff"
                          "d",
                          SPFX_KIND_STRING, 8, text)
                .lost,
            1);
  CHECK_STR(text, "ab");
  // What follows the terminator is not carried along.
  CHECK_INT(convert_value(SPFX_KIND_STRING, 8, "a\0secret", SPFX_KIND_STRING, 8, text).lost, 0);
  CHECK(!memcmp(text, "a\0\0\0\0\0\0\0", 8));
  // A real replacement character is text like any other.
  CHECK_INT(convert_value(SPFX_KIND_STRING, 5, "\xef\xbf\xbd!", SPFX_KIND_STRING, 8, text).lost, 0);
  CHECK_STR(text, "\xef\xbf\xbd!");
}

TEST(convert_arrays) {
  int32_t old_values[4] = {1, 2, 3, 4}, defaults[6] = {9, 9, 9, 9, 9, 9}, out[6];
  spfx_field_info four = {.name = "v", .kind = SPFX_KIND_I32, .size = 4, .count = 4};
  spfx_field_info six = {.name = "v", .kind = SPFX_KIND_I32, .size = 4, .count = 6};
  spfx_field_info one = {.name = "v", .kind = SPFX_KIND_F32, .size = 4};
  spfx_type_info from = type_of(&four, 1, 16, NULL), grown = type_of(&six, 1, 24, defaults);
  CHECK_INT(convert(&from, old_values, &grown, out).lost, 0);
  CHECK_INT(out[3], 4);
  CHECK_INT(out[4], 9);
  float first;
  spfx_type_info single = type_of(&one, 1, 4, NULL);
  CHECK_INT(convert(&from, old_values, &single, &first).lost, 0);
  CHECK_NEAR(first, 1, 0);
}

TEST(convert_other_retypes_take_the_default) {
  float f = 8;
  wld_convert_report report = convert_value(SPFX_KIND_STRING, 8, "hello", SPFX_KIND_F32, 4, &f);
  CHECK_INT(report.lost, 1);
  CHECK_NEAR(f, 8, 0);
  CHECK_STR(report.first_value, "\"hello\"");
  CHECK_INT(convert_value(SPFX_KIND_VEC3, 12, &(spfx_vec3){1, 2, 3}, SPFX_KIND_F32, 4, &f).lost, 1);
  CHECK_NEAR(f, 8, 0);

  // An image is not a mesh, but no image is no mesh.
  spfx_field_info image = {.name = "v", .kind = SPFX_KIND_ASSET, .size = 8, .asset = "image"};
  spfx_field_info mesh = {.name = "v", .kind = SPFX_KIND_ASSET, .size = 8, .asset = "mesh"};
  spfx_type_info from = type_of(&image, 1, 8, NULL), to = type_of(&mesh, 1, 8, NULL);
  uint64_t out;
  CHECK_INT(convert(&from, &(uint64_t){0xabc}, &to, &out).lost, 1);
  CHECK_INT(out, 0);
  CHECK_INT(convert(&from, &(uint64_t){0}, &to, &out).lost, 0);
  CHECK_INT(convert(&from, &(uint64_t){0xabc}, &from, &out).lost, 0);
  CHECK_INT(out, 0xabc);
}

TEST(convert_knows_when_copying_is_enough) {
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  spfx_value_info values[] = {{"a", NULL, 0}, {"b", NULL, 1}}, swapped[] = {{"b", NULL, 0}, {"a", NULL, 1}};
  spfx_field_info x[] = {
      {.name = "n", .kind = SPFX_KIND_I32, .offset = 0, .size = 4},
      {.name = "e", .kind = SPFX_KIND_ENUM, .offset = 4, .size = 4, .values = values, .value_count = 2}};
  spfx_field_info y[2] = {x[0], x[1]};
  spfx_type_info from = type_of(x, 2, 8, NULL), to = type_of(y, 2, 8, NULL);
  wld_plan *plan = wld_plan_make(heap, &from, &to);
  CHECK(wld_plan_is_copy(plan));
  wld_plan_free(plan);
  y[1].values = swapped;
  plan = wld_plan_make(heap, &from, &to);
  CHECK(!wld_plan_is_copy(plan));
  wld_plan_free(plan);
  y[1] = x[1];
  y[0].kind = SPFX_KIND_U32;
  plan = wld_plan_make(heap, &from, &to);
  CHECK(!wld_plan_is_copy(plan));
  wld_plan_free(plan);
  wld_plan_free(NULL);
}

// ---- Live worlds ----

typedef struct heard {
  int count;
  char code[32], message[512];
} heard;

static void hear(void *user, const spfx_diag *diag) {
  heard *h = user;
  h->count++;
  snprintf(h->code, sizeof(h->code), "%s", diag->code);
  snprintf(h->message, sizeof(h->message), "%s", diag->message);
}

typedef struct old_patrol {
  float speed;
  char label[8];
} old_patrol;
typedef struct new_patrol {
  double pace;
  int32_t turns;
  char label[4];
} new_patrol;

static spfx_type declare_old(spfx_registry *registry) {
  static const spfx_field_info fields[] = {{FIELD(old_patrol, speed, SPFX_KIND_F32), .size = 4},
                                           {FIELD(old_patrol, label, SPFX_KIND_STRING), .size = 8}};
  return spfx_registry_declare(
      registry,
      &(spfx_type_info){
          .name = "patrol", .size = sizeof(old_patrol), .align = 4, .fields = fields, .field_count = 2});
}

static spfx_type declare_new(spfx_registry *registry) {
  static const char *const was[] = {"speed", NULL};
  static const new_patrol defaults = {.pace = 1, .turns = 3};
  static const spfx_field_info fields[] = {{FIELD(new_patrol, pace, SPFX_KIND_F64), .was = was, .size = 8},
                                           {FIELD(new_patrol, turns, SPFX_KIND_I32), .size = 4},
                                           {FIELD(new_patrol, label, SPFX_KIND_STRING), .size = 4}};
  return spfx_registry_declare(registry, &(spfx_type_info){.name = "patrol",
                                                           .size = sizeof(new_patrol),
                                                           .align = 8,
                                                           .fields = fields,
                                                           .field_count = 3,
                                                           .defaults = &defaults});
}

TEST(convert_reload_reaches_every_world) {
  heard log = {0};
  spfx_diag_sink sink = {hear, &log};
  spfx_registry *registry = spfx_registry_create((spfx_allocator){0}, sink);
  spfx_world *a = spfx_world_create(&(spfx_world_desc){.registry = registry, .diag = sink});
  spfx_world *b = spfx_world_create(&(spfx_world_desc){.registry = registry, .diag = sink});
  spfx_type patrol = declare_old(registry);
  CHECK(patrol != 0);
  // More than one page of rows, with a hole in the middle.
  spfx_entity in_a[100], in_b = spfx_spawn(b, NULL);
  for (int i = 0; i < 100; i++) {
    in_a[i] = spfx_spawn(a, NULL);
    old_patrol value = {.speed = (float)i + 0.5f, .label = "ok"};
    spfx_add(a, in_a[i], patrol, &value);
  }
  spfx_remove(a, in_a[40], patrol);
  spfx_set_name(b, in_b, "Guard");
  spfx_add(b, in_b, patrol, &(old_patrol){.speed = 2, .label = "sentry"});
  CHECK_INT(log.count, 0);

  CHECK_INT(declare_new(registry), patrol);
  CHECK_INT(spfx_count(a, patrol), 99);
  for (int i = 0; i < 100; i++) {
    const new_patrol *now = spfx_get(a, in_a[i], patrol);
    if (i == 40) {
      CHECK(!now);
      continue;
    }
    if (!now) {
      CHECK(now);
      break;
    }
    CHECK_NEAR(now->pace, i + 0.5, 0);
    CHECK_INT(now->turns, 3);
    CHECK_STR(now->label, "ok");
  }
  const new_patrol *guard = spfx_get(b, in_b, patrol);
  CHECK(guard && guard->pace == 2 && !strcmp(guard->label, "sen"));
  // One message, naming the entity, the field and the old value.
  CHECK_INT(log.count, 1);
  CHECK_STR(log.code, "convert.value");
  CHECK(strstr(log.message, "Guard") && strstr(log.message, "label") && strstr(log.message, "sentry"));

  // The removed row is freed and used again in the new layout.
  spfx_world_tick_begin(a);
  spfx_world_tick_end(a);
  const new_patrol *added = spfx_add(a, in_a[40], patrol, NULL);
  CHECK_INT(added->turns, 3);
  spfx_world_destroy(a);
  spfx_world_destroy(b);
  spfx_registry_destroy(registry);
}

TEST(convert_reload_waits_for_the_tick) {
  heard log = {0};
  spfx_diag_sink sink = {hear, &log};
  spfx_registry *registry = spfx_registry_create((spfx_allocator){0}, sink);
  spfx_world *w = spfx_world_create(&(spfx_world_desc){.registry = registry, .diag = sink});
  spfx_type patrol = declare_old(registry);
  spfx_entity e = spfx_spawn(w, NULL);
  spfx_add(w, e, patrol, &(old_patrol){.speed = 4});
  spfx_world_tick_begin(w);
  CHECK_INT(declare_new(registry), 0);
  CHECK(log.count > 0);
  const old_patrol *same = spfx_get(w, e, patrol);
  CHECK(same && same->speed == 4);
  spfx_world_tick_end(w);
  CHECK_INT(declare_new(registry), patrol);
  const new_patrol *now = spfx_get(w, e, patrol);
  CHECK(now && now->pace == 4);
  spfx_world_destroy(w);
  spfx_registry_destroy(registry);
}

TEST(convert_tag_gains_and_loses_data) {
  spfx_registry *registry = spfx_registry_create((spfx_allocator){0}, (spfx_diag_sink){0});
  spfx_world *w = spfx_world_create(&(spfx_world_desc){.registry = registry});
  spfx_type tag = spfx_tag(w, "patrol");
  spfx_entity e = spfx_spawn(w, NULL);
  spfx_add(w, e, tag, NULL);
  CHECK_INT(declare_new(registry), tag);
  const new_patrol *now = spfx_get(w, e, tag);
  CHECK(now && now->pace == 1 && now->turns == 3);
  CHECK_INT(spfx_registry_declare(registry, &(spfx_type_info){.name = "patrol"}), tag);
  CHECK(spfx_has(w, e, tag));
  CHECK_INT(spfx_count(w, tag), 1);
  spfx_world_destroy(w);
  spfx_registry_destroy(registry);
}

// ---- Events of a type that changes while they are queued ----

typedef struct small_ping {
  spfx_entity entity;
  int32_t strength;
} small_ping;
typedef struct large_ping {
  spfx_entity entity;
  int32_t extra[4], strength;
} large_ping;

static void count_ping(spfx_world *w, const void *payload, void *user) {
  (void)w;
  (void)payload;
  ++*(int *)user;
}

TEST(convert_drops_queued_events_of_a_changed_type) {
  spfx_field_info small_fields[] = {{FIELD(small_ping, entity, SPFX_KIND_ENTITY), .size = 8},
                                    {FIELD(small_ping, strength, SPFX_KIND_I32), .size = 4}};
  spfx_field_info large_fields[] = {{FIELD(large_ping, entity, SPFX_KIND_ENTITY), .size = 8},
                                    {FIELD(large_ping, extra, SPFX_KIND_I32), .size = 4, .count = 4},
                                    {FIELD(large_ping, strength, SPFX_KIND_I32), .size = 4}};
  spfx_event_info small = {
      .id = 200, .name = "ping", .size = sizeof(small_ping), .field_count = 2, .fields = small_fields};
  spfx_event_info large = {
      .id = 200, .name = "ping", .size = sizeof(large_ping), .field_count = 3, .fields = large_fields};
  spfx_registry *registry = spfx_registry_create((spfx_allocator){0}, (spfx_diag_sink){0});
  spfx_world *w = spfx_world_create(&(spfx_world_desc){.registry = registry});
  CHECK(spfx_registry_add(registry, &(spfx_schema){.events = &small, .event_count = 1}));
  int pings = 0;
  spfx_entity e = spfx_spawn(w, NULL);
  spfx_on(w, 200, e, count_ping, &pings);
  spfx_send(w, 200, &(small_ping){.entity = e, .strength = 1});
  CHECK(spfx_registry_add(registry, &(spfx_schema){.events = &large, .event_count = 1}));
  spfx_world_tick_begin(w);
  spfx_world_tick_end(w);
  CHECK_INT(pings, 0);
  spfx_send(w, 200, &(large_ping){.entity = e, .strength = 1});
  spfx_world_tick_begin(w);
  spfx_world_tick_end(w);
  CHECK_INT(pings, 1);
  spfx_world_destroy(w);
  spfx_registry_destroy(registry);
}
