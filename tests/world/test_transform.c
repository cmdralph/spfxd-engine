// Transforms against a naive matrix product, keep-world reparenting, and blending between ticks.
#include "test.h"

#include <spfx/entity.h>
#include <spfx/math.h>
#include <spfx/world.h>
#include <stdlib.h>

// Release builds pass no line, which would make every mistake of one kind the same one, told once.
#undef SPFX_SITE
#define SPFX_SITE __FILE__, __LINE__

typedef struct seen {
  int count, line;
  char code[64], path[256];
} seen;

static void record(void *user, const spfx_diag *d) {
  seen *s = user;
  s->count++;
  s->line = d->line;
  snprintf(s->code, sizeof(s->code), "%s", d->code ? d->code : "");
  snprintf(s->path, sizeof(s->path), "%s", d->path ? d->path : "");
}

static spfx_world *make(seen *s) {
  spfx_world_desc desc = {.diag = {record, s}};
  return spfx_world_create(&desc);
}

static void tick(spfx_world *w) {
  spfx_world_tick_begin(w);
  spfx_world_tick_end(w);
}

static spfx_entity spawn(spfx_world *w, spfx_entity parent, spfx_vec3 position) {
  spfx_spawn_desc desc = {.parent = parent, .position = position};
  return spfx_spawn(w, &desc);
}

static void set_transform(spfx_world *w, spfx_entity e, spfx_vec3 position, spfx_vec3 rotation,
                          spfx_vec3 scale) {
  spfx_transform *t = spfx_transform_edit(w, e);
  t->position = position;
  t->rotation = rotation;
  t->scale = scale;
}

#define CHECK_VEC3(actual, ex, ey, ez)                                                                       \
  do {                                                                                                       \
    spfx_vec3 v_ = (actual);                                                                                 \
    CHECK_NEAR(v_.x, (ex), 1e-4);                                                                            \
    CHECK_NEAR(v_.y, (ey), 1e-4);                                                                            \
    CHECK_NEAR(v_.z, (ez), 1e-4);                                                                            \
  } while (0)

static void check_matrix(spfx_mat4 actual, spfx_mat4 expected, const char *file, int line) {
  for (int i = 0; i < 16; i++) {
    float tolerance = 2e-3f * (1.0f + fabsf(expected.m[i]));
    if (!(fabsf(actual.m[i] - expected.m[i]) <= tolerance)) {
      test_fail(file, line, "matrix entry %d is %g, expected %g", i, (double)actual.m[i],
                (double)expected.m[i]);
      return;
    }
  }
}
#define CHECK_MAT4(actual, expected) check_matrix((actual), (expected), __FILE__, __LINE__)

static spfx_vec3 axis_of(spfx_mat4 m, int c) {
  return spfx_vec3_normalize(SPFX_VEC3(m.m[c * 4], m.m[c * 4 + 1], m.m[c * 4 + 2]));
}

static uint32_t random_state = 12345;
static uint32_t next_random(void) {
  random_state ^= random_state << 13;
  random_state ^= random_state >> 17;
  random_state ^= random_state << 5;
  return random_state;
}
static float uniform(float lo, float hi) {
  return lo + (hi - lo) * (float)(next_random() % 10000) / 10000.0f;
}
static spfx_vec3 random_vec3(float lo, float hi) {
  return SPFX_VEC3(uniform(lo, hi), uniform(lo, hi), uniform(lo, hi));
}

// ---- Against a naive product ----

#define NODES 120

typedef struct model {
  spfx_entity entity[NODES];
  int parent[NODES];
  spfx_transform local[NODES];
} model;

static spfx_mat4 naive(const model *m, int i) {
  const spfx_transform *t = &m->local[i];
  spfx_mat4 local = spfx_mat4_from_trs(t->position, spfx_quat_from_euler(t->rotation), t->scale);
  if (m->parent[i] < 0) return local;
  spfx_mat4 parent = naive(m, m->parent[i]);
  return spfx_mat4_mul(&parent, &local);
}

static bool below(const model *m, int node, int ancestor) {
  for (; node >= 0; node = m->parent[node])
    if (node == ancestor) return true;
  return false;
}

static spfx_transform random_transform(void) {
  return (spfx_transform){random_vec3(-3, 3), random_vec3(-180, 180), random_vec3(0.9f, 1.1f)};
}

TEST(transforms_match_a_naive_product_before_and_after_the_flush) {
  seen s = {0};
  spfx_world *w = make(&s);
  model m;
  for (int i = 0; i < NODES; i++) {
    m.parent[i] = i ? (int)(next_random() % (uint32_t)i) : -1;
    if (next_random() % 8 == 0) m.parent[i] = -1;
    m.local[i] = random_transform();
    spfx_spawn_desc desc = {.parent = m.parent[i] < 0 ? (spfx_entity){0} : m.entity[m.parent[i]],
                            .position = m.local[i].position,
                            .rotation = m.local[i].rotation,
                            .scale = m.local[i].scale};
    m.entity[i] = spfx_spawn(w, &desc);
  }
  for (int round = 0; round < 12; round++) {
    bool inside = round % 2;
    if (inside) spfx_world_tick_begin(w);
    for (int k = 0; k < 8; k++) {
      int i = (int)(next_random() % NODES);
      m.local[i] = random_transform();
      set_transform(w, m.entity[i], m.local[i].position, m.local[i].rotation, m.local[i].scale);
    }
    int child = (int)(next_random() % NODES), parent = (int)(next_random() % NODES);
    if (!below(&m, parent, child)) {
      m.parent[child] = parent;
      spfx_set_parent_at(w, m.entity[child], m.entity[parent], (spfx_entity){0}, false, SPFX_SITE);
    }
    for (int i = 0; i < NODES; i++) CHECK_MAT4(spfx_world_matrix(w, m.entity[i]), naive(&m, i));
    if (inside)
      spfx_world_tick_end(w);
    else
      tick(w);
    for (int i = 0; i < NODES; i++) CHECK_MAT4(spfx_world_matrix(w, m.entity[i]), naive(&m, i));
  }
  CHECK_INT(s.count, 0);
  spfx_world_destroy(w);
}

TEST(a_chain_as_deep_as_allowed_composes_without_a_flush) {
  seen s = {0};
  spfx_world *w = make(&s);
  spfx_entity chain[SPFX_MAX_DEPTH];
  for (int i = 0; i < (int)SPFX_MAX_DEPTH; i++)
    chain[i] = spawn(w, i ? chain[i - 1] : (spfx_entity){0}, SPFX_VEC3(1, 0, 0));
  spfx_entity leaf = chain[SPFX_MAX_DEPTH - 1];
  CHECK_VEC3(spfx_world_position(w, leaf), SPFX_MAX_DEPTH, 0, 0);
  tick(w);
  spfx_world_tick_begin(w);
  spfx_move(w, chain[0], SPFX_VEC3(0, 2, 0));
  CHECK_VEC3(spfx_world_position(w, leaf), SPFX_MAX_DEPTH, 2, 0);
  spfx_world_tick_end(w);
  spfx_world_frame_begin(w, 0.5f);
  spfx_world_frame_sync(w);
  CHECK_VEC3(spfx_render_position(w, leaf), SPFX_MAX_DEPTH, 1, 0);
  spfx_world_frame_end(w);
  CHECK_INT(s.count, 0);
  spfx_world_destroy(w);
}

TEST(a_level_of_fifty_thousand_children_follows_its_root) {
  enum { WIDE = 50000 };
  seen s = {0};
  spfx_world *w = make(&s);
  spfx_entity root = spawn(w, (spfx_entity){0}, SPFX_VEC3(0, 0, 0));
  spfx_entity *child = malloc(sizeof(*child) * WIDE);
  for (int i = 0; i < WIDE; i++) child[i] = spawn(w, root, SPFX_VEC3((float)i, 0, 0));
  tick(w);
  spfx_world_tick_begin(w);
  spfx_move(w, root, SPFX_VEC3(0, 4, 0));
  for (int i = 0; i < WIDE; i++) spfx_move(w, child[i], SPFX_VEC3(0, 0, 2));
  spfx_world_tick_end(w);
  spfx_world_frame_begin(w, 0.25f);
  spfx_world_frame_sync(w);
  CHECK_VEC3(spfx_render_position(w, child[0]), 0, 1, 0.5f);
  CHECK_VEC3(spfx_render_position(w, child[WIDE - 1]), WIDE - 1, 1, 0.5f);
  CHECK_VEC3(spfx_world_position(w, child[WIDE / 2]), WIDE / 2.0f, 4, 2);
  spfx_world_frame_end(w);
  free(child);
  spfx_world_destroy(w);
}

// ---- Reparenting ----

TEST(reparenting_keeps_the_place_in_the_world) {
  seen s = {0};
  spfx_world *w = make(&s);
  for (int round = 0; round < 40; round++) {
    spfx_entity a = spawn(w, (spfx_entity){0}, random_vec3(-5, 5));
    spfx_entity b = spawn(w, (spfx_entity){0}, random_vec3(-5, 5));
    float sa = uniform(0.5f, 2), sb = uniform(0.5f, 2); // Uniform, so that nothing shears.
    set_transform(w, a, random_vec3(-5, 5), random_vec3(-180, 180), SPFX_VEC3(sa, sa, sa));
    set_transform(w, b, random_vec3(-5, 5), random_vec3(-180, 180), SPFX_VEC3(sb, sb, sb));
    spfx_entity child = spawn(w, a, random_vec3(-5, 5));
    set_transform(w, child, random_vec3(-5, 5), random_vec3(-180, 180), random_vec3(0.5f, 2));
    spfx_mat4 before = spfx_world_matrix(w, child);
    CHECK(spfx_set_parent(w, child, b));
    CHECK_MAT4(spfx_world_matrix(w, child), before);
    CHECK(spfx_set_parent(w, child, (spfx_entity){0}));
    CHECK_MAT4(spfx_world_matrix(w, child), before);
    tick(w);
    CHECK_MAT4(spfx_world_matrix(w, child), before);
  }
  CHECK_INT(s.count, 0);
  spfx_world_destroy(w);
}

TEST(reparenting_keeps_mirrored_scale_and_unchanged_angles) {
  seen s = {0};
  spfx_world *w = make(&s);
  spfx_entity holder = spawn(w, (spfx_entity){0}, SPFX_VEC3(10, 0, 0));
  spfx_entity flipped_x = spawn(w, (spfx_entity){0}, SPFX_VEC3(1, 2, 3));
  spfx_transform_edit(w, flipped_x)->scale = SPFX_VEC3(-1, 1, 1);
  spfx_entity flipped_y = spawn(w, (spfx_entity){0}, SPFX_VEC3(1, 2, 3));
  spfx_transform_edit(w, flipped_y)->scale = SPFX_VEC3(1, -2, 1);
  spfx_entity spun = spawn(w, (spfx_entity){0}, SPFX_VEC3(1, 2, 3));
  spfx_transform_edit(w, spun)->rotation = SPFX_VEC3(0, 540, 0);

  spfx_set_parent(w, flipped_x, holder);
  spfx_set_parent(w, flipped_y, holder);
  spfx_set_parent(w, spun, holder);

  const spfx_transform *t = spfx_transform_get(w, flipped_x);
  CHECK_VEC3(t->position, -9, 2, 3);
  CHECK_VEC3(t->scale, -1, 1, 1);
  CHECK_VEC3(t->rotation, 0, 0, 0);
  t = spfx_transform_get(w, flipped_y);
  CHECK_VEC3(t->scale, 1, -2, 1);
  CHECK_VEC3(t->rotation, 0, 0, 0);
  CHECK_NEAR(spfx_transform_get(w, spun)->rotation.y, 540, 1e-4);

  // Under a mirrored parent the world matrix is unchanged, so the child mirrors back.
  spfx_entity mirror = spawn(w, (spfx_entity){0}, SPFX_VEC3(0, 0, 0));
  set_transform(w, mirror, SPFX_VEC3(2, 0, 0), SPFX_VEC3(0, 30, 0), SPFX_VEC3(-1, 1, 1));
  spfx_entity child = spawn(w, (spfx_entity){0}, SPFX_VEC3(1, 1, 1));
  spfx_transform_edit(w, child)->rotation = SPFX_VEC3(10, 20, 30);
  spfx_mat4 before = spfx_world_matrix(w, child);
  spfx_set_parent(w, child, mirror);
  CHECK_MAT4(spfx_world_matrix(w, child), before);
  CHECK(spfx_transform_get(w, child)->scale.x * spfx_transform_get(w, child)->scale.y *
            spfx_transform_get(w, child)->scale.z <
        0);
  CHECK_INT(s.count, 0);
  spfx_world_destroy(w);
}

TEST(reparenting_survives_zero_scale) {
  seen s = {0};
  spfx_world *w = make(&s);
  spfx_entity parent = spawn(w, (spfx_entity){0}, SPFX_VEC3(1, 2, 3));
  spfx_transform_edit(w, parent)->rotation = SPFX_VEC3(20, 40, 60);
  const spfx_vec3 scales[] = {{0, 2, 3}, {2, 0, 3}, {2, 3, 0}, {0, 0, 3}, {0, 2, 0}, {2, 0, 0}, {0, 0, 0}};
  for (int i = 0; i < (int)(sizeof(scales) / sizeof(scales[0])); i++) {
    spfx_entity child = spawn(w, (spfx_entity){0}, SPFX_VEC3(4, 5, 6));
    set_transform(w, child, SPFX_VEC3(4, 5, 6), SPFX_VEC3(15, 25, 35), scales[i]);
    spfx_mat4 before = spfx_world_matrix(w, child);
    spfx_set_parent(w, child, parent);
    CHECK_MAT4(spfx_world_matrix(w, child), before);
    spfx_set_parent(w, child, (spfx_entity){0});
    CHECK_MAT4(spfx_world_matrix(w, child), before);
  }

  // A parent that flattens space cannot hold the place: the local transform stays, and stays finite.
  spfx_entity flat = spawn(w, parent, SPFX_VEC3(0, 0, 0));
  spfx_transform_edit(w, flat)->scale = SPFX_VEC3(1, 0, 1);
  spfx_entity under = spawn(w, flat, SPFX_VEC3(0, 0, 0));
  spfx_entity moved = spawn(w, (spfx_entity){0}, SPFX_VEC3(7, 8, 9));
  CHECK(spfx_set_parent(w, moved, under));
  CHECK_VEC3(spfx_transform_get(w, moved)->position, 7, 8, 9);
  CHECK_VEC3(spfx_transform_get(w, moved)->scale, 1, 1, 1);
  tick(w);
  CHECK(isfinite(spfx_world_position(w, moved).x));
  CHECK_INT(s.count, 0);
  spfx_world_destroy(w);
}

// ---- Facing ----

static void check_faces(spfx_world *w, spfx_entity e, spfx_vec3 target) {
  spfx_face(w, e, target);
  spfx_mat4 m = spfx_world_matrix(w, e);
  spfx_vec3 want = spfx_vec3_normalize(spfx_vec3_sub(target, spfx_world_position(w, e)));
  spfx_vec3 forward = spfx_vec3_scale(axis_of(m, 2), -1);
  CHECK_NEAR(forward.x, want.x, 1e-3);
  CHECK_NEAR(forward.y, want.y, 1e-3);
  CHECK_NEAR(forward.z, want.z, 1e-3);
}

TEST(face_points_minus_z_at_a_place_and_keeps_up) {
  seen s = {0};
  spfx_world *w = make(&s);
  const spfx_vec3 parent_scales[] = {{1, 1, 1}, {2, 2, 2}, {-1, 1, 1}, {1, -1, 1}};
  for (int round = 0; round < 40; round++) {
    spfx_entity parent = spawn(w, (spfx_entity){0}, random_vec3(-5, 5));
    set_transform(w, parent, random_vec3(-5, 5), SPFX_VEC3(0, uniform(-180, 180), 0),
                  parent_scales[round % 4]);
    spfx_entity child = spawn(w, parent, random_vec3(-5, 5));
    if (round % 5 == 0) spfx_transform_edit(w, child)->scale = SPFX_VEC3(1, 1, -1);
    check_faces(w, child, random_vec3(-20, 20));
    CHECK(axis_of(spfx_world_matrix(w, child), 1).y > 0);
  }

  spfx_entity e = spawn(w, (spfx_entity){0}, SPFX_VEC3(0, 0, 0));
  spfx_transform_edit(w, e)->rotation = SPFX_VEC3(0, 90, 0);
  check_faces(w, e, SPFX_VEC3(0, 5, 0)); // Straight up keeps the heading: local X stays -Z.
  CHECK_NEAR(axis_of(spfx_world_matrix(w, e), 0).z, -1, 1e-3);
  check_faces(w, e, SPFX_VEC3(0, -5, 0));
  CHECK_NEAR(axis_of(spfx_world_matrix(w, e), 0).z, -1, 1e-3);

  spfx_transform before = *spfx_transform_get(w, e);
  spfx_face(w, e, SPFX_VEC3(0, 0, 0)); // Its own place: no direction.
  CHECK(!memcmp(&before, spfx_transform_get(w, e), sizeof(before)));
  CHECK_INT(s.count, 0);
  spfx_face(w, e, SPFX_VEC3(NAN, 0, 0));
  CHECK_INT(s.count, 1);
  CHECK_STR(s.code, "world.non-finite");
  CHECK(!memcmp(&before, spfx_transform_get(w, e), sizeof(before)));
  spfx_world_destroy(w);
}

// ---- Values that are not numbers ----

TEST(a_value_that_is_not_finite_keeps_the_last_matrix_and_is_reported_once) {
  seen s = {0};
  spfx_world *w = make(&s);
  spfx_entity e = spawn(w, (spfx_entity){0}, SPFX_VEC3(1, 2, 3));
  spfx_entity child = spawn(w, e, SPFX_VEC3(1, 0, 0));
  tick(w);
  spfx_mat4 good = spfx_world_matrix(w, e);
  int line = 0;
  for (int round = 0; round < 3; round++) {
    spfx_world_tick_begin(w);
    line = __LINE__ + 1;
    spfx_transform_edit(w, e)->position.x = NAN;
    CHECK_MAT4(spfx_world_matrix(w, e), good); // Before the flush.
    spfx_world_tick_end(w);
    CHECK_MAT4(spfx_world_matrix(w, e), good);
    CHECK_VEC3(spfx_world_position(w, child), 2, 2, 3);
    spfx_world_frame_begin(w, 0.5f);
    spfx_world_frame_sync(w);
    CHECK_MAT4(spfx_render_matrix(w, e), good);
    spfx_world_frame_end(w);
  }
  CHECK_INT(s.count, 1);
  CHECK_STR(s.code, "world.non-finite");
  CHECK_INT(s.line, line);
  CHECK(strstr(s.path, "test_transform.c") != NULL);

  // Each kind of channel, and a product too large for a float.
  set_transform(w, e, SPFX_VEC3(1, 2, 3), SPFX_VEC3(INFINITY, 0, 0), SPFX_VEC3(1, 1, 1));
  tick(w);
  CHECK_MAT4(spfx_world_matrix(w, e), good);
  set_transform(w, e, SPFX_VEC3(1, 2, 3), SPFX_VEC3(NAN, 0, 0), SPFX_VEC3(1, 1, 1));
  tick(w);
  CHECK_MAT4(spfx_world_matrix(w, e), good);
  set_transform(w, e, SPFX_VEC3(1, 2, 3), SPFX_VEC3(0, 0, 0), SPFX_VEC3(1, NAN, 1));
  tick(w);
  CHECK_MAT4(spfx_world_matrix(w, e), good);
  set_transform(w, e, SPFX_VEC3(1, 2, 3), SPFX_VEC3(0, 0, 0), SPFX_VEC3(1e30f, 1, 1));
  spfx_transform_edit(w, child)->scale = SPFX_VEC3(1e30f, 1, 1);
  tick(w);
  CHECK(isfinite(spfx_world_matrix(w, child).m[0]));

  // It recovers as soon as the value is good again.
  set_transform(w, e, SPFX_VEC3(4, 5, 6), SPFX_VEC3(0, 0, 0), SPFX_VEC3(1, 1, 1));
  spfx_transform_edit(w, child)->scale = SPFX_VEC3(1, 1, 1);
  tick(w);
  CHECK_VEC3(spfx_world_position(w, child), 5, 5, 6);
  spfx_world_destroy(w);
}

TEST(a_value_that_is_not_finite_is_blamed_on_the_author_who_wrote_it) {
  seen s = {0};
  spfx_world *w = make(&s);
  spfx_entity e = spawn(w, (spfx_entity){0}, SPFX_VEC3(1, 2, 3));
  spfx_author script = {.kind = SPFX_AUTHOR_SCRIPT, .path = "player.luau", .line = 12};
  spfx_author previous = spfx_author_begin(w, script);
  spfx_transform_edit(w, e)->position.x = NAN;
  spfx_author_end(w, previous);
  tick(w); // Found once the script has finished.
  CHECK_INT(s.count, 1);
  CHECK_STR(s.path, "player.luau");
  CHECK_INT(s.line, 12);
  spfx_world_destroy(w);
}

TEST(helpers_and_spawning_refuse_values_that_are_not_finite) {
  seen s = {0};
  spfx_world *w = make(&s);
  spfx_entity e = spawn(w, (spfx_entity){0}, SPFX_VEC3(1, 2, 3));
  spfx_move(w, e, SPFX_VEC3(NAN, 0, 0));
  CHECK_INT(s.count, 1);
  CHECK_STR(s.code, "world.non-finite");
  CHECK_VEC3(spfx_transform_get(w, e)->position, 1, 2, 3);
  spfx_teleport(w, e, SPFX_VEC3(0, INFINITY, 0));
  CHECK_INT(s.count, 2);
  CHECK_VEC3(spfx_transform_get(w, e)->position, 1, 2, 3);
  spfx_transform_edit(w, e)->position.x = 3e38f;
  spfx_move(w, e, SPFX_VEC3(3e38f, 0, 0)); // The sum overflows.
  CHECK_INT(s.count, 3);
  CHECK_NEAR(spfx_transform_get(w, e)->position.x, 3e38f, 1e32);

  spfx_spawn_desc desc = {.position = {NAN, 0, 0}, .scale = {INFINITY, 1, 1}};
  spfx_entity bad = spfx_spawn(w, &desc);
  CHECK_INT(s.count, 4);
  CHECK_VEC3(spfx_transform_get(w, bad)->position, 0, 0, 0);
  CHECK_VEC3(spfx_transform_get(w, bad)->scale, 1, 1, 1);
  spfx_world_destroy(w);
}

// ---- Interpolation ----

static void frame_at(spfx_world *w, float alpha) {
  spfx_world_frame_begin(w, alpha);
  spfx_world_frame_sync(w);
}

TEST(drawing_blends_between_the_last_two_ticks) {
  seen s = {0};
  spfx_world *w = make(&s);
  spfx_entity e = spawn(w, (spfx_entity){0}, SPFX_VEC3(0, 0, 0));
  tick(w);
  spfx_world_tick_begin(w);
  set_transform(w, e, SPFX_VEC3(10, 0, 0), SPFX_VEC3(0, 90, 0), SPFX_VEC3(3, 1, 1));
  spfx_world_tick_end(w);
  const float alphas[] = {0, 0.5f, 1};
  for (int i = 0; i < 3; i++) {
    float a = alphas[i];
    spfx_mat4 want = spfx_mat4_from_trs(
        SPFX_VEC3(10 * a, 0, 0), spfx_quat_from_euler(SPFX_VEC3(0, 90 * a, 0)), SPFX_VEC3(1 + 2 * a, 1, 1));
    spfx_world_frame_begin(w, a);
    CHECK_MAT4(spfx_render_matrix(w, e), want); // Composed on the spot.
    spfx_world_frame_sync(w);
    CHECK_MAT4(spfx_render_matrix(w, e), want); // Read from what sync left.
    CHECK_VEC3(spfx_render_position(w, e), 10 * a, 0, 0);
    spfx_world_frame_end(w);
  }
  CHECK_VEC3(spfx_world_position(w, e), 10, 0, 0);

  // A tick without a write: it has arrived.
  tick(w);
  frame_at(w, 0);
  CHECK_VEC3(spfx_render_position(w, e), 10, 0, 0);
  spfx_world_frame_end(w);
  CHECK_INT(s.count, 0);
  spfx_world_destroy(w);
}

TEST(rotation_blends_the_short_way) {
  seen s = {0};
  spfx_world *w = make(&s);
  spfx_entity e = spawn(w, (spfx_entity){0}, SPFX_VEC3(0, 0, 0));
  spfx_transform_edit(w, e)->rotation.y = 359;
  tick(w);
  spfx_world_tick_begin(w);
  spfx_transform_edit(w, e)->rotation.y = 1;
  spfx_world_tick_end(w);
  frame_at(w, 0.5f);
  spfx_vec3 x = axis_of(spfx_render_matrix(w, e), 0);
  CHECK_NEAR(x.x, 1, 1e-5);
  CHECK_NEAR(x.z, 0, 1e-4);
  spfx_world_frame_end(w);

  spfx_world_tick_begin(w);
  spfx_transform_edit(w, e)->rotation.y = 271; // 270 degrees on is 90 back.
  spfx_world_tick_end(w);
  frame_at(w, 0.5f);
  spfx_mat4 want =
      spfx_mat4_from_trs(SPFX_VEC3(0, 0, 0), spfx_quat_from_euler(SPFX_VEC3(0, -44, 0)), SPFX_VEC3(1, 1, 1));
  CHECK_MAT4(spfx_render_matrix(w, e), want);
  spfx_world_frame_end(w);
  spfx_world_destroy(w);
}

TEST(children_blend_in_their_parents_space) {
  seen s = {0};
  spfx_world *w = make(&s);
  spfx_entity parent = spawn(w, (spfx_entity){0}, SPFX_VEC3(0, 0, 0));
  spfx_entity still = spawn(w, parent, SPFX_VEC3(1, 0, 0));
  spfx_entity moving = spawn(w, parent, SPFX_VEC3(2, 0, 0));
  spfx_entity grandchild = spawn(w, moving, SPFX_VEC3(0, 1, 0));
  tick(w);
  spfx_world_tick_begin(w);
  spfx_move(w, moving, SPFX_VEC3(0, 4, 0)); // Listed before its parent.
  spfx_transform_edit(w, parent)->rotation.y = 90;
  spfx_world_tick_end(w);
  float h = 0.70710678f;
  frame_at(w, 0.5f);
  CHECK_VEC3(spfx_render_position(w, still), h, 0, -h); // On the arc, not half way along the chord.
  CHECK_VEC3(spfx_render_position(w, moving), 2 * h, 2, -2 * h);
  CHECK_VEC3(spfx_render_position(w, grandchild), 2 * h, 3, -2 * h);
  spfx_world_frame_end(w);

  // The parent rests and the child still moves: only the child's subtree is blended.
  spfx_world_tick_begin(w);
  spfx_move(w, moving, SPFX_VEC3(0, 2, 0));
  spfx_world_tick_end(w);
  frame_at(w, 0.5f);
  CHECK_VEC3(spfx_render_position(w, still), 0, 0, -1);
  CHECK_VEC3(spfx_render_position(w, grandchild), 0, 6, -2);
  spfx_world_frame_end(w);

  // Everything rests.
  tick(w);
  frame_at(w, 0);
  CHECK_VEC3(spfx_render_position(w, still), 0, 0, -1);
  CHECK_VEC3(spfx_render_position(w, grandchild), 0, 7, -2);
  spfx_world_frame_end(w);
  spfx_world_destroy(w);
}

TEST(spawned_and_teleported_entities_do_not_slide) {
  seen s = {0};
  spfx_world *w = make(&s);
  spfx_entity old = spawn(w, (spfx_entity){0}, SPFX_VEC3(1, 0, 0));
  tick(w);
  spfx_world_tick_begin(w);
  spfx_entity born = spawn(w, (spfx_entity){0}, SPFX_VEC3(5, 0, 0));
  spfx_move(w, born, SPFX_VEC3(1, 0, 0));
  spfx_move(w, old, SPFX_VEC3(1, 0, 0));
  spfx_teleport(w, old, SPFX_VEC3(100, 0, 0));
  CHECK_VEC3(spfx_render_position(w, old), 100, 0, 0);
  spfx_world_tick_end(w);
  frame_at(w, 0);
  CHECK_VEC3(spfx_render_position(w, born), 6, 0, 0);
  CHECK_VEC3(spfx_render_position(w, old), 100, 0, 0);
  spfx_world_frame_end(w);

  // Both are smoothed from then on.
  spfx_world_tick_begin(w);
  spfx_move(w, born, SPFX_VEC3(2, 0, 0));
  spfx_move(w, old, SPFX_VEC3(2, 0, 0));
  spfx_world_tick_end(w);
  frame_at(w, 0.5f);
  CHECK_VEC3(spfx_render_position(w, born), 7, 0, 0);
  CHECK_VEC3(spfx_render_position(w, old), 101, 0, 0);
  spfx_world_frame_end(w);

  // Teleporting from a frame stops the slide of an entity that was moving.
  spfx_world_frame_begin(w, 0);
  spfx_teleport(w, old, SPFX_VEC3(102, 0, 0));
  CHECK_VEC3(spfx_render_position(w, old), 102, 0, 0);
  spfx_world_frame_sync(w);
  CHECK_VEC3(spfx_render_position(w, old), 102, 0, 0);
  spfx_world_frame_end(w);

  // Spawning outside a tick shows the entity where it is.
  spfx_entity late = spawn(w, (spfx_entity){0}, SPFX_VEC3(9, 0, 0));
  frame_at(w, 0);
  CHECK_VEC3(spfx_render_position(w, late), 9, 0, 0);
  spfx_world_frame_end(w);
  spfx_world_destroy(w);
}

static void move_every_channel(spfx_world *w, spfx_entity e) {
  spfx_world_tick_begin(w);
  set_transform(w, e, SPFX_VEC3(0, 0, 0), SPFX_VEC3(0, 0, 0), SPFX_VEC3(1, 1, 1));
  spfx_world_tick_end(w);
  spfx_world_tick_begin(w);
  set_transform(w, e, SPFX_VEC3(10, 0, 0), SPFX_VEC3(0, 90, 0), SPFX_VEC3(3, 3, 3));
  spfx_world_tick_end(w);
}

static spfx_mat4 drawn(float x, float yaw, spfx_vec3 scale) {
  return spfx_mat4_from_trs(SPFX_VEC3(x, 0, 0), spfx_quat_from_euler(SPFX_VEC3(0, yaw, 0)), scale);
}

TEST(a_frame_write_shows_as_written_and_leaves_the_other_channels_smooth) {
  seen s = {0};
  spfx_world *w = make(&s);
  spfx_entity e = spawn(w, (spfx_entity){0}, SPFX_VEC3(0, 0, 0));

  move_every_channel(w, e);
  spfx_world_frame_begin(w, 0.5f);
  spfx_transform_edit(w, e)->scale = SPFX_VEC3(2, 5, 2);
  CHECK_MAT4(spfx_render_matrix(w, e), drawn(5, 45, SPFX_VEC3(2, 5, 2)));
  // A second write after a read is seen too.
  spfx_transform_edit(w, e)->scale = SPFX_VEC3(2, 7, 2);
  CHECK_MAT4(spfx_render_matrix(w, e), drawn(5, 45, SPFX_VEC3(2, 7, 2)));
  spfx_world_frame_sync(w);
  CHECK_MAT4(spfx_render_matrix(w, e), drawn(5, 45, SPFX_VEC3(2, 7, 2)));
  spfx_world_frame_end(w);
  frame_at(w, 0.2f); // And it stays so in later frames.
  CHECK_MAT4(spfx_render_matrix(w, e), drawn(2, 18, SPFX_VEC3(2, 7, 2)));
  spfx_world_frame_end(w);

  move_every_channel(w, e);
  spfx_world_frame_begin(w, 0.5f);
  spfx_transform_edit(w, e)->rotation.y = 30;
  spfx_world_frame_sync(w);
  CHECK_MAT4(spfx_render_matrix(w, e), drawn(5, 30, SPFX_VEC3(2, 2, 2)));
  spfx_world_frame_end(w);

  move_every_channel(w, e);
  spfx_world_frame_begin(w, 0.5f);
  spfx_move(w, e, SPFX_VEC3(0, 0, 0)); // Written, though to the same place.
  spfx_world_frame_sync(w);
  CHECK_MAT4(spfx_render_matrix(w, e), drawn(10, 45, SPFX_VEC3(2, 2, 2)));
  spfx_world_frame_end(w);
  spfx_world_destroy(w);
}

TEST(writes_between_ticks_and_frames_are_not_smoothed) {
  seen s = {0};
  spfx_world *w = make(&s);
  spfx_entity e = spawn(w, (spfx_entity){0}, SPFX_VEC3(0, 0, 0));
  tick(w);
  // Never moved in a tick.
  spfx_transform_edit(w, e)->position.x = 4;
  frame_at(w, 0);
  CHECK_VEC3(spfx_render_position(w, e), 4, 0, 0);
  spfx_world_frame_end(w);

  // Moved in the last tick, then written by an input handler.
  move_every_channel(w, e);
  spfx_transform_edit(w, e)->position.x = 20;
  frame_at(w, 0.5f);
  CHECK_MAT4(spfx_render_matrix(w, e), drawn(20, 45, SPFX_VEC3(2, 2, 2)));
  spfx_world_frame_end(w);

  // The next tick starts from what was written.
  spfx_world_tick_begin(w);
  spfx_move(w, e, SPFX_VEC3(2, 0, 0));
  spfx_world_tick_end(w);
  frame_at(w, 0.5f);
  CHECK_VEC3(spfx_render_position(w, e), 21, 0, 0);
  spfx_world_frame_end(w);
  spfx_world_destroy(w);
}

TEST(reparenting_a_moving_entity_does_not_slide_it) {
  seen s = {0};
  spfx_world *w = make(&s);
  spfx_entity holder = spawn(w, (spfx_entity){0}, SPFX_VEC3(100, 0, 0));
  spfx_entity e = spawn(w, (spfx_entity){0}, SPFX_VEC3(0, 0, 0));
  tick(w);
  spfx_world_tick_begin(w);
  spfx_move(w, e, SPFX_VEC3(1, 0, 0));
  spfx_set_parent(w, e, holder);
  spfx_world_tick_end(w);
  frame_at(w, 0);
  CHECK_VEC3(spfx_render_position(w, e), 1, 0, 0);
  spfx_world_frame_end(w);
  spfx_world_destroy(w);
}

TEST(reparenting_without_keeping_the_place_does_not_slide_either) {
  seen s = {0};
  spfx_world *w = make(&s);
  spfx_entity hand = spawn(w, (spfx_entity){0}, SPFX_VEC3(10, 0, 0));
  spfx_entity sword = spawn(w, (spfx_entity){0}, SPFX_VEC3(500, 0, 0));
  spfx_entity mover = spawn(w, (spfx_entity){0}, SPFX_VEC3(0, 0, 0));
  tick(w);
  spfx_world_tick_begin(w);
  CHECK(spfx_set_parent_at(w, sword, hand, (spfx_entity){0}, false, SPFX_SITE));
  spfx_transform_edit(w, sword)->position = SPFX_VEC3(0, 1, 0);
  spfx_move(w, mover, SPFX_VEC3(4, 0, 0));
  spfx_world_tick_end(w);
  const float alphas[] = {0, 0.5f, 1};
  for (int i = 0; i < 3; i++) {
    frame_at(w, alphas[i]);
    CHECK_VEC3(spfx_render_position(w, sword), 10, 1, 0);
    spfx_world_frame_end(w);
  }
  // In a frame, with an entity that moved in the last tick.
  frame_at(w, 0);
  CHECK(spfx_set_parent_at(w, mover, hand, (spfx_entity){0}, false, SPFX_SITE));
  CHECK_VEC3(spfx_world_position(w, mover), 14, 0, 0);
  CHECK_VEC3(spfx_render_position(w, mover), 14, 0, 0);
  spfx_world_frame_sync(w);
  CHECK_VEC3(spfx_render_position(w, mover), 14, 0, 0);
  spfx_world_frame_end(w);
  spfx_world_destroy(w);
}

// ---- Entities that are gone ----

typedef struct last_places {
  spfx_entity coin, tank;
  spfx_vec3 coin_at, tank_at, coin_drawn;
} last_places;

static void note_places(spfx_world *w, const void *payload, void *user) {
  (void)payload;
  last_places *l = user;
  l->coin_at = spfx_world_position(w, l->coin);
  l->coin_drawn = spfx_render_position(w, l->coin);
  if (l->tank.id) l->tank_at = spfx_world_position(w, l->tank);
}

TEST(an_entity_despawned_in_a_frame_stays_where_its_parent_had_taken_it) {
  for (int whole_tank = 0; whole_tank < 2; whole_tank++) {
    seen s = {0};
    spfx_world *w = make(&s);
    last_places l = {0};
    l.tank = spawn(w, (spfx_entity){0}, SPFX_VEC3(0, 0, 0));
    l.coin = spawn(w, l.tank, SPFX_VEC3(1, 0, 0));
    spfx_on(w, SPFX_EVENT_DESPAWNED, l.coin, note_places, &l);
    if (whole_tank) spfx_on(w, SPFX_EVENT_DESPAWNED, l.tank, note_places, &l);
    tick(w);
    frame_at(w, 0);
    spfx_move(w, l.tank, SPFX_VEC3(100, 0, 0));
    spfx_despawn(w, whole_tank ? l.tank : l.coin);
    spfx_world_frame_end(w);
    tick(w);
    CHECK_VEC3(l.coin_at, 101, 0, 0);
    CHECK_VEC3(l.coin_drawn, 101, 0, 0);
    CHECK_VEC3(l.tank_at, 100, 0, 0);
    CHECK_INT(s.count, 0);
    spfx_world_destroy(w);
  }
}

// A handler may run a tick after the flush, when the parent has gone on moving.
TEST(an_entity_held_over_a_flush_does_not_follow_its_parent) {
  seen s = {0};
  spfx_world *w = make(&s);
  last_places l = {0};
  spfx_entity tank = spawn(w, (spfx_entity){0}, SPFX_VEC3(0, 0, 0));
  l.coin = spawn(w, tank, SPFX_VEC3(1, 0, 0));
  spfx_on(w, SPFX_EVENT_DESPAWNED, l.coin, note_places, &l);
  tick(w);
  frame_at(w, 0);
  spfx_move(w, tank, SPFX_VEC3(100, 0, 0));
  spfx_despawn(w, l.coin);
  spfx_world_frame_end(w);
  spfx_world_tick_begin(w);
  spfx_move(w, tank, SPFX_VEC3(100, 0, 0));
  spfx_world_tick_end(w);
  CHECK_VEC3(l.coin_at, 101, 0, 0);
  CHECK_VEC3(l.coin_drawn, 101, 0, 0);
  CHECK_INT(s.count, 0);
  spfx_world_destroy(w);
}

TEST(transforms_of_dead_entities_are_reported_or_silent) {
  seen s = {0};
  spfx_world *w = make(&s);
  spfx_entity e = spawn(w, (spfx_entity){0}, SPFX_VEC3(1, 2, 3));
  spfx_entity other = spawn(w, (spfx_entity){0}, SPFX_VEC3(1, 2, 7));
  CHECK_NEAR(spfx_distance(w, e, other), 4, 1e-5);
  spfx_despawn(w, e);
  CHECK(spfx_transform_get(w, e) == NULL);
  CHECK(isinf(spfx_distance(w, e, other)));
  CHECK_INT(s.count, 0);
  CHECK_VEC3(spfx_world_position(w, e), 0, 0, 0);
  CHECK_INT(s.count, 1);
  CHECK_VEC3(spfx_render_position(w, (spfx_entity){0}), 0, 0, 0);
  CHECK(spfx_world_matrix(w, e).m[0] == 1.0f);
  CHECK(spfx_render_matrix(w, e).m[12] == 0.0f);

  int reports = s.count;
  spfx_transform *scratch = spfx_transform_edit(w, e);
  CHECK(scratch != NULL);
  CHECK_VEC3(scratch->position, 0, 0, 0);
  scratch->position.x = 1;
  CHECK(s.count > reports);
  reports = s.count;
  spfx_move(w, e, SPFX_VEC3(1, 0, 0));
  spfx_teleport(w, e, SPFX_VEC3(1, 0, 0));
  spfx_face(w, e, SPFX_VEC3(1, 0, 0));
  CHECK_INT(s.count, reports + 3);
  spfx_world_destroy(w);
}
