#include "text_util.h"

#include <SDL3/SDL.h>
#include <stdlib.h>

static void *heap_fn(void *user, void *ptr, size_t old_size, size_t new_size) {
  fixture *f = user;
  f->bytes += (long long)new_size - (long long)old_size;
  if (!new_size) {
    free(ptr);
    return NULL;
  }
  f->calls++;
  return realloc(ptr, new_size);
}

static void count_report(void *user, const spfx_diag *diag) {
  fixture *f = user;
  f->reports++;
  snprintf(f->last_code, sizeof(f->last_code), "%s", diag->code);
  CHECK(diag->message && diag->message[0]);
}

static bool fake_ui_face(void *user, bool monospace, uint16_t weight, txt_face_ref *out) {
  fixture *f = user;
  (void)monospace;
  CHECK(weight >= 100 && weight <= 900);
  if (!f->ui_face) return false;
  snprintf(out->path, sizeof(out->path), "%s", f->ui_face);
  return true;
}

static bool fake_fallback(void *user, const txt_face_request *request, txt_face_ref *out) {
  fixture *f = user;
  f->asked++;
  f->now += f->ask_costs;
  if (request->attempt == 0 && f->asked_for_count < BAS_COUNT(f->asked_for))
    f->asked_for[f->asked_for_count++] = request->code_points[0];
  int offers = 0;
  while (offers < BAS_COUNT(f->offers) && f->offers[offers]) offers++;
  int at = f->repeats ? BAS_MIN(request->attempt, offers - 1) : request->attempt;
  if (at < 0 || at >= offers) return false;
  snprintf(out->path, sizeof(out->path), "%s", f->offers[at]);
  return true;
}

static void fake_destroy(void *user) {
  ((fixture *)user)->destroyed++;
}

// Stands still unless a test moves it, so that nothing waits for a later frame on a slow machine.
static uint64_t fixture_clock(void *user) {
  return ((fixture *)user)->now;
}

void fixture_open_with(fixture *f, txt_os_fonts os) {
  txt_desc desc = {.allocator = {heap_fn, f},
                   .diag = {count_report, f},
                   .builtin_ui = {txt_builtin_font, txt_builtin_font_size},
                   .os = os,
                   .clock_ns = fixture_clock,
                   .clock_user = f};
  f->txt = txt_create(&desc);
  CHECK(f->txt != NULL);
}

void fixture_open(fixture *f, bool system_fonts) {
  fixture_open_with(f, system_fonts ? (txt_os_fonts){f, fake_ui_face, fake_fallback, fake_destroy}
                                    : (txt_os_fonts){0});
}

void fixture_close(fixture *f) {
  txt_destroy(f->txt);
  f->txt = NULL;
  CHECK_INT(f->bytes, 0);
}

txt_font add_font(fixture *f, const char *path) {
  size_t size = 0;
  void *data = SDL_LoadFile(path, &size);
  CHECK(data != NULL);
  txt_font font = txt_font_add(f->txt, (spfx_bytes){data, size});
  SDL_free(data); // The system must have its own copy.
  return font;
}

const txt_layout *lay_out(fixture *f, const char *text, float px, uint32_t flags, float max_width) {
  return txt_layout_get(
      f->txt,
      &(txt_layout_desc){
          .text = {text, strlen(text)}, .px = px, .points = px, .flags = flags, .max_width = max_width});
}

float width_of(fixture *f, const char *text, float px) {
  return txt_layout_size(lay_out(f, text, px, 0, 0)).width;
}

picture picture_new(int width, int height) {
  picture p = {malloc((size_t)width * (size_t)height), width, height};
  CHECK(p.grey != NULL);
  memset(p.grey, 246, (size_t)width * (size_t)height);
  return p;
}

void picture_text(picture *p, txt_system *txt, const txt_layout_desc *desc, float x, float y) {
  static txt_glyph glyphs[1024];
  int count = txt_layout_glyphs(txt, txt_layout_get(txt, desc), x, y, glyphs, BAS_COUNT(glyphs));
  CHECK(count <= BAS_COUNT(glyphs));
  txt_atlas atlas;
  txt_atlas_get(txt, &atlas);
  for (int i = 0; i < count; i++) {
    const txt_glyph *g = &glyphs[i];
    for (int row = 0; row < g->vh; row++) {
      for (int column = 0; column < g->uw; column++) {
        int px = (int)g->x + column, py = (int)g->y + row;
        if (px < 0 || py < 0 || px >= p->width || py >= p->height) continue;
        float a = (float)atlas.pixels[(g->v + row) * atlas.width + g->u + column] / 255.0f;
        a += a * (1 - a) * 0.5f;
        uint8_t *to = &p->grey[py * p->width + px];
        *to = (uint8_t)lroundf((float)*to * (1 - a) + 26.0f * a);
      }
    }
  }
}

void picture_sheet(picture *p, txt_system *txt) {
  static const float sizes[] = {11, 13, 16, 24};
  static const char *const others[] = {
      "\u0627\u0644\u0633\u0644\u0627\u0645 \u0639\u0644\u064A\u0643\u0645 abc 123",
      "\u65E5\u672C\u8A9E\u306E\u5165\u529B \u30AB\u30BF\u30AB\u30CA \u660E\u6975",
      "\u05E9\u05DC\u05D5\u05DD, Hello \U0001F600"};
  float y = 10;
  for (int scale = 1; scale <= 2; scale++) {
    for (int i = 0; i < 4 + BAS_COUNT(others); i++) {
      float points = i < 4 ? sizes[i] : 16;
      const char *text =
          i < 4 ? "Player speed 240 px/s \u2014 Jump buffering (fi) Wave AVATAR" : others[i - 4];
      txt_layout_desc desc = {
          .text = {text, strlen(text)}, .px = points * (float)scale, .points = points, .language = "ja"};
      picture_text(p, txt, &desc, 10, y);
      if (i == 1) {
        desc.weight = 700;
        picture_text(p, txt, &desc, (float)p->width / 2, y);
      }
      y += roundf(points * (float)scale * 1.6f);
    }
  }
}

long picture_ink(const picture *p) {
  long ink = 0;
  for (int i = 0; i < p->width * p->height; i++) ink += 246 - p->grey[i];
  return ink;
}

void picture_save(picture *p, const char *name) {
  const char *folder = SDL_getenv("SPFX_TEST_OUTPUT");
  SDL_Surface *surface = SDL_CreateSurface(p->width, p->height, SDL_PIXELFORMAT_BGR24);
  if (folder && surface) {
    for (int y = 0; y < p->height; y++)
      for (int x = 0; x < p->width; x++)
        memset((uint8_t *)surface->pixels + y * surface->pitch + 3 * x, p->grey[y * p->width + x], 3);
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s.bmp", folder, name);
    CHECK(SDL_SaveBMP(surface, path));
  }
  SDL_DestroySurface(surface);
  free(p->grey);
  p->grey = NULL;
}
