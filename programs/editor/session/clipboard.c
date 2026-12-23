// Copies of things: duplicating them, and the session's own copy that is pasted later.
//
// A copy is taken as plain text, so that it needs nothing of where it came from and outlives it.
#include "internal.h"

#include <stdlib.h>

#define BESIDE 16.0f // Points between a thing and what is pasted beside it.

void ses_clip_free(ses_session *ses, ses_clip *clip) {
  spfx_allocator a = ses->allocator;
  for (size_t i = 0; i < clip->objects.count; i++) {
    ses_clip_object *object = &clip->objects.items[i];
    for (size_t k = 0; k < object->fields.count; k++) {
      ses_copy_free(a, object->fields.items[k].key);
      ses_copy_free(a, object->fields.items[k].value);
    }
    SES_FREE(a, &object->fields);
    ses_copy_free(a, object->kind);
    ses_copy_free(a, object->name);
  }
  SES_FREE(a, &clip->objects);
  *clip = (ses_clip){0};
}

// ---- Taking a copy ----

// An object and everything below it, parents first. Returns where it is in the copy.
static size_t take(ses_session *ses, ses_clip *clip, spfx_id object, size_t parent) {
  spfx_at at = ses_at(ses, object);
  ses_clip_object copy = {.parent = parent, .from = object};
  copy.kind = ses_dup(ses->allocator, spfx_doc_kind(ses->store, at));
  size_t count = spfx_doc_keys(ses->store, at, NULL, 0);
  const char **keys = ses_arena_alloc(ses->frame, count * sizeof(*keys));
  spfx_doc_keys(ses->store, at, keys, count);
  for (size_t i = 0; i < count; i++) {
    const char *value = spfx_doc_get(ses->store, at, keys[i]);
    if (!value || !strcmp(keys[i], "parent")) continue; // Where it goes is said when it is put down.
    SES_PUSH(ses->allocator, &copy.fields,
             (ses_clip_field){ses_dup(ses->allocator, keys[i]), ses_dup(ses->allocator, value)});
  }
  size_t index = clip->objects.count;
  SES_PUSH(ses->allocator, &clip->objects, copy);
  size_t below = spfx_doc_children(ses->store, at, NULL, 0);
  spfx_id *ids = ses_arena_alloc(ses->frame, below * sizeof(*ids));
  spfx_doc_children(ses->store, at, ids, below);
  for (size_t i = 0; i < below; i++) take(ses, clip, ids[i], index);
  return index;
}

static void capture(ses_session *ses, const ses_item *tops, size_t count, ses_clip *clip) {
  ses_clip_free(ses, clip);
  clip->scene = ses->scene;
  ses_lens lens = ses_lens_edit(ses);
  ses_box box = {0};
  spfx_vec3 sum = {0};
  for (size_t i = 0; i < count; i++) {
    size_t index = take(ses, clip, tops[i].id, SIZE_MAX);
    ses_clip_object *object = &clip->objects.items[index];
    object->under = spfx_doc_parent(ses->store, ses_at(ses, tops[i].id));
    object->world = spfx_world_matrix(ses->edit, tops[i].entity);
    object->own = *spfx_transform_get(ses->edit, tops[i].entity);
    const char *name = spfx_entity_name(ses->edit, tops[i].entity);
    if (name[0]) object->name = ses_dup(ses->allocator, name);
    sum = spfx_vec3_add(sum, spfx_world_position(ses->edit, tops[i].entity));
    ses_bounds(ses, tops[i].entity, &lens, &box);
  }
  if (box.any)
    clip->middle = spfx_vec3_lerp(box.min, box.max, 0.5f);
  else if (count) // Everything is switched off, so only the places are left.
    clip->middle = spfx_vec3_scale(sum, 1.0f / (float)count);
}

// ---- Putting one down ----

typedef struct made {
  spfx_id *ids; // One for each object of the copy.
  const ses_clip *clip;
  bool prune; // Put into another scene: what it doesn't have is no longer referred to.
} made;

static spfx_id copy_of(const made *m, spfx_id from) {
  for (size_t i = 0; i < m->clip->objects.count; i++)
    if (m->clip->objects.items[i].from.value == from.value) return m->ids[i];
  return (spfx_id){0};
}

// Past the closing quote of the string that starts at `at`, or its end.
static const char *past_string(const char *at) {
  char quote = *at++;
  while (*at && *at != quote) at += quote == '"' && *at == '\\' && at[1] ? 2 : 1;
  return *at ? at + 1 : at;
}

// Takes one string out of the text of a list, with the comma that goes with it.
static void cut_out(const char *text, char *from, char *to) {
  char *after = to + strspn(to, " \t\r\n");
  if (*after == ',') {
    to = after + 1;
    to += strspn(to, " \t\r\n");
  } else {
    char *before = from;
    while (before > text && strchr(" \t\r\n", before[-1])) before--;
    if (before > text && before[-1] == ',') from = before - 1;
  }
  memmove(from, to, strlen(to) + 1);
}

// The same value, with references to copied things pointing at the copies. With `prune`, one to an object
// that the scene doesn't have is taken out; NULL if that was all the value said.
static const char *redirect(ses_session *ses, const char *value, const made *m) {
  const size_t length = SPFX_ID_TEXT_SIZE - 1;
  char *out = ses_text(ses->frame, "%s", value);
  for (char *at = out; (at = strpbrk(at, "\"'")) != NULL;) {
    char *end = out + (past_string(at) - out);
    char id[SPFX_ID_TEXT_SIZE] = {0};
    if (at[1] == '#' && strlen(at + 2) > length && strchr(" /\"'", at[2 + length]))
      memcpy(id, at + 2, length);
    spfx_id from = spfx_id_parse(id);
    spfx_id to = from.value ? copy_of(m, from) : (spfx_id){0};
    if (to.value) {
      spfx_id_format(to, id);
      memcpy(at + 2, id, length);
    } else if (from.value && m->prune && !spfx_doc_kind(ses->store, ses_at(ses, from))) {
      if (at == out && !*end) return NULL;
      cut_out(out, at, end);
      continue;
    }
    at = end;
  }
  return out;
}

typedef struct emptied { // A field that was left out, which may have been all that held its component.
  spfx_id object;
  const char *key;
} emptied;

// Adds every object of the copy and fills it. Those that were chosen go below `parents`, behind `afters` (may
// be NULL: at the end), one entry for each in order. Part of an open step.
static bool put_down(ses_session *ses, const ses_clip *clip, const spfx_id *parents, const spfx_id *afters,
                     made *m) {
  size_t count = clip->objects.count, chosen = 0;
  *m = (made){ses_arena_alloc(ses->frame, count * sizeof(spfx_id)), clip,
              clip->scene.value != ses->scene.value};
  for (size_t i = 0; i < count; i++) {
    const ses_clip_object *object = &clip->objects.items[i];
    bool top = object->parent == SIZE_MAX;
    spfx_id parent = top ? parents[chosen] : m->ids[object->parent];
    spfx_id after = top && afters ? afters[chosen] : (spfx_id){0};
    chosen += top;
    m->ids[i] = spfx_doc_add(ses->store, ses_at(ses, parent), object->kind, after).object;
    if (!m->ids[i].value) return false;
  }
  SES_LIST(emptied) left = {0};
  bool good = true;
  // Filled once all are there, so that a reference to a later one finds it.
  for (size_t i = 0; good && i < count; i++) {
    const ses_clip_object *object = &clip->objects.items[i];
    spfx_at to = ses_at(ses, m->ids[i]);
    for (size_t k = 0; good && k < object->fields.count; k++) {
      const ses_clip_field *field = &object->fields.items[k];
      // The names of the chosen ones are given below, so that they don't get in each other's way.
      if (object->parent == SIZE_MAX && !strcmp(field->key, "name")) continue;
      const char *value = redirect(ses, field->value, m);
      if (value)
        good = spfx_doc_copy_value(ses->store, to, field->key, value);
      else
        SES_PUSH(ses->allocator, &left, (emptied){to.object, field->key});
    }
  }
  for (size_t i = 0; good && i < left.count; i++) {
    const char *dot = strrchr(left.items[i].key, '.');
    if (!dot) continue;
    const char *component = ses_text(ses->frame, "%.*s", (int)(dot - left.items[i].key), left.items[i].key);
    spfx_at to = ses_at(ses, left.items[i].object);
    if (!spfx_doc_has_component(ses->store, to, component))
      good = spfx_doc_add_component(ses->store, to, component);
  }
  SES_FREE(ses->allocator, &left);
  for (size_t i = 0; good && i < count; i++) {
    const ses_clip_object *object = &clip->objects.items[i];
    if (object->parent != SIZE_MAX || !object->name) continue;
    spfx_at to = ses_at(ses, m->ids[i]);
    const char *name = ses_free_name(ses, spfx_doc_parent(ses->store, to), object->name);
    good = spfx_doc_set_string(ses->store, to, "name", name);
  }
  return good;
}

// Commits the step and selects the chosen ones of what was added, or gives everything up.
static bool keep_added(ses_session *ses, const made *m, bool good) {
  if (!good) {
    spfx_doc_cancel(ses->store);
    return false;
  }
  if (!ses_finish(ses)) return false;
  ses->selection.count = 0;
  for (size_t i = 0; i < m->clip->objects.count; i++)
    if (m->clip->objects.items[i].parent == SIZE_MAX)
      ses_select_item(ses, (ses_item){.id = m->ids[i]}, SES_SELECT_ADD);
  return true;
}

// ---- Duplicating ----

bool ses_duplicate_selection(ses_session *ses) {
  if (!ses_can_edit(ses) || !ses->edit) return false;
  size_t count;
  ses_item *items = ses_chosen_tops(ses, &count);
  if (!count ||
      !spfx_doc_begin(ses->store, ses_text(ses->frame, "Duplicate %s", ses_call_all(ses, items, count))))
    return false;
  ses_clip clip = {0};
  capture(ses, items, count, &clip);
  spfx_id *parents = ses_arena_alloc(ses->frame, count * sizeof(*parents));
  spfx_id *originals = ses_arena_alloc(ses->frame, count * sizeof(*originals));
  for (size_t i = 0; i < count; i++) {
    parents[i] = spfx_doc_parent(ses->store, ses_at(ses, items[i].id));
    originals[i] = items[i].id;
  }
  made m;
  bool good = put_down(ses, &clip, parents, originals, &m);
  good = keep_added(ses, &m, good);
  ses_clip_free(ses, &clip);
  return good;
}

// ---- Copying and pasting ----

bool ses_copy(ses_session *ses) {
  if (!ses_can_edit(ses) || !ses->edit) return false;
  size_t count;
  ses_item *items = ses_chosen_tops(ses, &count);
  if (!count) return false;
  capture(ses, items, count, &ses->clip);
  return true;
}

bool ses_cut(ses_session *ses) {
  if (!ses_copy(ses)) return false;
  size_t count;
  ses_item *items = ses_chosen_tops(ses, &count);
  if (!spfx_doc_begin(ses->store, ses_text(ses->frame, "Cut %s", ses_call_all(ses, items, count))))
    return false;
  for (size_t i = 0; i < count; i++) spfx_doc_remove(ses->store, ses_at(ses, items[i].id));
  if (!ses_finish(ses)) return false;
  ses_selection_update(ses);
  return true;
}

bool ses_can_paste(const ses_session *ses) {
  return ses->clip.objects.count && ses->edit && !ses_playing(ses);
}

// How far everything moves from where it was copied.
static spfx_vec3 way_to(ses_session *ses, const spfx_vec2 *pixel) {
  ses_lens lens = ses_lens_edit(ses);
  spfx_vec3 middle = ses->clip.middle;
  bool flat = ses->view.mode == SES_VIEW_2D;
  float snap = ses->view.snap;
  if (pixel && isfinite(pixel->x) && isfinite(pixel->y)) {
    // In 3D on the level the middle was at, so that nothing sinks into the ground.
    spfx_vec3 level = flat ? SPFX_VEC3(0, 0, 0) : SPFX_VEC3(0, middle.y, 0);
    spfx_vec3 normal = flat ? SPFX_VEC3(0, 0, 1) : SPFX_VEC3(0, 1, 0), place;
    if (!ses_lens_on_plane(&lens, *pixel, level, normal, &place) ||
        (!flat && spfx_vec3_distance(place, lens.position) > ses->view.pose.distance * SES_FARTHEST)) {
      place = ses_new_place(ses, pixel);
    } else if (snap > 0) {
      place.x = roundf(place.x / snap) * snap;
      if (flat)
        place.y = roundf(place.y / snap) * snap;
      else
        place.z = roundf(place.z / snap) * snap;
    }
    spfx_vec3 by = spfx_vec3_sub(place, middle);
    if (flat)
      by.z = 0;
    else
      by.y = 0;
    return by;
  }
  float step = BESIDE * ses->view.scale / ses_lens_scale(&lens, middle);
  if (snap > 0) step = spfx_max(1, roundf(step / snap)) * snap;
  step *= (float)(ses->clip.pasted + 1);
  return flat ? SPFX_VEC3(step, -step, 0) : SPFX_VEC3(step, 0, step);
}

bool ses_paste(ses_session *ses, const spfx_vec2 *pixel) {
  if (!ses_can_edit(ses) || !ses_can_paste(ses)) return false;
  const ses_clip *clip = &ses->clip;
  size_t chosen = 0;
  const char *name = NULL;
  spfx_id *parents = ses_arena_alloc(ses->frame, clip->objects.count * sizeof(*parents));
  spfx_mat4 *above = ses_arena_alloc(ses->frame, clip->objects.count * sizeof(*above));
  for (size_t i = 0; i < clip->objects.count; i++) {
    const ses_clip_object *object = &clip->objects.items[i];
    if (object->parent != SIZE_MAX) continue;
    name = object->name;
    spfx_entity had =
        object->under.value ? spfx_find_stable(ses->edit, ses_stable(ses, object->under)) : (spfx_entity){0};
    above[chosen] = spfx_mat4_identity();
    if (had.id && !ses_flattened(ses, had)) {
      parents[chosen] = object->under;
      above[chosen] = spfx_world_matrix(ses->edit, had);
    }
    chosen++;
  }
  spfx_vec3 by = way_to(ses, pixel);
  const char *what = chosen > 1 ? ses_text(ses->frame, "%zu things", chosen) : name ? name : "a thing";
  if (!spfx_doc_begin(ses->store, ses_text(ses->frame, "Paste %s", what))) return false;
  made m;
  bool good = put_down(ses, clip, parents, NULL, &m);
  for (size_t i = 0, k = 0; good && i < clip->objects.count; i++) {
    const ses_clip_object *object = &clip->objects.items[i];
    if (object->parent != SIZE_MAX) continue;
    spfx_mat4 world = object->world, inverse;
    world.m[12] += by.x;
    world.m[13] += by.y;
    world.m[14] += by.z;
    if (spfx_mat4_inverse(&above[k++], &inverse)) {
      spfx_mat4 local = spfx_mat4_mul(&inverse, &world);
      ses_write_local(ses, m.ids[i], &object->own, &local);
    }
  }
  if (!keep_added(ses, &m, good)) return false;
  if (!pixel) ses->clip.pasted++;
  return true;
}
