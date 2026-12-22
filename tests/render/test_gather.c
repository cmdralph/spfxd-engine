// What a world turns into, looked at as a list. No graphics card: assets are cooked blobs from a fake source.
#include "assets/support.c"
#include "gfx/recording.c"
#include "render/gather.h"
#include "render/rnd_internal.h"

#include <spfx/camera.h>
#include <spfx/environment.h>
#include <spfx/light.h>
#include <spfx/mesh.h>
#include <spfx/sprite.h>

typedef struct stage {
  heap heap;
  fake *source;
  spfx_world *world;
  spfx_assets *assets;
  rnd_gatherer *gatherer;
  rnd_list *list;
  spfx_entity camera;
  float pixels_per_unit;
} stage;

enum { PICTURE = 1, PIXEL_ART = 2, MODEL = 3, MATERIAL = 4, OTHER_MATERIAL = 5, MODELS_OWN = 900 };

// 20 metres wide and 10 high, seen from z = 10.
static stage stage_open(rnd_renderer *renderer, plt_jobs *jobs) {
  stage s = {.source = fake_create(), .pixels_per_unit = 16};
  fake_put(s.source, PICTURE, SPFX_LOAD_READY, image_blob(PICTURE, 64, 32, 1));
  blob art = image_payload(16, 16, SPFX_TEXTURE_SHARP, 2);
  fake_put(s.source, PIXEL_ART, SPFX_LOAD_READY,
           make_blob(SPFX_BLOB_TEXTURE, PIXEL_ART, NULL, 0, art.bytes, art.size));
  free(art.bytes);
  blob model = mesh_payload(4, 2);
  fake_put(s.source, MODEL, SPFX_LOAD_READY,
           make_blob(SPFX_BLOB_MESH, MODEL, NULL, 0, model.bytes, model.size));
  free(model.bytes);
  fake_put(s.source, MATERIAL, SPFX_LOAD_READY, material_blob(MATERIAL, PICTURE));
  fake_put(s.source, OTHER_MATERIAL, SPFX_LOAD_READY, material_blob(OTHER_MATERIAL, PIXEL_ART));
  for (uint64_t i = MODELS_OWN; i < MODELS_OWN + 2; i++)
    fake_put(s.source, i, SPFX_LOAD_READY, material_blob(i, 0));
  s.world = spfx_world_create(NULL);
  s.assets = ast_create(&(ast_desc){.source = &s.source->source, .registry = spfx_world_registry(s.world)});
  s.gatherer = rnd_gatherer_create(renderer, jobs, (spfx_allocator){0});
  s.list = rnd_list_create((spfx_allocator){0});
  s.camera = spfx_spawn(s.world, &(spfx_spawn_desc){.name = "Camera", .position = {0, 0, 10}});
  spfx_camera_add(s.world, s.camera,
                  &(spfx_camera){.projection = SPFX_PROJECTION_ORTHOGRAPHIC, .height = 10});
  const spfx_id ids[] = {{PICTURE}, {PIXEL_ART}, {MODEL}, {MATERIAL}, {OTHER_MATERIAL}};
  ast_preload(s.assets, ids, 5);
  ast_update(s.assets, true);
  return s;
}

static void stage_close(stage *s) {
  rnd_list_destroy(s->list);
  rnd_gatherer_destroy(s->gatherer);
  ast_destroy(s->assets);
  spfx_world_destroy(s->world);
  fake_destroy(s->source);
}

// False if something was still loading.
static bool look(stage *s, float alpha) {
  spfx_world_frame_begin(s->world, alpha);
  spfx_world_frame_sync(s->world);
  bool complete = rnd_gather(s->gatherer, s->list,
                             &(rnd_view){.world = s->world,
                                         .assets = s->assets,
                                         .camera = s->camera,
                                         .width = 200,
                                         .height = 100,
                                         .pixels_per_unit = s->pixels_per_unit,
                                         .grid = {0.5f, 0.25f, 1, 0.75f}});
  spfx_world_frame_end(s->world);
  return complete;
}

static int sprites_shown(const stage *s) {
  int count = 0;
  for (int i = 0; i < s->list->sprites.count; i++) count += s->list->sprites.items[i].mode != RND_HIDDEN;
  return count;
}

static int meshes_shown(const stage *s) {
  int count = 0;
  for (int i = 0; i < s->list->meshes.count; i++) count += s->list->meshes.items[i].index_count != 0;
  return count;
}

static spfx_entity put_sprite(stage *s, spfx_vec3 position, spfx_sprite sprite) {
  spfx_entity e = spfx_spawn(s->world, &(spfx_spawn_desc){.position = position});
  spfx_sprite_add(s->world, e, &sprite);
  return e;
}

static spfx_entity put_mesh(stage *s, spfx_vec3 position, spfx_mesh mesh) {
  spfx_entity e = spfx_spawn(s->world, &(spfx_spawn_desc){.position = position});
  mesh.mesh.id = ID(MODEL);
  spfx_mesh_add(s->world, e, &mesh);
  return e;
}

#define ONE_METRE .size = {1, 1}

TEST(gather_draws_between_the_last_two_ticks) {
  stage s = stage_open(NULL, NULL);
  spfx_entity e = put_sprite(&s, SPFX_VEC3(0, 0, 0), (spfx_sprite){ONE_METRE});
  spfx_world_tick_begin(s.world);
  spfx_world_tick_end(s.world);
  spfx_world_tick_begin(s.world);
  spfx_move(s.world, e, SPFX_VEC3(2, 0, 0));
  spfx_world_tick_end(s.world);
  const float alphas[] = {0, 0.5f, 1};
  for (int i = 0; i < 3; i++) {
    look(&s, alphas[i]);
    CHECK_INT(s.list->sprites.count, 1);
    CHECK_NEAR(s.list->sprites.items[0].gpu.position[0], 2 * alphas[i], 1e-6);
  }
  stage_close(&s);
}

TEST(gather_keeps_sprites_that_touch_the_edge) {
  stage s = stage_open(NULL, NULL);
  const spfx_sprite_mode modes[] = {SPFX_SPRITE_MODE_LAYER, SPFX_SPRITE_MODE_WORLD};
  const spfx_vec2 directions[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
  for (int m = 0; m < 2; m++)
    for (int d = 0; d < 4; d++) {
      float edge = directions[d].x != 0 ? 10.5f : 5.5f; // Half the view and half the sprite.
      const float distances[] = {edge - 0.01f, edge, edge + 0.1f};
      for (int i = 0; i < 3; i++) {
        spfx_entity e =
            put_sprite(&s, SPFX_VEC3(directions[d].x * distances[i], directions[d].y * distances[i], 0),
                       (spfx_sprite){ONE_METRE, .mode = modes[m]});
        look(&s, 1);
        CHECK_INT(sprites_shown(&s), i < 2);
        spfx_despawn(s.world, e);
        spfx_world_tick_begin(s.world);
        spfx_world_tick_end(s.world);
      }
    }
  // A turned sprite reaches further than its width.
  spfx_entity e = put_sprite(&s, SPFX_VEC3(10.65f, 0, 0), (spfx_sprite){ONE_METRE});
  look(&s, 1);
  CHECK_INT(sprites_shown(&s), 0);
  spfx_transform_edit(s.world, e)->rotation.z = 45;
  look(&s, 1);
  CHECK_INT(sprites_shown(&s), 1);
  stage_close(&s);
}

TEST(gather_ignores_depth_for_layers_only) {
  stage s = stage_open(NULL, NULL);
  put_sprite(&s, SPFX_VEC3(0, 0, 50), (spfx_sprite){ONE_METRE}); // Behind the camera.
  put_sprite(&s, SPFX_VEC3(0, 0, 50), (spfx_sprite){ONE_METRE, .mode = SPFX_SPRITE_MODE_WORLD});
  look(&s, 1);
  CHECK_INT(sprites_shown(&s), 1);
  CHECK_INT(s.list->sprites.items[0].mode, RND_LAYER);
  stage_close(&s);
}

TEST(gather_keeps_meshes_that_touch_the_edge) {
  stage s = stage_open(NULL, NULL);
  // The model reaches from its position 4 metres to the right and 1 up.
  spfx_entity e = put_mesh(&s, SPFX_VEC3(-13.99f, 0, 0), (spfx_mesh){0});
  look(&s, 1);
  CHECK_INT(meshes_shown(&s), 2);
  spfx_transform_edit(s.world, e)->position.x = -14.1f;
  look(&s, 1);
  CHECK_INT(meshes_shown(&s), 0);
  spfx_transform_edit(s.world, e)->position = SPFX_VEC3(0, 0, 9.95f); // Closer than the near plane.
  look(&s, 1);
  CHECK_INT(meshes_shown(&s), 0);
  spfx_transform_edit(s.world, e)->position = SPFX_VEC3(0, 0, -989.9f);
  look(&s, 1);
  CHECK_INT(meshes_shown(&s), 2);
  spfx_transform_edit(s.world, e)->position = SPFX_VEC3(0, 0, -992);
  look(&s, 1);
  CHECK_INT(meshes_shown(&s), 0);
  stage_close(&s);
}

TEST(gather_takes_sprite_sizes_from_pixels) {
  stage s = stage_open(NULL, NULL);
  const struct {
    spfx_sprite sprite;
    float width, height;
  } cases[] = {
      {{.image = {ID(PICTURE)}}, 4, 2},
      {{.image = {ID(PICTURE)}, .size = {3, 5}}, 3, 5},
      {{.image = {ID(PICTURE)}, .size = {8, 0}}, 8, 4},
      {{.image = {ID(PICTURE)}, .size = {0, 1}}, 2, 1},
      {{.image = {ID(PICTURE)}, .region = {0, 0, 16, 32}}, 1, 2},
      {{0}, 1, 1}, // No picture: one white metre.
  };
  for (int i = 0; i < (int)BAS_COUNT(cases); i++) put_sprite(&s, SPFX_VEC3(0, 0, 0), cases[i].sprite);
  look(&s, 1);
  CHECK_INT(sprites_shown(&s), BAS_COUNT(cases));
  for (int i = 0; i < (int)BAS_COUNT(cases); i++) {
    CHECK_NEAR(s.list->sprites.items[i].gpu.axis_x[0] * 2, cases[i].width, 1e-5);
    CHECK_NEAR(s.list->sprites.items[i].gpu.axis_y[1] * 2, cases[i].height, 1e-5);
  }
  s.pixels_per_unit = 0; // The default, 100.
  look(&s, 1);
  CHECK_NEAR(s.list->sprites.items[0].gpu.axis_x[0] * 2, 0.64, 1e-5);
  stage_close(&s);
}

static void check_rect(const rnd_sprite *sprite, int x0, int y0, int x1, int y1) {
  CHECK_INT(sprite->gpu.rect[0], x0);
  CHECK_INT(sprite->gpu.rect[1], y0);
  CHECK_INT(sprite->gpu.rect[2], x1);
  CHECK_INT(sprite->gpu.rect[3], y1);
}

TEST(gather_picks_the_part_of_a_picture) {
  stage s = stage_open(NULL, NULL);
  spfx_image_ref image = {ID(PICTURE)}; // 64 by 32.
  const spfx_sprite sprites[] = {
      {.image = image},
      {.image = image, .flip_x = true},
      {.image = image, .flip_y = true},
      {.image = image, .region = {0, 0, 16, 16}, .frame = 5},
      {.image = image, .region = {0, 0, 16, 16}, .frame = 8}, // One past the last starts over.
      {.image = image, .region = {60, 30, 100, 100}},
      {.image = image, .region = {NAN, -5, INFINITY, 1e30f}},
      {.image = image, .region = {500, 500, 1, 1}, .frame = UINT32_MAX},
  };
  for (int i = 0; i < (int)BAS_COUNT(sprites); i++) put_sprite(&s, SPFX_VEC3(0, 0, 0), sprites[i]);
  look(&s, 1);
  const rnd_sprite *out = s.list->sprites.items;
  check_rect(&out[0], 0, 0, 64, 32);
  check_rect(&out[1], 64, 0, 0, 32);
  check_rect(&out[2], 0, 32, 64, 0);
  check_rect(&out[3], 16, 16, 32, 32);
  check_rect(&out[4], 0, 0, 16, 16);
  check_rect(&out[5], 60, 30, 64, 32);
  check_rect(&out[6], 0, 0, 64, 32);
  check_rect(&out[7], 63, 31, 64, 32);
  stage_close(&s);
}

TEST(gather_carries_what_a_sprite_says) {
  stage s = stage_open(NULL, NULL);
  put_sprite(&s, SPFX_VEC3(1, 2, 3),
             (spfx_sprite){.image = {ID(PIXEL_ART)},
                           .color = {1, 0.5f, 2, 0.25f},
                           .offset = {1, -1},
                           .layer = -3,
                           .order = 7,
                           .unlit = true});
  put_sprite(&s, SPFX_VEC3(0, 0, 0),
             (spfx_sprite){.image = {ID(PIXEL_ART)}, .filter = SPFX_SPRITE_FILTER_LINEAR});
  put_sprite(&s, SPFX_VEC3(0, 0, 0),
             (spfx_sprite){.image = {ID(PICTURE)}, .filter = SPFX_SPRITE_FILTER_NEAREST});
  look(&s, 1);
  const rnd_sprite *out = s.list->sprites.items;
  CHECK_INT(out[0].gpu.color[0], 255);
  CHECK_INT(out[0].gpu.color[1], 128);
  CHECK_INT(out[0].gpu.color[2], 255);
  CHECK_INT(out[0].gpu.color[3], 64);
  CHECK_NEAR(out[0].gpu.position[0], 2, 1e-6);
  CHECK_NEAR(out[0].gpu.position[1], 1, 1e-6);
  CHECK_NEAR(out[0].gpu.position[2], 3, 1e-6);
  CHECK_INT(out[0].layer, -3);
  CHECK_INT(out[0].order, 7);
  CHECK_INT(out[0].gpu.flags, RND_SPRITE_SHARP | RND_SPRITE_UNLIT);
  CHECK_INT(out[1].gpu.flags, 0);
  CHECK_INT(out[2].gpu.flags, RND_SPRITE_SHARP);
  CHECK(out[0].sequence < out[1].sequence && out[1].sequence < out[2].sequence);
  stage_close(&s);
}

TEST(gather_leaves_out_what_is_hidden_or_off) {
  stage s = stage_open(NULL, NULL);
  put_sprite(&s, SPFX_VEC3(0, 0, 0), (spfx_sprite){ONE_METRE, .hidden = true});
  spfx_set_active(s.world, put_sprite(&s, SPFX_VEC3(0, 0, 0), (spfx_sprite){ONE_METRE}), false);
  put_mesh(&s, SPFX_VEC3(0, 0, 0), (spfx_mesh){.hidden = true});
  put_mesh(&s, SPFX_VEC3(0, 0, 0), (spfx_mesh){.draw_distance = 5});
  spfx_entity dark = spfx_spawn(s.world, NULL);
  spfx_light_add(s.world, dark, &(spfx_light){.hidden = true});
  look(&s, 1);
  CHECK_INT(sprites_shown(&s), 0);
  CHECK_INT(meshes_shown(&s), 0);
  CHECK_INT(s.list->lights.count, 0);
  put_mesh(&s, SPFX_VEC3(0, 0, 0), (spfx_mesh){.draw_distance = 12});
  look(&s, 1);
  CHECK_INT(meshes_shown(&s), 2);
  stage_close(&s);
}

TEST(gather_turns_billboards_to_the_camera) {
  stage s = stage_open(NULL, NULL);
  spfx_camera_edit(s.world, s.camera)->projection = SPFX_PROJECTION_PERSPECTIVE;
  const spfx_vec3 eyes[] = {{8, 6, 8}, {0, 9, 0}, {-3, -9, 1}};
  put_sprite(&s, SPFX_VEC3(0, 0, 0),
             (spfx_sprite){
                 .size = {2, 4}, .mode = SPFX_SPRITE_MODE_WORLD, .billboard = SPFX_SPRITE_BILLBOARD_FACING});
  spfx_entity upright = put_sprite(&s, SPFX_VEC3(0, 0, 0),
                                   (spfx_sprite){.size = {2, 4},
                                                 .mode = SPFX_SPRITE_MODE_WORLD,
                                                 .billboard = SPFX_SPRITE_BILLBOARD_UPRIGHT});
  spfx_transform_edit(s.world, upright)->rotation = SPFX_VEC3(20, 70, 10); // Makes no difference.
  for (int i = 0; i < 3; i++) {
    spfx_teleport(s.world, s.camera, eyes[i]);
    spfx_face(s.world, s.camera, SPFX_VEC3(0, 0, 0));
    look(&s, 1);
    CHECK_INT(sprites_shown(&s), 2);
    const float *x = s.list->sprites.items[0].gpu.axis_x, *y = s.list->sprites.items[0].gpu.axis_y;
    spfx_vec3 ax = {x[0], x[1], x[2]}, ay = {y[0], y[1], y[2]};
    spfx_vec3 normal = spfx_vec3_normalize(spfx_vec3_cross(ax, ay));
    CHECK_NEAR(spfx_vec3_distance(normal, spfx_vec3_normalize(eyes[i])), 0, 1e-4);
    CHECK_NEAR(spfx_vec3_length(ax), 1, 1e-5);
    CHECK_NEAR(spfx_vec3_length(ay), 2, 1e-5);

    x = s.list->sprites.items[1].gpu.axis_x;
    y = s.list->sprites.items[1].gpu.axis_y;
    CHECK_NEAR(x[1], 0, 1e-6);
    CHECK_NEAR(sqrtf(x[0] * x[0] + x[2] * x[2]), 1, 1e-5);
    CHECK_NEAR(y[0], 0, 1e-6);
    CHECK_NEAR(y[1], 2, 1e-5);
    CHECK_NEAR(y[2], 0, 1e-6);
    if (i != 1) CHECK_NEAR(x[0] * eyes[i].x + x[2] * eyes[i].z, 0, 1e-4);
  }
  stage_close(&s);
}

TEST(gather_reads_lights_and_surroundings) {
  stage s = stage_open(NULL, NULL);
  spfx_camera_edit(s.world, s.camera)->background = (spfx_color){1, 0, 0, 1};
  spfx_entity e = spfx_spawn(s.world, &(spfx_spawn_desc){.position = {1, 2, 3}, .rotation = {-90, 0, 0}});
  spfx_light_add(
      s.world, e,
      &(spfx_light){
          .kind = SPFX_LIGHT_KIND_SPOT, .color = {1, 0.5f, 0, 1}, .energy = 3, .range = 7, .angle = 60});
  look(&s, 1);
  CHECK_NEAR(s.list->environment.clear.r, 1, 0);
  CHECK_NEAR(s.list->environment.ambient_2d.r, 1, 0);
  CHECK_INT(s.list->lights.count, 1);
  const rnd_light *l = s.list->lights.items;
  CHECK_INT(l->kind, RND_LIGHT_SPOT);
  CHECK_NEAR(l->position.y, 2, 1e-6);
  CHECK_NEAR(l->direction.y, -1, 1e-6);
  CHECK_NEAR(l->color.x, 3, 1e-5);
  CHECK_NEAR(l->color.y, 3 * 0.21404, 1e-4);
  CHECK_NEAR(l->range, 7, 0);
  CHECK_NEAR(l->cos_outer, 0.8660254, 1e-6);
  CHECK(l->cos_inner > l->cos_outer);

  spfx_environment_add(s.world, e,
                       &(spfx_environment){.ambient = {0.5f, 0, 0, 1}, .ambient_2d = {0, 0.25f, 0, 1}});
  look(&s, 1);
  CHECK_NEAR(s.list->environment.ambient.r, 0.5, 0);
  CHECK_NEAR(s.list->environment.ambient_2d.g, 0.25, 0);
  CHECK_NEAR(s.list->environment.grid.g, 0.25, 0);
  CHECK_NEAR(s.list->environment.grid.a, 0.75, 0);
  stage_close(&s);
}

TEST(gather_places_every_part_of_a_mesh) {
  recording r;
  gfx_device *gfx = recording_open(&r);
  rnd_renderer *renderer = rnd_create(&(rnd_desc){.gfx = gfx});
  CHECK(renderer);
  if (!renderer) return;
  stage s = stage_open(renderer, NULL);
  spfx_entity e =
      put_mesh(&s, SPFX_VEC3(1, 2, 3),
               (spfx_mesh){.materials = {{{MATERIAL}}, {{OTHER_MATERIAL}}}, .color = {0, 1, 0, 1}});
  spfx_transform_edit(s.world, e)->rotation.y = 90;
  put_mesh(&s, SPFX_VEC3(0, 0, 0), (spfx_mesh){.materials = {{{0}}, {{MATERIAL}}}});
  look(&s, 1);
  CHECK_INT(s.list->meshes.count, 4);
  const rnd_mesh *m = s.list->meshes.items;
  CHECK_INT(m[0].first_index, 0);
  CHECK_INT(m[0].index_count, 3);
  CHECK_INT(m[1].first_index, 3);
  CHECK_INT(m[0].gpu.color[1], 255);
  CHECK_INT(m[0].gpu.color[0], 0);
  // Row by row: local X points along world -Z.
  const float expected[12] = {0, 0, 1, 1, 0, 1, 0, 2, -1, 0, 0, 3};
  for (int i = 0; i < 12; i++) CHECK_NEAR(m[0].gpu.model[i], expected[i], 1e-6);
  rnd_material first = m[0].material, second = m[1].material;
  CHECK(first.id && second.id && first.id != second.id);
  CHECK_INT(m[3].material.id, first.id); // One copy, shared.
  CHECK(m[2].material.id != first.id);   // The model's own.

  // The same materials next time, also after one of them changed.
  spfx_material_payload rough = plain_material(PICTURE);
  rough.roughness = 0.9f;
  rough.flags = SPFX_MATERIAL_CUTOUT;
  fake_put(s.source, MATERIAL, SPFX_LOAD_READY,
           make_blob(SPFX_BLOB_MATERIAL, MATERIAL, NULL, 0, &rough, sizeof(rough)));
  fake_announce(s.source, MATERIAL);
  ast_update(s.assets, true);
  look(&s, 1);
  CHECK_INT(s.list->meshes.items[0].material.id, first.id);
  uint32_t slot = rnd_material_slot_of(renderer, first);
  CHECK_NEAR(renderer->materials.items[slot].gpu.surface[0], 0.9, 1e-6);
  CHECK(renderer->materials.items[slot].cutout);
  CHECK(!renderer->materials.items[rnd_material_slot_of(renderer, second)].cutout);

  stage_close(&s);
  rnd_destroy(renderer);
  recording_close(&r);
}

TEST(gather_says_when_something_is_still_loading) {
  recording r;
  gfx_device *gfx = recording_open(&r);
  rnd_renderer *renderer = rnd_create(&(rnd_desc){.gfx = gfx});
  CHECK(renderer);
  if (!renderer) return;
  enum { LATE = 40 };
  for (int kind = 0; kind < 3; kind++) {
    stage s = stage_open(renderer, NULL);
    CHECK(look(&s, 1));
    fake_put(s.source, LATE, SPFX_LOAD_PENDING, (blob){0});
    if (kind == 0) put_sprite(&s, SPFX_VEC3(0, 0, 0), (spfx_sprite){ONE_METRE, .image.id = {LATE}});
    if (kind == 1) put_mesh(&s, SPFX_VEC3(0, 0, 0), (spfx_mesh){.materials = {{{LATE}}, {{LATE}}}});
    if (kind == 2) {
      spfx_entity e = spfx_spawn(s.world, NULL);
      spfx_mesh_add(s.world, e, &(spfx_mesh){.mesh.id = {LATE}});
    }
    for (int i = 0; i < 3; i++) {
      CHECK(!look(&s, 1));
      ast_update(s.assets, true);
    }
    fake_put(s.source, LATE, SPFX_LOAD_READY,
             kind == 0   ? image_blob(LATE, 4, 4, 1)
             : kind == 1 ? material_blob(LATE, 0)
                         : mesh_blob(LATE, 3));
    for (int i = 0; i < 3; i++) {
      ast_update(s.assets, true);
      look(&s, 1);
    }
    CHECK(look(&s, 1));
    stage_close(&s);
  }
  rnd_destroy(renderer);
  recording_close(&r);
}

TEST(gather_survives_a_missing_camera_and_broken_numbers) {
  stage s = stage_open(NULL, NULL);
  put_sprite(&s, SPFX_VEC3(0, 0, 0), (spfx_sprite){.size = {NAN, 1}});
  put_sprite(&s, SPFX_VEC3(0, 0, 0), (spfx_sprite){.size = {INFINITY, 1}});
  put_sprite(&s, SPFX_VEC3(0, 0, 0), (spfx_sprite){ONE_METRE, .offset = {NAN, 0}});
  look(&s, 1);
  CHECK_INT(sprites_shown(&s), 0);
  spfx_despawn(s.world, s.camera);
  look(&s, 1);
  CHECK_INT(s.list->sprites.count, 0);
  CHECK(!rnd_active_camera(s.world).id);
  stage_close(&s);
}

TEST(gather_chooses_the_most_important_camera) {
  stage s = stage_open(NULL, NULL);
  CHECK_INT(rnd_active_camera(s.world).id, s.camera.id);
  spfx_entity second = spfx_spawn(s.world, NULL);
  spfx_camera_add(s.world, second, NULL);
  CHECK_INT(rnd_active_camera(s.world).id, s.camera.id); // The first of equals.
  spfx_set_parent_at(s.world, second, (spfx_entity){0}, s.camera, true, SPFX_SITE);
  CHECK_INT(rnd_active_camera(s.world).id, second.id);
  spfx_camera_edit(s.world, s.camera)->priority = 1;
  CHECK_INT(rnd_active_camera(s.world).id, s.camera.id);
  spfx_set_active(s.world, s.camera, false);
  CHECK_INT(rnd_active_camera(s.world).id, second.id);
  stage_close(&s);
}

static float wander(uint32_t *seed) {
  *seed = *seed * 1664525u + 1013904223u;
  return (float)(*seed >> 16) / 65536.0f * 30.0f - 15.0f;
}

TEST(gather_gives_the_same_list_with_any_number_of_workers) {
  rnd_list *first = NULL;
  stage stages[3];
  plt_jobs *jobs[3];
  const int workers[] = {0, 1, 5};
  for (int i = 0; i < 3; i++) {
    jobs[i] = plt_jobs_create((spfx_allocator){0}, workers[i]);
    stages[i] = stage_open(NULL, jobs[i]);
    stage *s = &stages[i];
    uint32_t seed = 7;
    spfx_entity parent = {0};
    for (int n = 0; n < 6000; n++) {
      spfx_vec3 at = {wander(&seed), wander(&seed), wander(&seed)};
      spfx_entity e =
          n % 5 ? put_sprite(s, at,
                             (spfx_sprite){.image = {ID(n % 3 ? PICTURE : PIXEL_ART)},
                                           .mode = n % 2 ? SPFX_SPRITE_MODE_WORLD : SPFX_SPRITE_MODE_LAYER,
                                           .billboard = (spfx_sprite_billboard)(n % 3),
                                           .frame = (uint32_t)n})
                : put_mesh(s, at, (spfx_mesh){0});
      if (n % 7 == 0) parent = e;
      if (n % 7 == 3) spfx_set_parent(s->world, e, parent);
    }
    spfx_world_tick_begin(s->world);
    spfx_move(s->world, parent, SPFX_VEC3(1, 0, 0));
    spfx_world_tick_end(s->world);
    look(s, 0.3f);
    if (!first) {
      first = s->list;
      CHECK(sprites_shown(s) > 100 && sprites_shown(s) < s->list->sprites.count);
      CHECK(meshes_shown(s) > 100 && meshes_shown(s) < s->list->meshes.count);
      continue;
    }
    CHECK_INT(s->list->sprites.count, first->sprites.count);
    CHECK_INT(s->list->meshes.count, first->meshes.count);
    CHECK(!memcmp(s->list->sprites.items, first->sprites.items,
                  sizeof(rnd_sprite) * (size_t)first->sprites.count));
    CHECK(
        !memcmp(s->list->meshes.items, first->meshes.items, sizeof(rnd_mesh) * (size_t)first->meshes.count));
  }
  for (int i = 0; i < 3; i++) {
    stage_close(&stages[i]);
    plt_jobs_destroy(jobs[i]);
  }
}

TEST(gather_allocates_nothing_when_nothing_changes) {
  stage s = stage_open(NULL, NULL);
  rnd_gatherer_destroy(s.gatherer);
  rnd_list_destroy(s.list);
  s.gatherer = rnd_gatherer_create(NULL, NULL, heap_allocator(&s.heap));
  s.list = rnd_list_create(heap_allocator(&s.heap));
  for (int i = 0; i < 500; i++) {
    put_sprite(&s, SPFX_VEC3((float)(i % 20), 0, 0), (spfx_sprite){.image = {ID(PICTURE)}});
    put_mesh(&s, SPFX_VEC3((float)(i % 20), 0, 0), (spfx_mesh){0});
  }
  look(&s, 1);
  int before = s.heap.calls;
  look(&s, 0.5f);
  CHECK_INT(s.heap.calls, before);
  stage_close(&s);
  CHECK_INT(s.heap.bytes, 0);
}
