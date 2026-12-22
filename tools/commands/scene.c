// Scenes made from nothing: the one a new project starts with, and scene.new.
#include "commands/cmd.h"
#include "os/os.h"
#include "project/project.h"

#define SCENE_SUFFIX ".scene.toml"

bool cmd_fill_scene(spfx_store *store, spfx_id scene, bool starter) {
  // What each holds is the design's choice: docs/design/first-scene.md. All else stays at the components'
  // own defaults. The camera comes first, as every scene has it.
  static const struct {
    const char *name, *component, *key[3], *value[3];
  } START[] = {
      {"Camera",
       "camera",
       {"transform.position", "camera.projection", "camera.background"},
       {"[0.0, 0.0, 10.0]", "\"orthographic\"", "\"#3E4A61\""}},
      {"Ground",
       "sprite",
       {"transform.position", "sprite.size", "sprite.color"},
       {"[0.0, -4.0, 0.0]", "[100.0, 4.0]", "\"#5F7186\""}},
      {"Square",
       "sprite",
       {"transform.position", "sprite.size", "sprite.color"},
       {"[0.0, -1.0, 0.0]", "[2.0, 2.0]", "\"#F2A65A\""}},
  };
  spfx_id after = {0};
  for (int i = 0; i < (starter ? BAS_COUNT(START) : 1); i++) {
    spfx_at at = spfx_doc_add(store, (spfx_at){scene, {0}}, "entity", after);
    if (!at.object.value || !spfx_doc_set_string(store, at, "name", START[i].name) ||
        !spfx_doc_add_component(store, at, START[i].component))
      return false;
    for (int k = 0; k < 3; k++)
      if (!spfx_doc_set(store, at, START[i].key[k], START[i].value[k])) return false;
    after = at.object;
  }
  return true;
}

// Whether a document or a file of the project already has the path.
static bool taken(spfx_call *call, const char *path) {
  spfx_project *project = spfx_call_project(call);
  if (project && spfx_project_find(project, path).value) return true;
  // A document made but not saved yet is no file.
  size_t count = spfx_store_documents(call->store, NULL, 0);
  spfx_id *documents = BAS_ARENA_ARRAY(&call->arena, spfx_id, count);
  spfx_store_documents(call->store, documents, count);
  for (size_t i = 0; i < count; i++) {
    const char *other = spfx_store_path(call->store, documents[i]);
    if (other && tls_path_compare_folded(other, path) == 0) return true;
  }
  return false;
}

static bool run_scene_new(spfx_call *call) {
  const char *given = spfx_call_string(call, "path");
  char *path = bas_arena_strdup(&call->arena, bas_str(given));
  for (char *c = path; *c; c++)
    if (*c == '\\') *c = '/';
  char normal[TLS_PATH_MAX + 1];
  const char *why = tls_path_normalise(bas_str(path), normal);
  size_t length = why ? 0 : strlen(normal), suffix = strlen(SCENE_SUFFIX);
  if (why || length <= suffix || strcmp(normal + length - suffix, SCENE_SUFFIX) != 0 ||
      normal[length - suffix - 1] == '/')
    return spfx_call_fail(call, bas_arena_printf(&call->arena, "\"%s\" is not a scene's path.", given),
                          "Name it from the project's folder, such as scenes/level2.scene.toml.");
  if (taken(call, normal))
    return spfx_call_fail(call, bas_arena_printf(&call->arena, "There is already a file %s.", normal),
                          "Give the scene another name.");
  spfx_project *project = spfx_call_project(call);
  if (project) {
    // Asked now what the save will ask, so that no scene is made that would stop every save.
    prj_adopt_documents(project, false);
    const char *fault = prj_new_path_fault(project, normal, (spfx_id){0});
    if (fault)
      return spfx_call_fail(call,
                            bas_arena_printf(&call->arena, "The scene %s can't be made: %s.", normal, fault),
                            "Give it another path.");
  }
  spfx_id scene = spfx_store_new(call->store, "scene", normal);
  if (!scene.value || !cmd_fill_scene(call->store, scene, false)) return false;
  spfx_call_print(call, bas_arena_printf(&call->arena, "Made the scene %s.", normal));
  return true;
}

const spfx_command cmd_scene_new_command = {
    .name = "scene.new",
    .title = "New scene",
    .summary = "Adds a scene with a camera.",
    .shortcut = "mod+n",
    .example = "scenes/level2.scene.toml",
    .params = {{"path", SPFX_PARAM_STRING, false, "The new file, ending in .scene.toml."}},
    .flags = SPFX_COMMAND_EDITS,
    .run = run_scene_new,
};
