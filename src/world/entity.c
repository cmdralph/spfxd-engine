#include "world/wld_internal.h"

// ---- Names: each text once, with a use count ----

typedef struct name_entry {
  char *text; // Kept while the entry is free, so names that come and go allocate nothing.
  uint32_t capacity, length, uses;
  uint32_t next; // The next entry with the same hash, or the next free one.
} name_entry;

struct wld_names {
  BAS_ARRAY(name_entry) entries; // Entry 0 is "no name".
  uint32_t first_free;
  bas_map index; // Hash -> first entry.
};

#define NAME_KEEP 256u // A free entry gives back texts larger than this.

void wld_names_create(spfx_world *w) {
  w->names = BAS_NEW(w->allocator, wld_names);
  bas_map_init(&w->names->index, w->allocator);
  BAS_PUSH(w->allocator, &w->names->entries, (name_entry){0});
}

void wld_names_destroy(spfx_world *w) {
  wld_names *names = w->names;
  for (int i = 0; i < names->entries.count; i++)
    bas_free(w->allocator, names->entries.items[i].text, names->entries.items[i].capacity);
  BAS_ARRAY_FREE(w->allocator, &names->entries);
  bas_map_free(&names->index);
  BAS_DELETE(w->allocator, names);
  w->names = NULL;
}

static uint64_t name_key(spfx_str text) {
  uint64_t hash = bas_hash_str(text);
  return hash ? hash : 1;
}

static uint32_t name_find(const wld_names *names, spfx_str text) {
  uint64_t at = 0;
  if (!bas_map_get(&names->index, name_key(text), &at)) return 0;
  for (; at; at = names->entries.items[at].next) {
    const name_entry *entry = &names->entries.items[at];
    if (bas_str_eq((spfx_str){entry->text, entry->length}, text)) return (uint32_t)at;
  }
  return 0;
}

static uint32_t name_acquire(spfx_world *w, spfx_str text) {
  wld_names *names = w->names;
  if (!text.len) return 0;
  uint32_t at = name_find(names, text);
  if (at) {
    names->entries.items[at].uses++;
    return at;
  }
  if (names->first_free) {
    at = names->first_free;
    names->first_free = names->entries.items[at].next;
  } else {
    at = (uint32_t)names->entries.count;
    BAS_PUSH(w->allocator, &names->entries, (name_entry){0});
  }
  name_entry *entry = &names->entries.items[at];
  if (entry->capacity < text.len + 1) {
    uint32_t grown = 32;
    while (grown < text.len + 1) grown *= 2;
    bas_free(w->allocator, entry->text, entry->capacity);
    entry->text = bas_alloc(w->allocator, grown);
    entry->capacity = grown;
  }
  memcpy(entry->text, text.ptr, text.len);
  entry->text[text.len] = 0;
  entry->length = (uint32_t)text.len;
  entry->uses = 1;
  uint64_t key = name_key(text), first = 0;
  bas_map_get(&names->index, key, &first);
  entry->next = (uint32_t)first;
  bas_map_set(&names->index, key, at);
  return at;
}

static void name_release(spfx_world *w, uint32_t at) {
  wld_names *names = w->names;
  name_entry *entry = &names->entries.items[at];
  if (!at || --entry->uses) return;
  uint64_t key = name_key((spfx_str){entry->text, entry->length}), first = 0;
  bas_map_get(&names->index, key, &first);
  if (first != at) {
    uint32_t before = (uint32_t)first;
    while (names->entries.items[before].next != at) before = names->entries.items[before].next;
    names->entries.items[before].next = entry->next;
  } else if (entry->next) {
    bas_map_set(&names->index, key, entry->next);
  } else {
    bas_map_remove(&names->index, key);
  }
  if (entry->capacity > NAME_KEEP) {
    bas_free(w->allocator, entry->text, entry->capacity);
    entry->text = NULL;
    entry->capacity = 0;
  }
  entry->next = names->first_free;
  names->first_free = at;
}

const char *wld_name_at(const spfx_world *w, uint32_t slot) {
  uint32_t name = wld_record_at(w, slot)->name;
  return name ? w->names->entries.items[name].text : "";
}

static bool name_ok(const spfx_world *w, spfx_entity e, const char *name, const char *file, int line) {
  spfx_str text = bas_str(name);
  if (text.len > UINT32_MAX / 4 || !bas_utf8_valid(text)) {
    wld_report(w, "world.bad-name", e, file, line, "Names are UTF-8 text.",
               "%s gave an entity a name that isn't readable text.", wld_site_text(w, file, line).text);
    return false;
  }
  if (!text.len || !memchr(text.ptr, '/', text.len)) return true;
  wld_report(w, "world.bad-name", e, file, line, "Use another character: '/' separates the names in a path.",
             "%s gave an entity the name \"%s\", but names can't contain '/'.",
             wld_site_text(w, file, line).text, name);
  return false;
}

const char *spfx_entity_name(const spfx_world *w, spfx_entity e) {
  uint32_t slot;
  return wld_find(w, e, &slot) ? wld_name_at(w, slot) : "";
}

void spfx_set_name_at(spfx_world *w, spfx_entity e, const char *name, const char *file, int line) {
  uint32_t slot;
  if (!wld_find_write(w, e, &slot, file, line, "named") || !name_ok(w, e, name, file, line)) return;
  wld_record *r = wld_record_at(w, slot);
  uint32_t old = r->name;
  r->name = name_acquire(w, bas_str(name)); // Before the release: the new name may be the old one's text.
  name_release(w, old);
}

// ---- Handles ----

spfx_entity wld_handle_at(const spfx_world *w, uint32_t slot) {
  uint64_t handle = bas_slots_handle_at(&w->slots, slot);
  return (spfx_entity){handle ? handle | (uint64_t)w->serial << WLD_SERIAL_SHIFT : 0};
}

bool wld_find(const spfx_world *w, spfx_entity e, uint32_t *slot) {
  if ((e.id & WLD_SERIAL_BITS) != (uint64_t)w->serial << WLD_SERIAL_SHIFT) return false;
  if (!bas_slots_find(&w->slots, e.id & ~WLD_SERIAL_BITS, slot)) return false;
  return wld_record_at(w, *slot)->flags & WLD_ALIVE || w->phase == WLD_DELIVER;
}

bool spfx_alive(const spfx_world *w, spfx_entity e) {
  uint32_t slot;
  return wld_find(w, e, &slot) && wld_record_at(w, slot)->flags & WLD_ALIVE;
}

bool wld_find_write(spfx_world *w, spfx_entity e, uint32_t *slot, const char *file, int line,
                    const char *doing) {
  if (wld_find(w, e, slot) && wld_record_at(w, *slot)->flags & WLD_ALIVE) return true;
  wld_dead_write(w, e, file, line, doing);
  return false;
}

bool wld_entities_fit(const spfx_world *w, uint32_t extra) {
  uint32_t fresh = SPFX_MAX_ENTITIES - w->slots.used;
  for (uint32_t at = w->slots.first_free; at && fresh < extra; at = w->slots.next_free[at - 1]) fresh++;
  return fresh >= extra;
}

// ---- Stable ids ----

spfx_entity spfx_find_stable(const spfx_world *w, spfx_id id) {
  uint64_t handle = 0;
  bas_map_get(&w->stable, id.value, &handle);
  return (spfx_entity){handle};
}

spfx_id spfx_stable_id(const spfx_world *w, spfx_entity e) {
  uint32_t slot;
  return wld_find(w, e, &slot) ? wld_record_at(w, slot)->stable_id : (spfx_id){0};
}

// ---- Spawning ----

static uint32_t parent_for(spfx_world *w, spfx_entity parent, const char *file, int line) {
  uint32_t slot;
  if (!parent.id || !wld_find_write(w, parent, &slot, file, line, "spawned a child of")) return WLD_NONE;
  if (wld_record_at(w, slot)->depth < SPFX_MAX_DEPTH) return slot + 1;
  wld_report(w, "world.too-deep", parent, file, line, "Use a flatter tree.",
             "%s spawned a child of %s, which is already %u levels deep. It became a root.",
             wld_site_text(w, file, line).text, wld_entity_text(w, slot).text, SPFX_MAX_DEPTH);
  return WLD_NONE;
}

static void give_stable_id(spfx_world *w, uint32_t slot, spfx_id id, const char *file, int line) {
  spfx_entity e = wld_handle_at(w, slot);
  if (!id.value) return;
  if (bas_map_get(&w->stable, id.value, NULL)) {
    wld_report(w, "world.taken-id", e, file, line, "Give every entity its own stable id, or none.",
               "%s spawned %s with a stable id that another entity has. It got none.",
               wld_site_text(w, file, line).text, wld_entity_text(w, slot).text);
    return;
  }
  wld_record_at(w, slot)->stable_id = id;
  bas_map_set(&w->stable, id.value, e.id);
}

spfx_entity spfx_spawn_at(spfx_world *w, const spfx_spawn_desc *desc, const char *file, int line) {
  static const spfx_spawn_desc none = {0};
  if (!desc) desc = &none;
  if (!w->slots.first_free && w->slots.used >= SPFX_MAX_ENTITIES) {
    wld_report(w, "world.too-many-entities", (spfx_entity){0}, file, line,
               "Despawn what is no longer needed.", "%s can't spawn: the world is full.",
               wld_site_text(w, file, line).text);
    return (spfx_entity){0};
  }
  uint32_t parent = parent_for(w, desc->parent, file, line), slot;
  bas_slots_add(&w->slots, &slot);
  if (slot / WLD_PAGE >= (uint32_t)w->entities.count)
    BAS_PUSH(w->allocator, &w->entities, BAS_NEW(w->allocator, wld_entity_page));
  spfx_entity e = wld_handle_at(w, slot);

  wld_record *r = wld_record_at(w, slot);
  wld_types types = {.more = r->types.more, .capacity = r->types.capacity};
  *r = (wld_record){.flags = WLD_ALIVE, .born_flush = w->flush_count, .born = w->born++, .types = types};
  if (desc->off) r->flags |= WLD_OFF | WLD_OFF_TREE;
  if (parent) r->flags |= wld_record_at(w, parent - 1)->flags & WLD_OFF_TREE;
  wld_link(w, slot, parent, WLD_NONE);
  if (name_ok(w, e, desc->name, file, line)) r->name = name_acquire(w, bas_str(desc->name));
  give_stable_id(w, slot, desc->stable_id, file, line);
  wld_transform_spawn(w, slot, desc, file, line);
  for (int i = 0; i < SPFX_SPAWN_TAGS && desc->tags[i]; i++)
    spfx_add_at(w, e, desc->tags[i], NULL, file, line);
  return e;
}

// ---- Despawning ----

void spfx_despawn_at(spfx_world *w, spfx_entity e, const char *file, int line) {
  uint32_t top;
  if (!spfx_alive(w, e) || !wld_find(w, e, &top)) return;
  wld_unlink(w, top);
  for (uint32_t at = top + 1; at; at = wld_walk(w, at, top + 1, false)) {
    uint32_t slot = at - 1;
    wld_record *r = wld_record_at(w, slot);
    r->flags = (r->flags & ~(uint32_t)WLD_ALIVE) | WLD_DYING;
    if (r->stable_id.value) bas_map_remove(&w->stable, r->stable_id.value);
    wld_despawn_note(w, slot, file, line);
    wld_components_despawn(w, slot);
    BAS_PUSH(w->allocator, &w->graveyard, slot);
    wld_events_despawned(w, wld_handle_at(w, slot));
  }
}

// An entity that has to stay readable must not point at slots that are about to be used again.
static void cut_links(spfx_world *w, uint32_t slot) {
  wld_record *r = wld_record_at(w, slot);
  r->first_child = r->last_child = r->prev = r->next = WLD_NONE;
  if (!r->parent || wld_record_at(w, r->parent - 1)->flags & (WLD_ALIVE | WLD_AWAIT)) return;
  wld_affine world = wld_transform_current(w, slot);
  r->parent = WLD_NONE;
  wld_transform_keep(w, slot, &world);
}

void wld_reclaim(spfx_world *w) {
  int kept = 0;
  wld_transforms_hold(w);
  for (int i = 0; i < w->graveyard.count; i++)
    if (wld_record_at(w, w->graveyard.items[i])->flags & WLD_AWAIT) cut_links(w, w->graveyard.items[i]);
  for (int i = 0; i < w->graveyard.count; i++) {
    uint32_t slot = w->graveyard.items[i];
    wld_record *r = wld_record_at(w, slot);
    if (r->flags & WLD_AWAIT) {
      w->graveyard.items[kept++] = slot;
      continue;
    }
    spfx_entity e = wld_handle_at(w, slot);
    wld_events_forget(w, e);
    name_release(w, r->name);
    r->name = 0;
    r->flags = 0;
    r->types.count = 0;
    bas_slots_remove(&w->slots, e.id & ~WLD_SERIAL_BITS);
  }
  w->graveyard.count = kept;
  for (int i = 0; i < kept; i++) wld_record_at(w, w->graveyard.items[i])->flags &= ~(uint32_t)WLD_AWAIT;
}
