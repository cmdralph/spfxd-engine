// Properties while editing: one thing and several, dragging a value, giving it up, and components.
#include "support.h"

#include <spfx/light.h>
#include <spfx/sprite.h>
#include <stdlib.h>

static const char SCRIPTED[] =
    "\n[entity." FOX "]\nname = \"Fox\"\nscript.walker.source = \"@" WALKER " scripts/walker.luau\"\n"
    "script.walker.speed = 3.0\n"
    "\n[entity." OAK "]\nname = \"Oak\"\nscript.legs.source = \"@" WALKER " scripts/walker.luau\"\n"
    "\n[entity." ELM "]\nname = \"Elm\"\n";

static spfx_vec3 vec3_of(rig *r, const spfx_property *p, bool *mixed) {
  const void *value = ses_property_get(r->ses, p, mixed);
  spfx_vec3 out = {NAN, NAN, NAN};
  if (value) memcpy(&out, value, sizeof(out));
  return out;
}

TEST(lists_the_properties_that_everything_selected_has) {
  rig r;
  rig_start(&r, "prop-list");
  spfx_property p;
  CHECK_INT(ses_properties(r.ses, NULL, 0), 0);
  CHECK(ses_property_get(r.ses, NULL, NULL) == NULL);
  select_only(&r, FOX);
  CHECK(property_of(&r, "sprite.layer", &p));
  CHECK(!property_of(&r, "light.color", &p));
  select_also(&r, SUN);
  CHECK(property_of(&r, "transform.position", &p));
  CHECK(!property_of(&r, "light.color", &p));
  CHECK(!property_of(&r, "sprite.layer", &p));
  select_only(&r, SUN);
  CHECK(property_of(&r, "light.color", &p));
  CHECK(!property_of(&r, "sprite.layer", &p));
  rig_end(&r);
}

TEST(changes_a_value_in_one_step) {
  rig r;
  rig_start(&r, "prop-set");
  char *before = scene_text(&r);
  spfx_property p;
  select_only(&r, FOX);
  CHECK(property_of(&r, "transform.position", &p));
  CHECK(!ses_property_is_set(r.ses, &p));
  CHECK(ses_property_set(r.ses, &p, &SPFX_VEC3(1.5f, 2, 0), SES_EDIT_DONE));
  CHECK_VEC3(vec3_of(&r, &p, NULL), 1.5, 2, 0, 0);
  CHECK(ses_property_is_set(r.ses, &p));
  char label[64];
  snprintf(label, sizeof(label), "Change %s", p.label);
  CHECK_UNDO(&r, before, label);
  char *changed = scene_text(&r);
  CHECK(property_of(&r, "transform.position", &p));
  CHECK(ses_property_reset(r.ses, &p));
  CHECK(!ses_property_is_set(r.ses, &p));
  CHECK_VEC3(vec3_of(&r, &p, NULL), 0, 0, 0, 0);
  snprintf(label, sizeof(label), "Reset %s", p.label);
  CHECK_UNDO(&r, changed, label);
  free(changed);
  free(before);
  rig_end(&r);
}

TEST(dragging_a_value_is_one_step_and_can_be_given_up) {
  rig r;
  rig_start(&r, "prop-live");
  char *before = scene_text(&r);
  spfx_property p;
  select_only(&r, SUN);
  CHECK(property_of(&r, "light.energy", &p));
  float was = *(const float *)ses_property_get(r.ses, &p, NULL);
  for (int i = 1; i <= 5; i++) {
    float value = was + (float)i;
    CHECK(ses_property_set(r.ses, &p, &value, SES_EDIT_LIVE));
    ses_update(r.ses, 0.016f);
    CHECK_NEAR(*(const float *)ses_property_get(r.ses, &p, NULL), value, 0); // It shows at once.
  }
  CHECK(ses_property_set(r.ses, &p, NULL, SES_EDIT_CANCEL));
  CHECK_NEAR(*(const float *)ses_property_get(r.ses, &p, NULL), was, 0);
  CHECK(ses_undo_label(r.ses) == NULL); // Nothing is left behind.
  char *after = scene_text(&r);
  CHECK_STR(after, before);
  free(after);
  CHECK(!ses_property_set(r.ses, &p, NULL, SES_EDIT_CANCEL)); // Nothing was being changed.
  for (int i = 1; i <= 5; i++) CHECK(ses_property_set(r.ses, &p, &(float){was + (float)i}, SES_EDIT_LIVE));
  CHECK(ses_property_set(r.ses, &p, &(float){was + 9}, SES_EDIT_DONE));
  char label[64];
  snprintf(label, sizeof(label), "Change %s", p.label);
  CHECK_UNDO(&r, before, label);
  // Undoing in the middle of a change takes back that change.
  CHECK(ses_property_set(r.ses, &p, &(float){was + 20}, SES_EDIT_LIVE));
  CHECK(ses_undo(r.ses));
  CHECK_NEAR(*(const float *)ses_property_get(r.ses, &p, NULL), was + 9, 0);
  // Selecting something else finishes it instead.
  CHECK(ses_property_set(r.ses, &p, &(float){was + 30}, SES_EDIT_LIVE));
  select_only(&r, FOX);
  CHECK(!spfx_doc_step_open(r.ses->store));
  CHECK_NEAR(spfx_light_get(r.ses->edit, ses_entity(r.ses, item_of(SUN)))->energy, was + 30, 0);
  free(before);
  rig_end(&r);
}

TEST(several_things_change_together) {
  rig r;
  rig_start(&r, "prop-several");
  char *before = scene_text(&r);
  spfx_property p;
  bool mixed = false;
  select_only(&r, TREES); // At (5, 0, 0)
  select_also(&r, FOX);   // At the origin, and the one that is shown.
  CHECK(property_of(&r, "transform.position", &p));
  CHECK_VEC3(vec3_of(&r, &p, &mixed), 0, 0, 0, 0);
  CHECK(mixed);
  CHECK_INT(ses_property_differing(r.ses, &p), 1); // Only how far to the right they are.
  CHECK(ses_property_set_parts(r.ses, &p, &SPFX_VEC3(0, 3, 0), 2, SES_EDIT_LIVE));
  CHECK(ses_property_set_parts(r.ses, &p, &SPFX_VEC3(0, 4, 0), 2, SES_EDIT_DONE));
  CHECK_VEC3(local_of(&r, FOX), 0, 4, 0, 0);
  CHECK_VEC3(local_of(&r, TREES), 5, 4, 0, 0); // Only what was typed is given to the others.
  // Whole, it is given to all of them, also where the one that is shown has it already.
  CHECK(ses_property_set(r.ses, &p, &SPFX_VEC3(0, 4, 2), SES_EDIT_DONE));
  CHECK_VEC3(local_of(&r, FOX), 0, 4, 2, 0);
  CHECK_VEC3(local_of(&r, TREES), 0, 4, 2, 0);
  CHECK_INT(ses_property_differing(r.ses, &p), 0);
  CHECK(ses_undo(r.ses));
  char label[64];
  snprintf(label, sizeof(label), "Change %s", p.label);
  CHECK_UNDO(&r, before, label);
  CHECK(ses_undo(r.ses));
  // What only one of them has isn't listed, whichever was chosen last.
  CHECK(!property_of(&r, "sprite.layer", &p));
  size_t shared = ses_properties(r.ses, NULL, 0);
  CHECK(shared > 0);
  CHECK_INT(ses_properties(r.ses, &p, 1), shared); // As many as there are, whatever there is room for.
  select_only(&r, FOX);
  select_also(&r, TREES);
  CHECK_INT(ses_properties(r.ses, NULL, 0), shared);
  select_only(&r, FOX);
  CHECK(ses_properties(r.ses, NULL, 0) > shared);
  // Set all the same, it is changed in that one.
  CHECK(property_of(&r, "sprite.layer", &p));
  select_only(&r, TREES);
  select_also(&r, FOX);
  ses_property_get(r.ses, &p, &mixed);
  CHECK(!mixed);
  CHECK(ses_property_set(r.ses, &p, &(int32_t){3}, SES_EDIT_DONE));
  CHECK_INT(spfx_sprite_get(r.ses->edit, ses_entity(r.ses, item_of(FOX)))->layer, 3);
  CHECK(spfx_sprite_get(r.ses->edit, ses_entity(r.ses, item_of(TREES))) == NULL);
  CHECK(ses_undo(r.ses));
  CHECK(!ses_undo(r.ses));
  char *after = scene_text(&r);
  CHECK_STR(after, before);
  free(after);
  free(before);
  rig_end(&r);
}

TEST(a_script_is_found_whatever_its_place_is_called) {
  rig r;
  rig_start_with(&r, "prop-slots", SCRIPTED);
  char *before = scene_text(&r);
  spfx_property p;
  bool mixed = false;
  ses_row row = {0};
  CHECK(ses_row_of(r.ses, item_of(FOX), &row));
  CHECK(row.scripted);
  select_only(&r, OAK);
  select_also(&r, FOX);
  CHECK(property_of(&r, "script.walker.speed", &p));
  CHECK_NEAR(p.max, 20, 0);
  float speed = 0;
  memcpy(&speed, ses_property_get(r.ses, &p, &mixed), sizeof(speed));
  CHECK(mixed);
  CHECK(p.info->kind == SPFX_KIND_F32 || p.info->kind == SPFX_KIND_F64);
  if (p.info->kind == SPFX_KIND_F64)
    CHECK(ses_property_set(r.ses, &p, &(double){7}, SES_EDIT_DONE));
  else
    CHECK(ses_property_set(r.ses, &p, &(float){7}, SES_EDIT_DONE));
  char *after = scene_text(&r);
  CHECK(strstr(after, "script.walker.speed = 7") != NULL);
  CHECK(strstr(after, "script.legs.speed = 7") != NULL); // Not script.walker.speed in the second one.
  free(after);
  char label[64];
  snprintf(label, sizeof(label), "Change %s", p.label);
  CHECK_UNDO(&r, before, label);
  free(before);
  rig_end(&r);
}

TEST(references_are_written_with_their_names) {
  rig r;
  rig_start(&r, "prop-refs");
  spfx_property p;
  select_only(&r, SUN);
  CHECK(ses_add_component(r.ses, "sprite"));
  CHECK(property_of(&r, "sprite.image", &p));
  CHECK(ses_property_set(r.ses, &p, &(spfx_id){id_of(STONE).value}, SES_EDIT_DONE));
  char *text = scene_text(&r);
  char *sun = strstr(text, "[entity." SUN "]");
  CHECK(sun && strstr(sun, "sprite.image = \"@" STONE " art/stone.png\""));
  free(text);
  CHECK_FRESH(&r, "setting a picture");
  CHECK(ses_property_set(r.ses, &p, &(spfx_id){0}, SES_EDIT_DONE)); // None.
  CHECK_INT(spfx_sprite_get(r.ses->edit, ses_entity(r.ses, item_of(SUN)))->image.id.value, 0);
  CHECK_FRESH(&r, "taking the picture away");
  rig_end(&r);
}

// ---- Components ----

static bool is_addable(rig *r, const char *name) {
  ses_component list[128];
  size_t count = ses_addable(r->ses, list, 128);
  for (size_t i = 0; i < count && i < 128; i++)
    if (!strcmp(list[i].name, name)) return true;
  return false;
}

TEST(components_are_added_and_removed) {
  rig r;
  rig_start(&r, "components");
  char *before = scene_text(&r);
  CHECK_INT(ses_addable(r.ses, NULL, 0), 0);
  CHECK(!ses_add_component(r.ses, "light"));
  select_only(&r, OAK);
  select_also(&r, FOX);
  CHECK(is_addable(&r, "light") && is_addable(&r, "script:" WALKER));
  CHECK(!is_addable(&r, "sprite") && !is_addable(&r, "transform") && !is_addable(&r, "script"));
  CHECK(ses_add_component(r.ses, "light"));
  CHECK(!is_addable(&r, "light"));
  CHECK(spfx_light_get(r.ses->edit, ses_entity(r.ses, item_of(OAK))) != NULL);
  CHECK(spfx_light_get(r.ses->edit, ses_entity(r.ses, item_of(FOX))) != NULL);
  CHECK_UNDO(&r, before, "Add Light");
  char *lit = scene_text(&r);
  CHECK(!ses_add_component(r.ses, "light")); // They have it already.
  CHECK(!ses_add_component(r.ses, "transform"));
  CHECK(!ses_add_component(r.ses, "teapot"));
  CHECK(!ses_add_component(r.ses, "script:" STONE));
  CHECK(!ses_add_component(r.ses, NULL));
  CHECK(ses_add_component(r.ses, "script:" WALKER));
  CHECK(!is_addable(&r, "script:" WALKER));
  CHECK_UNDO(&r, lit, "Add walker");
  spfx_type walker = spfx_registry_find(r.ses->registry, "script:" WALKER);
  CHECK(walker != 0);
  char *walking = scene_text(&r);
  CHECK(ses_remove_component(r.ses, walker));
  char *after = scene_text(&r);
  CHECK_STR(after, lit);
  free(after);
  CHECK_UNDO(&r, walking, "Remove walker");
  CHECK(ses_remove_component(r.ses, SPFX_TYPE_LIGHT));
  CHECK(!ses_remove_component(r.ses, SPFX_TYPE_LIGHT));
  CHECK(!ses_remove_component(r.ses, SPFX_TYPE_TRANSFORM));
  after = scene_text(&r);
  CHECK_STR(after, before);
  free(after);
  free(walking);
  free(lit);
  free(before);
  rig_end(&r);
}

TEST(a_value_put_back_is_no_step) {
  rig r;
  rig_start(&r, "put-back");
  char *before = scene_text(&r);
  select_only(&r, FOX);
  spfx_property p;
  CHECK(property_of(&r, "transform.position", &p));
  CHECK(ses_property_set(r.ses, &p, &SPFX_VEC3(4, 0, 0), SES_EDIT_LIVE));
  CHECK(ses_property_set(r.ses, &p, &SPFX_VEC3(0, 0, 0), SES_EDIT_DONE));
  CHECK(ses_undo_label(r.ses) == NULL);
  CHECK(!spfx_doc_step_open(r.ses->store));
  char *after = scene_text(&r);
  CHECK_STR(after, before);
  free(after);
  free(before);
  rig_end(&r);
}
