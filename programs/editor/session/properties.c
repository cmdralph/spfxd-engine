// The properties of what is selected. While editing they are written to the document; while playing they tune
// the running game, which the documents hear nothing of until a value is kept.
#include "internal.h"

#include <spfx/script_component.h>

// ---- Reading ----

// "script.player": the place of a script among an object's components. With `create`, a free one named after
// the file if the script isn't there.
static const char *slot_of(ses_session *ses, spfx_at at, spfx_id script, const char *create) {
  size_t count = spfx_doc_keys(ses->store, at, NULL, 0);
  const char **keys = ses_arena_alloc(ses->frame, count * sizeof(*keys));
  spfx_doc_keys(ses->store, at, keys, count);
  for (size_t i = 0; i < count; i++) {
    size_t length = strlen(keys[i]);
    spfx_ref ref;
    if (strncmp(keys[i], "script.", 7) != 0 || length < 7 + 8 || strcmp(keys[i] + length - 7, ".source") != 0)
      continue;
    if (spfx_doc_get_ref(ses->store, at, keys[i], &ref) && ref.asset.value == script.value)
      return ses_text(ses->frame, "%.*s", (int)(length - 7), keys[i]);
  }
  if (!create) return NULL;
  // Only what a bare key may hold.
  char *stem = ses_text(ses->frame, "%s", create[0] ? create : "script");
  for (char *c = stem; *c; c++) {
    if (*c >= 'A' && *c <= 'Z') *c = (char)(*c - 'A' + 'a');
    if (!((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '_')) *c = '_';
  }
  const char *slot = ses_text(ses->frame, "script.%s", stem);
  for (unsigned number = 2; spfx_doc_has_component(ses->store, at, slot); number++)
    slot = ses_text(ses->frame, "script.%s_%u", stem, number);
  return slot;
}

// Where a property of a thing stands in its document. The same script may have another place in each.
static const char *key_of(ses_session *ses, ses_item item, const spfx_property *p) {
  spfx_id script;
  if (!ses_script_of(ses->registry, p->type, &script)) return p->key;
  const char *slot = slot_of(ses, ses_at(ses, item.id), script, NULL);
  return slot ? ses_text(ses->frame, "%s.%s", slot, p->info->name) : p->key;
}

const char *ses_property_key(ses_session *ses, ses_item item, const spfx_property *p) {
  return ses_running(ses) ? p->key : key_of(ses, item, p);
}

// The thing whose properties are shown.
static ses_item shown(const ses_session *ses) {
  size_t count;
  ses_item *items = ses_chosen(ses, &count);
  return count ? items[count - 1] : (ses_item){0};
}

static bool shared_by(const spfx_world *world, const ses_item *items, size_t count, const spfx_property *p) {
  for (size_t i = 0; i < count; i++)
    if (!spfx_property_get(world, items[i].entity, p)) return false;
  return true;
}

size_t ses_properties(ses_session *ses, spfx_property *out, size_t max) {
  size_t count, kept = 0;
  ses_item *items = ses_chosen(ses, &count);
  const spfx_world *world = ses_world(ses);
  if (!count || !items[count - 1].entity.id) return 0;
  spfx_entity last = items[count - 1].entity;
  if (count == 1) return spfx_inspect(ses->inspector, world, last, out, max);
  size_t total = spfx_inspect(ses->inspector, world, last, NULL, 0);
  spfx_property *all = ses_arena_alloc(ses->frame, (total + 1) * sizeof(*all));
  spfx_inspect(ses->inspector, world, last, all, total);
  bool shared = false;
  for (size_t i = 0; i < total; i++) {
    // Those of one component follow each other, and a thing has all of them or none.
    if (!i || all[i].type != all[i - 1].type) shared = shared_by(world, items, count - 1, &all[i]);
    if (!shared) continue;
    if (kept < max) out[kept] = all[i];
    kept++;
  }
  return kept;
}

static size_t bytes_of(const spfx_property *p) {
  return (size_t)p->info->size * (p->info->count ? p->info->count : 1);
}

bool ses_property_same(const spfx_property *p, const void *a, const void *b) {
  if (p->info->kind != SPFX_KIND_STRING) return !memcmp(a, b, bytes_of(p));
  bool same = true;
  for (size_t at = 0; same && at < bytes_of(p);
       at += p->info->size) // What stands behind its end says nothing.
    same = !strncmp((const char *)a + at, (const char *)b + at, p->info->size);
  return same;
}

// Whether it is made of numbers that a person changes one by one.
static bool is_floats(const spfx_property *p) {
  switch (p->info->kind) {
  case SPFX_KIND_VEC2:
  case SPFX_KIND_VEC3:
  case SPFX_KIND_COLOR:
  case SPFX_KIND_RECT: return p->info->count <= 1;
  default: return false;
  }
}

const void *ses_property_get(ses_session *ses, const spfx_property *property, bool *mixed) {
  if (mixed) *mixed = false;
  size_t count;
  ses_item *items = ses_chosen(ses, &count);
  if (!count || !property) return NULL;
  const spfx_world *world = ses_world(ses);
  const void *value = spfx_property_get(world, items[count - 1].entity, property);
  for (size_t i = 0; value && mixed && i + 1 < count; i++) {
    const void *other = spfx_property_get(world, items[i].entity, property);
    if (other) *mixed |= !ses_property_same(property, value, other);
  }
  return value;
}

unsigned ses_property_differing(ses_session *ses, const spfx_property *property) {
  bool mixed = false;
  const void *value = ses_property_get(ses, property, &mixed);
  if (!mixed) return 0;
  if (!is_floats(property)) return SES_WHOLE;
  unsigned parts = 0;
  size_t count;
  ses_item *items = ses_chosen(ses, &count);
  for (size_t i = 0; i + 1 < count; i++) {
    const char *other = spfx_property_get(ses_world(ses), items[i].entity, property);
    for (size_t k = 0; other && k < property->info->size / sizeof(float); k++)
      if (memcmp((const char *)value + k * sizeof(float), other + k * sizeof(float), sizeof(float)) != 0)
        parts |= 1u << k;
  }
  return parts;
}

static const char *type_name(const spfx_world *world, const spfx_property *p) {
  const spfx_type_info *type = world ? spfx_registry_type(spfx_world_registry(world), p->type) : NULL;
  return type ? type->name : "";
}

// The same property of a thing in the edited scene. The game has component types of its own, so it is found
// by names. A script's key is no help: it is named after what the file was called when the thing got it.
static const spfx_property *edited(ses_session *ses, spfx_entity entity, const spfx_property *p) {
  if (ses->saved.made != ses->updates || ses->saved.entity.id != entity.id) {
    size_t count = spfx_inspect(ses->saved_inspector, ses->edit, entity, NULL, 0);
    ses->saved.items = ses_arena_alloc(ses->frame, (count + 1) * sizeof(*ses->saved.items));
    ses->saved.count = spfx_inspect(ses->saved_inspector, ses->edit, entity, ses->saved.items, count);
    ses->saved.entity = entity;
    ses->saved.made = ses->updates;
  }
  const char *type = type_name(ses_world(ses), p);
  for (size_t i = 0; i < ses->saved.count; i++) {
    const spfx_property *q = &ses->saved.items[i];
    if (!strcmp(q->info->name, p->info->name) && !strcmp(type_name(ses->edit, q), type))
      return q->info->kind == p->info->kind && q->info->size == p->info->size &&
                     q->info->count == p->info->count
                 ? q
                 : NULL; // The script was changed since, and only one of them has it like this.
  }
  return NULL;
}

// For things of the edited scene the ones that are the same in the game.
static const void *running_entities(ses_session *ses, const spfx_property *p, const void *value) {
  size_t count = p->info->count ? p->info->count : 1;
  spfx_entity *out = ses_arena_alloc(ses->frame, count * sizeof(*out));
  memcpy(out, value, count * sizeof(*out));
  for (size_t i = 0; i < count; i++)
    if (out[i].id) out[i] = spfx_find_stable(ses_world(ses), spfx_stable_id(ses->edit, out[i]));
  return out;
}

// A thing of the running game in the edited scene. Zero if the game made it.
static spfx_entity before_play(ses_session *ses, ses_item item) {
  return item.id.value ? spfx_find_stable(ses->edit, ses_stable(ses, item.id)) : (spfx_entity){0};
}

const void *ses_property_saved(ses_session *ses, const spfx_property *property, bool *mixed) {
  if (!ses_running(ses)) return ses_property_get(ses, property, mixed);
  if (mixed) *mixed = false;
  size_t count;
  ses_item *items = ses_chosen(ses, &count);
  const void *value = NULL;
  const spfx_property *p = NULL;
  for (size_t i = property ? count : 0; i-- > 0;) { // The one selected last is the one that is shown.
    spfx_entity entity = before_play(ses, items[i]);
    // Looked up once. The others have the same component, or none, and are only read.
    if (i + 1 == count) p = entity.id ? edited(ses, entity, property) : NULL;
    const void *one = p && entity.id ? spfx_property_get(ses->edit, entity, p) : NULL;
    if (i + 1 == count) value = one;
    if (!value || !mixed) break;
    if (one) *mixed |= !ses_property_same(property, value, one);
  }
  return value && property->info->kind == SPFX_KIND_ENTITY ? running_entities(ses, property, value) : value;
}

const char *ses_property_saved_name(ses_session *ses, const spfx_property *property, size_t index) {
  ses_item item = shown(ses);
  if (!ses->edit || !property || property->info->kind != SPFX_KIND_ENTITY) return NULL;
  if (index >= (property->info->count ? property->info->count : 1)) return NULL;
  spfx_entity entity = ses_running(ses) ? before_play(ses, item) : item.entity;
  const spfx_property *p = entity.id ? edited(ses, entity, property) : NULL;
  const void *value = p ? spfx_property_get(ses->edit, entity, p) : NULL;
  if (!value) return NULL;
  spfx_entity target;
  memcpy(&target, (const spfx_entity *)value + index, sizeof(target));
  return target.id ? spfx_entity_name(ses->edit, target) : NULL;
}

bool ses_property_is_set(ses_session *ses, const spfx_property *property) {
  ses_item item = shown(ses);
  if (!item.id.value || !property) return false;
  return spfx_doc_get(ses->store, ses_at(ses, item.id), ses_property_key(ses, item, property)) != NULL;
}

// ---- Writing ----

static bool write_document(ses_session *ses, ses_item item, const spfx_property *p, const void *value) {
  spfx_at at = ses_at(ses, item.id);
  const char *key = key_of(ses, item, p);
  if (p->info->count <= 1 && p->info->kind == SPFX_KIND_ENTITY) {
    // Documents name an object, not an entity of this world.
    spfx_entity entity;
    memcpy(&entity, value, sizeof(entity));
    if (!entity.id) return spfx_doc_set(ses->store, at, key, NULL);
    ses_item target = ses_item_of(ses, entity);
    if (!target.id.value) return false;
    spfx_ref ref = {.object = {target.id}, .depth = 1};
    return spfx_doc_set_ref(ses->store, at, key, &ref, spfx_entity_name(ses->edit, entity));
  }
  if (p->info->kind == SPFX_KIND_ASSET) return ses_write_assets(ses, at, key, p, value);
  size_t length = spfx_property_format(p, value, NULL, 0);
  char *text = ses_arena_alloc(ses->frame, length + 1);
  spfx_property_format(p, value, text, length + 1);
  return spfx_doc_set(ses->store, at, key, text);
}

// Ends a change in progress. Its step is committed, or everything goes back.
static bool finish_live(ses_session *ses, bool keep) {
  ses_live *live = &ses->live;
  if (!live->on) return true;
  live->on = false;
  bool good = true;
  if (!live->playing) {
    if (keep)
      good = ses_finish(ses);
    else
      spfx_doc_cancel(ses->store);
  }
  live->items.count = live->bytes.count = 0;
  return good;
}

void ses_settle(ses_session *ses) {
  finish_live(ses, true);
  ses_held *held = &ses->held;
  const ses_hold hold = held->hold;
  held->hold = SES_HOLD_NONE;
  held->grab = SES_GRAB_NONE;
  if (hold == SES_HOLD_MOVE) ses_finish_drag(ses);
  if (hold == SES_HOLD_BOX) ses_finish_box(ses);
}

void ses_live_update(ses_session *ses) {
  const ses_live *live = &ses->live;
  if (!live->on || !live->playing) return;
  // What is chosen is another set of things now, so the next edit has other values to start from.
  for (size_t i = 0; i < live->items.count; i++)
    if (!ses_entity(ses, live->items.items[i].item).id) {
      finish_live(ses, true);
      return;
    }
}

static bool begin_live(ses_session *ses, const spfx_property *p, const ses_item *items, size_t count) {
  ses_live *live = &ses->live;
  live->playing = ses_running(ses);
  if (!live->playing && !spfx_doc_begin(ses->store, ses_text(ses->frame, "Change %s", p->label)))
    return false;
  live->on = true;
  live->type = p->type;
  snprintf(live->key, sizeof(live->key), "%s", p->key);
  live->items.count = live->bytes.count = 0;
  size_t size = bytes_of(p);
  for (size_t i = 0; i < count; i++) {
    const void *value = spfx_property_get(ses_world(ses), items[i].entity, p);
    if (!value) continue;
    size_t offset = live->bytes.count;
    SES_ROOM(ses->allocator, &live->bytes, offset + size);
    memcpy(live->bytes.items + offset, value, size);
    live->bytes.count += size;
    SES_PUSH(ses->allocator, &live->items, (ses_start){items[i], offset});
  }
  return true;
}

// The value one of several things gets: of a vector or colour, only the parts the person set.
static const void *value_for(ses_session *ses, const spfx_property *p, size_t i, const void *value,
                             unsigned parts) {
  if (parts == SES_WHOLE || !is_floats(p)) return value;
  size_t size = p->info->size;
  float *mine = ses_arena_alloc(ses->frame, size);
  const float *wanted = value;
  const ses_start *start = &ses->live.items.items[i];
  // A running game goes on changing the others.
  spfx_entity entity = ses->live.playing ? ses_entity(ses, start->item) : (spfx_entity){0};
  const void *now = entity.id ? spfx_property_get(ses_world(ses), entity, p) : NULL;
  memcpy(mine, now ? now : ses->live.bytes.items + start->offset, size);
  for (size_t k = 0; k < size / sizeof(float); k++)
    if (parts >> k & 1) mine[k] = wanted[k];
  return mine;
}

// Whether everything is back at the value it had when the change began.
static bool back_at_start(ses_session *ses, const spfx_property *p) {
  const ses_live *live = &ses->live;
  for (size_t i = 0; i < live->items.count; i++) {
    spfx_entity entity = ses_entity(ses, live->items.items[i].item);
    const void *now = entity.id ? spfx_property_get(ses->edit, entity, p) : NULL;
    if (!now || memcmp(now, live->bytes.items + live->items.items[i].offset, bytes_of(p)) != 0) return false;
  }
  return true;
}

bool ses_property_set_parts(ses_session *ses, const spfx_property *property, const void *value,
                            unsigned parts, ses_edit edit) {
  ses_live *live = &ses->live;
  if (!property || (!value && edit != SES_EDIT_CANCEL)) return false;
  if (ses_playing(ses) && !ses_running(ses)) return false; // The game isn't there yet.
  bool same = live->on && live->type == property->type && live->playing == ses_running(ses) &&
              !strncmp(live->key, property->key, sizeof(live->key) - 1);
  if (edit == SES_EDIT_CANCEL) {
    if (!same) return false;
    if (live->playing)
      for (size_t i = 0; i < live->items.count; i++) {
        spfx_entity entity = ses_entity(ses, live->items.items[i].item);
        if (entity.id)
          spfx_tune(ses->inspector, ses_world(ses), entity, property,
                    value_for(ses, property, i, live->bytes.items + live->items.items[i].offset, parts));
      }
    return finish_live(ses, false);
  }
  // The value may lie in the very component that is about to change.
  size_t size = bytes_of(property);
  value = memcpy(ses_arena_alloc(ses->frame, size), value, size);
  if (!same) {
    finish_live(ses, true);
    // A field gives its value only after the press that took the keyboard from it. That press must live on.
    if (ses->held.hold == SES_HOLD_MOVE) ses_settle(ses);
    size_t count;
    ses_item *items = ses_chosen(ses, &count);
    if (!count || !begin_live(ses, property, items, count)) return false;
  }
  bool good = live->items.count > 0;
  for (size_t i = 0; good && i < live->items.count; i++) {
    ses_item item = live->items.items[i].item;
    const void *mine = value_for(ses, property, i, value, parts);
    if (live->playing) {
      // The game may have removed it in the meantime; the others still change.
      spfx_entity entity = ses_entity(ses, item);
      if (entity.id) spfx_tune(ses->inspector, ses_world(ses), entity, property, mine);
    } else {
      good = item.id.value && write_document(ses, item, property, mine);
    }
  }
  if (!good) {
    finish_live(ses, false);
    return false;
  }
  if (edit == SES_EDIT_LIVE) return true;
  // A slider that was moved and put back is no step, so that undo never does nothing.
  return finish_live(ses, !same || live->playing || !back_at_start(ses, property));
}

bool ses_property_set(ses_session *ses, const spfx_property *property, const void *value, ses_edit edit) {
  return ses_property_set_parts(ses, property, value, SES_WHOLE, edit);
}

bool ses_property_reset(ses_session *ses, const spfx_property *property) {
  if (!property || (ses_playing(ses) && !ses_running(ses))) return false;
  if (ses_running(ses)) {
    const spfx_type_info *type = spfx_registry_type(spfx_world_registry(ses_world(ses)), property->type);
    if (!type) return false;
    size_t size = bytes_of(property);
    void *value = ses_arena_alloc(ses->frame, size); // Without defaults, everything is zero.
    if (type->defaults) memcpy(value, (const char *)type->defaults + property->info->offset, size);
    return ses_property_set(ses, property, value, SES_EDIT_DONE);
  }
  ses_settle(ses);
  size_t count;
  ses_item *items = ses_chosen(ses, &count);
  if (!count || !spfx_doc_begin(ses->store, ses_text(ses->frame, "Reset %s", property->label))) return false;
  for (size_t i = 0; i < count; i++)
    if (spfx_property_get(ses->edit, items[i].entity, property))
      spfx_doc_set(ses->store, ses_at(ses, items[i].id), key_of(ses, items[i], property), NULL);
  return ses_finish(ses);
}

// ---- Components ----

// True if every selected thing has it, so that there's nothing to add.
static bool all_have(ses_session *ses, const ses_item *items, size_t count, const char *type) {
  spfx_type id = spfx_type_named(ses->edit, type);
  for (size_t i = 0; i < count; i++)
    if (!id || !spfx_has(ses->edit, items[i].entity, id)) return false;
  return true;
}

const char *ses_script_type(ses_session *ses, spfx_id script) {
  char id[SPFX_ID_TEXT_SIZE];
  spfx_id_format(script, id);
  return ses_text(ses->frame, "script:%s", id);
}

spfx_id ses_component_file(ses_session *ses, spfx_type type) {
  // A running game numbers its types itself.
  const spfx_world *world = ses_world(ses);
  spfx_id script = {0};
  if (!type || !ses_script_of(world ? spfx_world_registry(world) : ses->registry, type, &script))
    return (spfx_id){0};
  return script;
}

static bool is_program(const char *type) {
  return !strcmp(type, "script") || !strcmp(type, "sheet");
}

size_t ses_addable(ses_session *ses, ses_component *out, size_t max) {
  size_t chosen, count = 0;
  ses_item *items = ses_chosen(ses, &chosen);
  if (!chosen || ses_playing(ses)) return 0;
  for (spfx_type t = spfx_registry_next(ses->registry, 0); t; t = spfx_registry_next(ses->registry, t)) {
    const spfx_type_info *info = spfx_registry_type(ses->registry, t);
    // Tags hold no data, the base of all scripts is no component, and scripts are listed by file below.
    if (t == SPFX_TYPE_TRANSFORM || t == SPFX_TYPE_SCRIPT || !info->size ||
        ses_script_of(ses->registry, t, NULL))
      continue;
    if (all_have(ses, items, chosen, info->name)) continue;
    const spfx_item_meta *meta = ses_meta_of(info->name);
    if (count < max)
      out[count] = (ses_component){info->name, meta && meta->label ? meta->label : info->name,
                                   meta ? meta->doc : NULL};
    count++;
  }
  size_t files = spfx_project_assets(ses->project, NULL, 0);
  spfx_id *ids = ses_arena_alloc(ses->frame, files * sizeof(*ids));
  files = spfx_project_assets(ses->project, ids, files);
  for (size_t i = 0; i < files; i++) {
    spfx_asset_info info;
    if (!spfx_project_asset(ses->project, ids[i], &info) || info.missing || !is_program(info.type)) continue;
    const char *type = ses_script_type(ses, ids[i]);
    if (all_have(ses, items, chosen, type)) continue;
    const char *slash = strrchr(info.path, '/');
    if (count < max)
      out[count] = (ses_component){type, ses_text(ses->frame, "%s", slash ? slash + 1 : info.path), NULL};
    count++;
  }
  return count;
}

bool ses_add_component(ses_session *ses, const char *name) {
  if (!name || !ses_can_edit(ses)) return false;
  size_t count;
  ses_item *items = ses_chosen(ses, &count);
  if (!count) return false;
  spfx_id script = {0};
  spfx_asset_info info = {0};
  const char *label = name;
  if (!strncmp(name, "script:", 7)) {
    script = spfx_id_parse(name + 7);
    if (!spfx_project_asset(ses->project, script, &info) || info.missing || !is_program(info.type))
      return false;
    label = ses_file_stem(ses, info.path);
  } else {
    spfx_type type = spfx_registry_find(ses->registry, name);
    if (!type || type == SPFX_TYPE_SCRIPT || type == SPFX_TYPE_TRANSFORM) return false;
    const spfx_item_meta *meta = ses_meta_of(name);
    if (meta && meta->label) label = meta->label;
  }
  if (!spfx_doc_begin(ses->store, ses_text(ses->frame, "Add %s", label))) return false;
  size_t added = 0;
  for (size_t i = 0; i < count; i++) {
    spfx_at at = ses_at(ses, items[i].id);
    if (script.value) {
      if (slot_of(ses, at, script, NULL)) continue;
      const char *slot = slot_of(ses, at, script, ses_file_stem(ses, info.path));
      spfx_ref ref = {.asset = script};
      spfx_doc_set_ref(ses->store, at, ses_text(ses->frame, "%s.source", slot), &ref, info.path);
    } else {
      if (spfx_doc_has_component(ses->store, at, name)) continue;
      spfx_doc_add_component(ses->store, at, name);
    }
    added++;
  }
  return ses_finish(ses) && added > 0;
}

bool ses_remove_component(ses_session *ses, spfx_type type) {
  if (!ses_can_edit(ses) || type == SPFX_TYPE_TRANSFORM) return false;
  const spfx_type_info *info = spfx_registry_type(ses->registry, type);
  size_t count;
  ses_item *items = ses_chosen(ses, &count);
  if (!info || !count) return false;
  spfx_id script = {0}, *is_script = ses_script_of(ses->registry, type, &script) ? &script : NULL;
  const spfx_item_meta *meta = ses_meta_of(info->name);
  const char *label = meta && meta->label ? meta->label : info->name;
  spfx_asset_info file;
  if (is_script)
    label = spfx_project_asset(ses->project, script, &file) ? ses_file_stem(ses, file.path) : "Script";
  if (!spfx_doc_begin(ses->store, ses_text(ses->frame, "Remove %s", label))) return false;
  size_t removed = 0;
  for (size_t i = 0; i < count; i++) {
    spfx_at at = ses_at(ses, items[i].id);
    const char *component = is_script ? slot_of(ses, at, script, NULL) : info->name;
    if (!component || !spfx_doc_has_component(ses->store, at, component)) continue;
    spfx_doc_remove_component(ses->store, at, component);
    removed++;
  }
  return ses_finish(ses) && removed > 0;
}

// ---- Values changed while playing ----

spfx_inspector *ses_inspector(ses_session *ses) {
  return ses->inspector;
}

bool ses_tune_keep(ses_session *ses, size_t index) {
  ses_settle(ses);
  return spfx_tune_keep(ses->inspector, index);
}

void ses_tune_discard(ses_session *ses, size_t index) {
  ses_settle(ses);
  spfx_tune_discard(ses->inspector, ses_running(ses) ? ses_world(ses) : NULL, index);
}

// Whether a tried value is this property, of whatever thing.
static bool is_tuned(const spfx_tuned *tuned, const spfx_type_info *type, const spfx_property *p) {
  return !strcmp(tuned->property.info->name, p->info->name) && !strcmp(tuned->type_name, type->name);
}

// Which tried value each chosen thing has of this property. SIZE_MAX: none.
typedef struct tuned_items {
  const ses_item *items;
  size_t *at;
  size_t count;
  const spfx_tuned *list;
} tuned_items;

static tuned_items tuned_of(ses_session *ses, const spfx_property *property) {
  size_t count, these = 0, listed = property ? spfx_tune_list(ses->inspector, NULL, 0) : 0;
  ses_item *items = ses_chosen(ses, &count);
  const spfx_type_info *type =
      listed && count ? spfx_registry_type(spfx_world_registry(ses_world(ses)), property->type) : NULL;
  if (!type) return (tuned_items){0};
  spfx_tuned *list = ses_arena_alloc(ses->frame, listed * sizeof(*list));
  size_t *of_this = ses_arena_alloc(ses->frame, listed * sizeof(*of_this));
  size_t *at = ses_arena_alloc(ses->frame, count * sizeof(*at));
  listed = spfx_tune_list(ses->inspector, list, listed);
  for (size_t k = 0; k < listed; k++)
    if (is_tuned(&list[k], type, property)) of_this[these++] = k;
  if (!these) return (tuned_items){0};
  for (size_t i = 0; i < count; i++) {
    at[i] = SIZE_MAX;
    if (!items[i].entity.id) continue;
    spfx_id stable = ses_stable(ses, items[i].id);
    for (size_t k = 0; at[i] == SIZE_MAX && k < these; k++) {
      const spfx_tuned *t = &list[of_this[k]];
      if (stable.value ? t->entity.value == stable.value : t->made.id == items[i].entity.id)
        at[i] = of_this[k];
    }
  }
  return (tuned_items){items, at, count, list};
}

size_t ses_property_tuned(ses_session *ses, const spfx_property *property, size_t *out, size_t max) {
  tuned_items all = tuned_of(ses, property);
  size_t found = 0;
  for (size_t i = all.count; i-- > 0;) {
    if (all.at[i] == SIZE_MAX) continue;
    if (found < max) out[found] = all.at[i];
    found++;
  }
  return found;
}

// As a tried value is written, so that both can be compared.
static const char *written(ses_session *ses, const spfx_world *world, const spfx_property *p,
                           const void *value) {
  if (!value) return "";
  if (p->info->kind != SPFX_KIND_ENTITY) {
    size_t length = spfx_property_format(p, value, NULL, 0);
    char *text = ses_arena_alloc(ses->frame, length + 1);
    spfx_property_format(p, value, text, length + 1);
    return text;
  }
  const char *out = "";
  for (uint32_t i = 0; i < (p->info->count > 1 ? p->info->count : 1); i++) {
    spfx_entity entity;
    memcpy(&entity, (const spfx_entity *)value + i, sizeof(entity));
    char id[SPFX_ID_TEXT_SIZE] = "";
    if (entity.id) spfx_id_format(spfx_stable_id(world, entity), id);
    out = ses_text(ses->frame, "%s%s\"%s%s\"", out, i ? ", " : "", id[0] ? "#" : "", id);
  }
  return p->info->count > 1 ? ses_text(ses->frame, "[%s]", out) : out;
}

ses_tuned_state ses_property_tuned_state(ses_session *ses, const spfx_property *property) {
  ses_tuned_state state = {0};
  tuned_items all = tuned_of(ses, property);
  const spfx_world *world = ses_world(ses);
  const char *first = NULL;
  const spfx_property *p = NULL;
  for (size_t i = all.count; i-- > 0;) {
    const spfx_tuned *t = all.at[i] == SIZE_MAX ? NULL : &all.list[all.at[i]];
    // One that wasn't changed counts with the value it has.
    const char *one =
        !t ? written(ses, world, property, spfx_property_get(world, all.items[i].entity, property))
        : ses_running(ses) ? t->before
                           : t->now;
    if (!first) first = one;
    state.differ |= strcmp(first, one) != 0;
    spfx_entity entity = t && ses_running(ses) ? before_play(ses, all.items[i]) : (spfx_entity){0};
    if (!entity.id || state.saved_is_another) continue;
    if (!p) p = edited(ses, entity, property);
    const void *saved = p ? spfx_property_get(ses->edit, entity, p) : NULL;
    state.saved_is_another = saved && strcmp(written(ses, ses->edit, p, saved), t->before) != 0;
  }
  return state;
}

static size_t *all_tuned(ses_session *ses, const spfx_property *property, size_t *count) {
  *count = ses_property_tuned(ses, property, NULL, 0);
  size_t *out = ses_arena_alloc(ses->frame, (*count + 1) * sizeof(*out));
  ses_property_tuned(ses, property, out, *count);
  return out;
}

bool ses_property_keep(ses_session *ses, const spfx_property *property) {
  ses_settle(ses);
  size_t count;
  size_t *at = all_tuned(ses, property, &count);
  return count && spfx_tune_keep_several(ses->inspector, at, count);
}

static void forget(ses_session *ses, const spfx_property *property, spfx_world *world) {
  size_t count;
  size_t *at = all_tuned(ses, property, &count);
  while (count) { // From the end of the list, because each one that goes moves those behind it.
    size_t last = 0;
    for (size_t i = 1; i < count; i++)
      if (at[i] > at[last]) last = i;
    spfx_tune_discard(ses->inspector, world, at[last]);
    at[last] = at[--count];
  }
}

void ses_property_discard(ses_session *ses, const spfx_property *property) {
  ses_settle(ses);
  forget(ses, property, ses_running(ses) ? ses_world(ses) : NULL);
}

void ses_property_restore(ses_session *ses, const spfx_property *property) {
  ses_property_discard(ses, property);
  if (!property || !ses_running(ses)) return;
  size_t count;
  ses_item *items = ses_chosen(ses, &count);
  const spfx_property *p = NULL;
  spfx_world *world = ses_world(ses);
  spfx_author previous = spfx_author_begin(world, (spfx_author){.kind = SPFX_AUTHOR_EDITOR});
  for (size_t i = count; i-- > 0;) {
    spfx_entity entity = before_play(ses, items[i]);
    if (!p) p = entity.id ? edited(ses, entity, property) : NULL;
    const void *saved = p && entity.id ? spfx_property_get(ses->edit, entity, p) : NULL;
    if (!saved || !spfx_property_get(world, items[i].entity, property)) continue;
    if (property->info->kind == SPFX_KIND_ENTITY) saved = running_entities(ses, property, saved);
    unsigned char *now = spfx_edit(world, items[i].entity, property->type);
    memcpy(now + property->info->offset, saved, bytes_of(property));
  }
  spfx_author_end(world, previous);
}
