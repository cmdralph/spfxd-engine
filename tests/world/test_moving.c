// Moving entities, whose matrices keep whatever did not change, against plain matrix code that remakes
// everything from the tree every time. Both do the same arithmetic in the same order, so every bit has to
// agree: a part kept too long shows up however small the difference is.
#include "core_fixture.h"

#include <float.h>

#define NODES 40

typedef struct plain {
  float m[3][4]; // Rows. The last column is the translation.
} plain;

typedef struct node {
  spfx_entity entity;          // Zero: free.
  int parent;                  // -1 for a root.
  spfx_transform now, before;  // `before` is where the last tick found it, or what it is shown as.
  spfx_quat turn, turn_before; // From the last angles that were numbers.
  plain world;                 // After the last flush, or the last good one.
  bool snapped;                // Spawned, teleported or given another parent in this tick.
} node;

typedef struct forest {
  core c;
  uint32_t random;
  bool in_tick;
  float alpha;
  node nodes[NODES];
} forest;

// ---- The plain way ----

static bool numbers(spfx_vec3 v) {
  return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static bool same_bits(const void *a, const void *b, size_t size) {
  return memcmp(a, b, size) == 0;
}

static plain plain_local(spfx_vec3 t, spfx_quat q, spfx_vec3 s) {
  q = spfx_quat_normalize(q);
  float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
  float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
  float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
  return (plain){{{(1 - 2 * (yy + zz)) * s.x, 2 * (xy - wz) * s.y, 2 * (xz + wy) * s.z, t.x},
                  {2 * (xy + wz) * s.x, (1 - 2 * (xx + zz)) * s.y, 2 * (yz - wx) * s.z, t.y},
                  {2 * (xz - wy) * s.x, 2 * (yz + wx) * s.y, (1 - 2 * (xx + yy)) * s.z, t.z}}};
}

static plain plain_mul(const plain *a, const plain *b) {
  plain r;
  for (int row = 0; row < 3; row++) {
    const float *m = a->m[row];
    for (int c = 0; c < 4; c++) r.m[row][c] = m[0] * b->m[0][c] + m[1] * b->m[1][c] + m[2] * b->m[2][c];
    r.m[row][3] += m[3];
  }
  return r;
}

static bool plain_finite(const plain *a) {
  for (int i = 0; i < 12; i++)
    if (!isfinite(a->m[i / 4][i % 4])) return false;
  return true;
}

static spfx_quat turn_of(const node *n) {
  return numbers(n->now.rotation) ? spfx_quat_from_euler(n->now.rotation) : n->turn;
}

static spfx_vec3 between(spfx_vec3 from, spfx_vec3 to, float t) {
  return numbers(from) && !same_bits(&from, &to, sizeof(to)) ? spfx_vec3_lerp(from, to, t) : to;
}

// The matrix from the tree alone: as it stands, or as it is drawn.
static plain expected(const forest *f, int i, bool drawn) {
  const node *n = &f->nodes[i];
  spfx_vec3 position = n->now.position, scale = n->now.scale;
  spfx_quat turn = turn_of(n);
  if (drawn) {
    position = between(n->before.position, position, f->alpha);
    scale = between(n->before.scale, scale, f->alpha);
    if (!same_bits(&n->turn_before, &turn, sizeof(turn)))
      turn = spfx_quat_slerp(n->turn_before, turn, f->alpha);
  }
  plain m = plain_local(position, turn, scale);
  if (n->parent >= 0) {
    plain parent = expected(f, n->parent, drawn);
    m = plain_mul(&parent, &m);
  }
  return numbers(n->now.rotation) && plain_finite(&m) ? m : n->world;
}

static bool check_all(forest *f, bool drawn, const char *when) {
  for (int i = 0; i < NODES; i++) {
    const node *n = &f->nodes[i];
    if (!n->entity.id) continue;
    plain want = expected(f, i, drawn);
    spfx_mat4 got = drawn ? spfx_render_matrix(f->c.w, n->entity) : spfx_world_matrix(f->c.w, n->entity);
    for (int k = 0; k < 12; k++) {
      float a = got.m[k % 4 * 4 + k / 4], b = want.m[k / 4][k % 4];
      if (same_bits(&a, &b, sizeof(a))) continue;
      test_fail(__FILE__, __LINE__, "%s: node %d, row %d, column %d is %.9g, expected %.9g", when, i, k / 4,
                k % 4, (double)a, (double)b);
      return false;
    }
  }
  return true;
}

// ---- The same life for both ----

static float number(forest *f, float lo, float hi) {
  return lo + (hi - lo) * (float)core_random(&f->random, 100000) / 100000.0f;
}
static spfx_vec3 vector(forest *f, float lo, float hi) {
  float x = number(f, lo, hi), y = number(f, lo, hi);
  return SPFX_VEC3(x, y, number(f, lo, hi));
}
static uint32_t one_of(forest *f, uint32_t below) {
  return core_random(&f->random, below);
}
static spfx_vec3 any_scale(forest *f) {
  switch (one_of(f, 4)) {
  case 0: return SPFX_VEC3(1, 1, 1);
  case 1: return SPFX_VEC3(-1, 1, 1);
  case 2: return SPFX_VEC3(number(f, -2, -0.5f), number(f, 0.5f, 2), number(f, -2, 2));
  default: return vector(f, 0.5f, 1.5f);
  }
}

// What a flush makes of the tree. A parent may have any place in the array, so `done` marks the finished.
static void settle_node(forest *f, int i, bool *done) {
  node *n = &f->nodes[i];
  if (done[i] || !n->entity.id) return;
  if (n->parent >= 0) settle_node(f, n->parent, done);
  done[i] = true;
  n->turn = turn_of(n);
  n->world = expected(f, i, false);
}
static void settle(forest *f) {
  bool done[NODES] = {0};
  for (int i = 0; i < NODES; i++) settle_node(f, i, done);
}

static void shown_as_it_is(node *n) {
  n->before = n->now;
  n->turn_before = turn_of(n);
}

// Ends a slide at once outside a tick and at its end inside one.
static void snap_node(forest *f, node *n) {
  if (f->in_tick)
    n->snapped = true;
  else
    shown_as_it_is(n);
}

static int living(forest *f) {
  int i = (int)one_of(f, NODES);
  for (int k = 0; k < NODES; k++, i = (i + 1) % NODES)
    if (f->nodes[i].entity.id) return i;
  return -1;
}

static bool below(const forest *f, int i, int ancestor) {
  for (; i >= 0; i = f->nodes[i].parent)
    if (i == ancestor) return true;
  return false;
}

static void spawn_node(forest *f) {
  int i = 0;
  while (i < NODES && f->nodes[i].entity.id) i++;
  if (i == NODES) return;
  node *n = &f->nodes[i];
  *n = (node){.parent = one_of(f, 4) ? living(f) : -1,
              .turn = {0, 0, 0, 1},
              .world = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}}};
  n->now = (spfx_transform){vector(f, -5, 5), {0}, any_scale(f)};
  if (one_of(f, 2)) n->now.rotation = vector(f, -180, 180);
  n->entity = spfx_spawn(
      f->c.w, &(spfx_spawn_desc){.parent = n->parent < 0 ? (spfx_entity){0} : f->nodes[n->parent].entity,
                                 .position = n->now.position,
                                 .rotation = n->now.rotation,
                                 .scale = n->now.scale,
                                 .off = !one_of(f, 5)});
  shown_as_it_is(n);
  n->snapped = f->in_tick;
}

static void despawn_node(forest *f, int top) {
  spfx_despawn(f->c.w, f->nodes[top].entity);
  bool gone[NODES];
  for (int i = 0; i < NODES; i++) gone[i] = f->nodes[i].entity.id && below(f, i, top);
  for (int i = 0; i < NODES; i++)
    if (gone[i]) f->nodes[i] = (node){0};
}

static void reparent(forest *f, int i) {
  int parent = one_of(f, 3) ? living(f) : -1;
  if (parent == f->nodes[i].parent || below(f, parent, i)) return;
  f->nodes[i].parent = parent;
  spfx_set_parent_at(f->c.w, f->nodes[i].entity, parent < 0 ? (spfx_entity){0} : f->nodes[parent].entity,
                     (spfx_entity){0}, false, SPFX_SITE);
  snap_node(f, &f->nodes[i]);
}

// Writes some channels through a pointer. Outside a tick each one that changes shows as written.
static void edit_node(forest *f, node *n) {
  spfx_transform *t = spfx_transform_edit(f->c.w, n->entity);
  uint32_t which = one_of(f, 8); // None of them as well: a write that changes nothing.
  if (which & 1) t->position = vector(f, -5, 5);
  if (which & 2) t->rotation = vector(f, -400, 400);
  if (which & 4) t->scale = any_scale(f);
  if (!one_of(f, 40)) t->position.y = NAN;
  if (!one_of(f, 40)) t->rotation.z = INFINITY;
  if (!one_of(f, 40)) t->scale.x = FLT_MAX;
  spfx_transform old = n->now;
  n->now = *t;
  if (f->in_tick) return;
  if (!same_bits(&old.position, &t->position, sizeof(t->position))) n->before.position = t->position;
  if (!same_bits(&old.scale, &t->scale, sizeof(t->scale))) n->before.scale = t->scale;
  if (!same_bits(&old.rotation, &t->rotation, sizeof(t->rotation))) n->turn_before = turn_of(n);
}

static void act(forest *f) {
  int i = living(f);
  if (i < 0 || !one_of(f, 12)) {
    spawn_node(f);
    return;
  }
  node *n = &f->nodes[i];
  switch (one_of(f, 20)) {
  case 0: despawn_node(f, i); return;
  case 1: reparent(f, i); return;
  case 2: spfx_set_active(f->c.w, n->entity, one_of(f, 2)); return;
  case 3:
    n->now.position = vector(f, -5, 5);
    spfx_teleport(f->c.w, n->entity, n->now.position);
    snap_node(f, n);
    return;
  case 4:
  case 5:
  case 6:
  case 7: edit_node(f, n); return;
  default: {
    spfx_vec3 delta = vector(f, -1, 1), to = spfx_vec3_add(n->now.position, delta);
    spfx_move(f->c.w, n->entity, delta);
    if (!numbers(to)) return; // Refused.
    n->now.position = to;
    if (!f->in_tick) n->before.position = to;
  }
  }
}

static void act_often(forest *f, uint32_t most) {
  for (uint32_t k = one_of(f, most + 1); k; k--) act(f);
}

// One tick and the frames after it. False if anything was wrong.
static bool live(forest *f) {
  f->in_tick = true;
  spfx_world_tick_begin(f->c.w);
  for (int i = 0; i < NODES; i++) {
    shown_as_it_is(&f->nodes[i]);
    f->nodes[i].turn = f->nodes[i].turn_before;
  }
  act_often(f, 30);
  bool ok = check_all(f, false, "inside a tick");
  act_often(f, 10);
  spfx_world_tick_end(f->c.w);
  f->in_tick = false;
  settle(f);
  for (int i = 0; i < NODES; i++) {
    if (f->nodes[i].snapped) shown_as_it_is(&f->nodes[i]);
    f->nodes[i].snapped = false;
  }
  ok = ok && check_all(f, false, "after a tick");
  if (!one_of(f, 3)) act_often(f, 3);

  for (uint32_t frames = one_of(f, 3); ok && frames; frames--) {
    f->alpha = number(f, 0, 1);
    spfx_world_frame_begin(f->c.w, f->alpha);
    if (one_of(f, 2)) act_often(f, 4);
    spfx_world_frame_sync(f->c.w);
    settle(f);
    ok = check_all(f, true, "drawn");
    act_often(f, 2);
    ok = ok && check_all(f, true, "drawn after a write in the frame") &&
         check_all(f, false, "after a write in the frame");
    spfx_world_frame_end(f->c.w);
    settle(f);
    ok = ok && check_all(f, false, "after a frame");
  }
  return ok;
}

TEST(kept_matrices_are_bit_for_bit_those_of_plain_code) {
  static forest f;
  bool ok = true;
  for (uint32_t world = 0; ok && world < 400; world++) {
    f = (forest){.random = world * 7919 + 1};
    core_open(&f.c);
    // Writes that have an author, as all from scripts do, take a shorter way than those of a C line.
    if (world % 2) spfx_author_begin(f.c.w, (spfx_author){.kind = SPFX_AUTHOR_SCRIPT, .path = "a.luau"});
    for (int i = 0; i < NODES * 3 / 4; i++) spawn_node(&f);
    for (int tick = 0; ok && tick < 25; tick++) ok = live(&f);
    if (!ok) printf("    in world %u\n", world);
    core_close(&f.c);
  }
}

TEST(an_entity_scaled_to_nothing_before_its_first_tick_is_flat) {
  core c;
  core_open(&c);
  spfx_entity e = spfx_spawn(c.w, NULL);
  spfx_transform_edit(c.w, e)->scale = SPFX_VEC3(0, 0, 0);
  core_tick(&c);
  CHECK_NEAR(spfx_world_matrix(c.w, e).m[0], 0, 0);
  core_close(&c);
}

// Near straight up different rotations have the same angles, so the angles alone don't tell that one changed.
TEST(a_moving_entity_is_drawn_with_the_exact_rotation_it_was_given) {
  core c;
  core_open(&c);
  spfx_entity e = spfx_spawn(c.w, NULL);
  for (int i = 0; i < 64; i++) {
    float angle = (float)i * 0.1f;
    spfx_vec3 at = spfx_transform_get(c.w, e)->position;
    spfx_vec3 way = spfx_vec3_normalize(SPFX_VEC3(1e-3f * cosf(angle), 1, 1e-3f * sinf(angle)));
    spfx_world_tick_begin(c.w);
    spfx_face(c.w, e, spfx_vec3_add(at, way));
    spfx_world_tick_end(c.w);
    spfx_world_tick_begin(c.w);
    spfx_move(c.w, e, SPFX_VEC3(1, 0, 0));
    spfx_world_tick_end(c.w);
    spfx_world_frame_begin(c.w, 0.5f);
    spfx_world_frame_sync(c.w);
    spfx_mat4 m = spfx_render_matrix(c.w, e);
    CHECK_NEAR(-m.m[8], way.x, 1e-5);
    CHECK_NEAR(-m.m[9], way.y, 1e-5);
    CHECK_NEAR(-m.m[10], way.z, 1e-5);
    spfx_world_frame_end(c.w);
  }
  core_close(&c);
}

TEST(a_steady_tick_of_moving_and_turning_allocates_nothing) {
  core c;
  core_open(&c);
  spfx_entity all[300];
  for (int i = 0; i < 300; i++)
    all[i] = spfx_spawn(c.w, &(spfx_spawn_desc){.parent = i % 3 ? all[i - i % 3] : (spfx_entity){0}});
  int calls = 0;
  for (int tick = 0; tick < 12; tick++) {
    if (tick == 4) calls = c.calls;
    spfx_world_tick_begin(c.w);
    for (int i = 0; i < 300; i++) spfx_move(c.w, all[i], SPFX_VEC3(0.1f, 0, 0));
    for (int i = 0; i < 300; i += 2) spfx_transform_edit(c.w, all[i])->rotation.z += 1;
    spfx_world_tick_end(c.w);
    spfx_world_frame_begin(c.w, 0.5f);
    spfx_world_frame_sync(c.w);
    spfx_move(c.w, all[0], SPFX_VEC3(0, 1, 0));
    spfx_world_frame_end(c.w);
  }
  CHECK_INT(c.calls, calls);
  core_close(&c);
}
