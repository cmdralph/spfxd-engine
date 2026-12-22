// From an entity in a running world back to the scene object it was made from. An entity's lasting ID is
// derived from the scene's and the object's, so the same index serves a linked world and a cooked one.
#include "inspect/internal.h"

#include <stdio.h>

static void changed(void *user, const spfx_doc_edit *edit, spfx_doc_origin origin) {
  (void)origin;
  // Only objects that come and go change the index.
  if (edit && (edit->kind == SPFX_DOC_EDIT_INSERT || edit->kind == SPFX_DOC_EDIT_REMOVE))
    ((spfx_inspector *)user)->documents.stale = true;
}

void ins_documents_start(spfx_inspector *inspector) {
  ins_documents *documents = &inspector->documents;
  bas_map_init(&documents->by_entity, inspector->allocator);
  documents->stale = true;
  if (inspector->project)
    documents->listener = spfx_store_listen(spfx_project_store(inspector->project), changed, inspector);
}

void ins_documents_stop(spfx_inspector *inspector) {
  if (inspector->project)
    spfx_store_unlisten(spfx_project_store(inspector->project), inspector->documents.listener);
  bas_map_free(&inspector->documents.by_entity);
  BAS_ARRAY_FREE(inspector->allocator, &inspector->documents.places);
}

static void add_scene(spfx_inspector *inspector, const spfx_store *store, spfx_id doc) {
  ins_documents *documents = &inspector->documents;
  BAS_ARRAY(spfx_id) open = {0};
  BAS_PUSH(inspector->allocator, &open, (spfx_id){0}); // The document itself.
  while (open.count) {
    spfx_at at = {doc, open.items[--open.count]};
    size_t count = spfx_doc_children(store, at, NULL, 0);
    BAS_RESERVE(inspector->allocator, &open, open.count + (int)count);
    spfx_doc_children(store, at, open.items + open.count, count);
    for (size_t i = 0; i < count; i++) {
      spfx_at child = {doc, open.items[open.count + (int)i]};
      const char *kind = spfx_doc_kind(store, child);
      if (!kind || strcmp(kind, "entity") != 0) continue;
      BAS_PUSH(inspector->allocator, &documents->places, child);
      bas_map_set(&documents->by_entity, spfx_id_derive(doc, child.object).value,
                  (uint64_t)documents->places.count);
    }
    open.count += (int)count;
  }
  BAS_ARRAY_FREE(inspector->allocator, &open);
}

static void build(spfx_inspector *inspector) {
  ins_documents *documents = &inspector->documents;
  spfx_project *project = inspector->project;
  bas_map_clear(&documents->by_entity);
  documents->places.count = 0;
  documents->stale = false;
  size_t count = spfx_project_assets(project, NULL, 0);
  documents->asset_count = count;
  spfx_id *assets = BAS_NEW_ARRAY(inspector->allocator, spfx_id, count);
  spfx_project_assets(project, assets, count);
  for (size_t i = 0; i < count; i++) {
    spfx_asset_info info;
    if (!spfx_project_asset(project, assets[i], &info) || info.missing || strcmp(info.type, "scene") != 0)
      continue;
    spfx_id doc = spfx_project_find(project, info.path); // Loads it.
    if (doc.value) add_scene(inspector, spfx_project_store(project), doc);
  }
  BAS_FREE_ARRAY(inspector->allocator, assets, count);
}

bool ins_document_object(spfx_inspector *inspector, spfx_id stable, spfx_at *out) {
  ins_documents *documents = &inspector->documents;
  if (!inspector->project || !stable.value) return false;
  if (spfx_project_assets(inspector->project, NULL, 0) != documents->asset_count) documents->stale = true;
  if (documents->stale) build(inspector);
  uint64_t index;
  if (!bas_map_get(&documents->by_entity, stable.value, &index)) return false;
  *out = documents->places.items[index - 1];
  // A scene that was closed or changed on disk may have lost it.
  return spfx_doc_kind(spfx_project_store(inspector->project), *out) != NULL;
}

bool ins_document_slot(spfx_inspector *inspector, spfx_at object, spfx_id script, char *out, size_t size) {
  const spfx_store *store = spfx_project_store(inspector->project);
  size_t count = spfx_doc_keys(store, object, NULL, 0);
  const char **keys = BAS_NEW_ARRAY(inspector->allocator, const char *, count);
  spfx_doc_keys(store, object, keys, count);
  bool found = false;
  for (size_t i = 0; i < count && !found; i++) {
    size_t length = strlen(keys[i]);
    if (strncmp(keys[i], "script.", 7) != 0 || length <= 14 || strcmp(keys[i] + length - 7, ".source") != 0)
      continue;
    spfx_ref ref;
    if (!spfx_doc_get_ref(store, object, keys[i], &ref) || ref.asset.value != script.value) continue;
    found = true;
    snprintf(out, size, "%.*s", (int)(length - 14), keys[i] + 7);
  }
  BAS_FREE_ARRAY(inspector->allocator, keys, count);
  return found;
}
