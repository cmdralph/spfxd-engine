// How data reaches the graphics card and comes back: uniforms, attributes, textures, streams and readback.
// gpu_backends.h explains which backends run.
#include "gpu/scene.h"
#include "image_compare.h"

#include "gen/test_shaders.h"

#define WHITE ((rgba){255, 255, 255, 255})

static void begin(gfx_device *gfx, gfx_texture color, gfx_load load) {
  gfx_pass_begin(
      gfx, &(gfx_pass_desc){.color = color, .color_load = load, .clear_color = {0, 0, 0, 1}, .name = "data"});
}

typedef struct uniform_block {
  float transform[16]; // Column-major.
  float value[4];
} uniform_block;

// Puts the unit square, +Y down, onto one of the four quarters of the target.
static uniform_block quarter(int x, int y, float value) {
  return (uniform_block){{1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 1, 0, (float)(x - 1), (float)(1 - y), 0.5f, 1},
                         {value, 0, 0, 1}};
}

TEST(uniforms_reach_both_stages_and_stay) {
  static const float corners[4][2] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}};
  static const uint16_t order[6] = {0, 1, 2, 0, 2, 3};
  for (gpu_test g = {0}; gpu_next(&g);) {
    scene s;
    scene_open(&s, &g);
    gfx_texture target = scene_target(&s, SIZE, SIZE, GFX_RGBA8);
    gfx_pipeline_desc desc = {.shader =
                                  gpu_shader(&g, "uniforms", spfx_shader_uniforms, spfx_shader_uniforms_size),
                              .attributes = {{GFX_FLOAT2, 0, 0}},
                              .stride = {8},
                              .color_format = GFX_RGBA8,
                              .name = "uniforms"};
    gfx_pipeline pipeline = gfx_pipeline_create(g.gfx, &desc);
    gfx_buffer vertices = gfx_buffer_create(g.gfx, &(gfx_buffer_desc){.bytes = sizeof corners});
    gfx_buffer indices = gfx_buffer_create(g.gfx, &(gfx_buffer_desc){.bytes = sizeof order, .index = true});
    CHECK(gfx_buffer_write(g.gfx, vertices, 0, corners, sizeof corners));
    CHECK(gfx_buffer_write(g.gfx, indices, 0, order, sizeof order));
    float large[256][4] = {{0}};
    large[255][0] = large[255][1] = large[255][3] = 1;
    CHECK(gfx_frame_begin(g.gfx));
    gfx_set_uniforms(g.gfx, 1, (float[4]){0, 1, 0, 1}, 16); // Before any pass.
    gfx_set_uniforms(g.gfx, 3, large, sizeof large);
    for (int pass = 0; pass < 2; pass++) {
      begin(g.gfx, target, pass ? GFX_LOAD_KEEP : GFX_LOAD_CLEAR);
      gfx_set_pipeline(g.gfx, pipeline);
      gfx_set_vertices(g.gfx, 0, (gfx_slice){vertices, 0});
      gfx_set_indices(g.gfx, (gfx_slice){indices, 0}, false);
      for (int x = 0; x < 2; x++) {
        // Each change must reach the draws after it only, and the other slots must stay.
        uniform_block first = quarter(x, pass, x || pass ? 1 : 0.2f);
        gfx_set_uniforms(g.gfx, 0, &first, sizeof first);
        if (pass == 0) gfx_set_uniforms(g.gfx, 2, (float[4]){0, 0, x ? 1 : 0.4f, 1}, 16);
        if (pass == 1 && x == 1) {
          large[255][2] = 1;
          gfx_set_uniforms(g.gfx, 3, large, sizeof large);
        }
        gfx_draw(g.gfx, 0, 6, 1);
      }
      gfx_pass_end(g.gfx);
    }
    uint8_t *pixels = scene_finish(&s, target);
    CHECK_IMAGE("gpu-uniforms", pixels, (int)SIZE, (int)SIZE, 0, 0);
    free(pixels);
  }
}

typedef struct layer_instance {
  float x, y;
  uint16_t layer[2];
} layer_instance;

TEST(array_layers_and_regions) {
  for (gpu_test g = {0}; gpu_next(&g);) {
    scene s;
    scene_open(&s, &g);
    gfx_texture target = scene_target(&s, SIZE, SIZE, GFX_RGBA8);
    gfx_texture_desc array = {.width = 4, .height = 4, .layers = 3, .format = GFX_RGBA8, .name = "three"};
    gfx_texture three = gfx_texture_create(g.gfx, &array);
    array.layers = 1;
    gfx_texture one = gfx_texture_create(g.gfx, &array);
    rgba pixels[16];
    for (uint8_t layer = 0; layer < 4; layer++) {
      for (uint8_t i = 0; i < 16; i++)
        pixels[i] = (rgba){(uint8_t)(40 * layer + 10), (uint8_t)(i % 4 * 50), (uint8_t)(i / 4 * 50), 255};
      gfx_texture to = layer < 3 ? three : one;
      CHECK(gfx_texture_write(g.gfx, to, &(gfx_region){.layer = layer % 3}, pixels, sizeof pixels));
    }
    // A piece at the edge of the second layer.
    rgba piece[6];
    for (uint8_t i = 0; i < 6; i++) piece[i] = (rgba){255, (uint8_t)(i * 40), 255, 255};
    gfx_region region = {.x = 1, .y = 2, .width = 3, .height = 2, .layer = 1};
    CHECK(gfx_texture_write(g.gfx, three, &region, piece, sizeof piece));
    gfx_pipeline_desc desc = {.shader = gpu_shader(&g, "layers", spfx_shader_layers, spfx_shader_layers_size),
                              .attributes = {[0] = {GFX_FLOAT4, 0, offsetof(vertex, x)},
                                             [1] = {GFX_FLOAT2, 0, offsetof(vertex, u)},
                                             [3] = {GFX_FLOAT2, 1, offsetof(layer_instance, x)},
                                             [4] = {GFX_USHORT2, 1, offsetof(layer_instance, layer)}},
                              .stride = {sizeof(vertex), sizeof(layer_instance)},
                              .color_format = GFX_RGBA8,
                              .name = "layers"};
    gfx_pipeline pipeline = gfx_pipeline_create(g.gfx, &desc);
    scene_rect(&s, 0, 0, 16, 16, 0.5f, WHITE);
    // Three layers side by side, then the texture with one layer, then an unset one below.
    static const layer_instance places[5] = {
        {0, 0, {0}}, {0.5f, 0, {1}}, {1, 0, {2}}, {1.5f, 0, {0}}, {0, -0.5f, {0}}};
    CHECK(gfx_frame_begin(g.gfx));
    scene_stream(&s);
    gfx_slice slice;
    void *instances = gfx_stream(g.gfx, false, sizeof places, &slice);
    CHECK(instances != NULL);
    if (instances) memcpy(instances, places, sizeof places);
    for (int pass = 0; pass < 2; pass++) {
      begin(g.gfx, target, pass ? GFX_LOAD_KEEP : GFX_LOAD_CLEAR);
      gfx_set_pipeline(g.gfx, pipeline);
      gfx_set_vertices(g.gfx, 0, s.vertex_slice);
      gfx_set_indices(g.gfx, s.index_slice, false);
      if (pass == 0) {
        gfx_set_texture(g.gfx, GFX_FRAGMENT, 0, three, (gfx_sampler){0});
        gfx_set_vertices(g.gfx, 1, slice);
        gfx_draw(g.gfx, 0, 6, 3);
        gfx_set_texture(g.gfx, GFX_FRAGMENT, 0, one, (gfx_sampler){0});
        slice.offset += 3 * sizeof(layer_instance);
      }
      gfx_set_vertices(g.gfx, 1, slice);
      gfx_draw(g.gfx, 0, 6, 1);
      slice.offset += sizeof(layer_instance);
      gfx_pass_end(g.gfx);
    }
    uint8_t *drawn = scene_finish(&s, target);
    CHECK_IMAGE("gpu-layers", drawn, (int)SIZE, (int)SIZE, 0, 0);
    free(drawn);
  }
}

typedef struct number_instance {
  uint32_t which;
  uint16_t pair[2];
  uint16_t four[4];
  uint8_t bytes[4];
  int8_t signed_bytes[4];
  float three[3];
  uint32_t whole;
} number_instance;

TEST(attributes_of_every_format_and_texel_fetch) {
  static const float corners[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
  static const uint32_t order[6] = {0, 1, 2, 0, 2, 3};
  float numbers[2][4][4]; // Too large for anything but 32-bit floats.
  for (int y = 0; y < 2; y++)
    for (int x = 0; x < 4; x++)
      for (int c = 0; c < 4; c++) numbers[y][x][c] = (float)(x * 50 + y * 20 + c) * 1000000.0f / 255.0f;
  for (gpu_test g = {0}; gpu_next(&g);) {
    scene s;
    scene_open(&s, &g);
    gfx_texture target = scene_target(&s, SIZE, 8, GFX_RGBA8);
    gfx_texture data = scene_image(&s, 4, 2, GFX_RGBA32F, numbers, sizeof numbers);
    gfx_pipeline_desc desc = {.shader =
                                  gpu_shader(&g, "numbers", spfx_shader_numbers, spfx_shader_numbers_size),
                              .attributes = {{GFX_FLOAT2, 0, 0},
                                             {GFX_UINT, 1, offsetof(number_instance, which)},
                                             {GFX_USHORT2, 1, offsetof(number_instance, pair)},
                                             {GFX_USHORT4, 1, offsetof(number_instance, four)},
                                             {GFX_UBYTE4_NORM, 1, offsetof(number_instance, bytes)},
                                             {GFX_BYTE4_NORM, 1, offsetof(number_instance, signed_bytes)},
                                             {GFX_FLOAT3, 1, offsetof(number_instance, three)},
                                             {GFX_UINT, 1, offsetof(number_instance, whole)}},
                              .stride = {8, sizeof(number_instance)},
                              .color_format = GFX_RGBA8,
                              .name = "numbers"};
    gfx_pipeline pipeline = gfx_pipeline_create(g.gfx, &desc);
    CHECK(gfx_frame_begin(g.gfx));
    // Slices that start in the middle, 32-bit indices and a first index: everything has an offset.
    gfx_slice v, n, i;
    char *vertices = gfx_stream(g.gfx, false, 64 + sizeof corners, &v);
    number_instance *instances = gfx_stream(g.gfx, false, 9 * sizeof(number_instance), &n);
    uint32_t *indices = gfx_stream(g.gfx, true, 13 * sizeof(uint32_t), &i);
    CHECK(vertices && instances && indices);
    if (!vertices || !instances || !indices) continue;
    memset(vertices, 0xFF, 64);
    memcpy(vertices + 64, corners, sizeof corners);
    memset(instances, 0xFF, sizeof(number_instance));
    for (uint32_t which = 0; which < 8; which++)
      instances[which + 1] = (number_instance){.which = which,
                                               .pair = {65535, 200},
                                               .four = {1, 20, 130, 240},
                                               .bytes = {5, 60, 170, 250},
                                               .signed_bytes = {-127, 0, 127, 127},
                                               .three = {0.2f, 0.4f, 0.6f},
                                               .whole = 0xFA8C1E03u};
    for (int k = 0; k < 13; k++) indices[k] = k < 7 ? 0 : order[k - 7];
    v.offset += 64;
    n.offset += sizeof(number_instance);
    i.offset += 4;
    begin(g.gfx, target, GFX_LOAD_CLEAR);
    gfx_set_pipeline(g.gfx, pipeline);
    gfx_set_vertices(g.gfx, 0, v);
    gfx_set_vertices(g.gfx, 1, n);
    gfx_set_indices(g.gfx, i, true);
    gfx_set_texture(g.gfx, GFX_VERTEX, 0, data, (gfx_sampler){0});
    gfx_set_texture(g.gfx, GFX_FRAGMENT, 0, data, (gfx_sampler){0});
    gfx_draw(g.gfx, 6, 6, 8);
    gfx_pass_end(g.gfx);
    uint8_t *p = scene_finish(&s, target);
    CHECK_PIXEL(&g, p, SIZE, 4, 4, {255, 200, 0, 255});
    CHECK_PIXEL(&g, p, SIZE, 12, 4, {1, 20, 130, 240});
    CHECK_PIXEL(&g, p, SIZE, 20, 4, {5, 60, 170, 250});
    CHECK_PIXEL(&g, p, SIZE, 28, 4, {255, 0, 255, 255});
    CHECK_PIXEL(&g, p, SIZE, 36, 4, {51, 102, 153, 255});
    CHECK_PIXEL(&g, p, SIZE, 44, 4, {0x03, 0x1E, 0x8C, 0xFA});
    CHECK_PIXEL(&g, p, SIZE, 52, 4, {120, 121, 122, 123});
    for (uint32_t y = 0; y < 2; y++)
      for (uint32_t x = 0; x < 4; x++) {
        uint8_t c = (uint8_t)(x * 50 + y * 20);
        CHECK_PIXEL(&g, p, SIZE, 56 + x, y, {c, (uint8_t)(c + 1), (uint8_t)(c + 2), (uint8_t)(c + 3)});
      }
    free(p);
  }
}

TEST(uploads_with_any_row_length_come_back) {
  uint8_t picture[37 * 5 * 4], mask[5 * 3]; // Rows that no driver would align to by itself.
  for (size_t i = 0; i < sizeof picture; i++) picture[i] = (uint8_t)(i * 7 + i / 148);
  for (int i = 0; i < 15; i++) mask[i] = (uint8_t)(i * 16 + 3);
  for (gpu_test g = {0}; gpu_next(&g);) {
    scene s;
    scene_open(&s, &g);
    gfx_texture image = scene_image(&s, 37, 5, GFX_RGBA8, picture, sizeof picture);
    gfx_texture grey = scene_image(&s, 5, 3, GFX_R8, mask, sizeof mask);
    gfx_texture target = scene_target(&s, 5, 3, GFX_RGBA8);
    gfx_pipeline pipeline = scene_pipeline(&s, GFX_RGBA8);
    int quad = scene_quad(&s, -1, -1, 1, 1, 0.5f, WHITE);
    CHECK(gfx_frame_begin(g.gfx));
    scene_stream(&s);
    scene_show(&s, SHOW_IMAGE);
    begin(g.gfx, target, GFX_LOAD_CLEAR);
    gfx_set_pipeline(g.gfx, pipeline);
    gfx_set_texture(g.gfx, GFX_FRAGMENT, 0, grey, (gfx_sampler){0});
    scene_draw(&s, quad);
    gfx_pass_end(g.gfx);
    gfx_readback straight = gfx_readback_request(g.gfx, image);
    uint8_t *drawn = scene_finish(&s, target), *same = scene_wait(&g, straight, 37, 5);
    CHECK(!memcmp(same, picture, sizeof picture));
    for (uint32_t i = 0; i < 15; i++) CHECK_PIXEL(&g, drawn, 5, i % 5, i / 5, {mask[i], 0, 0, 255});
    free(drawn);
    free(same);
  }
}

TEST(writes_are_ordered_with_passes) {
  for (gpu_test g = {0}; gpu_next(&g);) {
    scene s;
    scene_open(&s, &g);
    gfx_texture target = scene_target(&s, SIZE, SIZE, GFX_RGBA8);
    rgba pixel = {0, 0, 0, 255};
    gfx_texture image = scene_image(&s, 1, 1, GFX_RGBA8, &pixel, 4);
    gfx_buffer vertices = gfx_buffer_create(g.gfx, &(gfx_buffer_desc){.bytes = 4 * sizeof(vertex)});
    gfx_pipeline pipeline = scene_pipeline(&s, GFX_RGBA8);
    scene_rect(&s, 0, 0, 8, 8, 0.5f, WHITE);
    CHECK(gfx_frame_begin(g.gfx));
    scene_stream(&s); // For its indices.
    scene_show(&s, SHOW_IMAGE);
    for (uint8_t i = 0; i < 4; i++) {
      // Each pass must see what was written before it, not what comes after.
      pixel.r = (uint8_t)(60 * i + 20);
      CHECK(gfx_texture_write(g.gfx, image, &(gfx_region){.discard = true}, &pixel, 4));
      scene_reset(&s);
      scene_rect(&s, i * 16.0f, 0, i * 16.0f + 16, 64, 0.5f, WHITE);
      CHECK(gfx_buffer_write(g.gfx, vertices, 0, s.vertices, 4 * sizeof(vertex)));
      begin(g.gfx, target, i ? GFX_LOAD_KEEP : GFX_LOAD_CLEAR);
      gfx_set_pipeline(g.gfx, pipeline);
      gfx_set_texture(g.gfx, GFX_FRAGMENT, 0, image, (gfx_sampler){0});
      gfx_set_vertices(g.gfx, 0, (gfx_slice){vertices, 0});
      gfx_set_indices(g.gfx, s.index_slice, false);
      gfx_draw(g.gfx, 0, 6, 1);
      gfx_pass_end(g.gfx);
    }
    gfx_texture_destroy(g.gfx, image); // Still used by the frame.
    gfx_buffer_destroy(g.gfx, vertices);
    uint8_t *pixels = scene_finish(&s, target);
    for (uint32_t i = 0; i < 4; i++)
      CHECK_PIXEL(&g, pixels, SIZE, i * 16 + 8, 32, {(uint8_t)(60 * i + 20), 0, 0, 255});
    free(pixels);
  }
}

TEST(resources_made_inside_a_pass_do_not_disturb_it) {
  for (gpu_test g = {0}; gpu_next(&g);) {
    scene s;
    scene_open(&s, &g);
    gfx_texture target = scene_target(&s, SIZE, SIZE, GFX_RGBA8);
    const rgba green = {0, 255, 0, 255};
    gfx_texture image = scene_image(&s, 1, 1, GFX_RGBA8, &green, 4);
    gfx_pipeline pipeline = scene_pipeline(&s, GFX_RGBA8);
    int left = scene_quad(&s, -1, -1, 0, 1, 0.5f, WHITE), right = scene_quad(&s, 0, 0, 1, 1, 0.5f, WHITE);
    int lower_right = scene_quad(&s, 0, -1, 1, 0, 0.5f, WHITE);
    CHECK(gfx_frame_begin(g.gfx));
    scene_stream(&s);
    scene_show(&s, SHOW_IMAGE);
    begin(g.gfx, target, GFX_LOAD_CLEAR);
    gfx_set_pipeline(g.gfx, pipeline);
    gfx_set_texture(g.gfx, GFX_FRAGMENT, 0, image, (gfx_sampler){0});
    scene_draw(&s, left);
    scene_target(&s, 8, 8, GFX_RGBA8);
    scene_pipeline(&s, GFX_RGBA8);
    CHECK(gfx_buffer_create(g.gfx, &(gfx_buffer_desc){.bytes = 64}).id);
    CHECK(gfx_buffer_create(g.gfx, &(gfx_buffer_desc){.bytes = 64, .index = true}).id);
    scene_draw(&s, right);
    gfx_texture_destroy(g.gfx, image);
    gfx_set_texture(g.gfx, GFX_FRAGMENT, 0, target, (gfx_sampler){0}); // Refused: the dummy is white.
    gpu_expect(&g, "gfx.texture-feedback");
    scene_draw(&s, lower_right);
    gfx_pass_end(g.gfx);
    uint8_t *pixels = scene_finish(&s, target);
    CHECK_PIXEL(&g, pixels, SIZE, 8, 8, {0, 255, 0, 255});
    CHECK_PIXEL(&g, pixels, SIZE, 40, 8, {0, 255, 0, 255});
    CHECK_PIXEL(&g, pixels, SIZE, 40, 60, {255, 255, 255, 255});
    free(pixels);
  }
}

// Fills the target with 64 cells, each from slices of its own.
static void draw_cells(scene *s, gfx_texture target, gfx_pipeline pipeline, uint8_t frame, uint32_t padding) {
  gfx_slice vertices[64], indices[64], unused;
  for (int i = 0; i < 64; i++) {
    scene_reset(s);
    float x = (float)(i % 8 * 8), y = (float)(i / 8 * 8);
    scene_rect(s, x, y, x + 8, y + 8, 0.5f, (rgba){(uint8_t)(i * 4), frame, (uint8_t)(255 - i), 255});
    scene_stream(s);
    vertices[i] = s->vertex_slice;
    indices[i] = s->index_slice;
    if (padding) CHECK(gfx_stream(s->g->gfx, i % 2, padding, &unused) != NULL);
  }
  scene_show(s, SHOW_COLOR);
  begin(s->g->gfx, target, GFX_LOAD_CLEAR);
  gfx_set_pipeline(s->g->gfx, pipeline);
  for (int i = 0; i < 64; i++) {
    gfx_set_vertices(s->g->gfx, 0, vertices[i]);
    gfx_set_indices(s->g->gfx, indices[i], false);
    gfx_draw(s->g->gfx, 0, 6, 1);
  }
  gfx_pass_end(s->g->gfx);
}

TEST(stream_grows_within_a_frame_and_frames_do_not_mix) {
  for (gpu_test g = {0}; gpu_next(&g);) {
    scene s;
    scene_open(&s, &g);
    gfx_pipeline pipeline = scene_pipeline(&s, GFX_RGBA8);
    gfx_texture targets[6];
    gfx_readback readback[6];
    for (int f = 0; f < 6; f++) targets[f] = scene_target(&s, SIZE, SIZE, GFX_RGBA8);
    // No waiting in between, so that several frames are in flight at once.
    for (uint8_t f = 0; f < 6; f++) {
      CHECK(gfx_frame_begin(g.gfx));
      draw_cells(&s, targets[f], pipeline, (uint8_t)(f * 40), f == 2 ? 200000 : 0); // Grows several times.
      readback[f] = gfx_readback_request(g.gfx, targets[f]);
      CHECK(gfx_frame_end(g.gfx));
    }
    for (uint32_t f = 0; f < 6; f++) {
      uint8_t *pixels = scene_wait(&g, readback[f], SIZE, SIZE);
      for (uint32_t i = 0; i < 64; i++)
        CHECK_PIXEL(&g, pixels, SIZE, i % 8 * 8 + 4, i / 8 * 8 + 4,
                    {(uint8_t)(i * 4), (uint8_t)(f * 40), (uint8_t)(255 - i), 255});
      free(pixels);
    }
  }
}

TEST(a_steady_frame_allocates_nothing) {
  for (gpu_test g = {0}; gpu_next(&g);) {
    scene s;
    scene_open(&s, &g);
    gfx_pipeline pipeline = scene_pipeline(&s, GFX_RGBA8);
    gfx_texture target = scene_target(&s, SIZE, SIZE, GFX_RGBA8);
    const rgba pixel = {1, 2, 3, 255};
    gfx_texture image = scene_image(&s, 1, 1, GFX_RGBA8, &pixel, 4);
    for (int f = 0; f < 12; f++) {
      if (f == 6) g.allocations = 0; // By then every frame in flight has been through more than once.
      CHECK(gfx_frame_begin(g.gfx));
      CHECK(gfx_texture_write(g.gfx, image, &(gfx_region){.discard = true}, &pixel, 4));
      draw_cells(&s, target, pipeline, 0, 0);
      CHECK(gfx_frame_end(g.gfx));
      gfx_stats stats = gfx_get_stats(g.gfx);
      CHECK_INT(stats.draws, 64);
      CHECK_INT(stats.pipelines_created, f == 0);
    }
    if (g.allocations) test_fail(__FILE__, __LINE__, "%s: %d allocations", g.name, g.allocations);
  }
}

TEST(broken_shader_code_is_refused) {
  static const char code[] = "this is no shader";
  for (gpu_test g = {0}; gpu_next(&g);) {
    gfx_shader_desc desc = {.vertex = {.code = code, .bytes = sizeof code},
                            .fragment = {.code = code, .bytes = sizeof code},
                            .name = "broken"};
    gfx_pipeline_desc pipeline = {.shader = gfx_shader_create(g.gfx, &desc), .color_format = GFX_RGBA8};
    bool later = pipeline.shader.id != 0; // Some drivers only look when the pipeline is made.
    if (later) CHECK(!gfx_pipeline_create(g.gfx, &pipeline).id);
    gpu_expect(&g, later ? "gfx.pipeline-failed" : "gfx.shader-failed");
    CHECK(gfx_frame_begin(g.gfx)); // The device goes on.
    CHECK(gfx_frame_end(g.gfx));
  }
}

TEST(a_missing_backend_says_what_was_tried) {
  gpu_test g = {.name = "none"};
  const spfx_diag_sink sink = {gpu_take_diag, &g};
  CHECK(!gfx_create(&(gfx_desc){.backend = (gfx_backend)99, .diag = sink}));
  gpu_expect(&g, "gfx.no-device");
#ifdef __APPLE__
  CHECK(!gfx_create(&(gfx_desc){.backend = GFX_GLES, .diag = sink})); // macOS has none.
  CHECK(strstr(g.diag_message, "OpenGL ES 3.0: ") != NULL);
  gpu_expect(&g, "gfx.no-device");
#endif
}
