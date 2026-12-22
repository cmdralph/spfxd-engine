// Adding, renaming, moving, deleting and duplicating things. Each is one step that can be undone.
#include "internal.h"

#include <float.h>
#include <spfx/camera.h>
#include <spfx/mesh.h>
#include <spfx/sprite.h>

// ---- Values ----

static float tidy(float v, double unit) {
  double rounded = round((double)v / unit) * unit;
  return isfinite(rounded) ? (float)rounded + 0.0f : v; // Adding zero turns -0 into 0.
}

spfx_vec3 ses_tidy(spfx_vec3 v, float precision) {
  if (!(precision > 0) || !isfinite(precision)) return v;
  double unit = pow(10, floor(log10((double)precision)));
  return SPFX_VEC3(tidy(v.x, unit), tidy(v.y, unit), tidy(v.z, unit));
}

float ses_longest_side(const spfx_mat4 *parent) {
  float longest = 0;
  for (int k = 0; k < 3; k++) {
    spfx_vec3 side = {parent->m[k * 4], parent->m[k * 4 + 1], parent->m[k * 4 + 2]};
    longest = spfx_max(longest, spfx_vec3_length(side));
  }
  return longest;
}

bool ses_set_vec3(ses_session *ses, spfx_id object, const char *key, spfx_vec3 value) {
  const float v[3] = {value.x, value.y, value.z};
  return spfx_doc_set_floats(ses->store, ses_at(ses, object), key, v, 3);
}

bool ses_finish(ses_session *ses) {
  return spfx_doc_commit(ses->store);
}

// ---- What can be added ----

typedef struct basic {
  const char *name, *label;
  ses_kind kind;
  const char *component;
  const char *key, *value; // One field that isn't its default.
} basic;

static const basic basics[] = {
    {"empty", "Empty", SES_KIND_EMPTY, NULL, NULL, NULL},
    {"sprite", "Sprite", SES_KIND_SPRITE, "sprite", NULL, NULL},
    {"light", "Light", SES_KIND_LIGHT, "light", NULL, NULL},
    {"sun", "Sun", SES_KIND_LIGHT, "light", "light.kind", "\"sun\""},
    {"camera", "Camera", SES_KIND_CAMERA, "camera", NULL, NULL},
};
#define BASICS (sizeof(basics) / sizeof(basics[0]))

size_t ses_creatable(ses_session *ses, ses_new *out, size_t max) {
  size_t count = 0;
  for (size_t i = 0; i < BASICS; i++, count++)
    if (count < max) out[count] = (ses_new){basics[i].name, basics[i].label, basics[i].kind, {0}};
  size_t files = spfx_project_assets(ses->project, NULL, 0);
  spfx_id *ids = ses_arena_alloc(ses->frame, files * sizeof(*ids));
  files = spfx_project_assets(ses->project, ids, files);
  for (int models = 0; models < 2; models++)
    for (size_t i = 0; i < files; i++) {
      spfx_asset_info info;
      if (!spfx_project_asset(ses->project, ids[i], &info) || info.missing ||
          strcmp(info.type, models ? "model" : "image") != 0)
        continue;
      if (count < max) {
        char id[SPFX_ID_TEXT_SIZE];
        spfx_id_format(ids[i], id);
        const char *slash = strrchr(info.path, '/');
        out[count] = (ses_new){ses_text(ses->frame, "@%s", id),
                               ses_text(ses->frame, "%s", slash ? slash + 1 : info.path),
                               models ? SES_KIND_MESH : SES_KIND_SPRITE, ids[i]};
      }
      count++;
    }
  return count;
}

// The place in the world for something new: under a pixel, or in the middle of the view.
static spfx_vec3 new_place(ses_session *ses, const spfx_vec2 *pixel) {
  ses_lens lens = ses_lens_edit(ses);
  spfx_vec2 at = {lens.rect.x + lens.rect.w * 0.5f, lens.rect.y + lens.rect.h * 0.5f};
  if (pixel && isfinite(pixel->x) && isfinite(pixel->y)) at = *pixel;
  bool flat = ses->view.mode == SES_VIEW_2D;
  spfx_vec3 place, normal = flat ? SPFX_VEC3(0, 0, 1) : SPFX_VEC3(0, 1, 0);
  // On the ground in 3D, unless that is behind the camera or further away than anyone looks.
  if (!ses_lens_on_plane(&lens, at, SPFX_VEC3(0, 0, 0), normal, &place) ||
      (!flat && spfx_vec3_distance(place, lens.position) > ses->view.pose.distance * SES_FARTHEST)) {
    if (!ses_lens_on_plane(&lens, at, ses->view.pose.focus, lens.forward, &place)) place = ses->view.pose.focus;
  }
  float snap = ses->view.snap;
  if (snap > 0) {
    place.x = roundf(place.x / snap) * snap;
    if (flat)
      place.y = roundf(place.y / snap) * snap;
    else
      place.z = roundf(place.z / snap) * snap;
  }
  if (flat) place.z = 0;
  return place;
}

static bool set_reference(ses_session *ses, spfx_at at, const char *key, spfx_id asset, const char *path) {
  spfx_ref ref = {.asset = asset};
  return spfx_doc_set_ref(ses->store, at, key, &ref, path);
}

bool ses_create(ses_session *ses, const char *name, ses_item parent, const spfx_vec2 *pixel) {
  if (!name || !ses_can_edit(ses) || !ses->edit) return false;
  const basic *kind = NULL;
  for (size_t i = 0; i < BASICS; i++)
    if (!strcmp(basics[i].name, name)) kind = &basics[i];
  spfx_asset_info info = {0};
  spfx_id file = name[0] == '@' ? spfx_id_parse(name + 1) : (spfx_id){0};
  bool image = false, model = false;
  if (file.value && spfx_project_asset(ses->project, file, &info) && !info.missing) {
    image = !strcmp(info.type, "image");
    model = !strcmp(info.type, "model");
  }
  if (!kind && !image && !model) return false;
  bool top = !parent.id.value && !parent.entity.id;
  spfx_entity above = ses_entity(ses, parent);
  parent = ses_item_of(ses, above);
  if (!top && !parent.id.value) return false;

  spfx_vec3 place = new_place(ses, pixel);
  // Rounded to a tenth of a pixel where it lands, and never so coarsely that it leaves the grid.
  ses_lens lens = ses_lens_edit(ses);
  float precision = 0.1f / ses_lens_scale(&lens, place);
  if (ses->view.snap > 0) precision = spfx_min(precision, ses->view.snap * 1e-4f);
  if (above.id) {
    spfx_mat4 world = spfx_world_matrix(ses->edit, above), inverse;
    place = spfx_mat4_inverse(&world, &inverse) ? spfx_mat4_transform_point(&inverse, place)
                                                : SPFX_VEC3(0, 0, 0);
    precision /= spfx_max(ses_longest_side(&world), 1e-6f);
  }
  place = ses_tidy(place, precision);

  const char *called = kind ? kind->label : ses_file_stem(ses, info.path);
  if (!kind) { // "stone_small" becomes "Stone small".
    char *title = ses_text(ses->frame, "%s", called[0] ? called : "Thing");
    if (title[0] >= 'a' && title[0] <= 'z') title[0] = (char)(title[0] - 'a' + 'A');
    for (char *c = title; *c; c++)
      if (*c == '_' || *c == '-') *c = ' ';
    called = title;
  }
  called = ses_free_name(ses, parent.id, called);
  if (!spfx_doc_begin(ses->store, ses_text(ses->frame, "Add %s", called))) return false;
  spfx_at at = spfx_doc_add(ses->store, ses_at(ses, parent.id), "entity", (spfx_id){0});
  if (!at.object.value) {
    spfx_doc_cancel(ses->store);
    return false;
  }
  spfx_doc_set_string(ses->store, at, "name", called);
  ses_set_vec3(ses, at.object, "transform.position", place);
  if (kind && kind->component) spfx_doc_add_component(ses->store, at, kind->component);
  if (kind && kind->key) spfx_doc_set(ses->store, at, kind->key, kind->value);
  if (image) set_reference(ses, at, "sprite.image", file, info.path);
  if (model) set_reference(ses, at, "mesh.mesh", file, info.path);
  if (kind && kind->kind == SES_KIND_CAMERA && ses->view.mode == SES_VIEW_2D)
    spfx_doc_set_string(ses->store, at, "camera.projection", "orthographic");
  if (!ses_finish(ses)) return false;
  ses_select_item(ses, (ses_item){.id = at.object}, SES_SELECT_ONLY);
  return true;
}

// ---- Renaming ----

bool ses_rename(ses_session *ses, ses_item item, const char *name) {
  if (!name || !ses_can_edit(ses)) return false;
  item = ses_item_of(ses, ses_entity(ses, item));
  if (!item.id.value) return false;
  while (*name == ' ' || *name == '\t') name++;
  char *clean = ses_text(ses->frame, "%s", name);
  for (size_t n = strlen(clean); n > 0 && (clean[n - 1] == ' ' || clean[n - 1] == '\t'); n--) clean[n - 1] = 0;
  if (!clean[0]) return false;
  if (strchr(clean, '/')) {
    ses_say(ses, SPFX_ERROR, "editor.bad-name", "Use another sign, such as a dash.",
            "A name can't contain a slash, because slashes separate the names in a path.");
    return false;
  }
  if (!spfx_doc_begin(ses->store, ses_text(ses->frame, "Rename %s", ses_call_it(ses, item)))) return false;
  spfx_doc_set_string(ses->store, ses_at(ses, item.id), "name", clean);
  return ses_finish(ses);
}

// ---- Moving in the outline ----

static bool about(float a, float b) { // Of turns and sizes.
  return fabsf(a - b) <= 1e-4f * spfx_max(1, spfx_max(fabsf(a), fabsf(b)));
}

static bool about3(spfx_vec3 a, spfx_vec3 b) {
  return about(a.x, b.x) && about(a.y, b.y) && about(a.z, b.z);
}

// Places are written to a ten-thousandth, and far out a float can't even hold that.
static bool same_spot(float a, float b) {
  return fabsf(a - b) <= spfx_max(1e-4f, 4 * FLT_EPSILON * spfx_max(fabsf(a), fabsf(b)));
}

static bool is_flattened(const ses_session *ses, spfx_entity parent) {
  spfx_mat4 m = parent.id ? spfx_world_matrix(ses->edit, parent) : spfx_mat4_identity(), inverse;
  return !spfx_mat4_inverse(&m, &inverse);
}

// Writes the transform that leaves an entity where it is below another parent.
static void keep_place(ses_session *ses, ses_item item, spfx_entity parent) {
  spfx_mat4 now = spfx_world_matrix(ses->edit, item.entity), inverse;
  spfx_mat4 above = parent.id ? spfx_world_matrix(ses->edit, parent) : spfx_mat4_identity();
  if (!spfx_mat4_inverse(&above, &inverse)) return;
  spfx_mat4 local = spfx_mat4_mul(&inverse, &now);
  spfx_vec3 position, scale;
  spfx_quat turn;
  spfx_mat4_to_trs(&local, &position, &turn, &scale);
  const spfx_transform *old = spfx_transform_get(ses->edit, item.entity);
  spfx_transform before = *old;
  // Only what really changes is written, so moving between parents that stand at the origin leaves no trace.
  if (!same_spot(position.x, before.position.x) || !same_spot(position.y, before.position.y) ||
      !same_spot(position.z, before.position.z))
    ses_set_vec3(ses, item.id, "transform.position", ses_tidy(position, 1e-4f));
  spfx_quat was = spfx_quat_from_euler(before.rotation);
  float same = fabsf(turn.x * was.x + turn.y * was.y + turn.z * was.z + turn.w * was.w);
  bool turned = same < 1 - 1e-6f, sized = !about3(scale, before.scale);
  // A mirrored thing can be described in several ways; if it's the same one, its own words stay.
  spfx_mat4 told = spfx_mat4_from_trs(before.position, was, before.scale);
  bool equal = true;
  for (int i = 0; i < 12; i++) equal = equal && about(told.m[i], local.m[i]);
  if (equal) return;
  if (turned) ses_set_vec3(ses, item.id, "transform.rotation", ses_tidy(spfx_quat_to_euler(turn), 1e-3f));
  if (sized) ses_set_vec3(ses, item.id, "transform.scale", ses_tidy(scale, 1e-4f));
}

bool ses_move_item(ses_session *ses, ses_item item, ses_item parent, ses_item after) {
  if (!ses_can_edit(ses)) return false;
  item = ses_item_of(ses, ses_entity(ses, item));
  bool top = !parent.id.value && !parent.entity.id;
  parent = ses_item_of(ses, ses_entity(ses, parent));
  if (!item.id.value || (!top && !parent.id.value)) return false;
  if (item.id.value == parent.id.value || ses_above(ses->edit, item.entity, parent.entity)) return false;
  if (after.id.value != SPFX_DOC_FIRST.value && (after.id.value || after.entity.id)) {
    after = ses_item_of(ses, ses_entity(ses, after));
    if (!after.id.value || after.id.value == item.id.value ||
        spfx_parent(ses->edit, after.entity).id != parent.entity.id)
      return false;
  }
  spfx_entity old = spfx_parent(ses->edit, item.entity);
  bool stays = old.id == parent.entity.id;
  const char *name = ses_call_it(ses, item), *label;
  if (!stays && is_flattened(ses, parent.entity)) {
    ses_say(ses, SPFX_ERROR, "editor.flat-parent", "Give it a size again first.",
            "%s can't be put into %s, because that is scaled to nothing.", name, ses_call_it(ses, parent));
    return false;
  }
  if (stays)
    label = ses_text(ses->frame, "Reorder %s", name);
  else if (parent.id.value)
    label = ses_text(ses->frame, "Move %s into %s", name, ses_call_it(ses, parent));
  else
    label = ses_text(ses->frame, "Move %s out of %s", name, ses_call_it(ses, ses_item_of(ses, old)));
  if (!spfx_doc_begin(ses->store, label)) return false;
  // Out of a parent that was scaled to nothing, a thing gets its own size back.
  if (!stays && !is_flattened(ses, old)) keep_place(ses, item, parent.entity);
  spfx_doc_move(ses->store, ses_at(ses, item.id), parent.id, after.id);
  return ses_finish(ses);
}

// ---- Deleting ----

bool ses_delete_selection(ses_session *ses) {
  if (!ses_can_edit(ses) || !ses->edit) return false;
  size_t count;
  ses_item *items = ses_chosen_tops(ses, &count);
  if (!count || !spfx_doc_begin(ses->store,
                                ses_text(ses->frame, "Delete %s", ses_call_all(ses, items, count))))
    return false;
  for (size_t i = 0; i < count; i++) spfx_doc_remove(ses->store, ses_at(ses, items[i].id));
  if (!ses_finish(ses)) return false;
  ses_selection_update(ses);
  return true;
}

// ---- Duplicating ----

typedef struct pair {
  spfx_id from, to;
} pair;
typedef SES_LIST(pair) pairs;

static bool copy_objects(ses_session *ses, spfx_id from, spfx_id parent, spfx_id after, pairs *made) {
  spfx_at at = spfx_doc_add(ses->store, ses_at(ses, parent), spfx_doc_kind(ses->store, ses_at(ses, from)), after);
  if (!at.object.value) return false;
  SES_PUSH(ses->allocator, made, (pair){from, at.object});
  size_t count = spfx_doc_children(ses->store, ses_at(ses, from), NULL, 0);
  spfx_id *ids = ses_arena_alloc(ses->frame, count * sizeof(*ids));
  spfx_doc_children(ses->store, ses_at(ses, from), ids, count);
  for (size_t i = 0; i < count; i++)
    if (!copy_objects(ses, ids[i], at.object, (spfx_id){0}, made)) return false;
  return true;
}

// The same value, with references to copied things pointing at the copies.
static const char *redirect(ses_session *ses, const char *value, const pairs *made) {
  char *out = NULL;
  const size_t length = SPFX_ID_TEXT_SIZE - 1;
  for (const char *at = value; (at = strpbrk(at, "\"'")) != NULL; at++) {
    if (at[1] != '#' || strlen(at + 2) < length || !strchr(" /\"'", at[2 + length])) continue;
    char id[SPFX_ID_TEXT_SIZE] = {0};
    memcpy(id, at + 2, length);
    spfx_id from = spfx_id_parse(id);
    for (size_t i = 0; from.value && i < made->count; i++) {
      if (made->items[i].from.value != from.value) continue;
      if (!out) out = ses_text(ses->frame, "%s", value);
      spfx_id_format(made->items[i].to, id);
      memcpy(out + (at - value) + 2, id, length);
      break;
    }
  }
  return out ? out : value;
}

static bool copy_fields(ses_session *ses, pair p, const pairs *made) {
  spfx_at from = ses_at(ses, p.from), to = ses_at(ses, p.to);
  size_t count = spfx_doc_keys(ses->store, from, NULL, 0);
  const char **keys = ses_arena_alloc(ses->frame, count * sizeof(*keys));
  spfx_doc_keys(ses->store, from, keys, count);
  // Editing the document may move its strings, so they are copied before the first change.
  for (size_t i = 0; i < count; i++) keys[i] = ses_text(ses->frame, "%s", keys[i]);
  for (size_t i = 0; i < count; i++) {
    if (!strcmp(keys[i], "parent")) continue;
    const char *raw = spfx_doc_get(ses->store, from, keys[i]);
    if (!raw) continue;
    const char *value = ses_text(ses->frame, "%s", raw);
    if (!spfx_doc_set(ses->store, to, keys[i], redirect(ses, value, made))) return false;
  }
  return true;
}

bool ses_duplicate_selection(ses_session *ses) {
  if (!ses_can_edit(ses) || !ses->edit) return false;
  size_t count;
  ses_item *items = ses_chosen_tops(ses, &count);
  if (!count || !spfx_doc_begin(ses->store,
                                ses_text(ses->frame, "Duplicate %s", ses_call_all(ses, items, count))))
    return false;
  pairs made = {0};
  size_t *tops = ses_arena_alloc(ses->frame, count * sizeof(*tops));
  bool good = true;
  for (size_t i = 0; good && i < count; i++) {
    spfx_id parent = spfx_doc_parent(ses->store, ses_at(ses, items[i].id));
    tops[i] = made.count;
    good = copy_objects(ses, items[i].id, parent, items[i].id, &made);
  }
  for (size_t i = 0; good && i < made.count; i++) good = copy_fields(ses, made.items[i], &made);
  for (size_t i = 0; good && i < count; i++) {
    spfx_at copy = ses_at(ses, made.items[tops[i]].to);
    const char *name = spfx_entity_name(ses->edit, items[i].entity);
    if (!name[0]) continue;
    const char *free_name = ses_free_name(ses, spfx_doc_parent(ses->store, copy), name);
    good = spfx_doc_set_string(ses->store, copy, "name", free_name);
  }
  if (good)
    good = ses_finish(ses);
  else
    spfx_doc_cancel(ses->store);
  if (good) {
    ses->selection.count = 0;
    for (size_t i = 0; i < count; i++)
      ses_select_item(ses, (ses_item){.id = made.items[tops[i]].to}, SES_SELECT_ADD);
  }
  SES_FREE(ses->allocator, &made);
  return good;
}
