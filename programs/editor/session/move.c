// Where things stand in the outline, and keeping their place in the world when that changes.
#include "internal.h"

#include <float.h>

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

bool ses_flattened(const ses_session *ses, spfx_entity parent) {
  spfx_mat4 m = parent.id ? spfx_world_matrix(ses->edit, parent) : spfx_mat4_identity(), inverse;
  return !spfx_mat4_inverse(&m, &inverse);
}

void ses_write_local(ses_session *ses, spfx_id object, const spfx_transform *before, const spfx_mat4 *local) {
  spfx_vec3 position, scale;
  spfx_quat turn;
  spfx_mat4_to_trs(local, &position, &turn, &scale);
  // Only what really changes is written, so moving between parents that stand at the origin leaves no trace.
  if (!same_spot(position.x, before->position.x) || !same_spot(position.y, before->position.y) ||
      !same_spot(position.z, before->position.z))
    ses_set_vec3(ses, object, "transform.position", ses_tidy(position, 1e-4f));
  spfx_quat was = spfx_quat_from_euler(before->rotation);
  float same = fabsf(turn.x * was.x + turn.y * was.y + turn.z * was.z + turn.w * was.w);
  bool turned = same < 1 - 1e-6f, sized = !about3(scale, before->scale);
  // A mirrored thing can be described in several ways; if it's the same one, its own words stay.
  spfx_mat4 told = spfx_mat4_from_trs(before->position, was, before->scale);
  bool equal = true;
  for (int i = 0; i < 12; i++) equal = equal && about(told.m[i], local->m[i]);
  if (equal) return;
  if (turned) ses_set_vec3(ses, object, "transform.rotation", ses_tidy(spfx_quat_to_euler(turn), 1e-3f));
  if (sized) ses_set_vec3(ses, object, "transform.scale", ses_tidy(scale, 1e-4f));
}

// Writes the transform that leaves an entity where it is below another parent.
static void keep_place(ses_session *ses, ses_item item, spfx_entity parent) {
  spfx_mat4 now = spfx_world_matrix(ses->edit, item.entity), inverse;
  spfx_mat4 above = parent.id ? spfx_world_matrix(ses->edit, parent) : spfx_mat4_identity();
  if (!spfx_mat4_inverse(&above, &inverse)) return;
  spfx_mat4 local = spfx_mat4_mul(&inverse, &now);
  spfx_transform before = *spfx_transform_get(ses->edit, item.entity);
  ses_write_local(ses, item.id, &before, &local);
}

// ---- One thing ----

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
  if (!stays && ses_flattened(ses, parent.entity)) {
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
  if (!stays && !ses_flattened(ses, old)) keep_place(ses, item, parent.entity);
  spfx_doc_move(ses->store, ses_at(ses, item.id), parent.id, after.id);
  return ses_finish(ses);
}

// ---- Several ----

typedef struct moving {
  ses_item *things; // Without those that go along with another, in the order of the outline.
  size_t count;
  ses_item parent;
  spfx_id after; // As spfx_doc_move takes it, and none of those moved.
  bool nothing;  // They are there already.
} moving;

static bool moved(const moving *m, spfx_id object) {
  for (size_t i = 0; i < m->count; i++)
    if (m->things[i].id.value == object.value) return true;
  return false;
}

static spfx_id *siblings_of(ses_session *ses, spfx_id parent, size_t *count) {
  *count = spfx_doc_children(ses->store, ses_at(ses, parent), NULL, 0);
  spfx_id *ids = ses_arena_alloc(ses->frame, *count * sizeof(*ids));
  spfx_doc_children(ses->store, ses_at(ses, parent), ids, *count);
  return ids;
}

// Whether the siblings would stand as they do now.
static bool stays_put(ses_session *ses, const moving *m) {
  for (size_t i = 0; i < m->count; i++)
    if (spfx_parent(ses->edit, m->things[i].entity).id != m->parent.entity.id) return false;
  size_t count, at = 0;
  const spfx_id *now = siblings_of(ses, m->parent.id, &count);
  spfx_id *then = ses_arena_alloc(ses->frame, count * sizeof(*then));
  bool placed = false;
  for (size_t k = 0; k <= count; k++) { // The order they would be in.
    bool here = m->after.value == SPFX_DOC_FIRST.value ? k == 0
                : m->after.value                       ? k > 0 && now[k - 1].value == m->after.value
                                                       : k == count;
    for (size_t i = 0; here && !placed && i < m->count; i++) then[at++] = m->things[i].id;
    placed |= here;
    if (k < count && !moved(m, now[k])) then[at++] = now[k];
  }
  return at == count && !memcmp(then, now, count * sizeof(*now));
}

// The sibling before one that is being moved itself, which is where the others go.
static spfx_id before_moved(ses_session *ses, const moving *m, spfx_id after) {
  size_t count, at = 0;
  const spfx_id *ids = siblings_of(ses, m->parent.id, &count);
  while (at < count && ids[at].value != after.value) at++;
  while (at < count && moved(m, ids[at]))
    if (!at--) return SPFX_DOC_FIRST;
  return at < count ? ids[at] : after;
}

// NULL if they can be moved, and then *m says how. Changes nothing.
static const char *judge(ses_session *ses, const ses_item *items, size_t count, ses_item parent,
                         ses_item after, moving *m) {
  *m = (moving){0};
  if (ses_playing(ses)) return "Nothing can be moved while the game runs.";
  if (!ses->edit) return "There is no scene open.";
  if (!items || !count) return "Nothing is chosen to move.";
  ses_item *found = ses_arena_alloc(ses->frame, count * sizeof(*found));
  for (size_t i = 0; i < count; i++) {
    found[i] = ses_item_of(ses, ses_entity(ses, items[i]));
    if (!found[i].id.value) return "Something that should be moved is no longer there.";
  }
  m->things = ses_tops(ses, found, count, &m->count);
  bool top = !parent.id.value && !parent.entity.id;
  m->parent = ses_item_of(ses, ses_entity(ses, parent));
  if (!top && !m->parent.id.value) return "What they should go into is no longer there.";
  for (size_t i = 0; i < m->count; i++) {
    ses_item thing = m->things[i];
    if (thing.id.value == m->parent.id.value)
      return ses_text(ses->frame, "%s can't be put into itself.", ses_call_it(ses, thing));
    if (ses_above(ses->edit, thing.entity, m->parent.entity))
      return ses_text(ses->frame, "%s can't be put into %s, which is inside it.", ses_call_it(ses, thing),
                      ses_call_it(ses, m->parent));
  }
  m->after = after.id;
  if (after.id.value != SPFX_DOC_FIRST.value && (after.id.value || after.entity.id)) {
    after = ses_item_of(ses, ses_entity(ses, after));
    if (!after.id.value || spfx_parent(ses->edit, after.entity).id != m->parent.entity.id)
      return "The place they should go to is no longer there.";
    m->after = before_moved(ses, m, after.id);
  }
  for (size_t i = 0; i < m->count; i++)
    if (spfx_parent(ses->edit, m->things[i].entity).id != m->parent.entity.id &&
        ses_flattened(ses, m->parent.entity))
      return ses_text(ses->frame, "%s can't be put into %s, because that is scaled to nothing.",
                      ses_call_it(ses, m->things[i]), ses_call_it(ses, m->parent));
  m->nothing = stays_put(ses, m);
  return NULL;
}

// Keeps the reason for whoever asked.
static void explain(ses_session *ses, const char *reason, const char **why) {
  char *kept = ses_dup(ses->allocator, reason); // Before the old one goes, which `reason` could be.
  ses_copy_free(ses->allocator, ses->why);
  ses->why = kept;
  if (why) *why = kept;
}

bool ses_can_move_items(ses_session *ses, const ses_item *items, size_t count, ses_item parent,
                        ses_item after, const char **why) {
  moving m;
  const char *reason = judge(ses, items, count, parent, after, &m);
  explain(ses, reason, why);
  return !reason;
}

static const char *label_of(ses_session *ses, const moving *m) {
  const char *what = ses_call_all(ses, m->things, m->count);
  spfx_entity from = {0};
  bool stays = true, together = true;
  for (size_t i = 0; i < m->count; i++) {
    spfx_entity old = spfx_parent(ses->edit, m->things[i].entity);
    together = together && (!i || old.id == from.id);
    stays = stays && old.id == m->parent.entity.id;
    from = old;
  }
  if (stays) return ses_text(ses->frame, "Reorder %s", what);
  if (m->parent.id.value) return ses_text(ses->frame, "Move %s into %s", what, ses_call_it(ses, m->parent));
  if (together && from.id)
    return ses_text(ses->frame, "Move %s out of %s", what, ses_call_it(ses, ses_item_of(ses, from)));
  return ses_text(ses->frame, "Move %s to the top", what);
}

bool ses_move_items(ses_session *ses, const ses_item *items, size_t count, ses_item parent, ses_item after) {
  if (!ses_playing(ses)) ses_settle(ses);
  moving m;
  const char *reason = judge(ses, items, count, parent, after, &m);
  explain(ses, reason, NULL);
  if (reason) return false;
  if (m.nothing) return true;
  if (!spfx_doc_begin(ses->store, label_of(ses, &m))) return false;
  spfx_id place = m.after;
  for (size_t i = 0; i < m.count; i++) {
    ses_item thing = m.things[i];
    spfx_entity old = spfx_parent(ses->edit, thing.entity);
    if (old.id != m.parent.entity.id && !ses_flattened(ses, old)) keep_place(ses, thing, m.parent.entity);
    spfx_doc_move(ses->store, ses_at(ses, thing.id), m.parent.id, place);
    if (place.value) place = thing.id; // Each behind the one before; at the end they line up by themselves.
  }
  return ses_finish(ses);
}
