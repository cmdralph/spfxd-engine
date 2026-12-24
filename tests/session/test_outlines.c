// The line around a selected thing, as points: what it follows, where it is cut off, and that it never jumps.
#include "support.h"

#define KNIGHT_MESH "mesh.mesh = \"@" KNIGHT " models/knight.glb\"\n"
#define GROUND      "\n[entity." FOX "]\nname = \"Ground\"\n" KNIGHT_MESH "transform.scale = [30.0, 0.01, 30.0]\n"
#define FLOOR                                                                                                \
  "\n[entity." FOX "]\nname = \"Floor\"\nsprite.image = \"@" STONE " art/stone.png\"\n"                      \
  "sprite.mode = \"world\"\nsprite.size = [60.0, 60.0]\ntransform.rotation = [-90.0, 0.0, 0.0]\n"

static float cross(spfx_vec2 a, spfx_vec2 b, spfx_vec2 c) {
  return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

static float from_side(spfx_vec2 a, spfx_vec2 b, spfx_vec2 p) {
  float x = b.x - a.x, y = b.y - a.y, length = x * x + y * y;
  float t = length > 0 ? spfx_clamp(((p.x - a.x) * x + (p.y - a.y) * y) / length, 0, 1) : 0;
  return hypotf(p.x - a.x - t * x, p.y - a.y - t * y);
}

// How far a pixel lies outside of an outline. 0: it is in it.
static float outside(const ses_outline_shape *s, spfx_vec2 p) {
  bool in = s->point_count > 2;
  float least = INFINITY;
  for (size_t i = 0; i < s->point_count; i++) {
    spfx_vec2 a = s->point[i].at, b = s->point[(i + 1) % s->point_count].at;
    in &= cross(a, b, p) >= 0;
    least = spfx_min(least, from_side(a, b, p));
  }
  return in ? 0 : least;
}

static float apart(const ses_outline_shape *a, const ses_outline_shape *b) {
  float most = 0;
  for (size_t i = 0; i < a->point_count; i++) most = spfx_max(most, outside(b, a->point[i].at));
  for (size_t i = 0; i < b->point_count; i++) most = spfx_max(most, outside(a, b->point[i].at));
  return most;
}

// In the view, bent the same way everywhere, and cut exactly where it runs along an edge of the view.
static bool is_sound(const ses_outline_shape *s) {
  if (s->point_count > SES_OUTLINE_POINTS) return false;
  for (size_t i = 0; i < s->point_count; i++) {
    spfx_vec2 a = s->point[i].at, b = s->point[(i + 1) % s->point_count].at;
    spfx_vec2 c = s->point[(i + 2) % s->point_count].at;
    if (!(a.x >= 0 && a.y >= 0 && a.x <= 800 && a.y <= 600)) return false;
    if (s->point_count > 2 && !(cross(a, b, c) > 0)) return false;
    bool along = (a.x == b.x && (a.x == 0 || a.x == 800)) || (a.y == b.y && (a.y == 0 || a.y == 600));
    if (along != s->point[i].cut) return false;
  }
  return true;
}

static ses_body body_of(rig *r, const char *object) {
  ses_body body = {0};
  ses_lens lens = ses_lens_edit(r->ses);
  CHECK(ses_body_of(r->ses, r->ses->edit, ses_entity(r->ses, item_of(object)), &lens, &body));
  return body;
}

TEST(a_turned_model_is_outlined_by_its_own_box) {
  rig r;
  rig_start_with(&r, "points-turned",
                 "\n[entity." FOX "]\nname = \"Knight\"\n" KNIGHT_MESH
                 "transform.rotation = [20.0, 35.0, 10.0]\ntransform.scale = [1.0, 2.0, 1.0]\n");
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  look_from(&r, SPFX_VEC3(0, 1, 9), 0, 0);
  select_only(&r, FOX);
  ses_outline_shape shape;
  CHECK_INT(outline(&r, &shape), 1);
  CHECK(is_sound(&shape));
  CHECK_INT(shape.point_count, 6);
  ses_body body = body_of(&r, FOX);
  ses_lens lens = ses_lens_edit(r.ses);
  bool met[SES_OUTLINE_POINTS] = {0};
  for (int i = 0; i < 8; i++) {
    spfx_vec3 p = body.centre;
    for (int k = 0; k < 3; k++)
      p = spfx_vec3_add(p, spfx_vec3_scale(body.half[k], i >> k & 1 ? 1.0f : -1.0f));
    spfx_vec2 at = {0};
    CHECK(ses_lens_to_pixel(&lens, p, &at));
    CHECK(outside(&shape, at) < 0.05f);
    for (size_t k = 0; k < shape.point_count; k++)
      met[k] |= hypotf(shape.point[k].at.x - at.x, shape.point[k].at.y - at.y) < 0.05f;
  }
  for (size_t i = 0; i < shape.point_count; i++) CHECK(met[i] && !shape.point[i].cut);
  // Closer than the upright rectangle, which is still there.
  CHECK(outside(&shape, shape.corner[0]) > 5 || outside(&shape, shape.corner[1]) > 5);
  rig_end(&r);
}

TEST(the_ground_under_the_camera_ends_at_its_far_edge) {
  rig r;
  rig_start_with(&r, "points-ground", GROUND);
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  look_from(&r, SPFX_VEC3(0, 2, 0), -10, 0);
  select_only(&r, FOX);
  ses_outline_shape shape;
  CHECK_INT(outline(&r, &shape), 1);
  CHECK(is_sound(&shape));
  int own = 0;
  for (size_t i = 0; i < shape.point_count; i++) {
    if (shape.point[i].cut) continue;
    own++;
    CHECK_NEAR(shape.point[i].at.y, shape.bounds.y, 0.02);
    CHECK_NEAR(shape.point[(i + 1) % shape.point_count].at.y, shape.bounds.y, 0.02);
  }
  CHECK_INT(own, 1);
  // Looking down there is nothing of it but what the view cuts off.
  look_from(&r, SPFX_VEC3(0, 2, 0), -80, 0);
  CHECK_INT(outline(&r, &shape), 1);
  CHECK(is_sound(&shape));
  CHECK_INT(shape.point_count, 4);
  for (size_t i = 0; i < 4; i++) CHECK(shape.point[i].cut);
  // The same from inside a model.
  spfx_vec3 middle = body_of(&r, FOX).centre;
  look_from(&r, middle, 0, 0);
  CHECK_INT(outline(&r, &shape), 1);
  CHECK_INT(shape.point_count, 4);
  for (size_t i = 0; i < 4; i++) CHECK(shape.point[i].cut);
  rig_end(&r);
}

// Turns around on a flat thing near one of its corners and beside it, so that its corners pass the eye one
// after another. `u` and `v` are the axes it lies along.
static void turn_around_on(const char *name, const char *objects, int u, int v) {
  rig r;
  rig_start_with(&r, name, objects);
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  select_only(&r, FOX);
  ses_body body = body_of(&r, FOX);
  for (int beside = 0; beside < 2; beside++) {
    float most = 0;
    spfx_vec3 eye = spfx_vec3_add(body.centre, spfx_vec3_scale(body.half[u], beside ? 1.1f : 0.8f));
    eye = spfx_vec3_add(eye, spfx_vec3_scale(body.half[v], beside ? 1.2f : 0.7f));
    eye.y += 1;
    int behind = -1, passed = 0, unsound = 0;
    ses_outline_shape last = {0};
    for (int step = 0; step <= 7200; step++) {
      look_from(&r, eye, -10, (float)step * 0.05f);
      ses_lens lens = ses_lens_edit(r.ses);
      int now = 0;
      for (int i = 0; i < 4; i++) {
        spfx_vec3 corner = spfx_vec3_add(body.centre, spfx_vec3_scale(body.half[u], i & 1 ? 1.0f : -1.0f));
        corner = spfx_vec3_add(corner, spfx_vec3_scale(body.half[v], i & 2 ? 1.0f : -1.0f));
        now += spfx_vec3_dot(spfx_vec3_sub(corner, lens.position), lens.forward) < 0;
      }
      passed += behind >= 0 && now != behind;
      behind = now;
      ses_outline_shape shape;
      if (!outline(&r, &shape)) shape.point_count = 0;
      unsound += !is_sound(&shape);
      if (shape.point_count && last.point_count) most = spfx_max(most, apart(&shape, &last));
      last = shape;
    }
    CHECK(passed >= 4);
    CHECK_INT(unsound, 0);
    // Pixels in a twentieth of a degree, which moves what is in the middle of the view by half a pixel.
    CHECK(most > 0 && most < 4);
  }
  rig_end(&r);
}

TEST(the_outline_of_a_ground_never_jumps) {
  turn_around_on("points-sweep", GROUND, 0, 2);
}

TEST(the_outline_of_a_flat_sprite_never_jumps) {
  turn_around_on("points-floor", FLOOR, 0, 1);
}

TEST(what_is_cut_off_at_the_eye_is_no_side_either) {
  rig r;
  rig_start_with(&r, "points-near", FLOOR);
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  look_from(&r, SPFX_VEC3(0, 0.004f, 0), 0, 0); // With the eye almost on it, it ends before the lower edge.
  select_only(&r, FOX);
  ses_outline_shape shape;
  CHECK_INT(outline(&r, &shape), 1);
  CHECK(shape.point_count >= 4);
  bool found = false;
  for (size_t i = 0; i < shape.point_count; i++) {
    spfx_vec2 a = shape.point[i].at, b = shape.point[(i + 1) % shape.point_count].at;
    if (fabsf(a.y - b.y) > 0.5f || a.y < 350) continue;
    found = true;
    CHECK(a.y < 599 && shape.point[i].cut);
  }
  CHECK(found);
  rig_end(&r);
}

TEST(everything_else_has_four_points) {
  rig r;
  rig_start(&r, "points-flat");
  ses_outline_shape shape;
  static const char *const things[] = {FOX, TREES, OAK, SUN};
  for (size_t i = 0; i < 4; i++) { // A sprite, a group, a turned sprite and a mark, all in 2D.
    select_only(&r, things[i]);
    CHECK_INT(outline(&r, &shape), 1);
    CHECK_INT(shape.point_count, 4);
    for (int k = 0; k < 4; k++) {
      CHECK(shape.point[k].at.x == shape.corner[k].x && shape.point[k].at.y == shape.corner[k].y);
      CHECK(!shape.point[k].cut);
    }
  }
  rig_end(&r);

  // In 3D a sprite out of sight has no line.
  rig_start_with(&r, "points-aside", FLOOR);
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  select_only(&r, FOX);
  look_from(&r, SPFX_VEC3(0, 2, 50), 40, 0);
  CHECK_INT(outline(&r, &shape), 1);
  CHECK_INT(shape.point_count, 0);
  rig_end(&r);
}

// ---- Groups ----

#define IN_TREES(id, name) "\n[entity." id "]\nname = \"" name "\"\nparent = \"" TREES "\"\n"
#define GROUP              "\n[entity." TREES "]\nname = \"Group\"\n"

static void with_depth(rig *r, const char *name, const char *things) {
  rig_start_with(r, name, things);
  ses_view_set_mode(r->ses, SES_VIEW_3D);
}

// Every point of `one` lies in the line, and every point of the line on one of `parts`.
static void check_around(rig *r, const ses_outline_shape *all, const char *const *parts, int count,
                         float slack) {
  float nearest[SES_OUTLINE_POINTS];
  for (int i = 0; i < SES_OUTLINE_POINTS; i++) nearest[i] = INFINITY;
  for (int k = 0; k < count; k++) {
    ses_outline_shape one = {0};
    CHECK(ses_view_shape(r->ses, item_of(parts[k]), &one));
    for (size_t i = 0; i < one.point_count; i++) CHECK(outside(all, one.point[i].at) < 0.05f);
    for (size_t i = 0; i < all->point_count; i++)
      nearest[i] = spfx_min(nearest[i], outside(&one, all->point[i].at));
  }
  for (size_t i = 0; i < all->point_count; i++) CHECK(nearest[i] <= slack);
}

TEST(with_depth_the_line_of_a_group_runs_around_its_parts) {
  static const char *const parts[] = {OAK, FOX};
  rig r;
  with_depth(&r, "points-group",
             GROUP IN_TREES(OAK, "Low") KNIGHT_MESH IN_TREES(FOX, "High") KNIGHT_MESH
             "transform.position = [4.0, 3.0, 0.0]\ntransform.rotation = [0.0, 30.0, 0.0]\n");
  look_from(&r, SPFX_VEC3(2, 2, 12), 0, 10);
  select_only(&r, TREES);
  ses_outline_shape shape;
  CHECK_INT(outline(&r, &shape), 1);
  CHECK(is_sound(&shape));
  check_around(&r, &shape, parts, 2, 0.05f);
  // The upright rectangle around both is still there, and has two corners where nothing of them is.
  int empty = 0;
  for (int i = 0; i < 4; i++) empty += outside(&shape, shape.corner[i]) > 20;
  CHECK_INT(empty, 2);
  rig_end(&r);
}

static int cut_sides(const ses_outline_shape *s) {
  int count = 0;
  for (size_t i = 0; i < s->point_count; i++) count += s->point[i].cut;
  return count;
}

TEST(a_group_of_one_has_the_line_of_that_one) {
  rig r;
  with_depth(&r, "points-one",
             GROUP IN_TREES(FOX, "Ground") KNIGHT_MESH "transform.scale = [30.0, 0.01, 30.0]\n");
  // From above, from the side, and from just over it, where it reaches behind the eye.
  static const spfx_vec3 from[] = {{0, 2, 0},     {0, 2, 0},      {0, 0, 40},
                                   {0, 0.03f, 0}, {0, 0.025f, 3}, {0, 0.1f, 0}};
  static const float pitch[] = {-10, -80, 0, 0, 5, -3};
  for (int i = 0; i < 6; i++) {
    look_from(&r, from[i], pitch[i], 0);
    ses_outline_shape group = {0}, one = {0};
    CHECK(ses_view_shape(r.ses, item_of(TREES), &group));
    CHECK(ses_view_shape(r.ses, item_of(FOX), &one));
    CHECK(is_sound(&group));
    CHECK(apart(&group, &one) < 0.05f);
    CHECK_INT(cut_sides(&group), cut_sides(&one));
  }
  rig_end(&r);
}

// Just over the ground a part of it reaches behind the eye, and the cut there lies within the view.
TEST(the_ground_of_a_group_has_no_side_where_the_eye_cuts_it) {
  rig r;
  with_depth(&r, "points-eye",
             GROUP IN_TREES(FOX, "Ground") KNIGHT_MESH "transform.scale = [30.0, 0.01, 30.0]\n");
  for (int i = 0; i < 9; i++) {
    look_from(&r, SPFX_VEC3(0, 0.001f, 0), -30 + 10 * (float)(i % 3), 40 * (float)(i / 3));
    ses_outline_shape group = {0}, one = {0};
    CHECK(ses_view_shape(r.ses, item_of(TREES), &group));
    CHECK(ses_view_shape(r.ses, item_of(FOX), &one));
    CHECK(!is_sound(&one)); // It is cut elsewhere than at an edge of the view.
    CHECK_INT(cut_sides(&group), cut_sides(&one));
  }
  rig_end(&r);
}

// Pictures in 2D layers are seen by a lens of their own, which leans to the side when the camera turns.
TEST(with_depth_the_line_around_a_row_of_pictures_leans_with_them) {
  static const char *const parts[] = {OAK, FOX};
#define STONE_AT(x) "sprite.image = \"@" STONE " art/stone.png\"\ntransform.position = [" x ", 0.0, 0.0]\n"
  rig r;
  with_depth(&r, "points-row",
             GROUP IN_TREES(OAK, "Left") STONE_AT("-4.0") IN_TREES(FOX, "Right") STONE_AT("4.0"));
  look_from(&r, SPFX_VEC3(0, 0, 9), -30, 30);
  ses_outline_shape shape = {0};
  CHECK(ses_view_shape(r.ses, item_of(TREES), &shape));
  CHECK_INT(shape.point_count, 4);
  check_around(&r, &shape, parts, 2, 0.05f);
  rig_end(&r);
}

enum { RING = 300 };

typedef struct ring { // Small parts in a circle, which would need as many points.
  char things[RING * 200 + 200];
  char ids[RING][SPFX_ID_TEXT_SIZE];
  const char *parts[RING];
} ring;

static bool ring_open(rig *r, ring *all, const char *name, double size) {
  *all = (ring){GROUP};
  size_t at = strlen(all->things);
  for (int i = 0; i < RING; i++) {
    const float turn = (float)i * 2 * 3.14159274f / RING;
    spfx_id_format((spfx_id){1000 + (uint64_t)i}, all->ids[i]);
    all->parts[i] = all->ids[i];
    at += (size_t)snprintf(all->things + at, sizeof(all->things) - at,
                           "\n[entity.%s]\nname = \"Part %d\"\nparent = \"" TREES "\"\n" KNIGHT_MESH
                           "transform.position = [%.3f, %.3f, 0.0]\ntransform.scale = [%.2f, %.2f, %.2f]\n",
                           all->ids[i], i, (double)(4 * cosf(turn)), (double)(4 * sinf(turn)), size, size,
                           size);
  }
  with_depth(r, name, all->things);
  return r->ses != NULL;
}

// It has more corners than are kept while the line is worked out.
TEST(a_group_of_many_parts_has_a_line_of_few_points) {
  static ring all;
  rig r;
  if (!ring_open(&r, &all, "points-many", 0.01)) return;
  look_from(&r, SPFX_VEC3(0, 0, 12), 0, 0);
  ses_outline_shape shape = {0};
  CHECK(ses_view_shape(r.ses, item_of(TREES), &shape));
  CHECK_INT(shape.point_count, SES_OUTLINE_POINTS);
  CHECK(is_sound(&shape));
  check_around(&r, &shape, all.parts, RING, shape.bounds.w * 0.04f);
  rig_end(&r);
}

TEST(the_line_of_many_parts_is_cut_where_the_window_ends) {
  static ring all;
  rig r;
  if (!ring_open(&r, &all, "points-edge", 0.1)) return;
  static const spfx_vec3 from[] = {{6, 0, 9}, {-6, 0, 9}, {0, 4.5f, 9}, {0, -4.5f, 9}, {5, 4, 9}, {0, 0, 5}};
  for (int i = 0; i < 6; i++) {
    look_from(&r, from[i], 0, 0);
    ses_outline_shape shape = {0};
    CHECK(ses_view_shape(r.ses, item_of(TREES), &shape));
    int cuts = 0;
    for (size_t k = 0; k < shape.point_count; k++) cuts += shape.point[k].cut;
    if (!is_sound(&shape) || cuts < 1)
      test_fail(__FILE__, __LINE__, "from place %d: %d sides are cut", i, cuts);
  }
  rig_end(&r);
}

TEST(one_thing_has_its_outline_whether_it_is_chosen_or_not) {
  rig r;
  rig_start(&r, "one-shape");
  ses_outline_shape one = {0}, all[2];
  CHECK(ses_view_shape(r.ses, item_of(FOX), &one));
  CHECK(!one.selected && !one.hovered && !one.off);
  CHECK_NEAR(one.bounds.x, 384, 0.1);
  CHECK_NEAR(one.bounds.w, 32, 0.1);
  select_only(&r, SUN);
  CHECK(ses_view_shape(r.ses, item_of(SUN), &one)); // A light, around its mark.
  CHECK_INT(ses_view_shapes(r.ses, all, 2), 1);
  CHECK(one.selected && !memcmp(&one.bounds, &all[0].bounds, sizeof(one.bounds)));
  CHECK_NEAR(one.bounds.x + one.bounds.w / 2, 400, 0.1);
  CHECK(!ses_view_shape(r.ses, (ses_item){0}, &one));
  r.ses->view.pose.center = SPFX_VEC2(1000, 0);
  CHECK(!ses_view_shape(r.ses, item_of(FOX), &one)); // Out of sight.
  r.ses->view.pose.center = SPFX_VEC2(0, 0);

  rig_play(&r);
  CHECK(ses_play_start(r.ses));
  CHECK(!ses_view_shape(r.ses, item_of(FOX), &one));
  rig_playing(&r);
  CHECK(!ses_view_shape(r.ses, item_of(FOX), &one)); // The picture belongs to the game.
  ses_play_pause(r.ses, true);
  CHECK(ses_view_shape(r.ses, item_of(FOX), &one));
  rig_end(&r);
}
