// What only the OpenGL backend has to get right: one context for several windows, state that creations inside
// a pass must put back, its uniform buffers and its shader errors. The shaders are written here by hand, with
// the names and the flipped clip space the cooker produces.
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>

#include "gfx/gl_device.h"
#include "gpu_backends.h"

#define SIZE 64

typedef struct heard {
  int count;
  char code[64], message[1024];
} heard;

static void hear(void *user, const spfx_diag *diag) {
  heard *h = user;
  h->count++;
  snprintf(h->code, sizeof(h->code), "%s", diag->code);
  snprintf(h->message, sizeof(h->message), "%s", diag->message);
}

// The pictures of the last frame's windows, as copied into their own framebuffers. They are read right after
// the copy, because what a framebuffer holds after a swap is up to the system.
#define MAX_SHOWN 4
static struct {
  gl_device *gl;
  void(APIENTRY *blit)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum);
  struct {
    SDL_Window *window;
    int width, height;
    uint8_t *pixels; // The bottom row first, as OpenGL reads a window.
  } shown[MAX_SHOWN];
  int count;
} watched;

static void forget_shown(void) {
  for (int i = 0; i < watched.count; i++) free(watched.shown[i].pixels);
  watched.count = 0;
}

static void APIENTRY blit_and_read(GLint sx0, GLint sy0, GLint sx1, GLint sy1, GLint dx0, GLint dy0,
                                   GLint dx1, GLint dy1, GLbitfield mask, GLenum filter) {
  gl_api *api = &watched.gl->api;
  watched.blit(sx0, sy0, sx1, sy1, dx0, dy0, dx1, dy1, mask, filter);
  if (watched.count == MAX_SHOWN) return;
  int width = abs(dx1 - dx0), height = abs(dy1 - dy0);
  uint8_t *pixels = calloc((size_t)width * (size_t)height, 4);
  api->BindFramebuffer(GL_READ_FRAMEBUFFER, 0);
  api->ReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
  int i = watched.count++;
  watched.shown[i].window = SDL_GL_GetCurrentWindow();
  watched.shown[i].width = width;
  watched.shown[i].height = height;
  watched.shown[i].pixels = pixels;
}

// NULL if SPFX_GPU_TESTS leaves this backend out, by the rule of gpu_backends.h. Fails the test if it should
// work and doesn't.
static gfx_device *open_gl(heard *h) {
  const char *wanted = getenv("SPFX_GPU_TESTS");
  if (wanted && wanted[0] && (gpu_named(wanted, "none") || !gpu_named(wanted, "gl"))) return NULL;
  // The tests must never come to the front or take the keyboard from whoever uses this computer.
  SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");
  SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
  *h = (heard){0};
  gfx_desc desc = {.backend = GFX_GL, .debug = true, .diag = {hear, h}};
  const gfx_ops *ops = NULL;
  gl_device *gl = gfx_gl_open(&desc, &ops);
  if (!gl) {
    test_fail(__FILE__, __LINE__, "OpenGL did not start: %s", SDL_GetError());
    return NULL;
  }
  forget_shown();
  watched.gl = gl;
  watched.blit = gl->api.BlitFramebuffer;
  gl->api.BlitFramebuffer = blit_and_read;
  return gfx_create_with(&desc, ops, gl);
}

// A quad over the whole target, in one colour or multiplied by an image.
static const char vertex_code[] = "#version 410 core\n"
                                  "layout(location = 0) in vec2 position;\n"
                                  "layout(location = 0) out vec2 spfx_io0;\n"
                                  "layout(std140) uniform spfx_u0 { vec4 rect; vec4 color; } u;\n"
                                  "void main() {\n"
                                  "  spfx_io0 = position;\n"
                                  "  vec2 p = u.rect.xy + position * u.rect.zw;\n" // 0..1 from the top left.
                                  "  gl_Position = vec4(p.x * 2.0 - 1.0, p.y * 2.0 - 1.0, 0.0, 1.0);\n"
                                  "}\n";
static const char fragment_code[] = "#version 410 core\n"
                                    "layout(location = 0) in vec2 spfx_io0;\n"
                                    "layout(location = 0) out vec4 result;\n"
                                    "layout(std140) uniform spfx_u0 { vec4 rect; vec4 color; } u;\n"
                                    "uniform sampler2D spfx_f0;\n"
                                    "void main() { result = u.color * texture(spfx_f0, spfx_io0); }\n";

typedef struct quad_values {
  float rect[4], color[4];
} quad_values;

typedef struct scene {
  gfx_shader shader;
  gfx_pipeline pipeline;
  gfx_buffer corners, indices;
  gfx_texture target;
} scene;

static gfx_stage_code stage(const char *code, uint8_t textures) {
  gfx_stage_code s = {.code = code, .bytes = (uint32_t)strlen(code) + 1, .uniform_count = 1};
  s.texture_count = textures;
  if (textures) s.texture_kinds[0] = SPFX_SHADER_TEXTURE_2D;
  return s;
}

static gfx_shader make_shader(gfx_device *gfx) {
  return gfx_shader_create(gfx, &(gfx_shader_desc){.vertex = stage(vertex_code, 0),
                                                   .fragment = stage(fragment_code, 1),
                                                   .name = "quad"});
}

static scene make_scene(gfx_device *gfx) {
  static const float corners[8] = {0, 0, 1, 0, 0, 1, 1, 1};
  static const uint16_t indices[6] = {0, 2, 1, 1, 2, 3};
  scene s = {0};
  s.shader = make_shader(gfx);
  s.pipeline = gfx_pipeline_create(gfx, &(gfx_pipeline_desc){.shader = s.shader,
                                                             .attributes[0] = {.format = GFX_FLOAT2},
                                                             .stride = {8},
                                                             .color_format = GFX_RGBA8,
                                                             .name = "quad"});
  s.corners = gfx_buffer_create(gfx, &(gfx_buffer_desc){.bytes = sizeof(corners), .name = "corners"});
  s.indices =
      gfx_buffer_create(gfx, &(gfx_buffer_desc){.bytes = sizeof(indices), .index = true, .name = "indices"});
  s.target = gfx_texture_create(
      gfx, &(gfx_texture_desc){
               .width = SIZE, .height = SIZE, .format = GFX_RGBA8, .target = true, .name = "target"});
  CHECK(gfx_buffer_write(gfx, s.corners, 0, corners, sizeof(corners)));
  CHECK(gfx_buffer_write(gfx, s.indices, 0, indices, sizeof(indices)));
  return s;
}

static void bind_quad(gfx_device *gfx, const scene *s) {
  gfx_set_pipeline(gfx, s->pipeline);
  gfx_set_vertices(gfx, 0, (gfx_slice){s->corners, 0});
  gfx_set_indices(gfx, (gfx_slice){s->indices, 0}, false);
}

static void draw_quad(gfx_device *gfx, float x, float y, float w, float h, const float color[4]) {
  quad_values v = {{x, y, w, h}, {color[0], color[1], color[2], color[3]}};
  gfx_set_uniforms(gfx, 0, &v, sizeof(v));
  gfx_draw(gfx, 0, 6, 1);
}

// Waits for the pixels. NULL if they don't come.
static const uint8_t *read_back(gfx_device *gfx, gfx_readback ticket) {
  uint32_t width, height;
  for (int i = 0; i < 5000; i++) {
    const uint8_t *pixels = gfx_readback_poll(gfx, ticket, &width, &height);
    if (pixels) return pixels;
    SDL_Delay(1);
  }
  return NULL;
}

static uint32_t rgb(const uint8_t *pixels, int width, int x, int y) {
  const uint8_t *p = pixels + ((size_t)y * (size_t)width + (size_t)x) * 4;
  return (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
}

static const float red[4] = {1, 0, 0, 1}, green[4] = {0, 1, 0, 1}, blue[4] = {0, 0, 1, 1};

static uint32_t shown_pixel(const uint8_t *pixels, int width, int height, int x, int y_from_top) {
  return rgb(pixels, width, x, height - 1 - y_from_top);
}

// Whether the last frame showed the picture of draw_window in this window, at its size and the right way up.
static void check_shown(SDL_Window *window, bool expected) {
  int w = 0, h = 0, found = 0;
  SDL_GetWindowSizeInPixels(window, &w, &h);
  for (int i = 0; i < watched.count; i++) {
    if (watched.shown[i].window != window) continue;
    const uint8_t *pixels = watched.shown[i].pixels;
    found++;
    CHECK_INT(watched.shown[i].width, w);
    CHECK_INT(watched.shown[i].height, h);
    if (watched.shown[i].width != w || watched.shown[i].height != h) continue;
    CHECK_INT(shown_pixel(pixels, w, h, 2, 2), 0x00ff00);
    CHECK_INT(shown_pixel(pixels, w, h, w - 3, 2), 0xff0000);
    CHECK_INT(shown_pixel(pixels, w, h, 2, h - 3), 0x0000ff);
    CHECK_INT(shown_pixel(pixels, w, h, w - 3, h - 3), 0x0000ff);
  }
  CHECK_INT(found, expected ? 1 : 0);
}

static bool video_driver_is(const char *name) {
  return strcmp(SDL_GetCurrentVideoDriver(), name) == 0;
}

// Red above blue, green in the top left corner.
static bool draw_window(gfx_device *gfx, const scene *s, SDL_Window *window, uint32_t *width,
                        uint32_t *height) {
  gfx_texture image = gfx_window_acquire(gfx, window, width, height);
  if (!image.id) return false;
  gfx_pass_begin(gfx, &(gfx_pass_desc){.color = image, .name = "window"});
  bind_quad(gfx, s);
  draw_quad(gfx, 0, 0, 1, 0.5f, red);
  draw_quad(gfx, 0, 0.5f, 1, 0.5f, blue);
  draw_quad(gfx, 0, 0, 0.25f, 0.25f, green);
  gfx_pass_end(gfx);
  return true;
}

static SDL_Window *make_window(gfx_device *gfx, int width, int height) {
  SDL_WindowFlags flags = SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_NOT_FOCUSABLE;
  SDL_Window *window = SDL_CreateWindow("spfx test", width, height, gfx_window_flags(gfx) | flags);
  if (window) SDL_SetWindowOpacity(window, 0); // Some tests have to show it.
  return window;
}

static void check_window(gfx_device *gfx, const scene *s, SDL_Window *window) {
  uint32_t width = 0, height = 0;
  int wanted_width = 0, wanted_height = 0;
  SDL_GetWindowSizeInPixels(window, &wanted_width, &wanted_height);
  forget_shown();
  CHECK(gfx_frame_begin(gfx));
  CHECK(draw_window(gfx, s, window, &width, &height));
  CHECK(gfx_frame_end(gfx));
  CHECK_INT(width, wanted_width);
  CHECK_INT(height, wanted_height);
  check_shown(window, true);
  CHECK(SDL_GL_GetCurrentWindow() == window);
  if (!video_driver_is("cocoa")) return;
  // macOS keeps what a swap has shown in the front buffer, which proves the swap as well.
  uint8_t top_left[4] = {0};
  watched.gl->api.BindFramebuffer(GL_FRAMEBUFFER, 0);
  watched.gl->api.ReadBuffer(GL_FRONT);
  watched.gl->api.ReadPixels(2, wanted_height - 3, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, top_left);
  watched.gl->api.ReadBuffer(GL_BACK);
  CHECK_INT(rgb(top_left, 1, 0, 0), 0x00ff00);
}

// Window changes arrive with the system's events, some of them after an animation.
static bool wait_for_flag(SDL_Window *window, SDL_WindowFlags flag, bool set) {
  for (int i = 0; i < 500; i++) {
    SDL_PumpEvents();
    if (((SDL_GetWindowFlags(window) & flag) != 0) == set) return true;
    SDL_Delay(10);
  }
  return false;
}

// Both windows in one frame. Says which of them had an image, and checks that exactly those were shown.
static int draw_both(gfx_device *gfx, const scene *s, SDL_Window *a, SDL_Window *b) {
  uint32_t width, height;
  forget_shown();
  CHECK(gfx_frame_begin(gfx));
  int drawn = draw_window(gfx, s, a, &width, &height) ? 1 : 0;
  drawn += draw_window(gfx, s, b, &width, &height) ? 2 : 0;
  CHECK(gfx_frame_end(gfx));
  check_shown(a, drawn & 1);
  check_shown(b, drawn & 2);
  return drawn;
}

TEST(gl_windows_share_one_context) {
  heard h;
  gfx_device *gfx = open_gl(&h);
  if (!gfx) return;
  scene s = make_scene(gfx);
  SDL_Window *a = make_window(gfx, 200, 120), *b = make_window(gfx, 90, 160);
  CHECK(gfx_window_attach(gfx, a, true));
  CHECK(gfx_window_attach(gfx, b, true));
  for (int frame = 0; frame < 4; frame++) CHECK_INT(draw_both(gfx, &s, a, b), 3);
  check_window(gfx, &s, a);
  check_window(gfx, &s, b);

  // The first frame after a resize already has the new size. SDL's offscreen driver keeps the framebuffer a
  // window was made with, so a larger window would be cut off there.
  if (video_driver_is("offscreen"))
    SDL_SetWindowSize(a, 160, 100);
  else
    SDL_SetWindowSize(a, 260, 170);
  SDL_SyncWindow(a);
  SDL_PumpEvents();
  check_window(gfx, &s, a);
  SDL_SetWindowSize(b, 40, 50);
  SDL_SyncWindow(b);
  SDL_PumpEvents();
  CHECK_INT(draw_both(gfx, &s, a, b), 3);
  check_window(gfx, &s, b);
  check_window(gfx, &s, a);

  // A window that closes in the frame that drew it doesn't take the other one along.
  uint32_t width, height;
  CHECK(gfx_frame_begin(gfx));
  CHECK(draw_window(gfx, &s, a, &width, &height));
  CHECK(draw_window(gfx, &s, b, &width, &height));
  gfx_window_detach(gfx, a);
  SDL_DestroyWindow(a);
  forget_shown();
  CHECK(gfx_frame_end(gfx));
  check_shown(b, true);
  CHECK_INT(watched.count, 1);
  check_window(gfx, &s, b);

  a = make_window(gfx, 70, 70);
  CHECK(gfx_window_attach(gfx, a, false));
  CHECK_INT(draw_both(gfx, &s, a, b), 3);
  gfx_window_detach(gfx, b);
  SDL_DestroyWindow(b);
  check_window(gfx, &s, a);
  gfx_window_detach(gfx, a);
  SDL_DestroyWindow(a);
  CHECK(gfx_frame_begin(gfx)); // Nothing is left to show, and that is fine.
  CHECK(gfx_frame_end(gfx));
  CHECK_INT(h.count, 0);
  gfx_destroy(gfx);
}

TEST(gl_minimised_window_is_skipped) {
  CHECK(gfx_gl_window_visible(SDL_WINDOW_OPENGL, 200, 120));
  CHECK(gfx_gl_window_visible(SDL_WINDOW_HIDDEN, 1, 1));
  CHECK(!gfx_gl_window_visible(SDL_WINDOW_OPENGL | SDL_WINDOW_MINIMIZED, 200, 120));
  CHECK(!gfx_gl_window_visible(SDL_WINDOW_OPENGL, 0, 120));
  CHECK(!gfx_gl_window_visible(SDL_WINDOW_OPENGL, 200, 0));

  heard h;
  gfx_device *gfx = open_gl(&h);
  if (!gfx) return;
  scene s = make_scene(gfx);
  SDL_Window *a = make_window(gfx, 200, 120), *b = make_window(gfx, 90, 160);
  CHECK(gfx_window_attach(gfx, a, true));
  CHECK(gfx_window_attach(gfx, b, true));
  // Only a window that is on screen can be minimised, so this one is there, but fully transparent.
  CHECK(SDL_ShowWindow(a));
  CHECK_INT(draw_both(gfx, &s, a, b), 3);
  // Without a desktop there is nobody to take the keyboard from, and SDL hands it to any shown window.
  bool somebody = !video_driver_is("offscreen") && !video_driver_is("dummy");
  if (somebody) CHECK(SDL_GetKeyboardFocus() == NULL);
  if (SDL_MinimizeWindow(a) && wait_for_flag(a, SDL_WINDOW_MINIMIZED, true)) {
    CHECK_INT(draw_both(gfx, &s, a, b), 2);
    CHECK(SDL_RestoreWindow(a));
    CHECK(wait_for_flag(a, SDL_WINDOW_MINIMIZED, false));
  } else {
    // Some window systems can't minimise, or not without a window manager. These two always can.
    CHECK(!video_driver_is("cocoa") && !video_driver_is("windows"));
    check_window(gfx, &s, b); // A frame without the first window shows the second one alone.
    check_shown(a, false);
  }
  CHECK_INT(draw_both(gfx, &s, a, b), 3);
  check_window(gfx, &s, a);
  // Windows itself makes a restored window the active one.
  if (somebody && !video_driver_is("windows")) CHECK(SDL_GetKeyboardFocus() == NULL);
  gfx_window_detach(gfx, a);
  SDL_DestroyWindow(a);
  check_window(gfx, &s, b);
  gfx_window_detach(gfx, b);
  SDL_DestroyWindow(b);
  CHECK_INT(h.count, 0);
  gfx_destroy(gfx);
}

TEST(gl_creating_inside_a_pass_changes_nothing) {
  heard h;
  gfx_device *gfx = open_gl(&h);
  if (!gfx) return;
  scene s = make_scene(gfx);
  static const uint8_t yellow[4] = {255, 255, 0, 255};
  gfx_texture paint = gfx_texture_create(
      gfx, &(gfx_texture_desc){.width = 1, .height = 1, .format = GFX_RGBA8, .name = "paint"});
  CHECK(gfx_texture_write(gfx, paint, &(gfx_region){0}, yellow, sizeof(yellow)));
  static const float white[4] = {1, 1, 1, 1};

  CHECK(gfx_frame_begin(gfx));
  gfx_pass_begin(gfx, &(gfx_pass_desc){.color = s.target, .name = "target"});
  bind_quad(gfx, &s);
  gfx_set_texture(gfx, GFX_FRAGMENT, 0, paint, (gfx_sampler){0});
  draw_quad(gfx, 0, 0, 1, 0.5f, white);
  gfx_shader shader = make_shader(gfx);
  gfx_buffer buffer = gfx_buffer_create(gfx, &(gfx_buffer_desc){.bytes = 64, .name = "late buffer"});
  gfx_texture texture = gfx_texture_create(
      gfx, &(gfx_texture_desc){
               .width = 4, .height = 4, .format = GFX_RGBA8, .target = true, .name = "late target"});
  CHECK(shader.id && buffer.id && texture.id);
  draw_quad(gfx, 0, 0.5f, 1, 0.5f, white);
  gfx_pass_end(gfx);
  gfx_readback ticket = gfx_readback_request(gfx, s.target);
  CHECK(gfx_frame_end(gfx));
  const uint8_t *pixels = read_back(gfx, ticket);
  CHECK(pixels != NULL);
  if (pixels) {
    CHECK_INT(rgb(pixels, SIZE, 5, 5), 0xffff00);
    CHECK_INT(rgb(pixels, SIZE, 5, SIZE - 5), 0xffff00);
  }
  CHECK_INT(h.count, 0);
  gfx_destroy(gfx);
}

// 4096 draws with their own values fill several uniform buffers in each frame, while an earlier frame may
// still be reading its own.
TEST(gl_uniforms_outgrow_one_buffer) {
  heard h;
  gfx_device *gfx = open_gl(&h);
  if (!gfx) return;
  scene s = make_scene(gfx);
  gfx_readback tickets[3];
  for (int frame = 0; frame < 3; frame++) {
    CHECK(gfx_frame_begin(gfx));
    gfx_pass_begin(gfx, &(gfx_pass_desc){.color = s.target, .name = "target"});
    bind_quad(gfx, &s);
    for (int i = 0; i < SIZE * SIZE; i++) {
      float x = (float)(i % SIZE) / SIZE, y = (float)(i / SIZE) / SIZE;
      float color[4] = {(float)(i % SIZE) / 255.0f, (float)(i / SIZE) / 255.0f, (float)frame / 255.0f, 1};
      draw_quad(gfx, x, y, 1.0f / SIZE, 1.0f / SIZE, color);
    }
    gfx_pass_end(gfx);
    tickets[frame] = gfx_readback_request(gfx, s.target);
    CHECK(gfx_frame_end(gfx));
  }
  for (int frame = 0; frame < 3; frame++) {
    const uint8_t *pixels = read_back(gfx, tickets[frame]);
    CHECK(pixels != NULL);
    int wrong = 0;
    for (int i = 0; pixels && i < SIZE * SIZE; i++)
      wrong +=
          rgb(pixels, SIZE, i % SIZE, i / SIZE) != (uint32_t)((i % SIZE) << 16 | (i / SIZE) << 8 | frame);
    CHECK_INT(wrong, 0);
    gfx_readback_release(gfx, tickets[frame]);
  }
  CHECK_INT(h.count, 0);
  gfx_destroy(gfx);
}

TEST(gl_shader_errors_quote_the_driver) {
  heard h;
  gfx_device *gfx = open_gl(&h);
  if (!gfx) return;
  static const char broken[] = "#version 410 core\nvoid main() { no_such_name = 1.0; }\n";
  gfx_shader shader = gfx_shader_create(
      gfx,
      &(gfx_shader_desc){.vertex = stage(broken, 0), .fragment = stage(fragment_code, 1), .name = "sky"});
  CHECK_INT(shader.id, 0);
  CHECK_INT(h.count, 1);
  CHECK(strstr(h.message, "sky") != NULL);
  CHECK(strstr(h.message, "vertex shader") != NULL);
  CHECK(strstr(h.message, "no_such_name") != NULL);

  // Each stage compiles alone, but they disagree about a value they share. Every version of GLSL makes that
  // an error of linking. Drivers are more lenient about an input that nothing feeds.
  static const char vertex[] = "#version 410 core\n"
                               "uniform vec4 disputed;\n"
                               "void main() { gl_Position = disputed; }\n";
  static const char fragment[] = "#version 410 core\n"
                                 "uniform float disputed;\n"
                                 "layout(location = 0) out vec4 result;\n"
                                 "void main() { result = vec4(disputed); }\n";
  h.count = 0;
  shader = gfx_shader_create(
      gfx, &(gfx_shader_desc){.vertex = stage(vertex, 0), .fragment = stage(fragment, 0), .name = "sea"});
  CHECK_INT(shader.id, 0);
  CHECK_INT(h.count, 1);
  CHECK(strstr(h.message, "sea") != NULL);
  CHECK(strstr(h.message, "link") != NULL);
  CHECK(strstr(h.message, "disputed") != NULL);
  gfx_destroy(gfx);
}

TEST(gl_survives_other_code_taking_the_context) {
  heard h;
  gfx_device *gfx = open_gl(&h);
  if (!gfx) return;
  scene s = make_scene(gfx);
  SDL_GL_MakeCurrent(NULL, NULL);
  CHECK(gfx_frame_begin(gfx));
  gfx_pass_begin(gfx, &(gfx_pass_desc){.color = s.target, .name = "target"});
  bind_quad(gfx, &s);
  draw_quad(gfx, 0, 0, 1, 1, blue);
  gfx_pass_end(gfx);
  gfx_readback ticket = gfx_readback_request(gfx, s.target);
  CHECK(gfx_frame_end(gfx));
  SDL_GL_MakeCurrent(NULL, NULL);
  const uint8_t *pixels = read_back(gfx, ticket);
  CHECK(pixels && rgb(pixels, SIZE, 9, 9) == 0x0000ff);
  SDL_GL_MakeCurrent(NULL, NULL);
  gfx_destroy(gfx);
  CHECK_INT(h.count, 0);
}

// Other code may take the context away at any point between two calls, not only between frames.
TEST(gl_takes_the_context_back_inside_a_frame) {
  heard h;
  gfx_device *gfx = open_gl(&h);
  if (!gfx) return;
  scene s = make_scene(gfx);
  CHECK(gfx_frame_begin(gfx)); // Leaves the target red, so that a lost clear would show.
  gfx_pass_begin(gfx, &(gfx_pass_desc){.color = s.target, .clear_color = {1, 0, 0, 1}, .name = "target"});
  gfx_pass_end(gfx);
  CHECK(gfx_frame_end(gfx));

  CHECK(gfx_frame_begin(gfx));
  SDL_GL_MakeCurrent(NULL, NULL);
  gfx_pass_begin(gfx, &(gfx_pass_desc){.color = s.target, .clear_color = {0, 1, 0, 1}, .name = "target"});
  SDL_GL_MakeCurrent(NULL, NULL);
  bind_quad(gfx, &s);
  SDL_GL_MakeCurrent(NULL, NULL);
  gfx_viewport(gfx, 0, 0, SIZE, SIZE / 2);
  SDL_GL_MakeCurrent(NULL, NULL);
  gfx_scissor(gfx, 0, 0, SIZE / 2, SIZE);
  SDL_GL_MakeCurrent(NULL, NULL);
  draw_quad(gfx, 0, 0, 1, 1, blue); // Sets uniforms, then draws.
  SDL_GL_MakeCurrent(NULL, NULL);
  gfx_pass_end(gfx);
  gfx_readback ticket = gfx_readback_request(gfx, s.target);
  CHECK(gfx_frame_end(gfx));
  const uint8_t *pixels = read_back(gfx, ticket);
  CHECK(pixels && rgb(pixels, SIZE, 9, 9) == 0x0000ff);
  CHECK(pixels && rgb(pixels, SIZE, 50, 50) == 0x00ff00);
  gfx_destroy(gfx);
  CHECK_INT(h.count, 0);
}

static void(APIENTRY *real_tex_image)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum,
                                      const void *);

// A negative size makes the driver refuse, as it would without memory.
static void APIENTRY refuse_tex_image(GLenum target, GLint level, GLint internal, GLsizei width,
                                      GLsizei height, GLint border, GLenum format, GLenum type,
                                      const void *pixels) {
  (void)width;
  real_tex_image(target, level, internal, -1, height, border, format, type, pixels);
}

TEST(gl_reports_a_write_that_gets_no_memory) {
  heard h;
  gfx_device *gfx = open_gl(&h);
  if (!gfx) return;
  gfx_texture texture = gfx_texture_create(
      gfx, &(gfx_texture_desc){.width = 2, .height = 2, .format = GFX_RGBA8, .name = "lights"});
  static const uint8_t pixels[16] = {0};
  real_tex_image = watched.gl->api.TexImage2D;
  watched.gl->api.TexImage2D = refuse_tex_image;
  CHECK(!gfx_texture_write(gfx, texture, &(gfx_region){.discard = true}, pixels, sizeof(pixels)));
  watched.gl->api.TexImage2D = real_tex_image;
  CHECK_INT(h.count, 1);
  CHECK_STR(h.code, "gfx.write-failed");
  CHECK(gfx_texture_write(gfx, texture, &(gfx_region){.discard = true}, pixels, sizeof(pixels)));
  CHECK_INT(h.count, 1);
  gfx_destroy(gfx);
}

TEST(gl_refuses_a_window_without_opengl) {
  heard h;
  gfx_device *gfx = open_gl(&h);
  if (!gfx) return;
#ifdef __APPLE__
  SDL_WindowFlags other = SDL_WINDOW_METAL;
#else
  SDL_WindowFlags other = SDL_WINDOW_VULKAN;
#endif
  // One after the other, so that a window reuses the address of the one before. Each is told its own reason.
  for (int i = 1; i <= 3; i++) {
    SDL_Window *window = SDL_CreateWindow("spfx test", 50, 50, SDL_WINDOW_HIDDEN | other);
    if (!window) break; // Without a Vulkan driver there is no such window.
    CHECK(!gfx_window_attach(gfx, window, false));
    CHECK_INT(h.count, i);
    SDL_DestroyWindow(window);
  }
  gfx_destroy(gfx);
}
