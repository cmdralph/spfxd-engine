// The page: what it says about a thing and about the scene is true, and every word that is underlined does
// it.
#include "pages.h"

#include "session/internal.h"

#include <SDL3/SDL.h>

static void says(desk *d, const char *text) {
  if (desk_shows(d, text)) return;
  test_fail(__FILE__, __LINE__, "the page doesn't say \"%s\"", text);
  desk_dump(d);
}

static void press(desk *d, const char *path) {
  CHECK(desk_press(d, path));
  desk_frames(d, 15);
}

#define CHANGES "It can be renamed, duplicated, copied, cut, switched off or deleted."

TEST(a_thing_s_page_says_what_can_be_done_and_the_words_do_it) {
  desk d;
  if (!desk_open(&d, "do", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  desk_select(&d, "Well");
  says(&d, "What you can do with it");
  says(&d, CHANGES " It could also have another component, or something inside it. In the list it can go up, "
                   "down, into Gate or out of Level.");
  press(&d, "into Gate");
  CHECK_STR(desk_parent(&d, "Well"), "Gate");
  says(&d, CHANGES " It could also have another component, or something inside it. In the list it can go up, "
                   "into Bars or out of Gate."); // It is the last there now: there is no down.
  press(&d, "out of Gate");
  CHECK_STR(desk_parent(&d, "Well"), "Level");
  press(&d, "something inside it");
  CHECK(desk_has(&d, "things to add"));
  desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
  desk_frames(&d, 4);
  press(&d, "add part"); // The list of components hangs from its link.
  spfx_rect link, list;
  if (desk_find(&d, "add part", &link) && desk_find(&d, "components to add", &list))
    CHECK(list.y + list.h <= link.y + 1 || list.y >= link.y + link.h - 1);
  desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
  desk_frames(&d, 4);
  CHECK(!desk_has(&d, "components to add"));
  press(&d, "duplicated");
  CHECK(ses_undo_label(d.ses) != NULL);
  size_t things = desk_things(&d);
  press(&d, "deleted");
  CHECK_INT(desk_things(&d), things - 1);
  desk_close(&d);
}

TEST(what_is_off_says_so_and_how_to_switch_it_on) {
  desk d;
  if (!desk_open(&d, "off-page", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  desk_select(&d, "Coins");
  press(&d, "switched off");
  CHECK(desk_row(&d, "Coins").off);
  says(&d, "A group. It is off, so the game doesn't have it. Switch it on.");
  desk_select(&d, "Path coin");
  says(&d, "A sprite with the script Coin. It is off because Coins is off, so the game doesn't have it. "
           "Switch Coins on.");
  press(&d, "Switch Coins on");
  CHECK(!desk_row(&d, "Coins").off);
  CHECK_STR(desk_chosen(&d), "Path coin");
  says(&d, "A sprite with the script Coin.");
  desk_select(&d, "Coins");
  press(&d, "switched off");
  press(&d, "Switch it on");
  CHECK(!desk_row(&d, "Coins").off);
  says(&d, "A group.");
  desk_close(&d);
}

TEST(a_link_makes_its_line_no_higher_and_two_scripts_are_both_named) {
  desk d;
  if (!desk_open(&d, "lines-of-a-page", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  desk_select(&d, "Coins");
  spfx_rect plain, linked;
  CHECK(desk_find(&d, "top/what", &plain));
  desk_do(&d, LOOK_DO_SWITCH); // The sentence and its link fit the same one line.
  desk_frames(&d, 4);
  CHECK(desk_has(&d, "top/what/switch"));
  if (desk_find(&d, "top/what", &linked)) CHECK_NEAR(linked.h, plain.h, 0.5);
  desk_select(&d, "Gate");
  CHECK(desk_shows(&d, "A group with the scripts Solid and Gate."));
  desk_close(&d);
}

// The sentences come from the scripts, which say them of one thing: "Turns through 8 pictures a second."
TEST(of_several_things_it_speaks_of_each_of_them) {
  desk d;
  if (!desk_open(&d, "them", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  pages_choose_two(&d, "Ledge coin", "Path coin");
  says(&d, "2 things");
  says(&d, "Where each is");
  CHECK(desk_has(&d, "page/Stands") && !desk_has(&d, "page/Stand"));
  says(&d, "What each does");
  CHECK(desk_has(&d, "page/Turns"));
  says(&d, "How each looks");
  says(&d, "What you can do with them");
  CHECK(!desk_shows(&d, "What is in it"));
  CHECK(!desk_shows(&d, "What you can do with it"));
  desk_close(&d);
}

TEST(while_the_game_runs_the_pages_say_to_stop_first) {
  desk d;
  if (!desk_open(&d, "running", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  desk_select(&d, "Fox");
  says(&d, "A sprite with the script Fox.");
  desk_play(&d);
  says(&d, "The game is running. What you change is only tried.");
  CHECK(!desk_shows(&d, "A sprite with the script Fox."));
  says(&d, "Stop the game to change more than these values. Stop");
  CHECK(!desk_has(&d, "add part"));
  CHECK(!desk_has(&d, "Add something"));
  pages_choose_nothing(&d);
  says(&d, "What you can do here");
  says(&d, "Stop the game to change more than these values. Stop");
  CHECK(!desk_has(&d, "keys/Add something"));
  press(&d, "stop");
  desk_until(&d, SES_EDITING);
  CHECK(!desk_shows(&d, "Stop the game to change more than these values. Stop"));
  CHECK(!desk_shows(&d, "The game is running."));
  desk_close(&d);
}

#define HERE        "Show the grid, let things snap to steps, or look at it in depth."
#define AFTER_PASTE "Add something, paste what you copied, find a thing, or see everything at once. "

TEST(the_scene_has_a_page_of_its_own) {
  desk d;
  if (!desk_open(&d, "scene-page", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  says(&d, "Choose something in the scene, or in the list below it, to read about it here. Start with Fox.");
  says(&d, "Add something, find a thing, or see everything at once. " HERE);
  CHECK(!desk_has(&d, "unsaved/paragraph"));
  press(&d, "Start with Fox");
  CHECK_STR(desk_chosen(&d), "Fox");
  size_t saved = desk_things(&d);
  desk_do(&d, LOOK_DO_COPY);
  desk_do(&d, LOOK_DO_DUPLICATE);
  pages_choose_nothing(&d);
  says(&d, AFTER_PASTE HERE);
  says(&d, "It has changes that aren't saved. Save them, or go back to the saved version.");
  press(&d, "go back to the saved version");
  CHECK_INT(desk_things(&d), saved);
  CHECK(!desk_has(&d, "unsaved/paragraph"));
  press(&d, "Show the grid");
  press(&d, "snap to steps");
  says(&d, AFTER_PASTE "Hide the grid, let things move freely, or look at it in depth.");
  press(&d, "Hide the grid");
  press(&d, "move freely");
  press(&d, "in depth");
  says(&d, AFTER_PASTE "Show the grid, let things snap to steps, or look at it flat.");
  press(&d, "flat");
  press(&d, "everything");
  CHECK(d.look->chosen_count > 1);
  desk_close(&d);
}

TEST(a_change_is_saved_from_the_page) {
  desk d;
  if (!desk_open(&d, "saved", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  desk_select(&d, "Fox");
  desk_do(&d, LOOK_DO_DUPLICATE);
  pages_choose_nothing(&d);
  press(&d, "Save");
  CHECK(!ses_unsaved(d.ses));
  CHECK(!desk_has(&d, "unsaved/paragraph"));
  desk_close(&d);
}

TEST(an_empty_scene_offers_what_an_empty_scene_can) {
  desk d;
  if (!desk_open(&d, "empty-page", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  desk_do(&d, LOOK_DO_ALL);
  desk_do(&d, LOOK_DO_DELETE);
  desk_frames(&d, 15);
  CHECK_INT(desk_things(&d), 0);
  says(&d, "An empty scene of Lantern Hollow.");
  says(&d, "Add something or find a thing. " HERE);
  CHECK(!desk_shows(&d, "What has a script"));
  CHECK(!desk_has(&d, "how/paragraph"));
  desk_close(&d);
}

static bool add_scene(desk *d, int number) {
  char file[1000], text[300];
  snprintf(file, sizeof(file), "%s/scenes/room%02d.scene.toml", d->root, number);
  snprintf(text, sizeof(text),
           "spfx = \"scene 1\"\nid = \"%dd0s5p8q3t%02d\"\n\n[entity.1a2s3d4f5g6h] # Bat\nname = \"Bat\"\n",
           number % 9 + 1, number);
  return SDL_SaveFile(file, text, strlen(text));
}

TEST(the_other_scenes_are_links_and_no_more_than_twelve) {
  desk d;
  if (!desk_open(&d, "rooms", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  CHECK(!desk_shows(&d, "The other scenes")); // There is none.
  CHECK(add_scene(&d, 10));
  CHECK(add_scene(&d, 11));
  if (!desk_open_again(&d)) return;
  CHECK(desk_has(&d, "others/room10")); // With few of them, each is one press away.
  CHECK(!desk_has(&d, "others/more"));
  press(&d, "others/room11");
  desk_settle(&d);
  says(&d, "room11");
  CHECK(desk_has(&d, "others/dusk"));
  press(&d, "others/dusk");
  desk_settle(&d);
  for (int i = 2; i < 14; i++) CHECK(add_scene(&d, 10 + i));
  if (!desk_open_again(&d)) return;
  says(&d, "The other scenes");
  CHECK(desk_has(&d, "others/room10"));
  CHECK(desk_has(&d, "others/room21"));
  CHECK(!desk_has(&d, "others/room22"));
  CHECK(desk_has(&d, "others/2 more"));
  press(&d, "others/2 more"); // With the pointer, every scene is one more press away.
  CHECK(desk_has(&d, "all scenes/room22"));
  CHECK(desk_has(&d, "all scenes/room23"));
  desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
  desk_frames(&d, 4);
  press(&d, "others/room10");
  desk_settle(&d);
  says(&d, "room10");
  desk_close(&d);
}

TEST(headings_say_what_a_thing_does_and_how_it_looks) {
  desk d;
  if (!desk_open(&d, "headings", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  desk_select(&d, "Fox");
  says(&d, "A sprite with the script Fox.");
  says(&d, "Where it is");
  says(&d, "What it does");
  says(&d, "How it looks");
  says(&d, "What is in it");
  CHECK(desk_has(&d, "Open fox.luau"));
  desk_select(&d, "Gate");
  says(&d, "A group with the scripts Solid and Gate.");
  says(&d, "What Solid does");
  says(&d, "What Gate does");
  CHECK(!desk_shows(&d, "What it does"));
  desk_select(&d, "Well");
  says(&d, "A model.");
  CHECK(!desk_shows(&d, "What it does"));
  desk_close(&d);
}

static void point_at_the_script(desk *d) {
  spfx_rect r;
  if (desk_find(d, "What it does", &r)) desk_move(d, r.x + 4, r.y + 4);
  desk_frames(d, 20);
}

static void point_at_the_look(desk *d) {
  spfx_rect r;
  if (desk_find(d, "How it looks", &r)) desk_move(d, r.x + 4, r.y + 4);
  desk_frames(d, 20);
}

// Between the mark in the margin and the sentence it belongs to.
static void point_on_the_way_to_the_mark(desk *d) {
  spfx_rect r;
  if (desk_find(d, "Reset Offset", &r)) desk_move(d, r.x + r.w + 6, r.y + r.h / 2);
  desk_frames(d, 20);
}

TEST(the_tools_of_a_part_show_only_when_it_is_pointed_at) {
  desk d;
  if (!desk_open(&d, "tools", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  desk_select(&d, "Fox");
  desk_move(&d, 100, 100);
  desk_frames(&d, 20);
  spfx_rect heading, after, dots, mark;
  if (desk_find(&d, "What it does", &heading) && desk_find(&d, "ways/What can be done with Fox", &dots)) {
    CHECK(desk_changed_by(&d, dots, point_at_the_script) > 0.02f);
    // Pointing at a part brings its tools and paints nothing: it is a page, not a button.
    desk_move(&d, 100, 100);
    desk_frames(&d, 20);
    spfx_rect blank = {dots.x - 60, dots.y + 40, 60, 200};
    CHECK(desk_changed_by(&d, blank, point_at_the_script) < 0.02f);
    CHECK(desk_find(&d, "What it does", &after));
    CHECK_NEAR(after.x, heading.x, 0.01);
    CHECK_NEAR(after.y, heading.y, 0.01);
  }
  // The mark of a value that was set by hand, in the margin of the page.
  desk_move(&d, 1000, 500);
  for (int i = 0; i < 10; i++) desk_wheel(&d, 0, -3);
  desk_move(&d, 100, 100);
  desk_frames(&d, 30);
  if (desk_find(&d, "Reset Offset", &mark) && desk_find(&d, "How it looks", &heading)) {
    CHECK(mark.x + mark.w <= heading.x - 8); // Clear of the words.
    CHECK(desk_changed_by(&d, mark, point_on_the_way_to_the_mark) > 0.02f);
    desk_move(&d, 100, 100);
    desk_frames(&d, 30);
    CHECK(desk_changed_by(&d, mark, point_at_the_look) > 0.02f);
    desk_click(&d, mark.x + mark.w / 2, mark.y + mark.h / 2);
    desk_frames(&d, 10);
    CHECK(ses_undo_label(d.ses) != NULL);
    CHECK(!desk_has(&d, "Reset Offset"));
  }
  desk_close(&d);
}

TEST(a_tried_value_is_said_behind_its_sentence_once_it_is_let_go) {
  desk d;
  if (!desk_open(&d, "tried-page", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  desk_select(&d, "Fox");
  desk_play(&d);
  spfx_rect r;
  if (desk_find(&d, JUMP "/Jump height", &r)) {
    desk_move(&d, r.x + r.w / 2, r.y + r.h / 2);
    desk_down(&d);
    desk_move(&d, r.x + r.w / 2 + 40, r.y + r.h / 2);
    desk_frames(&d, 4);
    CHECK(!desk_has(&d, "other")); // Nothing moves under the hand.
    desk_up(&d);
    desk_frames(&d, 6);
    says(&d, "2.5 m."); // What it was.
  }
  desk_stop(&d);
  desk_frames(&d, 10);
  CHECK(!desk_has(&d, "controls/Keep")); // Its sentence has the ways out, so they are said once.
  CHECK(!desk_has(&d, "controls/Discard"));
  pages_choose_nothing(&d);
  CHECK(desk_has(&d, "controls/Keep")); // The page is about something else now.
  CHECK(desk_has(&d, "controls/Discard"));
  desk_select(&d, "Fox");
  double tried = desk_number(&d, JUMP);
  CHECK_NEAR(tried, 2.5, 1e-6); // The scene has what it had.
  CHECK(desk_has(&d, "other"));
  press(&d, "Jump height/Discard");
  CHECK(!desk_has(&d, "other"));
  CHECK(!desk_shows(&d, "1 value tried"));
  CHECK_NEAR(desk_number(&d, JUMP), 2.5, 1e-6);
  desk_close(&d);
}

// Sets a place or a turn of what is chosen, as a tool would.
static void set_vector(desk *d, const char *key, spfx_vec3 value) {
  for (size_t i = 0; i < d->look->prop_count; i++)
    if (!strcmp(d->look->props[i].p.key, key)) {
      CHECK(ses_property_set(d->ses, &d->look->props[i].p, &value, SES_EDIT_DONE));
      return;
    }
  test_fail(__FILE__, __LINE__, "nothing chosen has %s", key);
}

TEST(a_tried_place_is_said_with_the_numbers_of_its_sentence) {
  desk d;
  if (!desk_open(&d, "tried-place", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  desk_select(&d, "Fox");
  desk_play(&d);
  set_vector(&d, "transform.position", (spfx_vec3){-12.25f, 1.75f, 0});
  set_vector(&d, "transform.rotation", (spfx_vec3){0, 0, 12.5f});
  desk_stop(&d);
  desk_settle(&d);
  says(&d, "-12.25, 1.75 m."); // The sentence before it has no depth, so this has none.
  says(&d, "12.5 deg.");
  ses_view_set_mode(d.ses, SES_VIEW_3D);
  spfx_ui_invalidate(d.look->ui, d.look->screen);
  desk_frames(&d, 10);
  says(&d, "-12.25, 1.75, 0 m.");
  says(&d, "0, 0, 12.5 deg.");
  desk_close(&d);
}

// Gives the scene this many more things that each have something wrong with them.
static void add_wrong_things(desk *d, int count) {
  char path[1000];
  snprintf(path, sizeof(path), "%s/scenes/dusk.scene.toml", d->root);
  size_t size = 0;
  char *file = SDL_LoadFile(path, &size);
  CHECK(file != NULL);
  if (!file) return;
  size_t room = size + 200 * (size_t)count + 1;
  char *more = SDL_malloc(room);
  size_t at = (size_t)snprintf(more, room, "%s", file);
  for (int i = 0; i < count; i++)
    at += (size_t)snprintf(more + at, room - at,
                           "\n[entity.3w5r7t9y1v%02d] # Odd %d\nname = \"Odd %d\"\n"
                           "transform.position = [0.0, 0.0, 0.0]\nsprite.colour = \"#ffffff\"\n",
                           i + 10, i, i);
  CHECK(SDL_SaveFile(path, more, at));
  SDL_free(more);
  SDL_free(file);
}

TEST(the_scene_s_page_says_what_is_wrong_and_leads_there) {
  desk d;
  if (!desk_open(&d, "wrong", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  says(&d, "What is wrong");
  CHECK(desk_has(&d, "wrong/trouble/go"));
  CHECK(!desk_has(&d, "trouble/hint")); // The card is for the page of the thing itself.
  CHECK(!desk_has(&d, "wrong/more"));
  press(&d, "wrong/trouble/go");
  CHECK_STR(desk_chosen(&d), "Signpost");
  CHECK(desk_has(&d, "trouble"));
  CHECK(!desk_shows(&d, "What is wrong"));
  pages_choose_nothing(&d);
  press(&d, "wrong/trouble/fix");
  CHECK(!desk_shows(&d, "What is wrong")); // Nothing is, any more.
  CHECK(!desk_has(&d, "wrong/trouble/fix"));
  desk_close(&d);
}

TEST(of_many_problems_five_are_lines_and_the_rest_is_gone_to) {
  desk d;
  if (!desk_open(&d, "many-wrong", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  add_wrong_things(&d, 7);
  if (!desk_open_again(&d)) return;
  CHECK_INT(d.look->trouble_count, 8);
  CHECK(desk_has(&d, "wrong/3 more"));
  press(&d, "wrong/3 more");
  CHECK_INT(ses_selection(d.ses, NULL, 0), 1); // To the next one.
  CHECK(desk_has(&d, "trouble"));
  desk_close(&d);
}

// One wrong line in each of the sample's five scripts, which with the signpost makes six problems, and five
// of them about a file.
static void break_scripts(desk *d) {
  static const char *const scripts[] = {"camera", "fox", "lantern", "parallax", "solid"};
  for (size_t i = 0; i < LOOK_COUNT(scripts); i++) {
    char path[1000];
    snprintf(path, sizeof(path), "%s/scripts/%s.luau", d->root, scripts[i]);
    size_t size = 0;
    char *file = SDL_LoadFile(path, &size);
    CHECK(file != NULL);
    if (!file) continue;
    char *more = SDL_malloc(size + 40);
    size_t length = (size_t)snprintf(more, size + 40, "%s\nlocal broken = = 1\n", file);
    CHECK(SDL_SaveFile(path, more, length));
    SDL_free(more);
    SDL_free(file);
  }
}

static const ses_problem *open_problem(const desk *d) {
  for (size_t i = 0; i < d->look->problem_count; i++)
    if (d->look->problems[i].key == d->look->problem_open) return &d->look->problems[i];
  return NULL;
}

TEST(a_problem_about_a_file_can_be_read_however_far_down_the_list_it_is) {
  desk d;
  if (!desk_open(&d, "wrong-files", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  break_scripts(&d);
  if (!desk_open_again(&d)) return;
  CHECK_INT(d.look->trouble_count, 6);
  CHECK(desk_has(&d, "wrong/1 more"));
  press(&d, "wrong/1 more");
  int files = 0;
  for (int i = 0; i < 12; i++) {
    const ses_problem *p = open_problem(&d);
    CHECK(p != NULL);
    // One about a thing is read on that thing's page; one about a file has only the scene's.
    if (p && !d.look->chosen_count) {
      files++;
      // All of them say the same words, so it is the link to its file and line that tells them apart.
      char link[200];
      snprintf(link, sizeof(link), "Open %s", p->where);
      CHECK(p->goes && desk_shows(&d, link));
      snprintf(link, sizeof(link), "wrong/problem/Open %s", p->where);
      CHECK(desk_has(&d, link));           // That one is said in full, and none of the others.
      CHECK(desk_has(&d, "wrong/1 more")); // Five lines and the count, as before.
    } else if (p) {
      pages_choose_nothing(&d);
    }
    desk_do(&d, LOOK_DO_PROBLEM);
    desk_frames(&d, 10);
  }
  CHECK(files >= 10); // All five of them were gone to, twice.
  desk_close(&d);
}

// It stands at the top of the page of its thing, which may be scrolled down and doesn't change.
TEST(going_to_a_problem_brings_it_into_view_on_the_page_that_is_open) {
  desk d;
  if (!desk_open_sized(&d, "wrong-up", LOOK_PAGES, 890, 700)) return;
  desk_select(&d, "Signpost");
  spfx_rect trouble = {0}, page = {0};
  CHECK(desk_find(&d, "page", &page));
  desk_move(&d, 300, page.y + 60);
  for (int i = 0; i < 10; i++) desk_wheel(&d, 0, -3);
  desk_frames(&d, 20);
  CHECK(desk_find(&d, "page/trouble", &trouble) && trouble.y + trouble.h < page.y + 1);
  desk_do(&d, LOOK_DO_PROBLEM);
  desk_frames(&d, 20);
  CHECK(desk_find(&d, "page/trouble", &trouble));
  CHECK(trouble.y >= page.y && trouble.y + trouble.h <= page.y + page.h);
  // Only when it is gone to: the page can be scrolled away from it again.
  for (int i = 0; i < 10; i++) desk_wheel(&d, 0, -3);
  desk_frames(&d, 20);
  if (desk_find(&d, "page/trouble", &trouble)) CHECK(trouble.y + trouble.h < page.y + 1);
  desk_close(&d);
}

// So low a page that what is wrong lies below the end of the scene's page.
TEST(going_to_a_problem_about_a_file_brings_it_into_view) {
  desk d;
  if (!desk_open_sized(&d, "wrong-down", LOOK_PAGES, 890, 700)) return;
  break_scripts(&d);
  if (!desk_open_again(&d)) return;
  spfx_rect full = {0}, page = {0};
  CHECK(desk_find(&d, "page", &page));
  for (int i = 0; i < 4; i++) {
    desk_do(&d, LOOK_DO_PROBLEM);
    desk_frames(&d, 20);
    if (!i) CHECK_STR(desk_chosen(&d), "Signpost");
    if (!i) continue;
    CHECK(!d.look->chosen_count);
    CHECK(desk_find(&d, "wrong/problem", &full));
    CHECK(full.h > 0 && full.y >= page.y && full.y + full.h <= page.y + page.h);
  }
  desk_close(&d);
}

// It says more than the lines around it, so it must not be smaller than they are.
TEST(the_problem_that_was_gone_to_is_as_large_as_the_others) {
  desk d;
  if (!desk_open(&d, "wrong-size", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  break_scripts(&d);
  if (!desk_open_again(&d)) return;
  for (int i = 0; i < 2; i++) {
    desk_do(&d, LOOK_DO_PROBLEM);
    desk_frames(&d, 20);
  }
  spfx_rect sign = {0}, what = {0};
  CHECK(desk_find(&d, "wrong/problem/sign", &sign) && desk_find(&d, "wrong/problem/what", &what));
  float line = LOOK_PAGE_LINE * look_prose_size(d.look);
  CHECK_NEAR(what.h, line, 1);
  CHECK_NEAR(sign.y + sign.h / 2, what.y + line / 2, 0.6);
  desk_picture(&d, "wrong-size");
  desk_close(&d);
}

// The sign belongs to the first line of its words, and problems are as far apart whatever they take.
TEST(problems_stand_one_below_the_other_like_lines) {
  desk d;
  if (!desk_open(&d, "wrong-lines", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  break_scripts(&d);
  if (!desk_open_again(&d)) return;
  spfx_rect sign = {0}, word = {0}, second = {0}, third = {0};
  CHECK(desk_find(&d, "wrong/trouble/sign", &sign));
  CHECK(desk_find(&d, "wrong/trouble/word", &word));
  CHECK_NEAR(sign.y + sign.h / 2, word.y + word.h / 2, 0.6);
  CHECK(desk_find(&d, "wrong/trouble#1", &second));
  CHECK(desk_find(&d, "wrong/trouble#2", &third));
  CHECK_NEAR(third.y - second.y, 29, 0.6); // A line of 21, and 8 between them.
  desk_close(&d);
}

// A thing with a script whose values are words and a thing, said in sentences and as a label.
static void add_a_note(desk *d) {
  char path[1000];
  snprintf(path, sizeof(path), "%s/scripts/note.luau", d->root);
  static const char script[] = "-- spfx:id 5q6r7s8t9v0w\n"
                               "--!strict\n"
                               "local fields = spfx.fields({\n"
                               "    -- Is called {} by everyone.\n"
                               "    called = spfx.text(\"Rex\", 200),\n"
                               "    -- Follows {} wherever it goes.\n"
                               "    follows = spfx.entity(),\n"
                               "    -- Minds {}, whoever comes.\n"
                               "    minds = spfx.entity(),\n"
                               "    nickname = spfx.text(\"\", 40),\n"
                               "})\n"
                               "return { fields = fields }\n";
  CHECK(SDL_SaveFile(path, script, strlen(script)));
  snprintf(path, sizeof(path), "%s/scenes/dusk.scene.toml", d->root);
  size_t size = 0;
  char *file = SDL_LoadFile(path, &size);
  CHECK(file != NULL);
  if (!file) return;
  char *more = SDL_malloc(size + 300);
  size_t length = (size_t)snprintf(more, size + 300,
                                   "%s\n[entity.9a8b7c6d5e4f] # Note\nname = \"Note\"\n"
                                   "script.note.source = \"@5q6r7s8t9v0w scripts/note.luau\"\n",
                                   file);
  CHECK(SDL_SaveFile(path, more, length));
  SDL_free(more);
  SDL_free(file);
}

static spfx_rect box_of(desk *d, const char *path) {
  spfx_rect r = {0};
  desk_find(d, path, &r);
  return r;
}

static bool on_one_line(spfx_rect a, spfx_rect b) {
  return a.y < b.y + b.h / 2 && b.y < a.y + a.h / 2;
}

TEST(a_text_and_a_reference_stand_in_their_sentence) {
  desk d;
  if (!desk_open(&d, "note", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  add_a_note(&d);
  if (!desk_open_again(&d)) return;
  desk_select(&d, "Note");
  spfx_rect called = box_of(&d, "script.note.called/Called"), is = box_of(&d, "script.note.called/called"),
            by = box_of(&d, "script.note.called/by");
  CHECK(on_one_line(called, is));
  CHECK(on_one_line(called, by));
  CHECK_NEAR(by.x - called.x - called.w, 5, 0.5); // As far apart as words are.
  CHECK(called.w >= 40 && called.w < 100);        // As wide as what it says.
  spfx_rect follows = box_of(&d, "script.note.follows/nothing"),
            word = box_of(&d, "script.note.follows/Follows"),
            where = box_of(&d, "script.note.follows/wherever");
  CHECK(on_one_line(follows, word));
  CHECK(on_one_line(follows, where));
  CHECK_NEAR(follows.h, word.h, 0.5);                  // In the text's size,
  CHECK_NEAR(where.x - follows.x - follows.w, 5, 0.5); // as far from the next word as words are,
  CHECK(follows.w < where.w); // and with no room of its own: "nothing" is shorter than "wherever".
  // Without a sentence it stands beside its label, also while it is empty.
  spfx_rect label = box_of(&d, "script.note.nickname/label"),
            nickname = box_of(&d, "script.note.nickname/Nickname");
  CHECK(on_one_line(label, nickname));
  CHECK(nickname.x >= label.x + label.w);
  CHECK(nickname.w >= 40 && nickname.w < 100);

  // A long one stops growing where a value does on a page, and the sentence goes on around it.
  desk_click(&d, called.x + called.w / 2, called.y + called.h / 2);
  desk_key(&d, SPFX_UI_MOD_PRIMARY, 'a');
  desk_type(&d, "Bartholomew the very long named keeper of the lantern at the far end of the hollow");
  desk_key(&d, 0, SPFX_UI_KEY_ENTER);
  desk_frames(&d, 10);
  spfx_rect line = box_of(&d, "script.note.called");
  called = box_of(&d, "script.note.called/Called");
  CHECK_NEAR(called.w, 280, 0.5);
  CHECK(called.x + called.w <= line.x + line.w + 0.5f);
  CHECK(desk_picture(&d, "pages-sentences") > 20);
  desk_close(&d);
}

static float middle_of(desk *d, const char *path) {
  spfx_rect r = {0};
  CHECK(desk_find(d, path, &r));
  return r.y + r.h / 2;
}

// A field is higher than a word. Where that made its line higher, a sentence that goes on in a second line
// stood closer to the next sentence than two sentences do to each other.
TEST(lines_of_a_page_are_as_far_apart_with_and_without_a_field) {
  static const struct {
    const char *from, *to;
    bool goes_on; // The same sentence, in its next line.
  } lines[] = {{"lag/Lags", "look_ahead/Looks", false},     {"look_ahead/Looks", "leftmost/Stops", false},
               {"leftmost/Stops", "leftmost/away", true}, // Only the first line has a field.
               {"leftmost/away", "rightmost/Stops", false}, {"rightmost/Stops", "rightmost/away", true},
               {"rightmost/away", "reach/Never", false},                   // Neither has one.
               {"reach/Never", "reach/middle", true}};                     // Only the second one has.
  static const char *const values[] = {"image", "size", "layer", "unlit"}; // The last is a box to tick.
  desk d;
  if (!desk_open_sized(&d, "lines", LOOK_PAGES, 900, 700)) return;
  desk_select(&d, "Camera");
  for (size_t i = 0; i < LOOK_COUNT(lines); i++) {
    char from[64], to[64];
    snprintf(from, sizeof(from), "script.camera.%s", lines[i].from);
    snprintf(to, sizeof(to), "script.camera.%s", lines[i].to);
    float apart = middle_of(&d, to) - middle_of(&d, from), wanted = lines[i].goes_on ? 30 : 37;
    if (fabsf(apart - wanted) > 0.1f)
      test_fail(__FILE__, __LINE__, "%s is %.1f below %s, not %.0f", lines[i].to, (double)apart,
                lines[i].from, (double)wanted);
  }
  desk_select(&d, "Sky");
  for (size_t i = 0; i < LOOK_COUNT(values); i++) {
    char path[32];
    snprintf(path, sizeof(path), "sprite.%s", values[i]);
    CHECK_NEAR(box_of(&d, path).h, 25, 0.01);
  }
  // Eight sentences are what a person who tunes the jump sees without scrolling.
  desk_select(&d, "Fox");
  spfx_rect eighth = {0};
  CHECK(desk_find(&d, "script.fox.coyote_time", &eighth));
  CHECK(eighth.y + eighth.h <= 700);
  desk_close(&d);
}

// With high contrast a value has an edge, which a comma or a full stop would touch.
TEST(punctuation_stands_clear_of_the_edge_of_a_value) {
  desk d;
  if (!desk_open_sized(&d, "edge", LOOK_PAGES, 900, 700)) return;
  desk_select(&d, "Camera");
  for (int contrast = 0; contrast < 2; contrast++) {
    app_prefs_take(d.app, &(app_prefs){.high_contrast = contrast});
    desk_frames(&d, 4);
    spfx_rect x = {0}, comma = {0}, lens = {0}, stop = {0};
    CHECK(desk_find(&d, "transform.position/Position X", &x));
    CHECK(desk_find(&d, "transform.position/comma", &comma));
    CHECK_NEAR(comma.x - (x.x + x.w), contrast ? 2 : 0, 0.01);
    CHECK(desk_find(&d, "camera.projection/Projection", &lens));
    CHECK(desk_find(&d, "camera.projection/.", &stop));
    CHECK_NEAR(stop.x - (lens.x + lens.w), contrast ? 2 : 0, 0.01);
  }
  add_a_note(&d); // What can't be changed is one of the words, and has no edge.
  if (!desk_open_again(&d)) return;
  app_prefs_take(d.app, &(app_prefs){.high_contrast = true});
  desk_select(&d, "Note");
  spfx_rect nobody = box_of(&d, "script.note.minds/nothing");
  CHECK_NEAR(box_of(&d, "script.note.minds/,").x - nobody.x - nobody.w, 0, 0.01);
  desk_close(&d);
}

TEST(of_very_many_parts_the_first_24_are_named) {
  desk d;
  if (!desk_open(&d, "many-parts", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  // The sample's ground has 15 pieces; the copies stand behind the first.
  for (int i = 0; i < 11; i++) {
    ses_select_item(d.ses, desk_item(&d, "Grass 1"), SES_SELECT_ONLY);
    CHECK(ses_duplicate_selection(d.ses));
  }
  desk_select(&d, "Ground");
  CHECK(desk_has(&d, "inside/Grass 1"));
  CHECK(desk_has(&d, "inside/2 more"));
  CHECK(!desk_has(&d, "inside/Grass 15")); // One of the two that are not named.
  press(&d, "inside/2 more");
  CHECK(!desk_has(&d, "inside/2 more"));
  CHECK(desk_has(&d, "inside/Grass 15"));
  desk_close(&d);
}

// How much of the page still changes after it has been built twice.
static void settle(desk *d) {
  desk_frames(d, 20);
}

static void scroll_the_page(desk *d) {
  desk_move(d, 1000, 300);
  for (int i = 0; i < 10; i++) desk_wheel(d, 0, -3);
  desk_frames(d, 10);
}

static void choose_without_waiting(desk *d, const char *name) {
  ses_select_item(d->ses, desk_item(d, name), SES_SELECT_ONLY);
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_frames(d, 2);
}

TEST(another_thing_s_page_comes_in_and_starts_at_its_top) {
  desk d;
  // So low that both pages are longer than the window: a short one is at its top whatever is done.
  if (!desk_open_sized(&d, "coming", LOOK_PAGES, 1440, 500)) return;
  desk_select(&d, "Fox");
  spfx_rect top = {0}, now = {0};
  CHECK(desk_find(&d, "title", &top));
  scroll_the_page(&d);
  CHECK(desk_find(&d, "title", &now) && now.y < top.y - 100);
  choose_without_waiting(&d, "Well");
  CHECK(desk_changed_by(&d, (spfx_rect){840, 40, 520, 400}, settle) > 0.01f); // It was still coming in,
  if (desk_find(&d, "title", &now)) CHECK_NEAR(now.y, top.y, 0.5);            // at its top.
  scroll_the_page(&d);
  CHECK(desk_find(&d, "title", &now) && now.y < top.y - 40); // It can be scrolled, too.
  choose_without_waiting(&d, "Fox");                         // Back to one that was left further down.
  desk_frames(&d, 20);
  if (desk_find(&d, "title", &now)) CHECK_NEAR(now.y, top.y, 0.5);
  desk_close(&d);
}

TEST(the_rest_of_the_values_open_below) {
  desk d;
  if (!desk_open(&d, "rest", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  desk_select(&d, "Well");
  spfx_rect half, full, below, lower;
  CHECK(desk_find(&d, "actions", &below));
  CHECK(desk_press(&d, "Everything else"));
  desk_frames(&d, 1);
  CHECK(desk_find(&d, "else/opening", &half));
  desk_frames(&d, 30);
  CHECK(desk_find(&d, "else/opening", &full));
  CHECK(half.h < full.h);
  if (desk_find(&d, "actions", &lower)) CHECK_NEAR(lower.y - below.y, full.h, 8);
  press(&d, "Hide everything else");
  CHECK(!desk_has(&d, "else/opening"));
  app_prefs_take(d.app, &(app_prefs){.reduced_motion = true});
  desk_frames(&d, 4);
  CHECK(desk_press(&d, "Everything else"));
  desk_frames(&d, 2);
  if (desk_find(&d, "else/opening", &half)) CHECK_NEAR(half.h, full.h, 0.5);
  desk_close(&d);
}

TEST(a_thing_that_goes_while_its_page_shows_leaves_the_scene_s_page) {
  desk d;
  if (!desk_open(&d, "gone", LOOK_PAGES, LOOK_LIGHT, 1)) return;
  desk_select(&d, "Well");
  ses_delete_selection(d.ses);
  spfx_ui_invalidate(d.look->ui, d.look->screen);
  desk_frames(&d, 20);
  says(&d, "What you can do here");
  CHECK(!desk_shows(&d, "What you can do with it"));
  desk_close(&d);
}
