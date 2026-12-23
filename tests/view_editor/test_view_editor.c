// What of the scene is in view in each arrangement, and that nothing lies over what the work is about.
#include "editor/support.h"

#include "look/canvas.h"
#include "session/internal.h"
#include "ui/internal.h"

#include <SDL3/SDL.h>
#include <math.h>

static spfx_rect card_of(desk *d) {
  spfx_rect card = {0};
  desk_find(d, "card", &card);
  return card;
}

static void check_same(spfx_rect a, spfx_rect b) {
  CHECK_NEAR(a.x, b.x, 0.5);
  CHECK_NEAR(a.y, b.y, 0.5);
}

static bool over(spfx_rect card, spfx_vec2 p) {
  return p.x > card.x && p.y > card.y && p.x < card.x + card.w && p.y < card.y + card.h;
}

TEST(the_card_opens_where_it_hides_least_and_stays_there) {
  desk d;
  if (!desk_open(&d, "card", LOOK_CANVAS, LOOK_DARK, 1)) return;
  spfx_vec2 fox = desk_place(&d, -6, 0.8f);
  desk_click(&d, fox.x, fox.y);
  desk_frames(&d, 20);
  spfx_rect card = card_of(&d);
  // The fox, both ledges with their coins, and the sign: what a jump is about.
  static const spfx_vec2 seen[] = {{-6, 0.8f}, {-1, 2}, {-1, 2.7f}, {3, 4}, {3, 4.7f}, {-3.5f, 0.6f}};
  for (size_t i = 0; i < LOOK_COUNT(seen); i++) CHECK(!over(card, desk_place(&d, seen[i].x, seen[i].y)));
  try_jump(&d, 3.4f);
  check_same(card_of(&d), card);
  desk_key(&d, SPFX_UI_MOD_PRIMARY, 'r');
  desk_until(&d, SES_PLAYING);
  check_same(card_of(&d), card);
  desk_key(&d, SPFX_UI_MOD_PRIMARY, 'r');
  desk_until(&d, SES_EDITING);
  // Its ground is not the scene behind it.
  desk_click(&d, card.x + 4, card.y + card.h - 4);
  CHECK_INT(ses_selection(d.ses, NULL, 0), 1);
  // A place it was dragged to wins, also for other things.
  desk_drag(&d, card.x + 150, card.y + 20, card.x + 450, card.y + 60);
  card = card_of(&d);
  desk_select(&d, "Signpost");
  check_same(card_of(&d), card);
  desk_select(&d, "Fox");
  check_same(card_of(&d), card);
  desk_close(&d);
}

// A coin that the card cuts into looks like a mistake, however little of it is gone.
TEST(the_card_never_cuts_into_a_small_thing) {
  static const struct {
    int width, height;
  } windows[] = {{1280, 720}, {1440, 900}, {2560, 1440}};
  static const char *const chosen[] = {"Ledge coin", "High coin", "Low ledge", "Signpost", "Fox"};
  for (size_t w = 0; w < LOOK_COUNT(windows); w++) {
    desk d;
    if (!desk_open_sized(&d, "small", LOOK_CANVAS, windows[w].width, windows[w].height)) return;
    for (size_t i = 0; i < LOOK_COUNT(chosen) + 1; i++) {
      desk_select(&d, chosen[i % LOOK_COUNT(chosen)]);
      if (i == LOOK_COUNT(chosen)) { // And two at once.
        ses_select_item(d.ses, desk_item(&d, "Path coin"), SES_SELECT_ADD);
        spfx_ui_invalidate(d.look->ui, d.look->screen);
      }
      desk_settle(&d);
      spfx_rect card = card_of(&d);
      static const spfx_vec2 coins[] = {{-1, 2.7f}, {3, 4.7f}};
      for (size_t c = 0; c < LOOK_COUNT(coins); c++) {
        spfx_vec2 at = desk_place(&d, coins[c].x, coins[c].y);
        float half = fabsf(desk_place(&d, coins[c].x + 0.16f, 0).x - at.x);
        if (at.x + half < card.x || at.x - half > card.x + card.w || at.y + half < card.y ||
            at.y - half > card.y + card.h)
          continue;
        test_fail(__FILE__, __LINE__,
                  "%d wide, %s: the card at %g, %g, %g high, cuts into the coin at %g, %g", windows[w].width,
                  i < LOOK_COUNT(chosen) ? chosen[i] : "two coins", (double)card.x, (double)card.y,
                  (double)card.h, (double)at.x, (double)at.y);
      }
    }
    desk_close(&d);
  }
}

TEST(the_scene_page_lists_everything_with_a_script_when_asked) {
  desk d;
  if (!desk_open(&d, "lively", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  CHECK(desk_press(&d, "lively/more"));
  desk_frames(&d, 4);
  CHECK(d.look->all_lively);
  CHECK(!desk_has(&d, "lively/more"));
  desk_close(&d);
}

// Before the first jump there is no path to keep clear, but the card must not stand where it will go.
TEST(the_card_leaves_the_middle_free_in_a_small_window) {
  desk d;
  if (!desk_open_sized(&d, "middle", LOOK_CANVAS, 1280, 720)) return;
  spfx_vec2 fox = desk_place(&d, -6, 0.8f);
  desk_click(&d, fox.x, fox.y);
  desk_frames(&d, 20);
  spfx_rect card = card_of(&d);
  CHECK(card.x < 20 || card.x + card.w > 1280 - 20);
  CHECK(!over(card, desk_place(&d, -6, 0.8f)));
  CHECK(!over(card, desk_place(&d, -3.5f, 0.6f)));
  desk_close(&d);
}

static void check_same_stretch(desk *d) {
  spfx_rect scene = d->look->scene;
  spfx_vec2 fox = desk_place(d, -6, 0.8f), ledge = desk_place(d, 3, 4);
  CHECK(over(scene, fox));
  CHECK(over(scene, ledge));
  CHECK(over(scene, desk_place(d, -6, -0.5f))); // And the ground it stands on.
  CHECK((ledge.x - fox.x) / scene.w > 0.4f);    // Not merely far away.
}

// The same moment is to be compared, so what was in view stays in view, and coming back changes nothing.
TEST(another_arrangement_shows_the_same_stretch) {
  desk d;
  if (!desk_open(&d, "stretch", LOOK_CANVAS, LOOK_DARK, 1)) return;
  const float before = ses_view_zoom(d.ses);
  const spfx_vec2 fox = desk_place(&d, -6, 0.8f);
  static const look_way ways[] = {LOOK_BENCH, LOOK_PAGES, LOOK_CANVAS};
  for (size_t i = 0; i < LOOK_COUNT(ways); i++) {
    look_set_way(d.look, ways[i]);
    desk_frames(&d, 6);
    check_same_stretch(&d);
  }
  CHECK_NEAR(ses_view_zoom(d.ses), before, before * 0.01f);
  CHECK_NEAR(desk_place(&d, -6, 0.8f).x, fox.x, 1);
  CHECK_NEAR(desk_place(&d, -6, 0.8f).y, fox.y, 1);
  // While the game runs its camera shows it. The view follows after Stop.
  desk_key(&d, SPFX_UI_MOD_PRIMARY, 'r');
  desk_until(&d, SES_PLAYING);
  look_set_way(d.look, LOOK_PAGES);
  desk_frames(&d, 6);
  desk_key(&d, SPFX_UI_MOD_PRIMARY, 'r');
  desk_until(&d, SES_EDITING);
  check_same_stretch(&d);
  desk_close(&d);
}

// In a low window the page takes most of the height, and what is left of the scene shows the fox on its
// ground.
TEST(a_lower_scene_still_shows_what_the_work_is_about) {
  desk d;
  if (!desk_open_sized(&d, "lower", LOOK_CANVAS, 900, 700)) return;
  for (int chosen = 0; chosen < 2; chosen++) {
    if (chosen) desk_select(&d, "High coin");
    desk_settle(&d);
    const spfx_vec2 fox = desk_place(&d, -6, 0), coin = desk_place(&d, 3, 4.7f);
    static const look_way ways[] = {LOOK_PAGES, LOOK_BENCH, LOOK_PAGES, LOOK_CANVAS};
    for (size_t i = 0; i < LOOK_COUNT(ways); i++) {
      look_set_way(d.look, ways[i]);
      desk_frames(&d, 6);
      CHECK(over(d.look->scene, chosen ? desk_place(&d, 3, 4.7f) : desk_place(&d, -6, -0.5f)));
    }
    CHECK_NEAR(desk_place(&d, -6, 0).x, fox.x, 1);
    CHECK_NEAR(desk_place(&d, 3, 4.7f).y, coin.y, 1);
  }
  // What was moved in between stays as it was moved.
  look_set_way(d.look, LOOK_PAGES);
  desk_frames(&d, 6);
  desk_move(&d, 450, 100);
  desk_wheel(&d, 0, 1);
  desk_frames(&d, 30);
  float low = desk_place(&d, -6, 0).y;
  look_set_way(d.look, LOOK_CANVAS);
  desk_frames(&d, 6);
  look_set_way(d.look, LOOK_PAGES);
  desk_frames(&d, 6);
  CHECK_NEAR(desk_place(&d, -6, 0).y, low, 2);
  desk_close(&d);
}

static spfx_rect bounds_of(desk *d, const char *name) {
  uint64_t id = look_node_id(desk_item(d, name));
  size_t count;
  const ses_thing_shape *things = look_things(d->look, &count);
  for (size_t i = 0; i < count; i++)
    if (look_node_id(things[i].item) == id) return things[i].bounds;
  test_fail(__FILE__, __LINE__, "%s is not in view", name);
  return (spfx_rect){0};
}

// From the first piece of the ground in view to the last.
static spfx_rect ground_in_view(desk *d) {
  size_t count;
  const ses_thing_shape *things = look_things(d->look, &count);
  float left = INFINITY, right = -INFINITY;
  for (size_t i = 0; i < count; i++) {
    const look_node *n = look_node_of(d->look, look_node_id(things[i].item));
    if (!n || strncmp(n->row.name, "Grass ", 6) != 0) continue;
    left = fminf(left, things[i].bounds.x);
    right = fmaxf(right, things[i].bounds.x + things[i].bounds.w);
  }
  return (spfx_rect){left, 0, right - left, 0};
}

// The first thing anybody sees is a picture up to every edge, in all three, in small windows and in wide
// ones.
TEST(the_first_view_ends_nowhere) {
  static const int sizes[][2] = {{1440, 900}, {900, 700}, {2560, 1080}};
  for (size_t i = 0; i < LOOK_COUNT(sizes); i++)
    for (int way = 0; way < LOOK_WAYS; way++) {
      desk d;
      if (!desk_open_sized(&d, "first", (look_way)way, sizes[i][0], sizes[i][1])) return;
      spfx_rect scene = d.look->scene, sky = bounds_of(&d, "Sky"), earth = bounds_of(&d, "Grass 5");
      spfx_rect hills = bounds_of(&d, "Hills"), ground = ground_in_view(&d);
      CHECK(sky.x <= scene.x && sky.x + sky.w >= scene.x + scene.w);
      CHECK(hills.x <= scene.x && hills.x + hills.w >= scene.x + scene.w);
      CHECK(ground.x <= scene.x && ground.x + ground.w >= scene.x + scene.w);
      CHECK(sky.y <= scene.y);
      CHECK(earth.y + earth.h >= scene.y + scene.h);
      CHECK(over(scene, desk_place(&d, -6, 0.2f)));
      desk_close(&d);
    }
}

// Whoever goes on to the gate and past it sees the hills and the sky go on as well.
TEST(the_sky_goes_on_behind_everything_in_the_level) {
  static const char *const names[] = {"Gate", "East edge", "West edge"}; // The last ones at both ends.
  static const int sizes[][2] = {{1440, 900}, {2560, 1080}};
  for (size_t i = 0; i < LOOK_COUNT(sizes); i++) {
    desk d;
    if (!desk_open_sized(&d, "gate", LOOK_CANVAS, sizes[i][0], sizes[i][1])) return;
    for (size_t n = 0; n < LOOK_COUNT(names); n++) {
      desk_select(&d, names[n]);
      desk_do(&d, LOOK_DO_FRAME);
      desk_frames(&d, 16);
      spfx_rect scene = d.look->scene, sky = bounds_of(&d, "Sky"), hills = bounds_of(&d, "Hills");
      float left = fmaxf(sky.x, hills.x), right = fminf(sky.x + sky.w, hills.x + hills.w);
      if (left > scene.x || right < scene.x + scene.w || sky.y > scene.y)
        test_fail(__FILE__, __LINE__, "%s at %d wide: the picture ends at %.0f, %.0f and %.0f", names[n],
                  sizes[i][0], (double)left, (double)right, (double)sky.y);
    }
    desk_close(&d);
  }
}

// Returns how far the fox gets from the middle of the picture while the key is held. `jerk` is by how much
// the camera changes its speed from one frame to the next at most, in metres a frame.
static float farthest(desk *d, spfx_key key, float *jerk) {
  spfx_world *world = ses_world(d->ses);
  spfx_entity fox = spfx_find(world, (spfx_entity){0}, "Fox"),
              camera = spfx_find(world, (spfx_entity){0}, "Camera");
  float most = 0, before = spfx_world_position(world, camera).x, step = 0;
  *jerk = 0;
  desk_hold(d, key, true);
  for (int i = 0; i < 150; i++) {
    desk_frames(d, 1);
    float at = spfx_world_position(world, camera).x;
    *jerk = fmaxf(*jerk, fabsf(at - before - step));
    step = at - before;
    before = at;
    most = fmaxf(most, fabsf(spfx_world_position(world, fox).x - at));
  }
  desk_hold(d, key, false);
  return most;
}

// The scene is narrower than the game's window in most arrangements, and most of all in the Workbench. Nobody
// should have to look for the fox in it, and the camera's page says that it is never further than 4 m away.
TEST(the_fox_stays_in_the_picture_up_to_both_ends) {
  static const struct {
    const char *what;
    spfx_key key;
    float from;
    const char *lag;
  } runs[] = {
      {"left", SPFX_KEY_LEFT, -6, NULL},
      {"right", SPFX_KEY_RIGHT, 20, NULL}, // Past the gate, which opens only for coins.
      {"left with the longest lag", SPFX_KEY_LEFT, 0, "1"},
  };
  desk d;
  if (!desk_open(&d, "ends", LOOK_BENCH, LOOK_DARK, 1)) return;
  desk_select(&d, "Camera");
  desk_play(&d);
  for (size_t i = 0; i < LOOK_COUNT(runs); i++) {
    if (runs[i].lag) {
      desk_type_number(&d, "table/Lag/now/Lag", runs[i].lag);
      CHECK_NEAR(desk_number(&d, "script.camera.lag"), 1, 1e-6);
    }
    spfx_world *world = ses_world(d.ses);
    spfx_entity fox = spfx_find(world, (spfx_entity){0}, "Fox");
    spfx_transform *at = spfx_transform_edit(world, fox);
    if (at) at->position.x = runs[i].from;
    desk_frames(&d, 60);
    float jerk, most = farthest(&d, runs[i].key, &jerk);
    if (most > 4.001f)
      test_fail(__FILE__, __LINE__, "%s: the fox got %.2f m from the middle", runs[i].what, (double)most);
    // The fox runs 0.1 m a frame and stops at a wall within one. The camera is softer than that.
    if (!runs[i].lag && jerk > 0.08f)
      test_fail(__FILE__, __LINE__, "%s: the camera jerks by %.3f m", runs[i].what, (double)jerk);
    desk_frames(&d, 30);
    ses_lens lens = ses_lens_now(d.ses);
    spfx_vec3 feet = spfx_world_position(world, fox);
    spfx_vec2 left, right;
    // What is drawn of it is 1.2 m wide.
    CHECK(ses_lens_to_pixel(&lens, SPFX_VEC3(feet.x - 0.6f, feet.y, feet.z), &left));
    CHECK(ses_lens_to_pixel(&lens, SPFX_VEC3(feet.x + 0.6f, feet.y, feet.z), &right));
    if (left.x < lens.rect.x || right.x > lens.rect.x + lens.rect.w)
      test_fail(__FILE__, __LINE__,
                "%s: the fox at %.2f stands from %.0f to %.0f, the picture from %.0f to %.0f", runs[i].what,
                (double)feet.x, (double)left.x, (double)right.x, (double)lens.rect.x,
                (double)(lens.rect.x + lens.rect.w));
  }
  desk_close(&d);
}

// "Stops at -2 m on the left, unless the fox gets too far away", also for somebody who has made the lag long.
TEST(the_camera_keeps_to_its_stops_however_late_it_is) {
  static const struct {
    spfx_key key;
    float from, until, stop;
  } runs[] = {{SPFX_KEY_LEFT, -1, -4.5f, -2}, {SPFX_KEY_RIGHT, 20, 24.5f, 22}};
  desk d;
  if (!desk_open(&d, "stops", LOOK_BENCH, LOOK_DARK, 1)) return;
  desk_select(&d, "Camera");
  desk_play(&d);
  desk_type_number(&d, "table/Lag/now/Lag", "1");
  for (size_t i = 0; i < LOOK_COUNT(runs); i++) {
    spfx_world *world = ses_world(d.ses);
    spfx_entity fox = spfx_find(world, (spfx_entity){0}, "Fox"),
                camera = spfx_find(world, (spfx_entity){0}, "Camera");
    spfx_transform *at = spfx_transform_edit(world, fox);
    if (at) at->position.x = runs[i].from;
    desk_frames(&d, 300); // Until it has come to rest there.
    float side = runs[i].stop < 0 ? -1 : 1, past = -INFINITY, furthest = 0;
    desk_hold(&d, runs[i].key, true);
    for (int frame = 0; frame < 240; frame++) {
      desk_frames(&d, 1);
      float x = spfx_world_position(world, fox).x, seen = spfx_world_position(world, camera).x;
      if (side * (x - runs[i].until) >= 0) desk_hold(&d, runs[i].key, false);
      past = fmaxf(past, side * (seen - runs[i].stop));
      furthest = fmaxf(furthest, fabsf(x - seen));
    }
    desk_hold(&d, runs[i].key, false);
    CHECK(side * (spfx_world_position(world, fox).x - runs[i].until) >= 0);
    CHECK(furthest <= 4.001f);
    if (past > 0.001f)
      test_fail(__FILE__, __LINE__, "the camera went %.2f m past its stop at %.0f", (double)past,
                (double)runs[i].stop);
  }
  desk_close(&d);
}

// Also with a line more, for a value that was tried, and with all values open.
TEST(the_card_never_touches_what_it_is_about) {
  static const int sizes[][2] = {{1440, 900}, {1280, 720}, {1600, 1000}, {900, 700}, {2560, 1440}};
  static const char *const names[] = {"Fox", "Signpost", "High coin", "Well", "High ledge", "Low ledge"};
  for (size_t i = 0; i < LOOK_COUNT(sizes); i++) {
    desk d;
    if (!desk_open_sized(&d, "clear", LOOK_CANVAS, sizes[i][0], sizes[i][1])) return;
    for (size_t n = 0; n < LOOK_COUNT(names); n++) {
      desk_select(&d, names[n]);
      desk_frames(&d, 20);
      if (!n) try_jump(&d, 3.4f);
      for (int all = 0; all < 2; all++) {
        d.look->all_open = all != 0;
        spfx_ui_invalidate(d.look->ui, d.look->screen);
        desk_frames(&d, 20);
        spfx_rect card = card_of(&d), thing, button;
        bool there = look_chosen_rect(d.look, &thing);
        CHECK(there);
        if (!there) continue;
        bool on_it = card.x < thing.x + thing.w + 8 && thing.x < card.x + card.w + 8 &&
                     card.y < thing.y + thing.h + 8 && thing.y < card.y + card.h + 8;
        bool too_low = card.y + card.h >= (float)sizes[i][1] - 50; // The pill is there.
        if (on_it || too_low)
          test_fail(__FILE__, __LINE__, "%d x %d, %s, all values %d: the card is at %.0f, %.0f to %.0f%s",
                    sizes[i][0], sizes[i][1], names[n], all, (double)card.x, (double)card.y,
                    (double)(card.y + card.h), on_it ? " and touches the thing" : "");
        CHECK(desk_find(&d, "card/all", &button) && button.y + button.h <= card.y + card.h);
      }
      d.look->all_open = false;
    }
    desk_close(&d);
  }
}

static bool touches_it(desk *d) {
  spfx_rect card = card_of(d), thing = {0};
  CHECK(look_chosen_rect(d->look, &thing));
  return card.x < thing.x + thing.w + 8 && thing.x < card.x + card.w + 8 && card.y < thing.y + thing.h + 8 &&
         thing.y < card.y + card.h + 8;
}

typedef struct switched {
  int w, h;
  const char *name;
  look_way from;
  bool close, before; // Brought close there. Chosen in Canvas before.
  float dragged;      // Where a hand had put the card, from the left. 0: nowhere.
} switched;

static void check_clear(desk *d, const switched *c) {
  look_set_way(d->look, LOOK_CANVAS);
  ses_select_none(d->ses);
  desk_do(d, LOOK_DO_HOME);
  if (c->before || c->dragged > 0) desk_select(d, c->name);
  desk_frames(d, 20);
  if (c->dragged > 0) {
    spfx_rect card = card_of(d);
    desk_drag(d, card.x + 150, card.y + 20, c->dragged + 150, 120);
    CHECK_NEAR(card_of(d).x, c->dragged, 1);
  }
  look_set_way(d->look, c->from);
  desk_select(d, c->name);
  if (c->close) desk_do(d, LOOK_DO_FRAME);
  desk_frames(d, 20);
  float zoom = ses_view_zoom(d->ses);
  spfx_rect thing = {0}, again = {0};
  CHECK(look_chosen_rect(d->look, &thing));
  look_set_way(d->look, LOOK_CANVAS);
  desk_frames(d, 60);
  if (touches_it(d))
    test_fail(__FILE__, __LINE__, "%d x %d, %s from %s: the card touches it", c->w, c->h, c->name,
              desk_way_names[c->from]);
  if (c->dragged > 0) CHECK_NEAR(card_of(d).x, c->dragged, 1); // It stays, and the view makes room.
  CHECK(look_chosen_rect(d->look, &again));
  if (c->close && (again.y < 0 || again.y + again.h > (float)c->h))
    test_fail(__FILE__, __LINE__, "%d x %d, %s from %s is cut off: %.0f to %.0f", c->w, c->h, c->name,
              desk_way_names[c->from], (double)again.y, (double)(again.y + again.h));
  // The way back shows what was there before.
  look_set_way(d->look, c->from);
  desk_frames(d, 20);
  CHECK_NEAR(ses_view_zoom(d->ses), zoom, zoom * 2e-3f);
  CHECK(look_chosen_rect(d->look, &again));
  CHECK_NEAR(again.x, thing.x, 1.5);
  CHECK_NEAR(again.y, thing.y, 1.5);
}

// The view gets another size with the arrangement, and what was brought close there left the card no room.
TEST(the_card_is_clear_of_its_thing_after_another_arrangement) {
  static const switched cases[] = {{1440, 900, "Fox", LOOK_PAGES, true, false, 0},
                                   {1440, 900, "Fox", LOOK_PAGES, true, true, 0},
                                   {1440, 900, "High coin", LOOK_BENCH, false, false, 0},
                                   {1440, 900, "Signpost", LOOK_PAGES, true, false, 0},
                                   {1440, 900, "Fox", LOOK_BENCH, true, false, 560},
                                   {900, 700, "Well", LOOK_BENCH, true, false, 0},
                                   {2560, 1440, "Fox", LOOK_BENCH, true, false, 0},
                                   {2560, 1440, "Well", LOOK_BENCH, true, false, 0}};
  desk d;
  for (size_t i = 0; i < LOOK_COUNT(cases); i++) {
    bool same = i && cases[i].w == cases[i - 1].w && !(cases[i - 1].dragged > 0);
    if (i && !same) desk_close(&d);
    if (!same && !desk_open_sized(&d, "another", LOOK_CANVAS, cases[i].w, cases[i].h)) return;
    check_clear(&d, &cases[i]);
  }
  desk_close(&d);
}

// Another thing was brought close, so the hand that put the card there has the last word.
TEST(a_dragged_card_may_lie_over_what_nobody_brought_close) {
  desk d;
  if (!desk_open_sized(&d, "stays", LOOK_CANVAS, 900, 700)) return;
  desk_select(&d, "Fox");
  spfx_rect card = card_of(&d);
  desk_drag(&d, card.x + 150, card.y + 20, 298 + 150, 120);
  CHECK_NEAR(card_of(&d).x, 298, 1);
  look_set_way(d.look, LOOK_BENCH);
  desk_do(&d, LOOK_DO_FRAME);
  desk_do(&d, LOOK_DO_HOME);
  desk_select(&d, "Signpost");
  look_set_way(d.look, LOOK_CANVAS);
  desk_frames(&d, 60);
  CHECK_NEAR(card_of(&d).x, 298, 1);
  CHECK(touches_it(&d));
  desk_close(&d);
}

// The card had its place already, and in the other arrangement the view went on.
TEST(a_card_looks_again_where_its_thing_is_when_canvas_comes_back) {
  desk d;
  if (!desk_open_sized(&d, "back", LOOK_CANVAS, 900, 700)) return;
  desk_select(&d, "Fox");
  desk_frames(&d, 20);
  look_set_way(d.look, LOOK_PAGES);
  desk_frames(&d, 10);
  spfx_rect scene = d.look->scene;
  desk_right_drag(&d, scene.x + scene.w / 2, scene.y + 300, scene.x + scene.w / 2, scene.y + 160);
  float zoom = ses_view_zoom(d.ses) / d.look->scene.w;
  look_set_way(d.look, LOOK_CANVAS);
  desk_frames(&d, 60);
  CHECK(!touches_it(&d));
  CHECK_NEAR(ses_view_zoom(d.ses) / d.look->scene.w, zoom,
             zoom * 2e-3f); // There was room without moving the view.
  desk_close(&d);
}

// While a game is there the view follows no arrangement, and the card waits for none.
TEST(the_card_comes_while_a_game_is_paused) {
  desk d;
  if (!desk_open(&d, "paused", LOOK_PAGES, LOOK_DARK, 1)) return;
  desk_select(&d, "Fox");
  desk_play(&d);
  desk_do(&d, LOOK_DO_PAUSE);
  look_set_way(d.look, LOOK_CANVAS);
  desk_frames(&d, 40);
  // A card that has no place yet is laid out as well, but can't be seen.
  CHECK(d.look->card.placed);
  CHECK_NEAR(card_of(&d).x + card_of(&d).w, d.width - CANVAS_MARGIN, 1);
  CHECK(card_of(&d).h > 100);
  CHECK(desk_shows(&d, "Jump height"));
  desk_close(&d);
}

static void go_to_card(desk *d) {
  spfx_rect card = card_of(d);
  desk_move(d, card.x + 3, card.y + card.h / 2);
  desk_frames(d, 30);
}

TEST(the_card_does_not_answer_to_the_pointer) {
  desk d;
  if (!desk_open(&d, "quiet", LOOK_CANVAS, LOOK_DARK, 1)) return;
  desk_select(&d, "Fox");
  desk_move(&d, 700, 100);
  desk_frames(&d, 30);
  spfx_rect card = card_of(&d);
  CHECK_NEAR(desk_changed_by(&d, card, go_to_card), 0, 0.001);
  desk_close(&d);
}

static void press_g(desk *d) {
  desk_key(d, 0, 'g');
  desk_frames(d, 4);
}

// The button says what is seen: no grid at first, and one over the backdrop when it is lit.
TEST(the_grid_is_off_at_first_and_seen_when_on) {
  desk d;
  if (!desk_open(&d, "grid", LOOK_CANVAS, LOOK_DARK, 1)) return;
  CHECK(!d.look->grid);
  spfx_rect sky = {400, 40, 600, 150};
  float with = desk_changed_by(&d, sky, press_g);
  CHECK(d.look->grid);
  CHECK(with > 0.01f && with < 0.2f); // Thin lines.
  desk_check_picture(&d, "grid");
  ses_view_set_zoom(d.ses, 0.05f); // Never so many lines that they become a surface.
  desk_frames(&d, 4);
  CHECK(desk_changed_by(&d, sky, press_g) < 0.2f);
  CHECK(!d.look->grid);
  desk_close(&d);
}

// The screen rests as soon as the movement ends, and nothing else would put the number right.
TEST(the_zoom_is_right_when_the_view_has_come_to_rest) {
  static const char *const things[] = {"Ledge coin", "Low ledge", "Ground", "Sky"};
  static const look_way ways[] = {LOOK_CANVAS, LOOK_BENCH};
  for (size_t w = 0; w < LOOK_COUNT(ways); w++) {
    desk d;
    if (!desk_open(&d, "rest", ways[w], LOOK_DARK, 1)) return;
    for (size_t i = 0; i < LOOK_COUNT(things); i++) {
      desk_select(&d, things[i]);
      float before = ses_view_zoom(d.ses);
      desk_key(&d, 0, 'f');
      desk_settle(&d);
      CHECK(fabsf(ses_view_zoom(d.ses) - before) > 0);
      char percent[32];
      snprintf(percent, sizeof(percent), "%.0f%%", round((double)ses_view_zoom(d.ses) * 100));
      if (!desk_shows(&d, percent)) test_fail(__FILE__, __LINE__, "%s: it isn't %s", things[i], percent);
    }
    desk_close(&d);
  }
}

// Things change and vanish by themselves then, so every arrangement has to say why.
TEST(changes_that_come_from_another_window_are_said_in_every_arrangement) {
  for (int way = 0; way < LOOK_WAYS; way++) {
    desk d;
    ses_session *other = NULL;
    if (!desk_open(&d, "came-back", (look_way)way, LOOK_LIGHT, 1)) return;
    if (!desk_open_beside(&d, &other) || !other) return;
    size_t things = desk_things(&d);
    desk_select(&d, "Well");
    ses_select_item(other, desk_item(&d, "Well"), SES_SELECT_ONLY);
    CHECK(ses_delete_selection(other));
    desk_frames(&d, 30);
    CHECK_INT(desk_things(&d), things);
    CHECK(!desk_has(&d, "scene/notice"));
    ses_close(other);
    for (int i = 0; i < 300 && desk_things(&d) == things; i++) {
      SDL_Delay(10);
      desk_frames(&d, 1);
    }
    CHECK_INT(desk_things(&d), things - 1);
    desk_frames(&d, 10);
    CHECK(desk_has(&d, "scene/notice"));
    CHECK_STR(d.look->notice.text, "The other window's unsaved changes are here. Look them over, then save.");
    desk_check_picture(&d, "came-back");
    desk_close(&d);
  }
}

// Playing with a tried value has the most to say. Nothing of it may leave the bar but "Playing a copy", where
// the scene is as narrow as it gets beside a page: the button says Stop, which says it too.
TEST(the_bar_of_pages_fits_at_every_width) {
  static const int widths[] = {1440, 1280, 1040, 900};
  for (size_t i = 0; i < LOOK_COUNT(widths); i++) {
    desk d;
    if (!desk_open_sized(&d, "bar-pages", LOOK_PAGES, widths[i], 720)) return;
    desk_select(&d, "Fox");
    try_jump(&d, 3.4f);
    for (int playing = 0; playing < 2; playing++) {
      if (playing) desk_play(&d);
      desk_frames(&d, 10);
      static const char *const parts[] = {"controls/copy", "controls/tried", "controls/problems",
                                          "controls/Discard"};
      spfx_rect bar, before, at;
      if (!desk_find(&d, "controls", &bar) || !desk_find(&d, "controls/transport", &before)) break;
      for (size_t p = 0; p < LOOK_COUNT(parts); p++) {
        if (!desk_has(&d, parts[p]) || !desk_find(&d, parts[p], &at)) continue;
        if (at.x < before.x + before.w || at.x + at.w > bar.x + bar.w - 8)
          test_fail(__FILE__, __LINE__, "%s is squeezed at a width of %d (playing: %d)", parts[p], widths[i],
                    playing);
      }
      CHECK(desk_has(&d, "controls/problems"));
      CHECK(desk_has(&d, "controls/copy") == (playing != 0 && widths[i] > 900));
    }
    char name[32];
    snprintf(name, sizeof(name), "bar-%d", widths[i]);
    desk_picture(&d, name);
    desk_close(&d);
  }
}

// What to do about it is the end of the sentence, so a narrow scene gives it a second line. One that has room
// keeps its height and its place.
TEST(a_sentence_over_a_narrow_scene_is_there_to_its_end) {
  desk d;
  if (!desk_open_sized(&d, "sentence", LOOK_CANVAS, 900, 700)) return;
  for (int way = 0; way < LOOK_WAYS; way++) {
    look_set_way(d.look, (look_way)way);
    desk_frames(&d, 4);
    look_say(d.look, "A file is back, and with it your unsaved changes to it. Look them over, then save.");
    desk_frames(&d, 20);
    spfx_rect scene, box, text;
    if (desk_find(&d, "scene", &scene) && desk_find(&d, "scene/notice", &box) &&
        desk_find(&d, "scene/notice/text", &text)) {
      spfx_ui_id id = spfx_ui_find(d.look->ui, d.look->screen, "scene/notice/text");
      const ui_node *n = ui_find_node(d.look->ui, id.id, NULL);
      bool wide = (float)n->fit[0] > scene.w - 32 - (box.w - text.w);
      if (way != LOOK_CANVAS) CHECK(wide);
      CHECK_INT(n->text_lines, 0); // Every line that it wants.
      if (wide) CHECK(n->decl.box.flags & SPFX_UI_WRAP && text.h > 30);
      CHECK_NEAR(box.h, wide ? text.h + 8 : 32, 4.5);
      CHECK(box.x >= scene.x + 15.5f && box.x + box.w <= scene.x + scene.w - 15.5f);
      CHECK(box.y + box.h <= scene.y + scene.h - 15.5f);
    }
    desk_check_picture(&d, "sentence");
    look_say(d.look, "A short one.");
    desk_frames(&d, 20);
    if (desk_find(&d, "scene/notice", &box)) CHECK_NEAR(box.h, 32, 0.5);
  }
  desk_close(&d);
}
