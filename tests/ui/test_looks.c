// Surfaces with a theme and preferences of their own beside others that use the context's, such as an editor
// around the interface of the game it shows.
#include "ui_fixture.h"

#include <spfx/ui_widgets.h>

typedef struct screen {
  double value;
  float row, moved; // What the build function was told.
  float target;
  bool popup_shown;
  const spfx_ui_surface_desc *change; // Given to its own surface in the next build.
  spfx_ui_surface self;
} screen;

static void draw_mark(spfx_ui_draw *draw, spfx_rect rect, void *user) {
  (void)user;
  spfx_ui_draw_rect(draw, rect, spfx_ui_draw_color(draw, SPFX_UI_C_WARNING), 2, 0, (spfx_color){0});
  spfx_ui_draw_text(draw, (spfx_vec2){rect.x, rect.y}, "Mark", 12, spfx_ui_draw_color(draw, SPFX_UI_C_TEXT));
}

// Something of every kind that looks up a token: text, rows, fields, custom drawing, a scrolling box, a tip
// and a popup with controls in it.
static void build(spfx_ui *ui, void *user) {
  screen *s = user;
  if (s->change) spfx_ui_surface_set(ui, s->self, s->change);
  s->change = NULL;
  s->row = spfx_ui_points(ui, SPFX_UI_N_ROW_H);
  spfx_ui_begin(ui, UI_BOX(.id = "panel", .layout = SPFX_UI_COLUMN, .style = SPFX_UI_STYLE_PANEL,
                           .width = SPFX_UI_PT(260), .height = SPFX_UI_PT(300), .gap = SPFX_UI_TOKEN(SPACE_S),
                           .pad_x = SPFX_UI_TOKEN(SPACE_M), .pad_y = SPFX_UI_TOKEN(SPACE_M)));
  spfx_ui_label(ui, "Settings", UI_BOX(.id = "title", .style = SPFX_UI_STYLE_HEADING));
  if (spfx_ui_button(ui, "More", UI_BOX(.id = "more", .tip = "Opens the rest.")))
    spfx_ui_popup_open(ui, "rest");
  s->popup_shown = spfx_ui_popup_begin(ui, "rest", UI_BOX(.id = "rest", .layout = SPFX_UI_COLUMN));
  if (s->popup_shown) {
    spfx_ui_leaf(ui, UI_BOX(.id = "row", .text = "Row", .height = SPFX_UI_TOKEN(ROW_H)));
    spfx_ui_slider(ui, "Volume", &s->value, 0, 10, UI_BOX(.id = "volume"));
    spfx_ui_button(ui, "Apply", UI_BOX(.id = "apply", .style = SPFX_UI_STYLE_PRIMARY, .tip = "Keeps them."));
    spfx_ui_popup_end(ui);
  }
  spfx_ui_number(ui, "Speed", &s->value, NULL);
  spfx_ui_leaf(ui,
               UI_BOX(.id = "mark", .width = SPFX_UI_PT(60), .height = SPFX_UI_PT(20), .draw = draw_mark));
  s->moved = spfx_ui_animate(ui, spfx_ui_last_id(ui), 1, s->target, SPFX_UI_D_MOVE);
  spfx_ui_begin(ui, UI_BOX(.id = "list", .layout = SPFX_UI_COLUMN, .flags = SPFX_UI_SCROLL_Y,
                           .height = SPFX_UI_PT(50)));
  for (int i = 0; i < 6; i++)
    spfx_ui_leaf(ui, UI_BOX(.text = "Item", .height = SPFX_UI_TOKEN(ROW_H), .key = (uint64_t)i + 1));
  spfx_ui_end(ui);
  spfx_ui_end(ui);
}

#define SURFACE(s) .width = 640, .height = 640, .build = build, .user = (s)

// Everything about it is unlike the default.
static spfx_ui_theme night_theme(void) {
  spfx_ui_theme theme;
  spfx_ui_theme_default(&theme);
  theme.color[SPFX_UI_DARK][SPFX_UI_C_SURFACE_1] = (spfx_color){0.2f, 0, 0.4f, 1};
  theme.number[SPFX_UI_COMPACT][SPFX_UI_N_SPACE_M] = 17;
  theme.text_weight[SPFX_UI_DARK] = 0.75f;
  return theme;
}

static const spfx_ui_prefs night = {.dark = true,
                                    .reduced_motion = true,
                                    .accent = {1, 0.5f, 0, 1},
                                    .zoom = 1.5f,
                                    .text_scale = 1.25f,
                                    .density = SPFX_UI_COMPACT};

static const ui_draw_list *picture(ui_fixture *f) {
  return ui_surface_list(f->ui, f->surface);
}

// The same quads, whatever place their glyphs have in the atlas.
static bool same_picture(const ui_draw_list *a, const ui_draw_list *b) {
  if (a->quad_count != b->quad_count || a->text_weight != b->text_weight) return false;
  for (uint32_t i = 0; i < a->quad_count; i++) {
    ui_quad x = a->quads[i], y = b->quads[i];
    if (x.kind == UI_QUAD_GLYPH) memcpy(x.uv, y.uv, sizeof(x.uv));
    if (memcmp(&x, &y, sizeof(x)) != 0) return false;
  }
  return true;
}

static void point_at(ui_fixture *f, const char *path, bool press) {
  spfx_rect r = ui_rect_at(f, path);
  float k = ui_inner(f)->scale, x = (r.x + r.w / 2) * k, y = (r.y + r.h / 2) * k;
  ui_feed_pointer(f, SPFX_UI_EVENT_POINTER_MOVE, x, y);
  if (press) ui_click(f, x, y);
}

TEST(surfaces_side_by_side_look_as_they_would_alone) {
  // Two contexts that each have one look, and one context with both.
  spfx_ui_theme theme = night_theme();
  screen day_screen = {0}, night_screen = {0}, both_day = {0}, both_night = {0};
  ui_fixture day_alone, night_alone, both;
  ui_fixture_open_with(&day_alone, &(spfx_ui_desc){0}, &(spfx_ui_surface_desc){SURFACE(&day_screen)});
  ui_fixture_open_with(&night_alone, &(spfx_ui_desc){.theme = &theme},
                       &(spfx_ui_surface_desc){SURFACE(&night_screen)});
  spfx_ui_set_prefs(night_alone.ui, &night);
  ui_fixture_open_with(&both, &(spfx_ui_desc){0}, &(spfx_ui_surface_desc){SURFACE(&both_day)});
  spfx_ui_surface first = both.surface;
  spfx_ui_surface second = spfx_ui_surface_create(
      both.ui, &(spfx_ui_surface_desc){SURFACE(&both_night), .theme = &theme, .prefs = &night});

  int tips = 0;
  for (int step = 0; step < 90; step++) {
    ui_step(&day_alone);
    ui_step(&night_alone);
    ui_step(&both);
    both.surface = first;
    CHECK(same_picture(picture(&both), picture(&day_alone)));
    CHECK_STR(ui_dump_of(&both), ui_dump_of(&day_alone));
    both.surface = second;
    CHECK(same_picture(picture(&both), picture(&night_alone)));
    CHECK_STR(ui_dump_of(&both), ui_dump_of(&night_alone));
    CHECK(!same_picture(picture(&day_alone), picture(&night_alone)));
    if (strstr(ui_dump_of(&both), "tooltip")) tips++;
    // The dark one opens its popup, then the light one does while the other shows a tooltip over it.
    ui_fixture *dark[] = {&night_alone, &both}, *light[] = {&day_alone, &both};
    for (int i = 0; i < 2; i++) {
      both.surface = second;
      if (step == 5) point_at(dark[i], "more", true);
      if (step == 15) point_at(dark[i], "apply", false);
      both.surface = first;
      if (step == 60) point_at(light[i], "more", true);
      if (step == 70) point_at(light[i], "row", false);
      if (step == 20) both_day.target = day_screen.target = both_night.target = night_screen.target = 9;
    }
  }
  CHECK(both_night.popup_shown);
  CHECK(both_day.popup_shown);
  CHECK(tips > 10);
  CHECK_NEAR(both_day.row, 26, 0);
  CHECK_NEAR(both_night.row, 22, 0);
  CHECK_NEAR(spfx_ui_points(both.ui, SPFX_UI_N_ROW_H), 26, 0); // Outside a build: the context's.
  ui_fixture_close(&day_alone);
  ui_fixture_close(&night_alone);
  ui_fixture_close(&both);
}

TEST(motion_follows_the_surface_even_from_outside_its_build) {
  screen calm = {0}, lively = {0};
  ui_fixture f;
  ui_fixture_open_with(&f, &(spfx_ui_desc){0}, &(spfx_ui_surface_desc){SURFACE(&lively)});
  spfx_ui_surface first = f.surface;
  f.surface = spfx_ui_surface_create(
      f.ui, &(spfx_ui_surface_desc){SURFACE(&calm), .prefs = &(spfx_ui_prefs){.reduced_motion = true}});
  ui_step(&f);
  calm.target = lively.target = 8;
  ui_step(&f);
  CHECK_NEAR(calm.moved, 8, 0);
  CHECK_NEAR(lively.moved, 0, 0);
  spfx_ui_id mark = ui_id_at(&f, "panel/mark");
  spfx_ui_animate(f.ui, mark, 2, 0, SPFX_UI_D_MOVE);
  CHECK_NEAR(spfx_ui_animate(f.ui, mark, 2, 5, SPFX_UI_D_MOVE), 5, 0);
  f.surface = first;
  mark = ui_id_at(&f, "panel/mark");
  spfx_ui_animate(f.ui, mark, 2, 0, SPFX_UI_D_MOVE);
  CHECK_NEAR(spfx_ui_animate(f.ui, mark, 2, 5, SPFX_UI_D_MOVE), 0, 0);
  ui_fixture_close(&f);
}

TEST(a_surface_keeps_its_own_and_takes_the_rest_from_the_context) {
  screen both = {0}, themed = {0}, preferring = {0};
  spfx_ui_theme theme = night_theme();
  theme.number[SPFX_UI_COMFORTABLE][SPFX_UI_N_ROW_H] = 31;
  theme.number[SPFX_UI_COMPACT][SPFX_UI_N_ROW_H] = 32;
  theme.number[SPFX_UI_TOUCH][SPFX_UI_N_ROW_H] = 33;
  spfx_ui_prefs prefs = {.density = SPFX_UI_COMPACT, .zoom = 2};
  ui_fixture f;
  ui_fixture_open_with(&f, &(spfx_ui_desc){0},
                       &(spfx_ui_surface_desc){SURFACE(&both), .theme = &theme, .prefs = &prefs});
  spfx_ui_surface with_theme =
      spfx_ui_surface_create(f.ui, &(spfx_ui_surface_desc){SURFACE(&themed), .theme = &theme});
  spfx_ui_surface with_prefs =
      spfx_ui_surface_create(f.ui, &(spfx_ui_surface_desc){SURFACE(&preferring), .prefs = &prefs});
  // They are copies.
  memset(&theme, 0xff, sizeof(theme));
  prefs = (spfx_ui_prefs){.density = SPFX_UI_TOUCH, .zoom = 7};
  ui_step(&f);
  CHECK_NEAR(both.row, 32, 0);
  CHECK_NEAR(themed.row, 31, 0);
  CHECK_NEAR(preferring.row, 22, 0);

  spfx_ui_theme other;
  spfx_ui_theme_default(&other);
  other.number[SPFX_UI_COMPACT][SPFX_UI_N_ROW_H] = 50;
  spfx_ui_set_theme(f.ui, &other);
  spfx_ui_set_prefs(f.ui, &(spfx_ui_prefs){.density = SPFX_UI_TOUCH, .zoom = 3, .dark = true});
  ui_step(&f);
  CHECK_NEAR(both.row, 32, 0);
  CHECK_NEAR(ui_inner(&f)->scale, 2, 0);
  CHECK_NEAR(picture(&f)->text_weight, 0.5, 0);
  CHECK_NEAR(themed.row, 33, 0);
  CHECK_NEAR(ui_surface_of(f.ui, with_theme)->scale, 3, 0);
  CHECK_NEAR(ui_surface_list(f.ui, with_theme)->text_weight, 0.75, 0);
  CHECK_NEAR(preferring.row, 50, 0);
  CHECK_NEAR(ui_surface_of(f.ui, with_prefs)->scale, 2, 0);
  ui_fixture_close(&f);
}

TEST(setting_a_surface_changes_its_look_or_takes_it_away) {
  screen s = {0};
  ui_fixture f;
  ui_fixture_open_with(&f, &(spfx_ui_desc){0}, &(spfx_ui_surface_desc){SURFACE(&s)});
  ui_step(&f);
  CHECK(!ui_inner(&f)->scheme); // Nothing is spent on a surface without a look of its own.
  s.self = f.surface;
  spfx_ui_surface_set(f.ui, f.surface, &(spfx_ui_surface_desc){SURFACE(&s), .prefs = &night});
  ui_step(&f);
  CHECK_NEAR(s.row, 22, 0);
  CHECK_NEAR(ui_inner(&f)->scale, 1.5, 0);
  // From inside its own build it counts at once, for the boxes that follow.
  spfx_ui_surface_desc touch = {SURFACE(&s), .prefs = &(spfx_ui_prefs){.density = SPFX_UI_TOUCH}};
  s.change = &touch;
  ui_step(&f);
  CHECK_NEAR(s.row, 44, 0);
  CHECK_NEAR(ui_inner(&f)->scale, 1, 0);
  int before = f.allocations;
  spfx_ui_surface_set(f.ui, f.surface, &touch);
  CHECK_INT(f.allocations, before);
  spfx_ui_surface_desc plain = {SURFACE(&s)};
  s.change = &plain;
  ui_step(&f);
  CHECK_NEAR(s.row, 26, 0);
  // A density that doesn't exist is the comfortable one, as for the context.
  spfx_ui_surface_set(f.ui, f.surface,
                      &(spfx_ui_surface_desc){SURFACE(&s), .prefs = &(spfx_ui_prefs){.density = 200}});
  ui_step(&f);
  CHECK_NEAR(s.row, 26, 0);
  spfx_ui_surface_destroy(f.ui, f.surface);
  CHECK_NEAR(spfx_ui_points(f.ui, SPFX_UI_N_ROW_H), 26, 0);
  ui_fixture_close(&f);
}
