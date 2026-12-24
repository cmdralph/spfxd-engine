// Numbers, sliders and the sums typed into them.
#include "helpers.h"

#include "ui/widgets.h"

typedef struct panel {
  double value, amount, level;
  spfx_ui_number_desc desc;
  story number, slider;
  bool hidden, disabled, mixed;
  int locks, unlocks;
} panel;

static void build(spfx_ui *ui, void *user) {
  panel *a = user;
  spfx_ui_box off = {.flags = a->disabled ? SPFX_UI_DISABLED : 0u};
  uint32_t mixed = a->mixed ? SPFX_UI_MIXED : 0u;
  a->desc.box.flags = mixed;
  spfx_ui_begin(ui, &off);
  note(&a->number, spfx_ui_number(ui, "Speed", &a->value, &a->desc));
  if (!a->hidden)
    note(&a->slider, spfx_ui_slider(ui, "Volume", &a->level, 0, 10,
                                    &(spfx_ui_box){.width = SPFX_UI_PT(216), .flags = mixed}));
  spfx_ui_button(ui, "Other", NULL);
  spfx_ui_end(ui);
}

static void lock(void *user, spfx_ui_surface surface, bool locked) {
  panel *a = *(panel **)user;
  (void)surface;
  if (locked)
    a->locks++;
  else
    a->unlocks++;
}

static panel *host_panel;

static void open_panel(ui_fixture *f, panel *a) {
  host_panel = a;
  spfx_ui_host host = {.user = &host_panel, .pointer_lock = lock};
  ui_fixture_open_with(f, &(spfx_ui_desc){.host = &host},
                       &(spfx_ui_surface_desc){.width = 300, .height = 300, .build = build, .user = a});
  settle(f);
}

TEST(sums_are_read_and_bad_ones_refused) {
  const struct {
    const char *text;
    double value;
  } good[] = {{"3*16+2", 50}, {"(1+2)*(3-4)/5", -0.6}, {"-+-2.5e1", 25}, {" 1,5 * 2 ", 3}, {".5+.5", 1},
              {"2--3", 5},    {"1/4*2", 0.5}};
  for (int i = 0; i < BAS_COUNT(good); i++) {
    double v = 0;
    CHECK(ui_expr_eval(bas_str(good[i].text), &v));
    CHECK_NEAR(v, good[i].value, 1e-12);
  }
  const char *bad[] = {"",    "2 3",  "1/0",     "1e999", "(1", "1)",  "2+",
                       "abc", "1..2", "1,000,0", "*2",    "()", "0x10"};
  for (int i = 0; i < BAS_COUNT(bad); i++) {
    double v = 7;
    if (ui_expr_eval(bas_str(bad[i]), &v)) test_fail(__FILE__, __LINE__, "\"%s\" was read.", bad[i]);
    CHECK(v == 7);
  }
  char deep[128];
  memset(deep, '(', 40);
  memcpy(deep + 40, "1", 2);
  double v = 7;
  CHECK(!ui_expr_eval(bas_str(deep), &v));
}

TEST(a_typed_sum_becomes_the_value) {
  panel a = {.value = 10};
  ui_fixture f;
  open_panel(&f, &a);
  SEES(&f, "number \"Speed\" value=\"10\"");
  click(&f, "Speed");
  write_text(&f, "3*16+2");
  CHECK_NEAR(a.value, 50, 0);
  press(&f, SPFX_UI_KEY_ENTER, 0);
  settle(&f);
  CHECK_STR(a.number.text, "BC K");
  LACKS(&f, "focused"); // Clicked into, so the next key goes to the game again.
  ui_fixture_close(&f);
}

TEST(enter_without_typing_changes_nothing) {
  panel a = {.value = 0.1234567};
  ui_fixture f;
  open_panel(&f, &a);
  click(&f, "Speed");
  press(&f, SPFX_UI_KEY_ENTER, 0);
  settle(&f);
  CHECK(a.value == 0.1234567);
  CHECK_STR(a.number.text, "");
  ui_fixture_close(&f);
}

TEST(a_bad_sum_stays_open_and_is_undone_when_left) {
  panel a = {.value = 10};
  ui_fixture f;
  open_panel(&f, &a);
  click(&f, "Speed");
  write_text(&f, "3");
  write_text(&f, "*");
  press(&f, SPFX_UI_KEY_ENTER, 0);
  SEES(&f, "value=\"3*\"");
  SEES(&f, "editing");
  click(&f, "Other");
  settle(&f);
  CHECK_NEAR(a.value, 10, 0);
  CHECK_STR(a.number.text, "BC CX");
  ui_fixture_close(&f);
}

TEST(escape_brings_the_old_number_back) {
  panel a = {.value = 10};
  ui_fixture f;
  open_panel(&f, &a);
  click(&f, "Speed");
  write_text(&f, "7");
  press(&f, SPFX_UI_KEY_ESCAPE, 0);
  settle(&f);
  CHECK_NEAR(a.value, 10, 0);
  CHECK_STR(a.number.text, "BC CX");
  ui_fixture_close(&f);
}

static void drag_to(ui_fixture *f, spfx_vec2 from, float by) {
  pointer(f, SPFX_UI_EVENT_POINTER_MOVE, from.x, from.y);
  pointer(f, SPFX_UI_EVENT_POINTER_DOWN, from.x, from.y);
  pointer(f, SPFX_UI_EVENT_POINTER_MOVE, from.x + by, from.y);
}

TEST(a_dragged_number_moves_by_steps_and_commits) {
  panel a = {.value = 1};
  ui_fixture f;
  open_panel(&f, &a);
  spfx_vec2 p = middle_of(&f, "Speed");
  drag_to(&f, p, 20);
  CHECK_INT(a.locks, 1);
  CHECK_NEAR(a.value, 1.16, 1e-9); // The 4 points that started the drag don't count.
  spfx_ui_feed(f.ui, f.surface,
               &(spfx_ui_event){.type = SPFX_UI_EVENT_POINTER_MOVE, .x = p.x + 20, .y = p.y, .dx = 30});
  ui_step(&f);
  CHECK_NEAR(a.value, 1.46, 1e-9);
  pointer(&f, SPFX_UI_EVENT_POINTER_UP, p.x + 20, p.y);
  settle(&f);
  CHECK_INT(a.unlocks, 1);
  CHECK_STR(a.number.text, "BC C K");
  LACKS(&f, "focused");
  ui_fixture_close(&f);
}

TEST(escape_cancels_a_drag) {
  panel a = {.value = 1};
  ui_fixture f;
  open_panel(&f, &a);
  spfx_vec2 p = middle_of(&f, "Speed");
  drag_to(&f, p, 40);
  press(&f, SPFX_UI_KEY_ESCAPE, 0);
  pointer(&f, SPFX_UI_EVENT_POINTER_UP, p.x + 40, p.y);
  settle(&f);
  CHECK_NEAR(a.value, 1, 0);
  CHECK_STR(a.number.text, "BC CX");
  CHECK_INT(a.unlocks, 1);
  ui_fixture_close(&f);
}

TEST(keys_pad_and_actions_change_a_number_within_its_limits) {
  panel a = {.value = 5, .desc = {.min = 0, .max = 6, .step = 1}};
  ui_fixture f;
  open_panel(&f, &a);
  CHECK(act(&f, "Speed", SPFX_UI_ACT_FOCUS, NULL));
  press(&f, SPFX_UI_KEY_UP, 0);
  press(&f, SPFX_UI_KEY_UP, 0);
  CHECK_NEAR(a.value, 6, 0);
  nav(&f, SPFX_UI_NAV_LEFT);
  CHECK_NEAR(a.value, 5, 0);
  CHECK(act(&f, "Speed", SPFX_UI_ACT_DECREMENT, NULL));
  CHECK_NEAR(a.value, 4, 0);
  CHECK(act(&f, "Speed", SPFX_UI_ACT_SET_VALUE, "100"));
  CHECK_NEAR(a.value, 6, 0);
  CHECK(act(&f, "Speed", SPFX_UI_ACT_SET_VALUE, "nonsense"));
  CHECK_NEAR(a.value, 6, 0);
  nav(&f, SPFX_UI_NAV_DOWN); // Up and down leave a number by pad.
  SEES(&f, "slider \"Volume\" value=\"0\" focused");
  ui_fixture_close(&f);
}

TEST(typing_over_a_focused_number_replaces_it) {
  panel a = {.value = 12};
  ui_fixture f;
  open_panel(&f, &a);
  CHECK(act(&f, "Speed", SPFX_UI_ACT_FOCUS, NULL));
  write_text(&f, "4");
  press(&f, SPFX_UI_KEY_ENTER, 0);
  settle(&f);
  CHECK_NEAR(a.value, 4, 0);
  CHECK_STR(a.number.text, "BC K");
  SEES(&f, "focused");
  ui_fixture_close(&f);
}

// The value it is given is one of several, so for the others it is a new one.
TEST(what_is_shown_as_different_can_be_set_to_the_value_it_is_given) {
  panel a = {.value = 5, .level = 5, .mixed = true, .desc = {.min = 0, .max = 6, .step = 1}};
  ui_fixture f;
  open_panel(&f, &a);
  CHECK(act(&f, "Speed", SPFX_UI_ACT_FOCUS, NULL));
  write_text(&f, "5");
  press(&f, SPFX_UI_KEY_ENTER, 0);
  settle(&f);
  CHECK_STR(a.number.text, "BC K");
  CHECK_NEAR(a.value, 5, 0);
  write_text(&f, "5");
  press(&f, SPFX_UI_KEY_ESCAPE, 0); // Given up, so everything goes back.
  settle(&f);
  CHECK_STR(a.number.text, "BC K BC CX");
  press(&f, SPFX_UI_KEY_ENTER, 0); // Nothing was typed.
  press(&f, SPFX_UI_KEY_ENTER, 0);
  CHECK_STR(a.number.text, "BC K BC CX");
  CHECK(act(&f, "Volume", SPFX_UI_ACT_SET_VALUE, "5"));
  CHECK_STR(a.slider.text, "BCK");
  a.mixed = false;
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  CHECK(act(&f, "Volume", SPFX_UI_ACT_SET_VALUE, "5"));
  CHECK(act(&f, "Speed", SPFX_UI_ACT_SET_VALUE, "5"));
  CHECK_STR(a.slider.text, "BCK");
  CHECK_STR(a.number.text, "BC K BC CX");
  ui_fixture_close(&f);
}

// A digit goes to all of them while it is typed, so erasing it has to take it back from all of them.
TEST(what_is_typed_over_different_values_and_erased_changes_none) {
  static const uint32_t ends[] = {SPFX_UI_KEY_ENTER, SPFX_UI_KEY_TAB};
  for (size_t i = 0; i < sizeof(ends) / sizeof(ends[0]); i++) {
    panel a = {.value = 4, .level = 5, .mixed = true, .desc = {.min = 0, .max = 6, .step = 1}};
    ui_fixture f;
    open_panel(&f, &a);
    CHECK(act(&f, "Speed", SPFX_UI_ACT_FOCUS, NULL));
    write_text(&f, "5");
    CHECK_NEAR(a.value, 5, 0); // Or this shows nothing.
    press(&f, SPFX_UI_KEY_BACKSPACE, 0);
    press(&f, ends[i], 0);
    settle(&f);
    CHECK_NEAR(a.value, 4, 0);
    CHECK(strchr(a.number.text, 'X') != NULL && strchr(a.number.text, 'K') == NULL);
    ui_fixture_close(&f);
  }
}

TEST(a_number_in_a_sentence_is_as_wide_as_its_text) {
  panel a = {.value = 1, .desc = {.box = {.width = {.min = 20}}}};
  ui_fixture f;
  open_panel(&f, &a);
  float narrow = ui_rect_at(&f, "Speed").w;
  CHECK(narrow >= 20 && narrow < 60);
  click(&f, "Speed");
  write_text(&f, "1234567890");
  float wide = ui_rect_at(&f, "Speed").w;
  CHECK(wide > narrow);
  press(&f, 'a', SPFX_UI_MOD_PRIMARY);
  write_text(&f, "2");
  CHECK_NEAR(ui_rect_at(&f, "Speed").w, wide, 0.01); // It only grows while it is edited.
  press(&f, SPFX_UI_KEY_ENTER, 0);
  settle(&f);
  CHECK(ui_rect_at(&f, "Speed").w < wide);
  ui_fixture_close(&f);
}

TEST(a_disabled_number_and_slider_take_nothing) {
  panel a = {.value = 3, .level = 3, .disabled = true};
  ui_fixture f;
  open_panel(&f, &a);
  CHECK(!act(&f, "Speed", SPFX_UI_ACT_INCREMENT, NULL));
  CHECK(!act(&f, "Volume", SPFX_UI_ACT_INCREMENT, NULL));
  spfx_vec2 p = middle_of(&f, "Speed");
  drag_to(&f, p, 40);
  pointer(&f, SPFX_UI_EVENT_POINTER_UP, p.x + 40, p.y);
  click(&f, "Volume");
  CHECK_NEAR(a.value, 3, 0);
  CHECK_NEAR(a.level, 3, 0);
  CHECK_STR(a.number.text, "");
  CHECK_STR(a.slider.text, "");
  ui_fixture_close(&f);
}

TEST(a_slider_follows_the_pointer_and_commits) {
  panel a = {0};
  ui_fixture f;
  open_panel(&f, &a);
  spfx_rect r = ui_rect_at(&f, "Volume");
  float y = r.y + r.h / 2;
  pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, r.x + r.w - 1, y);
  pointer(&f, SPFX_UI_EVENT_POINTER_DOWN, r.x + r.w - 1, y);
  CHECK_NEAR(a.level, 10, 0);
  pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, r.x + r.w / 2, y);
  CHECK_NEAR(a.level, 5, 1e-6);
  pointer(&f, SPFX_UI_EVENT_POINTER_UP, r.x + r.w / 2, y);
  settle(&f);
  CHECK_STR(a.slider.text, "BC C K");
  LACKS(&f, "focused");
  ui_fixture_close(&f);
}

TEST(escape_cancels_a_slider_drag) {
  panel a = {.level = 2};
  ui_fixture f;
  open_panel(&f, &a);
  spfx_rect r = ui_rect_at(&f, "Volume");
  float y = r.y + r.h / 2;
  pointer(&f, SPFX_UI_EVENT_POINTER_DOWN, r.x + r.w - 1, y);
  press(&f, SPFX_UI_KEY_ESCAPE, 0);
  pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, r.x + 1, y);
  pointer(&f, SPFX_UI_EVENT_POINTER_UP, r.x + 1, y);
  settle(&f);
  CHECK_NEAR(a.level, 2, 0);
  CHECK_STR(a.slider.text, "BC CX");
  ui_fixture_close(&f);
}

TEST(a_slider_that_vanishes_mid_drag_reports_no_end) {
  panel a = {0};
  ui_fixture f;
  open_panel(&f, &a);
  spfx_vec2 p = middle_of(&f, "Volume");
  pointer(&f, SPFX_UI_EVENT_POINTER_DOWN, p.x, p.y);
  a.hidden = true;
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  pointer(&f, SPFX_UI_EVENT_POINTER_UP, p.x, p.y);
  CHECK_STR(a.slider.text, "BC");
  CHECK(!spfx_ui_is_editing(f.ui));
  ui_fixture_close(&f);
}

TEST(a_slider_works_by_keys_and_actions) {
  panel a = {.level = 5};
  ui_fixture f;
  open_panel(&f, &a);
  CHECK(act(&f, "Volume", SPFX_UI_ACT_FOCUS, NULL));
  press(&f, SPFX_UI_KEY_RIGHT, 0);
  CHECK_NEAR(a.level, 5.1, 1e-9);
  press(&f, SPFX_UI_KEY_END, 0);
  CHECK_NEAR(a.level, 10, 0);
  press(&f, SPFX_UI_KEY_PAGE_DOWN, 0);
  CHECK_NEAR(a.level, 9, 1e-9);
  nav(&f, SPFX_UI_NAV_LEFT);
  CHECK_NEAR(a.level, 8.9, 1e-9);
  CHECK(act(&f, "Volume", SPFX_UI_ACT_SET_VALUE, "2+2"));
  CHECK_NEAR(a.level, 4, 0);
  CHECK(act(&f, "Volume", SPFX_UI_ACT_INCREMENT, NULL));
  CHECK_NEAR(a.level, 4.1, 1e-9);
  CHECK_STR(a.slider.text, "BCK BCK BCK BCK BCK BCK");
  ui_fixture_close(&f);
}

TEST(a_slider_tells_where_its_handle_is) {
  panel a = {.level = 10};
  ui_fixture f;
  open_panel(&f, &a);
  ui_surface *s = ui_inner(&f);
  const ui_node *slider = ui_node_by_id(s, ui_id_at(&f, "Volume").id);
  const ui_node *number = ui_node_by_id(s, ui_id_at(&f, "Speed").id);
  spfx_rect handle = {0};
  CHECK(ui_slider_handle(f.ui, slider, &handle));
  CHECK_NEAR(handle.x + handle.w, slider->rect.x + slider->rect.w, 0.01);
  CHECK(!ui_slider_handle(f.ui, number, &handle));
  ui_fixture_close(&f);
}

typedef struct narrow {
  double value;
  float width;
} narrow;

static void narrow_build(spfx_ui *ui, void *user) {
  narrow *a = user;
  spfx_ui_begin(ui, NULL);
  spfx_ui_number(ui, "Width", &a->value,
                 &(spfx_ui_number_desc){.box = {.width = SPFX_UI_PT(a->width)}, .prefix = "X", .unit = "m"});
  spfx_ui_end(ui);
}

TEST(a_narrow_number_gives_up_its_unit_and_then_its_prefix_before_a_digit) {
  narrow a = {.value = 1234.5, .width = 300};
  ui_fixture f;
  ui_fixture_open(&f, 400, 100, narrow_build, &a);
  settle(&f);
  ui_surface *s = ui_inner(&f);
  float before = 0, after = 0;
  int states = 0; // Bits: both shown, unit gone, both gone.
  for (float width = 100; width >= 20; width -= 1) {
    a.width = width;
    spfx_ui_invalidate(f.ui, f.surface);
    settle(&f);
    ui_number_sides(f.ui, s, ui_node_by_id(s, ui_id_at(&f, "Width").id), &before, &after);
    CHECK(before > 0 || after == 0); // The prefix never goes while the unit stays.
    states |= after > 0 ? 1 : before > 0 ? 2 : 4;
  }
  CHECK_INT(states, 7);
  SEES(&f, "value=\"1234.5 m\""); // What it says to a screen reader stays whole.
  ui_fixture_close(&f);
}

typedef struct units {
  double value;
} units;

static void units_build(spfx_ui *ui, void *user) {
  units *a = user;
  spfx_ui_begin(ui, NULL);
  static const char *const all[] = {"%", "°", "m", "°C"};
  for (int i = 0; i < 4; i++)
    spfx_ui_number(ui, all[i], &a->value,
                   &(spfx_ui_number_desc){.box = {.width = SPFX_UI_PT(200)}, .unit = all[i]});
  spfx_ui_end(ui);
}

TEST(a_percent_sign_and_a_degree_stand_close_to_the_number) {
  units a = {.value = 70};
  ui_fixture f;
  ui_fixture_open(&f, 400, 200, units_build, &a);
  settle(&f);
  ui_surface *s = ui_inner(&f);
  static const struct {
    const char *unit, *said;
    float gap;
  } wanted[] = {{"%", "value=\"70%\"", 1},
                {"°", "value=\"70°\"", 1},
                {"m", "value=\"70 m\"", 4},
                {"°C", "value=\"70 °C\"", 4}};
  for (int i = 0; i < 4; i++) {
    const ui_node *n = ui_node_by_id(s, ui_id_at(&f, wanted[i].unit).id);
    float before = 0, after = 0;
    ui_number_sides(f.ui, s, n, &before, &after);
    CHECK_NEAR(after - ui_text_span(f.ui, s, n, wanted[i].unit), wanted[i].gap, 0.001);
    SEES(&f, wanted[i].said);
  }
  ui_fixture_close(&f);
}

TEST(taking_hold_of_the_handle_changes_nothing_until_it_moves) {
  panel a = {.level = 5};
  ui_fixture f;
  open_panel(&f, &a);
  spfx_rect r = ui_rect_at(&f, "Volume");
  float middle = r.x + r.w / 2, y = r.y + r.h / 2; // The handle stands in the middle at half.
  pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, middle + 6, y);
  pointer(&f, SPFX_UI_EVENT_POINTER_DOWN, middle + 6, y);
  CHECK_NEAR(a.level, 5, 0);
  pointer(&f, SPFX_UI_EVENT_POINTER_UP, middle + 6, y);
  settle(&f);
  CHECK_NEAR(a.level, 5, 0);
  CHECK_STR(a.slider.text, "");
  CHECK(!spfx_ui_is_editing(f.ui));
  pointer(&f, SPFX_UI_EVENT_POINTER_DOWN, middle + 6, y);
  pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, middle + 26, y);
  CHECK_NEAR(a.level, 5 + 20.0 / 200 * 10, 1e-5); // As far as the pointer went: 200 points of travel.
  pointer(&f, SPFX_UI_EVENT_POINTER_UP, middle + 26, y);
  settle(&f);
  CHECK_STR(a.slider.text, "BC K");
  ui_fixture_close(&f);
}

TEST(a_number_drag_starts_where_the_threshold_ends) {
  panel a = {.value = 10, .desc = {.step = 1}};
  ui_fixture f;
  open_panel(&f, &a);
  spfx_vec2 p = middle_of(&f, "Speed");
  pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, p.x, p.y);
  pointer(&f, SPFX_UI_EVENT_POINTER_DOWN, p.x, p.y);
  pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, p.x + 3, p.y);
  CHECK_NEAR(a.value, 10, 0);
  pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, p.x + 5, p.y);
  CHECK_NEAR(a.value, 11, 0);
  pointer(&f, SPFX_UI_EVENT_POINTER_UP, p.x + 5, p.y);
  ui_fixture_close(&f);
}

TEST(a_focused_number_answers_the_clipboard_keys) {
  panel a = {.value = 12.345};
  ui_fixture f;
  open_panel(&f, &a);
  CHECK(act(&f, "Speed", SPFX_UI_ACT_FOCUS, NULL));
  press(&f, 'c', SPFX_UI_MOD_PRIMARY);
  CHECK(!spfx_ui_is_editing(f.ui));
  a.value = 0;
  press(&f, 'v', SPFX_UI_MOD_PRIMARY);
  settle(&f);
  CHECK_NEAR(a.value, 12.345, 1e-12);
  press(&f, SPFX_UI_KEY_ENTER, 0);
  settle(&f);
  a.value = 7;
  press(&f, 'x', SPFX_UI_MOD_PRIMARY);
  settle(&f);
  CHECK(spfx_ui_is_editing(f.ui));
  CHECK_NEAR(a.value, 7, 0); // Nothing is a number yet.
  SEES(&f, "number \"Speed\" value=\"\"");
  press(&f, SPFX_UI_KEY_ESCAPE, 0);
  settle(&f);
  a.value = 0;
  press(&f, 'v', SPFX_UI_MOD_PRIMARY);
  settle(&f);
  CHECK_NEAR(a.value, 7, 0); // What was cut.
  press(&f, SPFX_UI_KEY_ENTER, 0);
  settle(&f);
  press(&f, 'a', SPFX_UI_MOD_PRIMARY);
  settle(&f);
  CHECK(spfx_ui_is_editing(f.ui));
  write_text(&f, "5");
  CHECK_NEAR(a.value, 5, 0);
  ui_fixture_close(&f);
}

TEST(escape_lets_go_of_a_handle_that_was_only_held) {
  panel a = {.level = 5};
  ui_fixture f;
  open_panel(&f, &a);
  spfx_rect r = ui_rect_at(&f, "Volume");
  float middle = r.x + r.w / 2, y = r.y + r.h / 2;
  pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, middle, y);
  pointer(&f, SPFX_UI_EVENT_POINTER_DOWN, middle, y);
  press(&f, SPFX_UI_KEY_ESCAPE, 0);
  pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, middle + 50, y);
  pointer(&f, SPFX_UI_EVENT_POINTER_UP, middle + 50, y);
  settle(&f);
  CHECK_NEAR(a.level, 5, 0);
  CHECK_STR(a.slider.text, "");
  ui_fixture_close(&f);
}

// The line for where a number is in its range, as it was drawn: low, in the accent colour, at the lower edge.
static bool line_drawn(ui_fixture *f, const char *path) {
  const ui_draw_list *list = ui_surface_list(f->ui, f->surface);
  spfx_color accent = ui_color(f->ui, SPFX_UI_C_ACCENT);
  spfx_rect r = spfx_ui_rect_of(f->ui, ui_id_at(f, path));
  for (uint32_t i = 0; i < list->quad_count; i++) {
    const ui_quad *q = &list->quads[i];
    if (q->rect[0] == r.x && q->rect[3] == r.y + r.h && q->rect[3] - q->rect[1] < 4 &&
        fabs(q->color[0] - (double)accent.r * 255) < 1.5 && fabs(q->color[2] - (double)accent.b * 255) < 1.5)
      return true;
  }
  return false;
}

TEST(a_narrow_number_shows_its_range_only_while_it_is_dragged) {
  static const float widths[] = {160, 40};
  for (int narrow = 0; narrow < 2; narrow++) {
    panel a = {.value = 5, .desc = {.min = 0, .max = 10, .box = {.width = SPFX_UI_PT(widths[narrow])}}};
    ui_fixture f;
    open_panel(&f, &a);
    CHECK(!line_drawn(&f, "Speed"));
    spfx_vec2 p = middle_of(&f, "Speed");
    pointer(&f, SPFX_UI_EVENT_POINTER_MOVE, p.x, p.y);
    settle(&f);
    CHECK(line_drawn(&f, "Speed") == !narrow);
    drag_to(&f, p, 10);
    settle(&f);
    CHECK(line_drawn(&f, "Speed"));
    pointer(&f, SPFX_UI_EVENT_POINTER_UP, p.x + 10, p.y);
    ui_fixture_close(&f);
  }
}
