// The open scene: its world, its outline and what is selected in it.
#include "internal.h"

#include <spfx/camera.h>
#include <spfx/environment.h>
#include <spfx/light.h>
#include <spfx/mesh.h>
#include <spfx/script_component.h>
#include <spfx/sprite.h>
#include <stdlib.h>

// ---- Opening ----

static void world_diag(void *user, const spfx_diag *diag) {
  ses_problem_add(user, SES_FROM_PROJECT, diag);
}

const char *ses_file_stem(const ses_session *ses, const char *path) {
  const char *slash = strrchr(path, '/');
  char *name = ses_text(ses->frame, "%s", slash ? slash + 1 : path);
  char *dot = strchr(name[0] == '.' ? name + 1 : name, '.');
  if (dot) *dot = 0;
  return name;
}

void ses_scene_close(ses_session *ses) {
  if (ses->edit) {
    spfx_project_unlink(ses->project, ses->edit);
    spfx_world_destroy(ses->edit);
  }
  ses->edit = NULL;
  ses_copy_free(ses->allocator, ses->scene_name);
  ses->scene_name = NULL;
  ses->scene = (spfx_id){0};
  ses->names.count = 0;
  ses->names_known = false;
  ses->selection.count = 0;
  ses->hovered = (ses_item){0};
  ses->outline++;
  ses_changed(ses, true, true);
}

bool ses_open_scene(ses_session *ses, spfx_id scene) {
  if (!ses_can_edit(ses)) return false;
  if (scene.value == ses->scene.value && ses->edit) return true;
  spfx_asset_info info;
  // With unsaved changes a scene outlives its file.
  if (!spfx_project_asset(ses->project, scene, &info) ||
      (info.missing && spfx_store_state(ses->store, scene) != SPFX_DOC_OK) || strcmp(info.type, "scene")) {
    ses_say(ses, SPFX_ERROR, "editor.no-scene", "Choose another scene among the project's files.",
            "There is no scene to open here.");
    return false;
  }
  spfx_world *world = spfx_world_create(
      &(spfx_world_desc){.allocator = ses->allocator, .registry = ses->registry, .diag = {world_diag, ses}});
  if (!world) return false;
  // The old scene stays open unless the new one can be read.
  if (!spfx_project_link(ses->project, scene, world)) {
    spfx_world_destroy(world);
    return false;
  }
  ses_scene_close(ses);
  ses->edit = world;
  ses->scripts_unasked = ses->parts_unchecked = true;
  ses->scene = scene;
  ses->scene_name = ses_dup(ses->allocator, ses_file_stem(ses, info.path));
  ses_trails_free(ses, &ses->game.runs[0]);
  ses_trails_free(ses, &ses->game.runs[1]);
  ses_problems_place(ses);
  ses_camera_reset(ses);
  return true;
}

spfx_id ses_scene(const ses_session *ses) {
  return ses->scene;
}

const char *ses_scene_name(const ses_session *ses) {
  return ses->scene_name ? ses->scene_name : "";
}

// ---- Objects and entities ----

spfx_at ses_at(const ses_session *ses, spfx_id object) {
  return (spfx_at){ses->scene, object};
}

static int by_stable(const void *a, const void *b) {
  uint64_t x = ((const ses_named *)a)->stable, y = ((const ses_named *)b)->stable;
  return x < y ? -1 : x > y;
}

static int by_object(const void *a, const void *b) {
  uint64_t x = ((const ses_named *)a)->object, y = ((const ses_named *)b)->object;
  return x < y ? -1 : x > y;
}

spfx_id ses_stable(const ses_session *ses, spfx_id object) {
  if (!object.value) return object;
  ses_named key = {.object = object.value};
  const ses_named *found = ses->names_known && ses->objects.count
                               ? bsearch(&key, ses->objects.items, ses->objects.count, sizeof(key), by_object)
                               : NULL;
  return found ? (spfx_id){found->stable} : spfx_id_derive(ses->scene, object);
}

static void add_names(ses_session *ses, spfx_id parent) {
  size_t count = spfx_doc_children(ses->store, ses_at(ses, parent), NULL, 0);
  if (!count) return;
  spfx_id *ids = ses_arena_alloc(ses->frame, count * sizeof(*ids));
  spfx_doc_children(ses->store, ses_at(ses, parent), ids, count);
  for (size_t i = 0; i < count; i++) {
    SES_PUSH(ses->allocator, &ses->names, (ses_named){ses_stable(ses, ids[i]).value, ids[i].value});
    add_names(ses, ids[i]);
  }
}

static spfx_id object_of(ses_session *ses, spfx_id stable) {
  if (!stable.value) return stable;
  if (!ses->names_known) {
    ses->names.count = 0;
    add_names(ses, (spfx_id){0});
    ses->objects.count = 0;
    for (size_t i = 0; i < ses->names.count; i++)
      SES_PUSH(ses->allocator, &ses->objects, ses->names.items[i]);
    if (ses->names.count) {
      qsort(ses->names.items, ses->names.count, sizeof(ses_named), by_stable);
      qsort(ses->objects.items, ses->objects.count, sizeof(ses_named), by_object);
    }
    ses->names_known = true;
  }
  ses_named key = {.stable = stable.value};
  const ses_named *found =
      ses->names.count ? bsearch(&key, ses->names.items, ses->names.count, sizeof(key), by_stable) : NULL;
  return (spfx_id){found ? found->object : 0};
}

spfx_entity ses_entity(const ses_session *ses, ses_item item) {
  const spfx_world *world = ses_world(ses);
  if (!world) return (spfx_entity){0};
  if (item.id.value) return spfx_find_stable(world, ses_stable(ses, item.id));
  // A handle without an ID comes from a game, and must never be looked up in the edited world.
  return ses_running(ses) && spfx_alive(world, item.entity) ? item.entity : (spfx_entity){0};
}

ses_item ses_item_of(ses_session *ses, spfx_entity entity) {
  return ses_item_in(ses, ses_world(ses), entity);
}

ses_item ses_item_in(ses_session *ses, const spfx_world *world, spfx_entity entity) {
  if (!world || !entity.id || !spfx_alive(world, entity)) return (ses_item){0};
  return (ses_item){object_of(ses, spfx_stable_id(world, entity)), entity};
}

bool ses_same(ses_item a, ses_item b) {
  return a.id.value || b.id.value ? a.id.value == b.id.value : a.entity.id == b.entity.id;
}

bool ses_above(const spfx_world *world, spfx_entity above, spfx_entity entity) {
  for (spfx_entity e = spfx_parent(world, entity); e.id; e = spfx_parent(world, e))
    if (e.id == above.id) return true;
  return false;
}

// ---- Rows ----

bool ses_script_of(const spfx_registry *registry, spfx_type type, spfx_id *script) {
  const spfx_type_info *info = spfx_registry_type(registry, type);
  if (!info || strncmp(info->name, "script:", 7) != 0) return false;
  if (script) *script = spfx_id_parse(info->name + 7);
  return true;
}

static ses_kind kind_in(const spfx_world *world, spfx_entity entity) {
  if (spfx_has(world, entity, SPFX_TYPE_SPRITE)) return SES_KIND_SPRITE;
  if (spfx_has(world, entity, SPFX_TYPE_MESH)) return SES_KIND_MESH;
  if (spfx_has(world, entity, SPFX_TYPE_CAMERA)) return SES_KIND_CAMERA;
  if (spfx_has(world, entity, SPFX_TYPE_LIGHT)) return SES_KIND_LIGHT;
  if (spfx_has(world, entity, SPFX_TYPE_ENVIRONMENT)) return SES_KIND_ENVIRONMENT;
  return spfx_first_child(world, entity).id ? SES_KIND_GROUP : SES_KIND_EMPTY;
}

ses_kind ses_kind_of(const ses_session *ses, spfx_entity entity) {
  return kind_in(ses_world(ses), entity);
}

static bool scripted(const spfx_world *world, spfx_entity entity) {
  spfx_type types[64];
  size_t count = spfx_components(world, entity, types, 64);
  for (size_t i = 0; i < count && i < 64; i++)
    if (ses_script_of(spfx_world_registry(world), types[i], NULL)) return true;
  return false;
}

bool ses_off_itself(ses_session *ses, spfx_world *world, spfx_entity entity) {
  if (spfx_active(world, entity)) return false;
  spfx_entity above = spfx_parent(world, entity);
  // A running world only says that it is off; below something that is on, that is its own doing.
  if (world != ses->edit && (!above.id || spfx_active(world, above))) return true;
  bool on = true;
  spfx_id object = ses_item_of(ses, entity).id;
  return object.value && spfx_doc_get_bool(ses->store, ses_at(ses, object), "active", &on) && !on;
}

// What the scene's file names. A script that can't be read at all is no part of the thing in the world.
static void ask_named(ses_session *ses, spfx_id parent) {
  spfx_at at = ses_at(ses, parent);
  size_t count = parent.value ? spfx_doc_keys(ses->store, at, NULL, 0) : 0;
  const char **keys = ses_arena_alloc(ses->frame, count * sizeof(*keys));
  if (count) spfx_doc_keys(ses->store, at, keys, count);
  for (size_t i = 0; i < count; i++) {
    const char *end = strrchr(keys[i], '.');
    spfx_ref ref;
    if (!strncmp(keys[i], "script.", 7) && !strcmp(end, ".source") &&
        spfx_doc_get_ref(ses->store, at, keys[i], &ref))
      ses_size_of(ses, ref.asset);
  }
  size_t below = spfx_doc_children(ses->store, at, NULL, 0);
  spfx_id *ids = ses_arena_alloc(ses->frame, below * sizeof(*ids));
  spfx_doc_children(ses->store, at, ids, below);
  for (size_t i = 0; i < below; i++) ask_named(ses, ids[i]);
}

void ses_scripts_ask(ses_session *ses) {
  if (!ses->edit || !ses->scripts_unasked) return;
  ses->scripts_unasked = false;
  ask_named(ses, (spfx_id){0});
}

static ses_row row_of(ses_session *ses, spfx_entity entity) {
  spfx_world *world = ses_world(ses);
  ses_item item = ses_item_of(ses, entity);
  return (ses_row){.item = item,
                   .name = ses_text(ses->frame, "%s", spfx_entity_name(world, entity)),
                   .kind = ses_kind_of(ses, entity),
                   .has_children = spfx_first_child(world, entity).id != 0,
                   .active = spfx_active(world, entity),
                   .off = ses_off_itself(ses, world, entity),
                   .scripted = scripted(world, entity),
                   .problems = ses_problems_of(ses, item)};
}

size_t ses_children(ses_session *ses, ses_item parent, ses_row *out, size_t max) {
  const spfx_world *world = ses_world(ses);
  bool top = !parent.id.value && !parent.entity.id;
  spfx_entity above = ses_entity(ses, parent);
  if (!world || (!top && !above.id)) return 0;
  size_t count = 0;
  for (spfx_entity e = spfx_first_child(world, above); e.id; e = spfx_next_sibling(world, e)) {
    if (world == ses->edit && e.id == ses->view.camera.id) continue;
    if (count < max) out[count] = row_of(ses, e);
    count++;
  }
  return count;
}

bool ses_row_of(ses_session *ses, ses_item item, ses_row *out) {
  spfx_entity entity = ses_entity(ses, item);
  if (!entity.id) return false;
  *out = row_of(ses, entity);
  return true;
}

// ---- Versions ----

void ses_changed(ses_session *ses, bool rows, bool problems) {
  ses->version++;
  ses->tree_stale |= rows;
  ses->problems_stale |= problems;
}

uint64_t ses_version(const ses_session *ses) {
  return ses->version;
}

// A number that changes when what the rows say of these and everything below them does.
static uint64_t mark_of(ses_session *ses, spfx_world *world, spfx_entity entity, uint64_t sum) {
  const uint64_t prime = 0x100000001b3u;
  for (; entity.id; entity = spfx_next_sibling(world, entity)) {
    if (world == ses->edit && entity.id == ses->view.camera.id) continue;
    sum = (sum ^ entity.id) * prime;
    sum = (sum ^ ((uint64_t)ses_off_itself(ses, world, entity) << 8 | (uint64_t)kind_in(world, entity) << 2 |
                  (uint64_t)scripted(world, entity) << 1 | (uint64_t)spfx_active(world, entity))) *
          prime;
    for (const char *c = spfx_entity_name(world, entity); *c; c++) sum = (sum ^ (unsigned char)*c) * prime;
    sum = mark_of(ses, world, spfx_first_child(world, entity), (sum ^ 2) * prime);
    sum = (sum ^ 3) * prime; // Its children end here.
  }
  return sum;
}

uint64_t ses_outline_version(const ses_session *shared) {
  ses_session *ses = (ses_session *)shared; // Looks only when something may have changed.
  if (ses->tree_stale) {
    ses->tree_stale = false;
    spfx_world *world = ses_world(ses);
    uint64_t mark = world ? mark_of(ses, world, spfx_first_child(world, (spfx_entity){0}), 1) : 0;
    ses->outline += mark != ses->tree_mark;
    ses->tree_mark = mark;
  }
  if (ses->problems_stale) {
    ses->problems_stale = false;
    uint64_t mark = ses_problems_mark(ses);
    ses->outline += mark != ses->problem_mark;
    ses->problem_mark = mark;
  }
  return ses->outline;
}

static const char *call_in(ses_session *ses, const spfx_world *world, spfx_entity entity) {
  static const char *const kinds[] = {"Empty", "Sprite", "Model", "Light", "Camera", "Environment", "Group"};
  if (!entity.id) return "Something";
  const char *name = spfx_entity_name(world, entity);
  return name[0] ? ses_text(ses->frame, "%s", name) : kinds[kind_in(world, entity)];
}

const char *ses_call_it(ses_session *ses, ses_item item) {
  return call_in(ses, ses_world(ses), ses_entity(ses, item));
}

const char *ses_call_edited(ses_session *ses, spfx_id object) {
  spfx_entity entity =
      ses->edit && object.value ? spfx_find_stable(ses->edit, ses_stable(ses, object)) : (spfx_entity){0};
  return entity.id ? call_in(ses, ses->edit, entity) : NULL;
}

const char *ses_call_all(ses_session *ses, const ses_item *items, size_t count) {
  return count == 1 ? ses_call_it(ses, items[0]) : ses_text(ses->frame, "%zu things", count);
}

const char *ses_free_name(ses_session *ses, spfx_id parent, const char *wanted) {
  size_t count = spfx_doc_children(ses->store, ses_at(ses, parent), NULL, 0);
  spfx_id *ids = ses_arena_alloc(ses->frame, count * sizeof(*ids));
  spfx_doc_children(ses->store, ses_at(ses, parent), ids, count);
  const char **names = ses_arena_alloc(ses->frame, count * sizeof(*names));
  for (size_t i = 0; i < count; i++) {
    const char *raw = spfx_doc_get(ses->store, ses_at(ses, ids[i]), "name");
    size_t size = raw ? strlen(raw) + 1 : 1;
    char *name = ses_arena_alloc(ses->frame, size);
    if (raw) spfx_doc_get_string(ses->store, ses_at(ses, ids[i]), "name", name, size);
    names[i] = name;
  }
  // "Coin 2" counts on from 2 rather than becoming "Coin 2 2".
  size_t stem = strlen(wanted), digits = stem;
  while (digits > 0 && wanted[digits - 1] >= '0' && wanted[digits - 1] <= '9') digits--;
  if (digits > 1 && digits < stem && stem - digits < 7 && wanted[digits - 1] == ' ') stem = digits - 1;
  const char *name = wanted;
  for (unsigned number = 2;; number++) {
    size_t i = 0;
    while (i < count && strcmp(names[i], name) != 0) i++;
    if (i == count) return name;
    name = ses_text(ses->frame, "%.*s %u", (int)stem, wanted, number);
  }
}

// ---- Selection ----

// Its entity from the last time is the same one if it still lives in this world and has this ID there.
static spfx_entity find_chosen(const ses_session *ses, size_t i) {
  ses_item item = ses->selection.items[i];
  const spfx_world *world = ses_world(ses);
  if (!world || !item.id.value) return ses_entity(ses, item);
  ses_found *f = &ses->found->all.items[i];
  if (f->scene != ses->scene.value || f->object != item.id.value)
    *f = (ses_found){ses->scene.value, item.id.value, ses_stable(ses, item.id).value, {0}};
  if (!f->entity.id || !spfx_alive(world, f->entity) || spfx_stable_id(world, f->entity).value != f->stable)
    f->entity = spfx_find_stable(world, (spfx_id){f->stable});
  return f->entity;
}

ses_item *ses_chosen(const ses_session *ses, size_t *count) {
  ses_item *items = ses_arena_alloc(ses->frame, ses->selection.count * sizeof(*items));
  *count = 0;
  while (ses->found->all.count < ses->selection.count)
    SES_PUSH(ses->allocator, &ses->found->all, (ses_found){0});
  for (size_t i = 0; i < ses->selection.count; i++) {
    ses_item item = ses->selection.items[i];
    item.entity = find_chosen(ses, i);
    if (item.entity.id) items[(*count)++] = item;
  }
  return items;
}

typedef struct placed {
  uint32_t order;
  ses_item item;
} placed;

static int by_order(const void *a, const void *b) {
  uint32_t x = ((const placed *)a)->order, y = ((const placed *)b)->order;
  return x < y ? -1 : x > y;
}

ses_item *ses_tops(const ses_session *ses, const ses_item *items, size_t count, size_t *out) {
  spfx_world *world = ses_world(ses);
  placed *tops = ses_arena_alloc(ses->frame, count * sizeof(*tops));
  size_t kept = 0;
  for (size_t i = 0; i < count; i++) {
    bool below = false;
    for (spfx_entity e = spfx_parent(world, items[i].entity); e.id && !below; e = spfx_parent(world, e))
      for (size_t k = 0; k < count && !below; k++) below = items[k].entity.id == e.id;
    if (!below) tops[kept++] = (placed){spfx_tree_order(world, items[i].entity), items[i]};
  }
  if (kept) qsort(tops, kept, sizeof(*tops), by_order);
  ses_item *result = ses_arena_alloc(ses->frame, kept * sizeof(*result));
  *out = 0;
  for (size_t i = 0; i < kept; i++)
    if (!i || tops[i].item.entity.id != tops[i - 1].item.entity.id) result[(*out)++] = tops[i].item;
  return result;
}

ses_item *ses_chosen_tops(const ses_session *ses, size_t *count) {
  size_t all;
  const ses_item *items = ses_chosen(ses, &all);
  return ses_tops(ses, items, all, count);
}

size_t ses_selection(const ses_session *ses, ses_item *out, size_t max) {
  size_t count;
  ses_item *items = ses_chosen(ses, &count);
  for (size_t i = 0; i < count && i < max; i++) out[i] = items[i];
  return count;
}

static size_t find_selected(const ses_session *ses, ses_item item) {
  size_t i = 0;
  while (i < ses->selection.count && !ses_same(ses->selection.items[i], item)) i++;
  return i;
}

bool ses_selected(const ses_session *ses, ses_item item) {
  if (!item.id.value && item.entity.id) item = ses_item_of((ses_session *)ses, item.entity);
  return (item.id.value || item.entity.id) && find_selected(ses, item) < ses->selection.count;
}

static void take_out(ses_session *ses, size_t i) {
  memmove(&ses->selection.items[i], &ses->selection.items[i + 1],
          (ses->selection.count - i - 1) * sizeof(ses_item));
  ses->selection.count--;
}

void ses_select_item(ses_session *ses, ses_item item, ses_select how) {
  item = ses_item_of(ses, ses_entity(ses, item));
  if (ses->live.on) ses_settle(ses); // A value being typed belongs to what was selected until now.
  if (how == SES_SELECT_ONLY) ses->selection.count = 0;
  ses->selected_times++;
  if (!item.entity.id) return;
  size_t i = find_selected(ses, item);
  if (i < ses->selection.count) {
    // Selecting something again makes it the one whose properties are shown.
    take_out(ses, i);
    if (how == SES_SELECT_TOGGLE) return;
  }
  SES_PUSH(ses->allocator, &ses->selection, item);
}

void ses_select_none(ses_session *ses) {
  if (ses->live.on) ses_settle(ses);
  ses->selection.count = 0;
  ses->selected_times++;
}

uint32_t ses_selected_times(const ses_session *ses) {
  return ses->selected_times;
}

void ses_selection_update(ses_session *ses) {
  if (ses->hovered.id.value || ses->hovered.entity.id)
    if (!ses_entity(ses, ses->hovered).id) ses->hovered = (ses_item){0};
  for (size_t i = ses->selection.count; i-- > 0;) {
    ses_item item = ses->selection.items[i];
    // What the game removed is still there once it stops, so only what is gone from the scene is forgotten.
    bool gone = item.id.value ? !spfx_doc_kind(ses->store, ses_at(ses, item.id)) : !ses_entity(ses, item).id;
    if (gone) take_out(ses, i);
  }
}

void ses_set_hovered(ses_session *ses, ses_item item) {
  ses->hovered = ses_item_of(ses, ses_entity(ses, item));
}

ses_item ses_hovered(const ses_session *ses) {
  ses_item item = ses->hovered;
  item.entity = ses_entity(ses, item);
  return item.entity.id ? item : (ses_item){0};
}

static spfx_entity tagged(const spfx_world *world, spfx_entity parent, spfx_type tag) {
  for (spfx_entity e = spfx_first_child(world, parent); e.id; e = spfx_next_sibling(world, e)) {
    spfx_entity found = spfx_has(world, e, tag) ? e : tagged(world, e, tag);
    if (found.id) return found;
  }
  return (spfx_entity){0};
}

ses_item ses_player(ses_session *ses) {
  spfx_world *world = ses_world(ses);
  spfx_type tag = world ? spfx_type_named(world, "player") : 0;
  if (!tag || spfx_registry_type(spfx_world_registry(world), tag)->size) return (ses_item){0};
  spfx_entity found = tagged(world, (spfx_entity){0}, tag);
  return found.id ? ses_item_of(ses, found) : (ses_item){0};
}
