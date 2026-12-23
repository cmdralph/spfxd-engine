// Pages: beside the scene stands a page that says in sentences what the selected thing is and does. A word on
// a quiet fill can be changed (docs/design/pages.md).
#include "look/parts.h"

#define PAGE_SHARE  0.44f
#define TEXT_W      620.0f
#define EDGE        40.0f
#define NARROW      1000.0f // Below this the page is under the scene.
#define SHORT_INDEX 106.0f  // Three rows: what is chosen, and what the fade lies on.

static bool about_page(const look *l, const ses_problem *p) {
  if (p->severity == SPFX_NOTE) return false;
  return !l->chosen_count || (p->item.id.value && p->item.id.value == l->chosen.id.value);
}

static void troubles(look *l) {
  for (size_t i = 0; i < l->problem_count; i++) {
    if (!about_page(l, &l->problems[i])) continue;
    spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "trouble",
                                        .key = l->problems[i].key,
                                        .style = l->classes[LOOK_TROUBLE],
                                        .width = SPFX_UI_GROW,
                                        .pad_x = LOOK_TOKEN(SPACE_M),
                                        .pad_y = LOOK_TOKEN(SPACE_M)});
    look_problem(l, i, !l->chosen_count);
    spfx_ui_end(l->ui);
  }
}

static void page(look *l, bool below) {
  uint64_t about = look_node_id(l->chosen) + l->chosen_count + 1; // Another thing's page starts at its top.
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "page",
                                      .key = about,
                                      .label = l->title,
                                      .style = l->classes[LOOK_SIDE],
                                      .width = below ? SPFX_UI_GROW : SPFX_UI_PT(l->side[LOOK_PAGES][1]),
                                      .height = SPFX_UI_GROW,
                                      .pad_x = SPFX_UI_PT(EDGE),
                                      .pad_y = SPFX_UI_PT(EDGE - 8),
                                      .flags = SPFX_UI_SCROLL_Y});
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "text",
                                      .width = {.kind = SPFX_UI_SIZE_GROW, .value = 1, .max = TEXT_W},
                                      .gap = LOOK_TOKEN(SPACE_XL)});
  look_pages_head(l);
  troubles(l);
  if (!l->chosen_count) look_pages_scene(l);
  look_pages_thing(l);
  spfx_ui_end(l->ui);
  spfx_ui_end(l->ui);
}

// A narrow window: the page goes under the scene, and the index becomes a short list between them.
static void one_below_the_other(look *l, float wide, float high) {
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "pages", .width = SPFX_UI_GROW, .height = SPFX_UI_GROW});
  look_scene(l, &(spfx_ui_box){.width = SPFX_UI_GROW, .height = SPFX_UI_PT(floorf(high * 0.4f))});
  look_pages_bar(l, wide);
  look_index(l, wide, SHORT_INDEX);
  spfx_ui_separator(l->ui);
  page(l, true);
  spfx_ui_end(l->ui);
}

void look_pages(look *l) {
  spfx_window_info window = spfx_get_window(l->app);
  float wide = (float)window.width / l->zoom, *side = l->side[LOOK_PAGES];
  if (wide < NARROW) {
    one_below_the_other(l, wide, (float)window.height / l->zoom);
    return;
  }
  if (side[1] <= 0) side[1] = floorf(fminf(wide * PAGE_SHARE, TEXT_W + 2 * EDGE));
  if (side[0] <= 0) side[0] = 226; // Seven rows, so that none is cut in two at the top.
  spfx_ui_begin(
      l->ui,
      &(spfx_ui_box){.id = "pages", .layout = SPFX_UI_ROW, .width = SPFX_UI_GROW, .height = SPFX_UI_GROW});
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "left", .width = SPFX_UI_GROW, .height = SPFX_UI_GROW});
  look_scene(l, &(spfx_ui_box){.width = SPFX_UI_GROW, .height = SPFX_UI_GROW});
  look_pages_bar(l, wide - side[1]);
  spfx_ui_splitter(l->ui, "Height of the index", SPFX_UI_END, &side[0], 90, 420);
  look_index(l, wide - side[1], side[0]);
  spfx_ui_end(l->ui);
  spfx_ui_splitter(l->ui, "Width of the page", SPFX_UI_END, &side[1], 380, TEXT_W + 2 * EDGE);
  page(l, false);
  spfx_ui_end(l->ui);
}
