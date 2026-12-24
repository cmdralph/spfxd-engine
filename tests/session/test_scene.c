// Opening, the outline, the selection, and every change to things in the scene.
#include "support.h"

#include <SDL3/SDL_timer.h>
#include <stdlib.h>

// The names below an item, with spaces between them.
static const char *names_below(rig *r, ses_item parent) {
  static char out[4][512];
  static int next;
  char *text = out[next++ % 4];
  ses_row rows[32];
  size_t count = ses_children(r->ses, parent, rows, 32);
  text[0] = 0;
  for (size_t i = 0; i < count && i < 32; i++) {
    size_t used = strlen(text);
    snprintf(text + used, sizeof(out[0]) - used, "%s%s", i ? " " : "", rows[i].name);
  }
  return text;
}

static const char *top(rig *r) {
  return names_below(r, (ses_item){0});
}

TEST(opens_a_project_and_its_start_scene) {
  rig r;
  rig_start(&r, "open");
  CHECK_STR(ses_project_name(r.ses), "Forest");
  CHECK_STR(ses_scene_name(r.ses), "one");
  CHECK_INT(ses_scene(r.ses).value, id_of(SCENE).value);
  CHECK(!ses_unsaved(r.ses));
  CHECK(!ses_busy(r.ses));
  CHECK(ses_undo_label(r.ses) == NULL);
  CHECK(!ses_undo(r.ses));
  CHECK(!ses_redo(r.ses));
  CHECK_INT(ses_play_state(r.ses), SES_EDITING);
  CHECK_INT(ses_problems(r.ses, NULL, 0), 0);
  spfx_asset_info files[64], info;
  size_t count = ses_files(r.ses, files, 64), scenes = 0;
  CHECK_INT(ses_files(r.ses, NULL, 0), count);
  for (size_t i = 0; i < count && i < 64; i++) scenes += !strcmp(files[i].type, "scene");
  CHECK_INT(scenes, 2);
  CHECK(ses_file(r.ses, id_of(STONE), &info));
  CHECK_STR(info.path, "art/stone.png");
  CHECK(!ses_file(r.ses, id_of(FOX), &info));
  CHECK_INT(ses_picture(r.ses, id_of(STONE)).id, 0); // There is no app to draw with.
  rig_end(&r);
}

TEST(a_project_that_is_not_there_does_not_open) {
  CHECK(ses_open(NULL) == NULL);
  CHECK(ses_open(&(ses_desc){0}) == NULL);
  rig r;
  rig_start(&r, "no-project");
  rig_close(&r);
  rig_remove(&r, "project.toml");
  CHECK(ses_open(&(ses_desc){.project = r.root, .user_dir = r.user}) == NULL);
  ses_close(NULL);
  rig_end(&r);
}

TEST(a_missing_scene_leaves_the_project_open) {
  rig r;
  rig_start(&r, "no-scene");
  rig_close(&r);
  r.ses = ses_open(&(ses_desc){.project = r.root, .user_dir = r.user, .scene = "scenes/none.scene.toml"});
  CHECK(r.ses != NULL);
  CHECK_INT(ses_scene(r.ses).value, 0);
  CHECK_STR(ses_scene_name(r.ses), "");
  CHECK_INT(problems_with(&r, "no scene to open", NULL), 1);
  // Everything still answers.
  ses_row row;
  ses_view_set_rect(r.ses, (spfx_rect){0, 0, 800, 600});
  ses_update(r.ses, 0.1f);
  CHECK_INT(ses_children(r.ses, (ses_item){0}, &row, 1), 0);
  CHECK(!ses_create(r.ses, "empty", (ses_item){0}, NULL));
  CHECK(!ses_delete_selection(r.ses));
  CHECK(!ses_duplicate_selection(r.ses));
  CHECK(!ses_play_start(r.ses));
  click(&r, 400, 300);
  ses_view_nudge(r.ses, 1, 0, false);
  ses_view_frame(r.ses, (spfx_rect){0}, true, 0);
  ses_view_draw(r.ses);
  CHECK(ses_open_scene(r.ses, id_of(SCENE)));
  CHECK_STR(top(&r), "Fox Trees Sun Camera");
  rig_end(&r);
}

TEST(another_scene_can_be_opened) {
  rig r;
  rig_start(&r, "second");
  select_only(&r, FOX);
  uint64_t before = ses_outline_version(r.ses);
  CHECK(!ses_open_scene(r.ses, id_of(STONE)));
  CHECK(!ses_open_scene(r.ses, (spfx_id){0}));
  CHECK_STR(ses_scene_name(r.ses), "one"); // A failure keeps the one that is open.
  CHECK_STR(only_selected(&r), "Fox");
  CHECK(ses_open_scene(r.ses, id_of(SECOND)));
  CHECK_STR(ses_scene_name(r.ses), "two");
  CHECK_STR(top(&r), "Knight");
  CHECK(ses_outline_version(r.ses) != before);
  // The object has the same ID in both scenes, and still isn't the thing that was selected.
  CHECK_STR(only_selected(&r), "(none)");
  CHECK_INT(ses_view_get_mode(r.ses), SES_VIEW_3D);
  rig_end(&r);
}

TEST(the_outline_shows_what_there_is) {
  rig r;
  rig_start(&r, "outline");
  ses_row rows[8];
  CHECK_INT(ses_children(r.ses, (ses_item){0}, rows, 2), 4);
  CHECK_INT(ses_children(r.ses, (ses_item){0}, rows, 8), 4);
  CHECK_INT(rows[0].item.id.value, id_of(FOX).value);
  CHECK(rows[0].item.entity.id != 0);
  CHECK_INT(rows[0].kind, SES_KIND_SPRITE);
  CHECK(!rows[0].has_children && rows[0].active && !rows[0].scripted);
  CHECK_INT(rows[1].kind, SES_KIND_GROUP);
  CHECK(rows[1].has_children);
  CHECK_INT(rows[2].kind, SES_KIND_LIGHT);
  CHECK_INT(rows[3].kind, SES_KIND_CAMERA);
  CHECK_STR(names_below(&r, item_of(TREES)), "Oak Elm");
  CHECK_STR(names_below(&r, item_of(OAK)), "");
  CHECK_INT(ses_children(r.ses, item_of(SECOND), NULL, 0), 0); // No such thing.
  CHECK(!ses_row_of(r.ses, item_of(SECOND), rows));
  CHECK(!ses_row_of(r.ses, (ses_item){0}, rows));
  // A handle alone could belong to another world.
  spfx_entity handle = ses_entity(r.ses, item_of(FOX));
  CHECK(!ses_row_of(r.ses, (ses_item){.entity = handle}, rows));
  rig_end(&r);
}

TEST(the_outline_version_follows_what_is_shown) {
  rig r;
  rig_start(&r, "version");
  uint64_t version = ses_outline_version(r.ses);
  ses_update(r.ses, 0.1f);
  drag(&r, 400, 300, 440, 300); // Moving in the scene leaves the list as it is.
  CHECK_INT(ses_outline_version(r.ses), version);
  CHECK(ses_rename(r.ses, item_of(FOX), "Vixen"));
  CHECK(ses_outline_version(r.ses) != version);
  version = ses_outline_version(r.ses);
  CHECK(ses_undo(r.ses));
  CHECK(ses_outline_version(r.ses) != version);
  version = ses_outline_version(r.ses);
  CHECK(ses_move_item(r.ses, item_of(FOX), item_of(TREES), (ses_item){0}));
  CHECK(ses_outline_version(r.ses) != version);
  rig_end(&r);
}

// ---- Selecting ----

TEST(selects_one_several_and_none) {
  rig r;
  rig_start(&r, "select");
  CHECK_STR(only_selected(&r), "(none)");
  select_only(&r, FOX);
  CHECK_STR(only_selected(&r), "Fox");
  CHECK(ses_selected(r.ses, item_of(FOX)));
  CHECK(!ses_selected(r.ses, item_of(OAK)));
  CHECK(!ses_selected(r.ses, (ses_item){0}));
  select_also(&r, OAK);
  select_also(&r, SUN);
  ses_item items[4];
  CHECK_INT(ses_selection(r.ses, items, 4), 3);
  CHECK_STR(name_of(&r, items[2]), "Sun"); // In the order they were selected.
  select_also(&r, FOX);                    // Again: now it is the last one.
  CHECK_INT(ses_selection(r.ses, items, 4), 3);
  CHECK_STR(name_of(&r, items[2]), "Fox");
  ses_select_item(r.ses, item_of(OAK), SES_SELECT_TOGGLE);
  CHECK(!ses_selected(r.ses, item_of(OAK)));
  ses_select_item(r.ses, item_of(OAK), SES_SELECT_TOGGLE);
  CHECK(ses_selected(r.ses, item_of(OAK)));
  ses_select_item(r.ses, item_of(SECOND), SES_SELECT_ADD); // Nothing with this ID.
  CHECK_INT(ses_selection(r.ses, NULL, 0), 3);
  ses_select_item(r.ses, item_of(SECOND), SES_SELECT_ONLY);
  CHECK_INT(ses_selection(r.ses, NULL, 0), 0);
  select_only(&r, FOX);
  ses_select_none(r.ses);
  CHECK_STR(only_selected(&r), "(none)");
  ses_set_hovered(r.ses, item_of(ELM));
  CHECK_STR(name_of(&r, ses_hovered(r.ses)), "Elm");
  ses_set_hovered(r.ses, (ses_item){0});
  CHECK_INT(ses_hovered(r.ses).id.value, 0);
  rig_end(&r);
}

// ---- Adding ----

TEST(everything_creatable_can_be_created_and_undone) {
  rig r;
  rig_start(&r, "create");
  ses_new kinds[32];
  size_t count = ses_creatable(r.ses, kinds, 32);
  CHECK_INT(count, 7); // Five basic kinds, a picture and a model.
  CHECK_STR(kinds[5].label, "stone.png");
  CHECK_INT(kinds[5].file.value, id_of(STONE).value);
  CHECK_STR(kinds[6].label, "knight.glb");
  CHECK_INT(kinds[6].kind, SES_KIND_MESH);
  static const char *const labels[] = {"Add Empty",    "Add Sprite", "Add Light", "Add Sun 2",
                                       "Add Camera 2", "Add Stone",  "Add Knight"};
  char names[7][64]; // What the session hands out is valid only until the next update.
  ses_kind wanted[7];
  for (size_t i = 0; i < count && i < 7; i++) {
    snprintf(names[i], sizeof(names[i]), "%s", kinds[i].name);
    wanted[i] = kinds[i].kind;
  }
  for (size_t i = 0; i < count && i < 7; i++) {
    char *before = scene_text(&r);
    ses_update(r.ses, 0);
    CHECK(ses_create(r.ses, names[i], (ses_item){0}, NULL));
    ses_item item;
    ses_row row = {0};
    CHECK_INT(ses_selection(r.ses, &item, 1), 1);
    CHECK(ses_row_of(r.ses, item, &row));
    CHECK_INT(row.kind, wanted[i]);
    CHECK_STR(only_selected(&r), labels[i] + 4);
    CHECK_UNDO(&r, before, labels[i]);
    CHECK_STR(only_selected(&r), labels[i] + 4); // Redone, and selected again.
    CHECK(ses_undo(r.ses));
    CHECK_STR(only_selected(&r), "(none)");
    free(before);
  }
  CHECK(!ses_create(r.ses, "teapot", (ses_item){0}, NULL));
  CHECK(!ses_create(r.ses, "@" SCENE, (ses_item){0}, NULL));
  CHECK(!ses_create(r.ses, "@", (ses_item){0}, NULL));
  CHECK(!ses_create(r.ses, NULL, (ses_item){0}, NULL));
  CHECK(!ses_create(r.ses, "empty", item_of(SECOND), NULL));
  rig_end(&r);
}

static spfx_vec3 place_of_selected(rig *r) {
  ses_item item;
  if (ses_selection(r->ses, &item, 1) != 1) return SPFX_VEC3(NAN, NAN, NAN);
  return spfx_world_position(r->ses->edit, item.entity);
}

TEST(new_things_appear_where_they_are_dropped) {
  rig r;
  rig_start(&r, "create-at");
  spfx_vec2 pixel = {464, 236}, seen = {0};
  CHECK(ses_create(r.ses, "sprite", (ses_item){0}, &pixel));
  CHECK_VEC3(place_of_selected(&r), 2, 2, 0, 1e-4);
  // In a turned and scaled group, it still lies under the pointer.
  CHECK(ses_create(r.ses, "empty", item_of(TREES), &pixel));
  CHECK_VEC3(place_of_selected(&r), 2, 2, 0, 1e-2);
  CHECK_STR(names_below(&r, item_of(TREES)), "Oak Elm Empty");
  ses_view_set_snap(r.ses, 1);
  pixel = SPFX_VEC2(475, 249);
  CHECK(ses_create(r.ses, "empty", (ses_item){0}, &pixel));
  CHECK_VEC3(place_of_selected(&r), 2, 2, 0, 1e-4);
  // In 3D, on the ground.
  ses_view_set_snap(r.ses, 0);
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  pixel = SPFX_VEC2(300, 500);
  for (int above = 0; above < 2; above++) { // From the height of the ground there is none under the pointer.
    look_from(&r, SPFX_VEC3(5, above ? 4 : 0, 9), -25, 30);
    CHECK(ses_create(r.ses, "empty", (ses_item){0}, &pixel));
    spfx_vec3 place = place_of_selected(&r);
    if (above) CHECK_NEAR(place.y, 0, 1e-6);
    CHECK(ses_view_to_pixel(r.ses, place, &seen));
    CHECK_NEAR(seen.x, 300, 0.5);
    CHECK_NEAR(seen.y, 500, 0.5);
  }
  rig_end(&r);
}

// ---- Renaming ----

TEST(renames_in_one_step) {
  rig r;
  rig_start(&r, "rename");
  char *before = scene_text(&r);
  CHECK(ses_rename(r.ses, item_of(FOX), "  Red \"Fox\"\t"));
  CHECK_STR(name_of(&r, item_of(FOX)), "Red \"Fox\"");
  CHECK_UNDO(&r, before, "Rename Fox");
  CHECK(!ses_rename(r.ses, item_of(FOX), "   "));
  CHECK(!ses_rename(r.ses, item_of(FOX), NULL));
  CHECK(!ses_rename(r.ses, item_of(SECOND), "Nobody"));
  CHECK(!ses_rename(r.ses, item_of(FOX), "Fox/Tail"));
  CHECK_INT(problems_with(&r, "slash", NULL), 1);
  CHECK_STR(name_of(&r, item_of(FOX)), "Red \"Fox\"");
  free(before);
  rig_end(&r);
}

// ---- Moving in the outline ----

TEST(moves_things_without_moving_them_in_the_world) {
  rig r;
  rig_start(&r, "move");
  char *before = scene_text(&r);
  // Into the group, between the two.
  CHECK(ses_move_item(r.ses, item_of(FOX), item_of(TREES), item_of(OAK)));
  CHECK_STR(names_below(&r, item_of(TREES)), "Oak Fox Elm");
  CHECK_VEC3(world_of(&r, FOX), 0, 0, 0, 1e-3);
  spfx_transform t = *spfx_transform_get(r.ses->edit, ses_entity(r.ses, item_of(FOX)));
  CHECK_VEC3(t.scale, 0.5, 0.5, 1, 1e-3);
  CHECK_VEC3(t.rotation, 0, 0, -90, 0.01);
  CHECK_UNDO(&r, before, "Move Fox into Trees");
  CHECK(ses_undo(r.ses));
  // Out of it.
  CHECK(ses_move_item(r.ses, item_of(OAK), (ses_item){0}, (ses_item){.id = SPFX_DOC_FIRST}));
  CHECK_STR(top(&r), "Oak Fox Trees Sun Camera");
  CHECK_VEC3(world_of(&r, OAK), 5, 2, 0, 1e-3);
  CHECK_UNDO(&r, before, "Move Oak out of Trees");
  CHECK(ses_undo(r.ses));
  // Within the same parent nothing but the order changes.
  CHECK(ses_move_item(r.ses, item_of(FOX), (ses_item){0}, item_of(SUN)));
  CHECK_STR(top(&r), "Trees Sun Fox Camera");
  CHECK_UNDO(&r, before, "Reorder Fox");
  CHECK(ses_undo(r.ses));
  CHECK(ses_move_item(r.ses, item_of(OAK), item_of(TREES), (ses_item){0}));
  CHECK_STR(names_below(&r, item_of(TREES)), "Elm Oak");
  free(before);
  rig_end(&r);
}

TEST(refuses_moves_that_make_no_sense) {
  rig r;
  rig_start(&r, "move-bad");
  char *before = scene_text(&r);
  CHECK(!ses_move_item(r.ses, item_of(TREES), item_of(OAK), (ses_item){0})); // Into its own child.
  CHECK(!ses_move_item(r.ses, item_of(FOX), item_of(FOX), (ses_item){0}));
  CHECK(!ses_move_item(r.ses, item_of(SECOND), item_of(TREES), (ses_item){0}));
  CHECK(!ses_move_item(r.ses, item_of(FOX), item_of(SECOND), (ses_item){0}));
  CHECK(!ses_move_item(r.ses, item_of(FOX), item_of(TREES), item_of(SUN))); // Not in that group.
  CHECK(!ses_move_item(r.ses, item_of(FOX), (ses_item){0}, item_of(FOX)));
  spfx_property p;
  select_only(&r, TREES);
  CHECK(property_of(&r, "transform.scale", &p));
  CHECK(ses_property_set(r.ses, &p, &(spfx_vec3){0, 0, 0}, SES_EDIT_DONE));
  char *flat = scene_text(&r);
  CHECK(!ses_move_item(r.ses, item_of(FOX), item_of(TREES), (ses_item){0}));
  CHECK_INT(problems_with(&r, "scaled to nothing", NULL), 1);
  char *after = scene_text(&r);
  CHECK_STR(after, flat);
  free(after);
  CHECK(ses_undo(r.ses));
  after = scene_text(&r);
  CHECK_STR(after, before);
  free(after);
  free(flat);
  free(before);
  rig_end(&r);
}

// ---- Deleting and duplicating ----

TEST(deletes_what_is_selected_with_all_below_it) {
  rig r;
  rig_start(&r, "delete");
  char *before = scene_text(&r);
  CHECK(!ses_delete_selection(r.ses));
  select_only(&r, FOX);
  CHECK(ses_delete_selection(r.ses));
  CHECK_STR(only_selected(&r), "(none)");
  CHECK_UNDO(&r, before, "Delete Fox");
  CHECK(ses_undo(r.ses));
  CHECK_STR(only_selected(&r), "Fox"); // What comes back is selected.
  select_only(&r, OAK);
  select_also(&r, TREES);
  select_also(&r, FOX);
  CHECK(ses_delete_selection(r.ses));
  CHECK_STR(top(&r), "Sun Camera");
  CHECK_UNDO(&r, before, "Delete 2 things"); // Oak went with its group.
  CHECK(ses_undo(r.ses));
  CHECK_STR(top(&r), "Fox Trees Sun Camera");
  CHECK_INT(ses_selection(r.ses, NULL, 0), 2);
  CHECK(ses_selected(r.ses, item_of(TREES)) && !ses_selected(r.ses, item_of(OAK)));
  free(before);
  rig_end(&r);
}

TEST(duplicates_next_to_the_original) {
  rig r;
  rig_start(&r, "duplicate");
  char *before = scene_text(&r);
  CHECK(!ses_duplicate_selection(r.ses));
  select_only(&r, TREES);
  CHECK(ses_duplicate_selection(r.ses));
  CHECK_STR(only_selected(&r), "Trees 2");
  CHECK_STR(top(&r), "Fox Trees Trees 2 Sun Camera");
  ses_item copy;
  ses_selection(r.ses, &copy, 1);
  CHECK_STR(names_below(&r, copy), "Oak Elm");
  CHECK_UNDO(&r, before, "Duplicate Trees");
  CHECK(ses_duplicate_selection(r.ses));
  CHECK_STR(only_selected(&r), "Trees 3");
  CHECK(ses_undo(r.ses));
  CHECK(ses_undo(r.ses));
  select_only(&r, FOX);
  select_also(&r, OAK);
  CHECK(ses_duplicate_selection(r.ses));
  CHECK_INT(ses_selection(r.ses, NULL, 0), 2);
  CHECK_STR(names_below(&r, item_of(TREES)), "Oak Oak 2 Elm");
  CHECK_UNDO(&r, before, "Duplicate 2 things");
  free(before);
  rig_end(&r);
}

TEST(copies_point_at_each_other_and_not_at_the_originals) {
  rig r;
  rig_start_with(&r, "duplicate-refs",
                 "\n[entity." TREES "]\nname = \"Door\"\nscript.walker.source = \"@" WALKER
                 " scripts/walker.luau\"\nscript.walker.near = \"#" OAK " Bell\"\nscript.walker.far = \"#" FOX
                 " Fox\"\n"
                 "\n[entity." OAK "]\nname = \"Bell\"\nparent = \"" TREES "\"\n"
                 "\n[entity." FOX "]\nname = \"Fox\"\n");
  select_only(&r, TREES);
  CHECK(ses_duplicate_selection(r.ses));
  ses_item door = {0};
  ses_row bell = {0};
  CHECK_INT(ses_selection(r.ses, &door, 1), 1);
  CHECK_INT(ses_children(r.ses, door, &bell, 1), 1);
  CHECK(bell.item.id.value != id_of(OAK).value);
  spfx_ref ref = {0};
  CHECK(spfx_doc_get_ref(r.ses->store, ses_at(r.ses, door.id), "script.walker.near", &ref));
  CHECK_INT(ref.object[0].value, bell.item.id.value);
  CHECK(spfx_doc_get_ref(r.ses->store, ses_at(r.ses, door.id), "script.walker.far", &ref));
  CHECK_INT(ref.object[0].value, id_of(FOX).value);
  rig_end(&r);
}

// ---- Files ----

TEST(saves_and_knows_when_to) {
  rig r;
  rig_start(&r, "save");
  CHECK(ses_rename(r.ses, item_of(FOX), "Vixen"));
  CHECK(ses_unsaved(r.ses));
  CHECK(ses_undo(r.ses));
  CHECK(!ses_unsaved(r.ses));
  CHECK(ses_redo(r.ses));
  CHECK(ses_unsaved(r.ses));
  CHECK(ses_save(r.ses));
  CHECK(!ses_unsaved(r.ses));
  char *text = rig_read(&r, "scenes/one.scene.toml");
  CHECK(text && strstr(text, "name = \"Vixen\"") && strstr(text, "# The big one"));
  free(text);
  CHECK(ses_undo(r.ses)); // History goes past a save.
  CHECK(ses_unsaved(r.ses));
  // A drag in progress is finished by saving, not lost and not left half done.
  press(&r, 400, 300);
  move(&r, 432, 300);
  CHECK(ses_save(r.ses));
  CHECK_VEC3(local_of(&r, FOX), 1, 0, 0, 1e-4);
  CHECK_STR(ses_undo_label(r.ses), "Move Fox");
  rig_close(&r);
  rig_open(&r);
  rig_ready(&r);
  CHECK_VEC3(local_of(&r, FOX), 1, 0, 0, 1e-4);
  CHECK_STR(name_of(&r, item_of(FOX)), "Fox");
  rig_end(&r);
}

static bool wait_until_named(rig *r, const char *object, const char *name) {
  for (int i = 0; i < 1000; i++) {
    ses_update(r->ses, 0.01f);
    if (!strcmp(name_of(r, item_of(object)), name)) return true;
    SDL_Delay(5);
  }
  return false;
}

static void replace_in_scene(rig *r, const char *from, const char *to) {
  char *text = rig_read(r, "scenes/one.scene.toml");
  char *at = text ? strstr(text, from) : NULL;
  CHECK(at != NULL);
  if (at) {
    size_t size = strlen(text) + strlen(to) + 1;
    char *out = calloc(1, size);
    snprintf(out, size, "%.*s%s%s", (int)(at - text), text, to, at + strlen(from));
    rig_write(r, "scenes/one.scene.toml", out);
    free(out);
  }
  free(text);
}

TEST(takes_in_changes_from_outside_even_during_a_drag) {
  rig r;
  rig_start(&r, "outside");
  press(&r, 400, 300);
  move(&r, 432, 300);
  replace_in_scene(&r, "name = \"Elm\"", "name = \"Beech\"");
  for (int i = 0; i < 100; i++) {
    ses_update(r.ses, 0.01f);
    SDL_Delay(5);
  }
  CHECK_STR(name_of(&r, item_of(ELM)), "Elm"); // The project waits until nobody holds anything.
  move(&r, 464, 300);
  CHECK_VEC3(world_of(&r, FOX), 2, 0, 0, 1e-4);
  release(&r, 464, 300);
  CHECK(wait_until_named(&r, ELM, "Beech"));
  CHECK_VEC3(world_of(&r, FOX), 2, 0, 0, 1e-4);
  CHECK_FRESH(&r, "a change during a drag");
  CHECK_STR(ses_undo_label(r.ses), "Move Fox");
  CHECK(ses_undo(r.ses));
  CHECK_VEC3(world_of(&r, FOX), 0, 0, 0, 1e-4);
  CHECK_STR(name_of(&r, item_of(ELM)), "Beech"); // Undo is about what the person did here.
  rig_end(&r);
}

TEST(a_dragged_thing_can_vanish) {
  rig r;
  rig_start(&r, "vanish");
  press(&r, 560, 236);
  move(&r, 592, 236);
  CHECK_INT(r.ses->held.hold, SES_HOLD_MOVE);
  char *text = rig_read(&r, "scenes/one.scene.toml");
  char *from = strstr(text, "[entity." OAK "]"), *to = strstr(text, "[entity." ELM "]");
  CHECK(from && to);
  if (from && to) memmove(from, to, strlen(to) + 1);
  rig_write(&r, "scenes/one.scene.toml", text);
  free(text);
  for (int i = 0; i < 100; i++) {
    ses_update(r.ses, 0.01f);
    move(&r, 592 + (float)(i % 5), 236);
    SDL_Delay(5);
  }
  release(&r, 592, 236);
  CHECK_INT(r.ses->held.hold, SES_HOLD_NONE);
  CHECK_FRESH(&r, "a dragged thing went away");
  CHECK(ses_rename(r.ses, item_of(FOX), "Vixen")); // Everything else goes on.
  rig_end(&r);
}

TEST(the_scene_file_can_go_away) {
  rig r;
  rig_start(&r, "gone");
  rig_remove(&r, "scenes/one.scene.toml");
  for (int i = 0; i < 1000 && ses_scene(r.ses).value; i++) {
    ses_update(r.ses, 0.01f);
    SDL_Delay(5);
  }
  CHECK_INT(ses_scene(r.ses).value, 0);
  CHECK_INT(problems_with(&r, "The scene one is gone.", NULL), 1);
  CHECK(ses_open_scene(r.ses, id_of(SECOND)));
  rig_end(&r);
}

TEST(undo_and_redo_are_about_the_scene_that_is_open) {
  rig r;
  rig_start(&r, "undo-scenes");
  select_only(&r, FOX);
  CHECK(ses_delete_selection(r.ses));
  CHECK(ses_open_scene(r.ses, id_of(SECOND))); // Before saving.
  CHECK(ses_undo_label(r.ses) == NULL);
  CHECK(!ses_undo(r.ses));
  CHECK(ses_save(r.ses)); // And after it.
  CHECK(ses_undo_label(r.ses) == NULL);
  CHECK(!ses_undo(r.ses));
  CHECK(!ses_unsaved(r.ses));
  CHECK(ses_rename(r.ses, item_of(FOX), "Squire"));
  CHECK_STR(ses_undo_label(r.ses), "Rename Knight");
  CHECK(ses_undo(r.ses));
  CHECK(ses_undo_label(r.ses) == NULL); // Not the step of the other scene.
  CHECK(!ses_undo(r.ses));
  CHECK_STR(ses_redo_label(r.ses), "Rename Knight");
  CHECK(ses_open_scene(r.ses, id_of(SCENE)));
  CHECK(ses_redo_label(r.ses) == NULL);
  CHECK(!ses_redo(r.ses));
  CHECK_STR(top(&r), "Trees Sun Camera");
  CHECK_STR(ses_undo_label(r.ses), "Delete Fox");
  CHECK(ses_undo(r.ses));
  CHECK_STR(top(&r), "Fox Trees Sun Camera");
  CHECK(ses_open_scene(r.ses, id_of(SECOND)));
  CHECK_STR(ses_redo_label(r.ses), "Rename Knight");
  CHECK(ses_redo(r.ses));
  CHECK_STR(top(&r), "Squire");
  rig_end(&r);
}
