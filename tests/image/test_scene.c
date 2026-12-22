// The 3D world: depth against layers and sprites, lighting, normals, winding and materials.
#include "rig.h"

#define AMBIENT 0.3f // sRGB

static const rnd_environment dim = {.clear = {0, 0, 0, 1}, .ambient = {AMBIENT, AMBIENT, AMBIENT, 1}};
static const spfx_quat no_turn = {0, 0, 0, 1};
static const spfx_vec3 toward_camera = {0, 0, 1}; // The rig's camera looks along -Z.

static spfx_vec3 ambient_on(spfx_vec3 albedo) {
  return spfx_vec3_scale(albedo, rig_to_linear(AMBIENT));
}

// A square mesh over the pixels from (x, y), counted from the top left.
static rnd_mesh *square(rig *t, const rig_model *quad, float x, float y, float size, float z) {
  spfx_vec3 center = {x + size / 2, (float)t->height - y - size / 2, z};
  spfx_mat4 m = rig_trs(center, no_turn, SPFX_VEC3(size / 2, size / 2, size / 2));
  return rig_mesh(t, quad, &m);
}

static rnd_sprite *world_sprite(rig *t, gfx_texture image, float x, float y, float size, float z) {
  rnd_sprite *s = rig_sprite(t, image, x, y, size, size);
  s->mode = RND_WORLD;
  s->gpu.position[2] = z;
  return s;
}

IMAGE_TEST(every_value_survives_the_scene) {
  uint8_t pixels[256 * 4];
  for (int i = 0; i < 256; i++)
    memcpy(pixels + i * 4, (uint8_t[4]){(uint8_t)i, (uint8_t)(255 - i), (uint8_t)(i * 7), 255}, 4);
  rig_reset(t, 16, 16, &dim);
  world_sprite(t, rig_image(t, 16, 16, pixels), 0, 0, 16, 0);
  t->exact = true;
  rig_draw(t);
  int wrong = 0;
  for (int i = 0; i < 256; i++) wrong += memcmp(rig_pixel(t, i % 16, i / 16), pixels + i * 4, 4) != 0;
  CHECK_INT(wrong, 0);
}

IMAGE_TEST(the_scene_lies_between_the_layers) {
  gfx_texture red = rig_solid(t, 0xff0000), blue = rig_solid(t, 0x0000ff);
  rig_model quad = rig_quad(t);
  rnd_environment environment = {.clear = SPFX_RGB(0x102030), .ambient = {1, 1, 1, 1}};
  rig_reset(t, 32, 32, &environment);
  rig_sprite(t, red, 0, 8, 32, 16)->layer = -1;
  square(t, &quad, 8, 0, 16, 0); // White under full ambient light.
  rig_sprite(t, blue, 12, 0, 8, 32)->layer = 0;
  rig_draw(t);
  CHECK_PIXEL(2, 2, 16, 32, 48, 0);      // Background.
  CHECK_PIXEL(2, 12, 255, 0, 0, 0);      // The layer behind.
  CHECK_PIXEL(10, 4, 255, 255, 255, 0);  // The mesh over the background,
  CHECK_PIXEL(10, 12, 255, 255, 255, 0); // and over the layer behind.
  CHECK_PIXEL(14, 12, 0, 0, 255, 0);     // The layer in front of both.
  CHECK_PIXEL(14, 28, 0, 0, 255, 0);
  CHECK_PIXEL(28, 28, 16, 32, 48, 0);
}

IMAGE_TEST(world_sprites_and_meshes_hide_each_other) {
  gfx_texture red = rig_solid(t, 0xff0000);
  rig_model quad = rig_quad(t);
  rnd_environment environment = {.clear = {0, 0, 0, 1}, .ambient = {1, 1, 1, 1}};
  rig_reset(t, 48, 16, &environment);
  square(t, &quad, 0, 0, 16, 0);
  world_sprite(t, red, 0, 0, 16, 5); // In front.
  square(t, &quad, 16, 0, 16, 0);
  world_sprite(t, red, 16, 0, 16, -5); // Behind.
  // Listed first but nearer: depth decides, not the order.
  world_sprite(t, red, 32, 0, 16, 5);
  world_sprite(t, rig_solid(t, 0x00ff00), 32, 0, 16, 1);
  rig_draw(t);
  CHECK_PIXEL(8, 8, 255, 0, 0, 0);
  CHECK_PIXEL(24, 8, 255, 255, 255, 0);
  CHECK_PIXEL(40, 8, 255, 0, 0, 0);
}

IMAGE_TEST(world_sprites_are_cut_out_at_half_alpha) {
  const uint8_t pixels[4 * 4] = {255, 0, 0, 255, 255, 0, 0, 127, 255, 0, 0, 129, 255, 0, 0, 0};
  gfx_texture image = rig_image(t, 4, 1, pixels);
  rnd_environment environment = {.clear = SPFX_RGB(0x0000ff)};
  rig_reset(t, 32, 8, &environment);
  rnd_sprite *s = world_sprite(t, image, 0, 0, 32, 0);
  s->gpu.flags |= RND_SPRITE_SHARP;
  rig_draw(t);
  CHECK_PIXEL(4, 4, 255, 0, 0, 0);
  CHECK_PIXEL(12, 4, 0, 0, 255, 0);
  CHECK_PIXEL(20, 4, 255, 0, 0, 0); // Kept texels are opaque.
  CHECK_PIXEL(28, 4, 0, 0, 255, 0);
}

IMAGE_TEST(suns_and_ambient_follow_the_formula) {
  rnd_material_desc descs[3] = {{.base_color = {0.8f, 0.5f, 0.2f, 1}, .roughness = 0.5f},
                                {.base_color = {0.9f, 0.7f, 0.3f, 1}, .roughness = 0.4f, .metallic = 1},
                                {.base_color = {0.5f, 0.5f, 0.5f, 1}, .emissive = {0.1f, 0.4f, 0.2f, 1}}};
  spfx_vec3 radiance = {0.7f, 0.6f, 0.5f}, back = {0.1f, 0.1f, 0.3f};
  spfx_vec3 direction = {0.3f, -0.4f, -0.8f}, second = {-0.5f, 0.1f, -0.6f};
  rig_model quad = rig_quad(t);
  rnd_material materials[3];
  rig_reset(t, 48, 16, &dim);
  for (int i = 0; i < 3; i++) {
    materials[i] = rnd_material_create(t->renderer, &descs[i]);
    square(t, &quad, (float)i * 16, 0, 16, 0)->material = materials[i];
  }
  rig_light(t, (rnd_light){.kind = RND_LIGHT_SUN, .color = radiance, .direction = direction});
  rig_light(t, (rnd_light){.kind = RND_LIGHT_SUN, .color = back, .direction = second});
  // Exactly along the view, from behind the surface: adds nothing and mustn't turn it black.
  rig_light(t, (rnd_light){.kind = RND_LIGHT_SUN, .color = {9, 9, 9}, .direction = {0, 0, 1}});
  rig_draw(t);
  for (int i = 0; i < 3; i++) {
    const rnd_material_desc *d = &descs[i];
    rig_surface s = {.albedo = {rig_to_linear(d->base_color.r), rig_to_linear(d->base_color.g),
                                rig_to_linear(d->base_color.b)},
                     .normal = toward_camera,
                     .roughness = d->roughness > 0 ? d->roughness : 0.8f,
                     .metallic = d->metallic};
    spfx_vec3 light = ambient_on(s.albedo);
    light = spfx_vec3_add(light, SPFX_VEC3(rig_to_linear(d->emissive.r), rig_to_linear(d->emissive.g),
                                           rig_to_linear(d->emissive.b)));
    spfx_vec3 to_light = spfx_vec3_normalize(spfx_vec3_scale(direction, -1));
    light = spfx_vec3_add(light, rig_shade(&s, toward_camera, to_light, radiance));
    to_light = spfx_vec3_normalize(spfx_vec3_scale(second, -1));
    light = spfx_vec3_add(light, rig_shade(&s, toward_camera, to_light, back));
    CHECK_LINEAR(i * 16 + 8, 8, light, 1);
    rnd_material_destroy(t->renderer, materials[i]);
  }
}

IMAGE_TEST(point_and_spot_lights_follow_the_formula) {
  rig_model quad = rig_quad(t);
  rig_reset(t, 96, 96, &dim);
  square(t, &quad, 0, 0, 96, 0);
  rnd_light lights[2] = {
      {.kind = RND_LIGHT_POINT, .position = {30, 60, 12}, .range = 40, .color = {0.8f, 0.4f, 0.2f}},
      {.kind = RND_LIGHT_SPOT,
       .position = {60, 30, 30},
       .range = 60,
       .color = {0.2f, 0.5f, 0.9f},
       .direction = {0.2f, 0, -1},
       .cos_inner = cosf(15 * SPFX_DEG_TO_RAD),
       .cos_outer = cosf(30 * SPFX_DEG_TO_RAD)}};
  rig_light(t, lights[0]);
  rig_light(t, lights[1]);
  rig_draw(t);
  for (int y = 4; y < 96; y += 8)
    for (int x = 4; x < 96; x += 8) {
      rig_surface s = {.albedo = {1, 1, 1},
                       .position = {(float)x + 0.5f, 96 - (float)y - 0.5f, 0},
                       .normal = toward_camera,
                       .roughness = 0.8f};
      spfx_vec3 light = ambient_on(s.albedo);
      for (int i = 0; i < 2; i++)
        light = spfx_vec3_add(light, rig_shade_light(&s, toward_camera, &lights[i]));
      CHECK_LINEAR(x, y, light, 1.5f);
    }
}

// Many lights over a floor seen at a slant: the clusters must hold every light the formula counts.
IMAGE_TEST(clusters_lose_no_light_in_perspective) {
  enum { SIZE = 160, LIGHTS = 200 };
  rig_model quad = rig_quad(t);
  spfx_quat tilt = spfx_quat_from_axis(SPFX_VEC3(1, 0, 0), -20);
  rnd_camera camera = {.world_from_camera = rig_trs(SPFX_VEC3(0, 6, 20), tilt, SPFX_VEC3(1, 1, 1)),
                       .fov_y_degrees = 70,
                       .near_plane = 0.1f,
                       .far_plane = 200};
  rig_reset(t, SIZE, SIZE, NULL);
  rnd_list_reset(t->list, &camera, &dim);
  spfx_mat4 floor_at =
      rig_trs(SPFX_VEC3(0, 0, -20), spfx_quat_from_axis(SPFX_VEC3(1, 0, 0), -90), SPFX_VEC3(60, 60, 1));
  rig_mesh(t, &quad, &floor_at);
  rnd_light lights[LIGHTS];
  for (int i = 0; i < LIGHTS; i++) {
    uint64_t random = bas_hash_u64((uint64_t)i + 99);
    lights[i] =
        (rnd_light){.kind = RND_LIGHT_POINT,
                    .position = {(float)(random & 1023) / 1023 * 80 - 40, 0.5f + (float)(random >> 40 & 3),
                                 (float)(random >> 10 & 1023) / 1023 * 80 - 62},
                    .range = 4 + (float)(random >> 20 & 3),
                    .color = {(float)(random >> 24 & 7) / 14, (float)(random >> 27 & 7) / 14, 0.2f}};
    rig_light(t, lights[i]);
  }
  rig_draw(t);

  rnd_matrices m;
  rnd_camera_build(&camera, SIZE, SIZE, &m);
  int checked = 0;
  for (int y = 2; y < SIZE; y += 6)
    for (int x = 2; x < SIZE; x += 6) {
      spfx_vec3 origin, direction;
      rnd_camera_ray(&m, SIZE, SIZE, SPFX_VEC2((float)x + 0.5f, (float)y + 0.5f), &origin, &direction);
      if (direction.y > -0.05f) continue;
      rig_surface s = {.albedo = {1, 1, 1}, .normal = {0, 1, 0}, .roughness = 0.8f};
      s.position = spfx_vec3_add(origin, spfx_vec3_scale(direction, -origin.y / direction.y));
      if (fabsf(s.position.x) > 59 || s.position.z < -79) continue;
      spfx_vec3 light = ambient_on(s.albedo), to_eye = spfx_vec3_scale(direction, -1);
      for (int i = 0; i < LIGHTS; i++) light = spfx_vec3_add(light, rig_shade_light(&s, to_eye, &lights[i]));
      CHECK_LINEAR(x, y, light, 2);
      checked++;
    }
  CHECK(checked > 200);
  CHECK_INT(rnd_stats(t->renderer).lights_dropped, 0);
}

IMAGE_TEST(too_many_lights_are_counted_and_reported_once) {
  rig_model quad = rig_quad(t);
  rig_reset(t, 32, 32, &dim);
  square(t, &quad, 0, 0, 32, 0);
  // The renderer reports this once in its life, so only this test may drop lights.
  for (int i = 0; i < 300; i++)
    rig_light(t,
              (rnd_light){.kind = RND_LIGHT_POINT, .position = {16, 16, 5}, .range = 9, .color = {0, 0, 0}});
  for (int i = 0; i < 6; i++)
    rig_light(t, (rnd_light){.kind = RND_LIGHT_SUN, .color = {0, 0, 0}, .direction = {0, 0, -1}});
  t->expected = 1;
  rig_draw(t);
  CHECK_STR(t->code, "render.too-many-lights");
  spfx_render_stats stats = rnd_stats(t->renderer);
  CHECK_INT(stats.lights, 256 + 4);
  CHECK_INT(stats.lights_dropped, 44 + 2 + (256 - 32)); // Too many in the view, suns, too many in a cell.
  rig_draw(t);
  CHECK_LINEAR(16, 16, ambient_on(SPFX_VEC3(1, 1, 1)), 1);
}

IMAGE_TEST(senseless_lights_and_meshes_are_left_out) {
  rig_model quad = rig_quad(t);
  rig_reset(t, 16, 16, &dim);
  square(t, &quad, 0, 0, 16, 0);
  square(t, &quad, 0, 0, 16, 9)->gpu.model[5] = NAN;
  rnd_list_meshes(t->list, 2); // Reserved but never filled.
  spfx_vec3 bright = {5, 5, 5};
  rig_light(t, (rnd_light){.kind = RND_LIGHT_POINT, .position = {8, NAN, 5}, .color = bright});
  rig_light(t, (rnd_light){.kind = RND_LIGHT_POINT, .position = {8, 8, 5}, .range = -4, .color = bright});
  rig_light(t,
            (rnd_light){.kind = RND_LIGHT_POINT, .position = {8, 8, 5}, .range = INFINITY, .color = bright});
  rig_light(t, (rnd_light){.kind = RND_LIGHT_SPOT, .position = {8, 8, 5}, .range = 40, .color = bright});
  rig_light(t, (rnd_light){.kind = RND_LIGHT_SUN, .color = bright});
  rig_light(t, (rnd_light){.kind = 99, .position = {8, 8, 5}, .range = 40, .color = bright});
  rig_draw(t);
  CHECK_LINEAR(8, 8, ambient_on(SPFX_VEC3(1, 1, 1)), 1);
  CHECK_INT(rnd_stats(t->renderer).meshes, 1);
}

// ---- Normals and winding ----

static const spfx_vec3 sun_way = {0.2f, -0.7f, -0.6f};

static spfx_vec3 sunlit(spfx_vec3 normal) {
  rig_surface s = {.albedo = {1, 1, 1}, .normal = normal, .roughness = 0.8f};
  spfx_vec3 to_light = spfx_vec3_normalize(spfx_vec3_scale(sun_way, -1));
  return spfx_vec3_add(ambient_on(s.albedo),
                       rig_shade(&s, toward_camera, to_light, SPFX_VEC3(0.6f, 0.6f, 0.6f)));
}

static void add_sun(rig *t) {
  rig_light(t, (rnd_light){.kind = RND_LIGHT_SUN, .color = {0.6f, 0.6f, 0.6f}, .direction = sun_way});
}

// A square leaning back by 45 degrees: from (-1, -1, 1) at the bottom to (1, 1, -1) at the top.
static rig_model leaning(rig *t) {
  const int8_t n = 90; // 0.7071 of 127
  const spfx_mesh_vertex vertices[4] = {{{-1, -1, 1}, {0, n, n, 0}, {0, 1}},
                                        {{1, -1, 1}, {0, n, n, 0}, {1, 1}},
                                        {{1, 1, -1}, {0, n, n, 0}, {1, 0}},
                                        {{-1, 1, -1}, {0, n, n, 0}, {0, 0}}};
  const uint16_t indices[6] = {0, 1, 2, 0, 2, 3};
  return rig_model_make(t, vertices, 4, indices, 6);
}

IMAGE_TEST(normals_stay_upright_under_uneven_scale) {
  const spfx_vec3 scales[4] = {{8, 8, 8}, {8, 8, 24}, {8, 8, 2}, {8, 8, 0.0f}};
  rig_model model = leaning(t);
  rig_reset(t, 64, 16, &dim);
  for (int i = 0; i < 4; i++) {
    spfx_mat4 m = rig_trs(SPFX_VEC3((float)i * 16 + 8, 8, 0), no_turn, scales[i]);
    rig_mesh(t, &model, &m);
  }
  add_sun(t);
  rig_draw(t);
  for (int i = 0; i < 4; i++) {
    // The square's edges after scaling are (1, 0, 0) and (0, y, -z).
    spfx_vec3 normal = spfx_vec3_normalize(SPFX_VEC3(0, scales[i].z, scales[i].y));
    CHECK_LINEAR(i * 16 + 8, 8, sunlit(normal), 1.5f);
  }
}

IMAGE_TEST(mirrored_meshes_keep_their_front_and_their_light) {
  rig_model model = leaning(t);
  const spfx_vec3 scales[3] = {{-8, 8, 8}, {8, -8, 8}, {-8, -8, 8}};
  rig_reset(t, 48, 16, &dim);
  for (int i = 0; i < 3; i++) {
    spfx_mat4 m = rig_trs(SPFX_VEC3((float)i * 16 + 8, 8, 0), no_turn, scales[i]);
    rig_mesh(t, &model, &m);
  }
  add_sun(t);
  rig_draw(t);
  const float s = 0.70710678f;
  CHECK_LINEAR(8, 8, sunlit(SPFX_VEC3(0, s, s)), 1.5f);
  CHECK_LINEAR(24, 8, sunlit(SPFX_VEC3(0, -s, s)), 1.5f);
  CHECK_LINEAR(40, 8, sunlit(SPFX_VEC3(0, -s, s)), 1.5f);
}

IMAGE_TEST(back_faces_show_only_when_double_sided) {
  rig_model quad = rig_quad(t);
  rnd_material both = rnd_material_create(t->renderer, &(rnd_material_desc){.double_sided = true});
  spfx_quat turned = spfx_quat_from_axis(SPFX_VEC3(0, 1, 0), 180);
  rig_reset(t, 64, 16, &dim);
  for (int i = 0; i < 4; i++) { // Single-sided, the same mirrored, double-sided, the same mirrored.
    spfx_mat4 m = rig_trs(SPFX_VEC3((float)i * 16 + 8, 8, 0), turned, SPFX_VEC3(i % 2 ? -8.0f : 8.0f, 8, 8));
    rnd_mesh *mesh = rig_mesh(t, &quad, &m);
    if (i >= 2) mesh->material = both;
  }
  add_sun(t);
  rig_draw(t);
  CHECK_PIXEL(8, 8, 0, 0, 0, 0);
  CHECK_PIXEL(24, 8, 0, 0, 0, 0);
  CHECK_LINEAR(40, 8, sunlit(toward_camera), 1.5f); // Lit on the side that is seen.
  CHECK_LINEAR(56, 8, sunlit(toward_camera), 1.5f);
  rnd_material_destroy(t->renderer, both);
}

IMAGE_TEST(world_sprites_are_lit_like_meshes) {
  rig_reset(t, 32, 16, &dim);
  world_sprite(t, (gfx_texture){0}, 0, 0, 16, 0)->gpu.flags = 0;
  rnd_sprite *s = world_sprite(t, (gfx_texture){0}, 16, 0, 16, 0); // Seen from behind.
  s->gpu.flags = 0;
  s->gpu.axis_x[0] = -8;
  add_sun(t);
  rig_draw(t);
  CHECK_LINEAR(8, 8, sunlit(toward_camera), 1.5f);
  CHECK_LINEAR(24, 8, sunlit(toward_camera), 1.5f);
}

// ---- Materials and batches ----

IMAGE_TEST(textures_lie_the_right_way_up) {
  const uint8_t pixels[4 * 4] = {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255};
  rnd_material_desc desc = {.albedo = rig_image(t, 2, 2, pixels)};
  rnd_material material = rnd_material_create(t->renderer, &desc);
  rig_model quad = rig_quad(t);
  rnd_environment environment = {.clear = {0, 0, 0, 1}, .ambient = {1, 1, 1, 1}};
  rig_reset(t, 32, 16, &environment);
  square(t, &quad, 0, 0, 16, 0)->material = material;
  rnd_mesh *tinted = square(t, &quad, 16, 0, 16, 0);
  tinted->material = material;
  memcpy(tinted->gpu.color, (uint8_t[4]){255, 0, 255, 255}, 4);
  rig_draw(t);
  CHECK_PIXEL(4, 4, 255, 0, 0, 0);
  CHECK_PIXEL(12, 4, 0, 255, 0, 0);
  CHECK_PIXEL(4, 12, 0, 0, 255, 0);
  CHECK_PIXEL(12, 12, 255, 255, 255, 0);
  CHECK_PIXEL(28, 4, 0, 0, 0, 0);
  CHECK_PIXEL(28, 12, 255, 0, 255, 0);
  CHECK_INT(rnd_stats(t->renderer).draws, 2); // Both meshes in one draw, then the composite.
  rnd_material_destroy(t->renderer, material);
}

IMAGE_TEST(cut_out_meshes_leave_holes) {
  // Alpha 255, 127, 129 and 0 from left to right, with a colour under the holes too.
  const uint8_t pixels[4 * 4] = {255, 0, 0, 255, 255, 0, 0, 127, 255, 0, 0, 129, 255, 0, 0, 0};
  rnd_material_desc desc = {.albedo = rig_image(t, 4, 1, pixels)};
  rnd_material solid = rnd_material_create(t->renderer, &desc);
  desc.cutout = true;
  rnd_material holes = rnd_material_create(t->renderer, &desc);
  desc.base_color = (spfx_color){1, 1, 1, 0.9f}; // Takes 129 below a half.
  rnd_material thinner = rnd_material_create(t->renderer, &desc);
  desc.base_color = (spfx_color){0};
  desc.double_sided = true;
  rnd_material both = rnd_material_create(t->renderer, &desc);
  rnd_environment environment = {.clear = {0, 0, 0, 1}, .ambient = {1, 1, 1, 1}};
  rig_model quad = rig_quad(t);
  rig_reset(t, 128, 32, &environment);
  // Cut-out meshes are listed first and lie in front, so a hole that wrote depth would hide the green behind
  // it.
  const rnd_material materials[4] = {solid, holes, thinner, both};
  for (int i = 0; i < 4; i++) square(t, &quad, (float)i * 32, 0, 32, 5)->material = materials[i];
  // The last one is seen from behind, where the image runs from right to left.
  t->list->meshes.items[3].gpu.model[0] = -16;
  t->list->meshes.items[3].gpu.model[10] = -16;
  for (int i = 0; i < 4; i++)
    memcpy(square(t, &quad, (float)i * 32, 0, 32, 0)->gpu.color, (uint8_t[4]){0, 255, 0, 255}, 4);
  rig_draw(t);
  const char *shown[4] = {"rrrr", "rgrg", "rggg", "grgr"};
  for (int i = 0; i < 4; i++)
    for (int texel = 0; texel < 4; texel++) {
      bool red = shown[i][texel] == 'r';
      CHECK_PIXEL(i * 32 + texel * 8 + 4, 16, red ? 255 : 0, red ? 0 : 255, 0, 0);
    }
  for (int i = 0; i < 4; i++) rnd_material_destroy(t->renderer, materials[i]);
}

IMAGE_TEST(equal_meshes_are_one_draw) {
  rig_model quad = rig_quad(t), other = rig_quad(t);
  rnd_material red = rnd_material_create(t->renderer, &(rnd_material_desc){.base_color = {1, 0, 0, 1}});
  rnd_environment environment = {.clear = {0, 0, 0, 1}, .ambient = {1, 1, 1, 1}};
  rig_reset(t, 80, 80, &environment);
  for (int i = 0; i < 100; i++) {
    rnd_mesh *m = square(t, &quad, (float)(i % 10) * 8, (float)(i / 10) * 8, 8, 0);
    if (i % 2) m->material = red;
    if (i == 37) m->vertices.buffer = other.vertices;
  }
  rig_draw(t);
  for (int i = 0; i < 100; i++) {
    float rest = i % 2 ? 0.0f : 255.0f;
    CHECK_PIXEL(i % 10 * 8 + 4, i / 10 * 8 + 4, 255, rest, rest, 0);
  }
  CHECK_INT(rnd_stats(t->renderer).draws, 4); // White, red, red of the other mesh, composite.
  CHECK_INT(rnd_stats(t->renderer).meshes, 100);
  rnd_material_destroy(t->renderer, red);
}

IMAGE_TEST(dead_materials_are_white_and_reported_once) {
  rnd_material_desc desc = {.base_color = {1, 0, 0, 1}};
  rnd_material old = rnd_material_create(t->renderer, &desc);
  rnd_material_destroy(t->renderer, old);
  desc.base_color = (spfx_color){0, 1, 0, 1};
  rnd_material fresh = rnd_material_create(t->renderer, &desc); // Takes the slot over.
  CHECK(fresh.id != old.id);
  rig_model quad = rig_quad(t);
  rnd_environment environment = {.clear = {0, 0, 0, 1}, .ambient = {1, 1, 1, 1}};
  rig_reset(t, 32, 16, &environment);
  square(t, &quad, 0, 0, 16, 0)->material = old;
  square(t, &quad, 16, 0, 16, 0)->material = fresh;
  t->expected = 1;
  rig_draw(t);
  CHECK_STR(t->code, "render.dead-material");
  CHECK_PIXEL(8, 8, 255, 255, 255, 0);
  CHECK_PIXEL(24, 8, 0, 255, 0, 0);
  CHECK(!rnd_material_update(t->renderer, old, &desc));
  desc.base_color = (spfx_color){0, 0, 1, 1};
  CHECK(rnd_material_update(t->renderer, fresh, &desc));
  rig_draw(t);
  CHECK_PIXEL(24, 8, 0, 0, 255, 0);
  rnd_material_destroy(t->renderer, fresh);
}
