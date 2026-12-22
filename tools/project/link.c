// Live worlds: a scene filled into a world which then follows every edit of the document, previews, undo and
// changes from outside included.
#include "import/cook.h"
#include "import/import.h"
#include "project/project.h"

typedef struct live {
  imp_scene scene;
  spfx_project *project;
  uint32_t token;
  const spfx_doc_schema *rules;
  bas_map used;    // Assets the scene's values name, so that a changed script is noticed.
  bool moved;      // Entities came, went or moved.
  bool redeclared; // A script the scene uses was edited.
  bool recheck;    // And the update that follows has not looked at it yet.
  bool dropped;    // The store let go of the document, so its edits don't arrive.
  struct live *next;
} live;

typedef struct links {
  live *first;
} links;

static const char ATTACHED = 0;

static void used(void *user, const char *reference, spfx_id asset) {
  live *l = user;
  // The world asks for a part by its ID alone, which doesn't tell whose it is.
  cok_learn_reference(l->project, reference);
  bas_map_set(&l->used, asset.value, 1);
}

// The store's copy of the path goes when the document is read again or renamed, so it is asked for each time.
static void find_path(live *l) {
  const char *path = spfx_store_path(l->scene.store, l->scene.doc);
  l->scene.path = path ? path : "the scene";
}

// Edits show up as the editor's, for "What changed this?".
static spfx_author begin_author(const live *l, spfx_id object) {
  return spfx_author_begin(
      l->scene.world, (spfx_author){.kind = SPFX_AUTHOR_EDITOR, .path = l->scene.path, .object = object});
}

// What cannot be done edit by edit: the order of siblings and pointers between entities.
static void settle(live *l) {
  if (!l->moved && !l->redeclared) return;
  spfx_author previous = begin_author(l, (spfx_id){0});
  if (l->moved) {
    imp_scene_order(&l->scene);
    imp_scene_apply_references(&l->scene);
  }
  if (l->redeclared) imp_scene_apply_all_scripts(&l->scene);
  spfx_author_end(l->scene.world, previous);
  l->recheck |= l->redeclared;
  l->moved = l->redeclared = false;
}

static void follow(void *user, const spfx_doc_edit *edit, spfx_doc_origin origin) {
  (void)origin; // Undo and outside changes arrive as the same edits.
  live *l = user;
  find_path(l);
  if (!edit) {
    settle(l);
    return;
  }
  if (edit->at.doc.value != l->scene.doc.value) {
    // A script or a sheet the scene runs may now declare other fields.
    const char *type = spfx_store_type(l->scene.store, edit->at.doc);
    l->redeclared |= type && bas_map_get(&l->used, edit->at.doc.value, NULL) &&
                     (!strcmp(type, "script") || !strcmp(type, "sheet"));
    return;
  }
  spfx_id object = edit->at.object;
  if (!object.value) return;
  spfx_author previous = begin_author(l, object);
  switch (edit->kind) {
  case SPFX_DOC_EDIT_SET:
    // An empty key is a comment, and the parent line changes by moving.
    if (edit->key[0] && strcmp(edit->key, "parent"))
      imp_scene_apply_key(&l->scene, object, edit->key, edit->has_component);
    break;
  case SPFX_DOC_EDIT_INSERT:
    if (imp_scene_spawn(&l->scene, object)) {
      imp_scene_place(&l->scene, object);
      imp_scene_apply(&l->scene, object);
      l->moved = true;
    }
    break;
  case SPFX_DOC_EDIT_REMOVE:
    imp_scene_despawn(&l->scene, object);
    l->moved = true;
    break;
  case SPFX_DOC_EDIT_MOVE:
    imp_scene_place(&l->scene, object);
    l->moved = true;
    break;
  case SPFX_DOC_EDIT_NONE: break;
  }
  spfx_author_end(l->scene.world, previous);
}

// Takes every entity of the scene out of the world. What the game made itself stays.
static void empty(live *l) {
  const bas_map *entities = &l->scene.entities;
  BAS_ARRAY(spfx_id) objects = {0};
  for (uint32_t i = 0; i < entities->capacity; i++)
    if (entities->keys[i]) BAS_PUSH(entities->allocator, &objects, (spfx_id){entities->keys[i]});
  for (int i = 0; i < objects.count; i++) imp_scene_despawn(&l->scene, objects.items[i]);
  BAS_ARRAY_FREE(entities->allocator, &objects);
}

static void fill(live *l) {
  find_path(l);
  spfx_author previous = begin_author(l, (spfx_id){0});
  empty(l);
  imp_scene_fill(&l->scene);
  spfx_author_end(l->scene.world, previous);
}

static void drop(live *l) {
  spfx_store_unlisten((spfx_store *)l->scene.store, l->token);
  imp_scene_free(&l->scene);
  bas_map_free(&l->used);
  prj_engine_schema_destroy(l->rules);
  BAS_DELETE(bas_allocator_or_default((spfx_allocator){0}), l);
}

// The script module may learn a script's new fields only after the edit, so the scripts are written once
// more when the project has taken the edit in.
static void changed(spfx_project *project, void *data) {
  const links *all = data;
  for (live *l = all->first; l; l = l->next) {
    if (l->dropped) {
      const prj_file *file = prj_file_of(project, l->scene.doc);
      // Until the file is back the world stays as it is.
      if (!file || prj_file_missing(file) || !prj_usable(project, file) || strcmp(file->type, "scene") ||
          !prj_load(project, l->scene.doc))
        continue;
      fill(l);
      l->dropped = l->recheck = l->moved = l->redeclared = false;
    }
    if (!l->recheck) continue;
    l->recheck = false;
    find_path(l);
    spfx_author previous = begin_author(l, (spfx_id){0});
    imp_scene_apply_all_scripts(&l->scene);
    spfx_author_end(l->scene.world, previous);
  }
}

void prj_link_redeclare(spfx_project *project, spfx_id script) {
  const links *all = prj_attached(project, &ATTACHED);
  for (live *l = all ? all->first : NULL; l; l = l->next)
    l->recheck |= bas_map_get(&l->used, script.value, NULL);
}

void prj_link_dropped(spfx_project *project, spfx_id doc) {
  const links *all = prj_attached(project, &ATTACHED);
  for (live *l = all ? all->first : NULL; l; l = l->next) l->dropped |= l->scene.doc.value == doc.value;
}

static void closing(spfx_project *project, void *data) {
  (void)project;
  links *all = data;
  while (all->first) {
    live *l = all->first;
    all->first = l->next;
    drop(l);
  }
  BAS_DELETE(bas_allocator_or_default((spfx_allocator){0}), all);
}

static links *attached(spfx_project *project) {
  links *all = prj_attached(project, &ATTACHED);
  if (all) return all;
  all = BAS_NEW(bas_allocator_or_default((spfx_allocator){0}), links);
  prj_attach(project,
             &(prj_attachment){.key = &ATTACHED, .data = all, .changed = changed, .closing = closing});
  return all;
}

bool spfx_project_link(spfx_project *project, spfx_id scene, spfx_world *world) {
  if (!world || !prj_load(project, scene)) return false;
  spfx_store *store = spfx_project_store(project);
  spfx_diag_sink diag = prj_diag(project);
  const char *type = spfx_store_type(store, scene);
  if (!type || strcmp(type, "scene")) {
    bas_report(diag, (spfx_diag){.severity = SPFX_ERROR, .code = "link.not-a-scene", .asset = scene},
               "Only a scene can be shown in a world, and this is not one.");
    return false;
  }
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  live *l = BAS_NEW(heap, live);
  l->project = project;
  l->scene =
      (imp_scene){.store = store, .doc = scene, .world = world, .diag = diag, .uses = used, .uses_user = l};
  find_path(l);
  l->scene.declare = imp_script_declarer(project, &l->scene.declare_user);
  imp_scene_init(&l->scene);
  bas_map_init(&l->used, heap);
  l->rules = prj_engine_schema_create(heap);
  l->scene.rules = l->rules;

  spfx_id object;
  char key[128];
  if (imp_scene_prefab(&l->scene, &object, key, sizeof(key))) {
    bas_report(diag,
               (spfx_diag){.severity = SPFX_ERROR,
                           .code = "import.scene-prefab",
                           .hint = "Remove the object, or add its components by hand.",
                           .path = l->scene.path,
                           .asset = scene,
                           .object = object},
               "%s uses a prefab, and this version has no prefabs.", l->scene.path);
    drop(l);
    return false;
  }
  // Shown twice, a scene would be there twice.
  links *others = prj_attached(project, &ATTACHED);
  for (live *old = others ? others->first : NULL; old; old = old->next)
    if (old->scene.world == world && old->scene.doc.value == scene.value) empty(old);
  spfx_project_unlink(project, world);
  fill(l);
  l->token = spfx_store_listen(store, follow, l);
  if (!l->token) {
    drop(l);
    return false;
  }
  links *all = attached(project);
  l->next = all->first;
  all->first = l;
  return true;
}

void spfx_project_unlink(spfx_project *project, spfx_world *world) {
  links *all = prj_attached(project, &ATTACHED);
  for (live **at = all ? &all->first : NULL; at && *at;) {
    live *l = *at;
    if (l->scene.world == world) {
      *at = l->next;
      drop(l);
    } else {
      at = &l->next;
    }
  }
}
