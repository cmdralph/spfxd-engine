// Scene documents become entities, component by component and field by field, through the world's own type
// descriptions. The same code fills the scratch world that is cooked and follows edits into a live one, so
// both hold the same thing.
#include "document/model.h"
#include "import/cook.h"
#include "import/import.h"
#include "inspect/value.h"
#include "project/project.h"

#include <spfx/cooked.h>
#include <spfx/script_component.h>

#include <math.h>
#include <stdio.h>

#define MOST_NAME      255 // Bytes in the name of an entity or a tag, as cooked scenes hold them.
#define MOST_SLOTS     64  // Scripts on one entity.
#define MOST_COMPONENT 160

static void say(const imp_scene *s, spfx_severity severity, spfx_id object, const char *code,
                const char *hint, const char *problem) {
  char id[SPFX_ID_TEXT_SIZE];
  spfx_id_format(object, id);
  char name[96] = "";
  if (!spfx_doc_get_string(s->store, (spfx_at){s->doc, object}, "name", name, sizeof(name)) || !name[0])
    snprintf(name, sizeof(name), "#%s", id);
  spfx_diag diag = {
      .severity = severity, .code = code, .hint = hint, .path = s->path, .asset = s->doc, .object = object};
  bas_report(s->diag, diag, "In %s, \"%s\" %s.", s->path, name, problem);
}

static void note(const imp_scene *s, spfx_severity severity, spfx_id object, const char *code,
                 const char *format, ...) SPFX_PRINTF(5, 6);
static void note(const imp_scene *s, spfx_severity severity, spfx_id object, const char *code,
                 const char *format, ...) {
  char problem[400];
  va_list args;
  va_start(args, format);
  vsnprintf(problem, sizeof(problem), format, args);
  va_end(args);
  say(s, severity, object, code, NULL, problem);
}

// For a line that nothing reads. The editor finds the whole key between the quotes, to see when it is gone.
static void note_unknown(const imp_scene *s, spfx_id object, const char *code, const char *what,
                         const char *key) {
  char problem[400];
  snprintf(problem, sizeof(problem), "has a %s the engine doesn't know: \"%s\"", what, key);
  say(s, SPFX_WARNING, object, code,
      "It may be misspelled or come from a newer version. It stays in the file but does nothing.", problem);
}

void imp_scene_init(imp_scene *s) {
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  bas_map_init(&s->entities, heap);
}

void imp_scene_free(imp_scene *s) {
  bas_map_free(&s->entities);
}

spfx_entity imp_scene_entity(const imp_scene *s, spfx_id object) {
  uint64_t id = 0;
  if (!object.value || !bas_map_get(&s->entities, object.value, &id)) return (spfx_entity){0};
  spfx_entity e = {id};
  return spfx_alive(s->world, e) ? e : (spfx_entity){0};
}

// ---- Values ----

typedef struct reading {
  const imp_scene *s;
  spfx_id object;
} reading;

// "@id" and "@id:part". The cook is told each one, so that it follows the file and the game loads it.
static bool resolve_asset(void *user, const spfx_ref *ref, spfx_id *out) {
  const reading *r = user;
  *out = ref->part[0] ? imp_part_id(ref->asset, ref->part) : ref->asset;
  if (r->s->uses) {
    char text[512];
    spfx_ref_format(ref, NULL, text, sizeof(text));
    r->s->uses(r->s->uses_user, text, *out);
  }
  return true;
}

// "#id" names another object of this scene. One that is not there reads as nothing.
static bool resolve_entity(void *user, const spfx_ref *ref, spfx_entity *out) {
  const reading *r = user;
  *out = imp_scene_entity(r->s, ref->object[0]);
  if (!out->id)
    note(r->s, SPFX_WARNING, r->object, "import.scene-missing", "points at an object that is not there");
  return true;
}

// Whether every number of the field is within the rule's range.
static bool in_range(const spfx_field_info *field, const spfx_doc_field_rule *rule,
                     const unsigned char *data) {
  if (rule->min == 0 && rule->max == 0) return true;
  int parts = field->kind == SPFX_KIND_VEC2   ? 2
              : field->kind == SPFX_KIND_VEC3 ? 3
              : field->kind == SPFX_KIND_RECT ? 4
                                              : 1;
  // A float holds 0.01 as a little less than that, so its bounds are rounded the same way.
  bool single_width =
      field->kind != SPFX_KIND_F64 && field->kind != SPFX_KIND_I32 && field->kind != SPFX_KIND_U32;
  double lowest = single_width ? (double)(float)rule->min : rule->min;
  double highest = single_width ? (double)(float)rule->max : rule->max;
  for (uint32_t i = 0; i < (field->count > 1 ? field->count : 1); i++) {
    for (int k = 0; k < parts; k++) {
      const unsigned char *at = data + (size_t)i * field->size + (size_t)k * sizeof(float);
      double number = 0;
      int32_t signed_value;
      uint32_t unsigned_value;
      float single;
      switch (field->kind) {
      case SPFX_KIND_I32:
        memcpy(&signed_value, at, sizeof(signed_value));
        number = signed_value;
        break;
      case SPFX_KIND_U32:
        memcpy(&unsigned_value, at, sizeof(unsigned_value));
        number = unsigned_value;
        break;
      case SPFX_KIND_F32:
      case SPFX_KIND_VEC2:
      case SPFX_KIND_VEC3:
      case SPFX_KIND_RECT:
        memcpy(&single, at, sizeof(single));
        number = (double)single;
        break;
      case SPFX_KIND_F64: memcpy(&number, at, sizeof(number)); break;
      default: return true;
      }
      if (number < lowest || number > highest) return false;
    }
  }
  return true;
}

// Sets one field of a component to what the document says, or to its default.
static void write_field(const imp_scene *s, spfx_id object, spfx_entity e, const spfx_type_info *type,
                        const spfx_field_info *field, const char *component) {
  unsigned char *data = type->id == SPFX_TYPE_TRANSFORM ? (unsigned char *)spfx_transform_edit(s->world, e)
                                                        : spfx_edit(s->world, e, type->id);
  unsigned char *at = data + field->offset;
  size_t size = ins_field_bytes(field);
  const unsigned char *fallback =
      type->defaults ? (const unsigned char *)type->defaults + field->offset : NULL;
  if (fallback)
    memcpy(at, fallback, size);
  else
    memset(at, 0, size);
  char key[MOST_COMPONENT + 80];
  snprintf(key, sizeof(key), "%s.%s", component, field->name);
  const char *text = spfx_doc_get(s->store, (spfx_at){s->doc, object}, key);
  if (!text) return;
  spfx_doc_field_rule rule = {0};
  if (s->rules && !s->rules->field(s->rules->user, "scene", "entity", key, &rule))
    rule = (spfx_doc_field_rule){0};
  reading r = {s, object};
  ins_resolve resolve = {resolve_asset, resolve_entity, &r};
  char why[INS_WHY_SIZE];
  if (!ins_value_read(field, bas_str(text), &resolve, at, why)) {
    note(s, SPFX_WARNING, object, "import.scene-value",
         "has a value for \"%s\" that %s, so the default is used", key, why);
  } else if (!in_range(field, &rule, at)) {
    note(s, SPFX_WARNING, object, "import.scene-value",
         "has a value for \"%s\" outside %g to %g, so the default is used", key, rule.min, rule.max);
    if (fallback)
      memcpy(at, fallback, size);
    else
      memset(at, 0, size);
  }
}

// Whether a document's word for a field means this one: its name, or one it had before.
static bool named(const spfx_field_info *field, const char *name) {
  if (!strcmp(field->name, name)) return true;
  for (const char *const *was = field->was; was && *was; was++)
    if (!strcmp(*was, name)) return true;
  return false;
}

// Writes every field, or only the one named.
static void write_fields(const imp_scene *s, spfx_id object, spfx_entity e, const spfx_type_info *type,
                         const char *component, const char *only) {
  for (uint32_t i = 0; i < type->field_count; i++) {
    const spfx_field_info *field = &type->fields[i];
    if (field->flags & SPFX_FIELD_TRANSIENT || (only && !named(field, only))) continue;
    write_field(s, object, e, type, field, component);
  }
}

// ---- Keys ----

// The keys of an object. Free with bas_free.
static const char **keys_of(const imp_scene *s, spfx_id object, size_t *count) {
  spfx_at at = {s->doc, object};
  *count = spfx_doc_keys(s->store, at, NULL, 0);
  const char **keys = BAS_NEW_ARRAY(s->entities.allocator, const char *, *count + 1);
  spfx_doc_keys(s->store, at, keys, *count);
  return keys;
}

static void free_keys(const imp_scene *s, const char **keys, size_t count) {
  bas_free(s->entities.allocator, (void *)keys, (count + 1) * sizeof(*keys));
}

static bool is_prefab_key(const char *key) {
  return !strcmp(key, "prefab") || !strncmp(key, "inside.", 7);
}

// The component a key belongs to: "light" for "light.range" and for "light", "script.rules" for
// "script.rules.speed". False for the fields of the entity itself.
static bool component_of(const char *key, char out[MOST_COMPONENT]) {
  if (!strcmp(key, "name") || !strcmp(key, "parent") || !strcmp(key, "tags") || !strcmp(key, "active") ||
      is_prefab_key(key))
    return false;
  size_t length = doc_key_component(key);
  if (!length) length = strlen(key);
  if (length >= MOST_COMPONENT) return false;
  memcpy(out, key, length);
  out[length] = 0;
  return true;
}

static bool is_script(const char *component) {
  return !strncmp(component, "script.", 7);
}

// ---- Components ----

// The field a key names within its component, or NULL for the line that only says the component is there.
static const char *field_part(const char *key, const char *component) {
  size_t length = strlen(component);
  return key[length] == '.' ? key + length + 1 : NULL;
}

static bool has_field(const spfx_type_info *type, const char *name) {
  for (uint32_t i = 0; i < type->field_count; i++)
    if (named(&type->fields[i], name) && !(type->fields[i].flags & SPFX_FIELD_TRANSIENT)) return true;
  return false;
}

// Says which lines of a component nothing reads, or whether the one that names `only` is among them. They
// stay in the file.
static void report_unknown(const imp_scene *s, spfx_id object, const char *component,
                           const spfx_type_info *type, const char *only) {
  size_t count;
  const char **keys = keys_of(s, object, &count);
  for (size_t i = 0; i < count; i++) {
    char other[MOST_COMPONENT];
    if (!component_of(keys[i], other) || strcmp(other, component)) continue;
    const char *field = field_part(keys[i], component);
    if (field && (!only || !strcmp(field, only)) && !has_field(type, field))
      note_unknown(s, object, "import.scene-unknown-field", "value", keys[i]);
  }
  free_keys(s, keys, count);
}

// Makes one engine component of the entity match the document. With `only`, a component already there
// keeps its other fields, which a running game may have changed.
static void apply_component(const imp_scene *s, spfx_id object, spfx_entity e, const char *component,
                            const char *only, bool present) {
  spfx_type id = spfx_registry_find(spfx_world_registry(s->world), component);
  const spfx_type_info *type = id ? spfx_registry_type(spfx_world_registry(s->world), id) : NULL;
  if (!type || !type->size || id == SPFX_TYPE_SCRIPT) {
    if (present) note_unknown(s, object, "import.scene-unknown-component", "part", component);
    return;
  }
  if (!present) {
    if (id == SPFX_TYPE_TRANSFORM)
      write_fields(s, object, e, type, component, NULL);
    else
      spfx_remove(s->world, e, id);
    return;
  }
  bool added = !spfx_has(s->world, e, id);
  if (added) spfx_add(s->world, e, id, NULL);
  if (added) only = NULL;
  write_fields(s, object, e, type, component, only);
  report_unknown(s, object, component, type, only);
}

// The type of the script in one slot, or zero with the reason reported.
static spfx_type script_type(const imp_scene *s, spfx_id object, const char *component) {
  char key[MOST_COMPONENT + 8];
  snprintf(key, sizeof(key), "%s.source", component);
  spfx_ref ref;
  if (!spfx_doc_get_ref(s->store, (spfx_at){s->doc, object}, key, &ref) || !ref.asset.value) {
    note(s, SPFX_WARNING, object, "import.scene-script", "has \"%s\" without a script, so it is left out",
         component);
    return 0;
  }
  // Told even if it cannot be declared, so that repairing the file is noticed.
  if (s->uses) {
    char text[512];
    spfx_ref_format(&ref, NULL, text, sizeof(text));
    s->uses(s->uses_user, text, ref.asset);
  }
  spfx_type type = s->declare ? s->declare(s->declare_user, ref.asset, spfx_world_registry(s->world)) : 0;
  if (!type && !(s->reports_itself && s->reports_itself(s->uses_user, ref.asset)))
    note(s, SPFX_WARNING, object, "import.scene-script",
         "has \"%s\", whose script or sheet cannot be read, so it is left out", component);
  return type;
}

// Makes the entity's scripts match the document. Each script has a type of its own, so changing a slot's
// source takes one component away and adds another. `changed` limits the writing to one key.
static void apply_scripts(const imp_scene *s, spfx_id object, spfx_entity e, const char *changed) {
  spfx_registry *registry = spfx_world_registry(s->world);
  char slots[MOST_SLOTS][MOST_COMPONENT];
  spfx_type types[MOST_SLOTS];
  size_t used = 0, count;
  const char **keys = keys_of(s, object, &count);
  for (size_t i = 0; i < count; i++) {
    char component[MOST_COMPONENT];
    if (!component_of(keys[i], component) || !is_script(component)) continue;
    size_t k = 0;
    while (k < used && strcmp(slots[k], component)) k++;
    if (k < used) continue;
    if (used == MOST_SLOTS) {
      note(s, SPFX_WARNING, object, "import.scene-script", "has more than %d scripts", MOST_SLOTS);
      break;
    }
    memcpy(slots[used], component, sizeof(component));
    types[used] = script_type(s, object, component);
    for (size_t other = 0; types[used] && other < used; other++) {
      if (types[other] != types[used]) continue;
      note(s, SPFX_WARNING, object, "import.scene-script", "has the same script twice, in \"%s\" and \"%s\"",
           slots[other], component);
      types[used] = 0;
    }
    used++;
  }
  free_keys(s, keys, count);

  spfx_type have[MOST_SLOTS * 2];
  size_t total = spfx_components(s->world, e, have, BAS_COUNT(have));
  for (size_t i = 0; i < total && i < (size_t)BAS_COUNT(have); i++) {
    const spfx_type_info *type = spfx_registry_type(registry, have[i]);
    if (!type || strncmp(type->name, "script:", 7)) continue;
    size_t k = 0;
    while (k < used && types[k] != have[i]) k++;
    if (k == used) spfx_remove(s->world, e, have[i]);
  }
  for (size_t k = 0; k < used; k++) {
    if (!types[k]) continue;
    bool added = !spfx_has(s->world, e, types[k]);
    if (added) spfx_add(s->world, e, types[k], NULL);
    const spfx_type_info *type = spfx_registry_type(registry, types[k]);
    const char *only = NULL;
    if (changed && !added) {
      char component[MOST_COMPONENT];
      // A change to one slot leaves the others as the game left them.
      if (!component_of(changed, component) || strcmp(component, slots[k])) continue;
      only = field_part(changed, slots[k]);
    }
    write_fields(s, object, e, type, slots[k], only);
    report_unknown(s, object, slots[k], type, only);
  }
}

static void apply_tags(const imp_scene *s, spfx_id object, spfx_entity e) {
  spfx_registry *registry = spfx_world_registry(s->world);
  spfx_type have[64];
  size_t total = spfx_components(s->world, e, have, BAS_COUNT(have));
  for (size_t i = 0; i < total && i < (size_t)BAS_COUNT(have); i++) {
    const spfx_type_info *type = spfx_registry_type(registry, have[i]);
    if (type && !type->size) spfx_remove(s->world, e, have[i]);
  }
  const char *text = spfx_doc_get(s->store, (spfx_at){s->doc, object}, "tags");
  if (!text) return;
  bool good = false;
  toml_result_t parsed;
  toml_datum_t value;
  if (imp_value_parse(text, &parsed, &value)) {
    good = value.type == TOML_ARRAY;
    for (int i = 0; good && i < value.u.arr.size; i++) {
      toml_datum_t tag = value.u.arr.elem[i];
      good = tag.type == TOML_STRING && tag.u.str.len && tag.u.str.len <= MOST_NAME;
      if (!good) break;
      spfx_type id = spfx_registry_find(registry, tag.u.s);
      if (id && spfx_registry_type(registry, id)->size) {
        note(s, SPFX_WARNING, object, "import.scene-tag",
             "has the tag \"%s\", which is the name of a component", tag.u.s);
        continue;
      }
      id = spfx_tag(s->world, tag.u.s);
      if (id) spfx_add(s->world, e, id, NULL);
    }
    toml_free(parsed);
  }
  if (!good) note(s, SPFX_WARNING, object, "import.scene-tag", "has \"tags\" that are not a list of names");
}

// Off only if the line says false; anything that isn't a bool is mentioned and counts as on.
static void apply_active(const imp_scene *s, spfx_id object, spfx_entity e) {
  const char *text = spfx_doc_get(s->store, (spfx_at){s->doc, object}, "active");
  bool active = true;
  if (text && !spfx_doc_get_bool(s->store, (spfx_at){s->doc, object}, "active", &active)) {
    note(s, SPFX_WARNING, object, "import.scene-active",
         "has \"active\" that is neither true nor false, so it stays on");
    active = true;
  }
  spfx_set_active(s->world, e, active);
}

// The name as an entity can hold it.
static void name_of(const imp_scene *s, spfx_id object, char out[MOST_NAME + 1]) {
  if (!spfx_doc_get_string(s->store, (spfx_at){s->doc, object}, "name", out, MOST_NAME + 1)) out[0] = 0;
  if (!strchr(out, '/')) return;
  note(s, SPFX_WARNING, object, "import.scene-name",
       "has a '/' in its name, which separates the names in a path; it reads as '-' here");
  for (char *at = out; *at; at++)
    if (*at == '/') *at = '-';
}

void imp_scene_apply_key(imp_scene *s, spfx_id object, const char *key, bool present) {
  spfx_entity e = imp_scene_entity(s, object);
  if (!e.id) return;
  char component[MOST_COMPONENT];
  if (!strcmp(key, "name")) {
    char name[MOST_NAME + 1];
    name_of(s, object, name);
    spfx_set_name(s->world, e, name);
  } else if (!strcmp(key, "tags")) {
    apply_tags(s, object, e);
  } else if (!strcmp(key, "active")) {
    apply_active(s, object, e);
  } else if (is_prefab_key(key)) {
    note(s, SPFX_WARNING, object, "import.scene-prefab", "uses a prefab, which this version does not have");
  } else if (component_of(key, component)) {
    if (is_script(component))
      apply_scripts(s, object, e, key);
    else
      apply_component(s, object, e, component, field_part(key, component), present);
  }
}

void imp_scene_apply(imp_scene *s, spfx_id object) {
  spfx_entity e = imp_scene_entity(s, object);
  if (!e.id) return;
  size_t count;
  const char **keys = keys_of(s, object, &count);
  bool scripts = false, tags = false, active = false;
  for (size_t i = 0; i < count; i++) {
    char component[MOST_COMPONENT], earlier[MOST_COMPONENT];
    tags |= !strcmp(keys[i], "tags");
    active |= !strcmp(keys[i], "active");
    if (!component_of(keys[i], component)) continue;
    if (is_script(component)) {
      scripts = true;
      continue;
    }
    size_t k = 0;
    while (k < i && !(component_of(keys[k], earlier) && !strcmp(earlier, component))) k++;
    if (k == i) apply_component(s, object, e, component, NULL, true);
  }
  free_keys(s, keys, count);
  if (scripts) apply_scripts(s, object, e, NULL);
  if (tags) apply_tags(s, object, e);
  if (active) apply_active(s, object, e);
}

// ---- The tree ----

static bool is_entity(const imp_scene *s, spfx_id object) {
  const char *kind = spfx_doc_kind(s->store, (spfx_at){s->doc, object});
  return kind && !strcmp(kind, "entity");
}

bool imp_scene_spawn(imp_scene *s, spfx_id object) {
  if (imp_scene_entity(s, object).id) return true;
  if (!is_entity(s, object)) return false;
  spfx_id parent = spfx_doc_parent(s->store, (spfx_at){s->doc, object});
  spfx_entity above = imp_scene_entity(s, parent);
  if (parent.value && !above.id) return false;
  char name[MOST_NAME + 1];
  name_of(s, object, name);
  spfx_entity e = spfx_spawn(s->world, &(spfx_spawn_desc){.name = name[0] ? name : NULL,
                                                          .parent = above,
                                                          .stable_id = spfx_id_derive(s->doc, object)});
  if (!e.id) return false;
  bas_map_set(&s->entities, object.value, e.id);
  return true;
}

void imp_scene_despawn(imp_scene *s, spfx_id object) {
  spfx_entity e = imp_scene_entity(s, object);
  if (e.id) spfx_despawn(s->world, e);
  bas_map_remove(&s->entities, object.value);
}

// The children of an object (zero: the top level). Free with BAS_FREE_ARRAY over count + 1.
static spfx_id *children_of(const imp_scene *s, spfx_id object, size_t *count) {
  spfx_at at = {s->doc, object};
  *count = spfx_doc_children(s->store, at, NULL, 0);
  spfx_id *ids = BAS_NEW_ARRAY(s->entities.allocator, spfx_id, *count + 1);
  spfx_doc_children(s->store, at, ids, *count);
  return ids;
}

void imp_scene_place(imp_scene *s, spfx_id object) {
  spfx_entity e = imp_scene_entity(s, object);
  if (!e.id) return;
  spfx_id parent = spfx_doc_parent(s->store, (spfx_at){s->doc, object});
  spfx_entity above = imp_scene_entity(s, parent), before = {0};
  if (parent.value && !above.id) return;
  size_t count, at = 0;
  spfx_id *siblings = children_of(s, parent, &count);
  while (at < count && siblings[at].value != object.value) at++;
  for (size_t i = at + 1; i < count && !before.id; i++) {
    spfx_entity next = imp_scene_entity(s, siblings[i]);
    // One that has not moved here yet is no use to go before.
    if (next.id && spfx_parent(s->world, next).id == above.id) before = next;
  }
  BAS_FREE_ARRAY(s->entities.allocator, siblings, count + 1);
  spfx_set_parent_at(s->world, e, above, before, false, SPFX_SITE);
}

typedef BAS_ARRAY(spfx_id) id_list;

// Every object of the document, parents before children and siblings in order.
static void walk(const imp_scene *s, id_list *out) {
  id_list stack = {0};
  spfx_allocator a = s->entities.allocator;
  spfx_id object = {0};
  for (;;) {
    size_t count;
    spfx_id *ids = children_of(s, object, &count);
    for (size_t i = count; i > 0; i--) BAS_PUSH(a, &stack, ids[i - 1]);
    BAS_FREE_ARRAY(a, ids, count + 1);
    if (!stack.count) break;
    object = stack.items[--stack.count];
    BAS_PUSH(a, out, object);
  }
  BAS_ARRAY_FREE(a, &stack);
}

void imp_scene_order(imp_scene *s) {
  id_list objects = {0};
  walk(s, &objects);
  // Back to front, so each one's next sibling is already where it belongs.
  for (int i = objects.count - 1; i >= 0; i--) imp_scene_place(s, objects.items[i]);
  BAS_ARRAY_FREE(s->entities.allocator, &objects);
}

void imp_scene_apply_references(imp_scene *s) {
  id_list objects = {0};
  walk(s, &objects);
  for (int i = 0; i < objects.count; i++) {
    size_t count;
    const char **keys = keys_of(s, objects.items[i], &count);
    for (size_t k = 0; k < count; k++) {
      const char *value = spfx_doc_get(s->store, (spfx_at){s->doc, objects.items[i]}, keys[k]);
      if (value && (!strncmp(value, "\"#", 2) || !strncmp(value, "'#", 2)) && strcmp(keys[k], "parent")) {
        char component[MOST_COMPONENT];
        // A colour also starts with #, and writing it again changes nothing.
        if (component_of(keys[k], component)) imp_scene_apply_key(s, objects.items[i], keys[k], true);
      }
    }
    free_keys(s, keys, count);
  }
  BAS_ARRAY_FREE(s->entities.allocator, &objects);
}

void imp_scene_apply_all_scripts(imp_scene *s) {
  id_list objects = {0};
  walk(s, &objects);
  for (int i = 0; i < objects.count; i++) {
    spfx_entity e = imp_scene_entity(s, objects.items[i]);
    if (e.id) apply_scripts(s, objects.items[i], e, NULL);
  }
  BAS_ARRAY_FREE(s->entities.allocator, &objects);
}

void imp_scene_fill(imp_scene *s) {
  id_list objects = {0};
  walk(s, &objects);
  for (int i = 0; i < objects.count; i++)
    if (!imp_scene_spawn(s, objects.items[i]) && !is_entity(s, objects.items[i]))
      note(s, SPFX_WARNING, objects.items[i], "import.scene-unknown-object",
           "is a kind of object a scene does not hold; it is kept in the file");
  // Fields come second, so that they can point at any entity.
  for (int i = 0; i < objects.count; i++) imp_scene_apply(s, objects.items[i]);
  BAS_ARRAY_FREE(s->entities.allocator, &objects);
}

bool imp_scene_prefab(const imp_scene *s, spfx_id *object, char *key, size_t size) {
  id_list objects = {0};
  walk(s, &objects);
  bool found = false;
  for (int i = 0; !found && i < objects.count; i++) {
    size_t count;
    const char **keys = keys_of(s, objects.items[i], &count);
    for (size_t k = 0; !found && k < count; k++) {
      if (!is_prefab_key(keys[k])) continue;
      found = true;
      *object = objects.items[i];
      snprintf(key, size, "%s", keys[k]);
    }
    free_keys(s, keys, count);
  }
  BAS_ARRAY_FREE(s->entities.allocator, &objects);
  return found;
}

// ---- The importer ----

typedef struct scene_importer {
  spfx_importer importer;
  spfx_project *project;
  imp_declare_script_fn declare;
  void *declare_user;
} scene_importer;

static const char ATTACHED = 0;

static void forget(spfx_project *project, void *data) {
  (void)project;
  BAS_DELETE(bas_allocator_or_default((spfx_allocator){0}), (scene_importer *)data);
}

static bool cook_scene(spfx_import *io, void *user);

static scene_importer *attached(spfx_project *project) {
  scene_importer *self = prj_attached(project, &ATTACHED);
  if (self) return self;
  self = BAS_NEW(bas_allocator_or_default((spfx_allocator){0}), scene_importer);
  self->project = project;
  self->importer = (spfx_importer){
      .name = "scene", .version = 2, .document_type = "scene", .cook = cook_scene, .user = self};
  prj_attach(project, &(prj_attachment){.key = &ATTACHED, .data = self, .closing = forget});
  return self;
}

const spfx_importer *imp_scene_importer(spfx_project *project) {
  return &attached(project)->importer;
}

void imp_set_script_declarer(spfx_project *project, imp_declare_script_fn declare, void *user) {
  scene_importer *self = attached(project);
  self->declare = declare;
  self->declare_user = user;
}

imp_declare_script_fn imp_script_declarer(spfx_project *project, void **user) {
  const scene_importer *self = attached(project);
  *user = self->declare_user;
  return self->declare;
}

typedef struct cooking {
  spfx_import *io;
  spfx_project *project;
} cooking;

// The runtime loads what a scene shows before the scene appears, and the cook follows the files it read.
static void cook_uses(void *user, const char *reference, spfx_id asset) {
  cooking *c = user;
  (void)spfx_import_find(c->io, reference);
  spfx_import_needs(c->io, asset);
  // The fields a script or a sheet declares are part of the scene, so a change to it cooks the scene again.
  spfx_asset_info info;
  size_t size;
  if (spfx_project_asset(c->project, asset, &info) && !info.missing &&
      (!strcmp(info.type, "script") || !strcmp(info.type, "sheet")))
    (void)spfx_import_read(c->io, info.path, &size);
}

// The scene needs its scripts, so whoever asks for the scene has them cooked too.
static bool cooks_itself(void *user, spfx_id script) {
  const cooking *c = user;
  const prj_file *file = prj_file_of(c->project, script);
  return file && cok_exists(c->project, file) && cok_importer_for(c->project, file);
}

// The line a key stands on, or zero. Only for pointing a person at it.
static int line_of(const char *text, size_t size, spfx_id object, const char *key) {
  char header[32], id[SPFX_ID_TEXT_SIZE];
  spfx_id_format(object, id);
  snprintf(header, sizeof(header), "[entity.%s]", id);
  size_t header_length = strlen(header), key_length = strlen(key);
  bool inside = false;
  int line = 1;
  for (size_t at = 0; at < size; line++) {
    const char *end = memchr(text + at, '\n', size - at);
    size_t length = end ? (size_t)(end - text) - at : size - at;
    if (length && text[at] == '[')
      inside = length >= header_length && !memcmp(text + at, header, header_length);
    else if (inside && length > key_length && !memcmp(text + at, key, key_length) &&
             (text[at + key_length] == ' ' || text[at + key_length] == '='))
      return line;
    at += length + 1;
  }
  return 0;
}

static bool refuse_prefabs(spfx_import *io, const imp_scene *s) {
  spfx_id object;
  char key[128];
  if (!imp_scene_prefab(s, &object, key, sizeof(key))) return false;
  size_t size = 0;
  const void *text = spfx_import_read(io, s->path, &size);
  int line = text ? line_of(text, size, object, key) : 0;
  char message[512];
  if (line)
    snprintf(message, sizeof(message), "In %s, line %d uses a prefab, and this version has no prefabs.",
             s->path, line);
  else
    snprintf(message, sizeof(message), "%s uses a prefab, and this version has no prefabs.", s->path);
  spfx_import_report(io, &(spfx_diag){.severity = SPFX_ERROR,
                                      .code = "import.scene-prefab",
                                      .message = message,
                                      .hint = "Remove the object, or add its components by hand.",
                                      .path = s->path,
                                      .asset = s->doc,
                                      .object = object,
                                      .line = line});
  return true;
}

static bool cook_scene(spfx_import *io, void *user) {
  const scene_importer *self = user;
  imp_scene s = {.path = spfx_import_path(io), .diag = imp_import_sink(io)};
  if (!spfx_import_document(io, &s.store, &s.doc)) return false;
  spfx_doc_state state = spfx_store_state(s.store, s.doc);
  if (state != SPFX_DOC_OK && state != SPFX_DOC_MISSING) {
    spfx_import_fail(io, "The scene has parts that cannot be read, so it is not cooked.",
                     "Fix the lines reported for the file.");
    return false;
  }
  imp_scene_init(&s);
  bool good = !refuse_prefabs(io, &s);
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  spfx_registry *registry = good ? spfx_registry_create(heap, s.diag) : NULL;
  s.world = registry ? spfx_world_create(&(spfx_world_desc){.registry = registry, .diag = s.diag}) : NULL;
  s.rules = s.world ? prj_engine_schema_create(heap) : NULL;
  good = good && s.rules;
  if (good) {
    cooking c = {io, self->project};
    s.declare = self->declare;
    s.declare_user = self->declare_user;
    s.uses = cook_uses;
    s.uses_user = &c;
    s.reports_itself = cooks_itself;
    imp_scene_fill(&s);
    spfx_bytes cooked = spfx_cook(s.world, (spfx_entity){0}, spfx_import_asset(io), heap);
    good =
        cooked.ptr && spfx_import_emit(io, NULL, SPFX_BLOB_SCENE, SPFX_SCENE_LAYOUT, cooked.ptr, cooked.len);
    spfx_cooked_free(heap, cooked);
  }
  prj_engine_schema_destroy(s.rules);
  spfx_world_destroy(s.world);
  spfx_registry_destroy(registry);
  imp_scene_free(&s);
  return good;
}
