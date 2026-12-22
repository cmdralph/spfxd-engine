// Where the keyboard and the pad go: order, scopes, popups that borrow the focus, shortcuts and edits.
#include "ui_fixture.h"

#include <spfx/ui_widgets.h>

typedef struct item {
  const char *id;
  float x, y; // Each is 40 by 20.
  uint32_t flags;
  uint8_t widget, keys;
  bool no_tab, no_click_focus, cancels, gone;
  int scope; // Inside a FOCUS_SCOPE box called "scope" while this is set and equal to the one before.
  int heard; // Keys, texts and navigation it was given.
  uint32_t last_key;
  int activated;
  char text[64];
} item;

typedef struct screen {
  ui_fixture f;
  item items[8];
  int popup; // Items from here on are in a popup, 0: none.
  bool open_popup, modal, on_demand;
  spfx_ui_id focus;
  int global, scoped, in_popup; // Shortcuts that fired: Primary+S each.
  bool ask_popup;
  uint64_t edit; // Starts an edit there.
  int committed, others_during_commit;
} screen;

#define CAN (SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE)

static void build_item(spfx_ui *ui, screen *s, item *t) {
  if (t->gone) return;
  ui_node *n = ui_open(ui,
                       UI_BOX(.id = t->id, .offset = {t->x, t->y}, .width = SPFX_UI_PT(40),
                              .height = SPFX_UI_PT(20), .flags = t->flags),
                       (ui_widget)t->widget, t->id);
  if (t->keys) n->decl.keys = t->keys;
  n->decl.no_tab = t->no_tab;
  n->decl.no_click_focus = t->no_click_focus;
  n->decl.cancels = t->cancels;
  ui_surface *surface = ui->building;
  t->activated += ui_signal_of(surface, n).activated;
  const ui_event *ev = ui_event_of(ui, n);
  if (ev) {
    t->heard++;
    t->last_key = ev->e.key;
    if (ev->e.type == SPFX_UI_EVENT_TEXT) snprintf(t->text, sizeof(t->text), "%s", ev->e.text);
  }
  if (s->edit == n->id && n->id) {
    surface->editing = n->id;
    s->edit = 0;
  }
  if (surface->editing == n->id && surface->commit_edit) s->committed++;
  if (surface->commit_edit && (ev || ui_signal_of(surface, n).pressed)) s->others_during_commit++;
  ui_close(ui);
}

static void build_items(spfx_ui *ui, screen *s, int from, int to) {
  int scope = 0;
  for (int i = from; i < to && s->items[i].id; i++) {
    item *t = &s->items[i];
    if (scope && t->scope != scope) spfx_ui_end(ui);
    if (t->scope && t->scope != scope) {
      spfx_ui_begin(ui, UI_BOX(.id = "scope", .key = (uint64_t)t->scope, .layout = SPFX_UI_STACK,
                               .width = SPFX_UI_GROW, .height = SPFX_UI_GROW, .flags = SPFX_UI_FOCUS_SCOPE));
      s->scoped += spfx_ui_shortcut(ui, SPFX_UI_MOD_PRIMARY, 's');
    }
    scope = t->scope;
    build_item(ui, s, t);
  }
  if (scope) spfx_ui_end(ui);
}

static void build_screen(spfx_ui *ui, void *user) {
  screen *s = user;
  s->global += spfx_ui_shortcut(ui, SPFX_UI_MOD_PRIMARY, 'S');
  build_items(ui, s, 0, s->popup ? s->popup : BAS_COUNT(s->items));
  if (s->focus.id) spfx_ui_focus(ui, s->focus);
  s->focus.id = 0;
  if (!s->popup) return;
  uint64_t id = ui_popup_id(ui, "popup");
  if (s->open_popup) ui_popup_push(ui, ui->building, id, s->modal);
  s->open_popup = false;
  if (ui_popup_index(ui->building, id) < 0) return;
  ui_node *n = ui_open(ui,
                       UI_BOX(.id = "popup", .width = SPFX_UI_PT(100), .height = SPFX_UI_PT(100),
                              .layout = SPFX_UI_STACK, .flags = s->modal ? SPFX_UI_MODAL : 0),
                       UI_W_POPUP, "popup");
  n->decl.place = UI_PLACE_POINT;
  n->decl.anchor = (spfx_rect){200, 200, 0, 0};
  s->in_popup += s->ask_popup && spfx_ui_shortcut(ui, SPFX_UI_MOD_PRIMARY, 's');
  build_items(ui, s, s->popup, BAS_COUNT(s->items));
  ui_close(ui);
}

static void show(screen *s) {
  ui_fixture_open_with(
      &s->f, &(spfx_ui_desc){0},
      &(spfx_ui_surface_desc){
          .width = 400, .height = 400, .on_demand = s->on_demand, .build = build_screen, .user = s});
  ui_step(&s->f);
}

static const char *focused(screen *s) {
  const ui_surface *inner = ui_inner(&s->f);
  const ui_node *n = ui_node_by_id(inner, inner->focus);
  return n ? n->decl.box.id : "nothing";
}

static void focus_on(screen *s, const char *id) {
  s->focus = ui_id_at(&s->f, id);
  spfx_ui_invalidate(s->f.ui, s->f.surface);
  ui_step(&s->f);
  CHECK_STR(focused(s), id);
}

static bool press_key(screen *s, uint32_t key, uint8_t mods) {
  bool taken = ui_feed_key(&s->f, key, mods);
  ui_step(&s->f);
  return taken;
}

#define SHOW(s, ...)                                                                                         \
  screen s = {__VA_ARGS__};                                                                                  \
  show(&s)

TEST(tab_goes_round_in_the_order_of_building) {
  SHOW(s, .on_demand = true,
       .items = {{.id = "a", .x = 100, .flags = CAN},
                 {.id = "off", .flags = CAN | SPFX_UI_DISABLED},
                 {.id = "text"},
                 {.id = "b", .flags = CAN},
                 {.id = "row", .flags = CAN, .no_tab = true},
                 {.id = "c", .x = 50, .flags = CAN}});
  const char *forward[] = {"a", "b", "c", "a"}, *back[] = {"c", "b", "a"};
  for (int i = 0; i < 4; i++) {
    CHECK(press_key(&s, SPFX_UI_KEY_TAB, 0));
    CHECK_STR(focused(&s), forward[i]);
  }
  for (int i = 0; i < 3; i++) {
    CHECK(press_key(&s, SPFX_UI_KEY_TAB, SPFX_UI_MOD_SHIFT));
    CHECK_STR(focused(&s), back[i]);
  }
  CHECK(ui_inner(&s.f)->focus_visible);
  ui_fixture_close(&s.f);
}

TEST(a_game_keeps_its_keys_until_something_has_the_focus) {
  SHOW(s, .items = {{.id = "a", .flags = CAN}, {.id = "b", .x = 50, .flags = CAN}});
  CHECK(!press_key(&s, SPFX_UI_KEY_TAB, 0));
  CHECK(!press_key(&s, SPFX_UI_KEY_RIGHT, 0));
  CHECK(!press_key(&s, ' ', 0));
  CHECK(!ui_feed_nav(&s.f, SPFX_UI_NAV_DOWN));
  ui_click(&s.f, 10, 10); // Clicking a button on a HUD doesn't take them either.
  ui_step(&s.f);
  CHECK_STR(focused(&s), "nothing");
  focus_on(&s, "a");
  CHECK(press_key(&s, SPFX_UI_KEY_RIGHT, 0));
  CHECK_STR(focused(&s), "b");
  CHECK(!press_key(&s, 'w', 0));
  ui_fixture_close(&s.f);
}

TEST(arrows_and_pad_go_to_the_nearest_box_that_way) {
  SHOW(s, .items = {{.id = "mid", .x = 100, .y = 100, .flags = CAN},
                    {.id = "far", .x = 300, .y = 100, .flags = CAN},
                    {.id = "right", .x = 160, .y = 100, .flags = CAN},
                    {.id = "askew", .x = 150, .y = 160, .flags = CAN},
                    {.id = "down", .x = 100, .y = 170, .flags = CAN}});
  focus_on(&s, "mid");
  press_key(&s, SPFX_UI_KEY_RIGHT, 0);
  CHECK_STR(focused(&s), "right");
  CHECK(ui_feed_nav(&s.f, SPFX_UI_NAV_LEFT));
  ui_step(&s.f);
  CHECK_STR(focused(&s), "mid");
  press_key(&s, SPFX_UI_KEY_DOWN, 0);
  CHECK_STR(focused(&s), "down");
  press_key(&s, SPFX_UI_KEY_DOWN, 0); // Nothing further down: it stays.
  CHECK_STR(focused(&s), "down");
  ui_fixture_close(&s.f);
}

TEST(tab_stays_within_a_scope) {
  SHOW(s, .items = {{.id = "out", .flags = CAN},
                    {.id = "in1", .y = 50, .flags = CAN, .scope = 1},
                    {.id = "in2", .y = 90, .flags = CAN, .scope = 1},
                    {.id = "after", .y = 130, .flags = CAN}});
  focus_on(&s, "in1");
  press_key(&s, SPFX_UI_KEY_TAB, 0);
  CHECK_STR(focused(&s), "in2");
  press_key(&s, SPFX_UI_KEY_TAB, 0);
  CHECK_STR(focused(&s), "in1");
  press_key(&s, SPFX_UI_KEY_UP, 0); // Arrows may leave a scope at its edge.
  CHECK_STR(focused(&s), "out");
  ui_fixture_close(&s.f);
}

TEST(enter_space_and_accept_activate) {
  SHOW(s, .items = {{.id = "a", .flags = CAN, .widget = UI_W_BUTTON}});
  focus_on(&s, "a");
  const ui_surface *inner = ui_inner(&s.f);
  uint32_t keys[] = {SPFX_UI_KEY_ENTER, ' '};
  for (int i = 0; i < 2; i++) {
    CHECK(ui_feed_key(&s.f, keys[i], 0));
    ui_step(&s.f);
    CHECK_INT(s.items[0].activated, i + 1);
    CHECK(inner->focus_visible);
  }
  CHECK(ui_feed_nav(&s.f, SPFX_UI_NAV_ACCEPT));
  CHECK(!ui_feed_key(&s.f, SPFX_UI_KEY_ENTER, SPFX_UI_MOD_ALT));
  ui_step(&s.f);
  CHECK_INT(s.items[0].activated, 3);
  spfx_ui_event held = {.type = SPFX_UI_EVENT_KEY_DOWN, .key = ' '};
  spfx_ui_feed(s.f.ui, s.f.surface, &held);
  held.repeat = true;
  for (int i = 0; i < 5; i++) CHECK(spfx_ui_feed(s.f.ui, s.f.surface, &held));
  ui_step(&s.f);
  CHECK_INT(s.items[0].activated, 4); // Holding a key down presses a button once.
  ui_fixture_close(&s.f);
}

TEST(a_popup_borrows_the_focus) {
  SHOW(s, .on_demand = true, .popup = 2, .modal = true,
       .items = {{.id = "a", .flags = CAN},
                 {.id = "b", .x = 50, .flags = CAN},
                 {.id = "p1", .flags = CAN},
                 {.id = "p2", .y = 30, .flags = CAN}});
  focus_on(&s, "b");
  s.open_popup = true;
  spfx_ui_invalidate(s.f.ui, s.f.surface);
  ui_step(&s.f);
  CHECK_STR(focused(&s), "p1");
  press_key(&s, SPFX_UI_KEY_TAB, 0);
  press_key(&s, SPFX_UI_KEY_TAB, 0);
  CHECK_STR(focused(&s), "p1"); // Never out of it.
  press_key(&s, SPFX_UI_KEY_LEFT, 0);
  CHECK_STR(focused(&s), "p1");
  CHECK(press_key(&s, SPFX_UI_KEY_ESCAPE, 0));
  CHECK_STR(focused(&s), "b");
  CHECK(!press_key(&s, SPFX_UI_KEY_ESCAPE, 0)); // Nothing left to close.
  ui_fixture_close(&s.f);
}

TEST(focus_that_loses_its_box_finds_a_near_one) {
  SHOW(s, .items = {{.id = "out", .flags = CAN},
                    {.id = "in1", .y = 50, .flags = CAN, .scope = 1},
                    {.id = "in2", .y = 90, .flags = CAN, .scope = 1}});
  focus_on(&s, "in1");
  press_key(&s, SPFX_UI_KEY_TAB, 0);
  CHECK_STR(focused(&s), "in2");
  s.items[2].gone = true;
  ui_step(&s.f);
  CHECK_STR(focused(&s), "in1");
  s.items[1].gone = true; // The scope is gone too, and the root's keys are the game's.
  ui_step(&s.f);
  CHECK_STR(focused(&s), "nothing");
  ui_fixture_close(&s.f);
}

TEST(a_press_moves_the_focus_only_where_keys_are_wanted) {
  SHOW(s, .items = {{.id = "button", .flags = CAN},
                    {.id = "field", .x = 50, .flags = CAN, .widget = UI_W_FIELD},
                    {.id = "in", .y = 50, .flags = CAN, .scope = 1},
                    {.id = "drag", .x = 50, .y = 50, .flags = CAN, .scope = 1, .no_click_focus = true}});
  ui_click(&s.f, 60, 10);
  ui_step(&s.f);
  CHECK_STR(focused(&s), "field");
  ui_click(&s.f, 10, 10); // Typing is over, though the button doesn't want the keys.
  ui_step(&s.f);
  CHECK_STR(focused(&s), "nothing");
  ui_click(&s.f, 10, 60);
  ui_step(&s.f);
  CHECK_STR(focused(&s), "in");
  CHECK(!ui_inner(&s.f)->focus_visible);
  ui_click(&s.f, 60, 60);
  ui_step(&s.f);
  CHECK_STR(focused(&s), "in");
  ui_click(&s.f, 60, 10);
  ui_click(&s.f, 60, 60);
  ui_step(&s.f);
  CHECK_STR(focused(&s), "nothing");
  ui_fixture_close(&s.f);
}

TEST(a_press_on_the_scene_gives_its_keys_back) {
  for (int tool = 0; tool < 2; tool++) {
    SHOW(s, .on_demand = tool, .items = {{.id = "a", .flags = CAN}});
    focus_on(&s, "a");
    CHECK(!ui_feed_pointer(&s.f, SPFX_UI_EVENT_POINTER_DOWN, 300, 300));
    ui_step(&s.f);
    CHECK_STR(focused(&s), "nothing");
    ui_fixture_close(&s.f);
  }
}

typedef struct layers {
  ui_fixture f;
  spfx_ui_surface above, below;
  double volume, speed;
} layers;

static void build_above(spfx_ui *ui, void *user) {
  layers *l = user;
  spfx_ui_begin(ui, UI_BOX(.id = "panel", .style = SPFX_UI_STYLE_PANEL, .width = SPFX_UI_PT(100),
                           .height = SPFX_UI_PT(200)));
  spfx_ui_slider(ui, "Volume", &l->volume, 0, 10, UI_BOX(.width = SPFX_UI_PT(80)));
  spfx_ui_list_begin(ui, "Rows", &(spfx_ui_list_desc){.box = {.height = SPFX_UI_PT(60)}, .count = 2});
  for (int64_t row; spfx_ui_list_next(ui, &row);) spfx_ui_label(ui, "Row", NULL);
  spfx_ui_list_end(ui);
  spfx_ui_end(ui);
}

static void build_below(spfx_ui *ui, void *user) {
  layers *l = user;
  spfx_ui_begin(ui, UI_BOX(.offset = {100, 0}, .width = SPFX_UI_PT(80)));
  spfx_ui_slider(ui, "Speed", &l->speed, 0, 10, UI_BOX(.width = SPFX_UI_PT(80)));
  spfx_ui_end(ui);
}

// As `app` does it: the surface in front first, and what it leaves to the one behind. Zero: the game's.
static int feed_layers(layers *l, spfx_ui_event e) {
  int taker = spfx_ui_feed(l->f.ui, l->above, &e) ? 2 : spfx_ui_feed(l->f.ui, l->below, &e) ? 1 : 0;
  ui_step(&l->f);
  return taker;
}

static int press_layers(layers *l, float x, float y) {
  int taker = feed_layers(l, (spfx_ui_event){.type = SPFX_UI_EVENT_POINTER_DOWN, .x = x, .y = y});
  feed_layers(l, (spfx_ui_event){.type = SPFX_UI_EVENT_POINTER_UP, .x = x, .y = y});
  return taker;
}

static int arrow_layers(layers *l) {
  int taker = feed_layers(l, (spfx_ui_event){.type = SPFX_UI_EVENT_KEY_DOWN, .key = SPFX_UI_KEY_DOWN});
  feed_layers(l, (spfx_ui_event){.type = SPFX_UI_EVENT_KEY_UP, .key = SPFX_UI_KEY_DOWN});
  return taker;
}

TEST(a_press_that_falls_through_gives_the_keys_to_what_lies_below) {
  static const char *const holders[] = {"panel/Volume", "panel/Rows"};
  for (int i = 0; i < 2; i++) {
    layers l = {0};
    ui_fixture_open(&l.f, 300, 300, build_above, &l);
    l.above = l.f.surface;
    l.below = spfx_ui_surface_create(
        l.f.ui, &(spfx_ui_surface_desc){.width = 300, .height = 300, .build = build_below, .user = &l});
    ui_step(&l.f);
    spfx_ui_id holder = ui_id_at(&l.f, holders[i]);
    for (int game = 0; game < 2; game++) {
      spfx_ui_focus(l.f.ui, holder);
      ui_step(&l.f);
      CHECK_INT(arrow_layers(&l), 2);
      CHECK_INT(press_layers(&l, 50, 190), 2); // The panel's own ground.
      CHECK(ui_inner(&l.f)->focus);
      CHECK_INT(arrow_layers(&l), 2);

      l.f.surface = l.below;
      if (!game) spfx_ui_focus(l.f.ui, ui_id_at(&l.f, "Speed"));
      spfx_rect speed = ui_rect_at(&l.f, "Speed");
      l.f.surface = l.above;
      if (game)
        CHECK_INT(press_layers(&l, 250, 250), 0);
      else
        CHECK_INT(press_layers(&l, speed.x + 5, speed.y + 5), 1);
      CHECK_INT(ui_inner(&l.f)->focus != 0, 0);
      CHECK_INT(arrow_layers(&l), game ? 0 : 1);
    }
    ui_fixture_close(&l.f);
  }
}

TEST(the_innermost_shortcut_wins) {
  SHOW(s, .popup = 2,
       .items = {{.id = "out", .flags = CAN},
                 {.id = "in", .y = 50, .flags = CAN, .scope = 1},
                 {.id = "p", .flags = CAN}});
  uint8_t chord = SPFX_UI_MOD_PRIMARY | SPFX_UI_MOD_CTRL; // As a system sends it.
  CHECK(press_key(&s, 's', chord));
  CHECK_INT(s.global, 1);
  focus_on(&s, "in");
  CHECK(press_key(&s, 'S', chord));
  CHECK_INT(s.global, 1);
  CHECK_INT(s.scoped, 1);
  CHECK(!press_key(&s, 's', chord | SPFX_UI_MOD_SHIFT));
  CHECK(!press_key(&s, 's', 0));
  s.open_popup = s.modal = true;
  ui_step(&s.f);
  CHECK(press_key(&s, 's', chord)); // Kept from the program, and not its shortcut behind the dialog.
  CHECK_INT(s.global + s.scoped, 2);
  s.ask_popup = true;
  ui_step(&s.f);
  press_key(&s, 's', chord);
  CHECK_INT(s.in_popup, 1);
  ui_fixture_close(&s.f);
}

TEST(a_field_gets_text_and_its_keys_before_shortcuts) {
  SHOW(s, .items = {{.id = "field", .flags = CAN, .widget = UI_W_FIELD}});
  item *field = &s.items[0];
  CHECK(!ui_feed_text(&s.f, "lost"));
  focus_on(&s, "field");
  CHECK(ui_feed_text(&s.f, "ab"));
  CHECK(ui_feed_text(&s.f, "c")); // One build gets both.
  ui_step(&s.f);
  CHECK_STR(field->text, "abc");
  CHECK_INT(field->heard, 1);
  CHECK(press_key(&s, SPFX_UI_KEY_LEFT, 0));
  CHECK_INT(field->last_key, SPFX_UI_KEY_LEFT);
  CHECK(press_key(&s, 'a', SPFX_UI_MOD_PRIMARY));
  CHECK_INT(field->last_key, 'a');
  CHECK(!press_key(&s, 'z', SPFX_UI_MOD_PRIMARY)); // Undo is the program's until the field is edited.
  s.edit = ui_id_at(&s.f, "field").id;
  ui_step(&s.f);
  CHECK(spfx_ui_is_editing(s.f.ui));
  CHECK(press_key(&s, 'z', SPFX_UI_MOD_PRIMARY));
  CHECK_INT(field->last_key, 'z');
  CHECK(press_key(&s, 's', SPFX_UI_MOD_PRIMARY | SPFX_UI_MOD_SUPER));
  CHECK_INT(s.global, 1);
  ui_fixture_close(&s.f);
}

TEST(an_edit_ends_before_anything_else_happens) {
  SHOW(s, .items = {{.id = "field", .flags = CAN, .widget = UI_W_FIELD}, {.id = "b", .x = 50, .flags = CAN}});
  focus_on(&s, "field");
  s.edit = ui_id_at(&s.f, "field").id;
  ui_step(&s.f);
  ui_click(&s.f, 10, 10); // Inside the field: it goes on.
  ui_step(&s.f);
  CHECK(spfx_ui_is_editing(s.f.ui));
  CHECK_INT(s.committed, 0);
  ui_click(&s.f, 60, 10);
  ui_step(&s.f);
  CHECK(!spfx_ui_is_editing(s.f.ui));
  CHECK_INT(s.committed, 1);
  CHECK_INT(s.others_during_commit, 0);
  s.edit = ui_id_at(&s.f, "field").id;
  ui_step(&s.f);
  CHECK(spfx_ui_is_editing(s.f.ui));
  s.items[0].gone = true;
  ui_step(&s.f);
  CHECK(!spfx_ui_is_editing(s.f.ui));
  CHECK_INT(s.committed, 1); // Nobody was left to do it.
  ui_fixture_close(&s.f);
}

TEST(escape_reaches_a_drag_that_has_no_focus) {
  SHOW(s, .items = {{.id = "a", .flags = CAN}, {.id = "drag", .x = 50, .flags = CAN, .cancels = true}});
  item *drag = &s.items[1];
  CHECK(!press_key(&s, SPFX_UI_KEY_ESCAPE, 0));
  focus_on(&s, "a");
  s.edit = ui_id_at(&s.f, "drag").id;
  ui_step(&s.f);
  CHECK(press_key(&s, SPFX_UI_KEY_ESCAPE, 0));
  CHECK_INT(drag->last_key, SPFX_UI_KEY_ESCAPE);
  CHECK(ui_feed_nav(&s.f, SPFX_UI_NAV_CANCEL));
  ui_step(&s.f);
  CHECK_INT(drag->heard, 2);
  CHECK_STR(focused(&s), "a");
  CHECK_INT(s.committed, 0); // The drag decides what cancelling means.
  ui_fixture_close(&s.f);
}

static bool feed_key(screen *s, spfx_ui_event_type type, bool repeat) {
  return spfx_ui_feed(s->f.ui, s->f.surface,
                      &(spfx_ui_event){.type = (uint8_t)type, .key = SPFX_UI_KEY_RIGHT, .repeat = repeat});
}

TEST(a_held_key_stays_with_whoever_got_it) {
  SHOW(s, .items = {{.id = "a", .flags = CAN}, {.id = "b", .x = 50, .flags = CAN}});
  CHECK(!feed_key(&s, SPFX_UI_EVENT_KEY_DOWN, false)); // The game walks right,
  focus_on(&s, "a");                                   // and a menu opens meanwhile.
  CHECK(!feed_key(&s, SPFX_UI_EVENT_KEY_DOWN, true));
  CHECK(!feed_key(&s, SPFX_UI_EVENT_KEY_UP, false));
  ui_step(&s.f);
  CHECK_STR(focused(&s), "a");
  CHECK(feed_key(&s, SPFX_UI_EVENT_KEY_DOWN, false));
  CHECK(feed_key(&s, SPFX_UI_EVENT_KEY_DOWN, true));
  ui_step(&s.f);
  CHECK_STR(focused(&s), "b");
  CHECK(feed_key(&s, SPFX_UI_EVENT_KEY_UP, false));
  CHECK(!feed_key(&s, SPFX_UI_EVENT_KEY_UP, false));
  ui_fixture_close(&s.f);
}
