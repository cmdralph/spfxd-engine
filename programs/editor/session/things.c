// Adding, renaming and deleting things. Each is one step that can be undone.
#include "internal.h"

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

spfx_vec3 ses_new_place(ses_session *ses, const spfx_vec2 *pixel) {
  ses_lens lens = ses_lens_edit(ses);
  spfx_vec2 at = {lens.rect.x + lens.rect.w * 0.5f, lens.rect.y + lens.rect.h * 0.5f};
  if (pixel && isfinite(pixel->x) && isfinite(pixel->y)) at = *pixel;
  bool flat = ses->view.mode == SES_VIEW_2D;
  spfx_vec3 place, normal = flat ? SPFX_VEC3(0, 0, 1) : SPFX_VEC3(0, 1, 0);
  // On the ground in 3D, unless that is behind the camera or further away than anyone looks.
  if (!ses_lens_on_plane(&lens, at, SPFX_VEC3(0, 0, 0), normal, &place) ||
      (!flat && spfx_vec3_distance(place, lens.position) > ses->view.pose.distance * SES_FARTHEST)) {
    if (!ses_lens_on_plane(&lens, at, ses->view.pose.focus, lens.forward, &place))
      place = ses->view.pose.focus;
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

typedef struct planned { // What ses_create would add, and where.
  const basic *kind;     // NULL: a picture or a model.
  spfx_asset_info info;  // Of that.
  spfx_id file;
  bool image, model;
  ses_item parent;
  spfx_entity above;
  spfx_vec3 local; // Below the parent.
} planned;

// Everything that decides what is added and where, so that the shape shown beforehand and the thing added
// can't differ. Changes nothing.
static bool plan(ses_session *ses, const char *name, ses_item parent, const spfx_vec2 *pixel, planned *p) {
  *p = (planned){0};
  if (!name || !ses->edit) return false;
  for (size_t i = 0; i < BASICS; i++)
    if (!strcmp(basics[i].name, name)) p->kind = &basics[i];
  p->file = name[0] == '@' ? spfx_id_parse(name + 1) : (spfx_id){0};
  if (p->file.value && spfx_project_asset(ses->project, p->file, &p->info) && !p->info.missing) {
    p->image = !strcmp(p->info.type, "image");
    p->model = !strcmp(p->info.type, "model");
  }
  if (!p->kind && !p->image && !p->model) return false;
  bool top = !parent.id.value && !parent.entity.id;
  p->above = ses_entity(ses, parent);
  p->parent = ses_item_of(ses, p->above);
  if (!top && !p->parent.id.value) return false;

  spfx_vec3 place = ses_new_place(ses, pixel);
  // Rounded to a tenth of a pixel where it lands, and never so coarsely that it leaves the grid.
  ses_lens lens = ses_lens_edit(ses);
  float precision = 0.1f / ses_lens_scale(&lens, place);
  if (ses->view.snap > 0) precision = spfx_min(precision, ses->view.snap * 1e-4f);
  if (p->above.id) {
    spfx_mat4 world = spfx_world_matrix(ses->edit, p->above), inverse;
    place =
        spfx_mat4_inverse(&world, &inverse) ? spfx_mat4_transform_point(&inverse, place) : SPFX_VEC3(0, 0, 0);
    precision /= spfx_max(ses_longest_side(&world), 1e-6f);
  }
  p->local = ses_tidy(place, precision);
  return true;
}

bool ses_new_shape(ses_session *ses, const char *name, ses_item parent, const spfx_vec2 *pixel,
                   ses_outline_shape *out) {
  if (!out) return false;
  *out = (ses_outline_shape){0};
  planned p;
  if (ses_playing(ses) || !plan(ses, name, parent, pixel, &p)) return false;
  spfx_mat4 above = p.above.id ? spfx_world_matrix(ses->edit, p.above) : spfx_mat4_identity();
  spfx_mat4 own = spfx_mat4_from_trs(p.local, spfx_quat_from_euler(SPFX_VEC3(0, 0, 0)), SPFX_VEC3(1, 1, 1));
  spfx_mat4 world = spfx_mat4_mul(&above, &own);
  ses_lens lens = ses_lens_edit(ses);

  const spfx_sprite *sprite = NULL;
  spfx_sprite fresh;
  const spfx_type_info *info = spfx_registry_type(ses->registry, SPFX_TYPE_SPRITE);
  bool drawn = p.image && ses_size_of(ses, p.file)->kind == SES_SIZE_IMAGE;
  if (info && (drawn || (p.kind && p.kind->kind == SES_KIND_SPRITE))) {
    memcpy(&fresh, info->defaults, sizeof(fresh));
    if (drawn) fresh.image.id = p.file;
    sprite = &fresh;
  }
  ses_body body;
  ses_body_from(ses, sprite, p.model ? p.file : (spfx_id){0}, &world, &lens, &body);
  if (body.axes) {
    if (!ses_body_shape(ses, &body, &lens, out)) *out = (ses_outline_shape){0};
    return true;
  }
  spfx_vec2 at;
  if (!ses_lens_to_pixel(&lens, body.centre, &at)) return true;
  out->bounds = (spfx_rect){at.x, at.y, 0, 0};
  out->point_count = 4;
  for (int i = 0; i < 4; i++) {
    out->corner[i] = at;
    out->point[i] = (ses_outline_point){at, false};
  }
  return true;
}

bool ses_create(ses_session *ses, const char *name, ses_item parent, const spfx_vec2 *pixel) {
  planned p;
  if (!ses_can_edit(ses)) return false;
  if (!plan(ses, name, parent, pixel, &p)) {
    ses_say(ses, SPFX_ERROR, "editor.create", "Choose again what to add, and where.",
            "Nothing was added, because the file or the thing it was to lie in is gone.");
    return false;
  }
  const basic *kind = p.kind;

  const char *called = kind ? kind->label : ses_file_stem(ses, p.info.path);
  if (!kind) { // "stone_small" becomes "Stone small".
    char *title = ses_text(ses->frame, "%s", called[0] ? called : "Thing");
    if (title[0] >= 'a' && title[0] <= 'z') title[0] = (char)(title[0] - 'a' + 'A');
    for (char *c = title; *c; c++)
      if (*c == '_' || *c == '-') *c = ' ';
    called = title;
  }
  called = ses_free_name(ses, p.parent.id, called);
  if (!spfx_doc_begin(ses->store, ses_text(ses->frame, "Add %s", called))) return false;
  spfx_at at = spfx_doc_add(ses->store, ses_at(ses, p.parent.id), "entity", (spfx_id){0});
  if (!at.object.value) {
    spfx_doc_cancel(ses->store);
    return false;
  }
  spfx_doc_set_string(ses->store, at, "name", called);
  ses_set_vec3(ses, at.object, "transform.position", p.local);
  if (kind && kind->component) spfx_doc_add_component(ses->store, at, kind->component);
  if (kind && kind->key) spfx_doc_set(ses->store, at, kind->key, kind->value);
  if (p.image) set_reference(ses, at, "sprite.image", p.file, p.info.path);
  if (p.model) set_reference(ses, at, "mesh.mesh", p.file, p.info.path);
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
  for (size_t n = strlen(clean); n > 0 && (clean[n - 1] == ' ' || clean[n - 1] == '\t'); n--)
    clean[n - 1] = 0;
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

// ---- Switching on and off ----

bool ses_set_active(ses_session *ses, const ses_item *items, size_t count, bool active) {
  if (!ses_can_edit(ses) || !ses->edit || !items) return false;
  ses_item *changing = ses_arena_alloc(ses->frame, count * sizeof(*changing));
  size_t changed = 0;
  for (size_t i = 0; i < count; i++) {
    ses_item item = ses_item_of(ses, ses_entity(ses, items[i]));
    if (!item.id.value) return false;
    bool was = true;
    spfx_doc_get_bool(ses->store, ses_at(ses, item.id), "active", &was);
    size_t k = 0;
    while (k < changed && changing[k].id.value != item.id.value) k++;
    if (was != active && k == changed) changing[changed++] = item;
  }
  if (!changed) return false;
  const char *label =
      ses_text(ses->frame, active ? "Switch on %s" : "Switch off %s", ses_call_all(ses, changing, changed));
  if (!spfx_doc_begin(ses->store, label)) return false;
  // On is what a thing is when nothing is said, so then the line goes.
  for (size_t i = 0; i < changed; i++)
    spfx_doc_set(ses->store, ses_at(ses, changing[i].id), "active", active ? NULL : "false");
  return ses_finish(ses);
}

// ---- Deleting ----

bool ses_delete_selection(ses_session *ses) {
  if (!ses_can_edit(ses) || !ses->edit) return false;
  size_t count;
  ses_item *items = ses_chosen_tops(ses, &count);
  if (!count ||
      !spfx_doc_begin(ses->store, ses_text(ses->frame, "Delete %s", ses_call_all(ses, items, count))))
    return false;
  for (size_t i = 0; i < count; i++) spfx_doc_remove(ses->store, ses_at(ses, items[i].id));
  if (!ses_finish(ses)) return false;
  ses_selection_update(ses);
  return true;
}
