// Which box gets the pointer, and that every press, release and click is told to exactly one build.
#include "ui_fixture.h"

typedef struct thing {
  spfx_ui_box box; // `offset` and sizes place it; boxes lie on top of each other in order.
  int holds;       // How many of the next things are inside it.
  bool menu;
  float grab;
  uint16_t actions;
  // What it heard.
  int pressed, activated, doubled, context;
  bool hovered, held, dragging;
  spfx_vec2 drag; // While dragging, and in the build told of the release.
  char value[32];
} thing;

typedef struct screen {
  ui_fixture f;
  thing things[8];
  int count;
  int popup; // The last things from here on are inside a popup; 0: none.
  bool open_popup, modal, leave_out_popup;
  int cursors;
} screen;

#define AT(x_, y_, w_, h_)                                                                                   \
  .offset = {x_, y_}, .width = SPFX_UI_PT(w_), .height = SPFX_UI_PT(h_), .layout = SPFX_UI_STACK

static int build_thing(spfx_ui *ui, screen *s, int i) {
  thing *t = &s->things[i];
  ui_node *n = ui_open(ui, &t->box, UI_W_BOX, NULL);
  n->decl.context_menu = t->menu;
  n->decl.grab = t->grab;
  n->decl.actions = t->actions;
  spfx_ui_signal now = ui_signal_of(ui->building, n);
  t->pressed += now.pressed;
  t->activated += now.activated;
  t->doubled += now.double_clicked;
  t->context += now.context;
  t->hovered = now.hovered;
  t->held = now.held;
  t->dragging = now.dragging;
  if (now.dragging) t->drag = now.drag;
  const ui_event *ev = ui_event_of(ui, n);
  if (ev && ev->action == SPFX_UI_ACT_SET_VALUE) snprintf(t->value, sizeof(t->value), "%s", ev->e.text);
  int next = i + 1;
  for (int child = 0; child < t->holds; child++) next = build_thing(ui, s, next);
  ui_close(ui);
  return next;
}

static void build_screen(spfx_ui *ui, void *user) {
  screen *s = user;
  int end = s->popup ? s->popup : s->count;
  for (int i = 0; i < end;) i = build_thing(ui, s, i);
  if (!s->popup) return;
  uint64_t id = ui_popup_id(ui, "popup");
  if (s->open_popup) ui_popup_push(ui, ui->building, id, s->modal);
  s->open_popup = false;
  if (ui_popup_index(ui->building, id) < 0 || s->leave_out_popup) return;
  ui_node *n = ui_open(ui,
                       UI_BOX(.id = "popup", .width = SPFX_UI_PT(50), .height = SPFX_UI_PT(50),
                              .layout = SPFX_UI_STACK, .flags = s->modal ? SPFX_UI_MODAL : 0),
                       UI_W_POPUP, "popup");
  n->decl.place = UI_PLACE_POINT;
  n->decl.anchor = (spfx_rect){100, 100, 0, 0};
  for (int i = s->popup; i < s->count;) i = build_thing(ui, s, i);
  ui_close(ui);
}

static void count_cursors(void *user, spfx_ui_surface surface, spfx_ui_cursor cursor) {
  (void)surface;
  (void)cursor;
  ((screen *)user)->cursors++;
}

static void show(screen *s) {
  while (s->count < BAS_COUNT(s->things) && s->things[s->count].box.id) s->count++;
  ui_fixture_open_with(
      &s->f, &(spfx_ui_desc){.host = &(spfx_ui_host){.user = s, .cursor = count_cursors}},
      &(spfx_ui_surface_desc){.width = 200, .height = 200, .build = build_screen, .user = s});
  ui_step(&s->f);
}

#define SHOW(s, ...)                                                                                         \
  screen s = {.things = {__VA_ARGS__}};                                                                      \
  show(&s)

static bool feed(screen *s, spfx_ui_event_type type, float x, float y) {
  return ui_feed_pointer(&s->f, type, x, y);
}
#define MOVE SPFX_UI_EVENT_POINTER_MOVE
#define DOWN SPFX_UI_EVENT_POINTER_DOWN
#define UP   SPFX_UI_EVENT_POINTER_UP

TEST(the_front_box_gets_the_click_and_one_build_sees_it) {
  SHOW(s, {.box = {.id = "back", AT(0, 0, 100, 100), .flags = SPFX_UI_CLICKABLE}},
       {.box = {.id = "front", AT(0, 0, 50, 50), .flags = SPFX_UI_CLICKABLE}});
  thing *back = &s.things[0], *front = &s.things[1];
  ui_click(&s.f, 10, 10);
  for (int i = 0; i < 4; i++) ui_step(&s.f);
  CHECK_INT(front->pressed, 1);
  CHECK_INT(front->activated, 1);
  CHECK_INT(back->pressed + back->activated, 0);
  ui_click(&s.f, 50, 10); // The right edge belongs to what is beside it.
  ui_step(&s.f);
  CHECK_INT(back->activated, 1);
  front->box.flags |= SPFX_UI_DISABLED;
  ui_step(&s.f);
  CHECK(feed(&s, DOWN, 10, 10)); // A disabled button still covers what is behind it.
  CHECK(feed(&s, UP, 10, 10));
  ui_step(&s.f);
  CHECK_INT(front->activated, 1);
  CHECK_INT(back->activated, 1);
  ui_fixture_close(&s.f);
}

TEST(several_clicks_in_one_update_all_arrive) {
  SHOW(s, {.box = {.id = "a", AT(0, 0, 50, 50), .flags = SPFX_UI_CLICKABLE}},
       {.box = {.id = "b", AT(60, 0, 50, 50), .flags = SPFX_UI_CLICKABLE}});
  for (int i = 0; i < 10; i++) ui_click(&s.f, i % 2 ? 70 : 10, 10);
  for (int i = 0; i < 10; i++) ui_step(&s.f); // An update ends after eight builds and goes on in the next.
  CHECK_INT(s.things[0].activated, 5);
  CHECK_INT(s.things[1].activated, 5);
  ui_fixture_close(&s.f);
}

TEST(only_boxes_that_show_something_take_the_pointer) {
  SHOW(
      s, {.box = {.id = "plain", AT(0, 0, 50, 50)}},
      {.box = {.id = "panel", AT(60, 0, 50, 50), .style = SPFX_UI_STYLE_PANEL}},
      {.box = {.id = "glass", AT(120, 0, 50, 50), .style = SPFX_UI_STYLE_PANEL, .flags = SPFX_UI_PASSTHROUGH},
       .holds = 1},
      {.box = {.id = "button", AT(0, 0, 20, 20), .flags = SPFX_UI_CLICKABLE}});
  CHECK(!feed(&s, MOVE, 10, 10));
  CHECK(feed(&s, MOVE, 70, 10));
  CHECK(!feed(&s, MOVE, 160, 10));
  CHECK(feed(&s, MOVE, 130, 10));
  ui_fixture_close(&s.f);
}

TEST(a_faded_out_box_takes_no_input) {
  SHOW(s, {.box = {.id = "half", AT(0, 0, 50, 50), .flags = SPFX_UI_CLICKABLE, .fade = 0.5f}},
       {.box = {.id = "gone", AT(60, 0, 50, 50), .style = SPFX_UI_STYLE_PANEL, .fade = 1}, .holds = 1},
       {.box = {.id = "inside", AT(0, 0, 50, 50), .flags = SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE}});
  CHECK(feed(&s, MOVE, 10, 10));
  CHECK(!feed(&s, MOVE, 70, 10));
  CHECK(!spfx_ui_perform(s.f.ui, s.f.surface, ui_id_at(&s.f, "inside"), SPFX_UI_ACT_ACTIVATE, NULL));
  feed(&s, MOVE, 70, 10);
  s.things[1].box.fade = 0;
  ui_step(&s.f);
  CHECK(s.things[2].hovered);
  s.things[1].box.fade = 1; // Gone from under the pointer, so nothing stays lit.
  ui_step(&s.f);
  CHECK(!s.things[2].hovered);
  ui_fixture_close(&s.f);
}

TEST(a_press_is_kept_until_the_release) {
  SHOW(s, {.box = {.id = "a", AT(0, 0, 50, 50), .flags = SPFX_UI_CLICKABLE}},
       {.box = {.id = "b", AT(60, 0, 50, 50), .flags = SPFX_UI_CLICKABLE}});
  thing *a = &s.things[0], *b = &s.things[1];
  CHECK(feed(&s, DOWN, 10, 10));
  CHECK(feed(&s, MOVE, 70, 10));
  ui_step(&s.f);
  CHECK(a->held && !a->hovered && !b->hovered);
  CHECK(feed(&s, MOVE, 150, 150)); // Nothing is there, but the drag is the interface's.
  CHECK(feed(&s, UP, 70, 10));
  ui_step(&s.f);
  CHECK_INT(a->activated + b->activated + b->pressed, 0);
  CHECK(!a->held && b->hovered);
  feed(&s, DOWN, 10, 10);
  feed(&s, MOVE, 70, 10);
  ui_step(&s.f);
  feed(&s, UP, 20, 10); // Back on it.
  ui_step(&s.f);
  CHECK_INT(a->activated, 1);
  ui_fixture_close(&s.f);
}

TEST(the_build_told_of_the_release_sees_the_last_movement) {
  SHOW(s, {.box = {.id = "a", AT(0, 0, 50, 50), .flags = SPFX_UI_CLICKABLE}});
  thing *a = &s.things[0];
  feed(&s, DOWN, 10, 10);
  feed(&s, MOVE, 12, 11);
  ui_step(&s.f);
  CHECK(!a->dragging); // A hand is never quite still.
  feed(&s, MOVE, 30, 10);
  feed(&s, UP, 45, 12);
  ui_step(&s.f);
  CHECK_NEAR(a->drag.x, 35, 0.001);
  CHECK_NEAR(a->drag.y, 2, 0.001);
  ui_step(&s.f);
  CHECK(!a->dragging);
  ui_fixture_close(&s.f);
}

TEST(losing_the_window_lets_go_without_a_click) {
  SHOW(s, {.box = {.id = "a", AT(0, 0, 50, 50), .flags = SPFX_UI_CLICKABLE}});
  thing *a = &s.things[0];
  feed(&s, DOWN, 10, 10);
  ui_step(&s.f);
  CHECK(a->held);
  CHECK(!feed(&s, SPFX_UI_EVENT_FOCUS_LOST, 0, 0));
  ui_step(&s.f);
  CHECK(!a->held);
  CHECK(feed(&s, UP, 10, 10)); // It comes late, and is still not the game's.
  ui_step(&s.f);
  CHECK_INT(a->activated, 0);
  ui_click(&s.f, 10, 10);
  ui_step(&s.f);
  CHECK_INT(a->activated, 1);
  ui_fixture_close(&s.f);
}

TEST(a_drag_that_began_in_the_game_stays_there) {
  SHOW(s, {.box = {.id = "a", AT(0, 0, 50, 50), .flags = SPFX_UI_CLICKABLE}});
  CHECK(!feed(&s, DOWN, 150, 150));
  CHECK(!feed(&s, MOVE, 10, 10));
  ui_step(&s.f);
  CHECK(!s.things[0].hovered);
  CHECK(!feed(&s, UP, 10, 10));
  ui_step(&s.f);
  CHECK_INT(s.things[0].activated, 0);
  CHECK(s.things[0].hovered);
  ui_fixture_close(&s.f);
}

TEST(a_double_click_comes_with_the_second_activation) {
  SHOW(s, {.box = {.id = "a", AT(0, 0, 50, 50), .flags = SPFX_UI_CLICKABLE}});
  for (uint8_t clicks = 1; clicks <= 2; clicks++) {
    spfx_ui_event e = {.type = DOWN, .x = 10, .y = 10, .clicks = clicks};
    spfx_ui_feed(s.f.ui, s.f.surface, &e);
    e.type = UP;
    spfx_ui_feed(s.f.ui, s.f.surface, &e);
    ui_step(&s.f);
    CHECK_INT(s.things[0].activated, clicks);
    CHECK_INT(s.things[0].doubled, clicks - 1);
  }
  ui_fixture_close(&s.f);
}

// The platform counts presses within half a second and 32 points, whatever lies there.
static void counted(screen *s, float x, float y, uint8_t clicks, bool touch) {
  spfx_ui_event e = {.type = DOWN, .x = x, .y = y, .clicks = clicks, .touch = touch};
  spfx_ui_feed(s->f.ui, s->f.surface, &e);
  e.type = UP;
  spfx_ui_feed(s->f.ui, s->f.surface, &e);
  ui_step(&s->f);
}

#define TWO_ROWS(s)                                                                                          \
  SHOW(s, {.box = {.id = "a", AT(0, 0, 100, 20), .flags = SPFX_UI_CLICKABLE}},                               \
       {.box = {.id = "b", AT(0, 20, 100, 20), .flags = SPFX_UI_CLICKABLE}});                                \
  thing *a = &s.things[0], *b = &s.things[1]

TEST(a_quick_press_on_the_next_row_is_its_first_click) {
  TWO_ROWS(s);
  counted(&s, 10, 10, 1, false);
  counted(&s, 10, 30, 2, false);
  CHECK_INT(b->activated, 1);
  CHECK_INT(b->doubled, 0);
  counted(&s, 10, 30, 3, false); // The platform counts on. For the row it is the second one.
  CHECK_INT(b->activated, 2);
  CHECK_INT(b->doubled, 1);
  counted(&s, 10, 10, 4, false);
  counted(&s, 10, 10, 1, false); // Much later, so it counts from the start.
  CHECK_INT(a->doubled, 0);
  counted(&s, 10, 10, 2, false);
  CHECK_INT(a->doubled, 1);
  ui_fixture_close(&s.f);
}

TEST(a_shaky_hand_can_double_click) {
  TWO_ROWS(s);
  counted(&s, 10, 10, 1, false);
  counted(&s, 38, 4, 2, false); // Far from the first one, but on the same row.
  CHECK_INT(a->doubled, 1);
  counted(&s, 10, 18, 1, false);
  counted(&s, 10, 21, 2, false); // On the next one, but hardly moved.
  CHECK_INT(b->doubled, 1);
  ui_fixture_close(&s.f);
}

// A list may scroll by itself after the first click. Whoever holds still has double clicked all the same.
TEST(a_double_click_needs_no_row_that_holds_still) {
  TWO_ROWS(s);
  counted(&s, 10, 30, 1, false);
  a->box.offset.y = 20;
  b->box.offset.y = 40;
  ui_step(&s.f);
  counted(&s, 10, 30, 2, false);
  CHECK_INT(a->doubled, 1);
  ui_fixture_close(&s.f);
}

TEST(a_finger_double_taps_as_the_platform_counts) {
  TWO_ROWS(s);
  counted(&s, 10, 10, 1, true);
  counted(&s, 10, 30, 2, true);
  CHECK_INT(b->doubled, 1);
  CHECK_INT(a->doubled, 0);
  ui_fixture_close(&s.f);
}

// A press and, after Ctrl may have been let go, its release. Both must be taken or not together.
static bool primary(screen *s, float x, float y, uint8_t mods, bool taken) {
  spfx_ui_event e = {.type = DOWN, .x = x, .y = y, .mods = mods};
  bool down = spfx_ui_feed(s->f.ui, s->f.surface, &e) == taken;
  ui_step(&s->f);
  feed(s, MOVE, x + 1, y);
  e = (spfx_ui_event){.type = UP, .x = x + 1, .y = y};
  bool up = spfx_ui_feed(s->f.ui, s->f.surface, &e) == taken;
  ui_step(&s->f);
  return down && up;
}

TEST(ctrl_and_the_primary_button_are_a_secondary_press_on_macos_only) {
#ifdef __APPLE__
  const int secondary = 1;
#else
  const int secondary = 0;
#endif
  SHOW(s, {.box = {.id = "row", AT(0, 0, 100, 50)}, .holds = 1, .menu = true},
       {.box = {.id = "button", AT(0, 0, 50, 50), .flags = SPFX_UI_CLICKABLE}});
  CHECK(primary(&s, 10, 10, SPFX_UI_MOD_CTRL, true));
  CHECK_INT(s.things[0].context, secondary);
  CHECK_INT(s.things[1].pressed, 1 - secondary);
  CHECK_INT(s.things[1].activated, 1 - secondary);
  CHECK(!s.things[1].held);
  CHECK(primary(&s, 10, 10, 0, true)); // The next press is an ordinary one again.
  CHECK_INT(s.things[1].activated, 2 - secondary);
  CHECK(primary(&s, 10, 10, SPFX_UI_MOD_CTRL | SPFX_UI_MOD_SUPER, true)); // With Cmd it stays primary.
  CHECK_INT(s.things[1].activated, 3 - secondary);
  CHECK_INT(s.things[0].context, secondary);
  // Where only a secondary press is taken, this one is too.
  CHECK(primary(&s, 80, 10, SPFX_UI_MOD_CTRL, secondary != 0));
  CHECK_INT(s.things[0].context, 2 * secondary);
  // Outside everything it stays the game's, from press to release.
  CHECK(primary(&s, 190, 90, SPFX_UI_MOD_CTRL, false));
  CHECK_INT(s.things[0].context, 2 * secondary);
  ui_fixture_close(&s.f);
}

TEST(a_secondary_click_goes_to_the_box_with_the_menu) {
  SHOW(s, {.box = {.id = "row", AT(0, 0, 100, 50)}, .holds = 1, .menu = true},
       {.box = {.id = "button", AT(0, 0, 50, 50), .flags = SPFX_UI_CLICKABLE}});
  spfx_ui_event e = {.type = DOWN, .button = 1, .x = 10, .y = 10};
  CHECK(spfx_ui_feed(s.f.ui, s.f.surface, &e));
  ui_step(&s.f);
  CHECK_INT(s.things[0].context, 1);
  CHECK_INT(s.things[1].context + s.things[1].pressed, 0);
  e.x = 80; // Beside the button, where the row takes nothing but this.
  CHECK(spfx_ui_feed(s.f.ui, s.f.surface, &e));
  ui_step(&s.f);
  CHECK_INT(s.things[0].context, 2);
  e.type = UP;
  CHECK(spfx_ui_feed(s.f.ui, s.f.surface, &e));
  CHECK(!feed(&s, MOVE, 80, 10));
  ui_fixture_close(&s.f);
}

TEST(a_row_stays_hovered_over_its_buttons) {
  SHOW(s, {.box = {.id = "row", AT(0, 0, 100, 50), .flags = SPFX_UI_CLICKABLE}, .holds = 1},
       {.box = {.id = "button", AT(50, 0, 50, 50), .flags = SPFX_UI_CLICKABLE}});
  thing *row = &s.things[0], *button = &s.things[1];
  feed(&s, MOVE, 60, 10);
  for (int i = 0; i < 20; i++) ui_step(&s.f);
  CHECK(row->hovered && button->hovered);
  CHECK_NEAR(ui_node_by_id(ui_inner(&s.f), ui_id_at(&s.f, "row").id)->hover_t, 1, 0.001);
  feed(&s, DOWN, 10, 10);
  feed(&s, MOVE, 60, 10);
  ui_step(&s.f);
  CHECK(row->hovered && !button->hovered); // The row holds the pointer.
  feed(&s, UP, 60, 10);
  feed(&s, MOVE, 150, 10);
  ui_step(&s.f);
  CHECK(!row->hovered && !button->hovered);
  ui_fixture_close(&s.f);
}

TEST(a_thin_splitter_is_easy_to_grab) {
  SHOW(
      s, {.box = {.id = "split", AT(0, 0, 200, 200)}, .holds = 3},
      {.box = {.id = "left", AT(0, 0, 99, 200), .style = SPFX_UI_STYLE_PANEL}},
      {.box = {.id = "bar", AT(99, 0, 1, 200), .flags = SPFX_UI_CLICKABLE, .cursor = SPFX_UI_CURSOR_RESIZE_X},
       .grab = 4},
      {.box = {.id = "right", AT(100, 0, 100, 200), .flags = SPFX_UI_CLICKABLE}},
      {.box = {.id = "floating", AT(90, 100, 20, 50), .style = SPFX_UI_STYLE_PANEL}});
  thing *bar = &s.things[2], *right = &s.things[3];
  ui_click(&s.f, 96, 10);
  ui_step(&s.f);
  CHECK_INT(bar->pressed, 1);
  CHECK_INT(ui_inner(&s.f)->cursor, SPFX_UI_CURSOR_RESIZE_X);
  ui_click(&s.f, 103, 10);
  ui_step(&s.f);
  CHECK_INT(bar->pressed, 2);
  ui_click(&s.f, 105, 10);
  ui_click(&s.f, 94, 10);
  ui_click(&s.f, 98, 120); // Under a panel that floats over the split.
  ui_step(&s.f);
  CHECK_INT(bar->pressed, 2);
  CHECK_INT(right->pressed, 1);
  ui_fixture_close(&s.f);
}

TEST(the_cursor_follows_the_box_under_it) {
  SHOW(s,
       {.box = {.id = "view",
                AT(0, 0, 100, 100),
                .style = SPFX_UI_STYLE_PANEL,
                .cursor = SPFX_UI_CURSOR_CROSSHAIR},
        .holds = 1},
       {.box = {.id = "button", AT(0, 0, 50, 50), .flags = SPFX_UI_CLICKABLE}});
  CHECK_INT(s.cursors, 0);
  feed(&s, MOVE, 70, 70);
  ui_step(&s.f);
  ui_step(&s.f);
  CHECK_INT(ui_inner(&s.f)->cursor, SPFX_UI_CURSOR_CROSSHAIR);
  CHECK_INT(s.cursors, 1);
  feed(&s, MOVE, 10, 10);
  ui_step(&s.f);
  CHECK_INT(ui_inner(&s.f)->cursor, SPFX_UI_CURSOR_ARROW);
  feed(&s, MOVE, 70, 70);
  ui_step(&s.f);
  feed(&s, MOVE, 150, 150);
  ui_step(&s.f);
  CHECK_INT(ui_inner(&s.f)->cursor, SPFX_UI_CURSOR_ARROW);
  ui_fixture_close(&s.f);
}

static spfx_ui_cursor cursor_at(screen *s, spfx_ui_event_type type, float x, float y) {
  feed(s, type, x, y);
  ui_step(&s->f);
  return ui_inner(&s->f)->cursor;
}

TEST(a_scene_that_lets_the_pointer_through_still_shows_its_cursor) {
  SHOW(s,
       {.box = {.id = "scene",
                AT(0, 0, 200, 200),
                .flags = SPFX_UI_PASSTHROUGH,
                .cursor = SPFX_UI_CURSOR_CROSSHAIR}},
       {.box =
            {.id = "handle", AT(0, 0, 20, 20), .flags = SPFX_UI_PASSTHROUGH, .cursor = SPFX_UI_CURSOR_HAND}},
       {.box = {.id = "panel", AT(150, 0, 50, 200), .style = SPFX_UI_STYLE_PANEL}});
  CHECK_INT(cursor_at(&s, MOVE, 50, 50), SPFX_UI_CURSOR_CROSSHAIR);
  CHECK(!feed(&s, MOVE, 60, 60));                              // It takes nothing.
  CHECK_INT(cursor_at(&s, MOVE, 10, 10), SPFX_UI_CURSOR_HAND); // The one in front.
  CHECK_INT(cursor_at(&s, MOVE, 170, 50), SPFX_UI_CURSOR_ARROW);
  // A drag that began in the scene keeps its cursor over everything, and the scene may change it.
  CHECK_INT(cursor_at(&s, DOWN, 50, 50), SPFX_UI_CURSOR_CROSSHAIR);
  CHECK_INT(cursor_at(&s, MOVE, 10, 10), SPFX_UI_CURSOR_CROSSHAIR);
  CHECK_INT(cursor_at(&s, MOVE, 170, 50), SPFX_UI_CURSOR_CROSSHAIR);
  s.things[0].box.cursor = SPFX_UI_CURSOR_HAND;
  CHECK_INT(cursor_at(&s, MOVE, 171, 50), SPFX_UI_CURSOR_HAND);
  CHECK_INT(cursor_at(&s, UP, 171, 50), SPFX_UI_CURSOR_ARROW);
  // One that began on a panel doesn't take the scene's.
  CHECK(feed(&s, DOWN, 170, 50));
  CHECK_INT(cursor_at(&s, UP, 170, 50), SPFX_UI_CURSOR_ARROW);
  s.things[0].box.fade = 1;
  CHECK_INT(cursor_at(&s, MOVE, 50, 50), SPFX_UI_CURSOR_ARROW);
  ui_fixture_close(&s.f);
}

TEST(a_dialog_hides_the_cursor_of_the_scene_behind_it) {
  screen s = {.things = {{.box = {.id = "scene",
                                  AT(0, 0, 200, 200),
                                  .flags = SPFX_UI_PASSTHROUGH,
                                  .cursor = SPFX_UI_CURSOR_CROSSHAIR}},
                         {.box = {.id = "item", AT(0, 0, 50, 20), .flags = SPFX_UI_CLICKABLE}}},
              .popup = 1,
              .open_popup = true,
              .modal = true};
  show(&s);
  CHECK_INT(cursor_at(&s, MOVE, 50, 50), SPFX_UI_CURSOR_ARROW);
  ui_fixture_close(&s.f);
}

#define POPUP_SCREEN(s, is_modal)                                                                            \
  screen s = {.things = {{.box = {.id = "a", AT(0, 0, 50, 50), .flags = SPFX_UI_CLICKABLE}},                 \
                         {.box = {.id = "item", AT(0, 0, 50, 20), .flags = SPFX_UI_CLICKABLE}}},             \
              .popup = 1,                                                                                    \
              .open_popup = true,                                                                            \
              .modal = is_modal};                                                                            \
  show(&s)

TEST(a_press_beside_a_popup_only_closes_it) {
  POPUP_SCREEN(s, false);
  thing *a = &s.things[0], *item = &s.things[1];
  CHECK_RECT(ui_rect_at(&s.f, "popup"), 100, 100, 50, 50);
  ui_click(&s.f, 110, 110);
  ui_step(&s.f);
  CHECK_INT(item->activated, 1);
  CHECK_INT(ui_inner(&s.f)->popup_count, 1);
  ui_click(&s.f, 110, 140); // On the popup's own ground.
  ui_step(&s.f);
  CHECK_INT(ui_inner(&s.f)->popup_count, 1);
  CHECK(feed(&s, SPFX_UI_EVENT_SCROLL, 190, 190)); // Over the game, which mustn't scroll now.
  CHECK(feed(&s, DOWN, 10, 10));
  CHECK(feed(&s, UP, 10, 10));
  ui_step(&s.f);
  CHECK_INT(ui_inner(&s.f)->popup_count, 0);
  CHECK_INT(a->pressed + a->activated, 0);
  CHECK(!feed(&s, SPFX_UI_EVENT_SCROLL, 190, 190));
  ui_click(&s.f, 10, 10);
  ui_step(&s.f);
  CHECK_INT(a->activated, 1);
  ui_fixture_close(&s.f);
}

// The press that closes a popup clicks nothing, so the one after it is no second click of anything.
TEST(a_press_that_closes_a_popup_is_no_first_click) {
  SHOW(s, {.box = {.id = "a", AT(0, 0, 50, 20), .flags = SPFX_UI_CLICKABLE}},
       {.box = {.id = "b", AT(0, 20, 50, 20), .flags = SPFX_UI_CLICKABLE}},
       {.box = {.id = "item", AT(0, 0, 50, 20), .flags = SPFX_UI_CLICKABLE}});
  counted(&s, 10, 10, 1, false);
  s.popup = 2;
  s.open_popup = true;
  ui_step(&s.f);
  CHECK_INT(ui_inner(&s.f)->popup_count, 1);
  counted(&s, 10, 30, 1, false);
  CHECK_INT(ui_inner(&s.f)->popup_count, 0);
  CHECK_INT(s.things[1].activated, 0);
  counted(&s, 10, 30, 2, false);
  CHECK_INT(s.things[1].activated, 1);
  CHECK_INT(s.things[1].doubled, 0);
  // Also where the same box was clicked before the popup opened, and with a finger.
  for (int touch = 0; touch < 2; touch++) {
    counted(&s, 10, 30, 1, touch);
    s.things[1].activated = s.things[1].doubled = 0;
    s.open_popup = true;
    ui_step(&s.f);
    CHECK_INT(ui_inner(&s.f)->popup_count, 1);
    counted(&s, 10, 30, 1, touch);
    counted(&s, 10, 30, 2, touch);
    CHECK_INT(s.things[1].activated, 1);
    CHECK_INT(s.things[1].doubled, 0);
    counted(&s, 10, 30, 3, touch); // This is the second one on it.
    CHECK_INT(s.things[1].doubled, 1);
  }
  ui_fixture_close(&s.f);
}

TEST(a_popup_closes_when_it_is_no_longer_built) {
  POPUP_SCREEN(s, false);
  ui_step(&s.f);
  CHECK_INT(ui_inner(&s.f)->popup_count, 1);
  s.leave_out_popup = true;
  ui_step(&s.f);
  CHECK_INT(ui_inner(&s.f)->popup_count, 0);
  ui_fixture_close(&s.f);
}

TEST(a_modal_popup_keeps_everything_to_itself) {
  POPUP_SCREEN(s, true);
  thing *a = &s.things[0];
  CHECK(feed(&s, MOVE, 10, 10));
  CHECK(feed(&s, DOWN, 10, 10));
  CHECK(feed(&s, UP, 10, 10));
  ui_step(&s.f);
  CHECK(!a->hovered);
  CHECK_INT(a->pressed, 0);
  CHECK_INT(ui_inner(&s.f)->popup_count, 1);
  CHECK(ui_feed_key(&s.f, 'x', 0));
  CHECK(!spfx_ui_perform(s.f.ui, s.f.surface, ui_id_at(&s.f, "a"), SPFX_UI_ACT_ACTIVATE, NULL));
  CHECK(spfx_ui_perform(s.f.ui, s.f.surface, ui_id_at(&s.f, "item"), SPFX_UI_ACT_ACTIVATE, NULL));
  ui_step(&s.f);
  CHECK_INT(s.things[1].activated, 1);
  CHECK(ui_feed_key(&s.f, SPFX_UI_KEY_ESCAPE, 0));
  ui_step(&s.f);
  CHECK_INT(ui_inner(&s.f)->popup_count, 0);
  CHECK(!ui_feed_key(&s.f, 'y', 0));
  ui_fixture_close(&s.f);
}

TEST(actions_can_be_performed_without_a_pointer) {
  SHOW(s,
       {.box = {.id = "a", AT(0, 0, 50, 50), .flags = SPFX_UI_CLICKABLE},
        .menu = true,
        .actions = 1 << SPFX_UI_ACT_SET_VALUE},
       {.box = {.id = "off", AT(60, 0, 50, 50), .flags = SPFX_UI_CLICKABLE | SPFX_UI_DISABLED}});
  spfx_ui *ui = s.f.ui;
  thing *a = &s.things[0];
  spfx_ui_id id = ui_id_at(&s.f, "a"), off = ui_id_at(&s.f, "off");
  CHECK(spfx_ui_perform(ui, s.f.surface, id, SPFX_UI_ACT_ACTIVATE, NULL));
  CHECK(spfx_ui_perform(ui, s.f.surface, id, SPFX_UI_ACT_MENU, NULL));
  CHECK(spfx_ui_perform(ui, s.f.surface, id, SPFX_UI_ACT_SET_VALUE, "twelve"));
  ui_step(&s.f);
  CHECK_INT(a->activated, 1);
  CHECK_INT(a->context, 1);
  CHECK_STR(a->value, "twelve");
  CHECK(!spfx_ui_perform(ui, s.f.surface, id, SPFX_UI_ACT_FOCUS, NULL)); // It can't have the focus.
  CHECK(!spfx_ui_perform(ui, s.f.surface, id, SPFX_UI_ACT_INCREMENT, NULL));
  CHECK(!spfx_ui_perform(ui, s.f.surface, id, (spfx_ui_action)40, NULL));
  CHECK(!spfx_ui_perform(ui, s.f.surface, off, SPFX_UI_ACT_ACTIVATE, NULL));
  CHECK(!spfx_ui_perform(ui, s.f.surface, (spfx_ui_id){12345}, SPFX_UI_ACT_ACTIVATE, NULL));
  CHECK(!spfx_ui_perform(ui, (spfx_ui_surface){999}, id, SPFX_UI_ACT_ACTIVATE, NULL));
  ui_fixture_close(&s.f);
}

TEST(a_full_queue_drops_movement_but_never_a_press) {
  SHOW(s, {.box = {.id = "a", AT(0, 0, 50, 50), .flags = SPFX_UI_CLICKABLE}});
  for (int i = 0; i < 2000; i++) { // Alternating, so that neighbours can't be joined.
    feed(&s, MOVE, (float)(i % 50), 10);
    feed(&s, SPFX_UI_EVENT_SCROLL, 10, 10);
  }
  CHECK(feed(&s, DOWN, 10, 10));
  CHECK(feed(&s, UP, 10, 10));
  CHECK(ui_inner(&s.f)->events.count <= UI_MAX_EVENTS + 2);
  ui_step(&s.f);
  CHECK_INT(s.things[0].activated, 1);
  ui_fixture_close(&s.f);
}

TEST(nonsense_events_do_no_harm) {
  SHOW(s, {.box = {.id = "a", AT(0, 0, 50, 50), .flags = SPFX_UI_CLICKABLE}});
  spfx_ui *ui = s.f.ui;
  CHECK(!spfx_ui_feed(ui, s.f.surface, NULL));
  CHECK(!spfx_ui_feed(ui, s.f.surface, &(spfx_ui_event){.type = 200}));
  CHECK(!spfx_ui_feed(ui, (spfx_ui_surface){0}, &(spfx_ui_event){.type = DOWN}));
  CHECK(!spfx_ui_feed(ui, s.f.surface, &(spfx_ui_event){.type = DOWN, .button = 77}));
  CHECK(!spfx_ui_feed(ui, s.f.surface, &(spfx_ui_event){.type = SPFX_UI_EVENT_TEXT}));
  CHECK(!spfx_ui_feed(ui, s.f.surface, &(spfx_ui_event){.type = SPFX_UI_EVENT_NAV, .nav = 99}));
  CHECK(!spfx_ui_feed(ui, s.f.surface, &(spfx_ui_event){.type = UP, .x = 10, .y = 10})); // Never pressed.
  feed(&s, MOVE, NAN, INFINITY);
  feed(&s, DOWN, -INFINITY, NAN);
  feed(&s, UP, 1e38f, -1e38f);
  spfx_ui_feed(ui, s.f.surface, &(spfx_ui_event){.type = SPFX_UI_EVENT_SCROLL, .dx = NAN, .dy = INFINITY});
  ui_step(&s.f);
  CHECK_INT(s.things[0].activated, 0);
  ui_click(&s.f, 10, 10);
  ui_step(&s.f);
  CHECK_INT(s.things[0].activated, 1);
  ui_fixture_close(&s.f);
}

TEST(tips_know_how_long_the_pointer_has_rested) {
  SHOW(s,
       {.box = {.id = "off", AT(0, 0, 50, 50), .flags = SPFX_UI_CLICKABLE | SPFX_UI_DISABLED, .tip = "Why"},
        .holds = 1},
       {.box = {.id = "inside", AT(0, 0, 20, 20), .style = SPFX_UI_STYLE_PANEL}});
  const ui_surface *inner = ui_inner(&s.f);
  CHECK(inner->over == 0);
  feed(&s, MOVE, 30, 30);
  ui_step(&s.f);
  uint64_t since = s.f.now;
  CHECK(inner->over == ui_id_at(&s.f, "off").id);
  feed(&s, MOVE, 10, 10); // Onto something inside it, which has no tip of its own.
  ui_step(&s.f);
  CHECK(inner->over == ui_id_at(&s.f, "off").id);
  CHECK(inner->over_since_ns == since);
  feed(&s, MOVE, 100, 100);
  ui_step(&s.f);
  CHECK(inner->over == 0);
  ui_fixture_close(&s.f);
}
