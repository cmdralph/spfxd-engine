// What the renderer does when something is missing: materials that were destroyed, and scene targets that
// can't be made. It runs on the recording backend, which can fail on demand.
#include "gfx/recording.h" // test_gather.c holds its code for this program.
#include "test.h"

#include "render/render.h"

typedef struct rig {
  recording r;
  gfx_device *gfx;
  rnd_renderer *renderer;
  gfx_texture target;
  gfx_buffer vertices, indices;
  int reports;
  char code[64];
} rig;

static void hear(void *user, const spfx_diag *diag) {
  rig *t = user;
  t->reports++;
  snprintf(t->code, sizeof t->code, "%s", diag->code);
}

static void fill_rig(rig *t) {
  t->renderer = rnd_create(&(rnd_desc){.gfx = t->gfx, .diag = {hear, t}});
  t->target = gfx_texture_create(
      t->gfx,
      &(gfx_texture_desc){.width = 64, .height = 32, .format = GFX_RGBA8, .target = true, .name = "picture"});
  t->vertices = gfx_buffer_create(t->gfx, &(gfx_buffer_desc){.bytes = 4096, .name = "corners"});
  t->indices = gfx_buffer_create(t->gfx, &(gfx_buffer_desc){.bytes = 12, .index = true, .name = "order"});
}

static void open_rig(rig *t) {
  *t = (rig){0};
  t->gfx = recording_open(&t->r);
  fill_rig(t);
}

static void close_rig(rig *t) {
  rnd_destroy(t->renderer);
  gfx_texture_destroy(t->gfx, t->target);
  gfx_buffer_destroy(t->gfx, t->vertices);
  gfx_buffer_destroy(t->gfx, t->indices);
  recording_close(&t->r);
}

// One frame with a mesh for each material. A grid asks for the overlay too.
static void draw(rig *t, const rnd_material *materials, int count, bool grid) {
  recording_clear(&t->r);
  CHECK(gfx_frame_begin(t->gfx));
  rnd_frame_begin(t->renderer);
  rnd_list *list = rnd_view_list(t->renderer);
  rnd_camera camera = {.world_from_camera = spfx_mat4_from_trs(SPFX_VEC3(0, 1, 5), (spfx_quat){0, 0, 0, 1},
                                                               SPFX_VEC3(1, 1, 1))};
  rnd_environment environment = {.grid = {1, 1, 1, grid ? 1.0f : 0.0f}};
  rnd_list_reset(list, &camera, &environment);
  rnd_mesh *meshes = rnd_list_meshes(list, count);
  for (int i = 0; i < count; i++)
    meshes[i] = (rnd_mesh){.gpu = {.model = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}},
                           .vertices = {t->vertices, 0},
                           .indices = {t->indices, 0},
                           .index_count = 6,
                           .material = materials[i],
                           .sequence = (uint32_t)i};
  rnd_draw(t->renderer, list, &(rnd_target){t->target, 0, 0, 64, 32, true, 1});
  CHECK(gfx_frame_end(t->gfx));
}

TEST(destroyed_materials_are_not_reported_every_frame) {
  rig t;
  open_rig(&t);
  rnd_material gone[2] = {rnd_material_create(t.renderer, &(rnd_material_desc){0}),
                          rnd_material_create(t.renderer, &(rnd_material_desc){0})};
  rnd_material third = rnd_material_create(t.renderer, &(rnd_material_desc){0});
  rnd_material_destroy(t.renderer, gone[0]);
  rnd_material_destroy(t.renderer, gone[1]);
  const rnd_material used[4] = {gone[0], gone[1], gone[0], gone[1]};
  for (int frame = 0; frame < 20; frame++) draw(&t, used, 4, false);
  CHECK_INT(t.reports, 1);
  CHECK_STR(t.code, "render.dead-material");
  // Destroying another one can leave new handles behind, which is worth saying again, once.
  rnd_material_destroy(t.renderer, third);
  const rnd_material more[3] = {gone[0], third, gone[1]};
  for (int frame = 0; frame < 20; frame++) draw(&t, more, 3, false);
  CHECK_INT(t.reports, 2);
  close_rig(&t);
}

// A game that makes and destroys materials all the time, and has forgotten one that it still uses.
TEST(a_dead_material_is_reported_once_however_many_others_die) {
  rig t;
  open_rig(&t);
  rnd_material gone = rnd_material_create(t.renderer, &(rnd_material_desc){0});
  rnd_material_destroy(t.renderer, gone);
  for (int frame = 0; frame < 100; frame++) {
    rnd_material brief = rnd_material_create(t.renderer, &(rnd_material_desc){0});
    const rnd_material used[2] = {gone, brief};
    draw(&t, used, 2, false);
    rnd_material_destroy(t.renderer, brief);
  }
  CHECK_INT(t.reports, 1);
  // Even one that uses each of them once more gives up speaking at some point.
  for (int frame = 0; frame < 100; frame++) {
    const rnd_material used[1] = {rnd_material_create(t.renderer, &(rnd_material_desc){0})};
    rnd_material_destroy(t.renderer, used[0]);
    draw(&t, used, 1, false);
  }
  CHECK(t.reports > 2 && t.reports < 40);
  close_rig(&t);
}

// Passes of a frame: scene, canvas, and with a grid also the overlay.
static int passes(const rig *t) {
  return recording_count(&t->r, "pass_begin");
}

TEST(a_scene_that_could_not_be_made_is_tried_again_later) {
  rig t;
  open_rig(&t);
  const rnd_material plain[1] = {{0}};
  t.r.fail = "texture_create";
  draw(&t, plain, 1, false);
  CHECK_INT(passes(&t), 1);
  t.r.fail = NULL;
  int attempts = 0, frames = 0;
  for (; frames < 200 && passes(&t) == 1; frames++) {
    draw(&t, plain, 1, false);
    attempts += recording_count(&t.r, "texture_create");
  }
  CHECK_INT(passes(&t), 2);
  CHECK(frames > 1);      // Not at once in every frame.
  CHECK_INT(attempts, 3); // Colour, its samples and depth, made once.
  close_rig(&t);
}

TEST(an_overlay_that_could_not_be_made_is_tried_again_later) {
  rig t;
  open_rig(&t);
  const rnd_material plain[1] = {{0}};
  draw(&t, plain, 1, false);
  CHECK_INT(passes(&t), 2);
  t.r.fail = "texture_create";
  draw(&t, plain, 1, true);
  CHECK_INT(passes(&t), 2);
  t.r.fail = NULL;
  for (int frame = 0; frame < 200 && passes(&t) == 2; frame++) draw(&t, plain, 1, true);
  CHECK_INT(passes(&t), 3);
  close_rig(&t);
}

TEST(the_scene_is_drawn_with_samples_and_averaged) {
  rig t;
  open_rig(&t);
  const rnd_material plain[1] = {{0}};
  draw(&t, plain, 1, true);
  CHECK_INT(recording_count(&t.r, "texture_create"), 4); // Colour, samples, depth and the grid's overlay.
  CHECK_INT(recording_count(&t.r, "target of samples"), 2);
  CHECK_INT(passes(&t), 3);
  CHECK_INT(recording_count(&t.r, " resolve #"), 2); // Scene and overlay, not the canvas.
  draw(&t, plain, 1, true);
  CHECK_INT(recording_count(&t.r, "_create"), 0);
  close_rig(&t);
}

TEST(a_scene_that_is_no_longer_drawn_gives_its_memory_back) {
  rig t;
  open_rig(&t);
  const rnd_material plain[1] = {{0}};
  int with = 0, without = 0;
  // The first round also makes the streams, which stay.
  for (int round = 0; round < 2; round++) {
    draw(&t, plain, 1, true);
    int now = t.r.live_objects, frames = 0;
    if (round) CHECK_INT(now, with);
    with = now;
    for (; frames < 200 && t.r.live_objects == now; frames++) draw(&t, plain, 0, false);
    CHECK(frames > 30 && frames < 100); // Not at once, because a view may only be hidden for a moment.
    if (round) CHECK_INT(t.r.live_objects, without);
    without = t.r.live_objects;
  }
  CHECK_INT(with - without, 4); // Colour, samples, depth and overlay.
  CHECK_INT(t.reports, 0);
  close_rig(&t);
}

// Also a card that can't draw into RGBA16F, because no other format holds light and can have samples.
TEST(cards_without_samples_draw_the_scene_directly) {
  for (int kind = 0; kind < 2; kind++) {
    rig t = {0};
    recording_init(&t.r);
    if (kind == 0) t.r.caps.samples = 1;
    if (kind == 1) t.r.caps.hdr_target = false;
    t.gfx = recording_start(&t.r);
    fill_rig(&t);
    const rnd_material plain[1] = {{0}};
    draw(&t, plain, 1, true);
    CHECK_INT(passes(&t), 3);
    CHECK_INT(recording_count(&t.r, "target of samples"), 0);
    CHECK_INT(recording_count(&t.r, " resolve #"), 0);
    CHECK_INT(t.reports, 0);
    CHECK_INT(t.r.diag_count, 0);
    close_rig(&t);
  }
}

// A window has a format of its own, whose pipelines are made when it is first drawn into.
TEST(a_window_whose_pipelines_failed_is_drawn_later) {
  rig t;
  open_rig(&t);
  uint64_t storage;
  SDL_Window *window = (SDL_Window *)(void *)&storage; // Only its address matters.
  CHECK(gfx_window_attach(t.gfx, window, false));
  int attempts = 0, drawn = 0, frames = 0;
  for (; frames < 200 && !drawn; frames++) {
    t.r.fail = frames == 0 ? "pipeline_create" : NULL;
    recording_clear(&t.r);
    CHECK(gfx_frame_begin(t.gfx));
    rnd_frame_begin(t.renderer);
    uint32_t width, height;
    gfx_texture image = gfx_window_acquire(t.gfx, window, &width, &height);
    rnd_list *list = rnd_view_list(t.renderer);
    rnd_list_reset(list, &(rnd_camera){.orthographic = true, .ortho_height = 1}, &(rnd_environment){0});
    rnd_draw(t.renderer, list, &(rnd_target){.texture = image, .clear = true});
    CHECK(gfx_frame_end(t.gfx));
    attempts += recording_count(&t.r, "pipeline_create");
    drawn = passes(&t);
  }
  CHECK_INT(drawn, 1);
  CHECK(frames > 2);      // Not at once in every frame.
  CHECK_INT(attempts, 3); // One of each kind, made once.
  gfx_window_detach(t.gfx, window);
  close_rig(&t);
}
