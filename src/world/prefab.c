// Prefabs: a checked blob converted to the registry's current layouts, and the entities made from it.
#include "world/wld_cooked.h"

#include <stdio.h>

// One type's rows, ready to be copied into a pool.
typedef struct prefab_column {
  spfx_type type;  // Zero for a tag the registry has not seen yet: instantiating declares it.
  const char *tag; // Its name then; else NULL.
  uint32_t size, rows;
  uint32_t *entities; // Indices into the prefab.
  unsigned char *data;
  uint32_t *links; // Offsets of the entity references in a row; each holds an index + 1.
  uint32_t link_count;
} prefab_column;

// A kind of asset, such as "image". Lists taken from a prefab point at these, so they outlive its bindings.
typedef struct prefab_kind {
  const char *text;
  struct prefab_kind *next;
} prefab_kind;

// Everything that depends on the registry. Made again when a layout changes.
typedef struct prefab_binding {
  bas_arena arena;
  uint32_t epoch;
  prefab_column *columns;
  uint32_t column_count;
  spfx_asset_use *assets;
  size_t asset_count;
  const char **unknown; // Types with data that the registry did not have.
  uint32_t unknown_count;
} prefab_binding;

struct spfx_prefab {
  spfx_allocator allocator;
  const spfx_registry *registry;
  unsigned char *bytes; // Our own copy; the view points into it.
  size_t size;
  uint64_t identity; // What the ids of instances are derived from. Never zero.
  bas_arena arena;   // The view and `made`.
  ckd_view view;
  spfx_entity *made; // Scratch for instantiating: the handle of each entity.
  prefab_kind *kinds;
  prefab_binding binding;
};

// ---- Binding to a registry ----

typedef struct binder {
  const spfx_registry *registry;
  const ckd_view *view;
  ckd_log *log;
  prefab_binding *out;
  spfx_prefab *prefab;
  bas_map assets; // Ids already listed.
  BAS_ARRAY(spfx_asset_use) uses;
} binder;

// The type that was called `name` before it was renamed, or zero.
static spfx_type find_renamed(const spfx_registry *registry, const char *name) {
  for (spfx_type t = 0; (t = spfx_registry_next(registry, t)) != 0;) {
    const char *const *was = wld_type_info(registry, t)->was;
    for (; was && *was; was++) {
      if (!strcmp(*was, name)) return t;
    }
  }
  return 0;
}

// What a type of the blob is here. Neither: unknown, and its column is left out.
typedef struct type_match {
  spfx_type type;
  bool new_tag;
} type_match;

static type_match *match_types(binder *b) {
  const ckd_view *view = b->view;
  bas_arena *arena = &b->out->arena;
  type_match *types = BAS_ARENA_ARRAY(arena, type_match, view->type_count);
  bool *taken = BAS_ARENA_ARRAY(arena, bool, SPFX_MAX_TYPES);
  b->out->unknown = BAS_ARENA_ARRAY(arena, const char *, view->type_count);
  for (uint32_t i = 0; i < view->type_count; i++) {
    types[i].type = spfx_registry_find(b->registry, view->types[i].info.name);
    taken[types[i].type] = true;
  }
  for (uint32_t i = 0; i < view->type_count; i++) {
    const char *name = view->types[i].info.name;
    if (types[i].type) continue;
    spfx_type renamed = find_renamed(b->registry, name);
    if (renamed && !taken[renamed]) {
      types[i].type = renamed;
      taken[renamed] = true;
      continue;
    }
    // Nothing but its name is needed to have a tag, and no script or module would ever declare it.
    if (!renamed && !view->types[i].info.size) {
      types[i].new_tag = true;
      continue;
    }
    b->out->unknown[b->out->unknown_count++] = name;
    if (!view->types[i].rows) continue;
    if (renamed)
      ckd_warn(b->log, (spfx_id){0}, "cooked.unknown-type", "Cook the scene again from its project.",
               "The type \"%s\" is now called \"%s\", which this scene has too. Its %u uses were left out.",
               name, wld_type_info(b->registry, renamed)->name, view->types[i].rows);
    else
      ckd_warn(b->log, (spfx_id){0}, "cooked.unknown-type",
               "Add the script or module that declares it, or remove it from the scene.",
               "There is no type called \"%s\". Its %u uses were left out.", name, view->types[i].rows);
  }
  return types;
}

// The prefab's own copy: the registry's text goes away when the type is replaced.
static const char *keep_kind(spfx_prefab *prefab, const char *text) {
  for (const prefab_kind *kind = prefab->kinds; kind; kind = kind->next)
    if (!strcmp(kind->text, text)) return kind->text;
  prefab_kind *kind = bas_arena_alloc(&prefab->arena, sizeof(prefab_kind));
  *kind = (prefab_kind){bas_arena_strdup(&prefab->arena, bas_str(text)), prefab->kinds};
  prefab->kinds = kind;
  return kind->text;
}

static void list_asset(binder *b, spfx_id id, const char *kind) {
  if (!id.value || bas_map_get(&b->assets, id.value, NULL)) return;
  bas_map_set(&b->assets, id.value, 1);
  spfx_asset_use use = {id, keep_kind(b->prefab, kind)};
  BAS_PUSH(b->assets.allocator, &b->uses, use);
}

// Checks the entity references of a converted row and lists its assets.
static void finish_row(binder *b, const spfx_type_info *info, const ckd_entity *entity, unsigned char *row) {
  for (uint32_t f = 0; f < info->field_count; f++) {
    const spfx_field_info *field = &info->fields[f];
    if (field->kind != SPFX_KIND_ENTITY && field->kind != SPFX_KIND_ASSET) continue;
    for (uint32_t i = 0; i < wld_field_count(field); i++) {
      unsigned char *at = row + field->offset + (size_t)i * 8;
      uint64_t value;
      memcpy(&value, at, 8);
      if (field->kind == SPFX_KIND_ASSET) {
        list_asset(b, (spfx_id){value}, field->asset);
      } else if (value > b->view->entity_count) {
        memset(at, 0, 8);
        ckd_warn(b->log, entity->id, "cooked.reference", "Choose the entity again in the scene.",
                 "\"%s\" of \"%s\" on \"%s\" points at an entity that is not in this scene.", field->name,
                 info->name, wld_shorten(entity->name).text);
      }
    }
  }
}

static void bind_new_tag(binder *b, const ckd_type *from, prefab_column *column) {
  *column = (prefab_column){.tag = from->info.name, .rows = from->rows};
  column->entities = bas_arena_alloc(&b->out->arena, (size_t)from->rows * sizeof(uint32_t));
  memcpy(column->entities, from->entities, (size_t)from->rows * sizeof(uint32_t));
}

static void bind_column(binder *b, const ckd_type *from, spfx_type type, prefab_column *column) {
  const spfx_type_info *to = wld_type_info(b->registry, type);
  bas_arena *arena = &b->out->arena;
  *column = (prefab_column){.type = type, .size = to->size, .rows = from->rows};
  column->entities = bas_arena_alloc(arena, (size_t)from->rows * sizeof(uint32_t));
  memcpy(column->entities, from->entities, (size_t)from->rows * sizeof(uint32_t));
  column->data = bas_arena_alloc_zero(arena, (size_t)from->rows * to->size);
  for (uint32_t f = 0; f < to->field_count; f++)
    column->link_count += to->fields[f].kind == SPFX_KIND_ENTITY ? wld_field_count(&to->fields[f]) : 0;
  column->links = BAS_ARENA_ARRAY(arena, uint32_t, column->link_count);
  uint32_t links = 0;
  for (uint32_t f = 0; f < to->field_count; f++) {
    const spfx_field_info *field = &to->fields[f];
    for (uint32_t i = 0; field->kind == SPFX_KIND_ENTITY && i < wld_field_count(field); i++)
      column->links[links++] = field->offset + i * field->size;
  }

  // What a run-time-only field held belongs to a run that is over, and must not be believed.
  wld_plan *plan = wld_plan_make_without(arena->allocator, &from->info, to, SPFX_FIELD_TRANSIENT);
  uint32_t next = 0;
  for (const spfx_field_info *gone; (gone = wld_plan_dropped(plan, &next)) != NULL;)
    ckd_warn(b->log, (spfx_id){0}, "cooked.unknown-field",
             "If it was renamed, list its old name under \"was\". If not, cook the scene again.",
             "\"%s\" no longer has a field called \"%s\". Its values were left out.", to->name, gone->name);

  wld_convert_report first = {0};
  uint32_t first_row = 0, lost = 0;
  for (uint32_t i = 0; i < from->rows; i++) {
    unsigned char *row = column->data + (size_t)i * to->size;
    wld_convert_report report = {0};
    if (to->defaults) memcpy(row, to->defaults, to->size);
    if (to->size) wld_plan_apply(plan, from->data + (size_t)i * from->info.size, row, &report);
    if (report.lost && !lost) first = report, first_row = i;
    lost += report.lost;
    if (to->size) finish_row(b, to, &b->view->entities[column->entities[i]], row);
  }
  wld_plan_free(plan);
  if (!lost) return;
  const ckd_entity *entity = &b->view->entities[column->entities[first_row]];
  char more[64] = "";
  if (lost > 1) snprintf(more, sizeof(more), " %u other values of this type changed too.", lost - 1);
  ckd_warn(b->log, entity->id, "cooked.value", "Set it again in the scene and save.",
           "\"%s\" of \"%s\" on \"%s\" held %s and %s.%s", first.first_field, to->name,
           wld_shorten(entity->name).text, first.first_value, first.first_fate, more);
}

// Converts every column to the registry's layouts. False, after one error, if the result would be too large
// or the blob gives an entity a second transform.
static bool bind_prefab(spfx_prefab *prefab, ckd_log *log, prefab_binding *out) {
  const spfx_registry *registry = prefab->registry;
  const ckd_view *view = &prefab->view;
  spfx_allocator a = wld_registry_allocator(registry);
  *out = (prefab_binding){.epoch = wld_registry_layout_epoch(registry)};
  bas_arena_init(&out->arena, a, 4096);
  binder b = {.registry = registry, .view = view, .log = log, .out = out, .prefab = prefab};
  type_match *types = match_types(&b);
  uint64_t bytes = 0;
  for (uint32_t i = 0; i < view->type_count; i++) {
    if (types[i].type == SPFX_TYPE_TRANSFORM) {
      ckd_error(log, "cooked.damaged", "Cook the scene again from its project.",
                "This cooked scene is damaged: it stores transforms as components.");
      bas_arena_free(&out->arena);
      return false;
    }
    if (types[i].type) bytes += (uint64_t)view->types[i].rows * wld_type_info(registry, types[i].type)->size;
  }
  if (bytes > CKD_MAX_DATA) {
    ckd_error(log, "cooked.too-big", "Split the scene into smaller ones.",
              "The components of this scene need %llu MiB. The limit is 512 MiB.",
              (unsigned long long)(bytes >> 20));
    bas_arena_free(&out->arena);
    return false;
  }
  bas_map_init(&b.assets, a);
  out->columns = BAS_ARENA_ARRAY(&out->arena, prefab_column, view->type_count);
  for (uint32_t i = 0; i < view->type_count; i++) {
    const ckd_type *from = &view->types[i];
    if (!from->rows || !(types[i].type || types[i].new_tag)) continue;
    prefab_column *column = &out->columns[out->column_count++];
    if (types[i].new_tag)
      bind_new_tag(&b, from, column);
    else
      bind_column(&b, from, types[i].type, column);
  }
  out->asset_count = (size_t)b.uses.count;
  out->assets = BAS_ARENA_ARRAY(&out->arena, spfx_asset_use, b.uses.count);
  if (b.uses.count) memcpy(out->assets, b.uses.items, sizeof(spfx_asset_use) * (size_t)b.uses.count);
  BAS_ARRAY_FREE(a, &b.uses);
  bas_map_free(&b.assets);
  return true;
}

// ---- Loading ----

spfx_prefab *spfx_prefab_load(const spfx_registry *registry, spfx_bytes data, spfx_diag_sink diag) {
  spfx_allocator a = wld_registry_allocator(registry);
  ckd_log log = {.sink = diag};
  spfx_prefab *prefab = BAS_NEW(a, spfx_prefab);
  prefab->allocator = a;
  prefab->registry = registry;
  bas_arena_init(&prefab->arena, a, 4096);
  // More than the limit is refused by the check of the header, which needs no copy.
  if (data.len && data.len <= CKD_MAX_BYTES) {
    prefab->bytes = bas_alloc(a, data.len);
    prefab->size = data.len;
    memcpy(prefab->bytes, data.ptr, data.len);
    data.ptr = prefab->bytes;
  }
  bool good =
      ckd_check(data, &prefab->arena, &log, &prefab->view) && bind_prefab(prefab, &log, &prefab->binding);
  ckd_log_end(&log);
  if (!good) {
    spfx_prefab_destroy(prefab);
    return NULL;
  }
  prefab->made = BAS_ARENA_ARRAY(&prefab->arena, spfx_entity, prefab->view.entity_count);
  uint64_t identity = prefab->view.asset.value;
  if (!identity) identity = bas_hash(prefab->bytes, prefab->size, 0);
  prefab->identity = identity ? identity : 1;
  return prefab;
}

void spfx_prefab_destroy(spfx_prefab *prefab) {
  if (!prefab) return;
  spfx_allocator a = prefab->allocator;
  bas_arena_free(&prefab->binding.arena);
  bas_arena_free(&prefab->arena);
  bas_free(a, prefab->bytes, prefab->size);
  BAS_DELETE(a, prefab);
}

size_t spfx_prefab_assets(const spfx_prefab *prefab, spfx_asset_use *out, size_t max) {
  if (!prefab) return 0;
  size_t count = prefab->binding.asset_count;
  if (out && max && count) memcpy(out, prefab->binding.assets, sizeof(*out) * BAS_MIN(count, max));
  return count;
}

// ---- Instantiating ----

typedef struct rebind_sink {
  const spfx_world *world;
  const char *file;
  int line;
} rebind_sink;

static void report_rebind(void *user, const spfx_diag *diag) {
  const rebind_sink *to = user;
  wld_report_always(to->world, diag->code, (spfx_entity){0}, to->file, to->line, diag->hint, "%s",
                    diag->message);
}

static bool binding_is_current(const spfx_prefab *prefab) {
  const prefab_binding *binding = &prefab->binding;
  if (binding->epoch != wld_registry_layout_epoch(prefab->registry)) return false;
  // A script that was missing when the scene was loaded may be there now.
  for (uint32_t i = 0; i < binding->unknown_count; i++) {
    if (spfx_registry_find(prefab->registry, binding->unknown[i])) return false;
  }
  // So may a component with data that has the name of a tag.
  for (uint32_t c = 0; c < binding->column_count; c++) {
    const prefab_column *column = &binding->columns[c];
    if (column->type) continue;
    spfx_type type = spfx_registry_find(prefab->registry, column->tag);
    if (type && wld_type_info(prefab->registry, type)->size) return false;
  }
  return true;
}

static bool rebind(const spfx_world *w, spfx_prefab *prefab, const char *file, int line) {
  if (binding_is_current(prefab)) return true;
  rebind_sink to = {w, file, line};
  ckd_log log = {.sink = {report_rebind, &to}, .asset = prefab->view.asset};
  prefab_binding fresh;
  bool good = bind_prefab(prefab, &log, &fresh);
  ckd_log_end(&log);
  if (!good) return false;
  bas_arena_free(&prefab->binding.arena);
  prefab->binding = fresh;
  return true;
}

// Which stable ids an instance gets: docs/modules/world.md, section 17.
typedef struct id_source {
  bool keep;     // The blob's own.
  bool all;      // Entities without an id in the blob get one too.
  uint64_t a, b; // What new ids are derived from.
} id_source;

static id_source choose_ids(spfx_world *w, const spfx_prefab *prefab, spfx_id wanted) {
  uint64_t times = 0;
  bas_map_get(&w->instances, prefab->identity, &times);
  bas_map_set(&w->instances, prefab->identity, times + 1);
  // A wanted id that is taken is refused by the spawn, and the others must not depend on it either.
  if (wanted.value && !bas_map_get(&w->stable, wanted.value, NULL))
    return (id_source){.all = true, .a = wanted.value, .b = prefab->identity};
  id_source ids = {.keep = true, .a = prefab->identity, .b = times};
  for (uint32_t i = 0; ids.keep && i < prefab->view.entity_count; i++)
    ids.keep = !bas_map_get(&w->stable, prefab->view.entities[i].id.value, NULL);
  return ids;
}

static spfx_id stable_id_for(const spfx_world *w, const id_source *ids, const ckd_entity *entity,
                             uint32_t index) {
  if (ids->keep || (!entity->id.value && !ids->all)) return entity->id;
  uint64_t key[5] = {ids->a, ids->b, entity->id.value, entity->id.value ? 0 : index + 1u, 0};
  uint64_t id;
  do {
    id = bas_hash(key, sizeof(key), 0);
    key[4]++;
  } while (!id || bas_map_get(&w->stable, id, NULL));
  return (spfx_id){id};
}

static bool is_zero(spfx_vec3 v) {
  return v.x == 0 && v.y == 0 && v.z == 0;
}

static spfx_entity spawn_one(spfx_world *w, const spfx_prefab *prefab, uint32_t index, const id_source *ids,
                             const spfx_spawn_desc *over, const char *file, int line) {
  const ckd_entity *entity = &prefab->view.entities[index];
  spfx_spawn_desc desc = {.name = *entity->name ? entity->name : NULL,
                          .position = entity->local.position,
                          .rotation = entity->local.rotation,
                          .scale = entity->local.scale,
                          .off = entity->off};
  if (entity->parent) desc.parent = prefab->made[entity->parent - 1];
  if (index == 0 && over) {
    if (over->name) desc.name = over->name;
    desc.parent = over->parent;
    if (!is_zero(over->position)) desc.position = over->position;
    if (!is_zero(over->rotation)) desc.rotation = over->rotation;
    if (!is_zero(over->scale)) desc.scale = over->scale;
    desc.off |= over->off;
    memcpy(desc.tags, over->tags, sizeof(desc.tags));
    desc.stable_id = over->stable_id;
  }
  if (!desc.stable_id.value) desc.stable_id = stable_id_for(w, ids, entity, index);
  spfx_entity e = spfx_spawn_at(w, &desc, file, line);
  // Spawning reads a zero scale as "not given", but the scene means it.
  if (e.id && is_zero(desc.scale)) spfx_transform_edit_at(w, e, file, line)->scale = (spfx_vec3){0};
  return e;
}

static void add_column(spfx_world *w, const spfx_prefab *prefab, const prefab_column *column) {
  if (!column->type) return; // There was no room for another tag. spfx_tag said so.
  for (uint32_t i = 0; i < column->rows; i++) {
    void *row = wld_component_put(w, wld_slot_of(prefab->made[column->entities[i]]), column->type);
    if (!column->size) continue;
    memcpy(row, column->data + (size_t)i * column->size, column->size);
    for (uint32_t k = 0; k < column->link_count; k++) {
      unsigned char *at = (unsigned char *)row + column->links[k];
      uint64_t index;
      memcpy(&index, at, 8);
      if (index) memcpy(at, &prefab->made[index - 1], 8);
    }
  }
}

spfx_entity spfx_instantiate_at(spfx_world *w, spfx_prefab *prefab, const spfx_spawn_desc *desc,
                                const char *file, int line) {
  const spfx_entity none = {0};
  if (!prefab) {
    wld_report(w, "prefab.missing", none, file, line, "Check that spfx_prefab_load did not return NULL.",
               "%s wanted to place a prefab that was not loaded.", wld_site_text(w, file, line).text);
    return none;
  }
  if (prefab->registry != w->registry) {
    wld_report(w, "prefab.registry", none, file, line, "Load the prefab with spfx_world_registry(world).",
               "%s wanted to place a prefab that was loaded for another world's types.",
               wld_site_text(w, file, line).text);
    return none;
  }
  const ckd_view *view = &prefab->view;
  uint32_t parent;
  uint32_t above =
      desc && desc->parent.id && wld_find(w, desc->parent, &parent) ? wld_record_at(w, parent)->depth : 0;
  if (!view->entity_count || !rebind(w, prefab, file, line)) return none;
  // Everything that could stop it halfway is asked first, so it creates all or nothing.
  if (above + view->depth > SPFX_MAX_DEPTH) {
    wld_report(w, "prefab.depth", desc->parent, file, line, "Give it a parent higher up in the tree.",
               "%s wanted to place a prefab where its entities would be more than %u levels deep.",
               wld_site_text(w, file, line).text, SPFX_MAX_DEPTH);
    return none;
  }
  if (!wld_entities_fit(w, view->entity_count)) {
    wld_report(w, "prefab.full", none, file, line, "Despawn entities that are no longer needed.",
               "%s wanted to place a prefab, but the world is full.", wld_site_text(w, file, line).text);
    return none;
  }
  for (uint32_t c = 0; c < prefab->binding.column_count; c++) {
    prefab_column *column = &prefab->binding.columns[c];
    if (!column->type) column->type = spfx_tag(w, column->tag);
    if (column->type) wld_pools_reserve(w, column->type, column->rows);
  }

  id_source ids = choose_ids(w, prefab, desc ? desc->stable_id : (spfx_id){0});
  for (uint32_t i = 0; i < view->entity_count; i++)
    prefab->made[i] = spawn_one(w, prefab, i, &ids, desc, file, line);
  for (uint32_t c = 0; c < prefab->binding.column_count; c++)
    add_column(w, prefab, &prefab->binding.columns[c]);
  return prefab->made[0];
}
