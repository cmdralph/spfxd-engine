// What the view does by itself follows one thing: it stays in view beside whatever else was clicked or
// chosen, keeps its place and size between 2D and 3D, and is shown whole by F. Each of these went wrong once.
#include "view_editor/rules.h"
#include "view_editor/switch.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

// How much of a thing lies in the part of the scene that nothing covers, from 0 to 1.
static float free_share(desk *d, const char *name) {
  const ses_item item = desk_item(d, name);
  const ses_pose pose = ses_view_pose(d->ses);
  ses_measure m;
  bool any =
      ses_view_measure(d->ses, &item, &pose, look_scene_pixels(d->look), look_free_pixels(d->look), &m);
  return any && m.area > 0 ? m.inside / m.area : 0;
}

// One hundredth is left for the rounding of outlines.
static bool check_whole(desk *d, const char *name, const char *when) {
  const float part = free_share(d, name);
  if (part > 0.99f) return true;
  test_fail(__FILE__, __LINE__, "%s, %s, %d x %d, %s: %.0f %% of %s is in view",
            ses_view_get_mode(d->ses) == SES_VIEW_3D ? "3D" : "2D", desk_way_names[d->look->way], d->width,
            d->height, when, (double)(100 * part), name);
  return false;
}

// Where a thing is on the screen, in pixels, which are points here.
static spfx_rect on_screen(desk *d, const char *name) {
  const ses_item item = desk_item(d, name);
  const ses_pose pose = ses_view_pose(d->ses);
  const spfx_rect view = look_scene_pixels(d->look);
  ses_measure m = {0};
  CHECK(ses_view_measure(d->ses, &item, &pose, view, view, &m));
  return m.bounds;
}

// The rule's "in view", 1 being enough: half of the thing, an eighth of the free part filled by it, or half
// of what fits of something long. NULL: of what is chosen.
static float in_view(desk *d, const char *name) {
  ses_item item = {0};
  if (name) item = desk_item(d, name);
  const ses_pose pose = ses_view_pose(d->ses);
  const spfx_rect free = look_free_pixels(d->look);
  ses_measure m;
  if (!ses_view_measure(d->ses, name ? &item : NULL, &pose, look_scene_pixels(d->look), free, &m)) return 0;
  if (m.area <= 0) return 0;
  const spfx_rect b = m.bounds;
  const float w = fminf(b.x + b.w, free.x + free.w) - fmaxf(b.x, free.x);
  const float h = fminf(b.y + b.h, free.y + free.h) - fmaxf(b.y, free.y);
  const bool filled = w > 0 && h > 0 && m.inside >= w * h / 2;
  const float along = filled ? 2 * w * h / (fminf(b.w, free.w) * fminf(b.h, free.h)) : 0;
  return fmaxf(along, fmaxf(2 * m.inside / m.area, 8 * m.inside / (free.w * free.h)));
}

// Somebody's hand on the view, which every arrangement then goes by.
static void put_view(desk *d, ses_pose pose) {
  ses_view_set_pose(d->ses, pose);
  desk_frames(d, 4);
}

// Back to the first view for another case. A centimetre aside each time, so that this is a movement, and no
// view that was left before is taken for the one in front.
static void start_over(desk *d, ses_pose start, int turn) {
  start.center.x += 0.01f * (float)turn;
  start.focus.x += 0.01f * (float)turn;
  put_view(d, start);
}

// Canvas as it first was, in 2D or with depth, and the view to start each case from there.
static ses_pose start_in(desk *d, ses_pose first, bool deep) {
  switch_to(d, LOOK_CANVAS);
  start_over(d, first, deep ? 40 : 30);
  if (deep) press(d, LOOK_DO_MODE);
  return ses_view_pose(d->ses);
}

static void move_thing_on_screen(desk *d, const char *name, float x, float y) { // Its middle goes there.
  const ses_item item = desk_item(d, name);
  const spfx_rect r = on_screen(d, name);
  const spfx_vec2 by = {x - r.x - r.w / 2, y - r.y - r.h / 2};
  put_view(d, ses_view_shifted(d->ses, &item, ses_view_pose(d->ses), by));
}

static void stand_at(desk *d, const char *name, float x, float y, float z) {
  char text[96];
  snprintf(text, sizeof(text), "[%.2f, %.2f, %.2f]", (double)x, (double)y, (double)z);
  CHECK(spfx_doc_set(d->ses->store, ses_at(d->ses, desk_item(d, name).id), "transform.position", text));
  desk_frames(d, 4);
}

static void turn_to(desk *d, float yaw, float pitch) {
  ses_pose pose = ses_view_pose(d->ses);
  pose.yaw = yaw;
  pose.pitch = pitch;
  ses_view_set_pose(d->ses, pose);
}

static void choose_both(desk *d, const char *const names[], int count) {
  desk_select(d, names[0]);
  for (int i = 1; i < count; i++) ses_select_item(d->ses, desk_item(d, names[i]), SES_SELECT_TOGGLE);
  desk_frames(d, 4);
}

// Another arrangement, or in Canvas a panel that comes to stay.
typedef enum elsewhere { IN_BENCH, IN_PAGES, BY_CARD, BY_OUTLINE } elsewhere;
static const char *const elsewhere_names[] = {"Workbench", "Pages", "pinned card", "pinned outline"};

static void go_elsewhere(desk *d, elsewhere to) {
  if (to == IN_BENCH) switch_to(d, LOOK_BENCH);
  if (to == IN_PAGES) switch_to(d, LOOK_PAGES);
  if (to == BY_CARD) press(d, LOOK_DO_PIN_CARD);
  if (to == BY_OUTLINE) press(d, LOOK_DO_PIN_OUTLINE);
}

static void come_back(desk *d, elsewhere from) {
  if (from == IN_BENCH || from == IN_PAGES) switch_to(d, LOOK_CANVAS);
  if (from == BY_CARD) press(d, LOOK_DO_PIN_CARD);
  if (from == BY_OUTLINE) press(d, LOOK_DO_PIN_OUTLINE);
}

static void click_under_the_fox(desk *d) {
  const spfx_rect fox = on_screen(d, "Fox");
  desk_click(d, fox.x + fox.w / 2, fox.y + fox.h + 25);
  desk_frames(d, 40);
}

// The sheet comes over both. Whoever clicked the soil wants to see it, but not nothing else.
TEST(a_sheet_that_comes_over_the_soil_leaves_the_player_in_view) {
  for (int deep = 0; deep < 2; deep++) {
    desk d;
    if (!desk_open_sized(&d, "soil-sheet", LOOK_CANVAS, 800, 700)) return;
    if (deep) press(&d, LOOK_DO_MODE);
    CHECK(share_of(&d, "Fox") > 0.99f);
    click_under_the_fox(&d);
    CHECK(d.look->sides.sheet);
    CHECK(!strncmp(desk_chosen(&d), "Grass", 5) || !strcmp(desk_chosen(&d), "Ground"));
    CHECK(in_view(&d, NULL) > 0.1f);
    check_whole(&d, "Fox", "a sheet over the soil");
    desk_close(&d);
  }
}

TEST(a_click_on_the_soil_does_not_take_the_player_out_of_view) {
  static const int sizes[][2] = {{1440, 900}, {800, 700}};
  int judged = 0;
  for (int size = 0; size < 2; size++) {
    desk d;
    if (!desk_open_sized(&d, "soil", LOOK_CANVAS, sizes[size][0], sizes[size][1])) return;
    const ses_pose first = ses_view_pose(d.ses);
    for (int deep = size; deep < 2; deep++) { // Small, only depth has such a piece.
      const ses_pose start = start_in(&d, first, deep);
      for (int i = 0; i < 2 * LOOK_WAYS; i++) {
        const look_way from = (look_way)(i / 2), to = (look_way)((i / 2 + 1 + i % 2) % LOOK_WAYS);
        desk_do(&d, LOOK_DO_NOTHING);
        switch_to(&d, LOOK_CANVAS);
        start_over(&d, start, 10 * deep + i + 1);
        switch_to(&d, from);
        click_under_the_fox(&d); // In a small window a sheet comes, and may take the view along.
        // Only where the piece is what the rule names: partly in view, and too long to fit.
        spfx_rect piece = {0};
        if (strncmp(desk_chosen(&d), "Grass", 5) || !whole_rect(&d, &piece)) continue;
        const spfx_rect free = look_free_pixels(d.look);
        if ((piece.w <= free.w && piece.h <= free.h) || in_view(&d, NULL) >= 1) continue;
        if (free_share(&d, "Fox") <= 0.99f) continue;
        judged++;
        switch_to(&d, to);
        check_whole(&d, "Fox", "soil clicked, other arrangement");
      }
    }
    desk_close(&d);
  }
  CHECK(judged >= 12); // The large window alone has that many.
}

TEST(surroundings_that_are_chosen_leave_the_player_in_view) {
  static const int sizes[][2] = {{800, 700}, {1440, 900}};
  for (int size = 0; size < 2; size++) {
    desk d;
    if (!desk_open_sized(&d, "night", LOOK_CANVAS, sizes[size][0], sizes[size][1])) return;
    const ses_pose first = ses_view_pose(d.ses);
    for (int deep = 0; deep < 2; deep++) {
      const ses_pose start = start_in(&d, first, deep);
      bool good = true;
      // From each arrangement to each other one, and in Canvas beside the card as well.
      for (int i = 0; good && i < 9; i++) {
        const look_way from = (look_way)(i / 3), to = (look_way)((i / 3 + 1 + i % 3) % LOOK_WAYS);
        const bool card = i % 3 == 2;
        if (card && from != LOOK_CANVAS) continue;
        switch_to(&d, from);
        start_over(&d, start, 10 * deep + i + 1);
        desk_select(&d, "Fox");
        put_at_the_right(&d, 60);
        desk_do(&d, LOOK_DO_NOTHING);
        choose_in_list(&d, "Night");
        CHECK(free_share(&d, "Fox") > 0.99f);
        if (card)
          press(&d, LOOK_DO_PIN_CARD);
        else
          switch_to(&d, to);
        good = check_whole(&d, "Fox", "Night chosen");
        if (card) press(&d, LOOK_DO_PIN_CARD);
      }
    }
    if (size) { // The same line of the rule for soil that was clicked, with depth and beside a panel.
      press(&d, LOOK_DO_MODE);
      start_in(&d, first, true);
      desk_select(&d, "Fox");
      put_at_the_right(&d, 60);
      desk_do(&d, LOOK_DO_NOTHING);
      click_under_the_fox(&d);
      CHECK(!strncmp(desk_chosen(&d), "Grass", 5));
      press(&d, LOOK_DO_PIN_CARD);
      check_whole(&d, "Fox", "soil clicked, card pinned");
    }
    desk_close(&d);
  }
}

TEST(a_player_who_was_dragged_and_let_go_is_in_view_where_a_view_is_taken_back) {
  static const elsewhere there[] = {IN_BENCH, IN_PAGES, BY_CARD, BY_OUTLINE};
  desk d;
  if (!desk_open_sized(&d, "dragged", LOOK_CANVAS, 1440, 900)) return;
  const ses_pose flat = ses_view_pose(d.ses);
  press(&d, LOOK_DO_MODE);
  ses_pose start = ses_view_pose(d.ses);
  for (int i = 0; i < 6; i++) {
    const elsewhere to = there[i % 4];
    if (i == 4) { // Without depth it has always been so, for the arrangements.
      press(&d, LOOK_DO_MODE);
      start = flat;
    }
    desk_do(&d, LOOK_DO_NOTHING);
    switch_to(&d, LOOK_CANVAS);
    start_over(&d, start, i + 1);
    go_elsewhere(&d, to); // So that there is a view to take back.
    come_back(&d, to);
    const spfx_rect fox = on_screen(&d, "Fox"), s = d.look->scene;
    const float x = to == BY_OUTLINE ? s.x + fox.w / 2 + 30 : s.x + s.w - fox.w / 2 - 30;
    desk_click(&d, fox.x + fox.w / 2, fox.y + fox.h / 2);
    CHECK_STR(desk_chosen(&d), "Fox");
    desk_frames(&d, 20);
    desk_drag(&d, fox.x + fox.w / 2, fox.y + fox.h / 2, x, fox.y + fox.h / 2);
    desk_frames(&d, 20);
    for (int k = 0; k < 3 && d.look->chosen_count; k++) desk_do(&d, LOOK_DO_NOTHING); // The outline first.
    CHECK_INT(d.look->chosen_count, 0);
    const spfx_rect moved = on_screen(&d, "Fox");
    CHECK_NEAR(moved.x + moved.w / 2, x, 40); // Else nothing was dragged, and nothing is tested.
    CHECK(free_share(&d, "Fox") > 0.99f);
    go_elsewhere(&d, to);
    check_whole(&d, "Fox", elsewhere_names[to]);
    come_back(&d, to);
    CHECK(ses_undo(d.ses)); // The player goes back for the next case.
    desk_frames(&d, 4);
  }
  desk_close(&d);
}

// How many points of the pictures lie side by side in the view.
static float across(desk *d) {
  return d->look->scene.w / ses_view_zoom(d->ses);
}

TEST(depth_and_back_with_something_at_the_side_keeps_the_stretch_round_after_round) {
  static const char *const names[] = {"Fox", NULL, "Well"};
  desk d;
  if (!desk_open_sized(&d, "rounds", LOOK_CANVAS, 1440, 900)) return;
  const ses_pose start = ses_view_pose(d.ses);
  for (int i = 0; i < 3; i++)
    for (elsewhere to = IN_BENCH; to <= BY_CARD; to++) {
      start_over(&d, start, 1 + i * 3 + (int)to);
      desk_select(&d, names[i] ? names[i] : "Fox");
      put_at_the_right(&d, 100);
      if (!names[i]) desk_do(&d, LOOK_DO_NOTHING);
      const float before = across(&d);
      for (int round = 0; round < 2; round++) {
        press(&d, LOOK_DO_MODE);
        go_elsewhere(&d, to);
        press(&d, LOOK_DO_MODE);
        const float second = across(&d);
        come_back(&d, to);
        const float back = across(&d);
        if (fabsf(second - before) <= before * 0.01f && fabsf(back - before) <= before * 0.01f) continue;
        test_fail(__FILE__, __LINE__, "%s, %s, round %d: %.0f across, then %.0f, instead of %.0f",
                  names[i] ? names[i] : "nothing", elsewhere_names[to], round + 1, (double)second,
                  (double)back, (double)before);
        break;
      }
    }
  desk_close(&d);
}

// Pixels that a metre takes up where a thing stands, and where its middle is.
static float metre_at(desk *d, const char *name, spfx_vec2 *middle) {
  ses_lens lens = lens_to_be(d);
  ses_box box = {0};
  ses_bounds(d->ses, ses_entity(d->ses, desk_item(d, name)), &lens, &box);
  if (box.layers) lens = ses_lens_of_layers(&lens);
  const spfx_vec3 at = spfx_vec3_lerp(box.min, box.max, 0.5f);
  CHECK(ses_lens_to_pixel(&lens, at, middle));
  return ses_lens_scale(&lens, at);
}

typedef struct stood { // How a thing was on the screen.
  spfx_rect r;
  spfx_vec2 middle;
  float metre;
} stood;

static stood stands(desk *d, const char *name) {
  stood s = {.r = on_screen(d, name)};
  s.metre = metre_at(d, name, &s.middle);
  return s;
}

// The same size, and the same place unless the view had to move to keep the turned thing whole. A model has
// depth of its own, so its size may differ by a twentieth and the middle of what is seen of it by 16 points.
static void check_stands(desk *d, const char *name, const stood *was) {
  const stood is = stands(d, name);
  const spfx_vec2 by = {is.r.x + is.r.w / 2 - was->r.x - was->r.w / 2,
                        is.r.y + is.r.h / 2 - was->r.y - was->r.h / 2};
  const float off =
      fminf(hypotf(by.x, by.y), hypotf(is.middle.x - was->middle.x, is.middle.y - was->middle.y));
  const spfx_rect free = look_free_pixels(d->look);
  const bool fitted_there = is.r.x - by.x >= free.x && is.r.y - by.y >= free.y &&
                            is.r.x - by.x + is.r.w <= free.x + free.w &&
                            is.r.y - by.y + is.r.h <= free.y + free.h;
  if (fabsf(is.metre - was->metre) <= was->metre * 0.05f && (off <= 16 || !fitted_there)) return;
  test_fail(__FILE__, __LINE__, "%s, %d x %d, %s: a metre was %.1f points and is %.1f, moved by %.0f, %.0f",
            desk_way_names[d->look->way], d->width, d->height, name, (double)was->metre, (double)is.metre,
            (double)by.x, (double)by.y);
}

TEST(depth_brings_the_camera_no_closer_to_chosen_models) {
  static const char *const both[] = {"Well", "Gate"};
  static const char *const single[] = {"Gate", "Arch", "Well"};
  static const int sizes[][2] = {{1440, 900}, {1000, 700}};
  desk d;
  if (!desk_open_sized(&d, "closer", LOOK_CANVAS, 1440, 900)) return;
  const ses_pose start = ses_view_pose(d.ses);
  for (int i = 0; i < 2 * LOOK_WAYS; i++) {
    desk_do(&d, LOOK_DO_NOTHING);
    desk_resize(&d, sizes[i / LOOK_WAYS][0], sizes[i / LOOK_WAYS][1]);
    switch_to(&d, (look_way)(i % LOOK_WAYS));
    // Two models, once brought close by F and once seen from far, keep being in view as a whole.
    for (int far = 0; far < 2; far++) {
      start_over(&d, start, 10 * i + far + 1);
      for (int k = 0; far && k < 3; k++) press(&d, LOOK_DO_FURTHER);
      choose_both(&d, both, 2);
      if (!far) press(&d, LOOK_DO_FRAME);
      if (free_share(&d, both[0]) <= 0.99f || free_share(&d, both[1]) <= 0.99f) continue;
      press(&d, LOOK_DO_MODE);
      for (int k = 0; k < 2; k++) check_whole(&d, both[k], far ? "from far, then D" : "F, then D");
      press(&d, LOOK_DO_MODE);
    }
    const char *name = single[i % 3]; // One of the three, another in each size.
    desk_do(&d, LOOK_DO_NOTHING);
    start_over(&d, start, 10 * i + 3);
    choose_in_list(&d, name);
    const stood was = stands(&d, name);
    press(&d, LOOK_DO_MODE);
    check_stands(&d, name, &was);
    press(&d, LOOK_DO_MODE);
  }
  desk_close(&d);
}

TEST(a_chosen_model_stays_at_its_place_on_the_screen_when_the_view_gets_depth) {
  static const char *const models[] = {"Arch", "Well", "Gate"};
  static const spfx_vec2 places[] = {{432, 0}, {0, -180}, {432, 180}}; // From the middle.
  int judged = 0;
  desk d;
  if (!desk_open_sized(&d, "thrown", LOOK_CANVAS, 1440, 900)) return;
  const ses_pose start = ses_view_pose(d.ses);
  for (int i = 0; i < 3 * 3 * LOOK_WAYS; i++) {
    const char *name = models[i / 3 % 3];
    switch_to(&d, (look_way)(i / 9));
    start_over(&d, start, i + 1);
    desk_select(&d, name);
    const spfx_rect s = d.look->scene;
    move_thing_on_screen(&d, name, s.x + s.w / 2 + places[i % 3].x, s.y + s.h / 2 + places[i % 3].y);
    if (free_share(&d, name) <= 0.99f) continue; // A narrower scene has no such place.
    judged++;
    const stood was = stands(&d, name);
    press(&d, LOOK_DO_MODE);
    check_stands(&d, name, &was);
    press(&d, LOOK_DO_MODE);
  }
  CHECK(judged >= 12);
  desk_close(&d);
}

// What a click in the middle of the scene chooses. The view stays, and nothing is chosen afterwards.
static void click_in_the_middle(desk *d, char *name, size_t size) {
  const spfx_rect s = d->look->scene;
  desk_click(d, s.x + s.w / 2, s.y + s.h / 2);
  desk_frames(d, 4);
  snprintf(name, size, "%s", desk_chosen(d));
  desk_do(d, LOOK_DO_NOTHING);
}

// The middle of the thing in the middle of the view, `beyond` metres farther than what the camera turns
// around, which is where panning a turned view leaves it.
static void look_past(desk *d, const char *name, float distance, float beyond) {
  ses_lens lens = lens_to_be(d);
  ses_box box = {0};
  ses_bounds(d->ses, ses_entity(d->ses, desk_item(d, name)), &lens, &box);
  ses_pose pose = ses_view_pose(d->ses);
  pose.distance = distance;
  pose.focus = spfx_vec3_sub(spfx_vec3_lerp(box.min, box.max, 0.5f), spfx_vec3_scale(lens.forward, beyond));
  put_view(d, pose);
}

TEST(with_nothing_chosen_a_model_in_the_middle_stays_there_when_the_view_loses_its_depth) {
  static const char *const models[] = {"Arch", "Bars", "Well"};
  static const float beyond[] = {-6, 6};
  int judged = 0;
  desk d;
  if (!desk_open_sized(&d, "middle", LOOK_CANVAS, 1440, 900)) return;
  stand_at(&d, "Well", 30, 0, 0); // Far from the player.
  press(&d, LOOK_DO_MODE);
  for (int i = 0; i < 3 * 2 * LOOK_WAYS; i++) {
    const char *name = models[i / 2 % 3];
    desk_do(&d, LOOK_DO_NOTHING);
    switch_to(&d, (look_way)(i / 6));
    look_past(&d, name, 16, beyond[i % 2]);
    char was[64], is[64];
    click_in_the_middle(&d, was, sizeof(was));
    // Something else may stand before it, or the player may be in view beside it.
    if (strcmp(was, name) || in_view(&d, "Fox") >= 1) continue;
    judged++;
    press(&d, LOOK_DO_MODE);
    const spfx_rect now = on_screen(&d, name), s = d.look->scene;
    click_in_the_middle(&d, is, sizeof(is));
    // The point under the middle stays, so the middle of the view still is within the model's outline. What
    // lies before or behind that point goes by some points.
    const float x = now.x + now.w / 2 - s.x - s.w / 2, y = now.y + now.h / 2 - s.y - s.h / 2;
    if (strcmp(is, was) || fabsf(x) > now.w / 2 || fabsf(y) > now.h / 2)
      test_fail(__FILE__, __LINE__, "%s: %s was in the middle, then \"%s\" is, and it is %.0f, %.0f off",
                desk_way_names[d.look->way], was, is, (double)x, (double)y);
    press(&d, LOOK_DO_MODE);
  }
  CHECK(judged >= 6);
  desk_close(&d);
}

TEST(what_f_showed_of_a_picture_and_a_model_is_in_view_with_depth_as_well) {
  static const char *const pairs[][2] = {
      {"Gate", "Path coin"}, {"Arch", "Old tree"}, {"Well", "Fox"}, {"Well", "Signpost"}};
  static const int sizes[][2] = {{1440, 900}, {1000, 700}};
  int judged = 0;
  desk d;
  if (!desk_open_sized(&d, "pairs", LOOK_CANVAS, 1440, 900)) return;
  const ses_pose start = ses_view_pose(d.ses);
  // Each pair in each arrangement, the two sizes taking turns.
  for (int i = 0; i < 4 * LOOK_WAYS; i++) {
    const char *const *pair = pairs[i % 4];
    desk_do(&d, LOOK_DO_NOTHING);
    desk_resize(&d, sizes[i % 2][0], sizes[i % 2][1]);
    switch_to(&d, (look_way)(i / 4));
    start_over(&d, start, i + 1);
    choose_both(&d, pair, 2);
    press(&d, LOOK_DO_FRAME);
    if (free_share(&d, pair[0]) <= 0.99f || free_share(&d, pair[1]) <= 0.99f) continue;
    press(&d, LOOK_DO_MODE);
    if (is_apart(&d)) continue; // So narrow a scene has no room for both with depth, whatever the distance.
    judged++;
    for (int k = 0; k < 2; k++) check_whole(&d, pair[k], "F, then D");
    press(&d, LOOK_DO_MODE);
  }
  CHECK(judged >= 8);
  desk_close(&d);
}

TEST(a_thing_that_fits_comes_along_whole_however_often_a_panel_came_before) {
  static const char *const names[] = {"Old tree", "High ledge", "Well"};
  static const elsewhere there[] = {BY_CARD, IN_PAGES};
  desk d;
  if (!open_with(&d, "again", true, "Fox")) return;
  const ses_pose start = ses_view_pose(d.ses);
  for (int i = 0; i < 3 * 2; i++) {
    const char *name = names[i / 2];
    const elsewhere to = there[i % 2];
    // The first time first, then again after the panel has been there with the player chosen.
    for (int before = 0; before < 2; before++) {
      start_over(&d, start, 2 * i + before + 1);
      desk_select(&d, name);
      put_at_the_right(&d, 35);
      desk_select(&d, "Fox");
      if (before) {
        go_elsewhere(&d, to);
        come_back(&d, to);
      }
      desk_select(&d, name);
      CHECK(free_share(&d, name) > 0.99f);
      go_elsewhere(&d, to);
      check_whole(&d, name, before ? "second time" : "first time");
      come_back(&d, to);
    }
  }
  desk_close(&d);
}

TEST(f_shows_a_picture_and_a_model_however_far_before_or_behind_it) {
  static const char *const pair[] = {"Fox", "Well"};
  static const float depths[] = {-12, -6, -1, 1, 6, 9, 12};
  static const float pitches[] = {0, -10, -25};
  desk d;
  if (!open_with(&d, "before", true, "Fox")) return;
  choose_both(&d, pair, 2);
  const spfx_rect all = look_free_pixels(d.look);
  // With the view turned by 30 degrees, pictures and models lie some 500 points apart at any distance, so a
  // part narrower than this has no room for both.
  const spfx_rect narrow = {all.x + all.w / 6, all.y, all.w * 0.65f, all.h};
  int wrong = 0;
  for (int i = 0; i < 7; i++) {
    stand_at(&d, "Well", -5, 0, depths[i]);
    for (int k = 0; k < 3 * 2 * 2; k++) {
      const float yaw = k % 2 ? 30 : 0, pitch = pitches[k / 4];
      const spfx_rect free = k / 2 % 2 ? narrow : all;
      turn_to(&d, yaw, pitch);
      ses_view_frame(d.ses, free, true, 0);
      const ses_pose pose = ses_view_pose(d.ses);
      float part[2] = {0, 0};
      for (int j = 0; j < 2; j++) {
        const ses_item item = desk_item(&d, pair[j]);
        ses_measure m = {0};
        if (ses_view_measure(d.ses, &item, &pose, look_scene_pixels(d.look), free, &m) && m.area > 0)
          part[j] = m.inside / m.area;
      }
      if (part[0] > 0.99f && part[1] > 0.99f) continue;
      wrong++;
      test_fail(__FILE__, __LINE__,
                "Well at z %.0f, yaw %.0f, pitch %.0f, %.0f wide: Fox %.0f %%, Well %.0f %%",
                (double)depths[i], (double)yaw, (double)pitch, (double)free.w, (double)(100 * part[0]),
                (double)(100 * part[1]));
    }
  }
  CHECK_INT(wrong, 0);
  desk_close(&d);
}

// From `pose`, a group chosen in the list. The camera comes no closer; unless the group may have to be
// stepped back from, it stays as far as it is, give or take a thousandth.
static void choose_from(desk *d, ses_pose pose, const char *group, bool may_step_back) {
  put_view(d, pose);
  const float before = ses_view_pose(d->ses).distance;
  choose_in_list(d, group);
  const float after = ses_view_pose(d->ses).distance;
  if (after >= before * 0.999f && (may_step_back || after <= before * 1.001f)) return;
  test_fail(__FILE__, __LINE__, "%s chosen at yaw %.0f: the camera went from %.2f m to %.2f m", group,
            (double)pose.yaw, (double)before, (double)after);
}

TEST(a_group_chosen_in_the_list_is_moved_to_at_the_same_distance) {
  static const float yaws[] = {30, 60, 0, -50, 45};
  desk d;
  if (!desk_open_sized(&d, "groups", LOOK_CANVAS, 1440, 900)) return;
  press(&d, LOOK_DO_MODE);
  const ses_pose start = ses_view_pose(d.ses);
  // The sample as it is. Level holds pictures and models, seen from where the Well was, a little too low.
  for (int i = 0; i < 5; i++) {
    desk_do(&d, LOOK_DO_NOTHING);
    ses_pose pose = start;
    pose.yaw = yaws[i];
    put_view(&d, pose);
    choose_in_list(&d, "Well");
    ses_camera_pan(d.ses, (spfx_vec2){0, 0.3f * d.look->scene.h});
    desk_frames(&d, 4);
    pose = ses_view_pose(d.ses);
    desk_do(&d, LOOK_DO_NOTHING);
    choose_from(&d, pose, "Level", false);
    desk_do(&d, LOOK_DO_NOTHING);
    choose_from(&d, pose, "Coins", true);
  }
  // A group of one model and one picture, seen from the player, partly from behind the camera.
  CHECK(ses_move_item(d.ses, desk_item(&d, "Far coin"), desk_item(&d, "Gate"), (ses_item){0}));
  desk_frames(&d, 10);
  for (int i = 0; i < 10; i++) {
    desk_do(&d, LOOK_DO_NOTHING);
    ses_pose pose = start;
    pose.focus = (spfx_vec3){-6, 0.75f, 0};
    pose.distance = i % 2 ? start.distance : 15;
    pose.yaw = yaws[i / 2];
    choose_from(&d, pose, "Gate", false);
    CHECK(in_view(&d, NULL) >= 1);
  }
  desk_close(&d);
}

// Signpost made 200 m long and thin: of its whole area little is ever in view, and it fills little of the
// view. It is seen from the front, so that with depth it is a straight strip as well.
TEST(half_of_what_fits_of_a_long_wall_is_in_view_so_choosing_it_moves_nothing) {
  desk d;
  if (!desk_open_sized(&d, "wall", LOOK_CANVAS, 1440, 900)) return;
  CHECK(
      spfx_doc_set(d.ses->store, ses_at(d.ses, desk_item(&d, "Signpost").id), "sprite.size", "[200.0, 0.5]"));
  const ses_pose first = ses_view_pose(d.ses);
  for (int deep = 0; deep < 2; deep++) {
    start_in(&d, first, deep);
    if (deep) turn_to(&d, 0, 0);
    desk_frames(&d, 4);
    const ses_pose start = ses_view_pose(d.ses);
    // In each arrangement: from a quarter of the way across the view to beyond its end, and only its very
    // beginning.
    for (int i = 0; i < 2 * LOOK_WAYS; i++) {
      const int little = i % 2;
      desk_do(&d, LOOK_DO_NOTHING);
      switch_to(&d, (look_way)(i / 2));
      start_over(&d, start, 10 * deep + i + 1);
      stand_at(&d, "Signpost", 0, 2, 0);
      const spfx_rect s = d.look->scene;
      spfx_vec2 middle;
      const float metre = metre_at(&d, "Signpost", &middle);
      const float left = s.x + s.w * (little ? 0.85f : 0.25f);
      stand_at(&d, "Signpost", (left - on_screen(&d, "Signpost").x) / metre, 2, 0);
      const ses_item item = desk_item(&d, "Signpost");
      const spfx_rect free = look_free_pixels(d.look);
      ses_measure m = {0};
      const ses_pose pose = ses_view_pose(d.ses);
      CHECK(ses_view_measure(d.ses, &item, &pose, look_scene_pixels(d.look), free, &m));
      CHECK_NEAR(m.bounds.x, left, 2);
      CHECK(m.inside > 0 && m.inside < m.area / 2 && m.inside < free.w * free.h / 8); // Only its length.
      const ses_lens before = lens_to_be(&d);
      choose_in_list(&d, "Signpost");
      const ses_lens after = lens_to_be(&d);
      const float by = spfx_vec3_distance(before.position, after.position);
      if (little ? by > 0.1f : by < 1e-3f) continue;
      test_fail(__FILE__, __LINE__, "%s, %s: the view moved by %.2f m for %s of the wall",
                desk_way_names[d.look->way], deep ? "3D" : "2D", (double)by, little ? "a sliver" : "most");
    }
  }
  desk_close(&d);
}

static void begin(desk *d, look_do what) { // Without waiting for it to end.
  look_ask(d->look, what, 0);
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_frames(d, 2);
}

// A D and a D back somewhere else, so that what D remembers is not what comes next.
static void turn_elsewhere(desk *d, ses_pose start, int turn) {
  start_over(d, start, turn);
  press(d, LOOK_DO_MODE);
  press(d, LOOK_DO_MODE);
}

TEST(depth_pressed_while_the_view_still_moves_ends_that_movement_first) {
  static const char *const names[] = {"Well", "Old tree"};
  desk d;
  if (!open_with(&d, "moving", false, "Fox")) return;
  ses_pose start = ses_view_pose(d.ses);
  for (int i = 0; i < 4; i++) {
    const char *name = names[i % 2];
    if (i == 2) { // Then from a view with depth.
      press(&d, LOOK_DO_MODE);
      start = ses_view_pose(d.ses);
    }
    // Once after F has arrived, and once while it is on its way.
    turn_elsewhere(&d, start, 4 * i + 1);
    start_over(&d, start, 4 * i + 2);
    desk_select(&d, name);
    press(&d, LOOK_DO_FRAME);
    const ses_lens arrived = lens_to_be(&d);
    press(&d, LOOK_DO_MODE);
    const ses_lens turned = lens_to_be(&d);
    press(&d, LOOK_DO_MODE);
    turn_elsewhere(&d, start, 4 * i + 3);
    start_over(&d, start, 4 * i + 4);
    begin(&d, LOOK_DO_FRAME);
    CHECK(d.ses->view.moving); // Else this shows nothing.
    press(&d, LOOK_DO_MODE);
    const ses_lens at_once = lens_to_be(&d);
    press(&d, LOOK_DO_MODE);
    const ses_lens back = lens_to_be(&d);
    if (!same_lens(&turned, &at_once) || !same_lens(&arrived, &back))
      test_fail(__FILE__, __LINE__, "%s, %s: D during F ends in another view", name, i < 2 ? "2D" : "3D");
  }
  desk_close(&d);
}

// The larger kind is then shown as F shows it by itself.
TEST(from_behind_f_shows_the_larger_kind_of_a_mixed_choice_as_a_whole) {
  static const char *const picks[2][3] = {{"Well", "Path coin", NULL}, {"Ledge coin", "Path coin", "Well"}};
  static const int larger[2] = {1, 2}; // How many of them, from the first on.
  desk d; // In the Workbench no card decides on which side of the view it stands.
  if (!desk_open_sized(&d, "behind", LOOK_BENCH, 1440, 900)) return;
  press(&d, LOOK_DO_MODE);
  const ses_pose start = ses_view_pose(d.ses);
  for (int i = 0; i < 2; i++) {
    // The Well stands above the middle of the pictures, so that showing both would look elsewhere.
    stand_at(&d, "Well", i ? 3 : -6, i ? 7 : 4, 0);
    for (int pitch = 0; pitch >= -10; pitch -= 5) {
      start_over(&d, start, 1 - pitch);
      turn_to(&d, 180, (float)pitch);
      const ses_pose from = ses_view_pose(d.ses);
      choose_both(&d, picks[i], larger[i]);
      press(&d, LOOK_DO_FRAME);
      const ses_pose alone = ses_view_pose(d.ses);
      put_view(&d, from);
      choose_both(&d, picks[i], i ? 3 : 2);
      press(&d, LOOK_DO_FRAME);
      const ses_pose both = ses_view_pose(d.ses);
      for (int k = 0; k < larger[i]; k++) check_whole(&d, picks[i][k], "F from behind");
      CHECK_NEAR(both.distance, alone.distance, alone.distance * 0.01f);
      CHECK_NEAR(spfx_vec3_distance(both.focus, alone.focus), 0, 0.05f);
    }
  }
  desk_close(&d);
}
