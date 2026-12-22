// Photographs every control in every state, theme and density on each graphics backend. The pictures are for
// people: they lie in SPFX_TEST_OUTPUT, in a folder for each backend. The test itself checks that the
// backends agree, that nothing was reported and that a screen is one call.
#include "page.h"

typedef struct studio {
  gpu_test *g;
  spfx_ui *ui;
  uint64_t now;
  int reports;
  char report[512];
} studio;

typedef struct theme_mode {
  const char *name;
  bool dark, contrast;
} theme_mode;
static const theme_mode modes[] = {{"light", false, false},
                                   {"dark", true, false},
                                   {"light-contrast", false, true},
                                   {"dark-contrast", true, true}};

static void hear(void *user, const spfx_diag *diag) {
  studio *s = user;
  s->reports++;
  SDL_snprintf(s->report, sizeof(s->report), "%s: %s", diag->code, diag->message);
}

static void studio_open(studio *s, gpu_test *g, bool system_fonts) {
  *s = (studio){.g = g, .now = 1000000000};
  s->ui = spfx_ui_create(&(spfx_ui_desc){.diag = {hear, s}, .bundled_fonts_only = !system_fonts});
  ui_painter painter = ui_painter_gfx(g->gfx, (spfx_allocator){0}, NULL, NULL);
  CHECK(painter.draw != NULL);
  ui_set_painter(s->ui, painter);
}

static void studio_close(studio *s) {
  spfx_ui_destroy(s->ui);
  if (s->reports) test_fail(__FILE__, __LINE__, "%s: the UI reported %s", s->g->name, s->report);
}

static void step(studio *s, uint64_t ms) {
  s->now += ms * 1000000;
  spfx_ui_update(s->ui, s->now);
}

// Lets fades reach their end.
static void settle(studio *s) {
  step(s, 16);
  step(s, 400);
  step(s, 16);
}

static spfx_ui_surface add_surface(studio *s, spfx_ui_build_fn build, void *user, float width, float height,
                                   float scale) {
  return spfx_ui_surface_create(s->ui, &(spfx_ui_surface_desc){.width = width * scale,
                                                               .height = height * scale,
                                                               .scale = scale,
                                                               .on_demand = true,
                                                               .build = build,
                                                               .user = user});
}

// More than a handful of colours, or something went missing. And no place without a surface: the desktop, or
// whatever is behind, would show there and take the contrast from the text.
static void check_covered(const canvas *c, const char *name) {
  int changes = 0, holes = 0;
  size_t count = (size_t)c->width * (size_t)c->height;
  for (size_t i = 1; i < count; i++) changes += memcmp(c->pixels + i * 4, c->pixels + i * 4 - 4, 4) != 0;
  for (size_t i = 0; i < count; i++) holes += c->pixels[i * 4 + 3] != 255;
  if (holes) test_fail(__FILE__, __LINE__, "%s has %d pixels that nothing covers.", name, holes);
  if (changes < 2000) test_fail(__FILE__, __LINE__, "%s is almost empty: %d edges.", name, changes);
}

// The first backend's picture is kept in the folder above, and the others must look the same.
static void compare(const studio *s, const canvas *c, const char *name) {
  static struct {
    char name[64];
    uint8_t *pixels;
    size_t size;
  } first[64];
  static int count;
  size_t size = (size_t)c->width * (size_t)c->height * 4;
  int i = 0;
  while (i < count && strcmp(first[i].name, name) != 0) i++;
  if (i == count) {
    if (count == BAS_COUNT(first)) {
      test_fail(__FILE__, __LINE__, "There are more pictures than the test can compare.");
      return;
    }
    SDL_strlcpy(first[i].name, name, sizeof(first[i].name));
    first[i].pixels = SDL_malloc(size);
    first[i].size = size;
    memcpy(first[i].pixels, c->pixels, size);
    count++;
    return;
  }
  int worst = 0, different = 0;
  for (size_t k = 0; k < size && first[i].size == size; k++) {
    int off = SDL_abs(first[i].pixels[k] - c->pixels[k]);
    worst = SDL_max(worst, off);
    different += off > 1;
  }
  if (different || first[i].size != size)
    test_fail(__FILE__, __LINE__, "%s: %s differs from the first backend in %d values, by up to %d.",
              s->g->name, name, different, worst);
  SDL_free(first[i].pixels);
  first[i] = first[--count];
}

static void finish(const studio *s, canvas *c, const char *name) {
  canvas_read(c);
  check_covered(c, name);
  canvas_save(c, name);
  compare(s, c, name);
  canvas_close(c);
}

static void set_look(studio *s, const theme_mode *mode, spfx_ui_density density) {
  spfx_ui_set_prefs(
      s->ui,
      &(spfx_ui_prefs){.dark = mode->dark, .high_contrast = mode->contrast, .density = (uint8_t)density});
}

static void feed(studio *s, spfx_ui_surface surface, spfx_ui_event event) {
  spfx_ui_feed(s->ui, surface, &event);
}

// What the pointer does before the picture is taken, at a place in points.
typedef struct gesture {
  spfx_vec2 at;
  bool click;
} gesture;

static void make(studio *s, spfx_ui_surface surface, const gesture *g, float scale) {
  spfx_ui_event event = {.type = SPFX_UI_EVENT_POINTER_MOVE, .x = g->at.x * scale, .y = g->at.y * scale};
  feed(s, surface, event);
  if (g->click) {
    event.type = SPFX_UI_EVENT_POINTER_DOWN;
    feed(s, surface, event);
    event.type = SPFX_UI_EVENT_POINTER_UP;
    feed(s, surface, event);
  }
  step(s, 16);
  step(s, 600); // Tooltips wait before they come.
  settle(s);
}

static void photograph_page(studio *s, const char *name, spfx_ui_build_fn build, void *user, float width,
                            float height, float scale, const gesture *g) {
  canvas c;
  canvas_open(&c, s->g->gfx, (int)(width * scale), (int)(height * scale));
  spfx_ui_surface surface = add_surface(s, build, user, width, height, scale);
  settle(s);
  if (g) make(s, surface, g, scale);
  uint64_t hash = ui_surface_list(s->ui, surface)->hash;
  CHECK_INT(ui_surface_list(s->ui, surface)->cmd_count, 1);
  spfx_ui_invalidate(s->ui, surface);
  step(s, 16);
  CHECK(ui_surface_list(s->ui, surface)->hash == hash);
  CHECK(gfx_frame_begin(s->g->gfx));
  ui_render(s->ui, surface, c.target, true);
  finish(s, &c, name);
  spfx_ui_surface_destroy(s->ui, surface);
}

// ---- Controls ----

// Brings the cell into its state the way a user would.
static void act(studio *s, spfx_ui_surface surface, const control_page *cell, float scale) {
  spfx_vec2 at = control_place(s->ui, cell);
  spfx_ui_event event = {.type = SPFX_UI_EVENT_POINTER_MOVE, .x = at.x * scale, .y = at.y * scale};
  if (cell->state == HOVERED || cell->state == PRESSED) feed(s, surface, event);
  event.type = SPFX_UI_EVENT_POINTER_DOWN;
  if (cell->state == PRESSED) feed(s, surface, event);
  if (cell->state == FOCUSED)
    feed(s, surface, (spfx_ui_event){.type = SPFX_UI_EVENT_KEY_DOWN, .key = SPFX_UI_KEY_TAB});
}

static void photograph_controls(studio *s, const char *name, float scale) {
  canvas c;
  canvas_open(&c, s->g->gfx, (int)(CONTROL_PAGE_WIDTH * scale), (int)(CONTROL_PAGE_HEIGHT * scale));
  control_page cell = {.row = -1};
  spfx_ui_surface surface =
      add_surface(s, build_control_page, &cell, CONTROL_PAGE_WIDTH, CONTROL_PAGE_HEIGHT, scale);
  settle(s);
  CHECK(gfx_frame_begin(s->g->gfx));
  ui_render(s->ui, surface, c.target, true);
  for (cell.row = 0; cell.row < CONTROL_COUNT; cell.row++)
    for (int state = 0; state < STATE_COUNT; state++) {
      cell.state = (cell_state)state;
      spfx_ui_invalidate(s->ui, surface);
      step(s, 16);
      act(s, surface, &cell, scale);
      settle(s);
      ui_render(s->ui, surface, c.target, false);
      feed(s, surface, (spfx_ui_event){.type = SPFX_UI_EVENT_FOCUS_LOST});
      feed(s, surface, (spfx_ui_event){.type = SPFX_UI_EVENT_POINTER_LEAVE});
      step(s, 16);
    }
  finish(s, &c, name);
  spfx_ui_surface_destroy(s->ui, surface);
}

TEST(every_control_in_every_state_and_theme) {
  for (gpu_test g = {0}; gpu_next(&g);) {
    studio s;
    studio_open(&s, &g, false);
    char name[64];
    for (int i = 0; i < BAS_COUNT(modes); i++) {
      set_look(&s, &modes[i], SPFX_UI_COMFORTABLE);
      SDL_snprintf(name, sizeof(name), "controls-%s-1x", modes[i].name);
      photograph_controls(&s, name, 1);
      SDL_snprintf(name, sizeof(name), "controls-%s-2x", modes[i].name);
      photograph_controls(&s, name, 2);
    }
    set_look(&s, &modes[0], SPFX_UI_COMFORTABLE);
    photograph_controls(&s, "controls-light-1.5x", 1.5f);
    studio_close(&s);
  }
}

TEST(text_icons_and_surfaces) {
  for (gpu_test g = {0}; gpu_next(&g);) {
    studio s;
    studio_open(&s, &g, false);
    char name[64];
    for (int i = 0; i < 2; i++)
      for (int twice = 2; twice <= 4; twice++) { // Half scales.
        set_look(&s, &modes[i], SPFX_UI_COMFORTABLE);
        SDL_snprintf(name, sizeof(name), "text-%s-%gx", modes[i].name, twice / 2.0);
        photograph_page(&s, name, build_text_page, NULL, TEXT_PAGE_WIDTH, TEXT_PAGE_HEIGHT, (float)twice / 2,
                        NULL);
      }
    studio_close(&s);
    // The same with the fonts of this machine, to hold beside its own programs.
    studio_open(&s, &g, true);
    for (int i = 0; i < 2; i++)
      for (int scale = 1; scale <= 2; scale++) {
        set_look(&s, &modes[i], SPFX_UI_COMFORTABLE);
        SDL_snprintf(name, sizeof(name), "text-%s-system-%dx", modes[i].name, scale);
        photograph_page(&s, name, build_text_page, NULL, TEXT_PAGE_WIDTH, TEXT_PAGE_HEIGHT, (float)scale,
                        NULL);
      }
    studio_close(&s);
  }
}

static void photograph_screen(studio *s, const char *name, screen_popup popup, float scale,
                              const gesture *g) {
  screen_page page;
  screen_page_open(&page, popup);
  photograph_page(s, name, build_screen_page, &page, SCREEN_PAGE_WIDTH, SCREEN_PAGE_HEIGHT, scale, g);
  screen_page_close(&page);
}

TEST(controls_together_on_a_screen) {
  for (gpu_test g = {0}; gpu_next(&g);) {
    studio s;
    studio_open(&s, &g, true);
    char name[64];
    for (int i = 0; i < BAS_COUNT(modes); i++) {
      set_look(&s, &modes[i], SPFX_UI_COMFORTABLE);
      SDL_snprintf(name, sizeof(name), "screen-%s-1x", modes[i].name);
      photograph_screen(&s, name, NO_POPUP, 1, NULL);
      SDL_snprintf(name, sizeof(name), "screen-%s-2x", modes[i].name);
      photograph_screen(&s, name, i % 2 ? DIALOG_POPUP : MENU_POPUP, 2, NULL);
    }
    const gesture open_menu = {{20, 12}, true}, over_delete = {{900, 260}, false},
                  over_log = {{560, 560}, false};
    for (int i = 0; i < 2; i++) {
      set_look(&s, &modes[i], SPFX_UI_COMFORTABLE);
      SDL_snprintf(name, sizeof(name), "screen-%s-menu", modes[i].name);
      photograph_screen(&s, name, NO_POPUP, 2, &open_menu);
      SDL_snprintf(name, sizeof(name), "screen-%s-tip", modes[i].name);
      photograph_screen(&s, name, NO_POPUP, 2, &over_delete);
      SDL_snprintf(name, sizeof(name), "screen-%s-scroll", modes[i].name);
      photograph_screen(&s, name, NO_POPUP, 2, &over_log);
    }
    set_look(&s, &modes[1], SPFX_UI_COMFORTABLE);
    photograph_screen(&s, "screen-dark-1.5x", NO_POPUP, 1.5f, NULL);
    set_look(&s, &modes[0], SPFX_UI_COMPACT);
    photograph_screen(&s, "screen-compact", NO_POPUP, 2, NULL);
    set_look(&s, &modes[0], SPFX_UI_TOUCH);
    photograph_screen(&s, "screen-touch", NO_POPUP, 2, NULL);
    studio_close(&s);
  }
}
