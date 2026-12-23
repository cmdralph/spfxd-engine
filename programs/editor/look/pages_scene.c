// The page about the scene, for when nothing is chosen.
#include "look/parts.h"

#define MOST_LIVELY 6

// What has a script or an event sheet, because that is where a game happens.
static void lively(look *l) {
  size_t count = l->scripted_count, shown = 0;
  if (!count) return;
  look_prose_part(l, "lively", 0);
  look_prose_heading(l, "What has a script");
  look_prose_begin(l, "parts", "What has a script");
  while (shown < count && (shown < MOST_LIVELY || l->all_lively)) {
    const look_node *n = &l->nodes[l->scripted[shown]];
    if (spfx_ui_button(l->ui, n->row.name,
                       &(spfx_ui_box){.id = "part", .key = n->id, .style = SPFX_UI_STYLE_LINK})) {
      l->wanted = n->row.item;
      look_ask(l, LOOK_DO_CHOOSE, 0);
    }
    look_prose_word(l, ++shown < count ? "," : ".", 1, true);
  }
  if (count > shown) {
    look_prose_word(l, "and", 3, false);
    if (spfx_ui_button(l->ui, look_text(l, "%zu more", count - shown),
                       &(spfx_ui_box){.id = "more", .style = SPFX_UI_STYLE_LINK}))
      l->all_lively = true;
    look_prose_word(l, ".", 1, true);
  }
  spfx_ui_end(l->ui);
  spfx_ui_end(l->ui);
}

static void key_line(look *l, look_do what, const char *does) {
  const char *keys = look_chord(l, what);
  if (!keys) return;
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "key",
                                      .key = (uint64_t)what,
                                      .label = does,
                                      .role = SPFX_UI_ROLE_GROUP,
                                      .layout = SPFX_UI_ROW,
                                      .width = SPFX_UI_GROW});
  spfx_ui_label(l->ui, keys, &(spfx_ui_box){.id = "keys", .width = SPFX_UI_PT(64)});
  spfx_ui_label(l->ui, does,
                &(spfx_ui_box){.id = "does", .style = SPFX_UI_STYLE_MUTED, .width = SPFX_UI_GROW});
  spfx_ui_end(l->ui);
}

void look_pages_scene(look *l) {
  look_prose_part(l, "nothing", 0);
  if (l->node_count > 1)
    spfx_ui_label(l->ui, "Choose something in the scene, or in the list below it, to read about it here.",
                  &(spfx_ui_box){.id = "how", .width = SPFX_UI_GROW, .flags = SPFX_UI_WRAP});
  look_start_with(l);
  spfx_ui_end(l->ui);
  lively(l);
  look_prose_part(l, "keys", 0);
  look_prose_heading(l, "Good to know");
  key_line(l, LOOK_DO_PLAY, "plays the scene, and stops it");
  key_line(l, LOOK_DO_FRAME, "brings what is chosen into view");
  key_line(l, LOOK_DO_UNDO, "takes the last change back");
  spfx_ui_end(l->ui);
}
