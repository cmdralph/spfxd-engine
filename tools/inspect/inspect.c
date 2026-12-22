// What can be changed on an entity: its fields, with the words people see them by.
#include "inspect/internal.h"

#include <spfx/script_component.h>

#include <stdio.h>

spfx_inspector *spfx_inspector_create(const spfx_inspector_desc *desc) {
  if (!desc) return NULL;
  spfx_allocator allocator = bas_allocator_or_default(desc->allocator);
  spfx_inspector *inspector = BAS_NEW(allocator, spfx_inspector);
  inspector->allocator = allocator;
  inspector->diag = desc->diag;
  inspector->project = desc->project;
  inspector->scripts = desc->scripts;
  inspector->metas = desc->metas;
  inspector->meta_count = desc->metas ? desc->meta_count : 0;
  bas_arena_init(&inspector->listing, allocator, 4096);
  ins_documents_start(inspector);
  return inspector;
}

void spfx_inspector_destroy(spfx_inspector *inspector) {
  if (!inspector) return;
  if (inspector->screen) inspector->screen_close(inspector);
  while (inspector->changes.count) ins_change_remove(inspector, (size_t)inspector->changes.count - 1);
  BAS_ARRAY_FREE(inspector->allocator, &inspector->changes);
  ins_documents_stop(inspector);
  bas_arena_free(&inspector->listing);
  BAS_DELETE(inspector->allocator, inspector);
}

// ---- Fields ----

const spfx_field_info *ins_field_named(const spfx_type_info *type, const char *name) {
  for (uint32_t i = 0; i < type->field_count; i++) {
    if (!strcmp(type->fields[i].name, name)) return &type->fields[i];
  }
  for (uint32_t i = 0; i < type->field_count; i++) {
    for (const char *const *was = type->fields[i].was; was && *was; was++) {
      if (!strcmp(*was, name)) return &type->fields[i];
    }
  }
  return NULL;
}

// Bytes made for one field still mean the same in the other.
static bool same_shape(const spfx_field_info *a, const spfx_field_info *b) {
  if (a->kind != b->kind || a->size != b->size || a->count != b->count) return false;
  if (a->kind != SPFX_KIND_ENUM) return true;
  if (a->value_count != b->value_count) return false;
  for (uint32_t i = 0; i < a->value_count; i++) {
    if (a->values[i].value != b->values[i].value || strcmp(a->values[i].name, b->values[i].name) != 0)
      return false;
  }
  return true;
}

const spfx_field_info *ins_field_now(const spfx_world *world, const spfx_property *property) {
  const spfx_type_info *type = spfx_registry_type(spfx_world_registry(world), property->type);
  if (!type) return NULL;
  const spfx_field_info *field = ins_field_named(type, property->info->name);
  return field && same_shape(field, property->info) ? field : NULL;
}

const void *spfx_property_get(const spfx_world *world, spfx_entity entity, const spfx_property *property) {
  if (!world || !property) return NULL;
  const spfx_field_info *field = ins_field_now(world, property);
  const unsigned char *data = field ? spfx_get(world, entity, property->type) : NULL;
  return data ? data + field->offset : NULL;
}

spfx_id ins_script_of(const char *type_name) {
  return strncmp(type_name, "script:", 7) == 0 ? spfx_id_parse(type_name + 7) : (spfx_id){0};
}

// ---- Words ----

// "jump_height" reads as "Jump height".
static const char *words(bas_arena *arena, const char *name) {
  char *out = bas_arena_strdup(arena, bas_str(name));
  for (char *c = out; *c; c++) {
    if (*c == '_') *c = ' ';
  }
  if (out[0] >= 'a' && out[0] <= 'z') out[0] = (char)(out[0] - 'a' + 'A');
  return out;
}

static const char *copy_text(bas_arena *arena, const char *text) {
  return text ? bas_arena_strdup(arena, bas_str(text)) : NULL;
}

static const char *const *copy_names(bas_arena *arena, const char *const *names) {
  if (!names) return NULL;
  size_t count = 0;
  while (names[count]) count++;
  const char **out = BAS_ARENA_ARRAY(arena, const char *, count + 1);
  for (size_t i = 0; i < count; i++) out[i] = copy_text(arena, names[i]);
  return out;
}

static void copy_field(bas_arena *arena, const spfx_field_info *from, spfx_field_info *to) {
  *to = *from;
  to->name = copy_text(arena, from->name);
  to->was = copy_names(arena, from->was);
  to->asset = copy_text(arena, from->asset);
  if (!from->values) return;
  spfx_value_info *values = BAS_ARENA_ARRAY(arena, spfx_value_info, from->value_count);
  for (uint32_t i = 0; i < from->value_count; i++) {
    values[i] = (spfx_value_info){copy_text(arena, from->values[i].name),
                                  copy_names(arena, from->values[i].was), from->values[i].value};
  }
  to->values = values;
}

void ins_property_copy(bas_arena *arena, const spfx_property *from, spfx_property *to,
                       spfx_field_info *info) {
  copy_field(arena, from->info, info);
  *to = *from;
  to->info = info;
  to->component = copy_text(arena, from->component);
  to->label = copy_text(arena, from->label);
  to->key = copy_text(arena, from->key);
  to->doc = copy_text(arena, from->doc);
  to->unit = copy_text(arena, from->unit);
  to->says = copy_text(arena, from->says);
  if (!from->choices) return;
  const char **choices = BAS_ARENA_ARRAY(arena, const char *, info->value_count);
  for (uint32_t i = 0; i < info->value_count; i++) choices[i] = copy_text(arena, from->choices[i]);
  to->choices = choices;
}

// ---- Components ----

typedef struct component {
  spfx_type id;
  const spfx_type_info *type;
  const char *label;                       // "Sprite", "Player"
  const char *prefix;                      // "sprite", "script.player"
  const spfx_item_meta *meta;              // For the type's first fields, field for field.
  const spfx_script_declaration *declared; // Scripts.
} component;

// The description of a type, only if it still matches field for field.
static const spfx_item_meta *find_meta(const spfx_meta *const *metas, size_t count,
                                       const spfx_type_info *type) {
  for (size_t m = 0; m < count; m++) {
    for (uint32_t i = 0; i < metas[m]->type_count; i++) {
      const spfx_item_meta *item = &metas[m]->types[i];
      if (item->name && !strcmp(item->name, type->name) && item->field_count == type->field_count)
        return item;
    }
  }
  return NULL;
}

// The slot the scene gave the script, else the name of its file, which is the slot it would get.
static const char *script_slot(spfx_inspector *inspector, const spfx_world *world, spfx_entity entity,
                               spfx_id script) {
  char slot[128];
  spfx_at object;
  if (ins_document_object(inspector, spfx_stable_id(world, entity), &object) &&
      ins_document_slot(inspector, object, script, slot, sizeof(slot)))
    return bas_arena_strdup(&inspector->listing, bas_str(slot));
  spfx_asset_info asset;
  if (inspector->project && spfx_project_asset(inspector->project, script, &asset) && asset.path) {
    const char *name = strrchr(asset.path, '/');
    name = name ? name + 1 : asset.path;
    const char *dot = strchr(name, '.');
    return bas_arena_strdup(&inspector->listing, (spfx_str){name, dot ? (size_t)(dot - name) : strlen(name)});
  }
  return "script";
}

static component describe_component(spfx_inspector *inspector, const spfx_world *world, spfx_entity entity,
                                    spfx_type id, const spfx_type_info *type) {
  component out = {.id = id, .type = type};
  spfx_id script = ins_script_of(type->name);
  if (script.value) {
    const char *slot = script_slot(inspector, world, entity, script);
    out.label = words(&inspector->listing, slot);
    out.prefix = bas_arena_printf(&inspector->listing, "script.%s", slot);
    const spfx_type_info *base = spfx_registry_type(spfx_world_registry(world), SPFX_TYPE_SCRIPT);
    if (base) out.meta = find_meta(spfx_engine_meta, spfx_engine_meta_count, base);
    if (inspector->scripts) out.declared = spfx_script_declared(inspector->scripts, script);
    return out;
  }
  out.meta = find_meta(spfx_engine_meta, spfx_engine_meta_count, type);
  if (!out.meta) out.meta = find_meta(inspector->metas, inspector->meta_count, type);
  out.label = out.meta && out.meta->label ? out.meta->label : words(&inspector->listing, type->name);
  out.prefix = type->name;
  return out;
}

static void describe(spfx_inspector *inspector, const component *from, uint32_t index, spfx_property *out) {
  bas_arena *arena = &inspector->listing;
  const spfx_field_info *registered = &from->type->fields[index];
  spfx_field_info *info = BAS_ARENA_ARRAY(arena, spfx_field_info, 1);
  copy_field(arena, registered, info);
  *out = (spfx_property){
      .type = from->id,
      .info = info,
      .component = from->label,
      .key = bas_arena_printf(arena, "%s.%s", from->prefix, info->name),
  };

  const char *const *value_labels = NULL;
  if (from->meta && index < from->meta->field_count) {
    const spfx_field_meta *meta = &from->meta->fields[index];
    out->label = meta->label;
    out->doc = meta->doc;
    out->unit = meta->unit;
    out->says = meta->says;
    out->min = meta->min;
    out->max = meta->max;
    out->step = meta->step;
    value_labels = meta->value_labels;
  } else if (from->declared) {
    for (size_t i = 0; i < from->declared->field_count; i++) {
      const spfx_script_declared_field *field = &from->declared->fields[i];
      if (strcmp(field->name, info->name) != 0) continue;
      out->doc = copy_text(arena, field->doc);
      out->unit = copy_text(arena, field->unit);
      out->says = copy_text(arena, field->says);
      out->min = field->min;
      out->max = field->max;
      break;
    }
  }
  if (!out->label) out->label = words(arena, info->name);
  if (info->kind == SPFX_KIND_ENUM) {
    const char **choices = BAS_ARENA_ARRAY(arena, const char *, info->value_count);
    for (uint32_t i = 0; i < info->value_count; i++)
      choices[i] = value_labels ? value_labels[i] : words(arena, info->values[i].name);
    out->choices = choices;
  }
}

size_t spfx_inspect(spfx_inspector *inspector, const spfx_world *world, spfx_entity entity,
                    spfx_property *out, size_t max) {
  if (!inspector || !world || !spfx_alive(world, entity)) return 0;
  bas_arena_reset(&inspector->listing);
  const spfx_registry *registry = spfx_world_registry(world);
  size_t types = spfx_components(world, entity, NULL, 0);
  spfx_type *list = BAS_ARENA_ARRAY(&inspector->listing, spfx_type, types);
  spfx_components(world, entity, list, types);

  size_t count = 0;
  for (size_t t = 0; t < types; t++) {
    const spfx_type_info *type = spfx_registry_type(registry, list[t]);
    if (!type || !type->field_count) continue;
    component from = {0};
    for (uint32_t i = 0; i < type->field_count; i++) {
      if (type->fields[i].flags & (SPFX_FIELD_HIDDEN | SPFX_FIELD_TRANSIENT)) continue;
      if (count < max) {
        if (!from.type) from = describe_component(inspector, world, entity, list[t], type);
        describe(inspector, &from, i, &out[count]);
      }
      count++;
    }
  }
  return count;
}
