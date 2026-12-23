// Copying, cutting and pasting things.
#include "support.h"

#include <stdlib.h>

static const char *top_names(rig *r) {
  static char out[512];
  ses_row rows[32];
  size_t count = ses_children(r->ses, (ses_item){0}, rows, 32);
  out[0] = 0;
  for (size_t i = 0; i < count && i < 32; i++)
    snprintf(out + strlen(out), sizeof(out) - strlen(out), "%s%s", i ? " " : "", rows[i].name);
  return out;
}

static ses_item chosen(rig *r) {
  ses_item item = {0};
  CHECK_INT(ses_selection(r->ses, &item, 1), 1);
  return item;
}

static spfx_vec3 place_of(rig *r, ses_item item) {
  spfx_entity e = ses_entity(r->ses, item);
  CHECK(e.id);
  return e.id ? spfx_world_position(r->ses->edit, e) : SPFX_VEC3(NAN, NAN, NAN);
}

TEST(a_pasted_thing_is_new_and_stands_beside_the_original) {
  rig r;
  rig_start(&r, "paste");
  ses_view_set_snap(r.ses, 0);
  char *before = scene_text(&r);
  CHECK(!ses_copy(r.ses)); // Nothing is selected.
  CHECK(!ses_cut(r.ses));
  CHECK(!ses_can_paste(r.ses));
  CHECK(!ses_paste(r.ses, NULL));
  select_only(&r, TREES);
  CHECK(ses_copy(r.ses));
  CHECK(ses_can_paste(r.ses));
  CHECK(ses_undo_label(r.ses) == NULL); // Copying changes nothing.
  CHECK(ses_paste(r.ses, NULL));
  CHECK_STR(top_names(&r), "Fox Trees Sun Camera Trees 2");
  CHECK_STR(only_selected(&r), "Trees 2");
  ses_item copy = chosen(&r);
  CHECK(copy.id.value != id_of(TREES).value);
  ses_row rows[4];
  CHECK_INT(ses_children(r.ses, copy, rows, 4), 2);
  CHECK(rows[0].item.id.value != id_of(OAK).value && rows[1].item.id.value != id_of(ELM).value);
  CHECK_VEC3(place_of(&r, copy), 5.5, -0.5, 0, 1e-3);
  CHECK_UNDO(&r, before, "Paste Trees");
  CHECK(ses_paste(r.ses, NULL)); // The next one a little further.
  CHECK_VEC3(place_of(&r, chosen(&r)), 6, -1, 0, 1e-3);
  free(before);
  rig_end(&r);
}

TEST(pasting_at_a_pixel_puts_the_middle_there) {
  rig r;
  rig_start(&r, "paste-at");
  ses_view_set_snap(r.ses, 0);
  select_only(&r, FOX);
  select_also(&r, OAK);
  CHECK(ses_copy(r.ses));
  // Fox is one unit large at the origin and Oak two at (5, 2), so the middle of both is at (2.75, 1.25).
  CHECK(ses_paste(r.ses, &MIDDLE));
  CHECK_STR(ses_undo_label(r.ses), "Paste 2 things");
  ses_item both[2] = {0};
  CHECK_INT(ses_selection(r.ses, both, 2), 2);
  CHECK_VEC3(place_of(&r, both[0]), -2.75, -1.25, 0, 1e-3);
  CHECK_VEC3(place_of(&r, both[1]), 2.25, 0.75, 0, 1e-3); // Below Trees, as the original is.
  CHECK(spfx_doc_parent(r.ses->store, ses_at(r.ses, both[1].id)).value == id_of(TREES).value);
  rig_end(&r);
}

TEST(pasting_in_3d_stays_on_its_level) {
  rig r;
  rig_start(&r, "paste-3d");
  ses_view_set_snap(r.ses, 0);
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  look_from(&r, SPFX_VEC3(0, 10, 10), -45, 0);
  CHECK(spfx_doc_begin(r.ses->store, "Raise"));
  CHECK(spfx_doc_set(r.ses->store, ses_at(r.ses, id_of(FOX)), "transform.position", "[0.0, 2.0, 0.0]"));
  CHECK(ses_finish(r.ses));
  select_only(&r, FOX);
  CHECK(ses_copy(r.ses));
  CHECK(ses_paste(r.ses, NULL));
  spfx_vec3 beside = place_of(&r, chosen(&r));
  CHECK(beside.x > 0 && beside.z > 0);
  CHECK_NEAR(beside.y, 2, 1e-3);
  spfx_vec2 pixel = {200, 450};
  CHECK(ses_paste(r.ses, &pixel));
  ses_item there = chosen(&r);
  CHECK_NEAR(place_of(&r, there).y, 2, 1e-3);
  spfx_vec2 seen = {0};
  CHECK(ses_view_to_pixel(r.ses, place_of(&r, there), &seen));
  CHECK_NEAR(seen.x, 200, 0.5);
  CHECK_NEAR(seen.y, 450, 0.5);
  rig_end(&r);
}

TEST(a_copy_outlives_the_original_undo_saving_and_the_scene) {
  rig r;
  rig_start(&r, "paste-later");
  select_only(&r, FOX);
  CHECK(ses_copy(r.ses));
  CHECK(ses_delete_selection(r.ses));
  CHECK(ses_paste(r.ses, NULL));
  CHECK_STR(only_selected(&r), "Fox");
  CHECK(ses_create(r.ses, "empty", (ses_item){0}, NULL));
  CHECK(ses_rename(r.ses, chosen(&r), "Brief"));
  CHECK(ses_copy(r.ses));
  while (ses_undo(r.ses)) {
  }
  CHECK(ses_paste(r.ses, NULL));
  CHECK_STR(only_selected(&r), "Brief");
  CHECK(ses_save(r.ses));
  CHECK(ses_open_scene(r.ses, id_of(SECOND)));
  CHECK(ses_can_paste(r.ses));
  CHECK(ses_paste(r.ses, NULL));
  CHECK_STR(top_names(&r), "Knight Brief");
  rig_end(&r);
}

// Written by hand, with a value the engine can't use. The thing is still there and has to stay whole.
TEST(a_thing_with_a_value_out_of_range_is_copied_as_it_is) {
  rig r;
  rig_start_with(&r, "paste-broken",
                 "\n[entity." SUN "]\nname = \"Sun\"\nlight.kind = \"point\"\nlight.energy = 0.0\n"
                 "\n[entity." FOX "]\nname = \"Fox\"\nsprite.image = \"stone.png\"\n");
  CHECK_INT(problems_with(&r, "The Energy of Sun", NULL), 1);
  char *before = scene_text(&r);
  select_only(&r, SUN);
  select_also(&r, FOX);
  CHECK(ses_duplicate_selection(r.ses));
  CHECK_STR(top_names(&r), "Sun Sun 2 Fox Fox 2");
  CHECK_INT(problems_with(&r, "The Energy of Sun", NULL), 2); // The copy has the same fault.
  CHECK_UNDO(&r, before, "Duplicate 2 things");
  CHECK(ses_undo(r.ses));
  CHECK_INT(problems_with(&r, "The Energy of Sun", NULL), 1);

  select_only(&r, SUN);
  CHECK(ses_cut(r.ses));
  CHECK_STR(top_names(&r), "Fox");
  CHECK(ses_paste(r.ses, NULL));
  CHECK_STR(top_names(&r), "Fox Sun");
  const char *energy = spfx_doc_get(r.ses->store, ses_at(r.ses, chosen(&r).id), "light.energy");
  CHECK_STR(energy ? energy : "(none)", "0.0");
  free(before);
  rig_end(&r);
}

#define DOOR                                                                                                 \
  "\n[entity." TREES "]\nname = \"Door\"\nscript.walker.source = \"@" WALKER                                 \
  " scripts/walker.luau\"\nscript.walker.near = \"#" OAK " Bell\"\nscript.walker.far = \"#" SUN " Sun\"\n"   \
  "\n[entity." OAK "]\nname = \"Bell\"\nparent = \"" TREES "\"\n"                                            \
  "\n[entity." SUN "]\nname = \"Sun\"\n"

static spfx_id points_at(rig *r, ses_item from, const char *key) {
  spfx_ref ref = {0};
  return spfx_doc_get_ref(r->ses->store, ses_at(r->ses, from.id), key, &ref) ? ref.object[0] : (spfx_id){0};
}

TEST(references_point_at_the_copies_or_stay_or_are_cleared) {
  rig r;
  rig_start_with(&r, "paste-refs", DOOR);
  select_only(&r, TREES);
  CHECK(ses_copy(r.ses));
  CHECK(ses_paste(r.ses, NULL));
  ses_item door = chosen(&r);
  ses_row bell = {0};
  CHECK_INT(ses_children(r.ses, door, &bell, 1), 1);
  CHECK_INT(points_at(&r, door, "script.walker.near").value, bell.item.id.value);
  CHECK_INT(points_at(&r, door, "script.walker.far").value, id_of(SUN).value);
  // In the same scene a reference to something deleted stays, as it does at the original.
  select_only(&r, SUN);
  CHECK(ses_delete_selection(r.ses));
  CHECK(ses_paste(r.ses, NULL));
  CHECK_INT(points_at(&r, chosen(&r), "script.walker.far").value, id_of(SUN).value);
  // Another scene has a thing with Fox's id but none with Sun's.
  CHECK(ses_save(r.ses));
  CHECK(ses_open_scene(r.ses, id_of(SECOND)));
  CHECK(ses_paste(r.ses, NULL));
  door = chosen(&r);
  CHECK_INT(ses_children(r.ses, door, &bell, 1), 1);
  CHECK_INT(points_at(&r, door, "script.walker.near").value, bell.item.id.value);
  CHECK(spfx_doc_get(r.ses->store, ses_at(r.ses, door.id), "script.walker.far") == NULL);
  CHECK(spfx_doc_has_component(r.ses->store, ses_at(r.ses, door.id), "script.walker"));
  rig_end(&r);
}

TEST(cutting_is_one_step_and_nothing_is_copied_while_playing) {
  rig r;
  rig_start(&r, "cut");
  char *before = scene_text(&r);
  select_only(&r, FOX);
  CHECK(ses_cut(r.ses));
  CHECK_STR(top_names(&r), "Trees Sun Camera");
  CHECK_STR(only_selected(&r), "(none)");
  CHECK_UNDO(&r, before, "Cut Fox");
  CHECK(!ses_cut(r.ses)); // With nothing selected the copy stays.
  CHECK(ses_paste(r.ses, NULL));
  CHECK_STR(top_names(&r), "Trees Sun Camera Fox");
  rig_play(&r);
  select_only(&r, SUN);
  CHECK(ses_play_start(r.ses));
  CHECK(!ses_can_paste(r.ses));
  CHECK(!ses_paste(r.ses, NULL));
  CHECK(!ses_copy(r.ses));
  CHECK(!ses_cut(r.ses));
  ses_play_stop(r.ses);
  CHECK(ses_can_paste(r.ses));
  free(before);
  rig_end(&r);
}

TEST(a_thing_whose_parent_was_flattened_is_pasted_at_the_top) {
  rig r;
  rig_start(&r, "paste-flat");
  select_only(&r, OAK);
  CHECK(ses_copy(r.ses));
  CHECK(spfx_doc_begin(r.ses->store, "Flatten"));
  CHECK(spfx_doc_set(r.ses->store, ses_at(r.ses, id_of(TREES)), "transform.scale", "[0.0, 0.0, 0.0]"));
  CHECK(ses_finish(r.ses));
  CHECK(ses_paste(r.ses, NULL));
  CHECK(spfx_doc_parent(r.ses->store, ses_at(r.ses, chosen(&r).id)).value == 0);
  CHECK(place_of(&r, chosen(&r)).x > 5);
  rig_end(&r);
}
