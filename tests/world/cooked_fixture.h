// A registry with a field of every kind and a scene that uses them. Shared by the tests and the fuzz target
// of cooked data.
#ifndef COOKED_FIXTURE_H
#define COOKED_FIXTURE_H

#include "world/wld_cooked.h"

typedef struct kitchen {
  spfx_entity target, others[3];
  double number;
  spfx_image_ref image;
  spfx_mesh_ref mesh;
  spfx_vec2 size;
  spfx_vec3 aim;
  spfx_color color;
  spfx_rect area;
  int32_t lives;
  uint32_t score;
  float heat, curve[3];
  uint32_t mode;
  uint32_t cache; // Run-time only.
  char label[12];
  uint8_t state;
  bool on;
} kitchen;

typedef struct patrol {
  float speed;
} patrol;

#define KITCHEN_FIELD(member, kind_, ...)                                                                    \
  {.name = #member, .kind = (kind_), .offset = offsetof(kitchen, member), __VA_ARGS__}

static inline void fixture_declare(spfx_registry *registry) {
  static const spfx_value_info modes[] = {{"slow", NULL, 0}, {"fast", NULL, 1}, {"huge", NULL, 70000}};
  static const spfx_value_info states[] = {{"idle", NULL, 0}, {"busy", NULL, 5}};
  static const kitchen defaults = {
      .number = 1.5, .color = {1, 1, 1, 1}, .cache = 77, .label = "none", .state = 5};
  static const spfx_field_info fields[] = {
      KITCHEN_FIELD(target, SPFX_KIND_ENTITY, .size = 8),
      KITCHEN_FIELD(others, SPFX_KIND_ENTITY, .size = 8, .count = 3),
      KITCHEN_FIELD(number, SPFX_KIND_F64, .size = 8),
      KITCHEN_FIELD(image, SPFX_KIND_ASSET, .size = 8, .asset = "image"),
      KITCHEN_FIELD(mesh, SPFX_KIND_ASSET, .size = 8, .asset = "mesh"),
      KITCHEN_FIELD(size, SPFX_KIND_VEC2, .size = 8),
      KITCHEN_FIELD(aim, SPFX_KIND_VEC3, .size = 12),
      KITCHEN_FIELD(color, SPFX_KIND_COLOR, .size = 16),
      KITCHEN_FIELD(area, SPFX_KIND_RECT, .size = 16),
      KITCHEN_FIELD(lives, SPFX_KIND_I32, .size = 4),
      KITCHEN_FIELD(score, SPFX_KIND_U32, .size = 4),
      KITCHEN_FIELD(heat, SPFX_KIND_F32, .size = 4),
      KITCHEN_FIELD(curve, SPFX_KIND_F32, .size = 4, .count = 3),
      KITCHEN_FIELD(mode, SPFX_KIND_ENUM, .size = 4, .values = modes, .value_count = 3),
      KITCHEN_FIELD(cache, SPFX_KIND_U32, .size = 4, .flags = SPFX_FIELD_TRANSIENT),
      KITCHEN_FIELD(label, SPFX_KIND_STRING, .size = 12),
      KITCHEN_FIELD(state, SPFX_KIND_ENUM, .size = 1, .values = states, .value_count = 2),
      KITCHEN_FIELD(on, SPFX_KIND_BOOL, .size = 1),
  };
  static const spfx_field_info speed = {.name = "speed", .kind = SPFX_KIND_F32, .size = 4};
  spfx_registry_declare(registry, &(spfx_type_info){.name = "kitchen",
                                                    .size = sizeof(kitchen),
                                                    .align = _Alignof(kitchen),
                                                    .fields = fields,
                                                    .field_count = BAS_COUNT(fields),
                                                    .defaults = &defaults});
  spfx_registry_declare(
      registry,
      &(spfx_type_info){.name = "patrol", .size = 4, .align = 4, .fields = &speed, .field_count = 1});
  spfx_registry_declare(registry, &(spfx_type_info){.name = "coin"});
}

// Two roots. "Hero" (id 100) has a switched-off "Hand" (id 101) holding "Ring", which has no id; "Lamp" (id
// 102) has a scale of zero.
static inline spfx_entity fixture_fill(spfx_world *w) {
  spfx_type kitchens = spfx_type_named(w, "kitchen"), patrols = spfx_type_named(w, "patrol");
  spfx_type coins = spfx_type_named(w, "coin");
  spfx_entity hero = spfx_spawn(
      w,
      &(spfx_spawn_desc){.name = "Hero", .position = {1, 2, 3}, .rotation = {0, 370, 0}, .stable_id = {100}});
  spfx_entity hand = spfx_spawn(
      w, &(spfx_spawn_desc){
             .name = "Hand", .parent = hero, .scale = {2, 2, -1}, .stable_id = {101}, .off = true});
  spfx_entity ring = spfx_spawn(w, &(spfx_spawn_desc){.name = "Ring", .parent = hand});
  spfx_entity lamp = spfx_spawn(w, &(spfx_spawn_desc){.name = "Lamp", .stable_id = {102}});
  spfx_transform_edit(w, lamp)->scale = (spfx_vec3){0, 0, 0};
  kitchen value = {.target = ring,
                   .others = {hero, {0}, lamp},
                   .number = 0.1,
                   .image = {{0x111}},
                   .mesh = {{0x222}},
                   .size = {1, 2},
                   .aim = {1, 2, 3},
                   .color = {0.5f, 0, 0, 1},
                   .area = {1, 2, 3, 4},
                   .lives = -5,
                   .score = 4000000000u,
                   .heat = 1e-9f,
                   .curve = {1, 2, 3},
                   .mode = 70000,
                   .cache = 1234,
                   .label = "tea \xe2\x82\xac",
                   .state = 5,
                   .on = true};
  spfx_add(w, hero, kitchens, &value);
  value =
      (kitchen){.target = hero, .image = {{0x333}}, .mesh = {{0x222}}, .label = "b", .color = {1, 1, 1, 1}};
  spfx_add(w, lamp, kitchens, &value);
  spfx_add(w, ring, patrols, &(patrol){.speed = 2.5f});
  spfx_add(w, hero, patrols, &(patrol){.speed = 1.5f});
  spfx_add(w, hand, coins, NULL);
  spfx_add(w, hero, coins, NULL);
  return hero;
}

#endif
