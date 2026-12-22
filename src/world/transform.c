// Transforms: writing them, composing world matrices for what moved, and blending between ticks for drawing.
#include "world/wld_internal.h"

// A pose's prev_* members mean something only while its record is WLD_MOVED; otherwise it is drawn where it
// is. Every slot list here may hold stale entries, so the record's flags decide.

#define NOT_FINITE_HINT "Look for a division by zero or the square root of a negative number."

static const wld_affine identity = {{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}};

// ---- Matrices ----

static bool finite3(spfx_vec3 v) {
  return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static bool same3(spfx_vec3 a, spfx_vec3 b) {
  return !memcmp(&a, &b, sizeof(a)); // Bits, so that a NaN equals itself.
}

static spfx_vec3 column(const wld_affine *a, int c) {
  return SPFX_VEC3(a->m[c], a->m[4 + c], a->m[8 + c]);
}

// The direction of v, however long it is; false if it has none.
static bool direction(spfx_vec3 v, spfx_vec3 *out) {
  float big = spfx_max(fabsf(v.x), spfx_max(fabsf(v.y), fabsf(v.z)));
  if (!finite3(v) || !(big > 1e-20f)) return false;
  *out = spfx_vec3_normalize(spfx_vec3_scale(v, 1.0f / big));
  return true;
}

// The part of v at right angles to the unit vector u, as a unit vector; false if v runs along u.
static bool across(spfx_vec3 v, spfx_vec3 u, spfx_vec3 *out) {
  spfx_vec3 d;
  if (!direction(v, &d)) return false;
  d = spfx_vec3_sub(d, spfx_vec3_scale(u, spfx_vec3_dot(d, u)));
  return spfx_vec3_length(d) > 1e-4f && direction(d, out);
}

static wld_affine affine_trs(spfx_vec3 t, spfx_quat q, spfx_vec3 s) {
  q = spfx_quat_normalize(q);
  float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
  float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
  float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
  return (wld_affine){{(1 - 2 * (yy + zz)) * s.x, 2 * (xy - wz) * s.y, 2 * (xz + wy) * s.z, t.x,
                       2 * (xy + wz) * s.x, (1 - 2 * (xx + zz)) * s.y, 2 * (yz - wx) * s.z, t.y,
                       2 * (xz - wy) * s.x, 2 * (yz + wx) * s.y, (1 - 2 * (xx + yy)) * s.z, t.z}};
}

// a * b: b first.
static wld_affine affine_mul(const wld_affine *a, const wld_affine *b) {
  wld_affine r;
  for (int row = 0; row < 3; row++) {
    const float *m = &a->m[row * 4];
    for (int c = 0; c < 4; c++) r.m[row * 4 + c] = m[0] * b->m[c] + m[1] * b->m[4 + c] + m[2] * b->m[8 + c];
    r.m[row * 4 + 3] += m[3];
  }
  return r;
}

static bool affine_finite(const wld_affine *a) {
  float zero = 0.0f;
  for (int i = 0; i < 12; i++) zero += a->m[i] * 0.0f; // NaN for NaN and for infinity.
  return zero == 0.0f;
}

// False when `a` flattens space, so nothing can be expressed inside it.
static bool affine_inverse(const wld_affine *a, wld_affine *out) {
  spfx_vec3 x = column(a, 0), y = column(a, 1), z = column(a, 2), t = column(a, 3);
  spfx_vec3 rows[3] = {spfx_vec3_cross(y, z), spfx_vec3_cross(z, x), spfx_vec3_cross(x, y)};
  float det = spfx_vec3_dot(x, rows[0]);
  // Relative to the axes' lengths, because rounding leaves a flattened matrix a tiny determinant.
  float size = spfx_vec3_length(x) * spfx_vec3_length(y) * spfx_vec3_length(z);
  if (!(fabsf(det) > 1e-6f * size) || !isfinite(1.0f / det)) return false;
  for (int i = 0; i < 3; i++) {
    spfx_vec3 r = spfx_vec3_scale(rows[i], 1.0f / det);
    out->m[i * 4] = r.x;
    out->m[i * 4 + 1] = r.y;
    out->m[i * 4 + 2] = r.z;
    out->m[i * 4 + 3] = -spfx_vec3_dot(r, t);
  }
  return affine_finite(out);
}

static spfx_vec3 affine_vector(const wld_affine *a, spfx_vec3 v) {
  return SPFX_VEC3(a->m[0] * v.x + a->m[1] * v.y + a->m[2] * v.z,
                   a->m[4] * v.x + a->m[5] * v.y + a->m[6] * v.z,
                   a->m[8] * v.x + a->m[9] * v.y + a->m[10] * v.z);
}

static spfx_mat4 to_mat4(const wld_affine *a) {
  const float *m = a->m;
  return (spfx_mat4){{m[0], m[4], m[8], 0, m[1], m[5], m[9], 0, m[2], m[6], m[10], 0, m[3], m[7], m[11], 1}};
}

// The rotation that takes the X, Y and Z axes to three unit vectors at right angles.
static spfx_quat quat_from_axes(spfx_vec3 x, spfx_vec3 y, spfx_vec3 z) {
  spfx_mat4 m = {{x.x, x.y, x.z, 0, y.x, y.y, y.z, 0, z.x, z.y, z.z, 0, 0, 0, 0, 1}};
  spfx_quat q;
  spfx_mat4_to_trs(&m, NULL, &q, NULL);
  return q;
}

// ---- Local transforms ----

// The rotation of the pose's angles. Angles that are not numbers leave the last good one.
static spfx_quat rotation_of(const wld_pose *p) {
  if (!finite3(p->local.rotation) || same3(p->local.rotation, p->seen_rotation)) return p->rotation;
  return spfx_quat_from_euler(p->local.rotation);
}

static void keep_rotation(wld_pose *p) {
  p->rotation = rotation_of(p);
  if (finite3(p->local.rotation)) p->seen_rotation = p->local.rotation;
}

// Takes the pose as it is now to be where it was last tick.
static void remember(wld_pose *p) {
  keep_rotation(p);
  p->prev_position = p->local.position;
  p->prev_scale = p->local.scale;
  p->prev_rotation = p->rotation;
}

static bool local_matrix(const wld_pose *p, wld_affine *out) {
  // Checked here because a rotation made of NaN would be taken for no rotation.
  if (!finite3(p->local.rotation)) return false;
  *out = affine_trs(p->local.position, rotation_of(p), p->local.scale);
  return true;
}

static spfx_vec3 blend(spfx_vec3 from, spfx_vec3 to, float t) {
  return finite3(from) && !same3(from, to) ? spfx_vec3_lerp(from, to, t) : to;
}

// The local matrix to draw: between the last tick and this one, except for what was written since.
static bool drawn_local(const spfx_world *w, uint32_t slot, wld_affine *out) {
  const wld_record *rec = wld_record_at(w, slot);
  const wld_pose *p = wld_pose_at(w, slot);
  if ((rec->flags & (WLD_MOVED | WLD_SNAP)) != WLD_MOVED) return local_matrix(p, out);
  if (!finite3(p->local.rotation)) return false;
  const spfx_transform *now = &p->local;
  const spfx_transform *before = rec->flags & WLD_FRAME_EDIT ? &w->framed_before.items[p->framed] : NULL;
  spfx_vec3 position = now->position, scale = now->scale;
  spfx_quat rotation = rotation_of(p);
  if (!before || same3(before->position, position)) position = blend(p->prev_position, position, w->alpha);
  if (!before || same3(before->scale, scale)) scale = blend(p->prev_scale, scale, w->alpha);
  if ((!before || same3(before->rotation, now->rotation)) &&
      memcmp(&p->prev_rotation, &rotation, sizeof(rotation)))
    rotation = spfx_quat_slerp(p->prev_rotation, rotation, w->alpha);
  *out = affine_trs(position, rotation, scale);
  return true;
}

// parent * local, or local alone for a root. False, leaving *out alone, if the result is not finite.
static bool compose(const wld_affine *parent, const wld_affine *local, wld_affine *out) {
  wld_affine r = parent ? affine_mul(parent, local) : *local;
  if (!affine_finite(&r)) return false;
  *out = r;
  return true;
}

// ---- Composing ----

static bool has_ancestor(const spfx_world *w, uint32_t slot, uint32_t flags) {
  for (uint32_t link = wld_record_at(w, slot)->parent; link; link = wld_record_at(w, link - 1)->parent)
    if (wld_record_at(w, link - 1)->flags & flags) return true;
  return false;
}

// Composes down from the highest entity on the way to `slot` that has one of the `stale` flags. A matrix
// that would not be finite is replaced by the last good one, as the flush does.
static wld_affine compose_chain(const spfx_world *w, uint32_t slot, uint32_t stale, bool drawn) {
  if (wld_record_at(w, slot)->flags & WLD_HELD) return wld_pose_at(w, slot)->world;
  uint32_t chain[SPFX_MAX_DEPTH];
  int count = 0, top = -1;
  for (uint32_t link = slot + 1; link && count < BAS_COUNT(chain);) {
    const wld_record *rec = wld_record_at(w, link - 1);
    if (rec->flags & stale) top = count;
    chain[count++] = link - 1;
    link = rec->parent;
  }
  if (top < 0) return wld_pose_at(w, slot)->world;
  uint32_t above = wld_record_at(w, chain[top])->parent;
  wld_affine m = above ? wld_pose_at(w, above - 1)->world : identity;
  for (int i = top; i >= 0; i--) {
    bool root = i == top && !above;
    wld_affine local, next;
    bool good = drawn ? drawn_local(w, chain[i], &local) : local_matrix(wld_pose_at(w, chain[i]), &local);
    m = good && compose(root ? NULL : &m, &local, &next) ? next : wld_pose_at(w, chain[i])->world;
  }
  return m;
}

wld_affine wld_transform_current(const spfx_world *w, uint32_t slot) {
  return compose_chain(w, slot, WLD_DIRTY, false);
}

static wld_affine drawn_matrix(const spfx_world *w, uint32_t slot) {
  if (w->render_ready && (!w->dirty.count || (!(wld_record_at(w, slot)->flags & WLD_DIRTY) &&
                                              !has_ancestor(w, slot, WLD_DIRTY))))
    return wld_pose_at(w, slot)->render;
  // Above everything that moves or is out of date, what is drawn is the world matrix.
  return compose_chain(w, slot, WLD_DIRTY | WLD_MOVED, true);
}

static void report_not_finite(const spfx_world *w, uint32_t slot) {
  const wld_pose *p = wld_pose_at(w, slot);
  const char *name = wld_name_at(w, slot), *quote = *name ? "\"" : "";
  wld_site_label who = wld_site_text(w, p->wrote_path, p->wrote_line);
  wld_report(w, "world.non-finite", wld_handle_at(w, slot), p->wrote_path, p->wrote_line, NOT_FINITE_HINT,
             "%s gave %s%s%s a transform that isn't a finite number, so it stays where it was.", who.text,
             quote, *name ? name : "an unnamed entity", quote);
}

static void update_node(spfx_world *w, uint32_t slot) {
  wld_record *rec = wld_record_at(w, slot);
  wld_pose *p = wld_pose_at(w, slot);
  const wld_affine *parent = rec->parent ? &wld_pose_at(w, rec->parent - 1)->world : NULL;
  wld_affine local;
  keep_rotation(p);
  if (!local_matrix(p, &local) || !compose(parent, &local, &p->world)) report_not_finite(w, slot);
  p->render = p->world;
  rec->flags &= ~(uint32_t)WLD_DIRTY;
}

// Parents are done first, so their drawn matrices are ready.
static void sync_node(spfx_world *w, uint32_t slot) {
  const wld_record *rec = wld_record_at(w, slot);
  wld_pose *p = wld_pose_at(w, slot);
  const wld_affine *parent = rec->parent ? &wld_pose_at(w, rec->parent - 1)->render : NULL;
  wld_affine local;
  if (!drawn_local(w, slot, &local) || !compose(parent, &local, &p->render)) p->render = p->world;
}

// Ends the smoothing of every channel written since the last tick, so that it shows as written.
static void settle_frame_writes(spfx_world *w) {
  for (int i = 0; i < w->framed.count; i++) {
    uint32_t slot = w->framed.items[i];
    wld_record *rec = wld_record_at(w, slot);
    wld_pose *p = wld_pose_at(w, slot);
    if (!(rec->flags & WLD_FRAME_EDIT) || p->framed != (uint32_t)i) continue;
    const spfx_transform *before = &w->framed_before.items[i];
    if (!same3(before->position, p->local.position)) p->prev_position = p->local.position;
    if (!same3(before->scale, p->local.scale)) p->prev_scale = p->local.scale;
    if (!same3(before->rotation, p->local.rotation)) p->prev_rotation = rotation_of(p);
    rec->flags &= ~(uint32_t)WLD_FRAME_EDIT;
  }
  w->framed.count = 0;
  w->framed_before.count = 0;
}

void wld_transforms_update(spfx_world *w) {
  settle_frame_writes(w);
  for (int i = 0; i < w->dirty.count; i++) {
    uint32_t slot = w->dirty.items[i];
    // One under another dirty entity is reached from that one.
    if (!(wld_record_at(w, slot)->flags & WLD_DIRTY) || has_ancestor(w, slot, WLD_DIRTY)) continue;
    for (uint32_t at = slot + 1; at; at = wld_walk(w, at, slot + 1, false)) update_node(w, at - 1);
  }
  w->dirty.count = 0;
  w->render_ready = false;
}

void wld_transforms_hold(spfx_world *w) {
  // All are worked out before any flag is cleared, because one may hang under another.
  for (int i = 0; i < w->graveyard.count; i++) {
    uint32_t slot = w->graveyard.items[i];
    if (!(wld_record_at(w, slot)->flags & WLD_AWAIT)) continue;
    wld_pose *p = wld_pose_at(w, slot);
    p->world = p->render = wld_transform_current(w, slot);
  }
  for (int i = 0; i < w->graveyard.count; i++) {
    wld_record *rec = wld_record_at(w, w->graveyard.items[i]);
    // Smoothing ends too, or the next frame would draw it under its parent again.
    if (rec->flags & WLD_AWAIT)
      rec->flags = (rec->flags & ~(uint32_t)(WLD_DIRTY | WLD_MOVED | WLD_SNAP | WLD_FRAME_EDIT)) | WLD_HELD;
  }
}

void wld_transforms_tick_begin(spfx_world *w) {
  settle_frame_writes(w);
  // What moved last tick has arrived: draw it where it is. Children that moved have their own entry.
  for (int i = 0; i < w->moved.count; i++) {
    uint32_t slot = w->moved.items[i];
    if (!(wld_record_at(w, slot)->flags & WLD_MOVED)) continue;
    for (uint32_t at = slot + 1; at;) {
      bool own = at != slot + 1 && (wld_record_at(w, at - 1)->flags & WLD_MOVED);
      if (!own) wld_pose_at(w, at - 1)->render = wld_pose_at(w, at - 1)->world;
      at = wld_walk(w, at, slot + 1, own);
    }
  }
  for (int i = 0; i < w->moved.count; i++) wld_record_at(w, w->moved.items[i])->flags &= ~(uint32_t)WLD_MOVED;
  w->moved.count = 0;
  w->render_ready = false;
}

void wld_transforms_tick_end(spfx_world *w) {
  for (int i = 0; i < w->snapped.count; i++) {
    uint32_t slot = w->snapped.items[i];
    wld_record *rec = wld_record_at(w, slot);
    if (!(rec->flags & WLD_SNAP)) continue;
    remember(wld_pose_at(w, slot));
    rec->flags &= ~(uint32_t)WLD_SNAP;
  }
  w->snapped.count = 0;
}

void wld_transforms_frame_sync(spfx_world *w) {
  wld_transforms_update(w);
  for (int i = 0; i < w->moved.count; i++) {
    uint32_t slot = w->moved.items[i];
    if (!(wld_record_at(w, slot)->flags & WLD_MOVED) || has_ancestor(w, slot, WLD_MOVED)) continue;
    for (uint32_t at = slot + 1; at; at = wld_walk(w, at, slot + 1, false)) sync_node(w, at - 1);
  }
  w->render_ready = true;
}

// ---- Writing ----

static bool in_tick(const spfx_world *w) {
  return w->phase == WLD_TICK || w->phase == WLD_DELIVER;
}

void wld_transform_mark(spfx_world *w, uint32_t slot) {
  wld_record *rec = wld_record_at(w, slot);
  if (rec->flags & WLD_DIRTY) return;
  rec->flags |= WLD_DIRTY;
  BAS_PUSH(w->allocator, &w->dirty, slot);
}

// Shows the pose where it is now, without sliding there.
static void snap(spfx_world *w, uint32_t slot) {
  wld_record *rec = wld_record_at(w, slot);
  if (!in_tick(w)) {
    if (rec->flags & WLD_MOVED) remember(wld_pose_at(w, slot));
  } else if (!(rec->flags & WLD_SNAP)) {
    rec->flags |= WLD_SNAP;
    BAS_PUSH(w->allocator, &w->snapped, slot);
  }
}

// Call before changing a pose. In a tick it notes where the entity was; outside one, what a moving entity
// held, so that only the channels that change stop being smoothed.
static wld_pose *begin_write(spfx_world *w, uint32_t slot, const char *file, int line) {
  wld_record *rec = wld_record_at(w, slot);
  wld_pose *p = wld_pose_at(w, slot);
  if (in_tick(w)) {
    if (!(rec->flags & (WLD_MOVED | WLD_SNAP))) {
      remember(p);
      rec->flags |= WLD_MOVED;
      BAS_PUSH(w->allocator, &w->moved, slot);
    }
  } else if ((rec->flags & (WLD_MOVED | WLD_FRAME_EDIT)) == WLD_MOVED) {
    p->framed = (uint32_t)w->framed.count;
    BAS_PUSH(w->allocator, &w->framed, slot);
    BAS_PUSH(w->allocator, &w->framed_before, p->local);
    rec->flags |= WLD_FRAME_EDIT;
  }
  wld_site(w, &file, &line);
  p->wrote_path = file;
  p->wrote_line = line;
  wld_transform_mark(w, slot);
  return p;
}

// Refuses a value that is not finite before it is stored, naming the line that passed it.
static bool refuse(const spfx_world *w, uint32_t slot, spfx_vec3 value, const char *file, int line) {
  if (finite3(value)) return false;
  const char *name = wld_name_at(w, slot), *quote = *name ? "\"" : "";
  wld_site_label who = wld_site_text(w, file, line);
  wld_report(w, "world.non-finite", wld_handle_at(w, slot), file, line, NOT_FINITE_HINT,
             "%s gave %s%s%s a position that isn't a finite number, so it stays where it was.", who.text,
             quote, *name ? name : "an unnamed entity", quote);
  return true;
}

void wld_transform_spawn(spfx_world *w, uint32_t slot, const spfx_spawn_desc *desc, const char *file,
                         int line) {
  wld_record *rec = wld_record_at(w, slot);
  wld_pose *p = wld_pose_at(w, slot);
  spfx_transform local = {.scale = {1, 1, 1}};
  if (desc) {
    local.position = desc->position;
    local.rotation = desc->rotation;
    spfx_vec3 s = desc->scale;
    if (s.x != 0.0f || s.y != 0.0f || s.z != 0.0f) local.scale = s;
  }
  bool bad = !finite3(local.position) || !finite3(local.rotation) || !finite3(local.scale);
  if (!finite3(local.position)) local.position = SPFX_VEC3(0, 0, 0);
  if (!finite3(local.rotation)) local.rotation = SPFX_VEC3(0, 0, 0);
  if (!finite3(local.scale)) local.scale = SPFX_VEC3(1, 1, 1);

  wld_site(w, &file, &line);
  *p = (wld_pose){
      .local = local, .world = identity, .render = identity, .wrote_path = file, .wrote_line = line};
  rec->flags &= ~(uint32_t)(WLD_DIRTY | WLD_MOVED | WLD_SNAP | WLD_FRAME_EDIT);
  if (in_tick(w)) snap(w, slot);
  wld_transform_mark(w, slot);
  if (bad)
    wld_report(w, "world.non-finite", wld_handle_at(w, slot), file, line, NOT_FINITE_HINT,
               "A spawn description held a value that isn't a finite number, so the default was used.");
}

// Writes the position, rotation and scale that reproduce `m`, keeping what the old ones said where they
// still fit: the signs of the scale, the angles of an unchanged rotation, and the heading of an axis that
// has been scaled away. Shear is lost.
static void set_local(wld_pose *p, const wld_affine *m) {
  spfx_vec3 col[3] = {column(m, 0), column(m, 1), column(m, 2)}, axis[3];
  float sign[3] = {p->local.scale.x < 0 ? -1.0f : 1.0f, p->local.scale.y < 0 ? -1.0f : 1.0f,
                   p->local.scale.z < 0 ? -1.0f : 1.0f};
  float det = spfx_vec3_dot(spfx_vec3_cross(col[0], col[1]), col[2]);
  if (det != 0.0f && (det < 0.0f) != (sign[0] * sign[1] * sign[2] < 0.0f)) sign[0] = -sign[0];

  float scale[3];
  int first = -1, second = -1;
  for (int i = 0; i < 3; i++) {
    scale[i] = sign[i] * spfx_vec3_length(col[i]);
    if (!direction(spfx_vec3_scale(col[i], sign[i]), &axis[i])) continue;
    if (first < 0)
      first = i;
    else if (second < 0)
      second = i;
  }
  p->local.position = column(m, 3);
  p->local.scale = SPFX_VEC3(scale[0], scale[1], scale[2]);
  if (first < 0) return; // Scaled to nothing: there is nothing to turn.

  spfx_quat old = rotation_of(p);
  spfx_vec3 u = axis[first], v;
  if (second < 0 || !across(axis[second], u, &v)) {
    // Only one axis has a direction: stay as close to the old rotation as it allows.
    second = (first + 1) % 3;
    spfx_vec3 hint = SPFX_VEC3(second == 0, second == 1, second == 2);
    if (!across(spfx_quat_rotate(old, hint), u, &v) && !across(SPFX_VEC3(1, 0, 0), u, &v))
      across(SPFX_VEC3(0, 1, 0), u, &v);
  }
  spfx_vec3 basis[3];
  basis[first] = u;
  basis[second] = v;
  basis[3 - first - second] = second == (first + 1) % 3 ? spfx_vec3_cross(u, v) : spfx_vec3_cross(v, u);
  spfx_quat q = quat_from_axes(basis[0], basis[1], basis[2]);

  spfx_quat was = spfx_quat_normalize(old);
  float dot = q.x * was.x + q.y * was.y + q.z * was.z + q.w * was.w;
  float side = dot < 0.0f ? -1.0f : 1.0f; // q and -q are the same rotation.
  if (fabsf(q.x - side * was.x) < 1e-6f && fabsf(q.y - side * was.y) < 1e-6f &&
      fabsf(q.z - side * was.z) < 1e-6f && fabsf(q.w - side * was.w) < 1e-6f)
    return;
  p->local.rotation = spfx_quat_to_euler(q);
  p->rotation = q;
  p->seen_rotation = p->local.rotation;
}

void wld_transform_keep(spfx_world *w, uint32_t slot, const wld_affine *world) {
  const wld_record *rec = wld_record_at(w, slot);
  wld_affine local = *world;
  bool held = true;
  if (rec->parent) {
    wld_affine parent = wld_transform_current(w, rec->parent - 1), inverse;
    held = affine_inverse(&parent, &inverse);
    if (held) local = affine_mul(&inverse, world);
  }
  // Under a parent that flattens space no local transform can keep the place, so it stays as it is.
  if (held && affine_finite(&local)) {
    wld_pose next = *wld_pose_at(w, slot);
    set_local(&next, &local);
    if (finite3(next.local.scale) && finite3(next.local.rotation)) *wld_pose_at(w, slot) = next;
  }
  wld_transform_reparented(w, slot);
}

void wld_transform_reparented(spfx_world *w, uint32_t slot) {
  snap(w, slot); // The previous pose was relative to the old parent.
  wld_transform_mark(w, slot);
}

const spfx_transform *spfx_transform_get(const spfx_world *w, spfx_entity e) {
  uint32_t slot;
  return wld_find(w, e, &slot) ? &wld_pose_at(w, slot)->local : NULL;
}

spfx_transform *spfx_transform_edit_at(spfx_world *w, spfx_entity e, const char *file, int line) {
  uint32_t slot;
  if (!wld_find_write(w, e, &slot, file, line, "wrote to the transform of")) {
    memset(w->scratch, 0, sizeof(spfx_transform));
    return (spfx_transform *)w->scratch;
  }
  return &begin_write(w, slot, file, line)->local;
}

void spfx_move_at(spfx_world *w, spfx_entity e, spfx_vec3 delta, const char *file, int line) {
  uint32_t slot;
  if (!wld_find_write(w, e, &slot, file, line, "moved")) return;
  spfx_vec3 to = spfx_vec3_add(wld_pose_at(w, slot)->local.position, delta);
  if (refuse(w, slot, to, file, line)) return;
  wld_pose *p = begin_write(w, slot, file, line);
  p->local.position = to;
  if (!in_tick(w)) p->prev_position = to;
}

void spfx_teleport_at(spfx_world *w, spfx_entity e, spfx_vec3 position, const char *file, int line) {
  uint32_t slot;
  if (!wld_find_write(w, e, &slot, file, line, "teleported")) return;
  if (refuse(w, slot, position, file, line)) return;
  begin_write(w, slot, file, line)->local.position = position;
  snap(w, slot);
}

void spfx_face_at(spfx_world *w, spfx_entity e, spfx_vec3 point, const char *file, int line) {
  uint32_t slot;
  if (!wld_find_write(w, e, &slot, file, line, "turned")) return;
  if (refuse(w, slot, point, file, line)) return;
  const wld_record *rec = wld_record_at(w, slot);
  const wld_pose *now = wld_pose_at(w, slot);
  wld_affine world = wld_transform_current(w, slot);
  spfx_vec3 to = spfx_vec3_sub(point, column(&world, 3)), up = {0, 1, 0};
  if (rec->parent) { // Work in the parent's space, where the angles are.
    wld_affine parent = wld_transform_current(w, rec->parent - 1), inverse;
    if (!affine_inverse(&parent, &inverse)) return;
    to = affine_vector(&inverse, to);
    up = affine_vector(&inverse, up);
  }
  // A mirrored axis shows the other way round, so aim it the other way.
  spfx_vec3 x, z;
  if (!direction(spfx_vec3_scale(to, now->local.scale.z < 0 ? 1.0f : -1.0f), &z)) return;
  if (now->local.scale.y < 0) up = spfx_vec3_scale(up, -1.0f);
  if (!across(spfx_vec3_cross(up, z), z, &x)) {
    // Straight up or down: keep the heading.
    spfx_quat old = rotation_of(now);
    if (!across(spfx_quat_rotate(old, SPFX_VEC3(1, 0, 0)), z, &x) &&
        !across(spfx_quat_rotate(old, SPFX_VEC3(0, 1, 0)), z, &x) && !across(SPFX_VEC3(1, 0, 0), z, &x))
      return;
  }
  spfx_quat q = quat_from_axes(x, spfx_vec3_cross(z, x), z);
  wld_pose *p = begin_write(w, slot, file, line);
  p->local.rotation = spfx_quat_to_euler(q);
  p->rotation = q; // Exact, where the angles are not: near straight up they lose precision.
  p->seen_rotation = p->local.rotation;
  if (!in_tick(w)) p->prev_rotation = q;
}

// ---- Reading ----

// For reads whose zero answer would look real: a dead entity is reported.
static bool find_read(const spfx_world *w, spfx_entity e, uint32_t *slot) {
  if (wld_find(w, e, slot)) return true;
  wld_dead_write(w, e, NULL, 0, "asked for the position of");
  return false;
}

spfx_vec3 spfx_world_position(const spfx_world *w, spfx_entity e) {
  uint32_t slot;
  if (!find_read(w, e, &slot)) return SPFX_VEC3(0, 0, 0);
  wld_affine m = wld_transform_current(w, slot);
  return column(&m, 3);
}

spfx_mat4 spfx_world_matrix(const spfx_world *w, spfx_entity e) {
  uint32_t slot;
  if (!find_read(w, e, &slot)) return spfx_mat4_identity();
  wld_affine m = wld_transform_current(w, slot);
  return to_mat4(&m);
}

float spfx_distance(const spfx_world *w, spfx_entity a, spfx_entity b) {
  uint32_t from, to;
  if (!wld_find(w, a, &from) || !wld_find(w, b, &to)) return INFINITY;
  wld_affine m = wld_transform_current(w, from), n = wld_transform_current(w, to);
  return spfx_vec3_distance(column(&m, 3), column(&n, 3));
}

spfx_mat4 spfx_render_matrix(const spfx_world *w, spfx_entity e) {
  uint32_t slot;
  if (!find_read(w, e, &slot)) return spfx_mat4_identity();
  wld_affine m = drawn_matrix(w, slot);
  return to_mat4(&m);
}

spfx_vec3 spfx_render_position(const spfx_world *w, spfx_entity e) {
  uint32_t slot;
  if (!find_read(w, e, &slot)) return SPFX_VEC3(0, 0, 0);
  wld_affine m = drawn_matrix(w, slot);
  return column(&m, 3);
}
