// While a game runs: what a value is in the scene, beside what it is in the game.
#include "support.h"

#include <spfx/light.h>
#include <spfx/transform.h>

#define GUIDE_ID "3pm5q1nxw1rn"

static const char PLAYED[] =
    "\n[entity." FOX "]\nname = \"Fox\"\nscript.walker.source = \"@" WALKER " scripts/walker.luau\"\n"
    "script.walker.speed = 3.0\n"
    "\n[entity." TREES "]\nname = \"Guide\"\nscript.guide.source = \"@" GUIDE_ID " scripts/guide.luau\"\n"
    "script.guide.follows = \"#" FOX " Fox\"\n"
    "\n[entity." ELM "]\nname = \"Walker\"\nscript.walker.source = \"@" WALKER " scripts/walker.luau\"\n"
    "script.walker.speed = 4.0\n"
    "\n[entity." CAMERA "]\nname = \"Camera\"\ntransform.position = [0.0, 0.0, 10.0]\n"
    "camera.projection = \"orthographic\"\ncamera.height = 18.75\n";

static const char GUIDE[] = "-- spfx:id " GUIDE_ID "\n"
                            "local fields = spfx.fields({ follows = spfx.entity(), count = 0 })\n"
                            "local Guide = { fields = fields }\n"
                            "function Guide.tick(self, dt)\n    self.count += 1\nend\n"
                            "return Guide\n";

static void start(rig *r, const char *name) {
  rig_start_with(r, name, PLAYED);
  rig_write(r, "scripts/guide.luau", GUIDE);
  rig_close(r);
  rig_open(r);
  rig_ready(r);
  rig_play(r);
}

static void play(rig *r) {
  CHECK(ses_play_start(r->ses));
  rig_playing(r);
}

static double number(const spfx_property *p, const void *value) {
  double wide = -1;
  float small = 0;
  if (value && p->info->kind == SPFX_KIND_F64) memcpy(&wide, value, sizeof(wide));
  if (value && p->info->kind == SPFX_KIND_F32) {
    memcpy(&small, value, sizeof(small));
    wide = (double)small;
  }
  return wide;
}

static double saved_number(rig *r, const char *key) {
  spfx_property p;
  CHECK(property_of(r, key, &p));
  return number(&p, ses_property_saved(r->ses, &p, NULL));
}

TEST(a_running_game_leaves_the_saved_value_readable) {
  rig r;
  start(&r, "saved-value");
  select_only(&r, FOX);
  spfx_property p;
  CHECK(property_of(&r, "script.walker.speed", &p));
  CHECK_NEAR(number(&p, ses_property_saved(r.ses, &p, NULL)), 3, 0); // While editing there is only one.
  play(&r);
  rig_frames(&r, 30);
  CHECK(property_of(&r, "transform.position", &p));
  const spfx_vec3 *now = ses_property_get(r.ses, &p, NULL), *saved = ses_property_saved(r.ses, &p, NULL);
  CHECK(now && saved);
  if (now && saved) {
    CHECK(now->x > 1);
    CHECK_NEAR(saved->x, 0, 0);
  }
  CHECK(property_of(&r, "script.walker.speed", &p));
  double fast = 12;
  float fast32 = 12;
  CHECK(ses_property_set(r.ses, &p, p.info->kind == SPFX_KIND_F64 ? (const void *)&fast : &fast32,
                         SES_EDIT_DONE));
  CHECK_NEAR(number(&p, ses_property_get(r.ses, &p, NULL)), 12, 0);
  CHECK_NEAR(number(&p, ses_property_saved(r.ses, &p, NULL)), 3, 0);
  CHECK_STR(p.key, "script.walker.speed"); // Asking leaves what ses_properties gave as it was.
  CHECK_STR(p.label, "Speed");
  rig_end(&r);
}

TEST(saved_values_of_several_things_may_differ) {
  rig r;
  start(&r, "saved-several");
  select_only(&r, FOX);
  select_also(&r, ELM);
  play(&r);
  spfx_property p;
  bool mixed = false;
  CHECK(property_of(&r, "script.walker.speed", &p));
  CHECK_NEAR(number(&p, ses_property_saved(r.ses, &p, &mixed)), 4, 0); // The one selected last.
  CHECK(mixed);
  CHECK(property_of(&r, "transform.scale", &p));
  CHECK(ses_property_saved(r.ses, &p, &mixed) != NULL);
  CHECK(!mixed);
  rig_end(&r);
}

// The lists of what a thing has are made once, whatever number of things is chosen and of values asked for.
TEST(saved_values_of_several_things_are_looked_up_once) {
  rig r;
  start(&r, "saved-once");
  select_only(&r, FOX);
  select_also(&r, ELM);
  play(&r);
  spfx_property speed, scale;
  CHECK(property_of(&r, "script.walker.speed", &speed));
  CHECK(property_of(&r, "transform.scale", &scale));
  bool mixed;
  CHECK(ses_property_saved(r.ses, &speed, &mixed) != NULL);
  const spfx_property *list = r.ses->saved.items;
  CHECK(ses_property_saved(r.ses, &scale, &mixed) != NULL);
  CHECK(ses_property_saved(r.ses, &speed, &mixed) != NULL);
  CHECK(r.ses->saved.items == list);
  rig_end(&r);
}

static void try_speed(rig *r, double speed) {
  spfx_property p;
  CHECK(property_of(r, "script.walker.speed", &p));
  CHECK(ses_property_set(r->ses, &p, &speed, SES_EDIT_DONE));
}

static double speed_of(rig *r, const char *object) {
  spfx_property p;
  select_only(r, object);
  CHECK(property_of(r, "script.walker.speed", &p));
  return number(&p, ses_property_get(r->ses, &p, NULL));
}

TEST(tried_values_of_several_things_go_together) {
  rig r;
  start(&r, "several");
  select_only(&r, FOX);
  select_also(&r, ELM);
  play(&r);
  spfx_property p;
  size_t at[4] = {9, 9, 9, 9};
  CHECK(property_of(&r, "script.walker.speed", &p));
  CHECK(p.info->kind == SPFX_KIND_F64);
  CHECK_INT(ses_property_tuned(r.ses, &p, at, 4), 0);
  CHECK(!ses_property_keep(r.ses, &p)); // There is nothing to keep.
  try_speed(&r, 9);
  CHECK_INT(ses_property_tuned(r.ses, &p, at, 1), 2);
  CHECK_INT(at[1], 9); // No more than there is room for.
  CHECK_INT(ses_property_tuned(r.ses, &p, at, 4), 2);
  spfx_tuned list[2];
  CHECK_INT(spfx_tune_list(ses_inspector(r.ses), list, 2), 2);
  CHECK_STR(list[at[0]].entity_name, "Walker"); // The one that is shown.
  ses_property_discard(r.ses, &p);
  CHECK_INT(spfx_tune_list(ses_inspector(r.ses), NULL, 0), 0);
  CHECK_NEAR(speed_of(&r, FOX), 3, 0);
  CHECK_NEAR(speed_of(&r, ELM), 4, 0);

  // Each goes back to its own saved value, not to what the game had made of it.
  select_only(&r, FOX);
  select_also(&r, ELM);
  try_speed(&r, 7);
  ses_property_discard(r.ses, &p);
  spfx_world *world = ses_world(r.ses);
  double fast = 50;
  size_t count;
  ses_item *items = ses_chosen(r.ses, &count);
  for (size_t i = 0; i < count; i++)
    memcpy((char *)spfx_edit(world, items[i].entity, p.type) + p.info->offset, &fast, sizeof(fast));
  try_speed(&r, 8);
  ses_property_restore(r.ses, &p);
  CHECK_INT(spfx_tune_list(ses_inspector(r.ses), NULL, 0), 0);
  CHECK_NEAR(speed_of(&r, FOX), 3, 0);
  CHECK_NEAR(speed_of(&r, ELM), 4, 0);

  // One that isn't chosen is left alone.
  select_only(&r, FOX);
  select_also(&r, ELM);
  try_speed(&r, 6);
  select_only(&r, FOX);
  CHECK(ses_property_keep(r.ses, &p));
  CHECK_INT(spfx_tune_list(ses_inspector(r.ses), NULL, 0), 1);
  select_also(&r, ELM);
  try_speed(&r, 5);
  CHECK(ses_property_keep(r.ses, &p));
  CHECK_INT(spfx_tune_list(ses_inspector(r.ses), NULL, 0), 0);
  ses_play_stop(r.ses);
  CHECK_NEAR(speed_of(&r, FOX), 5, 0);
  CHECK_NEAR(speed_of(&r, ELM), 5, 0);
  CHECK(ses_undo(r.ses));
  CHECK_NEAR(speed_of(&r, FOX), 6, 0);
  CHECK_NEAR(speed_of(&r, ELM), 4, 0);
  rig_end(&r);
}

static spfx_vec3 scale_of(rig *r, const char *object) {
  spfx_property p;
  select_only(r, object);
  CHECK(property_of(r, "transform.scale", &p));
  const spfx_vec3 *scale = ses_property_get(r->ses, &p, NULL);
  return scale ? *scale : (spfx_vec3){0};
}

// The one that is shown is at the default already, which says nothing about the others.
TEST(resetting_reaches_every_chosen_thing_while_playing) {
  rig r;
  start(&r, "reset-several");
  play(&r);
  spfx_property p;
  select_only(&r, FOX);
  CHECK(property_of(&r, "transform.scale", &p));
  CHECK(ses_property_set(r.ses, &p, &(spfx_vec3){2, 1, 3}, SES_EDIT_DONE));
  select_also(&r, ELM);
  CHECK(ses_property_reset(r.ses, &p));
  spfx_vec3 fox = scale_of(&r, FOX), elm = scale_of(&r, ELM);
  CHECK(fox.x == 1 && fox.y == 1 && fox.z == 1);
  CHECK(elm.x == 1 && elm.y == 1 && elm.z == 1);
  rig_end(&r);
}

TEST(a_saved_reference_is_the_running_thing) {
  rig r;
  start(&r, "saved-reference");
  select_only(&r, TREES);
  play(&r);
  spfx_property p;
  CHECK(property_of(&r, "script.guide.follows", &p));
  CHECK_INT(p.info->kind, SPFX_KIND_ENTITY);
  const spfx_entity *now = ses_property_get(r.ses, &p, NULL), *saved = ses_property_saved(r.ses, &p, NULL);
  CHECK(now && saved && now->id && now->id == saved->id);
  CHECK(saved && spfx_alive(ses_world(r.ses), *saved));
  rig_frames(&r, 10);
  CHECK_NEAR(saved_number(&r, "script.guide.count"), 0, 0);
  rig_end(&r);
}

TEST(what_only_the_game_has_was_never_saved) {
  rig r;
  start(&r, "saved-made");
  play(&r);
  spfx_world *world = spfx_app_world(r.app);
  spfx_entity made = spfx_spawn(world, &(spfx_spawn_desc){.name = "Spark"});
  rig_frames(&r, 1);
  ses_select_item(r.ses, (ses_item){.entity = made}, SES_SELECT_ONLY);
  spfx_property p;
  bool mixed = true;
  CHECK(property_of(&r, "transform.position", &p));
  CHECK(ses_property_saved(r.ses, &p, &mixed) == NULL);
  CHECK(!mixed);
  CHECK(ses_property_saved(r.ses, NULL, NULL) == NULL);
  // A component that the game added to a thing of the scene.
  select_only(&r, FOX);
  spfx_entity fox = spfx_find(world, (spfx_entity){0}, "Fox");
  CHECK(spfx_add(world, fox, SPFX_TYPE_LIGHT, NULL) != NULL);
  rig_frames(&r, 1);
  CHECK(property_of(&r, "light.energy", &p));
  CHECK(ses_property_get(r.ses, &p, NULL) != NULL);
  CHECK(ses_property_saved(r.ses, &p, NULL) == NULL);
  ses_select_none(r.ses);
  CHECK(ses_property_saved(r.ses, &p, NULL) == NULL);
  rig_end(&r);
}
