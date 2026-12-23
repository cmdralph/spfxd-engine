// The components all three arrangements are made of: buttons, the play control, a problem, a tried value.
#include "look/parts.h"

void look_space(look *l) {
  spfx_ui_spacer(l->ui);
}

void look_gap(look *l, float points) {
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "gap",
                                     .width = SPFX_UI_PT(points),
                                     .height = SPFX_UI_PT(points),
                                     .role = SPFX_UI_ROLE_HIDDEN});
}

static const char *chord(look *l, uint8_t mods, uint32_t key) {
  char text[32];
  spfx_ui_chord_text(l->ui, mods, key, text, sizeof(text));
  return look_text(l, "%s", text);
}

static const char *chord_of(look *l, look_do what) {
  switch (what) {
  case LOOK_DO_PLAY: return chord(l, SPFX_UI_MOD_PRIMARY, 'r');
  case LOOK_DO_PAUSE: return chord(l, 0, SPFX_UI_KEY_F6);
  case LOOK_DO_STEP: return chord(l, 0, SPFX_UI_KEY_F7);
  case LOOK_DO_PROBLEM: return chord(l, 0, SPFX_UI_KEY_F8);
  case LOOK_DO_UNDO: return chord(l, SPFX_UI_MOD_PRIMARY, 'z');
  case LOOK_DO_REDO: return chord(l, SPFX_UI_MOD_PRIMARY | SPFX_UI_MOD_SHIFT, 'z');
  case LOOK_DO_GRID: return chord(l, 0, 'g');
  case LOOK_DO_FRAME: return chord(l, 0, 'f');
  default: return NULL;
  }
}

const char *look_chord(look *l, look_do what) {
  return chord_of(l, what);
}

static const char *tip_of(look *l, const char *name, look_do what) {
  const char *keys = chord_of(l, what);
  return keys ? look_text(l, "%s  %s", name, keys) : name;
}

bool look_icon_button(look *l, spfx_ui_icon icon, const char *name, look_do what, bool on) {
  bool pressed =
      spfx_ui_button(l->ui, NULL,
                     &(spfx_ui_box){.id = name,
                                    .label = name,
                                    .tip = tip_of(l, name, what),
                                    .icon = (uint8_t)icon,
                                    .style = on ? l->classes[LOOK_ROW_CHOSEN] : SPFX_UI_STYLE_QUIET,
                                    .width = LOOK_TOKEN(CONTROL_H),
                                    .justify = SPFX_UI_CENTER,
                                    .text_align = SPFX_UI_CENTER,
                                    .pad_x = SPFX_UI_PT(1),
                                    .flags = look_can(l, what) ? 0 : SPFX_UI_DISABLED});
  if (pressed && what) look_ask(l, what, 0);
  return pressed;
}

void look_transport(look *l, bool all, bool words) {
  bool editing = l->play == SES_EDITING;
  const char *name = editing ? "Play" : "Stop";
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "transport",
                                      .label = "Play controls",
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_XS)});
  if (spfx_ui_button(
          l->ui, words ? name : NULL,
          &(spfx_ui_box){.id = "play",
                         .label = name,
                         .tip =
                             tip_of(l, editing ? "Play a copy of the scene" : "Stop and go back to editing",
                                    LOOK_DO_PLAY),
                         .icon = editing ? SPFX_UI_ICON_PLAY : SPFX_UI_ICON_STOP,
                         .style = editing ? SPFX_UI_STYLE_PRIMARY : l->classes[LOOK_STOP],
                         .text_align = SPFX_UI_CENTER,
                         .width = SPFX_UI_PT(words ? 76 : 40)}))
    look_ask(l, LOOK_DO_PLAY, 0);
  if (all || !editing) {
    bool paused = l->play == SES_PAUSED;
    look_icon_button(l, paused ? SPFX_UI_ICON_PLAY : SPFX_UI_ICON_PAUSE, paused ? "Go on" : "Pause",
                     LOOK_DO_PAUSE, paused);
    look_icon_button(l, SPFX_UI_ICON_STEP, "One step", LOOK_DO_STEP, false);
  }
  spfx_ui_end(l->ui);
}

void look_history(look *l) {
  const char *undo = ses_undo_label(l->ses), *redo = ses_redo_label(l->ses);
  look_icon_button(l, SPFX_UI_ICON_UNDO, undo ? look_text(l, "Undo: %s", undo) : "Undo", LOOK_DO_UNDO, false);
  look_icon_button(l, SPFX_UI_ICON_REDO, redo ? look_text(l, "Redo: %s", redo) : "Redo", LOOK_DO_REDO, false);
}

void look_zoom(look *l) {
  bool editing = l->play == SES_EDITING;
  double percent = round((double)ses_view_zoom(l->ses) * 100);
  uint32_t phases = spfx_ui_number(
      l->ui, "Zoom", &percent,
      &(spfx_ui_number_desc){.box = {.tip = "Zoom. Drag, or type a number",
                                     .style = l->classes[LOOK_CELL],
                                     .width = {.kind = SPFX_UI_SIZE_FIT, .min = 30},
                                     .flags = SPFX_UI_TABULAR | (editing ? 0 : SPFX_UI_DISABLED)},
                             .min = 5,
                             .max = 6400,
                             .step = 1,
                             .unit = "%"});
  if (phases & (SPFX_UI_EDIT_CHANGED | SPFX_UI_EDIT_CANCELLED))
    ses_view_set_zoom(l->ses, (float)percent / 100);
}

void look_start_with(look *l) {
  ses_item player = ses_player(l->ses);
  ses_row row;
  if (!look_node_id(player) || !ses_row_of(l->ses, player, &row)) return;
  if (!spfx_ui_button(l->ui, look_text(l, "Start with %s", row.name),
                      &(spfx_ui_box){.id = "start", .style = SPFX_UI_STYLE_LINK}))
    return;
  l->wanted = player;
  look_ask(l, LOOK_DO_CHOOSE, 0);
}

static void draw_goes_on(spfx_ui_draw *draw, spfx_rect r, void *user) {
  (void)user;
  spfx_color full = spfx_ui_draw_color(draw, SPFX_UI_C_SURFACE_1), none = full;
  none.a = 0;
  spfx_ui_draw_gradient(draw, r, none, full, true);
}

void look_goes_on(look *l) {
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "goes on",
                                     .role = SPFX_UI_ROLE_HIDDEN,
                                     .flags = SPFX_UI_PASSTHROUGH,
                                     .anchor = SPFX_UI_BOTTOM,
                                     .width = SPFX_UI_GROW,
                                     .height = SPFX_UI_PT(40),
                                     .draw = draw_goes_on});
}

// ---- A value that is only tried ----

const char *look_other(look *l, const look_prop *p, const char **word) {
  const look_tried *c = &l->tried[p->change];
  *word = p->live ? "was" : "tried";
  return p->live ? c->before : c->now;
}

void look_change(look *l, size_t index, bool name) {
  const look_tried *c = &l->tried[index];
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "change",
                                      .key = index + 1,
                                      .label = c->label,
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_S),
                                      .width = SPFX_UI_GROW,
                                      .height = LOOK_TOKEN(ROW_H)});
  if (name)
    spfx_ui_label(l->ui, c->label, &(spfx_ui_box){.tip = look_text(l, "%s of %s", c->label, c->thing)});
  spfx_ui_label(l->ui, c->before,
                &(spfx_ui_box){.id = "before", .style = SPFX_UI_STYLE_MUTED, .flags = SPFX_UI_TABULAR});
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "to",
                                     .icon = SPFX_UI_ICON_CHEVRON_RIGHT,
                                     .style = SPFX_UI_STYLE_MUTED,
                                     .role = SPFX_UI_ROLE_HIDDEN});
  spfx_ui_label(l->ui, c->now,
                &(spfx_ui_box){.id = "now", .style = SPFX_UI_STYLE_CHANGED, .flags = SPFX_UI_TABULAR});
  look_space(l);
  if (spfx_ui_button(l->ui, "Discard", &(spfx_ui_box){.style = SPFX_UI_STYLE_QUIET}))
    look_ask(l, LOOK_DO_DISCARD, index);
  if (spfx_ui_button(l->ui, "Keep",
                     &(spfx_ui_box){.tip = c->cannot_keep ? c->cannot_keep : "Write it into the scene",
                                    .flags = c->cannot_keep ? SPFX_UI_DISABLED : 0}))
    look_ask(l, LOOK_DO_KEEP, index);
  spfx_ui_end(l->ui);
}

// ---- A problem ----

void look_problem(look *l, size_t index, bool where) {
  const ses_problem *p = &l->problems[index];
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "problem",
                                      .key = p->key,
                                      .label = p->what,
                                      .layout = SPFX_UI_ROW,
                                      .gap = LOOK_TOKEN(SPACE_S),
                                      .width = SPFX_UI_GROW});
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "sign",
                                     .icon = SPFX_UI_ICON_PROBLEM,
                                     .style = l->classes[LOOK_ALARM],
                                     .role = SPFX_UI_ROLE_HIDDEN});
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "words", .width = SPFX_UI_GROW, .gap = LOOK_TOKEN(SPACE_XS)});
  spfx_ui_label(l->ui, p->count > 1 ? look_text(l, "%s (× %d)", p->what, p->count) : p->what,
                &(spfx_ui_box){.id = "what", .width = SPFX_UI_GROW, .flags = SPFX_UI_WRAP});
  if (p->hint)
    spfx_ui_label(
        l->ui, p->hint,
        &(spfx_ui_box){
            .id = "hint", .style = SPFX_UI_STYLE_MUTED, .width = SPFX_UI_GROW, .flags = SPFX_UI_WRAP});
  bool named = p->where && p->where[0]; // What is missing altogether is nowhere to go to.
  bool goes = where && named && (p->item.id.value || p->file.value);
  const look_node *thing = look_node_of(l, look_node_id(p->item));
  const char *name =
      goes ? look_text(l, thing ? "Show %s" : "Open %s", thing ? thing->row.name : p->where) : "";
  if (goes || p->fix) {
    spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "ways",
                                        .layout = SPFX_UI_ROW,
                                        .align = SPFX_UI_CENTER,
                                        .gap = LOOK_TOKEN(SPACE_S),
                                        .pad_y = LOOK_TOKEN(SPACE_XS),
                                        .width = SPFX_UI_GROW});
    if (p->fix && spfx_ui_button(l->ui, p->fix, &(spfx_ui_box){.id = "fix"})) look_ask(l, LOOK_DO_FIX, index);
    // Alone, it begins where the words above it do, which a quiet button's inner margin would push in.
    uint16_t style = p->fix ? SPFX_UI_STYLE_QUIET : SPFX_UI_STYLE_LINK;
    if (goes && spfx_ui_button(l->ui, name, &(spfx_ui_box){.id = "go", .style = style}))
      look_ask(l, LOOK_DO_GO, index);
    spfx_ui_end(l->ui);
  }
  spfx_ui_end(l->ui);
  spfx_ui_end(l->ui);
}

// ---- Adding ----

void look_add_menu(look *l, const char *name) {
  if (!spfx_ui_popup_begin(l->ui, name, &(spfx_ui_box){.width = SPFX_UI_PT(220)})) return;
  size_t count = ses_creatable(l->ses, NULL, 0);
  ses_new *list = look_grow(NULL, count + 1, sizeof(*list));
  size_t got = ses_creatable(l->ses, list, count);
  if (got < count) count = got;
  float row = spfx_ui_points(l->ui, SPFX_UI_N_ROW_H);
  int64_t at;
  float high = row * (float)(count < 14 ? count : 14);
  spfx_ui_list_begin(l->ui, "What can be added",
                     &(spfx_ui_list_desc){.count = (int64_t)count,
                                          .box = {.width = SPFX_UI_GROW, .height = SPFX_UI_PT(high)}});
  while (spfx_ui_list_next(l->ui, &at)) {
    const ses_new *n = &list[at];
    spfx_texture picture = n->file.value ? ses_picture(l->ses, n->file) : (spfx_texture){0};
    spfx_ui_begin(l->ui, &(spfx_ui_box){.id = n->name,
                                        .label = n->label,
                                        .layout = SPFX_UI_ROW,
                                        .align = SPFX_UI_CENTER,
                                        .gap = LOOK_TOKEN(SPACE_S),
                                        .pad_x = LOOK_TOKEN(SPACE_S),
                                        .width = SPFX_UI_GROW,
                                        .height = SPFX_UI_GROW,
                                        .role = SPFX_UI_ROLE_MENU_ITEM,
                                        .style = l->classes[LOOK_ROW],
                                        .flags = SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE});
    if (picture.id)
      spfx_ui_image(l->ui, "", picture, (spfx_rect){0},
                    &(spfx_ui_box){.width = LOOK_TOKEN(MARK), .height = LOOK_TOKEN(MARK)});
    else
      spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "kind",
                                         .icon = (uint8_t)look_kind_icon(n->kind),
                                         .style = SPFX_UI_STYLE_MUTED});
    spfx_ui_label(l->ui, n->label, &(spfx_ui_box){.width = SPFX_UI_GROW});
    spfx_ui_end(l->ui);
    if (spfx_ui_get_signal(l->ui, spfx_ui_last_id(l->ui)).activated) {
      ses_create(l->ses, n->name, (ses_item){0}, NULL);
      spfx_ui_popup_close(l->ui);
      break;
    }
  }
  spfx_ui_list_end(l->ui);
  free(list);
  spfx_ui_popup_end(l->ui);
}
