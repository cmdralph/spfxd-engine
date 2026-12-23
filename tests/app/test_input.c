// Actions, keys and edges, through the public interface.
#include "support.h"

// ---- Edges ----

typedef struct edges {
  int tick_pressed, tick_released, frame_pressed, frame_released, keys;
} edges;
static edges seen;

static void count_tick(play *p) {
  seen.tick_pressed += spfx_action_pressed(p->app, "jump");
  seen.tick_released += spfx_action_released(p->app, "jump");
  seen.keys += spfx_key_pressed(p->app, SPFX_KEY_SPACE);
}

static void count_frame(play *p) {
  seen.frame_pressed += spfx_action_pressed(p->app, "jump");
  seen.frame_released += spfx_action_released(p->app, "jump");
}

static void open_counting(play *p) {
  spfx_app_desc desc = play_prepare(p);
  p->hooks = (play_hooks){.tick = count_tick, .frame = count_frame};
  play_start(p, &desc);
  seen = (edges){0};
}

TEST(edges_are_seen_once_at_any_frame_rate) {
  const double lengths[] = {1.0 / 60, 1.0 / 240, 1.0 / 144, 1.0 / 25, 0.2, 1.0 / 1000};
  for (int i = 0; i < 6; i++) {
    play p;
    open_counting(&p);
    int hold = (int)(0.05 / lengths[i]) + 2; // Long enough for a tick and a frame.
    for (int press = 0; press < 5; press++) {
      send_key(&p, SPFX_KEY_SPACE, true);
      for (int k = 0; k < hold; k++) spfx_app_update(p.app, lengths[i]);
      send_key(&p, SPFX_KEY_SPACE, false);
      for (int k = 0; k < hold; k++) spfx_app_update(p.app, lengths[i]);
    }
    CHECK_INT(seen.tick_pressed, 5);
    CHECK_INT(seen.tick_released, 5);
    CHECK_INT(seen.keys, 5);
    CHECK_INT(seen.frame_pressed, 5);
    CHECK_INT(seen.frame_released, 5);
    play_close(&p);
  }
}

TEST(a_tap_between_two_ticks_is_not_lost) {
  play p;
  open_counting(&p);
  send_key(&p, SPFX_KEY_SPACE, true);
  send_key(&p, SPFX_KEY_SPACE, false);
  spfx_app_update(p.app, 0.001); // A frame without a tick.
  CHECK_INT(seen.frame_pressed, 1);
  CHECK_INT(seen.frame_released, 1);
  CHECK_INT(seen.tick_pressed, 0);
  CHECK(!spfx_action_held(p.app, "jump"));
  spfx_app_update(p.app, 0.1);
  CHECK_INT(seen.tick_pressed, 1); // Only in the first of the six ticks.
  CHECK_INT(seen.tick_released, 1);
  CHECK_INT(seen.frame_pressed, 1);
  play_close(&p);
}

TEST(edges_wait_while_paused) {
  play p;
  open_counting(&p);
  spfx_set_paused(p.app, true);
  send_key(&p, SPFX_KEY_SPACE, true);
  for (int i = 0; i < 10; i++) spfx_app_update(p.app, 0.1);
  CHECK_INT(seen.tick_pressed, 0);
  spfx_step(p.app);
  spfx_app_update(p.app, 0);
  CHECK_INT(seen.tick_pressed, 1);
  play_close(&p);
}

// ---- Sending ----

static void send_once(play *p) {
  if (p->ticks == 1) send_key(p, SPFX_KEY_W, true);
  if (spfx_key_pressed(p->app, SPFX_KEY_W)) p->count = p->ticks;
}

TEST(what_a_tick_sends_is_seen_by_the_next) {
  const double lengths[] = {1.0 / 60, 0.1, 1.0 / 240};
  for (int i = 0; i < 3; i++) {
    play p;
    spfx_app_desc desc = play_prepare(&p);
    p.hooks.tick = send_once;
    play_start(&p, &desc);
    for (int k = 0; k < 20; k++) spfx_app_update(p.app, lengths[i]);
    CHECK_INT(p.count, 2);
    play_close(&p);
  }
}

static void hear_text(play *p, const spfx_event *event) {
  if (event->kind != SPFX_EVENT_TEXT) return;
  if (p->count++) {
    CHECK_STR(event->text, "again");
    return;
  }
  // Sending moves the buffer that the first text waited in.
  char longer[300];
  memset(longer, 'x', sizeof(longer));
  longer[299] = 0;
  spfx_input_send(p->app, &(spfx_event){.kind = SPFX_EVENT_WHEEL, .text = longer});
  spfx_input_send(p->app, &(spfx_event){.kind = SPFX_EVENT_TEXT, .text = "again"});
  CHECK_STR(event->text, "gr\xC3\xBC\xC3\x9F");
}

TEST(sent_text_is_copied) {
  play p;
  spfx_app_desc desc = play_prepare(&p);
  p.hooks.event = hear_text;
  play_start(&p, &desc);
  char text[] = "gr\xC3\xBC\xC3\x9F";
  spfx_input_send(p.app, &(spfx_event){.kind = SPFX_EVENT_TEXT, .text = text});
  memset(text, 0, sizeof(text));
  spfx_app_update(p.app, 0);
  spfx_app_update(p.app, 0);
  CHECK_INT(p.count, 2);
  play_close(&p);
}

TEST(sent_actions_hold_and_let_go) {
  play p;
  play_open(&p);
  spfx_action_send(p.app, "fire", true);
  spfx_app_update(p.app, 0.02);
  CHECK(spfx_action_held(p.app, "fire"));
  CHECK_NEAR(spfx_action_strength(p.app, "fire"), 1, 0);
  spfx_action_send(p.app, "jump", true);
  send_key(&p, SPFX_KEY_SPACE, true);
  spfx_app_update(p.app, 0.02);
  spfx_action_send(p.app, "jump", false); // The key still holds it.
  spfx_action_send(p.app, "fire", false);
  spfx_app_update(p.app, 0.02);
  CHECK(spfx_action_held(p.app, "jump"));
  CHECK(!spfx_action_held(p.app, "fire"));
  play_close(&p);
}

// ---- Actions ----

TEST(any_binding_holds_an_action) {
  play p;
  play_open(&p);
  send_key(&p, SPFX_KEY_SPACE, true);
  spfx_input_send(p.app, &(spfx_event){.kind = SPFX_EVENT_PAD_DOWN, .pad_button = SPFX_PAD_SOUTH});
  spfx_app_update(p.app, 0);
  CHECK(spfx_pad_held(p.app, SPFX_PAD_SOUTH));
  send_key(&p, SPFX_KEY_SPACE, false);
  spfx_app_update(p.app, 0);
  CHECK(spfx_action_held(p.app, "jump"));
  spfx_input_send(p.app, &(spfx_event){.kind = SPFX_EVENT_PAD_UP, .pad_button = SPFX_PAD_SOUTH});
  spfx_app_update(p.app, 0);
  CHECK(!spfx_action_held(p.app, "jump"));
  play_close(&p);
}

TEST(axes_and_directions) {
  play p;
  play_open(&p);
  send_key(&p, SPFX_KEY_D, true);
  spfx_app_update(p.app, 0);
  CHECK_NEAR(spfx_action_axis(p.app, "left", "right"), 1, 0);
  send_key(&p, SPFX_KEY_W, true);
  spfx_app_update(p.app, 0);
  spfx_vec2 v = spfx_action_vector(p.app, "left", "right", "down", "up");
  CHECK_NEAR(v.x, 0.70710678, 1e-6);
  CHECK_NEAR(v.y, 0.70710678, 1e-6);
  send_key(&p, SPFX_KEY_A, true); // Both ways at once is none.
  spfx_app_update(p.app, 0);
  CHECK_NEAR(spfx_action_axis(p.app, "left", "right"), 0, 0);
  play_close(&p);
}

TEST(unknown_actions_are_reported_once) {
  play p;
  play_open(&p);
  CHECK(!spfx_action_held(p.app, "jmup"));
  CHECK(!spfx_action_pressed(p.app, "jmup"));
  CHECK(strstr(p.reports.message, "\"jmup\"") != NULL);
  CHECK_STR(p.reports.hint, "Did you mean \"jump\"?");
  play_expect(&p, "app.unknown-action");
  CHECK_NEAR(spfx_action_axis(p.app, "teleportation", "right"), 0, 0);
  CHECK(strstr(p.reports.hint, "Did you mean") == NULL);
  play_expect(&p, "app.unknown-action");
  spfx_action_send(p.app, "", true);
  play_expect(&p, "app.unknown-action");
  play_close(&p);
}

// ---- Events ----

TEST(events_reach_the_game) {
  play p;
  play_open(&p);
  send_key(&p, SPFX_KEY_Q, true);
  send_key(&p, SPFX_KEY_Q, true); // Already down, and no repeat.
  spfx_input_send(p.app, &(spfx_event){.kind = SPFX_EVENT_KEY_DOWN, .key = SPFX_KEY_Q, .repeat = true});
  send_key(&p, SPFX_KEY_E, false); // Was never down.
  send_button(&p, SPFX_BUTTON_RIGHT, true, 30, 40);
  spfx_input_send(p.app, &(spfx_event){.kind = SPFX_EVENT_POINTER_MOVE, .position = {50, 60}});
  spfx_app_update(p.app, 0);
  CHECK_INT(p.events[SPFX_EVENT_KEY_DOWN], 2);
  CHECK_INT(p.events[SPFX_EVENT_KEY_UP], 0);
  CHECK_INT(p.events[SPFX_EVENT_BUTTON_DOWN], 1);
  CHECK(spfx_button_held(p.app, SPFX_BUTTON_RIGHT));
  CHECK_NEAR(spfx_pointer(p.app).x, 50, 0);
  CHECK_NEAR(spfx_pointer(p.app).y, 60, 0);
  play_close(&p);
}

static char heard[64];

static void hear_after_start(play *p, const spfx_event *event) {
  CHECK_INT(p->starts, 1);
  if (event->text) snprintf(heard, sizeof(heard), "%s", event->text);
}

TEST(events_wait_for_the_start) {
  play p;
  spfx_app_desc desc = play_prepare(&p);
  blob picture = play_item(&p, PICTURE)->data;
  play_item(&p, PICTURE)->data = (blob){0};
  play_item(&p, PICTURE)->state = SPFX_LOAD_PENDING;
  p.hooks.event = hear_after_start;
  heard[0] = 0;
  play_start(&p, &desc);
  char text[] = "early";
  spfx_input_send(p.app, &(spfx_event){.kind = SPFX_EVENT_TEXT, .text = text});
  text[0] = '!';
  send_key(&p, SPFX_KEY_SPACE, true);
  spfx_input_send(p.app, &(spfx_event){.kind = SPFX_EVENT_PAD_DOWN, .pad_button = SPFX_PAD_SOUTH});
  spfx_input_send(p.app, &(spfx_event){.kind = SPFX_EVENT_WINDOW_RESIZED}); // spfx_get_window says it all.
  for (int i = 0; i < 1000; i++)
    spfx_input_send(
        p.app, &(spfx_event){.kind = SPFX_EVENT_POINTER_MOVE, .position = {(float)i, 1}, .delta = {1, 0}});
  spfx_app_update(p.app, 0.1);
  spfx_app_update(p.app, 0.1);
  CHECK_INT(p.starts, 0);
  CHECK_STR(p.log, "");
  fake_put(p.source, PICTURE, SPFX_LOAD_READY, picture);
  fake_announce(p.source, PICTURE);
  spfx_app_update(p.app, 0);
  CHECK_STR(p.log, "seeee"); // Text, key, button and one move, before any tick.
  CHECK_STR(heard, "early");
  CHECK_INT(p.events[SPFX_EVENT_POINTER_MOVE], 1);
  CHECK(spfx_action_held(p.app, "jump"));
  play_close(&p);
}

TEST(closing_while_the_first_scene_loads_ends_the_program) {
  play p;
  spfx_app_desc desc = play_prepare(&p);
  fake_put(p.source, PICTURE, SPFX_LOAD_PENDING, (blob){0});
  play_start(&p, &desc);
  send_key(&p, SPFX_KEY_SPACE, true); // Never delivered, and its memory comes back.
  spfx_input_send(p.app, &(spfx_event){.kind = SPFX_EVENT_TEXT, .text = "unheard"});
  spfx_input_send(p.app, &(spfx_event){.kind = SPFX_EVENT_CLOSE_REQUESTED});
  CHECK(!spfx_app_update(p.app, 0));
  CHECK_STR(p.log, "");
  play_close(&p);
}

TEST(events_with_impossible_numbers_are_ignored) {
  play p;
  play_open(&p);
  const int wrong[] = {-1, SPFX_KEY_COUNT, 1 << 30};
  for (int i = 0; i < 3; i++) {
    send_key(&p, (spfx_key)wrong[i], true);
    send_button(&p, (spfx_button)wrong[i], true, 0, 0);
    spfx_input_send(p.app,
                    &(spfx_event){.kind = SPFX_EVENT_PAD_DOWN, .pad_button = (spfx_pad_button)wrong[i]});
    CHECK(!spfx_key_held(p.app, (spfx_key)wrong[i]));
    CHECK(!spfx_button_held(p.app, (spfx_button)wrong[i]));
    CHECK(!spfx_pad_held(p.app, (spfx_pad_button)wrong[i]));
    CHECK_NEAR(spfx_pad_axis_value(p.app, (spfx_pad_axis)wrong[i]), 0, 0);
  }
  spfx_app_update(p.app, 0);
  CHECK_INT(p.events[SPFX_EVENT_KEY_DOWN] + p.events[SPFX_EVENT_BUTTON_DOWN], 0);
  play_close(&p);
}

TEST(losing_the_focus_lets_go_of_everything) {
  play p;
  play_open(&p);
  send_key(&p, SPFX_KEY_A, true);
  send_button(&p, SPFX_BUTTON_LEFT, true, 5, 5);
  spfx_input_send(p.app, &(spfx_event){.kind = SPFX_EVENT_PAD_DOWN, .pad_button = SPFX_PAD_NORTH});
  spfx_action_send(p.app, "fire", true);
  spfx_app_update(p.app, 0);
  CHECK(spfx_action_held(p.app, "jump") && spfx_action_held(p.app, "fire"));
  spfx_input_send(p.app, &(spfx_event){.kind = SPFX_EVENT_FOCUS_LOST});
  spfx_app_update(p.app, 0);
  CHECK_INT(p.events[SPFX_EVENT_KEY_UP], 1);
  CHECK_INT(p.events[SPFX_EVENT_BUTTON_UP], 1);
  CHECK_INT(p.events[SPFX_EVENT_PAD_UP], 1);
  CHECK_INT(p.events[SPFX_EVENT_FOCUS_LOST], 1);
  CHECK(!spfx_key_held(p.app, SPFX_KEY_A));
  CHECK(!spfx_action_held(p.app, "jump"));
  CHECK(!spfx_action_held(p.app, "fire"));
  CHECK(!spfx_action_held(p.app, "left"));
  play_close(&p);
}

static void in_order(play *p, const spfx_event *event) {
  if (event->kind == SPFX_EVENT_BUTTON_UP) p->count = p->events[SPFX_EVENT_FOCUS_LOST];
}

TEST(losing_the_focus_is_told_before_anything_is_let_go) {
  play p;
  spfx_app_desc desc = play_prepare(&p);
  p.hooks.event = in_order;
  play_start(&p, &desc);
  send_button(&p, SPFX_BUTTON_LEFT, true, 5, 5);
  spfx_app_update(p.app, 0);
  spfx_input_send(p.app, &(spfx_event){.kind = SPFX_EVENT_FOCUS_LOST});
  spfx_app_update(p.app, 0);
  CHECK_INT(p.events[SPFX_EVENT_BUTTON_UP], 1);
  CHECK_INT(p.count, 1);
  play_close(&p);
}

static void stay(play *p, const spfx_event *event) {
  if (event->kind == SPFX_EVENT_CLOSE_REQUESTED && p->count++ == 0) spfx_event_keep_open(p->app);
}

TEST(closing_can_be_refused) {
  play p;
  spfx_app_desc desc = play_prepare(&p);
  p.hooks.event = stay;
  play_start(&p, &desc);
  spfx_input_send(p.app, &(spfx_event){.kind = SPFX_EVENT_CLOSE_REQUESTED});
  CHECK(spfx_app_update(p.app, 0));
  spfx_input_send(p.app, &(spfx_event){.kind = SPFX_EVENT_CLOSE_REQUESTED});
  CHECK(!spfx_app_update(p.app, 0));
  play_close(&p);
}
