// A small game to inspect: a fox with a sprite, a component of its own with every kind of field, and a
// script, in a world with no project behind it.
#ifndef TEST_INSPECT_SUPPORT_H
#define TEST_INSPECT_SUPPORT_H

#include "inspect/internal.h"
#include "test.h"

#include <spfx/script_component.h>
#include <spfx/sprite.h>

#define SCRIPT_ID ((spfx_id){0x5a1e})
#define FOX_ID    ((spfx_id){0xf0c5})

typedef struct feel {
  float speed;
  uint32_t lives;
  int32_t balance;
  double gravity;
  spfx_vec2 kick;
  spfx_vec3 lean;
  spfx_color tint;
  spfx_rect zone;
  uint32_t mood; // calm, angry, bored (once called sleepy)
  char title[16];
  int32_t slots[3];
  spfx_entity friend;
  spfx_id sound;
  float secret;
  bool heavy;
} feel;

typedef struct fixture {
  spfx_world *world;
  spfx_script_env *env;
  spfx_inspector *inspector;
  spfx_type feel, script;
  spfx_entity fox;
  int warnings;
  char last_diag[320];
  spfx_property properties[64];
  size_t count;
} fixture;

fixture *fixture_open(void);
void fixture_close(fixture *f);
// Spawns a fox with all its components, as a scene that starts would. A zero ID: as if made while playing.
spfx_entity fixture_spawn(fixture *f, spfx_id stable);
// The property of the entity with this key; fails the test if there is none.
const spfx_property *fixture_property(fixture *f, spfx_entity entity, const char *key);
// Declares the component again with a new field in front, so that every offset moves.
void fixture_redefine_feel(fixture *f, bool keep_speed);

feel *fixture_feel(fixture *f, spfx_entity entity); // For writing, as the game would.
const feel *fixture_read(fixture *f, spfx_entity entity);

// Tunes a float field and says whether it was taken.
bool fixture_tune_float(fixture *f, spfx_entity entity, const char *key, float value);
// The number of changes listed, filled into out.
size_t fixture_changes(fixture *f, spfx_tuned *out, size_t max);

#endif
