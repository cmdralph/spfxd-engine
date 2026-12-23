// What scripts and sheets are offered has to be what the running game binds. The two lists live in different
// modules, so they are compared by calling a function of every shape there is.
#include "script_run/rig.h"
#include "support.h"

#include <SDL3/SDL.h>

typedef struct sample {
  spfx_kind kind;
  uint32_t size;
  const char *luau; // An argument of this kind.
} sample;

static const sample samples[] = {
    {SPFX_KIND_BOOL, 1, "true"},
    {SPFX_KIND_I32, 4, "1"},
    {SPFX_KIND_U32, 4, "1"},
    {SPFX_KIND_F32, 4, "1"},
    {SPFX_KIND_F64, 8, "1"},
    {SPFX_KIND_VEC2, 8, "vector.zero"},
    {SPFX_KIND_VEC3, 12, "vector.zero"},
    {SPFX_KIND_COLOR, 16, "color.red"},
    {SPFX_KIND_RECT, 16, "vector.zero"},
    {SPFX_KIND_ENUM, 4, "\"calm\""},
    {SPFX_KIND_STRING, 16, "\"a\""},
    {SPFX_KIND_ENTITY, 8, "self.entity"},
    {SPFX_KIND_ASSET, 8, "nil"},
};
_Static_assert(BAS_COUNT(samples) == SPFX_KIND_ASSET, "every kind but NONE needs a sample");

static int calls; // A schema function gets no pointer of the caller's.

static void count_call(spfx_world *world, const void *args, void *result) {
  (void)world;
  (void)args;
  (void)result;
  calls++;
}

// Declares one function and calls it from a script. entity: its first parameter is one, so it's a method.
static void compare(const char *name, bool entity, const sample *param, uint32_t count, spfx_kind result) {
  static const spfx_value_info moods[] = {{.name = "calm", .value = 0}};
  spfx_field_info params[2] = {{.name = "entity", .kind = SPFX_KIND_ENTITY, .size = 8}};
  uint32_t param_count = entity;
  if (param)
    params[param_count++] = (spfx_field_info){.name = "value",
                                              .kind = param->kind,
                                              .offset = 16,
                                              .size = param->size,
                                              .count = count,
                                              .values = param->kind == SPFX_KIND_ENUM ? moods : NULL,
                                              .value_count = param->kind == SPFX_KIND_ENUM,
                                              .asset = param->kind == SPFX_KIND_ASSET ? "image" : NULL};
  spfx_function_info function = {.name = name,
                                 .size = 48,
                                 .param_count = param_count,
                                 .params = params,
                                 .result = result,
                                 .call = count_call};
  spfx_registry *registry = spfx_registry_create((spfx_allocator){0}, (spfx_diag_sink){0});
  CHECK(spfx_registry_add(registry, &(spfx_schema){.functions = &function, .function_count = 1}));

  // Without another parameter before it, an entity is what the function is called on.
  bool on_entity = param_count && params[0].kind == SPFX_KIND_ENTITY;
  bool method = false, offered = sct_function_offered(&function, &method);
  if (offered && method != on_entity) test_fail(__FILE__, __LINE__, "%s is offered in the wrong place", name);

  char source[256];
  SDL_snprintf(source, sizeof(source), "local T = {}\nfunction T.start(self)\n  %s%s(%s)\nend\nreturn T\n",
               on_entity ? "self.entity:" : "", name, param && (entity || !on_entity) ? param->luau : "");
  rig r;
  rig_open_with(&r, registry, (spfx_scripts_desc){0});
  CHECK(rig_load(&r, (payload_desc){.id = 1}, source, NULL));
  rig_spawn(&r, "Thing", 1);
  calls = 0;
  rig_tick(&r, 1);
  if (offered != (calls == 1)) {
    test_fail(__FILE__, __LINE__, "%s with a parameter of kind %d (%u of them) and a result of kind %d is %s",
              name, param ? (int)param->kind : 0, count, (int)result,
              offered ? "offered, but the game doesn't have it" : "in the game, but isn't offered");
    rig_dump(&r);
  }
  rig_close(&r);
  spfx_registry_destroy(registry);
}

TEST(sheets_offer_what_the_game_binds) {
  // Some names belong to something else already.
  static const char *const names[] = {"plain", "sprite", "wait", "nearest", "print", "find", "position"};
  for (int entity = 0; entity < 2; entity++) {
    for (int i = 0; i < BAS_COUNT(samples); i++) {
      compare("plain", entity, NULL, 0, samples[i].kind);
      compare("plain", entity, &samples[i], 0, SPFX_KIND_NONE);
      compare("plain", entity, &samples[i], 2, SPFX_KIND_NONE);
    }
    for (int i = 0; i < BAS_COUNT(names); i++) compare(names[i], entity, NULL, 0, SPFX_KIND_NONE);
  }
}

// The members every entity has are listed twice as well: with types here, as names for the definitions.
TEST(sheets_know_every_member_of_an_entity) {
  size_t count = 0, listed = 0;
  sht_members(&count);
  for (const char *const *name = sct_entity_members(); *name; name++, listed++)
    if (!sht_find_member(*name)) test_fail(__FILE__, __LINE__, "sheets don't know `%s`", *name);
  CHECK_INT(count, listed);
}

// What sheets let a row set is what the running game lets a script set.
TEST(sheets_know_which_members_of_an_entity_can_be_set) {
  size_t count = 0;
  const sht_member *members = sht_members(&count);
  for (size_t i = 0; i < count; i++) {
    if (members[i].function) continue;
    char source[256];
    SDL_snprintf(source, sizeof(source),
                 "local T = {}\nfunction T.start(self)\n  self.entity.%s = self.entity.%s\nend\nreturn T\n",
                 members[i].name, members[i].name);
    rig r;
    rig_open(&r);
    CHECK(rig_load(&r, (payload_desc){.id = 1}, source, NULL));
    rig_spawn(&r, "Thing", 1);
    rig_tick(&r, 1);
    if (members[i].read_only != (rig_reports(&r, "script.read-only") > 0)) {
      test_fail(__FILE__, __LINE__, "`%s` is wrong about whether it can be set", members[i].name);
      rig_dump(&r);
    }
    rig_close(&r);
  }
}
