// Writing tuned values into the scene documents, as one step that can be undone.
#include "inspect/internal.h"

#include <stdio.h>

// What one change would write.
typedef struct written_value {
  int change;
  spfx_at at;
  char key[256];
  doc_text text;
} written_value;

typedef struct lookup {
  spfx_inspector *inspector;
  spfx_id scene;
} lookup;

// Reads a reference as its lasting ID, so that it can be looked up in the documents.
static bool id_as_handle(void *user, const spfx_ref *ref, spfx_entity *out) {
  (void)user;
  out->id = ref->object[0].value;
  return true;
}

static bool object_of(void *user, spfx_entity handle, spfx_id *out) {
  lookup *in = user;
  spfx_at object;
  if (!ins_document_object(in->inspector, (spfx_id){handle.id}, &object) ||
      object.doc.value != in->scene.value)
    return false;
  *out = object.object;
  return true;
}

// The text the scene takes for a change: references by the scene's own IDs. NULL, or why it can't be kept.
static const char *scene_text(spfx_inspector *inspector, const ins_change *change, spfx_id scene,
                              doc_text *out) {
  const spfx_field_info *field = &change->info;
  if (field->kind != SPFX_KIND_ENTITY && field->kind != SPFX_KIND_ASSET) {
    doc_text_add(out, bas_str(change->now));
    return NULL;
  }
  unsigned char value[SPFX_MAX_COMPONENT_SIZE] = {0};
  ins_resolve resolve = {.entity = id_as_handle};
  char why[INS_WHY_SIZE];
  if (!ins_value_read(field, bas_str(change->now), &resolve, value, why))
    return "It points at something made while the game was running.";
  if (field->kind == SPFX_KIND_ASSET) {
    for (uint32_t i = 0; i < (field->count ? field->count : 1); i++) {
      spfx_id id;
      memcpy(&id, value + (size_t)i * field->size, sizeof(id));
      spfx_asset_info info;
      if (id.value && (!spfx_project_asset(inspector->project, id, &info) || info.missing))
        return "It points at a file that isn't in the project.";
    }
  }
  lookup in = {inspector, scene};
  ins_value_write(field, value, object_of, &in, out);
  if (field->kind == SPFX_KIND_ENTITY && strstr(out->ptr, "\"live:"))
    return "It points at something that isn't in this scene.";
  return NULL;
}

// Where a change goes and what is written there. NULL, or why it can't be kept.
static const char *prepare(spfx_inspector *inspector, const ins_change *change, written_value *out) {
  if (!inspector->project) return "There is no project to keep it in.";
  if (!spfx_project_writable(inspector->project))
    return "The project was opened read-only, so nothing can be written.";
  if (change->gone) return "The game no longer has this field.";
  if (!change->stable.value || !ins_document_object(inspector, change->stable, &out->at))
    return "It was made while the game was running, so there is nowhere to keep it.";
  spfx_id script = ins_script_of(change->type_name);
  if (script.value) {
    char slot[128];
    if (!ins_document_slot(inspector, out->at, script, slot, sizeof(slot)))
      return "The game gave it this script while running, so there is nowhere to keep it.";
    snprintf(out->key, sizeof(out->key), "script.%s.%s", slot, change->info.name);
  } else {
    snprintf(out->key, sizeof(out->key), "%s", change->property.key);
  }
  return scene_text(inspector, change, out->at.doc, &out->text);
}

const char *ins_cannot_keep(spfx_inspector *inspector, const ins_change *change) {
  written_value value = {.text = {.allocator = inspector->allocator}};
  const char *why = prepare(inspector, change, &value);
  doc_text_free(&value.text);
  return why;
}

// Sets one field. A single reference gets the hint that lets a person read the file.
static void set_value(spfx_inspector *inspector, const ins_change *change, const written_value *value) {
  spfx_store *store = spfx_project_store(inspector->project);
  const spfx_field_info *field = &change->info;
  spfx_ref ref;
  char name[128] = "";
  bool single = (field->kind == SPFX_KIND_ENTITY || field->kind == SPFX_KIND_ASSET) && field->count <= 1;
  doc_text plain = {.allocator = inspector->allocator};
  bool text_read = single && doc_value_string((spfx_str){value->text.ptr, value->text.len}, &plain);
  // An empty text means nothing is referred to, and has no hint.
  if (text_read && plain.len && spfx_ref_parse(plain.ptr, &ref)) {
    spfx_asset_info info;
    if (ref.depth)
      spfx_doc_get_string(store, (spfx_at){value->at.doc, ref.object[0]}, "name", name, sizeof(name));
    else if (spfx_project_asset(inspector->project, ref.asset, &info))
      snprintf(name, sizeof(name), "%s", info.path);
    spfx_doc_set_ref(store, value->at, value->key, &ref, name);
    doc_text_free(&plain);
    return;
  }
  doc_text_free(&plain);
  spfx_doc_set(store, value->at, value->key, value->text.ptr);
}

bool spfx_tune_keep(spfx_inspector *inspector, size_t index) {
  return ins_keep(inspector, index, false);
}

bool ins_keep(spfx_inspector *inspector, size_t index, bool save) {
  if (!inspector) return false;
  int count = inspector->changes.count;
  if (index != SPFX_TUNED_ALL && index >= (size_t)count) return false;
  int first = index == SPFX_TUNED_ALL ? 0 : (int)index;
  int end = index == SPFX_TUNED_ALL ? count : first + 1;

  // Everything is found out before the step opens, because finding out loads scenes.
  BAS_ARRAY(written_value) values = {0};
  const char *why = NULL;
  for (int i = first; i < end; i++) {
    written_value value = {.change = i, .text = {.allocator = inspector->allocator}};
    why = prepare(inspector, inspector->changes.items[i], &value);
    if (why)
      doc_text_free(&value.text);
    else
      BAS_PUSH(inspector->allocator, &values, value);
  }

  bool ok = true;
  if (values.count) {
    spfx_store *store = spfx_project_store(inspector->project);
    // The name of the step, as the editor shows it beside undo.
    char name[160];
    if (values.count == 1)
      snprintf(name, sizeof(name), "Keep %s",
               inspector->changes.items[values.items[0].change]->property.label);
    else
      snprintf(name, sizeof(name), "Keep %d changes", values.count);
    ok = spfx_doc_begin(store, name);
    if (ok) {
      for (int i = 0; i < values.count; i++)
        set_value(inspector, inspector->changes.items[values.items[i].change], &values.items[i]);
      // Rolls everything back, and has been reported, if any of them failed.
      ok = spfx_doc_commit(store);
      // Taken back if it can't be written, so that what is listed and what is in the files stay the same.
      if (ok && save && !spfx_project_save(inspector->project)) {
        spfx_doc_undo(store, values.items[0].at.doc);
        ok = false;
      }
    }
  } else if (end > first) {
    bas_report(inspector->diag, (spfx_diag){.severity = SPFX_ERROR, .code = "tune.keep"},
               "%s of %s can't be kept. %s", inspector->changes.items[first]->property.label,
               inspector->changes.items[first]->entity_name, why);
    ok = false;
  }
  for (int i = values.count - 1; i >= 0; i--) {
    if (ok) ins_change_remove(inspector, (size_t)values.items[i].change);
    doc_text_free(&values.items[i].text);
  }
  BAS_ARRAY_FREE(inspector->allocator, &values);
  return ok;
}
