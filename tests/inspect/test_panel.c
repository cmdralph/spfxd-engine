// The tuning panel, driven the way a person would: by events and by what each box can do.
#include "inspect/panel.h"
#include "support.h"

#include <stdlib.h>
#include <time.h>

#define MS 1000000ull

typedef struct screen {
  fixture *game;
  spfx_ui *ui;
  spfx_ui_surface surface;
  ins_panel panel;
  char dump[32768];
  size_t length;
} screen;

static void step(screen *s) {
  s->panel.now_ns += 200 * MS; // Longer than any fade.
  spfx_ui_update(s->ui, s->panel.now_ns);
  s->panel.now_ns += 200 * MS;
  spfx_ui_update(s->ui, s->panel.now_ns);
}

static screen *screen_over(fixture *game, float width, float height) {
  screen *s = calloc(1, sizeof(*s));
  s->game = game;
  s->ui = spfx_ui_create(&(spfx_ui_desc){.bundled_fonts_only = true});
  s->panel = (ins_panel){.inspector = s->game->inspector,
                         .world = s->game->world,
                         .width = width,
                         .height = height,
                         .now_ns = 1000 * MS};
  s->surface = spfx_ui_surface_create(
      s->ui,
      &(spfx_ui_surface_desc){.width = width, .height = height, .build = ins_panel_build, .user = &s->panel});
  step(s);
  return s;
}

static screen *screen_open(float width, float height) {
  return screen_over(fixture_open(), width, height);
}

static void screen_close(screen *s) {
  spfx_ui_destroy(s->ui);
  fixture_close(s->game);
  free(s);
}

static bool feed_key(screen *s, uint32_t key) {
  bool taken = spfx_ui_feed(s->ui, s->surface, &(spfx_ui_event){.type = SPFX_UI_EVENT_KEY_DOWN, .key = key});
  spfx_ui_feed(s->ui, s->surface, &(spfx_ui_event){.type = SPFX_UI_EVENT_KEY_UP, .key = key});
  step(s);
  return taken;
}

static bool feed_pointer(screen *s, spfx_ui_event_type type, float x, float y) {
  bool taken = spfx_ui_feed(s->ui, s->surface, &(spfx_ui_event){.type = (uint8_t)type, .x = x, .y = y});
  step(s);
  return taken;
}

static void write_dump(void *user, const char *bytes, size_t length) {
  screen *s = user;
  if (s->length + length < sizeof(s->dump)) {
    memcpy(s->dump + s->length, bytes, length);
    s->length += length;
    s->dump[s->length] = 0;
  }
}

static const char *dump(screen *s) {
  s->length = 0;
  s->dump[0] = 0;
  spfx_ui_dump(s->ui, s->surface, write_dump, s);
  return s->dump;
}

static bool shows(screen *s, const char *text) {
  return strstr(dump(s), text) != NULL;
}

static spfx_ui_id box(screen *s, const char *path) {
  return spfx_ui_find(s->ui, s->surface, path);
}

static spfx_rect rect(screen *s, const char *path) {
  spfx_ui_id id = box(s, path);
  if (!id.id) test_fail(__FILE__, __LINE__, "there's no box \"%s\"\n%s", path, dump(s));
  return spfx_ui_rect_of(s->ui, id);
}

static void act(screen *s, const char *path, spfx_ui_action action, const char *value) {
  spfx_ui_id id = box(s, path);
  if (!id.id || !spfx_ui_perform(s->ui, s->surface, id, action, value))
    test_fail(__FILE__, __LINE__, "\"%s\" can't do that\n%s", path, dump(s));
  step(s);
}

static void click(screen *s, const char *path) {
  spfx_rect r = rect(s, path);
  float x = r.x + r.w / 2, y = r.y + r.h / 2;
  feed_pointer(s, SPFX_UI_EVENT_POINTER_MOVE, x, y);
  CHECK(feed_pointer(s, SPFX_UI_EVENT_POINTER_DOWN, x, y));
  CHECK(feed_pointer(s, SPFX_UI_EVENT_POINTER_UP, x, y));
}

TEST(f1_opens_and_closes_it) {
  screen *s = screen_open(800, 700);
  CHECK(!shows(s, "Tuning"));
  CHECK(feed_key(s, SPFX_UI_KEY_F1));
  CHECK(shows(s, "Tuning"));
  CHECK(!feed_key(s, SPFX_UI_KEY_ESCAPE)); // Escape is the game's.
  CHECK(shows(s, "Tuning"));
  feed_key(s, SPFX_UI_KEY_F1);
  CHECK(!shows(s, "Tuning"));
  feed_key(s, SPFX_UI_KEY_F1);
  click(s, "tuning/header/close");
  step(s);
  CHECK(!shows(s, "Tuning"));
  screen_close(s);
}

TEST(it_lists_what_has_a_range_scripts_first) {
  screen *s = screen_open(800, 900);
  feed_key(s, SPFX_UI_KEY_F1);
  CHECK(shows(s, "Fox"));
  CHECK(shows(s, "Running speed"));
  CHECK(shows(s, "Jump height"));
  CHECK(shows(s, "Direction")); // A choice of the game's own.
  CHECK(shows(s, "Heavy"));     // A switch of the game's own.
  CHECK(shows(s, "Layer"));     // An engine field with a range.
  CHECK(!shows(s, "Position")); // No range.
  CHECK(!shows(s, "Flip horizontally"));
  CHECK(!shows(s, "Disabled"));
  CHECK(!shows(s, "Title"));
  const char *text = dump(s);
  CHECK(strstr(text, "Jump height") < strstr(text, "Sprite"));
  CHECK(strstr(text, "Sprite") < strstr(text, "Game feel"));
  CHECK(!shows(s, "change"));
  screen_close(s);
}

TEST(the_panel_floats_at_the_right_and_only_it_takes_the_pointer) {
  screen *s = screen_open(800, 500);
  feed_key(s, SPFX_UI_KEY_F1);
  spfx_rect panel = rect(s, "tuning");
  CHECK_NEAR(panel.x, 800 - 16 - 300, 0.01);
  CHECK_NEAR(panel.y, 16, 0.01);
  CHECK_NEAR(panel.w, 300, 0.01);
  CHECK(panel.h <= 468.01f);
  // Too much to show: the header stays and the rows scroll.
  spfx_rect header = rect(s, "tuning/header"), body = rect(s, "tuning/body");
  CHECK_NEAR(header.y, 16, 1.01);
  CHECK(body.y + body.h <= panel.y + panel.h + 0.01f);
  // The changes' buttons stay in the window too.
  act(s, "tuning/body/feel.speed/Running speed", SPFX_UI_ACT_SET_VALUE, "7");
  spfx_rect keep = rect(s, "tuning/footer/all/Keep");
  panel = rect(s, "tuning");
  CHECK_NEAR(keep.h, 26, 0.01);
  CHECK(keep.y + keep.h <= panel.y + panel.h + 0.01f);
  CHECK(panel.y + panel.h <= 500 - 16 + 0.01f);

  CHECK(!feed_pointer(s, SPFX_UI_EVENT_POINTER_MOVE, 100, 100));
  CHECK(!feed_pointer(s, SPFX_UI_EVENT_POINTER_DOWN, 100, 100));
  CHECK(!feed_pointer(s, SPFX_UI_EVENT_POINTER_UP, 100, 100));
  click(s, "tuning/header");
  CHECK(!feed_key(s, 'a'));
  screen_close(s);

  s = screen_open(200, 500);
  feed_key(s, SPFX_UI_KEY_F1);
  CHECK_NEAR(rect(s, "tuning").w, 200 - 32, 0.01);
  screen_close(s);
}

TEST(a_new_value_shows_what_it_was_and_can_be_discarded) {
  screen *s = screen_open(800, 1200);
  feed_key(s, SPFX_UI_KEY_F1);
  act(s, "tuning/body/feel.speed/Running speed", SPFX_UI_ACT_SET_VALUE, "7.5");
  CHECK_NEAR(fixture_read(s->game, s->game->fox)->speed, 7.5, 0);
  step(s);
  CHECK(shows(s, "was 4"));
  CHECK(shows(s, "1 change"));
  // The old value is never cut: its box is as wide as beside no buttons at all.
  float was = rect(s, "tuning/body/feel.speed/under/was").w;
  CHECK(was > 30);
  CHECK(shows(s, "There is no project to keep it in."));
  CHECK(!box(s, "tuning/body/feel.speed/under/Keep").id);

  act(s, "tuning/body/feel.heavy/value/control/Heavy", SPFX_UI_ACT_ACTIVATE, NULL);
  CHECK(fixture_read(s->game, s->game->fox)->heavy);
  step(s);
  CHECK(shows(s, "was off"));
  CHECK(shows(s, "2 changes"));

  click(s, "tuning/body/feel.speed/under/Discard");
  CHECK_NEAR(fixture_read(s->game, s->game->fox)->speed, 4, 0);
  CHECK(!shows(s, "was 4"));
  CHECK(!feed_key(s, 'a')); // A button that was clicked doesn't hold on to the keyboard.
  act(s, "tuning/footer/all/Discard", SPFX_UI_ACT_ACTIVATE, NULL);
  CHECK(!fixture_read(s->game, s->game->fox)->heavy);
  CHECK(!shows(s, "change"));
  screen_close(s);
}

TEST(dragging_a_number_tunes_as_it_goes_and_shows_the_old_value_afterwards) {
  screen *s = screen_open(800, 1200);
  feed_key(s, SPFX_UI_KEY_F1);
  spfx_rect r = rect(s, "tuning/body/feel.speed/Running speed");
  float x = r.x + r.w / 2, y = r.y + r.h / 2;
  feed_pointer(s, SPFX_UI_EVENT_POINTER_MOVE, x, y);
  feed_pointer(s, SPFX_UI_EVENT_POINTER_DOWN, x, y);
  CHECK(feed_pointer(s, SPFX_UI_EVENT_POINTER_MOVE, x + 30, y));
  CHECK(fixture_read(s->game, s->game->fox)->speed > 4);
  CHECK(!shows(s, "was 4")); // The row under the hand doesn't move.
  CHECK(!feed_key(s, 'a'));  // The game keeps the keyboard.
  feed_pointer(s, SPFX_UI_EVENT_POINTER_UP, x + 30, y);
  step(s);
  CHECK(shows(s, "was 4"));
  screen_close(s);
}

TEST(the_game_changing_a_tuned_value_is_said) {
  screen *s = screen_open(800, 1200);
  feed_key(s, SPFX_UI_KEY_F1);
  act(s, "tuning/body/feel.speed/Running speed", SPFX_UI_ACT_SET_VALUE, "7");
  fixture_feel(s->game, s->game->fox)->speed = 1;
  spfx_tune_update(s->game->inspector, s->game->world);
  step(s);
  CHECK(shows(s, "The game changes this while it runs."));
  CHECK(shows(s, "was 4"));
  screen_close(s);
}

TEST(things_are_chosen_by_name_and_stay_chosen) {
  screen *s = screen_open(800, 1200);
  spfx_entity second = fixture_spawn(s->game, (spfx_id){0xf0c6});
  fixture_feel(s->game, second)->speed = 12;
  feed_key(s, SPFX_UI_KEY_F1);
  act(s, "tuning/thing/Thing", SPFX_UI_ACT_SET_VALUE, "Fox 2");
  act(s, "tuning/body/feel.speed/Running speed", SPFX_UI_ACT_SET_VALUE, "13");
  CHECK_NEAR(fixture_read(s->game, second)->speed, 13, 0);
  CHECK_NEAR(fixture_read(s->game, s->game->fox)->speed, 4, 0);

  // A restart makes both again; the same one is still chosen.
  spfx_world_clear(s->game->world);
  s->game->fox = fixture_spawn(s->game, FOX_ID);
  second = fixture_spawn(s->game, (spfx_id){0xf0c6});
  spfx_tune_update(s->game->inspector, s->game->world);
  step(s);
  act(s, "tuning/body/feel.speed/Running speed", SPFX_UI_ACT_SET_VALUE, "14");
  CHECK_NEAR(fixture_read(s->game, second)->speed, 14, 0);
  CHECK_NEAR(fixture_read(s->game, s->game->fox)->speed, 4, 0);
  screen_close(s);
}

static spfx_entity spawn_sprite(screen *s, const char *name, uint64_t stable) {
  spfx_entity entity =
      spfx_spawn(s->game->world, &(spfx_spawn_desc){.name = name, .stable_id = (spfx_id){stable}});
  spfx_sprite_add(s->game->world, entity, NULL);
  return entity;
}

// Chooses a thing by its name in the list and says whether that is the one now shown: its value takes.
static void check_chosen_by(screen *s, const char *name, spfx_entity entity) {
  act(s, "tuning/thing/Thing", SPFX_UI_ACT_SET_VALUE, name);
  if (s->panel.chosen.id != entity.id) test_fail(__FILE__, __LINE__, "\"%s\" chose another thing", name);
}

TEST(every_thing_has_a_name_of_its_own_in_the_list) {
  screen *s = screen_open(800, 1200);
  spfx_entity numbered = spawn_sprite(s, "Coin 2", 1), box = spawn_sprite(s, "Coin Box", 2);
  spfx_entity first = spawn_sprite(s, "Coin", 3), second = spawn_sprite(s, "Coin", 4);
  spfx_entity third = spawn_sprite(s, "Coin", 5), late = spawn_sprite(s, "Coin 3", 6);
  feed_key(s, SPFX_UI_KEY_F1);
  check_chosen_by(s, "Coin 2", numbered); // Its own name, so no copy of "Coin" is called that.
  check_chosen_by(s, "Coin Box", box);
  check_chosen_by(s, "Coin", first); // Another name that starts the same doesn't number it.
  check_chosen_by(s, "Coin 3", second);
  check_chosen_by(s, "Coin 4", third);
  check_chosen_by(s, "Coin 3 2", late);
  screen_close(s);
}

// The least processor time that building the panel over so many things of one name takes.
static double build_time(int things) {
  screen *s = screen_open(800, 900);
  for (int i = 1; i < things; i++) spawn_sprite(s, "Coin", (uint64_t)i);
  feed_key(s, SPFX_UI_KEY_F1);
  double least = 1e9;
  for (int run = 0; run < 5; run++) {
    s->panel.now_ns += 200 * MS;
    spfx_ui_invalidate(s->ui, (spfx_ui_surface){0});
    clock_t start = clock();
    spfx_ui_update(s->ui, s->panel.now_ns);
    least = BAS_MIN(least, (double)(clock() - start) / CLOCKS_PER_SEC);
  }
  screen_close(s);
  return least;
}

// Eight times as many things may take eight times as long, and some more for memory, but not sixty-four.
TEST(the_panel_keeps_up_with_thousands_of_things) {
  double few = build_time(1000), many = build_time(8000);
  printf("panel: %.2f ms for 1000 things, %.2f ms for 8000\n", few * 1000, many * 1000);
  CHECK(many < 20 * few + 0.002);
}

TEST(with_nothing_to_tune_it_says_how_to_get_something) {
  screen *s = screen_open(800, 600);
  spfx_world_clear(s->game->world);
  spfx_spawn(s->game->world, &(spfx_spawn_desc){.name = "Rock"});
  feed_key(s, SPFX_UI_KEY_F1);
  CHECK(shows(s, "Nothing here has a range to tune."));
  CHECK(!shows(s, "Rock"));
  screen_close(s);
}

TEST(keep_saves_at_once_and_says_where) {
  screen *s = screen_over(fixture_open_project(false), 800, 1200);
  feed_key(s, SPFX_UI_KEY_F1);
  act(s, "tuning/body/feel.speed/Running speed", SPFX_UI_ACT_SET_VALUE, "7.5");
  s->game->fail_writes = true;
  click(s, "tuning/body/feel.speed/under/Keep");
  CHECK(shows(s, "Couldn't write one.scene.toml."));
  CHECK(shows(s, "1 change"));
  s->panel.now_ns += 5000 * MS;
  step(s);
  CHECK(shows(s, "Couldn't write one.scene.toml.")); // A failure stays.

  s->game->fail_writes = false;
  act(s, "tuning/footer/all/Keep", SPFX_UI_ACT_ACTIVATE, NULL);
  CHECK(shows(s, "Kept in one.scene.toml"));
  CHECK(!shows(s, "1 change"));
  CHECK(strstr(fixture_file(s->game, SCENE_PATH), "feel.speed = 7.5") != NULL);
  s->panel.now_ns += 2500 * MS;
  step(s);
  CHECK(!shows(s, "Kept in"));
  screen_close(s);
}

TEST(before_anything_is_chosen_it_shows_a_thing_with_a_script) {
  screen *s = screen_open(800, 900);
  spfx_world_clear(s->game->world);
  spfx_entity rock = spfx_spawn(s->game->world, &(spfx_spawn_desc){.name = "Rock"});
  spfx_sprite_add(s->game->world, rock, NULL);
  s->game->fox = fixture_spawn(s->game, FOX_ID);
  feed_key(s, SPFX_UI_KEY_F1);
  CHECK(shows(s, "value=\"Fox\""));
  CHECK(shows(s, "Jump height"));
  screen_close(s);
}

// The keys a game is steered with.
static bool takes_steering(screen *s) {
  bool space = feed_key(s, ' '), left = feed_key(s, SPFX_UI_KEY_LEFT), up = feed_key(s, SPFX_UI_KEY_UP);
  return space || left || up;
}

static void click_at(screen *s, float x, float y) {
  feed_pointer(s, SPFX_UI_EVENT_POINTER_MOVE, x, y);
  feed_pointer(s, SPFX_UI_EVENT_POINTER_DOWN, x, y);
  feed_pointer(s, SPFX_UI_EVENT_POINTER_UP, x, y);
}

TEST(using_the_panel_with_the_pointer_leaves_the_keys_to_the_game) {
  screen *s = screen_open(800, 1200);
  feed_key(s, SPFX_UI_KEY_F1);
  click(s, "tuning/body/feel.heavy/value/control/Heavy");
  CHECK(fixture_read(s->game, s->game->fox)->heavy);
  CHECK(!takes_steering(s));
  CHECK(fixture_read(s->game, s->game->fox)->heavy);

  click(s, "tuning/body/feel.mood/value/control/Mood");
  spfx_rect mood = rect(s, "tuning/body/feel.mood/value/control/Mood");
  click_at(s, mood.x + mood.w / 2, mood.y + mood.h + 40); // One of the choices under it.
  step(s);
  CHECK(fixture_read(s->game, s->game->fox)->mood != 0);
  CHECK(!takes_steering(s));

  spfx_rect speed = rect(s, "tuning/body/feel.speed/Running speed");
  float x = speed.x + speed.w / 2, y = speed.y + speed.h / 2;
  feed_pointer(s, SPFX_UI_EVENT_POINTER_MOVE, x, y);
  feed_pointer(s, SPFX_UI_EVENT_POINTER_DOWN, x, y);
  feed_pointer(s, SPFX_UI_EVENT_POINTER_MOVE, x + 30, y);
  feed_pointer(s, SPFX_UI_EVENT_POINTER_UP, x + 30, y);
  CHECK(!takes_steering(s));
  screen_close(s);
}
