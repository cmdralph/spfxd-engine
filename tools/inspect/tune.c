// Changing values in a running world, remembering what they were, and bringing the changes back when a scene
// starts again. Changes are held as document text, which still means the same after a restart has given
// everything new handles or a script has been redefined.
#include "inspect/internal.h"

#include <math.h>
#include <stdio.h>

static void free_text(spfx_inspector *inspector, char *text) {
  if (text) bas_free(inspector->allocator, text, strlen(text) + 1);
}

static void set_text(spfx_inspector *inspector, char **to, const char *text) {
  size_t size = strlen(text) + 1;
  char *copy = bas_alloc(inspector->allocator, size);
  memcpy(copy, text, size);
  free_text(inspector, *to);
  *to = copy;
}

// ---- Entities in text ----

static bool stable_of(void *world, spfx_entity entity, spfx_id *out) {
  *out = spfx_stable_id(world, entity);
  return out->value != 0;
}

static bool entity_of(void *world, const spfx_ref *ref, spfx_entity *out) {
  *out = spfx_find_stable(world, ref->object[0]);
  return out->id != 0;
}

// The text for a field's bytes, on the heap with the change's other texts.
static void write_value(spfx_inspector *inspector, const spfx_world *world, const spfx_field_info *field,
                        const void *value, char **out) {
  doc_text text = {.allocator = inspector->allocator};
  ins_value_write(field, value, stable_of, (void *)world, &text);
  set_text(inspector, out, text.ptr ? text.ptr : "");
  doc_text_free(&text);
}

// ---- The list ----

static bool same_entity(const ins_change *change, const spfx_world *world, spfx_entity entity) {
  if (change->stable.value) return change->stable.value == spfx_stable_id(world, entity).value;
  return change->entity.id == entity.id;
}

int ins_change_find(const spfx_inspector *inspector, const spfx_world *world, spfx_entity entity,
                    const spfx_property *property) {
  const spfx_type_info *type = spfx_registry_type(spfx_world_registry(world), property->type);
  if (!type) return -1;
  for (int i = 0; i < inspector->changes.count; i++) {
    const ins_change *change = inspector->changes.items[i];
    if (!strcmp(change->type_name, type->name) && !strcmp(change->info.name, property->info->name) &&
        same_entity(change, world, entity))
      return i;
  }
  return -1;
}

void ins_change_remove(spfx_inspector *inspector, size_t index) {
  ins_change *change = inspector->changes.items[index];
  free_text(inspector, change->before);
  free_text(inspector, change->now);
  free_text(inspector, change->was);
  bas_free(inspector->allocator, change->written, ins_field_bytes(&change->info));
  bas_arena_free(&change->memory);
  BAS_DELETE(inspector->allocator, change);
  inspector->changes.count--;
  memmove(&inspector->changes.items[index], &inspector->changes.items[index + 1],
          ((size_t)inspector->changes.count - index) * sizeof(inspector->changes.items[0]));
  if (!inspector->changes.count) ins_tune_listen(inspector, false);
}

// ---- Edits by hand ----

// Whether an edit of a scene object is one of the property a change is waiting on.
static bool edits(const spfx_store *store, const ins_change *change, const spfx_doc_edit *edit) {
  spfx_id script = ins_script_of(change->type_name);
  if (!script.value) return !strcmp(edit->key, change->property.key);
  // The object names its slots itself, and the script in one can be taken out or put in.
  const char *field = strrchr(edit->key, '.');
  if (strncmp(edit->key, "script.", 7) != 0 || !field) return false;
  if (!strcmp(field, ".source")) {
    char id[SPFX_ID_TEXT_SIZE + 1] = "@";
    spfx_id_format(script, id + 1);
    return (edit->before && strstr(edit->before, id)) || (edit->after && strstr(edit->after, id));
  }
  char source[256];
  snprintf(source, sizeof(source), "%.*s.source", (int)(field - edit->key), edit->key);
  spfx_ref ref;
  return !strcmp(field + 1, change->info.name) && spfx_doc_get_ref(store, edit->at, source, &ref) &&
         ref.asset.value == script.value;
}

// Whether two texts say the same value. A file that was renamed has its new path written beside the same ID,
// which changes nothing about what is referred to.
static bool same_value(const char *a, const char *b) {
  if (!a || !b) return a == b;
  if (strncmp(a, "\"@", 2) != 0) return !strcmp(a, b);
  size_t length = 1 + strcspn(a + 1, " \"");
  return !strncmp(a, b, length) && (b[length] == ' ' || b[length] == '"');
}

// A value set in the documents, by hand, by undo or by another program, replaces the one that waits to be
// decided on. It is judged when the step ends, so that a change which is given up leaves it.
static void heard(void *user, const spfx_doc_edit *edit, spfx_doc_origin origin) {
  (void)origin;
  spfx_inspector *inspector = user;
  const spfx_store *store = spfx_project_store(inspector->project);
  if (edit) {
    if (edit->kind != SPFX_DOC_EDIT_SET || !edit->key[0] || same_value(edit->before, edit->after)) return;
    spfx_id stable = spfx_id_derive(edit->at.doc, edit->at.object);
    for (int i = 0; i < inspector->changes.count; i++) {
      ins_change *change = inspector->changes.items[i];
      if (change->edited || change->stable.value != stable.value || !edits(store, change, edit)) continue;
      change->edited = true;
      change->at = edit->at;
      snprintf(change->key, sizeof(change->key), "%s", edit->key);
      if (edit->before) set_text(inspector, &change->was, edit->before);
    }
    return;
  }
  for (int i = inspector->changes.count - 1; i >= 0; i--) {
    ins_change *change = inspector->changes.items[i];
    if (!change->edited) continue;
    const char *now = spfx_doc_get(store, change->at, change->key);
    bool same = same_value(change->was, now);
    change->edited = false;
    free_text(inspector, change->was);
    change->was = NULL;
    if (!same) ins_change_remove(inspector, (size_t)i);
  }
}

void ins_tune_listen(spfx_inspector *inspector, bool on) {
  if (!inspector->project) return;
  spfx_store *store = spfx_project_store(inspector->project);
  if (on && !inspector->listening && inspector->changes.count) {
    inspector->listening = spfx_store_listen(store, heard, inspector);
  } else if (!on && inspector->listening) {
    spfx_store_unlisten(store, inspector->listening);
    inspector->listening = 0;
  }
}

static ins_change *add_change(spfx_inspector *inspector, const spfx_world *world, spfx_entity entity,
                              const spfx_property *property, const char *type_name) {
  ins_change *change = BAS_NEW(inspector->allocator, ins_change);
  bas_arena_init(&change->memory, inspector->allocator, 1024);
  change->stable = spfx_stable_id(world, entity);
  change->placed = ins_document_object(inspector, change->stable, &(spfx_at){0});
  change->entity = entity;
  change->entity_name = bas_arena_strdup(&change->memory, bas_str(spfx_entity_name(world, entity)));
  change->type_name = bas_arena_strdup(&change->memory, bas_str(type_name));
  ins_property_copy(&change->memory, property, &change->property, &change->info);
  change->written = bas_alloc(inspector->allocator, ins_field_bytes(&change->info));
  BAS_PUSH(inspector->allocator, &inspector->changes, change);
  ins_tune_listen(inspector, true);
  return change;
}

// ---- Writing into the world ----

// A write that says it came from a person, so that "what changed this?" can.
static void write_field(spfx_world *world, spfx_entity entity, spfx_type type, uint32_t offset,
                        const void *value, size_t size) {
  spfx_author previous = spfx_author_begin(world, (spfx_author){.kind = SPFX_AUTHOR_EDITOR});
  unsigned char *data = spfx_edit(world, entity, type);
  memcpy(data + offset, value, size);
  spfx_author_end(world, previous);
}

// Writes a change's text into an entity as its type is now. False if the entity has no such component.
static bool apply(spfx_world *world, spfx_entity entity, ins_change *change, const char *text) {
  spfx_type type = spfx_type_named(world, change->type_name);
  const spfx_type_info *info = type ? spfx_registry_type(spfx_world_registry(world), type) : NULL;
  const spfx_field_info *field = info ? ins_field_named(info, change->info.name) : NULL;
  change->gone = info && !field;
  if (!field) return false;
  const unsigned char *data = spfx_get(world, entity, type);
  if (!data) return false;

  unsigned char value[SPFX_MAX_COMPONENT_SIZE];
  size_t size = ins_field_bytes(field);
  memcpy(value, data + field->offset, size);
  ins_resolve resolve = {.entity = entity_of, .user = world, .live = true};
  char why[INS_WHY_SIZE];
  change->gone = !ins_value_read(field, bas_str(text), &resolve, value, why);
  if (change->gone) return false;
  write_field(world, entity, type, field->offset, value, size);
  if (size == ins_field_bytes(&change->info)) memcpy(change->written, value, size);
  return true;
}

// ---- Tuning ----

static double limited(const spfx_property *property, double value) {
  if (property->min == 0 && property->max == 0) return value;
  return value < property->min ? property->min : value > property->max ? property->max : value;
}

// Brings one element within what the field and the property's range allow. False for a value no file can
// hold.
static bool clean(const spfx_property *property, const spfx_field_info *field, unsigned char *at) {
  switch (field->kind) {
  case SPFX_KIND_BOOL: *at = *at != 0; return true;
  case SPFX_KIND_I32: {
    int32_t v;
    memcpy(&v, at, sizeof(v));
    double n = limited(property, v);
    v = (int32_t)(n < INT32_MIN ? INT32_MIN : n > INT32_MAX ? INT32_MAX : n);
    memcpy(at, &v, sizeof(v));
    return true;
  }
  case SPFX_KIND_U32: {
    uint32_t v;
    memcpy(&v, at, sizeof(v));
    double n = limited(property, v);
    v = (uint32_t)(n < 0 ? 0 : n > UINT32_MAX ? UINT32_MAX : n);
    memcpy(at, &v, sizeof(v));
    return true;
  }
  case SPFX_KIND_F32:
  case SPFX_KIND_VEC2:
  case SPFX_KIND_VEC3:
  case SPFX_KIND_RECT: {
    size_t parts = field->size / sizeof(float);
    for (size_t i = 0; i < parts; i++) {
      float v;
      memcpy(&v, at + i * sizeof(float), sizeof(v));
      if (!isfinite(v)) return false;
      v = (float)limited(property, (double)v);
      memcpy(at + i * sizeof(float), &v, sizeof(v));
    }
    return true;
  }
  case SPFX_KIND_F64: {
    double v;
    memcpy(&v, at, sizeof(v));
    if (!isfinite(v)) return false;
    v = limited(property, v);
    memcpy(at, &v, sizeof(v));
    return true;
  }
  case SPFX_KIND_COLOR: {
    float v[4];
    memcpy(v, at, sizeof(v));
    for (int i = 0; i < 4; i++) {
      if (!isfinite(v[i])) return false;
    }
    ins_color_round(v); // What is seen while tuning is what keeping writes.
    memcpy(at, v, sizeof(v));
    return true;
  }
  case SPFX_KIND_ENUM: {
    uint32_t v = 0;
    memcpy(&v, at, BAS_MIN(field->size, sizeof(v)));
    for (uint32_t i = 0; i < field->value_count; i++) {
      if (field->values[i].value == v) return true;
    }
    return false;
  }
  case SPFX_KIND_STRING: {
    size_t length = strnlen((const char *)at, field->size);
    if (length == field->size || !bas_utf8_valid((spfx_str){(const char *)at, length})) return false;
    memset(at + length, 0, field->size - length);
    return true;
  }
  default: return true;
  }
}

bool spfx_tune(spfx_inspector *inspector, spfx_world *world, spfx_entity entity,
               const spfx_property *property, const void *value) {
  if (!inspector || !world || !property || !value || !spfx_alive(world, entity)) return false;
  const spfx_field_info *field = ins_field_now(world, property);
  const unsigned char *data = field ? spfx_get(world, entity, property->type) : NULL;
  if (!data) return false;

  size_t size = ins_field_bytes(field);
  unsigned char next[SPFX_MAX_COMPONENT_SIZE];
  memcpy(next, value, size);
  for (uint32_t i = 0; i < (field->count ? field->count : 1); i++) {
    if (clean(property, field, next + (size_t)i * field->size)) continue;
    bas_report(inspector->diag,
               (spfx_diag){.severity = SPFX_WARNING,
                           .code = "tune.value",
                           .entity = entity,
                           .hint = "Give a finite number, or one of the choices."},
               "%s of %s can't take that value, so it stays as it was.", property->label,
               spfx_entity_name(world, entity));
    return false;
  }

  const spfx_type_info *type = spfx_registry_type(spfx_world_registry(world), property->type);
  int index = ins_change_find(inspector, world, entity, property);
  char *current = NULL, *wanted = NULL;
  write_value(inspector, world, field, data + field->offset, &current);
  write_value(inspector, world, field, next, &wanted);
  if (index < 0 && strcmp(current, wanted) != 0) {
    ins_change *change = add_change(inspector, world, entity, property, type->name);
    set_text(inspector, &change->before, current);
    index = inspector->changes.count - 1;
  }
  write_field(world, entity, property->type, field->offset, next, size);
  if (index >= 0) {
    ins_change *change = inspector->changes.items[index];
    if (ins_field_bytes(&change->info) == size) memcpy(change->written, next, size);
    set_text(inspector, &change->now, wanted);
    change->entity = entity;
    change->replaced = false;
    change->gone = false;
    if (!strcmp(change->now, change->before)) ins_change_remove(inspector, (size_t)index);
  }
  free_text(inspector, current);
  free_text(inspector, wanted);
  return true;
}

// Whether the running game has put something else where the change was written.
static bool replaced(spfx_inspector *inspector, const spfx_world *world, ins_change *change) {
  spfx_type type = spfx_type_named(world, change->type_name);
  const spfx_type_info *info = type ? spfx_registry_type(spfx_world_registry(world), type) : NULL;
  const spfx_field_info *field = info ? ins_field_named(info, change->info.name) : NULL;
  change->gone = info && !field;
  const unsigned char *data = field ? spfx_get(world, change->entity, type) : NULL;
  if (!data) return false;
  size_t size = ins_field_bytes(field);
  if (size == ins_field_bytes(&change->info) && !memcmp(data + field->offset, change->written, size))
    return false;
  // Other bytes can still say the same, as after a change of type that kept the value.
  char *current = NULL;
  write_value(inspector, world, field, data + field->offset, &current);
  bool differs = strcmp(current, change->now) != 0;
  free_text(inspector, current);
  return differs;
}

void spfx_tune_update(spfx_inspector *inspector, spfx_world *world) {
  if (!inspector || !world) return;
  for (int i = 0; i < inspector->changes.count; i++) {
    ins_change *change = inspector->changes.items[i];
    if (spfx_alive(world, change->entity)) {
      change->replaced = replaced(inspector, world, change);
      continue;
    }
    // Made again, as by a restart: written once more, to this one entity and no other.
    spfx_entity entity = change->stable.value ? spfx_find_stable(world, change->stable) : (spfx_entity){0};
    if (entity.id && apply(world, entity, change, change->now)) {
      change->entity = entity;
      change->replaced = false;
    }
  }
}

size_t spfx_tune_list(const spfx_inspector *inspector, spfx_tuned *out, size_t max) {
  if (!inspector) return 0;
  size_t count = (size_t)inspector->changes.count;
  for (size_t i = 0; i < count && i < max; i++) {
    const ins_change *change = inspector->changes.items[i];
    out[i] = (spfx_tuned){
        .entity = change->stable,
        .made = change->stable.value ? (spfx_entity){0} : change->entity,
        .entity_name = change->entity_name,
        .type_name = change->type_name,
        .property = change->property,
        .before = change->before,
        .now = change->now,
        // Finding out may load scenes, which changes no change.
        .cannot_keep = ins_cannot_keep((spfx_inspector *)inspector, change),
    };
  }
  return count;
}

void spfx_tune_discard(spfx_inspector *inspector, spfx_world *world, size_t index) {
  if (!inspector) return;
  if (index == SPFX_TUNED_ALL) {
    // Newest first, so that the oldest value of each is what stays.
    while (inspector->changes.count)
      spfx_tune_discard(inspector, world, (size_t)inspector->changes.count - 1);
    return;
  }
  if (index >= (size_t)inspector->changes.count) return;
  ins_change *change = inspector->changes.items[index];
  if (world) {
    spfx_entity entity = change->entity;
    if (!spfx_alive(world, entity))
      entity = change->stable.value ? spfx_find_stable(world, change->stable) : (spfx_entity){0};
    if (entity.id) apply(world, entity, change, change->before);
  }
  ins_change_remove(inspector, index);
}
