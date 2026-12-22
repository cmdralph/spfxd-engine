// When a surface builds, how often, and what it says about drawing and sleeping.
#include "ui_fixture.h"

extern const unsigned char txt_builtin_font[];
extern const size_t txt_builtin_font_size;

typedef struct screen {
  int builds;
  const char *text;
  bool invalidate_once, animate;
  float value, target;
  spfx_ui_surface destroy; // Destroyed during the next build.
  int activated;
} screen;

static void build_screen(spfx_ui *ui, void *user) {
  screen *s = user;
  s->builds++;
  spfx_ui_leaf(ui, UI_BOX(.id = "label", .text = s->text ? s->text : "Text"));
  if (s->animate) s->value = spfx_ui_animate(ui, spfx_ui_last_id(ui), 0, s->target, SPFX_UI_D_MOVE);
  spfx_ui_leaf(ui, UI_BOX(.id = "button", .flags = SPFX_UI_CLICKABLE, .width = SPFX_UI_PT(20),
                          .height = SPFX_UI_PT(20)));
  s->activated += spfx_ui_get_signal(ui, spfx_ui_last_id(ui)).activated;
  if (s->invalidate_once) {
    s->invalidate_once = false;
    spfx_ui_invalidate(ui, (spfx_ui_surface){0});
  }
  if (s->destroy.id) {
    spfx_ui_surface_destroy(ui, s->destroy);
    s->destroy.id = 0;
  }
}

static void open_on_demand(ui_fixture *f, screen *s, bool audit) {
  ui_fixture_open_with(f, &(spfx_ui_desc){.audit_redraw = audit},
                       &(spfx_ui_surface_desc){
                           .width = 200, .height = 100, .on_demand = true, .build = build_screen, .user = s});
}

TEST(an_idle_on_demand_surface_sleeps) {
  ui_fixture f;
  screen s = {0};
  open_on_demand(&f, &s, false);
  spfx_ui_update_result r = ui_step(&f);
  CHECK_INT(s.builds, 1);
  CHECK(r.redraw);
  CHECK(r.wake_after_ns == SPFX_UI_SLEEP);
  for (int i = 0; i < 5; i++) {
    r = ui_step(&f);
    CHECK(!r.redraw && r.wake_after_ns == SPFX_UI_SLEEP);
  }
  CHECK_INT(s.builds, 1);
  spfx_ui_invalidate(f.ui, f.surface);
  spfx_ui_invalidate(f.ui, f.surface);
  r = ui_step(&f);
  CHECK_INT(s.builds, 2);
  CHECK(r.redraw); // Equal boxes, but a texture may have new pixels.
  ui_fixture_close(&f);
}

TEST(other_surfaces_build_every_update_and_draw_only_what_changed) {
  ui_fixture f;
  screen s = {0};
  ui_fixture_open(&f, 200, 100, build_screen, &s);
  CHECK(ui_step(&f).redraw);
  spfx_ui_update_result r = ui_step(&f);
  CHECK_INT(s.builds, 2);
  CHECK(!r.redraw);
  CHECK_INT(r.wake_after_ns, 16000000);
  s.text = "Other";
  CHECK(ui_step(&f).redraw);
  ui_fixture_close(&f);
}

typedef struct shared {
  spfx_ui_surface shown_in;
  int data, shown;
  bool change;
} shared;

static void build_reader(spfx_ui *ui, void *user) {
  shared *d = user;
  d->shown = d->data;
  spfx_ui_leaf(ui, UI_BOX(.id = "data"));
}

static void build_writer(spfx_ui *ui, void *user) {
  shared *d = user;
  if (!d->change) return;
  d->change = false;
  d->data++;
  spfx_ui_invalidate(ui, d->shown_in);
}

TEST(a_surface_changed_by_a_later_one_asks_for_another_update) {
  ui_fixture f;
  shared d = {.data = 1};
  ui_fixture_open_with(
      &f, &(spfx_ui_desc){0},
      &(spfx_ui_surface_desc){
          .width = 100, .height = 100, .on_demand = true, .build = build_reader, .user = &d});
  d.shown_in = f.surface;
  spfx_ui_surface writer = spfx_ui_surface_create(
      f.ui, &(spfx_ui_surface_desc){
                .width = 100, .height = 100, .on_demand = true, .build = build_writer, .user = &d});
  CHECK(ui_step(&f).wake_after_ns == SPFX_UI_SLEEP);
  d.change = true;
  spfx_ui_invalidate(f.ui, writer);
  CHECK_INT(ui_step(&f).wake_after_ns, 0); // The reader had its turn before the data changed.
  CHECK(ui_step(&f).wake_after_ns == SPFX_UI_SLEEP);
  CHECK_INT(d.shown, 2);
  ui_fixture_close(&f);
}

TEST(invalidating_inside_a_build_runs_one_more_pass) {
  ui_fixture f;
  screen s = {.invalidate_once = true};
  open_on_demand(&f, &s, false);
  ui_step(&f);
  CHECK_INT(s.builds, 2);
  ui_fixture_close(&f);
}

static void build_restless(spfx_ui *ui, void *user) {
  ++*(int *)user;
  spfx_ui_invalidate(ui, (spfx_ui_surface){0});
}

TEST(at_most_eight_passes_run_and_the_rest_waits) {
  ui_fixture f;
  int builds = 0;
  ui_fixture_open_with(
      &f, &(spfx_ui_desc){0},
      &(spfx_ui_surface_desc){
          .width = 10, .height = 10, .on_demand = true, .build = build_restless, .user = &builds});
  spfx_ui_update_result r = ui_step(&f);
  CHECK_INT(builds, 8);
  CHECK_INT(r.wake_after_ns, 0);
  ui_fixture_close(&f);
}

TEST(each_event_is_seen_by_one_build_however_many_are_queued) {
  ui_fixture f;
  screen s = {0};
  open_on_demand(&f, &s, false);
  ui_step(&f);
  float y = ui_rect_at(&f, "button").y + 5;
  for (int i = 0; i < 20; i++) ui_click(&f, 5, y);
  s.builds = 0;
  spfx_ui_update_result r = ui_step(&f);
  CHECK_INT(s.builds, 8); // Four clicks: a press and a release each take one.
  CHECK_INT(s.activated, 4);
  CHECK_INT(r.wake_after_ns, 0);
  for (int i = 0; i < 8; i++) ui_step(&f);
  CHECK_INT(s.activated, 20);
  while (ui_step(&f).wake_after_ns != SPFX_UI_SLEEP) continue;
  CHECK_INT(s.activated, 20);
  ui_fixture_close(&f);
}

TEST(an_animation_asks_for_frames_until_it_arrives) {
  ui_fixture f;
  screen s = {.animate = true, .target = 10};
  open_on_demand(&f, &s, false);
  CHECK(ui_step(&f).wake_after_ns == SPFX_UI_SLEEP);
  CHECK_NEAR(s.value, 10, 0); // It starts where it's going.
  s.target = 20;
  spfx_ui_invalidate(f.ui, f.surface);
  CHECK_INT(ui_step(&f).wake_after_ns, 0);
  CHECK_NEAR(s.value, 10, 0);
  float last = s.value;
  int frames = 0;
  while (ui_step(&f).wake_after_ns == 0 && frames < 100) {
    CHECK(s.value > last);
    last = s.value;
    frames++;
  }
  CHECK_NEAR(s.value, 20, 0);
  CHECK(frames >= 8 && frames <= 11); // 160 ms.
  spfx_ui_set_prefs(f.ui, &(spfx_ui_prefs){.reduced_motion = true});
  s.target = 0;
  CHECK(ui_step(&f).wake_after_ns == SPFX_UI_SLEEP);
  CHECK_NEAR(s.value, 0, 0);
  ui_fixture_close(&f);
}

TEST(hovering_fades_in_and_then_rests) {
  ui_fixture f;
  screen s = {0};
  open_on_demand(&f, &s, false);
  ui_step(&f);
  spfx_rect button = ui_rect_at(&f, "button");
  ui_feed_pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, button.x + 5, button.y + 5);
  int frames = 1;
  while (ui_step(&f).wake_after_ns == 0 && frames < 50) frames++;
  CHECK(frames >= 4 && frames <= 8); // 80 ms.
  CHECK_NEAR(ui_node_by_id(ui_inner(&f), ui_id_at(&f, "button").id)->hover_t, 1, 0);
  ui_fixture_close(&f);
}

TEST(audit_mode_names_the_box_that_changed_unannounced) {
  ui_fixture f;
  screen s = {0};
  open_on_demand(&f, &s, true);
  ui_step(&f);
  ui_step(&f);
  CHECK_INT(f.reports, 0);
  s.text = "Changed";
  ui_step(&f);
  CHECK_INT(f.reports, 1);
  CHECK_STR(f.code, "ui.missed-invalidate");
  CHECK(strstr(f.text, "\"Changed\""));
  s.text = "Announced";
  spfx_ui_invalidate(f.ui, f.surface);
  ui_step(&f);
  CHECK_INT(f.reports, 1);
  ui_fixture_close(&f);
}

TEST(a_surface_may_destroy_itself_and_others_while_building) {
  ui_fixture f;
  screen a = {0}, b = {0}, c = {0};
  ui_fixture_open(&f, 100, 100, build_screen, &a);
  spfx_ui_surface_desc desc = {.width = 100, .height = 100, .build = build_screen, .user = &b};
  spfx_ui_surface second = spfx_ui_surface_create(f.ui, &desc);
  desc.user = &c;
  spfx_ui_surface third = spfx_ui_surface_create(f.ui, &desc);
  ui_step(&f);
  b.destroy = second;
  a.destroy = third;
  a.builds = b.builds = c.builds = 0;
  ui_step(&f);
  CHECK_INT(a.builds, 1);
  CHECK_INT(b.builds, 1);
  CHECK_INT(c.builds, 0); // It was gone before its turn.
  ui_step(&f);
  CHECK_INT(b.builds, 1);
  CHECK_INT(f.reports, 0);
  spfx_ui_surface_destroy(f.ui, second);
  spfx_ui_invalidate(f.ui, third);
  CHECK(!spfx_ui_feed(f.ui, third, &(spfx_ui_event){.type = SPFX_UI_EVENT_POINTER_MOVE}));
  CHECK_INT(f.reports, 1);
  CHECK_STR(f.code, "ui.dead-surface");
  ui_fixture_close(&f);
}

TEST(surfaces_are_refused_without_a_build_function_or_beyond_the_limit) {
  ui_fixture f;
  screen s = {0};
  ui_fixture_open(&f, 100, 100, build_screen, &s);
  CHECK(!spfx_ui_surface_create(f.ui, &(spfx_ui_surface_desc){.width = 10, .height = 10}).id);
  CHECK_INT(f.reports, 1);
  spfx_ui_surface_desc desc = {.build = build_screen, .user = &s}; // No size: never built.
  for (int i = 1; i < UI_MAX_SURFACES; i++) CHECK(spfx_ui_surface_create(f.ui, &desc).id);
  CHECK(!spfx_ui_surface_create(f.ui, &desc).id);
  CHECK_INT(f.reports, 2);
  CHECK_STR(f.code, "ui.surface-refused");
  ui_step(&f);
  CHECK_INT(s.builds, 1);
  ui_fixture_close(&f);
}

typedef struct hud {
  int score;
  spfx_ui_id id;
} hud;

static void build_hud(spfx_ui *ui, void *user) {
  hud *h = user;
  char text[32];
  snprintf(text, sizeof(text), "Score %d", h->score % 10);
  spfx_ui_begin(ui, UI_BOX(.width = SPFX_UI_GROW, .height = SPFX_UI_GROW));
  spfx_ui_leaf(ui, UI_BOX(.text = text, .flags = SPFX_UI_TABULAR));
  for (uint64_t i = 1; i <= 20; i++) {
    spfx_ui_begin(ui, UI_BOX(.key = i, .layout = SPFX_UI_ROW, .flags = SPFX_UI_CLICKABLE));
    spfx_ui_leaf(ui, UI_BOX(.text = "Item"));
    spfx_ui_animate(ui, spfx_ui_last_id(ui), 1, h->score & 8 ? 1.0f : 0.0f, SPFX_UI_D_FADE);
    spfx_ui_end(ui);
  }
  spfx_ui_shortcut(ui, SPFX_UI_MOD_PRIMARY, 's');
  spfx_ui_end(ui);
}

TEST(a_steady_screen_asks_for_no_memory) {
  ui_fixture f;
  hud h = {0};
  ui_fixture_open(&f, 300, 600, build_hud, &h);
  for (int i = 0; i < 60; i++, h.score++) {
    ui_feed_pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, 5, (float)(i * 7 % 300));
    ui_click(&f, 5, (float)(i * 7 % 300));
    ui_step(&f);
  }
  int before = f.allocations;
  for (int i = 0; i < 1000; i++, h.score++) {
    ui_feed_pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, 5, (float)(i * 7 % 300));
    ui_click(&f, 5, (float)(i * 7 % 300));
    ui_step(&f);
  }
  CHECK_INT(f.allocations, before);
  ui_fixture_close(&f);
}

// ---- Letters that wait for a font ----

#define KANJI "\u660E" // Only the last font offered has it.

typedef struct slow_fonts {
  uint64_t now;
  int asked;
} slow_fonts;

static uint64_t slow_clock(void *user) {
  return ((slow_fonts *)user)->now;
}

// Each question uses up what a frame may spend.
static bool slow_fallback(void *user, const txt_face_request *request, txt_face_ref *out) {
  static const char *const offers[] = {"tests/data/fonts/TestVRTR-Regular.otf",
                                       "tests/data/fonts/NotoColorEmoji.subset.ttf",
                                       "tests/data/fonts/Mplus1p-six-kanji.ttf"};
  slow_fonts *fonts = user;
  fonts->asked++;
  fonts->now += TXT_SYSTEM_FONT_MS * 1000000ull;
  if (request->attempt >= BAS_COUNT(offers)) return false;
  snprintf(out->path, sizeof(out->path), "%s", offers[request->attempt]);
  return true;
}

static void use_slow_fonts(ui_fixture *f, slow_fonts *fonts) {
  txt_desc desc = {.builtin_ui = {txt_builtin_font, txt_builtin_font_size},
                   .os = {.user = fonts, .fallback_face = slow_fallback},
                   .clock_ns = slow_clock,
                   .clock_user = fonts};
  txt_destroy(f->ui->text);
  f->ui->text = txt_create(&desc);
  CHECK(f->ui->text != NULL);
}

TEST(letters_that_wait_for_a_font_come_without_input) {
  ui_fixture f;
  slow_fonts fonts = {0};
  screen s = {.text = KANJI}, other = {0};
  open_on_demand(&f, &s, false);
  use_slow_fonts(&f, &fonts);
  spfx_ui_surface second = spfx_ui_surface_create(
      f.ui, &(spfx_ui_surface_desc){
                .width = 200, .height = 100, .on_demand = true, .build = build_screen, .user = &other});
  spfx_ui_update_result r = ui_step(&f);
  float boxes = ui_rect_at(&f, "label").w;
  CHECK(r.redraw);
  CHECK(r.wake_after_ns == 0);
  r = ui_step(&f);
  CHECK_NEAR(ui_rect_at(&f, "label").w, boxes, 0);
  CHECK(!r.redraw); // Still the same box, so there's nothing to show yet.
  CHECK(r.wake_after_ns == 0);
  r = ui_step(&f);
  CHECK_INT(fonts.asked, 3);
  CHECK(ui_rect_at(&f, "label").w > boxes + 1); // A kanji is an em wide, the box only 0.6 of one.
  CHECK(r.redraw);
  CHECK(r.wake_after_ns == SPFX_UI_SLEEP);

  // At rest, without one more frame.
  int builds = s.builds, others = other.builds;
  for (int i = 0; i < 5; i++) {
    r = ui_step(&f);
    CHECK(!r.redraw && r.wake_after_ns == SPFX_UI_SLEEP);
  }
  CHECK_INT(s.builds, builds);
  CHECK_INT(other.builds, others);
  CHECK_INT(fonts.asked, 3);
  spfx_ui_surface_destroy(f.ui, second);
  ui_fixture_close(&f);
}
