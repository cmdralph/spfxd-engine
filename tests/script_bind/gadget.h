// A component with a field of every kind, and functions of a schema, as a project's C module would add them.
#ifndef TEST_SCRIPT_GADGET_H
#define TEST_SCRIPT_GADGET_H

#include "script_run/rig.h"

typedef struct gadget {
  spfx_id icon;
  spfx_entity owner;
  double fine;
  float number;
  int32_t whole;
  uint32_t count;
  spfx_vec2 flat;
  spfx_vec3 place;
  spfx_color tint;
  spfx_rect area;
  uint32_t big_mode;
  char label[12];
  uint8_t mode;
  bool open;
  float many[2];
} gadget;

typedef struct gadget_hurt_args {
  spfx_entity entity;
  float amount;
} gadget_hurt_args;

typedef struct gadget_add_args {
  double a, b;
} gadget_add_args;

static spfx_author gadget_author; // Who was writing when a function was called.
static char gadget_author_path[128];

static inline void gadget_note_author(spfx_world *world) {
  gadget_author = spfx_author_begin(world, (spfx_author){0});
  snprintf(gadget_author_path, sizeof(gadget_author_path), "%s",
           gadget_author.path ? gadget_author.path : "");
  spfx_author_end(world, gadget_author);
}

static inline void gadget_call_hurt(spfx_world *world, const void *args, void *result) {
  const gadget_hurt_args *a = args;
  (void)result;
  gadget_note_author(world);
  spfx_type type = spfx_type_named(world, "gadget");
  if (!spfx_has(world, a->entity, type)) return;
  gadget *g = spfx_edit_at(world, a->entity, type, NULL, 0);
  g->number -= a->amount;
}

static inline void gadget_call_sum(spfx_world *world, const void *args, void *result) {
  const gadget_add_args *a = args;
  double sum = a->a + a->b;
  gadget_note_author(world);
  memcpy(result, &sum, sizeof(sum));
}

static inline spfx_registry *gadget_registry(void) {
#define GADGET_FIELD(name_, kind_) .name = #name_, .kind = kind_, .offset = offsetof(gadget, name_)
  static const spfx_value_info modes[] = {{.name = "idle", .value = 0}, {.name = "walk", .value = 3}};
  static const spfx_field_info fields[] = {
      {GADGET_FIELD(icon, SPFX_KIND_ASSET), .size = 8, .count = 1, .asset = "image"},
      {GADGET_FIELD(owner, SPFX_KIND_ENTITY), .size = 8, .count = 1},
      {GADGET_FIELD(fine, SPFX_KIND_F64), .size = 8, .count = 1},
      {GADGET_FIELD(number, SPFX_KIND_F32), .size = 4, .count = 1},
      {GADGET_FIELD(whole, SPFX_KIND_I32), .size = 4, .count = 1},
      {GADGET_FIELD(count, SPFX_KIND_U32), .size = 4, .count = 1},
      {GADGET_FIELD(flat, SPFX_KIND_VEC2), .size = 8, .count = 1},
      {GADGET_FIELD(place, SPFX_KIND_VEC3), .size = 12, .count = 1},
      {GADGET_FIELD(tint, SPFX_KIND_COLOR), .size = 16, .count = 1},
      {GADGET_FIELD(area, SPFX_KIND_RECT), .size = 16, .count = 1},
      {GADGET_FIELD(big_mode, SPFX_KIND_ENUM), .size = 4, .count = 1, .values = modes, .value_count = 2},
      {GADGET_FIELD(label, SPFX_KIND_STRING), .size = 12, .count = 1},
      {GADGET_FIELD(mode, SPFX_KIND_ENUM), .size = 1, .count = 1, .values = modes, .value_count = 2},
      {GADGET_FIELD(open, SPFX_KIND_BOOL), .size = 1, .count = 1},
      {GADGET_FIELD(many, SPFX_KIND_F32), .size = 4, .count = 2}};
  static const gadget defaults = {.number = 10, .label = "new"};
  // Named like a function of every entity, and like the schema function below.
  static const spfx_field_info power[] = {{.name = "power", .kind = SPFX_KIND_F32, .size = 4, .count = 1}};
  static const spfx_type_info types[] = {
      {.name = "gadget",
       .version = 1,
       .size = sizeof(gadget),
       .align = _Alignof(gadget),
       .field_count = BAS_COUNT(fields),
       .fields = fields,
       .defaults = &defaults},
      {.name = "find", .version = 1, .size = 4, .align = 4, .field_count = 1, .fields = power},
      {.name = "hurt", .version = 1, .size = 4, .align = 4, .field_count = 1, .fields = power}};
  static const spfx_field_info hurt[] = {
      {.name = "entity", .kind = SPFX_KIND_ENTITY, .offset = 0, .size = 8, .count = 1},
      {.name = "amount", .kind = SPFX_KIND_F32, .offset = 8, .size = 4, .count = 1}};
  static const spfx_field_info sum[] = {
      {.name = "a", .kind = SPFX_KIND_F64, .offset = 0, .size = 8, .count = 1},
      {.name = "b", .kind = SPFX_KIND_F64, .offset = 8, .size = 8, .count = 1}};
  static const spfx_function_info functions[] = {
      {.name = "hurt", .size = 16, .param_count = 2, .params = hurt, .call = gadget_call_hurt},
      {.name = "despawn", .size = 16, .param_count = 2, .params = hurt, .call = gadget_call_hurt},
      {.name = "add_up",
       .size = 16,
       .param_count = 2,
       .params = sum,
       .result = SPFX_KIND_F64,
       .call = gadget_call_sum}};
  static const spfx_schema schema = {
      .types = types, .type_count = 3, .functions = functions, .function_count = 3};
  spfx_registry *registry = spfx_registry_create((spfx_allocator){0}, (spfx_diag_sink){0});
  if (!spfx_registry_add(registry, &schema)) test_fail(__FILE__, __LINE__, "the gadget was not registered");
  return registry;
}

#endif
