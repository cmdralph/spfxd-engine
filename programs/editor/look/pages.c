// Pages: beside the scene stands a page that says in sentences what the selected thing is and does. A word on
// a quiet fill can be changed (docs/design/pages.md).
#include "look/parts.h"

#define PAGE_SHARE  0.44f
#define PAGE_LEAST  340.0f
#define TEXT_W      620.0f
#define EDGE        40.0f
#define EDGE_LEAST  24.0f  // In the narrowest page, where the words need the room more.
#define EDGE_WHOLE  420.0f // From this width of the page on, its edges are as wide as they get.
#define NARROW      900.0f // Below this the page is under the scene.
#define INDEX_SHARE 0.3f   // Of the window's height, in whole rows:
#define INDEX_ROWS  8      // half a row, seven rows and half a row, or fewer in a low window.
#define INDEX_LEAST 90.0f
#define INDEX_MOST  420.0f
#define SCENE_LEAST 200.0f // What a dragged index leaves of the scene.
#define SHORT_INDEX 120.0f // Three rows, with half a row on either side.
// What the line under the scene needs, once all that may leave it has, for tried values and both ways out of
// them. In heights of its text, so that it grows with larger text.
#define BAR_IN_TEXT 37.0f
#define NARROW_TOP  16.0f // Above the page under the scene, where every line counts.
#define UNSEEN      0.999f

// The page of a thing says what is wrong with it on top. On the scene's page the problems are one line each,
// further down (pages_scene.c).
static void troubles(look *l) {
  for (size_t i = 0; i < l->problem_count; i++) {
    if (!look_about_chosen(l, &l->problems[i])) continue;
    spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "trouble",
                                        .key = l->problems[i].key,
                                        .style = l->classes[LOOK_TROUBLE],
                                        .width = SPFX_UI_GROW,
                                        .pad_x = LOOK_TOKEN(SPACE_M),
                                        .pad_y = LOOK_TOKEN(SPACE_M)});
    // "Next problem" may have come to it while the page about its thing was scrolled down.
    if (l->strip_reveal && l->problems[i].key == l->problem_open)
      spfx_ui_reveal(l->ui, spfx_ui_last_id(l->ui));
    look_problem(l, i, false);
    spfx_ui_end(l->ui);
    look_saw(l, l->problems[i].key);
  }
}

// How faded the text is: another thing's page comes in over 120 ms. `stays` is a box that is always there.
static float fading(look *l, spfx_ui_id stays) {
  uint64_t about = look_chosen_key(l) + 1;
  if (about != l->page_about) l->page_turns++;
  l->page_about = about;
  float turn = (float)l->page_turns;
  float at = spfx_ui_animate(l->ui, stays, 0, turn, SPFX_UI_D_FADE);
  return fminf(fmaxf(turn - at, 0), UNSEEN);
}

// The room left and right of the text. It grows with the page, so that nothing jumps while the line is
// dragged.
static float edge_of(float page_width) {
  float whole = (page_width - PAGE_LEAST) / (EDGE_WHOLE - PAGE_LEAST);
  return roundf(EDGE_LEAST + (EDGE - EDGE_LEAST) * fminf(fmaxf(whole, 0), 1));
}

// `another`: it is about something else than in the build before.
static void page(look *l, spfx_ui_size width, float edge, float fade, bool narrow, bool another) {
  spfx_ui_begin(l->ui,
                &(spfx_ui_box){.id = "page",
                               .key = l->page_about, // Nothing half done in a box goes over to another.
                               .label = l->title,
                               .style = l->classes[LOOK_SIDE],
                               .width = width,
                               .height = SPFX_UI_GROW,
                               .pad_x = SPFX_UI_PT(edge),
                               .pad_y = SPFX_UI_PT(narrow ? NARROW_TOP : EDGE - 8),
                               .flags = SPFX_UI_SCROLL_Y});
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "text",
                                      .width = {.kind = SPFX_UI_SIZE_GROW, .value = 1, .max = TEXT_W},
                                      .gap = LOOK_TOKEN(SPACE_XL),
                                      .fade = fade});
  // Another thing's page starts at its top. A new key alone doesn't do that: the toolkit gives a box that
  // comes back the place it was left at.
  if (another) spfx_ui_reveal(l->ui, spfx_ui_last_id(l->ui));
  look_pages_head(l, narrow);
  troubles(l);
  if (!l->chosen_count) look_pages_scene(l);
  look_pages_thing(l);
  spfx_ui_end(l->ui);
  spfx_ui_end(l->ui);
}

// As high as a row for each thing needs and no higher than `most`, with half a row above the first and below
// the last. A column is filled before the next begins, so only a scene with a handful of things needs less.
// Parts that are one row count one by one, or the scene would jump whenever they fold. Two rows at the least,
// or finding would leave no row to show.
static float index_height(look *l, float most) {
  float rows = fmaxf(2, (float)l->node_count - 1);
  return fminf(most, (rows + 1) * spfx_ui_points(l->ui, SPFX_UI_N_ROW_H));
}

// A narrow window: the page goes under the scene, and the index becomes a short list between them.
static void one_below_the_other(look *l, float wide, float high, float fade, bool another) {
  look_scene(l, &(spfx_ui_box){.width = SPFX_UI_GROW, .height = SPFX_UI_PT(floorf(high * 0.4f))});
  look_pages_bar(l);
  // The field for finding is added to the three rows, not taken from them: the page below can give it. The
  // list begins right under it then, and needs half a row less.
  float found = l->finding ? look_index_find_height(l) - spfx_ui_points(l->ui, SPFX_UI_N_ROW_H) / 2 : 0;
  look_index(l, wide, index_height(l, SHORT_INDEX) + found);
  spfx_ui_separator(l->ui);
  page(l, SPFX_UI_GROW, EDGE, fade, true, another);
}

// The divider above the index. The index is whole rows high, and a key moves the line by less than one, which
// rounding would take back: so a key goes a row. A drag goes to the nearest one.
static void index_divider(look *l, float *kept, float height, float row) {
  float set = -1;
  look_divider(l, "Height of the index", SPFX_UI_END, &set, height, INDEX_LEAST, INDEX_MOST);
  if (set < 0) return;
  spfx_ui_signal hand = spfx_ui_get_signal(l->ui, spfx_ui_last_id(l->ui));
  if (set > 0 && !hand.held && !hand.dragging && fabsf(set - height) < row)
    set = height + (set > height ? row : -row);
  *kept = set;
}

static void side_by_side(look *l, float wide, float high, float fade, bool another) {
  float *kept = l->side[LOOK_PAGES]; // The height of the index and the width of the page; 0: as it comes.
  // The page leaves the scene enough for the line under it, or its buttons would lie over each other. What
  // was kept stays as it is, for a wider window.
  float bar_least = BAR_IN_TEXT * spfx_ui_points(l->ui, SPFX_UI_N_TEXT_M);
  float divider = spfx_ui_points(l->ui, SPFX_UI_N_BORDER_W);
  float most = fmaxf(PAGE_LEAST, floorf(fminf(TEXT_W + 2 * EDGE, wide - divider - bar_least)));
  float page_width =
      kept[1] > 0 ? fminf(fmaxf(kept[1], PAGE_LEAST), most) : floorf(fminf(wide * PAGE_SHARE, most));
  float row = spfx_ui_points(l->ui, SPFX_UI_N_ROW_H), bar = spfx_ui_points(l->ui, SPFX_UI_N_BAR_H);
  float height = kept[0] > 0 ? roundf(kept[0] / row) * row
                             : index_height(l, fminf(floorf(high * INDEX_SHARE / row), INDEX_ROWS) * row);
  // In whole rows, and the scene takes or gives the difference.
  height = floorf(fminf(height, fmaxf(INDEX_LEAST, high - bar - SCENE_LEAST)) / row) * row;
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "left", .width = SPFX_UI_GROW, .height = SPFX_UI_GROW});
  look_scene(l, &(spfx_ui_box){.width = SPFX_UI_GROW, .height = SPFX_UI_GROW});
  look_pages_bar(l);
  index_divider(l, &kept[0], height, row);
  look_index(l, wide - page_width, height);
  spfx_ui_end(l->ui);
  look_divider(l, "Width of the page", SPFX_UI_END, &kept[1], page_width, PAGE_LEAST, most);
  page(l, SPFX_UI_PT(page_width), edge_of(page_width), fade, false, another);
}

void look_pages(look *l) {
  spfx_window_info window = spfx_get_window(l->app);
  float wide = (float)window.width / l->zoom, high = (float)window.height / l->zoom;
  bool narrow = wide < NARROW;
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "pages",
                                      .layout = narrow ? SPFX_UI_COLUMN : SPFX_UI_ROW,
                                      .width = SPFX_UI_GROW,
                                      .height = SPFX_UI_GROW});
  bool another = look_chosen_key(l) + 1 != l->page_about; // Before fading() takes note of it.
  float fade = fading(l, spfx_ui_last_id(l->ui));
  if (narrow)
    one_below_the_other(l, wide, high, fade, another);
  else
    side_by_side(l, wide, high, fade, another);
  spfx_ui_end(l->ui);
  l->strip_reveal = false; // Its page has shown it, and must not be scrolled again later.
  if (!l->to_scene) return;
  l->to_scene = false; // Only now, because all of the screen was built about what was chosen.
  ses_select_none(l->ses);
  spfx_ui_invalidate(l->ui, l->screen);
}
