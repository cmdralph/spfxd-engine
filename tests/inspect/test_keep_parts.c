// Keeping a model that was changed while the game runs. Components hold the ID of a part of a file, and
// scenes name the file and the part.
#include "support.h"

#include <spfx/cooked.h>
#include <spfx/mesh.h>
#include <spfx/tools/document.h>

#include <SDL3/SDL.h>

#define SCENE_ID "2f5kznwj47ta"
#define WELL     "7f9g1h3j5k6m"
#define OLD      "5s7t9v1w3x4y"
#define WELL_GLB "4w8s6d9e4h2r"
#define GATE_GLB "2g9e4b7c2f0p"

typedef struct game {
  char folder[900], root[1024], user[1024];
  spfx_project *project;
  spfx_inspector *inspector;
  spfx_world *world;
} game;

static void copy_model(const game *g, const char *name) {
  char from[256], to[1200];
  snprintf(from, sizeof(from), "examples/lantern/models/%s", name);
  snprintf(to, sizeof(to), "%s/models/%s", g->root, name);
  CHECK(SDL_CopyFile(from, to));
}

static void open_project(game *g) {
  g->project = spfx_project_open(&(spfx_project_desc){.root = g->root, .user_dir = g->user});
  CHECK(g->project != NULL);
  g->inspector = spfx_inspector_create(&(spfx_inspector_desc){.project = g->project});
}

static void close_project(game *g) {
  spfx_inspector_destroy(g->inspector);
  spfx_world_destroy(g->world);
  spfx_project_close(g->project);
}

// What an asset holds, as a running game gets them.
static spfx_bytes loaded(game *g, spfx_id id) {
  const spfx_asset_source *source = spfx_project_source(g->project);
  const void *blob = NULL;
  size_t size = 0;
  spfx_load_state state;
  Uint64 end = SDL_GetTicks() + 20000;
  while ((state = source->get(source->user, id, &blob, &size)) == SPFX_LOAD_PENDING && SDL_GetTicks() < end) {
    spfx_project_update(g->project);
    SDL_Delay(1);
  }
  CHECK_INT(state, SPFX_LOAD_READY);
  spfx_blob_header head = {0};
  if (size >= sizeof(head)) memcpy(&head, blob, sizeof(head));
  CHECK(head.magic == SPFX_BLOB_MAGIC && head.payload_size <= size);
  return (spfx_bytes){(const char *)blob + size - head.payload_size, head.payload_size};
}

static void play(game *g) {
  g->world = spfx_world_create(&(spfx_world_desc){0});
  spfx_prefab *scene = spfx_prefab_load(spfx_world_registry(g->world), loaded(g, spfx_id_parse(SCENE_ID)),
                                        (spfx_diag_sink){0});
  CHECK(scene && spfx_instantiate(g->world, scene, NULL).id);
  spfx_prefab_destroy(scene);
}

static spfx_entity thing(const game *g, const char *object) {
  return spfx_find_stable(g->world, spfx_id_derive(spfx_id_parse(SCENE_ID), spfx_id_parse(object)));
}

static void change(game *g, const char *key, const void *value) {
  spfx_property list[64];
  size_t count = spfx_inspect(g->inspector, g->world, thing(g, WELL), list, 64);
  for (size_t i = 0; i < count && i < 64; i++)
    if (!strcmp(list[i].key, key)) {
      CHECK(spfx_tune(g->inspector, g->world, thing(g, WELL), &list[i], value));
      return;
    }
  test_fail(__FILE__, __LINE__, "there's no property \"%s\"", key);
}

static const char *written(const game *g, const char *key) {
  spfx_at at = {spfx_id_parse(SCENE_ID), spfx_id_parse(WELL)};
  const char *text = spfx_doc_get(spfx_project_store(g->project), at, key);
  return text ? text : "";
}

TEST(a_kept_model_is_written_as_the_scene_writes_it) {
  game g = {0};
  fixture_folders(g.folder, g.root, g.user);
  fixture_write(g.root, "project.toml",
                "spfx = \"project 1\"\nid = \"59s346q3d25v\"\nname = \"Test\"\n"
                "start_scene = \"@" SCENE_ID " " SCENE_PATH "\"\n");
  fixture_write(g.root, SCENE_PATH,
                "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\n\n"
                "[entity." WELL "]\nname = \"Well\"\n"
                "mesh.mesh = \"@" WELL_GLB ":mesh/well models/well.glb\"\n\n"
                "[entity." OLD "]\nname = \"Old\"\n"
                "mesh.mesh = \"@" WELL_GLB ":mesh/bucket models/well.glb\"\n");
  fixture_write(g.root, "models/note.txt", "Copied from the sample.\n");
  copy_model(&g, "well.glb");
  copy_model(&g, "well.glb.meta.toml");
  copy_model(&g, "gate.glb");
  copy_model(&g, "gate.glb.meta.toml");
  open_project(&g);
  play(&g);
  spfx_id well = spfx_id_derive_name(spfx_id_parse(WELL_GLB), "mesh/well");
  spfx_id gate = spfx_id_derive_name(spfx_id_parse(GATE_GLB), "mesh/gate");
  spfx_id iron = spfx_id_derive_name(spfx_id_parse(GATE_GLB), "material/iron");
  CHECK(spfx_mesh_get(g.world, thing(&g, WELL))->mesh.id.value == well.value);
  loaded(&g, spfx_id_parse(GATE_GLB)); // As it is once the game shows it.
  loaded(&g, well);

  change(&g, "mesh.mesh", &gate);
  spfx_id materials[8] = {{0}, iron};
  change(&g, "mesh.materials", materials);
  CHECK(spfx_tune_keep(g.inspector, SPFX_TUNED_ALL));
  CHECK_STR(written(&g, "mesh.mesh"), "\"@" GATE_GLB ":mesh/gate models/gate.glb\"");
  CHECK_STR(written(&g, "mesh.materials"), "[\"\", \"@" GATE_GLB ":material/iron models/gate.glb\"]");
  // The file as a whole is another thing than its only part.
  change(&g, "mesh.mesh", &(spfx_id){spfx_id_parse(WELL_GLB).value});
  CHECK(spfx_tune_keep(g.inspector, SPFX_TUNED_ALL));
  CHECK_STR(written(&g, "mesh.mesh"), "\"@" WELL_GLB " models/well.glb\"");
  CHECK(spfx_doc_undo(spfx_project_store(g.project), (spfx_id){0}));

  // What nobody could find again isn't written.
  spfx_tuned tuned;
  spfx_id bucket = spfx_id_derive_name(spfx_id_parse(WELL_GLB), "mesh/bucket");
  change(&g, "mesh.mesh", &bucket);
  CHECK_INT(spfx_tune_list(g.inspector, &tuned, 1), 1);
  CHECK_STR(tuned.cannot_keep ? tuned.cannot_keep : "", "It points at a part that its file doesn't have.");
  CHECK(!spfx_tune_keep(g.inspector, SPFX_TUNED_ALL));
  spfx_tune_discard(g.inspector, g.world, SPFX_TUNED_ALL);
  change(&g, "mesh.mesh", &(spfx_id){0x1234});
  CHECK_INT(spfx_tune_list(g.inspector, &tuned, 1), 1);
  CHECK_STR(tuned.cannot_keep ? tuned.cannot_keep : "", "It points at a file that isn't in the project.");
  CHECK_STR(written(&g, "mesh.mesh"), "\"@" GATE_GLB ":mesh/gate models/gate.glb\"");

  // Opened again, the scene has the new model.
  CHECK(spfx_project_save(g.project));
  close_project(&g);
  open_project(&g);
  play(&g);
  const spfx_mesh *mesh = spfx_mesh_get(g.world, thing(&g, WELL));
  CHECK(mesh->mesh.id.value == gate.value);
  CHECK(!mesh->materials[0].id.value && mesh->materials[1].id.value == iron.value);
  close_project(&g);
  fixture_remove(g.folder);
}
