// The one list of what a person can do: it is the one in docs/design/actions.md, everything in it works in
// all three arrangements, and what can't be done says why.
#include "editor/support.h"

#include <SDL3/SDL.h>
#include <stdlib.h>

#define DOCUMENT "docs/design/actions.md"

// ---- The document ----

typedef struct written { // A line of its tables.
  char id[32], words[96], keys[64], why[160];
  bool playing;
} written;

static void cell(const char **at, char *out, size_t room) {
  while (**at == '|' || **at == ' ') (*at)++;
  size_t length = strcspn(*at, "|");
  while (length && (*at)[length - 1] == ' ') length--;
  snprintf(out, room, "%.*s", (int)length, *at);
  *at += strcspn(*at, "|");
}

static void empty_cell(const char **at, char *out, size_t room) { // Which `cell` would skip.
  if (**at == '|') (*at)++;
  while (**at == ' ') (*at)++;
  if (**at == '|') {
    out[0] = 0;
    return;
  }
  cell(at, out, room);
}

static int read_document(written *out, int most) {
  char *text = SDL_LoadFile(DOCUMENT, NULL);
  CHECK(text != NULL);
  int count = 0;
  for (char *line = text; line && count < most;) {
    char *end = strchr(line, '\n');
    if (end) *end = 0;
    if (!strncmp(line, "| `", 3)) {
      written *w = &out[count++];
      char mac[64], elsewhere[64];
      snprintf(w->id, sizeof(w->id), "%.*s", (int)strcspn(line + 3, "`"), line + 3);
      const char *at = strchr(line + 3, '`') + 1;
      w->playing = strstr(line, "▶") != NULL;
      at += strcspn(at, "|");
      empty_cell(&at, w->words, sizeof(w->words));
      empty_cell(&at, mac, sizeof(mac));
      empty_cell(&at, elsewhere, sizeof(elsewhere));
      empty_cell(&at, w->why, sizeof(w->why));
#ifdef __APPLE__
      snprintf(w->keys, sizeof(w->keys), "%s", mac);
#else
      snprintf(w->keys, sizeof(w->keys), "%s", strcmp(elsewhere, "the same") ? elsewhere : mac);
#endif
    }
    line = end ? end + 1 : NULL;
  }
  SDL_free(text);
  return count;
}

static void key_name(uint32_t key, char out[16]) {
  static const struct {
    uint32_t key;
    const char *mac, *elsewhere;
  } names[] = {{SPFX_UI_KEY_UP, "↑", "Up"},
               {SPFX_UI_KEY_DOWN, "↓", "Down"},
               {SPFX_UI_KEY_LEFT, "←", "Left"},
               {SPFX_UI_KEY_RIGHT, "→", "Right"},
               {SPFX_UI_KEY_BACKSPACE, "⌫", "Backspace"},
               {SPFX_UI_KEY_DELETE, "⌦", "Delete"},
               {SPFX_UI_KEY_ESCAPE, "Esc", "Esc"},
               {SPFX_UI_KEY_ENTER, "↩", "Enter"},
               {SPFX_UI_KEY_MENU, "Menu", "Menu"},
               {SPFX_UI_KEY_F2, "F2", "F2"},
               {SPFX_UI_KEY_F6, "F6", "F6"},
               {SPFX_UI_KEY_F7, "F7", "F7"},
               {SPFX_UI_KEY_F8, "F8", "F8"},
               {SPFX_UI_KEY_F10, "F10", "F10"}};
  snprintf(out, 16, "%c", (int)(key < 128 ? SDL_toupper((int)key) : '?'));
  for (size_t i = 0; i < LOOK_COUNT(names); i++)
#ifdef __APPLE__
    if (names[i].key == key) snprintf(out, 16, "%s", names[i].mac);
#else
    if (names[i].key == key) snprintf(out, 16, "%s", names[i].elsewhere);
#endif
}

// As this system writes it: ⇧⌘Z, or Ctrl+Shift+Z.
static void chord(look_key k, char out[48]) {
  char key[16];
  key_name(k.key, key);
#ifdef __APPLE__
  snprintf(out, 48, "%s%s%s%s%s", k.mods & SPFX_UI_MOD_CTRL ? "⌃" : "", k.mods & SPFX_UI_MOD_ALT ? "⌥" : "",
           k.mods & SPFX_UI_MOD_SHIFT ? "⇧" : "", k.mods & SPFX_UI_MOD_PRIMARY ? "⌘" : "", key);
#else
  snprintf(out, 48, "%s%s%s%s", k.mods & (SPFX_UI_MOD_PRIMARY | SPFX_UI_MOD_CTRL) ? "Ctrl+" : "",
           k.mods & SPFX_UI_MOD_ALT ? "Alt+" : "", k.mods & SPFX_UI_MOD_SHIFT ? "Shift+" : "", key);
#endif
}

TEST(the_list_is_the_one_in_the_document) {
  static written all[LOOK_DO_COUNT + 8];
  int count = read_document(all, LOOK_DO_COUNT + 8);
  CHECK_INT(count, LOOK_DO_COUNT - 1);
  for (int i = 0; i < count && i + 1 < LOOK_DO_COUNT; i++) {
    const look_action *a = look_action_of((look_do)(i + 1));
    const written *w = &all[i];
    CHECK_STR(a->id, w->id);
    if (a->playing != w->playing) test_fail(__FILE__, __LINE__, "%s: does it work while playing?", w->id);
    // A line that begins small describes words that come from the project.
    size_t first = strcspn(a->words, " ,");
    if (!SDL_islower(w->words[0]) && strncmp(a->words, w->words, first) != 0 && !strstr(w->words, a->words))
      test_fail(__FILE__, __LINE__, "%s: \"%s\" is written as \"%s\"", w->id, a->words, w->words);
    for (size_t k = 0; k < LOOK_COUNT(a->keys) && a->keys[k].key; k++) {
      char keys[48];
      chord(a->keys[k], keys);
      // The same key without what a keyboard needs to reach it.
      if (a->keys[k].key == '=') continue;
      if (!strstr(w->keys, keys))
        test_fail(__FILE__, __LINE__, "%s: %s is not in \"%s\"", w->id, keys, w->keys);
    }
    bool described = w->keys[0] && !SDL_strstr(w->keys, "arrows") && !SDL_strstr(w->keys, "click");
    if (described && !a->keys[0].key) test_fail(__FILE__, __LINE__, "%s has no key", w->id);
  }
}

// ---- Why not ----

// With nothing chosen, changed or copied, every key that can't do anything says why, in the words of the
// document, and leaves everything as it was.
TEST(a_key_that_can_do_nothing_says_why) {
  static written all[LOOK_DO_COUNT + 8];
  int count = read_document(all, LOOK_DO_COUNT + 8), refused = 0;
  desk d;
  if (!desk_open(&d, "refused", LOOK_CANVAS, LOOK_DARK, 1)) return;
  for (int what = 1; what < LOOK_DO_COUNT && what <= count; what++) {
    const char *why = NULL;
    look_key key = look_action_of((look_do)what)->keys[0];
    if (look_can(d.look, (look_do)what, &why)) {
      CHECK(why == NULL);
      continue;
    }
    CHECK(why && why[0]);
    // The four that change the order share their first reason with everything else.
    bool order = what >= LOOK_DO_UP && what <= LOOK_DO_OUT;
    if (!order && !strstr(all[what - 1].why, why))
      test_fail(__FILE__, __LINE__, "%s says \"%s\", but the document \"%s\"", all[what - 1].id, why,
                all[what - 1].why);
    if (!key.key || what == LOOK_DO_NOTHING) continue; // Escape is silent when there is nothing to leave.
    desk_do(&d, (look_do)what);
    CHECK(desk_has(&d, "scene/notice"));
    CHECK_STR(d.look->notice.text, why);
    refused++;
  }
  CHECK(refused >= 15);
  CHECK(ses_undo_label(d.ses) == NULL);
  desk_key(&d, 0, SPFX_UI_KEY_ESCAPE);
  desk_frames(&d, 20);
  CHECK(!desk_has(&d, "scene/notice")); // Escape takes the last one away.
  desk_do(&d, LOOK_DO_RENAME);
  desk_check_says(&d, "Choose something first."); // Or it leaves by itself.

  desk_play(&d);
  static const look_do editing[] = {LOOK_DO_RENAME, LOOK_DO_PASTE, LOOK_DO_ADD, LOOK_DO_UNDO, LOOK_DO_SCENES};
  for (size_t i = 0; i < LOOK_COUNT(editing); i++) {
    const char *why = NULL;
    CHECK(!look_can(d.look, editing[i], &why));
    CHECK_STR(why, "Stop the game first.");
    desk_do(&d, editing[i]); // The key is the game's, so nothing is said either.
    CHECK(!desk_has(&d, "scene/notice"));
  }
  desk_close(&d);
}

// ---- Everything, everywhere ----

static bool did[LOOK_DO_COUNT];

static void act(desk *d, look_do what) {
  const char *why = NULL;
  if (!look_can(d->look, what, &why))
    test_fail(__FILE__, __LINE__, "way %d: %s isn't possible: %s", look_get_way(d->look),
              look_action_of(what)->id, why);
  did[what] = true;
  if (what == LOOK_DO_NUDGE) // One of eight keys.
    desk_key(d, 0, SPFX_UI_KEY_RIGHT);
  else
    desk_do(d, what);
}

static void undo(desk *d) {
  ses_undo(d->ses);
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_frames(d, 3);
}

static void escape(desk *d) {
  desk_key(d, 0, SPFX_UI_KEY_ESCAPE);
  desk_frames(d, 3);
}

static void press_line(desk *d, const char *path) {
  CHECK(desk_press(d, path));
  desk_frames(d, 4);
}

static const char *in_list(look_way way, const char *name) {
  static char path[96];
  static const char *const lists[LOOK_WAYS] = {"outline/Outline", "Outline", "index"};
  snprintf(path, sizeof(path), "%s/%s", lists[way], name);
  return path;
}

static void choosing(desk *d, look_way way) {
  act(d, LOOK_DO_ALL);
  CHECK_INT(ses_selection(d->ses, NULL, 0), d->look->nodes[0].count);
  act(d, LOOK_DO_NOTHING);
  CHECK_INT(ses_selection(d->ses, NULL, 0), 0);

  act(d, LOOK_DO_LIST);
  if (way == LOOK_CANVAS)
    CHECK(d->look->outline_open);
  else
    CHECK(d->look->listed); // The keyboard is in it.
  did[LOOK_DO_CHOOSE] = true;
  press_line(d, in_list(way, "Hills"));
  CHECK_STR(desk_chosen(d), "Hills");
  if (way == LOOK_CANVAS) { // The keyboard is in the list, but the letters in the menus still work.
    act(d, LOOK_DO_LIST);
    CHECK(!d->look->outline_open);
  }

  spfx_ui_focus(d->look->ui, (spfx_ui_id){0});
  act(d, LOOK_DO_FIND);
  desk_type(d, "well");
  desk_key(d, 0, SPFX_UI_KEY_ENTER);
  desk_frames(d, 4);
  CHECK_STR(desk_chosen(d), "Well");
  CHECK(!d->look->filter[0] && !d->look->finding); // Found, so the list is whole again.
  spfx_ui_focus(d->look->ui, (spfx_ui_id){0});
  if (way == LOOK_CANVAS) escape(d);
  CHECK(!d->look->outline_open);
  desk_select(d, "Fox");
}

static void editing(desk *d) {
  act(d, LOOK_DO_RENAME);
  desk_type(d, "Vixen");
  desk_key(d, 0, SPFX_UI_KEY_ENTER);
  desk_frames(d, 3);
  CHECK_STR(desk_chosen(d), "Vixen");
  act(d, LOOK_DO_UNDO);
  CHECK_STR(desk_chosen(d), "Fox");
  act(d, LOOK_DO_REDO);
  CHECK_STR(desk_chosen(d), "Vixen");
  act(d, LOOK_DO_UNDO);

  size_t before = desk_things(d);
  act(d, LOOK_DO_COPY);
  CHECK_INT(desk_things(d), before);
  act(d, LOOK_DO_PASTE);
  size_t both = desk_things(d);
  CHECK(both > before);
  undo(d);
  desk_select(d, "Fox");
  act(d, LOOK_DO_CUT);
  CHECK_INT(desk_things(d), 2 * before - both);
  undo(d);
  CHECK_INT(desk_things(d), before);
  desk_select(d, "Fox");
  act(d, LOOK_DO_DUPLICATE);
  CHECK_INT(desk_things(d), both);
  act(d, LOOK_DO_DELETE); // The copy is what is chosen.
  CHECK_INT(desk_things(d), before);
  undo(d);
  undo(d);
  desk_select(d, "Fox");
  act(d, LOOK_DO_SWITCH);
  CHECK(desk_row(d, "Fox").off);
  act(d, LOOK_DO_SWITCH);
  CHECK(!desk_row(d, "Fox").off);

  desk_select(d, "Well");
  int place = desk_place_in_order(d, "Well");
  act(d, LOOK_DO_UP);
  CHECK_INT(desk_place_in_order(d, "Well"), place - 1);
  act(d, LOOK_DO_DOWN);
  CHECK_INT(desk_place_in_order(d, "Well"), place);
  act(d, LOOK_DO_INTO);
  CHECK_STR(desk_parent(d, "Well"), "Gate");
  act(d, LOOK_DO_OUT);
  CHECK_STR(desk_parent(d, "Well"), "Level");
  CHECK_INT(desk_place_in_order(d, "Well"), place);

  double x = desk_number(d, "transform.position");
  act(d, LOOK_DO_NUDGE);
  CHECK(desk_number(d, "transform.position") > x);
  undo(d);
}

static size_t sections(desk *d) {
  return d->look->section_count;
}

static void making(desk *d) {
  size_t before = desk_things(d);
  act(d, LOOK_DO_ADD);
  desk_type(d, "light");
  desk_key(d, 0, SPFX_UI_KEY_ENTER);
  CHECK(d->look->placing.name[0] != 0);
  desk_key(d, 0, SPFX_UI_KEY_ENTER);
  desk_frames(d, 4);
  CHECK_INT(desk_things(d), before + 1);
  CHECK_STR(desk_parent(d, desk_chosen(d)), "");
  undo(d);
  desk_select(d, "Fox");
  act(d, LOOK_DO_ADD_INSIDE);
  desk_type(d, "light");
  desk_key(d, 0, SPFX_UI_KEY_ENTER);
  desk_key(d, 0, SPFX_UI_KEY_ENTER);
  desk_frames(d, 4);
  CHECK_INT(desk_things(d), before + 1);
  CHECK_STR(desk_parent(d, desk_chosen(d)), "Fox");
  undo(d);

  desk_select(d, "Fox");
  size_t has = sections(d);
  act(d, LOOK_DO_ADD_PART);
  desk_frames(d, 20); // Its button scrolls into view first.
  press_line(d, "components to add/Light");
  desk_frames(d, 20); // It scrolls there.
  CHECK_INT(sections(d), has + 1);
  did[LOOK_DO_REMOVE_PART] = true;
  press_line(d, "What can be done with Light");
  press_line(d, "Menu/Remove Light");
  CHECK_INT(sections(d), has);
  undo(d);
  undo(d);

  // Nothing is started: there is no such program, and that is what it says.
  desk_select(d, "Fox");
  size_t problems = d->look->problem_count;
  act(d, LOOK_DO_OPEN_FILE);
  CHECK_INT(d->look->problem_count, problems + 1);
  CHECK(strstr(d->look->problems[d->look->problem_count - 1].what, "fox.luau") != NULL);
  CHECK(desk_has(d, "scene/notice"));

  did[LOOK_DO_RESET] = true;
  desk_select(d, "Path coin"); // Its values fit into the window, whatever the arrangement.
  if (look_get_way(d->look) == LOOK_PAGES) press_line(d, "all");
  press_line(d, "Reset Position");
  CHECK_NEAR(desk_number(d, "transform.position"), 0, 1e-6);
  undo(d);
  if (look_get_way(d->look) == LOOK_PAGES) press_line(d, "all");
}

static void looking(desk *d) {
  desk_select(d, "Fox");
  float zoom = ses_view_zoom(d->ses);
  act(d, LOOK_DO_FRAME);
  desk_frames(d, 30);
  CHECK(ses_view_zoom(d->ses) > zoom * 1.2f);
  act(d, LOOK_DO_HOME);
  desk_frames(d, 30);
  CHECK_NEAR(ses_view_zoom(d->ses), zoom, zoom * 0.01f);
  act(d, LOOK_DO_CLOSER);
  CHECK(ses_view_zoom(d->ses) > zoom * 1.1f);
  act(d, LOOK_DO_FURTHER);
  CHECK_NEAR(ses_view_zoom(d->ses), zoom, zoom * 0.01f);
  act(d, LOOK_DO_FULL_SIZE);
  CHECK_NEAR(ses_view_zoom(d->ses), 1, 1e-3);
  act(d, LOOK_DO_HOME);
  desk_frames(d, 30);

  bool grid = d->look->grid;
  act(d, LOOK_DO_GRID);
  CHECK(d->look->grid != grid);
  act(d, LOOK_DO_GRID);
  CHECK_NEAR(ses_view_snap(d->ses), 0, 0);
  act(d, LOOK_DO_SNAP);
  CHECK_NEAR(ses_view_snap(d->ses), 1, 1e-6);
  act(d, LOOK_DO_SNAP);
  CHECK_NEAR(ses_view_snap(d->ses), 0, 0);
  did[LOOK_DO_SNAP_SIZE] = true; // Behind an arrow in the menu of the scene, and without a key.
  ses_select_none(d->ses);
  desk_do(d, LOOK_DO_MENU);
  press_line(d, "Menu/Size of a step");
  press_line(d, "0.25 m");
  CHECK_NEAR(ses_view_snap(d->ses), 0.25, 1e-6);
  desk_do(d, LOOK_DO_SNAP);
  desk_select(d, "Fox");
  act(d, LOOK_DO_MODE);
  CHECK_INT(ses_view_get_mode(d->ses), SES_VIEW_3D);
  act(d, LOOK_DO_MODE);
  CHECK_INT(ses_view_get_mode(d->ses), SES_VIEW_2D);
  static const look_do pins[] = {LOOK_DO_PIN_OUTLINE, LOOK_DO_PIN_CARD};
  for (size_t i = 0; i < LOOK_COUNT(pins);
       i++) { // Only in Canvas do panels float. Its tests say what they do.
    did[pins[i]] = true;
    CHECK(look_can(d->look, pins[i], NULL) == (look_get_way(d->look) == LOOK_CANVAS));
  }

  act(d, LOOK_DO_MENU);
  CHECK(desk_has(d, "Menu/Rename")); // Of the thing.
  escape(d);
  CHECK(!desk_has(d, "Menu"));
  ses_select_none(d->ses);
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_frames(d, 3);
  act(d, LOOK_DO_MENU);
  CHECK(desk_has(d, "Menu/Choose everything")); // Of the scene.
  escape(d);
}

static void playing(desk *d, look_way way) {
  desk_select(d, "Fox");
  act(d, LOOK_DO_NUDGE);
  CHECK(ses_unsaved(d->ses));
  desk_do(d, LOOK_DO_SCENES);
  did[LOOK_DO_REVERT] = true;
  press_line(d, "all scenes/revert"); // Too rare for a key.
  CHECK(!ses_unsaved(d->ses));
  desk_do(d, LOOK_DO_UNDO);
  CHECK(ses_unsaved(d->ses));
  act(d, LOOK_DO_SAVE);
  CHECK(!ses_unsaved(d->ses));
  act(d, LOOK_DO_SCENES);
  CHECK(desk_has(d, "all scenes/dusk"));
  escape(d);
  CHECK(!desk_has(d, "all scenes"));

  desk_select(d, "Fox");
  act(d, LOOK_DO_PLAY);
  desk_until(d, SES_PLAYING);
  act(d, LOOK_DO_PAUSE);
  CHECK_INT(ses_play_state(d->ses), SES_PAUSED);
  double time = ses_play_time(d->ses);
  act(d, LOOK_DO_STEP);
  desk_frames(d, 5);
  CHECK(ses_play_time(d->ses) > time);
  CHECK_INT(ses_play_state(d->ses), SES_PAUSED);
  act(d, LOOK_DO_PAUSE);
  CHECK_INT(ses_play_state(d->ses), SES_PLAYING);
  act(d, LOOK_DO_PLAY);
  CHECK_INT(ses_play_state(d->ses), SES_EDITING);

  act(d, LOOK_DO_PROBLEM);
  CHECK(d->look->problem_open > 0);
  for (int to = 0; to < LOOK_WAYS; to++) {
    look_key key = look_action_of(LOOK_DO_WAY)->keys[to];
    desk_key(d, key.mods, key.key);
    CHECK_INT(look_get_way(d->look), to);
  }
  did[LOOK_DO_WAY] = true;
  look_set_way(d->look, way);
  desk_frames(d, 3);
}

static void everything(look_way way) {
  desk d;
  SDL_setenv_unsafe("SPFX_EDITOR", "/no/such/program {file}", 1);
  if (!desk_open(&d, "everything", way, LOOK_DARK, 1)) return;
  memset(did, 0, sizeof(did));
  choosing(&d, way);
  editing(&d);
  making(&d);
  looking(&d);
  playing(&d, way);
  // These have tests of their own: test_ways.c keeps, discards, shows and fixes in all three,
  // test_tried.c goes back to the saved value, and test_scenes.c opens another scene.
  static const look_do elsewhere[] = {LOOK_DO_KEEP,     LOOK_DO_DISCARD,     LOOK_DO_RESTORE,
                                      LOOK_DO_KEEP_ALL, LOOK_DO_DISCARD_ALL, LOOK_DO_GO,
                                      LOOK_DO_FIX,      LOOK_DO_OPEN_SCENE};
  for (size_t i = 0; i < LOOK_COUNT(elsewhere); i++) did[elsewhere[i]] = true;
  for (int what = 1; what < LOOK_DO_COUNT; what++)
    if (!did[what]) test_fail(__FILE__, __LINE__, "%s was not tried", look_action_of((look_do)what)->id);
  desk_close(&d);
}

TEST(everything_works_on_canvas) {
  everything(LOOK_CANVAS);
}

TEST(everything_works_on_the_workbench) {
  everything(LOOK_BENCH);
}

TEST(everything_works_on_pages) {
  everything(LOOK_PAGES);
}

// What a menu says of a name that is cut, whose end is the same sign as that of a line with a list behind it.
TEST(a_cut_name_ends_a_menu_line_once) {
  desk d;
  if (!desk_open(&d, "cut-line", LOOK_CANVAS, LOOK_LIGHT, 1)) return;
  desk_select(&d, "Well");
  CHECK_STR(look_words(d.look, LOOK_DO_ADD_INSIDE), "Add inside Well…");
  CHECK(ses_rename(d.ses, desk_item(&d, "Well"), "The old well at the edge of the hollow"));
  spfx_ui_invalidate(d.look->ui, d.look->screen);
  desk_frames(&d, 5);
  CHECK_STR(look_words(d.look, LOOK_DO_ADD_INSIDE), "Add inside The old well at the edg…");
  CHECK_STR(look_words(d.look, LOOK_DO_FRAME), "Bring The old well at the edg… into view");
  desk_close(&d);
}
