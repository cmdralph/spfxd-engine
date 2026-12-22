// Opening a project the way programs do: with the engine's schema, its importers and its scripts.
#include "fixture.h"

#include <spfx/cooked.h>
#include <spfx/reflect.h>
#include <spfx/tools/script.h>
#include <spfx/world.h>

#define SCRIPT_ID "5th82f7ag3bc"
#define SHEET_ID  "5s9vfeb62khg"

static const char SCENE[] =
    "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\n\n[entity.25b9ee0zbgj0]\nname = \"Fox\"\n"
    "script.fox.source = \"@" SCRIPT_ID " scripts/fox.luau\"\nscript.fox.speed = 7.5\n";

static const char *fox(const char *fields) {
  static char text[512];
  snprintf(text, sizeof(text),
           "-- spfx:id " SCRIPT_ID "\n--!strict\nlocal fields = spfx.fields({ %s })\n"
           "return { fields = fields }\n",
           fields);
  return text;
}

static void start(fixture *f, const char *name) {
  fixture_empty(f, name);
  put(f, "project.toml",
      "spfx = \"project 1\"\nid = \"" PROJECT_ID "\"\nname = \"Test\"\n"
      "start_scene = \"@" SCENE_ID " scenes/one.scene.toml\"\n");
  put(f, "scenes/one.scene.toml", SCENE);
  put(f, "scripts/fox.luau", fox("speed = 6"));
  f->project =
      spfx_project_open(&(spfx_project_desc){.root = f->root, .user_dir = f->user, .diag = fixture_sink(f)});
  CHECK(f->project != NULL);
}

// How many fields a script or sheet declares, and whether it is known at all: 0 if not.
static size_t declared_by(const fixture *f, const char *id) {
  const spfx_script_declaration *d = spfx_script_declared(spfx_project_script_env(f->project), id_of(id));
  return d ? d->field_count : 0;
}

static size_t declared(const fixture *f) {
  return declared_by(f, SCRIPT_ID);
}

static double field_in(const spfx_world *world, const char *id, const char *field) {
  const spfx_registry *registry = spfx_world_registry(world);
  char name[32];
  snprintf(name, sizeof(name), "script:%s", id);
  spfx_type type = spfx_registry_find(registry, name);
  const spfx_type_info *info = spfx_registry_type(registry, type);
  const uint8_t *bytes = info ? spfx_get(world, spfx_find(world, (spfx_entity){0}, "Fox"), type) : NULL;
  double value = -1;
  for (uint32_t i = 0; bytes && i < info->field_count; i++)
    if (!strcmp(info->fields[i].name, field)) memcpy(&value, bytes + info->fields[i].offset, sizeof(value));
  return value;
}

static double field_of(const spfx_world *world, const char *field) {
  return field_in(world, SCRIPT_ID, field);
}

// What a field of the fox's script holds in the cooked scene, as a game loads it. -1 if it isn't there.
static double cooked(fixture *f, const char *field) {
  const spfx_asset_source *source = spfx_project_source(f->project);
  const void *blob = NULL;
  size_t size = 0;
  spfx_load_state state = SPFX_LOAD_PENDING;
  for (int i = 0; i < 1000 && state == SPFX_LOAD_PENDING; i++) {
    spfx_project_update(f->project);
    state = source->get(source->user, id_of(SCENE_ID), &blob, &size);
  }
  CHECK_INT(state, SPFX_LOAD_READY);
  if (state != SPFX_LOAD_READY) return -1;
  spfx_blob_header head;
  memcpy(&head, blob, sizeof(head));
  size_t at = (sizeof(head) + (size_t)head.dep_count * sizeof(spfx_id) + 15) / 16 * 16;
  spfx_world *world = spfx_world_create(&(spfx_world_desc){.diag = fixture_sink(f)});
  spfx_registry *registry = spfx_world_registry(world);
  spfx_script_declare_type(spfx_project_script_env(f->project), id_of(SCRIPT_ID), registry);
  if (declared_by(f, SHEET_ID))
    spfx_script_declare_type(spfx_project_script_env(f->project), id_of(SHEET_ID), registry);
  spfx_prefab *prefab = spfx_prefab_load(
      registry, (spfx_bytes){(const uint8_t *)blob + at, head.payload_size}, fixture_sink(f));
  if (prefab) spfx_instantiate(world, prefab, NULL);
  double value = field_of(world, field);
  spfx_prefab_destroy(prefab);
  spfx_world_destroy(world);
  return value;
}

TEST(open_brings_the_engine_and_its_scripts) {
  fixture f;
  start(&f, "open");
  CHECK_INT(declared(&f), 1);
  CHECK(cooked(&f, "speed") == 7.5);
  CHECK_STR(f.said, "");
  fixture_end(&f);
}

TEST(open_scripts_follow_the_files) {
  fixture f;
  start(&f, "open-outside");
  spfx_world *world = spfx_world_create(NULL);
  CHECK(spfx_project_link(f.project, id_of(SCENE_ID), world));
  CHECK(field_of(world, "speed") == 7.5);
  CHECK(cooked(&f, "speed") == 7.5);

  put(&f, "scripts/fox.luau", fox("speed = 6, jump = 2.5"));
  look_again(&f);
  CHECK_INT(declared(&f), 2);
  CHECK(field_of(world, "speed") == 7.5);
  CHECK(field_of(world, "jump") == 2.5);
  CHECK(cooked(&f, "jump") == 2.5);

  move(&f, "scripts/fox.luau", "scripts/animals/fox.luau");
  look_again(&f);
  CHECK_INT(declared(&f), 2);
  CHECK(cooked(&f, "jump") == 2.5);
  CHECK_STR(f.said, "");

  drop(&f, "scripts/animals/fox.luau");
  look_again(&f);
  CHECK_INT(declared(&f), 0);

  spfx_project_unlink(f.project, world);
  spfx_world_destroy(world);
  fixture_end(&f);
}

TEST(open_a_scene_says_only_what_its_script_does_not) {
  fixture f;
  start(&f, "open-broken");
  put(&f, "scripts/fox.luau", "-- spfx:id " SCRIPT_ID "\nreturn {\n");
  look_again(&f);
  f.said[0] = 0;
  CHECK(cooked(&f, "speed") == -1);
  CHECK_STR(f.said, ""); // The script's own cook says it, with the line.
  const spfx_asset_source *source = spfx_project_source(f.project);
  const void *blob;
  size_t size;
  spfx_load_state state = SPFX_LOAD_PENDING;
  for (int i = 0; i < 10000 && state == SPFX_LOAD_PENDING; i++) {
    spfx_project_update(f.project);
    state = source->get(source->user, id_of(SCRIPT_ID), &blob, &size);
    if (state == SPFX_LOAD_PENDING) SDL_Delay(1);
  }
  CHECK_INT(state, SPFX_LOAD_FAILED);
  CHECK_STR(f.said, " script.syntax ");

  // Of a script that isn't there, nobody else could say which object wants it.
  drop(&f, "scripts/fox.luau");
  look_again(&f);
  f.said[0] = 0;
  CHECK(cooked(&f, "speed") == -1);
  CHECK(said(&f, "import.scene-script"));
  fixture_end(&f);
}

TEST(open_scripts_follow_unsaved_edits) {
  fixture f;
  start(&f, "open-edits");
  spfx_store *store = spfx_project_store(f.project);
  spfx_at script = {.doc = spfx_project_find(f.project, "scripts/fox.luau")};
  CHECK(script.doc.value == id_of(SCRIPT_ID).value);
  CHECK(spfx_doc_set_string(store, script, "text", fox("speed = 6, jump = 3.5")));
  spfx_project_update(f.project);
  CHECK_INT(declared(&f), 2);
  CHECK(cooked(&f, "jump") == 3.5);
  CHECK(spfx_doc_undo(store, (spfx_id){0}));
  spfx_project_update(f.project);
  CHECK_INT(declared(&f), 1);
  fixture_end(&f);
}

static const char *height_sheet(const char *height, const char *more) {
  static char text[1024];
  snprintf(text, sizeof(text),
           "spfx = \"sheet 1\"\nid = \"" SHEET_ID "\"\n\n"
           "[variable.000000000v01] # height\nname = \"height\"\nvalue = %s\n%s",
           height, more);
  return text;
}

// The scene with a sheet beside the script. The sheet reads a field of the script.
static void start_with_sheet(fixture *f, const char *name) {
  fixture_empty(f, name);
  put(f, "project.toml",
      "spfx = \"project 1\"\nid = \"" PROJECT_ID "\"\nname = \"Test\"\n"
      "start_scene = \"@" SCENE_ID " scenes/one.scene.toml\"\n");
  char scene[1024];
  snprintf(scene, sizeof(scene), "%s%s", SCENE,
           "script.lift.source = \"@" SHEET_ID " sheets/lift.sheet.toml\"\nscript.lift.height = 7.0\n");
  put(f, "scenes/one.scene.toml", scene);
  put(f, "scripts/fox.luau", fox("speed = 6"));
  put(f, "sheets/lift.sheet.toml", height_sheet("2", ""));
  f->project =
      spfx_project_open(&(spfx_project_desc){.root = f->root, .user_dir = f->user, .diag = fixture_sink(f)});
  CHECK(f->project != NULL);
}

TEST(open_brings_event_sheets) {
  fixture f;
  start_with_sheet(&f, "open-sheet");
  CHECK_INT(declared_by(&f, SHEET_ID), 1);
  CHECK(cooked(&f, "speed") == 7.5);
  spfx_world *world = spfx_world_create(NULL);
  CHECK(spfx_project_link(f.project, id_of(SCENE_ID), world));
  CHECK(field_in(world, SHEET_ID, "height") == 7);

  // Edited by another program, then in the editor.
  static const char MORE[] = "\n[variable.000000000v02] # pause\nname = \"pause\"\nvalue = 1.5\n";
  put(&f, "sheets/lift.sheet.toml", height_sheet("2", MORE));
  look_again(&f);
  CHECK_INT(declared_by(&f, SHEET_ID), 2);
  CHECK(field_in(world, SHEET_ID, "height") == 7);
  CHECK(field_in(world, SHEET_ID, "pause") == 1.5);

  spfx_store *store = spfx_project_store(f.project);
  spfx_at pause = {.doc = id_of(SHEET_ID), .object = id_of("000000000v02")};
  CHECK(spfx_doc_set_float(store, pause, "value", 2.5f));
  spfx_project_update(f.project);
  CHECK(field_in(world, SHEET_ID, "pause") == 2.5);
  CHECK(spfx_doc_undo(store, (spfx_id){0}));
  spfx_project_update(f.project);
  CHECK(field_in(world, SHEET_ID, "pause") == 1.5);
  CHECK_STR(f.said, "");

  drop(&f, "sheets/lift.sheet.toml");
  look_again(&f);
  CHECK_INT(declared_by(&f, SHEET_ID), 0);
  CHECK_INT(declared(&f), 1);

  spfx_project_unlink(f.project, world);
  spfx_world_destroy(world);
  fixture_end(&f);
}

TEST(open_goes_on_when_a_sheet_is_damaged) {
  fixture f;
  start_with_sheet(&f, "open-sheet-damaged");
  put(&f, "sheets/lift.sheet.toml", "spfx = \"sheet 1\"\nid = \"" SHEET_ID "\"\n[variable");
  look_again(&f);
  CHECK(f.said[0]); // Something named the file.
  CHECK_INT(declared(&f), 1);
  put(&f, "sheets/lift.sheet.toml", height_sheet("3", ""));
  look_again(&f);
  f.said[0] = 0;
  CHECK_INT(declared_by(&f, SHEET_ID), 1);
  CHECK(cooked(&f, "speed") == 7.5);
  CHECK_STR(f.said, "");
  fixture_end(&f);
}

TEST(open_refuses_a_folder_without_a_project) {
  fixture f;
  fixture_empty(&f, "open-none");
  CHECK(
      !spfx_project_open(&(spfx_project_desc){.root = f.root, .user_dir = f.user, .diag = fixture_sink(&f)}));
  CHECK(f.said[0]);
  fixture_end(&f);
}

static void rename_game(spfx_store *store, spfx_at settings, const char *name) {
  CHECK(spfx_doc_begin(store, "Rename"));
  CHECK(spfx_doc_set_string(store, settings, "name", name));
  spfx_doc_merge_key(store, "name");
  CHECK(spfx_doc_commit(store));
}

TEST(open_joins_quick_steps_into_one_undo) {
  fixture f;
  start(&f, "open-steps");
  spfx_store *store = spfx_project_store(f.project);
  spfx_at settings = {.doc = spfx_project_find(f.project, "project.toml")};
  char before[64] = "", after[64] = "";
  CHECK(spfx_doc_get_string(store, settings, "name", before, sizeof(before)));
  // Steps join when less than 500 ms lie between them, so a machine that stalls for longer gets another try.
  for (;;) {
    Uint64 began = SDL_GetTicks();
    rename_game(store, settings, "F");
    rename_game(store, settings, "Fo");
    rename_game(store, settings, "Fox");
    if (SDL_GetTicks() - began < 500) break;
    while (spfx_doc_undo(store, (spfx_id){0})) continue;
  }
  CHECK(spfx_doc_undo(store, (spfx_id){0}));
  CHECK(spfx_doc_get_string(store, settings, "name", after, sizeof(after)));
  CHECK_STR(after, before);
  fixture_end(&f);
}
