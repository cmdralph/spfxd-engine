// What only the OpenGL backend has to get right: one context for several windows, state that creations inside
// a pass must put back, its uniform buffers and its shader errors. The shaders are written here by hand, with
// the names and the flipped clip space the cooker produces.
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>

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

// NULL if SPFX_GPU_TESTS leaves this backend out, by the rule of gpu_backends.h. Fails the test if it should
// work and doesn't.
static gfx_device *open_gl(heard *h) {
  const char *wanted = getenv("SPFX_GPU_TESTS");
  if (wanted && wanted[0] && (gpu_named(wanted, "none") || !gpu_named(wanted, "gl"))) return NULL;
  // The tests must never come to the front or take the keyboard from whoever uses this computer.
  SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");
  SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
  *h = (heard){0};
  gfx_device *gfx = gfx_create(&(gfx_desc){.backend = GFX_GL, .debug = true, .diag = {hear, h}});
  if (!gfx) test_fail(__FILE__, __LINE__, "OpenGL did not start: %s", h->message);
  return gfx;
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

// What a window shows, read from its own framebuffer. The backend stays in the window it showed last.
static uint32_t shown_pixel(int x, int y_from_top, int height) {
  void(APIENTRY * bind)(GLenum, GLuint) =
      (void(APIENTRY *)(GLenum, GLuint))SDL_GL_GetProcAddress("glBindFramebuffer");
  void(APIENTRY * choose)(GLenum) = (void(APIENTRY *)(GLenum))SDL_GL_GetProcAddress("glReadBuffer");
  void(APIENTRY * read)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *) = (void(APIENTRY *)(
      GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *))SDL_GL_GetProcAddress("glReadPixels");
  uint8_t p[4] = {0};
  bind(GL_FRAMEBUFFER, 0);
  choose(GL_FRONT);
  read(x, height - 1 - y_from_top, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
  choose(GL_BACK);
  return (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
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
  CHECK(gfx_frame_begin(gfx));
  CHECK(draw_window(gfx, s, window, &width, &height));
  CHECK(gfx_frame_end(gfx));
  CHECK_INT(width, wanted_width);
  CHECK_INT(height, wanted_height);
  CHECK(SDL_GL_GetCurrentWindow() == window);
  int w = (int)width, h = (int)height;
  CHECK_INT(shown_pixel(2, 2, h), 0x00ff00);
  CHECK_INT(shown_pixel(w - 3, 2, h), 0xff0000);
  CHECK_INT(shown_pixel(2, h - 3, h), 0x0000ff);
  CHECK_INT(shown_pixel(w - 3, h - 3, h), 0x0000ff);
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

// Both windows in one frame. Says which of them had an image.
static int draw_both(gfx_device *gfx, const scene *s, SDL_Window *a, SDL_Window *b) {
  uint32_t width, height;
  CHECK(gfx_frame_begin(gfx));
  int drawn = draw_window(gfx, s, a, &width, &height) ? 1 : 0;
  drawn += draw_window(gfx, s, b, &width, &height) ? 2 : 0;
  CHECK(gfx_frame_end(gfx));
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

  // The first frame after a resize already has the new size.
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
  CHECK(gfx_frame_end(gfx));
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
  CHECK(SDL_MinimizeWindow(a));
  if (wait_for_flag(a, SDL_WINDOW_MINIMIZED, true)) {
    CHECK_INT(draw_both(gfx, &s, a, b), 2);
    CHECK(SDL_RestoreWindow(a));
    CHECK(wait_for_flag(a, SDL_WINDOW_MINIMIZED, false));
    CHECK_INT(draw_both(gfx, &s, a, b), 3);
    check_window(gfx, &s, a);
  } else {
    // Not every window system can minimise.
    CHECK(strcmp(SDL_GetCurrentVideoDriver(), "cocoa") != 0 &&
          strcmp(SDL_GetCurrentVideoDriver(), "windows") != 0);
  }
  CHECK(SDL_GetKeyboardFocus() == NULL);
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

  // Compiles alone, but asks for something the vertex shader doesn't hand over.
  static const char lonely[] = "#version 410 core\nin vec3 spfx_io7;\nlayout(location = 0) out vec4 result;\n"
                               "void main() { result = vec4(spfx_io7, 1.0); }\n";
  h = (heard){0};
  shader = gfx_shader_create(
      gfx, &(gfx_shader_desc){.vertex = stage(vertex_code, 0), .fragment = stage(lonely, 0), .name = "sea"});
  CHECK_INT(shader.id, 0);
  CHECK_INT(h.count, 1);
  CHECK(strstr(h.message, "link") != NULL);
  CHECK(strstr(h.message, "spfx_io7") != NULL);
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

TEST(gl_refuses_a_window_without_opengl) {
  heard h;
  gfx_device *gfx = open_gl(&h);
  if (!gfx) return;
#ifdef __APPLE__
  SDL_WindowFlags other = SDL_WINDOW_METAL;
#else
  SDL_WindowFlags other = SDL_WINDOW_VULKAN;
#endif
  SDL_Window *window = SDL_CreateWindow("spfx test", 50, 50, SDL_WINDOW_HIDDEN | other);
  if (window) { // Without a Vulkan driver there is no such window.
    CHECK(!gfx_window_attach(gfx, window, false));
    CHECK_INT(h.count, 1);
    SDL_DestroyWindow(window);
  }
  gfx_destroy(gfx);
}
