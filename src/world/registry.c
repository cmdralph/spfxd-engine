#include "world/wld_registry.h"

#define REG_FIRST_PROJECT 128u
#define REG_FIRST_RUNTIME 1024u

struct spfx_registry {
  spfx_allocator allocator;
  spfx_diag_sink diag;
  reg_type *types[SPFX_MAX_TYPES];
  bas_map names;                 // Hash of a name -> the first type of that hash.
  BAS_ARRAY(reg_event *) events; // Indexed by id.
  BAS_ARRAY(reg_function *) functions;
  spfx_world *worlds;
  uint32_t epoch;
  uint8_t last_serial;
  int engine_functions; // The first this many of `functions` are the engine's.
  bool engine_ready;    // From here on the engine's own types are fixed.
};

// ---- Names ----

static uint64_t name_key(const char *name) {
  uint64_t hash = bas_hash_str(bas_str(name));
  return hash ? hash : 1;
}

static void names_insert(spfx_registry *r, reg_type *t) {
  uint64_t key = name_key(t->info.name), first = 0;
  bas_map_get(&r->names, key, &first);
  t->next = (spfx_type)first;
  bas_map_set(&r->names, key, t->info.id);
}

static void names_rebuild(spfx_registry *r) {
  bas_map_clear(&r->names);
  for (uint32_t i = 1; i < SPFX_MAX_TYPES; i++)
    if (r->types[i]) names_insert(r, r->types[i]);
}

spfx_type spfx_registry_find(const spfx_registry *r, const char *name) {
  uint64_t id = 0;
  if (!name || !bas_map_get(&r->names, name_key(name), &id)) return 0;
  while (id && strcmp(r->types[id]->info.name, name) != 0) id = r->types[id]->next;
  return (spfx_type)id;
}

spfx_type wld_type_renamed_from(const spfx_registry *r, const char *name) {
  for (uint32_t id = 1; id < SPFX_MAX_TYPES; id++) {
    const char *const *was = r->types[id] ? r->types[id]->info.was : NULL;
    for (; was && *was; was++)
      if (!strcmp(*was, name)) return (spfx_type)id;
  }
  return 0;
}

// ---- Adding a schema: check everything, then change everything ----

typedef struct reg_batch {
  bas_arena arena;
  reg_type **types;
  spfx_type *old; // The registered type each one replaces, or 0.
  uint32_t type_count;
  reg_event **events;
  uint32_t event_count;
  reg_function **functions;
  uint32_t function_count;
  uint8_t *matched, *claimed; // By type id: replaced by this batch; wanted by this batch.
  spfx_type *remap;           // The new id of every registered type.
  spfx_event_type *events_to; // The new id of every registered event; 0 for one that ends.
  bool moves, changes;        // Ids move. A layout, name or id of something registered changes.
  bool events_move;           // An event gets another id or ends.
  bool rebinds;               // Data read from a file would end up differently.
} reg_batch;

static bool batch_make(const spfx_registry *r, const spfx_schema *s, reg_batch *b) {
  if (s->type_count > SPFX_MAX_TYPES || s->event_count > SPFX_MAX_TYPES || s->function_count > SPFX_MAX_TYPES)
    return reg_fail(r->diag, NULL, "A schema has more than %u types, events or functions.", SPFX_MAX_TYPES);
  b->types = BAS_ARENA_ARRAY(&b->arena, reg_type *, s->type_count);
  b->old = BAS_ARENA_ARRAY(&b->arena, spfx_type, s->type_count);
  b->events = BAS_ARENA_ARRAY(&b->arena, reg_event *, s->event_count);
  b->functions = BAS_ARENA_ARRAY(&b->arena, reg_function *, s->function_count);
  b->matched = BAS_ARENA_ARRAY(&b->arena, uint8_t, SPFX_MAX_TYPES);
  b->claimed = BAS_ARENA_ARRAY(&b->arena, uint8_t, SPFX_MAX_TYPES);
  b->remap = BAS_ARENA_ARRAY(&b->arena, spfx_type, SPFX_MAX_TYPES);
  b->events_to = BAS_ARENA_ARRAY(&b->arena, spfx_event_type, SPFX_MAX_TYPES);
  for (uint32_t i = 0; i < SPFX_MAX_TYPES; i++) b->remap[i] = b->events_to[i] = (spfx_type)i;
  for (; b->type_count < s->type_count; b->type_count++)
    if (!(b->types[b->type_count] = reg_make_type(r->allocator, r->diag, &s->types[b->type_count])))
      return false;
  for (; b->event_count < s->event_count; b->event_count++)
    if (!(b->events[b->event_count] = reg_make_event(r->allocator, r->diag, &s->events[b->event_count])))
      return false;
  for (; b->function_count < s->function_count; b->function_count++)
    if (!(b->functions[b->function_count] =
              reg_make_function(r->allocator, r->diag, &s->functions[b->function_count])))
      return false;
  for (uint32_t i = 0; i < b->type_count; i++)
    for (uint32_t k = 0; k < i; k++)
      if (reg_same_text(b->types[i]->info.name, b->types[k]->info.name))
        return reg_fail(r->diag, NULL, "A schema has two types named \"%s\".", b->types[i]->info.name);
  for (uint32_t i = 0; i < b->event_count; i++)
    for (uint32_t k = 0; k < i; k++)
      if (reg_same_text(b->events[i]->info.name, b->events[k]->info.name) ||
          b->events[i]->info.id == b->events[k]->info.id)
        return reg_fail(r->diag, NULL, "The events \"%s\" and \"%s\" share a name or an id.",
                        b->events[k]->info.name, b->events[i]->info.name);
  return true;
}

// Finds what each type replaces: the one of the same name or, failing that, of an earlier name.
static void batch_match(const spfx_registry *r, reg_batch *b) {
  for (uint32_t i = 0; i < b->type_count; i++) {
    b->old[i] = spfx_registry_find(r, b->types[i]->info.name);
    b->matched[b->old[i]] = 1;
  }
  for (uint32_t i = 0; i < b->type_count; i++) {
    const char *const *was = b->types[i]->info.was;
    for (; !b->old[i] && was && *was; was++) {
      spfx_type found = spfx_registry_find(r, *was);
      if (!found || found < REG_FIRST_PROJECT || b->matched[found]) continue;
      b->old[i] = found;
      b->matched[found] = 1;
    }
  }
}

static spfx_type free_runtime_id(const spfx_registry *r, const uint8_t *claimed) {
  for (uint32_t id = REG_FIRST_RUNTIME; id < SPFX_MAX_TYPES; id++)
    if (!r->types[id] && !(claimed && claimed[id])) return (spfx_type)id;
  return 0;
}

static bool check_id(const spfx_registry *r, const reg_batch *b, uint32_t i) {
  const spfx_type_info *info = &b->types[i]->info, *old = wld_type_info(r, b->old[i]);
  uint32_t id = info->id;
  if (!r->engine_ready)
    return (id && id < REG_FIRST_PROJECT) ||
           reg_fail(r->diag, NULL, "The engine type \"%s\" needs an id.", info->name);
  if ((id && id < REG_FIRST_PROJECT) || (old && old->id < REG_FIRST_PROJECT)) {
    if (old && (!id || id == old->id) && reg_same_text(old->name, info->name) && reg_same_layout(old, info) &&
        reg_same_binding(old, info))
      return true;
    return reg_fail(r->diag, "Choose another name.",
                    "\"%s\" can't be registered: its name or id belongs to the engine.", info->name);
  }
  if (id >= SPFX_MAX_TYPES || (id >= REG_FIRST_RUNTIME && !(old && old->id == id)))
    return reg_fail(r->diag, "Leave the id zero.", "\"%s\" asks for an id that only the registry gives out.",
                    info->name);
  return true;
}

// Settles every id. Project ids follow the order of names, so between two builds of a module they move.
static bool batch_place(const spfx_registry *r, reg_batch *b) {
  const char *full = "\"%s\" can't be registered: there are already %u types.";
  batch_match(r, b);
  for (uint32_t i = 0; i < b->type_count; i++) {
    if (!check_id(r, b, i)) return false;
    spfx_type id = b->types[i]->info.id;
    if (id && b->claimed[id]) return reg_fail(r->diag, NULL, "Two types of a schema have the id %u.", id);
    b->claimed[id] = 1;
  }
  for (uint32_t i = 0; i < b->type_count; i++) {
    spfx_type_info *info = &b->types[i]->info;
    if (!info->id) {
      info->id = b->old[i] && !b->claimed[b->old[i]] ? b->old[i] : free_runtime_id(r, b->claimed);
      if (!info->id) return reg_fail(r->diag, "Use fewer tags.", full, info->name, SPFX_MAX_TYPES);
      b->claimed[info->id] = 1;
    }
    const spfx_type_info *old = wld_type_info(r, b->old[i]);
    if (!old) {
      // Files may know it by an earlier name, or mean it by a name that another type was bound under.
      b->rebinds |= (info->was && *info->was) || (r->engine_ready && wld_type_renamed_from(r, info->name));
      continue;
    }
    b->rebinds |= reg_same_layout(old, info) && !reg_same_binding(old, info);
    b->remap[old->id] = info->id;
    b->moves |= old->id != info->id;
    b->changes |= old->id != info->id || !reg_same_text(old->name, info->name) || !reg_same_layout(old, info);
  }
  // A type that left the project may still hold an id the new build uses. It keeps its data under another.
  for (uint32_t id = REG_FIRST_PROJECT; id < SPFX_MAX_TYPES; id++) {
    if (!b->claimed[id] || !r->types[id] || b->matched[id]) continue;
    b->remap[id] = free_runtime_id(r, b->claimed);
    if (!b->remap[id])
      return reg_fail(r->diag, "Use fewer tags.", full, r->types[id]->info.name, SPFX_MAX_TYPES);
    b->claimed[b->remap[id]] = 2; // Not wanted by a type of the batch, but no longer free.
    b->moves = b->changes = true;
  }
  return true;
}

// Events are matched by name, as types are. One whose id is taken by an event of another name ends.
static void batch_match_events(const spfx_registry *r, reg_batch *b) {
  for (int k = 0; k < r->events.count; k++) {
    const reg_event *old = r->events.items[k];
    if (!old) continue;
    for (uint32_t i = 0; i < b->event_count; i++)
      if (b->events[i]->info.id == k) b->events_to[k] = 0;
    for (uint32_t i = 0; i < b->event_count; i++)
      if (reg_same_text(old->info.name, b->events[i]->info.name)) b->events_to[k] = b->events[i]->info.id;
    b->events_move |= b->events_to[k] != k;
  }
}

static bool batch_check_events(const spfx_registry *r, reg_batch *b) {
  for (uint32_t i = 0; i < b->event_count; i++) {
    const spfx_event_info *info = &b->events[i]->info;
    for (int k = 0; k < r->events.count; k++) {
      const reg_event *old = r->events.items[k];
      if (!old || (old->info.id != info->id && !reg_same_text(old->info.name, info->name))) continue;
      if (old->info.id == info->id && reg_same_payload(&old->info, info)) continue;
      if (r->engine_ready && old->info.id < REG_FIRST_PROJECT)
        return reg_fail(r->diag, "Choose another name.",
                        "The event \"%s\" can't be registered: its name or id belongs to the engine.",
                        info->name);
      b->changes = true;
    }
  }
  batch_match_events(r, b);
  return true;
}

static bool batch_check_functions(const spfx_registry *r, const reg_batch *b) {
  for (uint32_t i = 0; i < b->function_count; i++) {
    const spfx_function_info *info = &b->functions[i]->info;
    for (int k = 0; k < r->engine_functions; k++) {
      const spfx_function_info *own = &r->functions.items[k]->info;
      if (reg_same_text(own->name, info->name) && !reg_same_function(own, info))
        return reg_fail(r->diag, "Choose another name.",
                        "The function \"%s\" can't be registered: its name belongs to the engine.",
                        info->name);
    }
  }
  return true;
}

static void convert_worlds(spfx_registry *r, const spfx_type_info *from, const spfx_type_info *to) {
  if (reg_same_layout(from, to)) return;
  wld_plan *plan = wld_plan_make(r->allocator, from, to);
  if (from->size != to->size || !wld_plan_is_copy(plan))
    for (spfx_world *w = r->worlds; w; w = w->next_in_registry)
      if (w->pools[from->id]) wld_pool_convert(w, from->id, plan, to);
  wld_plan_free(plan);
}

static void commit_types(spfx_registry *r, reg_batch *b) {
  bool replaces = false;
  for (uint32_t i = 0; i < b->type_count; i++) {
    if (!b->old[i]) continue;
    replaces = true;
    convert_worlds(r, &r->types[b->old[i]]->info, &b->types[i]->info);
  }
  if (b->moves)
    for (spfx_world *w = r->worlds; w; w = w->next_in_registry) wld_pools_rekey(w, b->remap);
  for (uint32_t i = 0; i < b->type_count; i++) {
    if (!b->old[i]) continue;
    reg_free_type(r->types[b->old[i]]);
    r->types[b->old[i]] = NULL;
  }
  // Only types that were pushed aside are left at a remapped id. Their new ids are free ones.
  for (uint32_t id = REG_FIRST_PROJECT; b->moves && id < SPFX_MAX_TYPES; id++) {
    reg_type *t = r->types[id];
    if (!t || b->remap[id] == id || t->info.id != id) continue;
    r->types[id] = NULL;
    t->info.id = b->remap[id];
    r->types[t->info.id] = t;
  }
  for (uint32_t i = 0; i < b->type_count; i++) {
    r->types[b->types[i]->info.id] = b->types[i];
    if (!replaces && !b->moves) names_insert(r, b->types[i]);
  }
  if (replaces || b->moves) names_rebuild(r);
}

// Queued events go if what they hold no longer fits, and subscriptions follow their event or end with it.
static void commit_events(spfx_registry *r, reg_batch *b) {
  for (int k = 0; k < r->events.count; k++) {
    reg_event *old = r->events.items[k];
    if (!old) continue;
    spfx_event_type to = b->events_to[k];
    bool keeps = to != 0;
    for (uint32_t i = 0; keeps && i < b->event_count; i++)
      if (b->events[i]->info.id == to) keeps = reg_same_payload(&old->info, &b->events[i]->info);
    for (spfx_world *w = r->worlds; !keeps && w; w = w->next_in_registry)
      wld_events_drop(w, (spfx_event_type)k);
  }
  for (spfx_world *w = r->worlds; b->events_move && w; w = w->next_in_registry)
    wld_events_rekey(w, b->events_to);
  for (int k = 0; k < r->events.count; k++) {
    reg_event *old = r->events.items[k];
    if (!old) continue;
    for (uint32_t i = 0; i < b->event_count; i++) {
      const spfx_event_info *made = &b->events[i]->info;
      if (made->id != k && !reg_same_text(made->name, old->info.name)) continue;
      reg_free_event(old);
      r->events.items[k] = NULL;
      break;
    }
  }
  for (uint32_t i = 0; i < b->event_count; i++) {
    while (r->events.count <= b->events[i]->info.id) BAS_PUSH(r->allocator, &r->events, NULL);
    r->events.items[b->events[i]->info.id] = b->events[i];
  }
}

static void commit_functions(spfx_registry *r, reg_batch *b) {
  for (uint32_t i = 0; i < b->function_count; i++) {
    int k = 0;
    while (k < r->functions.count &&
           !reg_same_text(r->functions.items[k]->info.name, b->functions[i]->info.name))
      k++;
    if (k == r->functions.count) {
      BAS_PUSH(r->allocator, &r->functions, b->functions[i]);
    } else {
      reg_free_function(r->functions.items[k]);
      r->functions.items[k] = b->functions[i];
    }
  }
}

// `first`, if given, receives the id of the schema's first type: its name may not outlive the change.
static bool add_schema(spfx_registry *r, const spfx_schema *schema, spfx_type *first) {
  reg_batch b = {0};
  bas_arena_init(&b.arena, r->allocator, 0);
  bool ok = batch_make(r, schema, &b) && batch_place(r, &b) && batch_check_events(r, &b) &&
            batch_check_functions(r, &b);
  if (ok && b.changes)
    for (const spfx_world *w = r->worlds; ok && w; w = w->next_in_registry)
      if (w->phase != WLD_IDLE)
        ok = reg_fail(r->diag, "Register it between ticks and frames.",
                      "\"%s\" can't change while a world is inside a tick or a frame.",
                      b.type_count ? b.types[0]->info.name : b.events[0]->info.name);
  if (ok) {
    commit_types(r, &b);
    commit_events(r, &b);
    commit_functions(r, &b);
    r->epoch += b.changes || b.rebinds;
    if (first && b.type_count) *first = b.types[0]->info.id;
  } else {
    for (uint32_t i = 0; i < b.type_count; i++) reg_free_type(b.types[i]);
    for (uint32_t i = 0; i < b.event_count; i++) reg_free_event(b.events[i]);
    for (uint32_t i = 0; i < b.function_count; i++) reg_free_function(b.functions[i]);
  }
  bas_arena_free(&b.arena);
  return ok;
}

bool spfx_registry_add(spfx_registry *r, const spfx_schema *schema) {
  return add_schema(r, schema, NULL);
}

spfx_type spfx_registry_declare(spfx_registry *r, const spfx_type_info *info) {
  spfx_type type = 0;
  add_schema(r, &(spfx_schema){.types = info, .type_count = 1}, &type);
  return type;
}

// ---- Reading ----

const spfx_type_info *wld_type_info(const spfx_registry *r, spfx_type type) {
  return type < SPFX_MAX_TYPES && r->types[type] ? &r->types[type]->info : NULL;
}
const spfx_type_info *spfx_registry_type(const spfx_registry *r, spfx_type type) {
  return wld_type_info(r, type);
}
spfx_type spfx_registry_next(const spfx_registry *r, spfx_type after) {
  for (uint32_t id = after + 1u; id < SPFX_MAX_TYPES; id++)
    if (r->types[id]) return (spfx_type)id;
  return 0;
}
const spfx_event_info *spfx_registry_event(const spfx_registry *r, spfx_event_type type) {
  return type < r->events.count && r->events.items[type] ? &r->events.items[type]->info : NULL;
}
const spfx_function_info *spfx_registry_function(const spfx_registry *r, uint32_t index) {
  return index < (uint32_t)r->functions.count ? &r->functions.items[index]->info : NULL;
}
uint32_t wld_registry_layout_epoch(const spfx_registry *r) {
  return r->epoch;
}
spfx_allocator wld_registry_allocator(const spfx_registry *r) {
  return r->allocator;
}

spfx_type spfx_type_named(const spfx_world *w, const char *name) {
  return spfx_registry_find(w->registry, name);
}

spfx_type spfx_tag(spfx_world *w, const char *name) {
  spfx_type type = spfx_registry_find(w->registry, name);
  if (type) {
    if (!wld_type_info(w->registry, type)->size) return type;
    wld_report(w, "world.not-a-tag", (spfx_entity){0}, NULL, 0, "Choose another name for the tag.",
               "\"%s\" can't be a tag: a component with data has that name.", name);
  } else if (!reg_name_ok(name)) {
    wld_report(w, "world.bad-name", (spfx_entity){0}, NULL, 0, "Names are 1 to 255 bytes of plain text.",
               "%s asked for a tag without a usable name.", wld_site_text(w, NULL, 0).text);
  } else if (!free_runtime_id(w->registry, NULL)) {
    wld_report(w, "world.too-many-types", (spfx_entity){0}, NULL, 0,
               "Tags are for groups. Use a component field for text and numbers.",
               "The tag \"%s\" can't be made: there are already %u types.", name, SPFX_MAX_TYPES);
  } else {
    return spfx_registry_declare(w->registry, &(spfx_type_info){.name = name});
  }
  return 0;
}

// ---- Life ----

spfx_registry *spfx_registry_create(spfx_allocator allocator, spfx_diag_sink diag) {
  allocator = bas_allocator_or_default(allocator);
  spfx_registry *r = BAS_NEW(allocator, spfx_registry);
  r->allocator = allocator;
  r->diag = diag;
  r->epoch = 1;
  bas_map_init(&r->names, allocator);
  for (uint32_t i = 0; i < wld_engine_schema_count; i++) {
    bool ok = spfx_registry_add(r, wld_engine_schemas[i]);
    BAS_ASSERT(ok, "One of the engine's own schemas is broken.");
    (void)ok;
  }
  r->engine_ready = true;
  r->engine_functions = r->functions.count;
  return r;
}

void spfx_registry_destroy(spfx_registry *r) {
  if (!r) return;
  BAS_ASSERT(!r->worlds, "Destroy the worlds that use a registry before the registry.");
  if (r->worlds) { // Freeing it would leave them reading freed memory.
    bas_report(r->diag,
               (spfx_diag){.severity = SPFX_ERROR,
                           .code = "world.registry-in-use",
                           .hint = "Destroy the worlds that use it first."},
               "A registry was destroyed while a world still used it, so it was kept.");
    return;
  }
  for (uint32_t i = 0; i < SPFX_MAX_TYPES; i++)
    if (r->types[i]) reg_free_type(r->types[i]);
  for (int i = 0; i < r->events.count; i++)
    if (r->events.items[i]) reg_free_event(r->events.items[i]);
  for (int i = 0; i < r->functions.count; i++) reg_free_function(r->functions.items[i]);
  BAS_ARRAY_FREE(r->allocator, &r->events);
  BAS_ARRAY_FREE(r->allocator, &r->functions);
  bas_map_free(&r->names);
  BAS_DELETE(r->allocator, r);
}

static bool serial_taken(const spfx_registry *r, uint8_t serial) {
  for (const spfx_world *w = r->worlds; w; w = w->next_in_registry)
    if (w->serial == serial) return true;
  return false;
}

void wld_registry_attach(spfx_registry *r, spfx_world *w) {
  // With more than 255 worlds at once, serials repeat.
  for (int tries = 0; tries < 255; tries++) {
    r->last_serial = r->last_serial == 255 ? 1 : (uint8_t)(r->last_serial + 1);
    if (!serial_taken(r, r->last_serial)) break;
  }
  w->serial = r->last_serial;
  w->registry = r;
  w->next_in_registry = r->worlds;
  r->worlds = w;
}

void wld_registry_detach(spfx_registry *r, spfx_world *w) {
  spfx_world **at = &r->worlds;
  while (*at != w) at = &(*at)->next_in_registry;
  *at = w->next_in_registry;
}
