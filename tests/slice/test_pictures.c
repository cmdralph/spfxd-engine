// The pictures of the sample: the same on every backend, and lit by the lantern where it should be.
#include "support.h"

#include "app/app.h" // Only to ask which graphics the app really took.

#include <spfx/light.h>
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_surface.h>
#include <stdlib.h>

// The most two backends may differ: a channel by 8 of 255, on one pixel in five hundred. Edges of triangles and
// the last bit of a light's fall-off may round differently.
#define TOLERANCE      8
#define MOST_DIFFERENT 500

#define PIXELS_PER_METRE 80.0f // 720 pixels for a view 9 m high.

static bool is_the_one_asked_for(const game *g, spfx_graphics graphics) {
  spfx_shader_target target = gfx_get_caps(g->app->gfx)->shader_target;
  switch (graphics) {
  case SPFX_GRAPHICS_METAL: return target == SPFX_SHADER_TARGET_MSL;
  case SPFX_GRAPHICS_VULKAN: return target == SPFX_SHADER_TARGET_SPIRV;
  case SPFX_GRAPHICS_OPENGL: return target == SPFX_SHADER_TARGET_GLSL410;
  case SPFX_GRAPHICS_OPENGL_ES: return target == SPFX_SHADER_TARGET_ESSL300;
  case SPFX_GRAPHICS_AUTO: break;
  }
  return false;
}

// Keeps the picture for people to look at, in SPFX_TEST_OUTPUT/slice/pictures.
static void keep(const char *name, const char *backend_name, uint8_t *rgba, int width, int height) {
  const char *output = getenv("SPFX_TEST_OUTPUT");
  char path[1200];
  snprintf(path, sizeof(path), "%s/slice/pictures", output && output[0] ? output : "build");
  SDL_CreateDirectory(path);
  snprintf(path, sizeof(path), "%s/slice/pictures/%s-%s.bmp", output && output[0] ? output : "build", name,
           backend_name);
  SDL_Surface *all = SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_RGBA32, rgba, width * 4);
  SDL_Surface *opaque = all ? SDL_ConvertSurface(all, SDL_PIXELFORMAT_BGR24) : NULL;
  CHECK(opaque && SDL_SaveBMP(opaque, path));
  SDL_DestroySurface(opaque);
  SDL_DestroySurface(all);
}

static int different(const uint8_t *a, const uint8_t *b, int width, int height) {
  int count = 0;
  for (int i = 0; i < width * height; i++) {
    bool off = false;
    for (int c = 0; c < 3; c++) off |= abs(a[i * 4 + c] - b[i * 4 + c]) > TOLERANCE;
    count += off;
  }
  return count;
}

typedef struct view {
  uint8_t *rgba;
  int width, height;
} view;

// The start and the gate, as this backend draws them.
static bool draw(const backend *b, view views[2]) {
  static game g;
  char name[64];
  snprintf(name, sizeof(name), "pictures-%s", b->name);
  if (!game_start(&g, name, b->graphics, false)) return false;
  CHECK(is_the_one_asked_for(&g, b->graphics));
  game_ticks(&g, 30);
  views[0].rgba = game_picture(&g, &views[0].width, &views[0].height);
  if (views[0].rgba) keep("start", b->name, views[0].rgba, views[0].width, views[0].height);
  game_put_fox(&g, 10, 0);
  views[1].rgba = game_picture(&g, &views[1].width, &views[1].height);
  if (views[1].rgba) keep("gate", b->name, views[1].rgba, views[1].width, views[1].height);
  slice_expect_only_the_sign(&g.files);
  game_close(&g);
  return views[0].rgba && views[1].rgba;
}

TEST(every_backend_draws_the_same_pictures) {
  view first[2] = {{0}};
  const char *first_name = NULL;
  for (backend b = {0}; backend_next(&b);) {
    view now[2] = {{0}};
    if (!draw(&b, now)) continue;
    CHECK_INT(now[0].width, 1280);
    CHECK_INT(now[0].height, 720);
    if (!first_name) {
      memcpy(first, now, sizeof(first));
      first_name = b.name;
      continue;
    }
    for (int i = 0; i < 2; i++) {
      int count = different(first[i].rgba, now[i].rgba, now[i].width, now[i].height);
      printf("%s and %s: picture %d differs in %d pixels\n", first_name, b.name, i, count);
      CHECK(count <= MOST_DIFFERENT);
      SDL_free(now[i].rgba);
    }
  }
  for (int i = 0; i < 2; i++) SDL_free(first[i].rgba);
}

// How bright a small square is, from 0 to 255.
static float brightness(const view *v, spfx_vec3 camera, float x, float y) {
  int px = (int)((x - camera.x) * PIXELS_PER_METRE) + v->width / 2;
  int py = v->height / 2 - (int)((y - camera.y) * PIXELS_PER_METRE);
  float sum = 0;
  for (int dy = -4; dy < 4; dy++)
    for (int dx = -4; dx < 4; dx++) {
      const uint8_t *p = v->rgba + ((size_t)(py + dy) * (size_t)v->width + (size_t)(px + dx)) * 4;
      sum += (float)(p[0] + p[1] + p[2]) / 3.0f;
    }
  return sum / 64.0f;
}

TEST(the_lantern_lights_the_mesh_and_the_sprites) {
  for (backend b = {0}; backend_next(&b);) {
    static game g;
    char name[64];
    snprintf(name, sizeof(name), "lantern-%s", b.name);
    if (!game_start(&g, name, b.graphics, false)) continue;
    game_put_fox(&g, 9.5f, 0);
    view lit = {0}, dark = {0};
    lit.rgba = game_picture(&g, &lit.width, &lit.height);
    spfx_vec3 camera = game_position(&g, "Camera");
    spfx_light_edit(g.world, game_find(&g, "Fox/Lantern"))->hidden = true;
    dark.rgba = game_picture(&g, &dark.width, &dark.height);
    if (lit.rgba && dark.rgba) {
      // The arch's left pillar, a mesh, and the earth below the fox, a sprite.
      CHECK(brightness(&lit, camera, 10.75f, 0.9f) > brightness(&dark, camera, 10.75f, 0.9f) + 20);
      CHECK(brightness(&lit, camera, 9.5f, -0.6f) > brightness(&dark, camera, 9.5f, -0.6f) + 20);
      // Neither the sky nor anything far from the lantern changes.
      CHECK_NEAR(brightness(&lit, camera, 9.5f, 6), brightness(&dark, camera, 9.5f, 6), 1);
    }
    SDL_free(lit.rgba);
    SDL_free(dark.rgba);
    game_close(&g);
  }
}
