// The page about the scene, for when nothing is chosen (docs/design/pages.md).
#include "look/parts.h"

#define MOST_LIVELY 6
#define MOST_SCENES 12
#define MOST_WRONG  5
#define LINE_H      21.0f // Of the words beside a sign (pages_prose.c).

// A part of the page that is one paragraph. Does what its pressed link is for; a link that chooses takes
// `chooses`.
static void show(look *l, const char *part, const char *heading, const look_para *p, ses_item chooses) {
  if (!p->count) return;
  look_prose_part(l, part, 0);
  if (heading) {
    look_prose_above(l);
    look_prose_heading(l, heading);
  }
  look_do pressed = look_para_show(l, "paragraph", p);
  // Only when it was pressed: the index, which is built before, says by the same field what was clicked
  // there.
  if (pressed == LOOK_DO_CHOOSE) l->wanted = chooses;
  if (pressed) look_ask(l, pressed, 0);
  spfx_ui_end(l->ui);
}

static void unsaved(look *l) {
  if (!ses_file_unsaved(l->ses, ses_scene(l->ses))) return;
  look_para p = {.count = 0};
  look_para_words(&p, "It has changes that aren't saved.");
  if (look_can(l, LOOK_DO_SAVE, NULL)) {
    look_para_link(&p, "Save", LOOK_DO_SAVE);
    look_para_words(&p, "them");
    if (look_can(l, LOOK_DO_REVERT, NULL)) {
      look_para_mark(&p, ",");
      look_para_words(&p, "or");
      look_para_link(&p, "go back to the saved version", LOOK_DO_REVERT);
    }
    look_para_mark(&p, ".");
  }
  show(l, "unsaved", NULL, &p, (ses_item){0}); // Named as the mark of it is elsewhere.
}

// How to read about something, with the thing that is played as the first to try.
static void how(look *l) {
  if (l->node_count < 2) return;
  look_para p = {.count = 0};
  look_para_words(&p, "Choose something in the scene, or in the list below it, to read about it here.");
  ses_item player = ses_player(l->ses);
  ses_row row;
  if (look_node_id(player) && ses_row_of(l->ses, player, &row)) {
    look_para_link(&p, look_text(l, "Start with %s", look_short(l, row.name)), LOOK_DO_CHOOSE);
    look_para_mark(&p, ".");
  }
  show(l, "how", NULL, &p, player);
}

// The one that "Next problem" went to is said in full, as on the page of a thing: what is about a file has no
// other page. Without it, going on from one line to the next would change nothing.
static void gone_to(look *l, size_t index) {
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "trouble",
                                      .key = l->problems[index].key,
                                      .style = l->classes[LOOK_TROUBLE],
                                      .width = SPFX_UI_GROW,
                                      .pad_x = LOOK_TOKEN(SPACE_M),
                                      .pad_y = LOOK_TOKEN(SPACE_M)});
  if (l->strip_reveal) spfx_ui_reveal(l->ui, spfx_ui_last_id(l->ui));
  look_problem(l, index, true);
  spfx_ui_end(l->ui);
  look_saw(l, l->problems[index].key);
}

// One line for each problem: the sign, what is wrong, and what can be done about it as links. The page of the
// thing says the rest.
static void one_wrong(look *l, size_t index) {
  const ses_problem *p = &l->problems[index];
  if (p->key == l->problem_open && !look_node_of(l, look_node_id(p->item))) {
    gone_to(l, index);
    return;
  }
  const char *what = p->count > 1 ? look_text(l, "%s (× %d)", p->what, p->count) : p->what;
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "trouble",
                                      .key = p->key, // Its ids are those of the card, which says more.
                                      .label = what,
                                      .role = SPFX_UI_ROLE_GROUP,
                                      .layout = SPFX_UI_ROW,
                                      .gap = LOOK_TOKEN(SPACE_S),
                                      .width = SPFX_UI_GROW});
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "sign",
                                     .icon = SPFX_UI_ICON_PROBLEM,
                                     .style = l->classes[LOOK_ALARM],
                                     .role = SPFX_UI_ROLE_HIDDEN,
                                     .height = SPFX_UI_PT(LINE_H)});
  look_prose_begin(l, "what", what);
  look_prose(l, what);
  bool goes = p->where && p->where[0] && p->goes;
  if (p->fix || goes) look_prose_links_begin(l);
  if (p->fix && look_prose_link(l, "fix", 0, p->fix, NULL)) look_ask(l, LOOK_DO_FIX, index);
  if (goes) {
    const look_node *thing = look_node_of(l, look_node_id(p->item));
    const char *name = look_short(l, thing ? thing->row.name : p->where);
    if (look_prose_link(l, "go", 0, look_text(l, thing ? "Show %s" : "Open %s", name), NULL))
      look_ask(l, LOOK_DO_GO, index);
  }
  if (p->fix || goes) spfx_ui_end(l->ui);
  spfx_ui_end(l->ui);
  spfx_ui_end(l->ui);
  look_saw(l, p->key);
}

// The first five are lines. One that was gone to further down stands in place of the fifth: what is about a
// file has no other page on which it could be read.
static void wrong(look *l) {
  size_t count = 0, shown = 0, open = l->problem_count;
  for (size_t i = 0; i < l->problem_count; i++) {
    if (l->problems[i].severity == SPFX_NOTE) continue;
    if (count >= MOST_WRONG && l->problems[i].key == l->problem_open) open = i;
    count++;
  }
  if (!count) return;
  look_prose_part(l, "wrong", 0);
  look_prose_above(l);
  look_prose_heading(l, "What is wrong");
  for (size_t i = 0; i < l->problem_count && shown < MOST_WRONG; i++) {
    if (l->problems[i].severity == SPFX_NOTE) continue;
    shown++;
    one_wrong(l, shown == MOST_WRONG && open < l->problem_count ? open : i);
  }
  if (count > shown) {
    look_prose_begin(l, "rest", "More problems");
    look_prose(l, "and");
    if (look_prose_link(l, "more", 0, look_text(l, "%zu more", count - shown),
                        look_tip(l, LOOK_DO_PROBLEM, "Show the next problem")))
      look_ask(l, LOOK_DO_PROBLEM, 0);
    look_prose_word(l, ".", 1, true);
    spfx_ui_end(l->ui);
  }
  spfx_ui_end(l->ui);
}

// What has a script or an event sheet, because that is where a game happens.
static void lively(look *l) {
  size_t count = l->scripted_count, shown = 0;
  if (!count) return;
  look_prose_part(l, "lively", 0);
  look_prose_above(l);
  look_prose_heading(l, "What has a script");
  look_prose_begin(l, "parts", "What has a script");
  while (shown < count && (shown < MOST_LIVELY || l->all_lively)) {
    const look_node *n = &l->nodes[l->scripted[shown]];
    if (look_prose_name(l, n->id, n->row.name)) {
      l->wanted = n->row.item;
      look_ask(l, LOOK_DO_CHOOSE, 0);
    }
    look_prose_word(l, ++shown < count ? "," : ".", 1, true);
  }
  if (count > shown) {
    look_prose(l, "and");
    if (look_prose_link(l, "more", 0, look_text(l, "%zu more", count - shown), NULL)) l->all_lively = true;
    look_prose_word(l, ".", 1, true);
  }
  spfx_ui_end(l->ui);
  spfx_ui_end(l->ui);
}

static void here(look *l) {
  look_para p = {.count = 0};
  if (l->play != SES_EDITING) {
    look_para_stop_first(&p);
  } else {
    look_verb first[] = {{NULL, "add something", NULL, LOOK_DO_ADD},
                         {NULL, "paste", "what you copied", LOOK_DO_PASTE},
                         {NULL, "find a thing", NULL, LOOK_DO_FIND},
                         {"see", "everything", "at once", LOOK_DO_ALL}};
    size_t count = look_prose_can(l, first, LOOK_COUNT(first));
    look_para_list(l, &p, first, count, true, count > 2);
    if (count) look_para_mark(&p, ".");
    bool flat = ses_view_get_mode(l->ses) == SES_VIEW_2D, snaps = ses_view_snap(l->ses) > 0;
    look_verb view[] = {{NULL, l->grid ? "hide the grid" : "show the grid", NULL, LOOK_DO_GRID},
                        {"let things", snaps ? "move freely" : "snap to steps", NULL, LOOK_DO_SNAP},
                        {"look at it", flat ? "in depth" : "flat", NULL, LOOK_DO_MODE}};
    count = look_prose_can(l, view, LOOK_COUNT(view));
    look_para_list(l, &p, view, count, true, count > 2);
    if (count) look_para_mark(&p, ".");
  }
  show(l, "here", "What you can do here", &p, (ses_item){0});
}

// ---- The other scenes ----

static const char *stem(look *l, const char *path) {
  const char *slash = strrchr(path, '/'), *name = slash ? slash + 1 : path, *dot = strchr(name, '.');
  return look_text(l, "%.*s", (int)(dot ? (size_t)(dot - name) : strlen(name)), name);
}

// The path without what every scene file ends in, for two that have the same name.
static const char *whole(look *l, const char *path) {
  const char *slash = strrchr(path, '/'), *dot = strchr(slash ? slash : path, '.');
  return look_text(l, "%.*s", (int)(dot ? (size_t)(dot - path) : strlen(path)), path);
}

static size_t scenes(look *l, spfx_asset_info **out) {
  size_t room = ses_files(l->ses, NULL, 0), kept = 0;
  spfx_asset_info *all = look_keep(l, (room + 1) * sizeof(*all));
  size_t got = ses_files(l->ses, all, room);
  if (got > room) got = room;
  for (size_t i = 0; i < got; i++)
    if (!all[i].missing && !strcmp(all[i].type, "scene")) all[kept++] = all[i];
  *out = all;
  return kept;
}

static void other_scenes(look *l) {
  if (!look_can(l, LOOK_DO_SCENES, NULL)) return;
  spfx_asset_info *all;
  size_t count = scenes(l, &all), others = 0, shown = 0;
  for (size_t i = 0; i < count; i++) others += all[i].id.value != ses_scene(l->ses).value;
  if (!others) return;
  look_prose_part(l, "others", 0);
  look_prose_above(l);
  look_prose_heading(l, "The other scenes");
  look_prose_begin(l, "parts", "The other scenes");
  for (size_t i = 0; i < count && shown < MOST_SCENES; i++) {
    if (all[i].id.value == ses_scene(l->ses).value) continue;
    const char *name = stem(l, all[i].path);
    for (size_t k = 0; k < count; k++)
      if (k != i && !strcmp(stem(l, all[k].path), stem(l, all[i].path))) name = whole(l, all[i].path);
    if (look_prose_name(l, all[i].id.value, name)) {
      l->wanted_scene = all[i].id;
      look_ask(l, LOOK_DO_OPEN_SCENE, 0);
    }
    look_prose_word(l, ++shown < others ? "," : ".", 1, true);
  }
  if (others > shown) {
    look_prose(l, "and");
    if (look_prose_link(l, "more", 0, look_text(l, "%zu more", others - shown), NULL))
      look_ask(l, LOOK_DO_SCENES, 0); // All of them are in the list at the top of the page.
    look_prose_word(l, ".", 1, true);
  }
  spfx_ui_end(l->ui);
  spfx_ui_end(l->ui);
}

// ---- Keys ----

static void key_line(look *l, look_do what, const char *does) {
  const char *keys = look_chord(l, what);
  if (!keys) return;
  float size = look_prose_size(l);
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "key",
                                      .key = (uint64_t)what,
                                      .label = does,
                                      .role = SPFX_UI_ROLE_GROUP,
                                      .layout = SPFX_UI_ROW,
                                      .width = SPFX_UI_GROW});
  spfx_ui_label(l->ui, keys, &(spfx_ui_box){.id = "keys", .width = SPFX_UI_PT(72), .text_size = size});
  spfx_ui_label(
      l->ui, does,
      &(spfx_ui_box){.id = "does", .style = SPFX_UI_STYLE_MUTED, .width = SPFX_UI_GROW, .text_size = size});
  spfx_ui_end(l->ui);
}

void look_pages_scene(look *l) {
  unsaved(l);
  how(l);
  wrong(l);
  lively(l);
  here(l);
  other_scenes(l);
  look_prose_part(l, "keys", 0);
  look_prose_above(l);
  look_prose_heading(l, "Good to know");
  key_line(l, LOOK_DO_PLAY, "plays the scene, and stops it");
  key_line(l, LOOK_DO_FRAME, "brings what is chosen into view");
  key_line(l, LOOK_DO_UNDO, "takes the last change back");
  spfx_ui_end(l->ui);
}
