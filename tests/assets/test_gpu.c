// Uploads a picture and a mesh to the real graphics card, draws one on the other and compares every pixel.
#include "support.h"

#include "gen/test_shaders.h"

#include <SDL3/SDL.h>

#define SIDE 32 // As in show.slang.

// SPFX_GPU_TESTS lists the backends to use, such as "sdl,gl". Without it, all that belong to this system.
static bool wanted(const char *name) {
  const char *list = getenv("SPFX_GPU_TESTS");
#ifndef __linux__
  if (!list && !strcmp(name, "gles")) return false;
#endif
  if (!list) return true;
  size_t n = strlen(name);
  for (const char *at = list; (at = strstr(at, name)); at += n)
    if ((at == list || at[-1] == ',') && (!at[n] || at[n] == ',')) return true;
  return false;
}

// Two triangles over the whole target.
static blob quad_blob(uint64_t id) {
  blob payload = mesh_payload(4, 1);
  spfx_mesh_payload m;
  memcpy(&m, payload.bytes, sizeof(m));
  const spfx_mesh_vertex corners[4] = {{{-1, 1, 0}, {0, 0, 127, 0}, {0, 0}},
                                       {{-1, -1, 0}, {0, 0, 127, 0}, {0, 1}},
                                       {{1, -1, 0}, {0, 0, 127, 0}, {1, 1}},
                                       {{1, 1, 0}, {0, 0, 127, 0}, {1, 0}}};
  const uint16_t indices[6] = {0, 1, 2, 0, 2, 3};
  memcpy(payload.bytes + m.vertices_offset, corners, sizeof(corners));
  memcpy(payload.bytes + m.indices_offset, indices, sizeof(indices));
  blob b = make_blob(SPFX_BLOB_MESH, id, NULL, 0, payload.bytes, payload.size);
  free(payload.bytes);
  return b;
}

static const uint8_t *read_back(gfx_device *gfx, gfx_readback ticket) {
  uint32_t width = 0, height = 0;
  const uint8_t *pixels = NULL;
  for (int i = 0; i < 100 && !pixels; i++) {
    gfx_wait_idle(gfx);
    pixels = gfx_readback_poll(gfx, ticket, &width, &height);
    if (!pixels) SDL_Delay(1);
  }
  CHECK(pixels && width == SIDE && height == SIDE);
  return pixels;
}

static void show(const char *name, gfx_backend backend) {
  if (!wanted(name)) return;
  // The tests must never come to the front or take the keyboard from whoever uses this computer.
  SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");
  SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
  reports said = {0};
  gfx_device *gfx = gfx_create(&(gfx_desc){.backend = backend, .debug = true, .diag = report_sink(&said)});
  if (!gfx) {
    test_fail(__FILE__, __LINE__, "%s did not start: %s", name, said.message);
    return;
  }
  fake *source = fake_create();
  blob picture = image_payload(SIDE, SIDE, 0, 0);
  // Every value of every channel, with an alpha that would show premultiplying.
  for (uint32_t i = 0; i < SIDE * SIDE; i++) {
    uint8_t texel[4] = {(uint8_t)i, (uint8_t)(255 - i), (uint8_t)(i * 5), (uint8_t)(i / 4)};
    memcpy(picture.bytes + sizeof(spfx_texture_payload) + i * 4, texel, 4);
  }
  fake_put(source, 1, SPFX_LOAD_READY, make_blob(SPFX_BLOB_TEXTURE, 1, NULL, 0, picture.bytes, picture.size));
  fake_put(source, 2, SPFX_LOAD_READY, quad_blob(2));
  spfx_assets *assets =
      ast_create(&(ast_desc){.gfx = gfx, .source = &source->source, .diag = report_sink(&said)});

  gfx_container container;
  gfx_shader_desc code = {0};
  CHECK(gfx_container_open(spfx_shader_show, spfx_shader_show_size, report_sink(&said), &container));
  CHECK(gfx_container_variant(&container, SPFX_SHADER_GEOMETRY_CUSTOM, SPFX_SHADER_PASS_COLOR, 0,
                              gfx_get_caps(gfx)->shader_target, &code));
  gfx_shader shader = gfx_shader_create(gfx, &code);
  gfx_pipeline pipeline = gfx_pipeline_create(
      gfx, &(gfx_pipeline_desc){.shader = shader,
                                .attributes = {{GFX_FLOAT3, 0, offsetof(spfx_mesh_vertex, position)},
                                               {GFX_BYTE4_NORM, 0, offsetof(spfx_mesh_vertex, normal)},
                                               {GFX_FLOAT2, 0, offsetof(spfx_mesh_vertex, uv)}},
                                .stride = {sizeof(spfx_mesh_vertex)},
                                .color_format = GFX_RGBA8,
                                .name = "show"});
  gfx_texture target = gfx_texture_create(
      gfx, &(gfx_texture_desc){
               .width = SIDE, .height = SIDE, .format = GFX_RGBA8, .target = true, .name = "target"});

  CHECK(assets && pipeline.id && target.id);
  if (assets && pipeline.id && target.id) {
    const ast_image *image = ast_get_image(assets, ID(1));
    const ast_mesh *mesh = ast_get_mesh(assets, ID(2));
    CHECK(gfx_frame_begin(gfx));
    ast_update(assets, false);
    CHECK(image->state == AST_READY && mesh->state == AST_READY);
    gfx_pass_begin(gfx, &(gfx_pass_desc){.color = target, .name = "show"});
    gfx_set_pipeline(gfx, pipeline);
    gfx_set_vertices(gfx, 0, mesh->vertices);
    gfx_set_indices(gfx, mesh->indices, mesh->wide);
    gfx_set_texture(gfx, GFX_FRAGMENT, 0, image->texture, (gfx_sampler){0});
    if (mesh->part_count) gfx_draw(gfx, mesh->parts[0].first_index, mesh->parts[0].index_count, 1);
    gfx_pass_end(gfx);
    gfx_readback ticket = gfx_readback_request(gfx, target);
    CHECK(gfx_frame_end(gfx));
    const uint8_t *pixels = read_back(gfx, ticket);
    int wrong = 0;
    for (size_t i = 0; pixels && i < SIDE * SIDE * 4; i++)
      wrong += pixels[i] != picture.bytes[sizeof(spfx_texture_payload) + i];
    if (wrong) test_fail(__FILE__, __LINE__, "%s changed %d of %d values", name, wrong, SIDE * SIDE * 4);
    gfx_readback_release(gfx, ticket);
  }
  if (said.count) test_fail(__FILE__, __LINE__, "%s reported: %s", name, said.message);

  ast_destroy(assets);
  gfx_texture_destroy(gfx, target);
  gfx_pipeline_destroy(gfx, pipeline);
  gfx_shader_destroy(gfx, shader);
  gfx_destroy(gfx);
  fake_destroy(source);
  free(picture.bytes);
}

TEST(an_uploaded_picture_reads_back_unchanged_with_sdl) {
  show("sdl", GFX_SDL);
}
TEST(an_uploaded_picture_reads_back_unchanged_with_opengl) {
  show("gl", GFX_GL);
}
TEST(an_uploaded_picture_reads_back_unchanged_with_opengl_es) {
  show("gles", GFX_GLES);
}
