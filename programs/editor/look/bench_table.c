// The properties of the Workbench: a head with the thing's name, and one table over all its components with a
// column for the value and one for the saved or tried one.
#include "look/parts.h"

#define BAR_ROOM   10.0f  // For the scroll bar, which would cover the check marks.
#define KEEP_W     22.0f  // The check mark beside a saved value,
#define KEEP_SLIM  18.0f  // and in a narrow panel, where every point goes to the value.
#define NAME_LEAST 64.0f  // What the thing's name keeps in the head, whatever else stands there.
#define FULL       400.0f // Narrower than this, the head has no room for a name, "Off" and what was tried.
#define SLIM       300.0f // Narrower than this, a share of the width no longer holds the labels:
#define SLIM_LABEL 96.0f  // they get what they need,
#define SLIM_OTHER 68.0f  // and the second column what a short value and its check mark take.

typedef struct columns {
  float label, now, other;
  spfx_ui_size pad; // Beside the words of the second column.
  float keep;       // The width of the check mark's button.
} columns;

static columns columns_of(float width) {
  if (width < SLIM)
    return (columns){SLIM_LABEL, width - SLIM_LABEL - SLIM_OTHER, SLIM_OTHER, LOOK_TOKEN(SPACE_XS),
                     KEEP_SLIM};
  float label = floorf(width * 0.32f), other = floorf(width * 0.27f);
  return (columns){label, width - label - other, other, LOOK_TOKEN(SPACE_S), KEEP_W};
}

// ---- Head ----

// Why, if not one of the tried values can be kept; NULL if any can.
static const char *cannot_keep_any(const look *l) {
  for (size_t i = 0; i < l->tried_count; i++)
    if (!l->tried[i].cannot_keep) return NULL;
  return l->tried_count ? l->tried[0].cannot_keep : NULL;
}

static void head(look *l, columns c, float width) {
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "head",
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_S),
                                      .pad_x = LOOK_TOKEN(SPACE_M),
                                      .width = SPFX_UI_GROW,
                                      .height = LOOK_TOKEN(BAR_H)});
  // Beside "Keep" and "Discard" there is no room for "Off" and the name. That it is off matters more than its
  // kind, which the outline shows, too.
  bool full = l->tried_count && width < FULL, sign = full && look_off_sign(l);
  if (!sign)
    spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "kind",
                                       .icon = look_title_icon(l),
                                       .style = SPFX_UI_STYLE_MUTED,
                                       .role = SPFX_UI_ROLE_HIDDEN});
  // The name in a box of its own, so that the buttons behind it never take all of its room.
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "title",
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_S),
                                      .width = {.kind = SPFX_UI_SIZE_GROW, .min = NAME_LEAST}});
  if (l->chosen_count)
    look_name(l, l->classes[LOOK_STRONG], false);
  else
    spfx_ui_label(
        l->ui, l->title,
        &(spfx_ui_box){
            .id = "name", .style = l->classes[LOOK_STRONG], .width = SPFX_UI_GROW, .tip = l->title});
  if (!sign) look_off_word(l);
  spfx_ui_end(l->ui);
  if (l->tried_count) {
    bool one = l->tried_count == 1;
    if (spfx_ui_button(l->ui, one ? "Discard" : "Discard all",
                       &(spfx_ui_box){.id = "Discard all",
                                      .style = SPFX_UI_STYLE_QUIET,
                                      .tip = one && l->play != SES_EDITING
                                                 ? look_text(l, "Back to %s", l->tried[0].before)
                                                 : NULL}))
      look_ask(l, LOOK_DO_DISCARD_ALL, 0);
    const char *tip = one ? "Keep the tried value"
                          : look_text(l, "Keep all %zu tried values, of every thing", l->tried_count);
    // When none of them can be kept, the session's reason says why; "Discard" is how to be rid of them.
    const char *why = cannot_keep_any(l);
    if (spfx_ui_button(
            l->ui, one ? "Keep" : look_text(l, "Keep %zu", l->tried_count),
            &(spfx_ui_box){.id = "keep all", .tip = why ? why : tip, .flags = why ? SPFX_UI_DISABLED : 0}))
      look_ask(l, LOOK_DO_KEEP_ALL, 0);
  }
  if (l->chosen_count) {
    look_thing_more(l);
  } else {
    spfx_ui_id bar = l->more; // The Menu key opens the menu below the "..." of the top bar, not this one.
    look_scene_more(l);
    l->more = bar;
  }
  spfx_ui_end(l->ui);
  spfx_ui_separator(l->ui);
  if (!l->chosen_count) return; // No values, so no columns.
  bool playing = l->play != SES_EDITING;
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "columns",
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .width = SPFX_UI_GROW,
                                      .height = LOOK_TOKEN(ROW_H)});
  spfx_ui_leaf(l->ui,
               &(spfx_ui_box){.id = "label", .width = SPFX_UI_PT(c.label), .role = SPFX_UI_ROLE_HIDDEN});
  spfx_ui_label(
      l->ui,
      playing          ? "Now"
      : l->tried_count ? "Saved"
                       : "Value",
      &(spfx_ui_box){
          .id = "now", .style = l->classes[LOOK_SMALL], .pad_x = LOOK_TOKEN(SPACE_S), .width = SPFX_UI_GROW});
  spfx_ui_label(
      l->ui,
      playing          ? "Saved"
      : l->tried_count ? "Tried"
                       : "",
      &(spfx_ui_box){
          .id = "other", .style = l->classes[LOOK_SMALL], .pad_x = c.pad, .width = SPFX_UI_PT(c.other)});
  spfx_ui_end(l->ui);
  spfx_ui_separator(l->ui);
}

// ---- What fits ----

#define FORMS 4 // How many ways there are to write one value.

// The next of the numbers in `*text`, which have commas between them; false after the last one.
static bool next_number(const char **text, const char **number, int *length) {
  *text += strspn(*text, ", ");
  *number = *text;
  *length = (int)strcspn(*text, ", ");
  *text += *length;
  return *length > 0;
}

// Only the parts in which `text` isn't `against`, with their letters. `letters`: without the numbers.
static const char *what_differs(look *l, const char *text, const char *against, const char *names,
                                bool letters) {
  const char *out = "", *mine, *other;
  int length, others;
  for (; *names && next_number(&text, &mine, &length); names++) {
    bool same = next_number(&against, &other, &others) && length == others && !strncmp(mine, other, length);
    if (same) continue;
    const char *comma = out[0] ? ", " : "";
    out = letters ? look_text(l, "%s%s%c", out, comma, *names)
                  : look_text(l, "%s%s%c %.*s", out, comma, *names, length, mine);
  }
  return out;
}

// The ways to write a number or several, from all of it to what is needed at least. A number that was cut in
// its middle would look like another one, so its unit goes first, then the parts that are as they were, and
// in the end only their letters say where to look. Returns how many there are.
static int forms_of(look *l, const look_prop *p, const char *text, const char *against,
                    const char *forms[FORMS]) {
  static const char *const names[] = {
      [SPFX_KIND_VEC2] = "XY", [SPFX_KIND_VEC3] = "XYZ", [SPFX_KIND_RECT] = "XYWH"};
  int kind = (int)p->p.info->kind;
  bool several = kind == SPFX_KIND_VEC2 || kind == SPFX_KIND_VEC3 || kind == SPFX_KIND_RECT;
  bool one = kind == SPFX_KIND_I32 || kind == SPFX_KIND_U32 || kind == SPFX_KIND_F32 || kind == SPFX_KIND_F64;
  int count = 0;
  forms[count++] = text;
  if ((!several && !one) || p->p.info->count > 1 || !strpbrk(text, "0123456789")) return count;
  size_t unit = p->p.unit ? strlen(p->p.unit) + 1 : 0, length = strlen(text);
  if (unit && length > unit) forms[count++] = text = look_text(l, "%.*s", (int)(length - unit), text);
  if (one) {
    forms[count++] = "…";
    return count;
  }
  const char *differs = what_differs(l, text, against, names[kind], false);
  if (!differs[0]) return count;
  forms[count++] = differs;
  forms[count++] = what_differs(l, text, against, names[kind], true);
  return count;
}

// `text` as it fits into `room`, measured in the build before in the style that it will have. What differs is
// told from the value beside it.
static const char *fitting(look *l, const look_prop *p, const char *text, uint16_t style, spfx_ui_size pad,
                           float room) {
  const char *beside = p->mixed ? "" : look_formatted(l, &p->p, p->value), *forms[FORMS];
  int count = forms_of(l, p, text, beside, forms), fits = -1;
  if (count == 1) return text;
  bool known = true;
  // Never seen: they are only there to be measured.
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "forms",
                                      .layout = SPFX_UI_ROW,
                                      .width = SPFX_UI_PT(0),
                                      .role = SPFX_UI_ROLE_HIDDEN,
                                      // What scrolls isn't squeezed.
                                      .flags = SPFX_UI_PASSTHROUGH | SPFX_UI_SCROLL_X});
  for (int i = 0; i + 1 < count; i++) {
    spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = forms[i],
                                       .text = forms[i],
                                       .style = style,
                                       .pad_x = pad,
                                       .role = SPFX_UI_ROLE_HIDDEN,
                                       .flags = SPFX_UI_TABULAR | SPFX_UI_PASSTHROUGH,
                                       .fade = 1});
    float width = spfx_ui_rect_of(l->ui, spfx_ui_last_id(l->ui)).w;
    if (width <= 0) known = false;
    if (fits < 0 && width > 0 && width <= room) fits = i;
  }
  spfx_ui_end(l->ui);
  if (known) return forms[fits < 0 ? count - 1 : fits];
  spfx_ui_invalidate(l->ui, l->screen);
  return text;
}

// ---- Rows ----

// The saved value of a row that nothing was tried on, while the game runs, where it differs from what is
// there now: an empty cell means "the same". Only the game has changed it then, so it is muted, and there is
// nothing to keep or to take back.
static void saved_value(look *l, const look_prop *p, columns c) {
  bool mixed = false;
  const void *saved = ses_property_saved(l->ses, &p->p, &mixed);
  if (!saved) return; // Made or added by the game.
  // Before any words are made, which for a file means going through all of the project's. What pointed at a
  // thing that the game has removed is as empty here as what points at nothing.
  if (!mixed && !p->mixed && p->value && p->p.info->kind != SPFX_KIND_ENTITY &&
      ses_property_same(&p->p, saved, p->value))
    return;
  const char *text = mixed ? LOOK_DIFFERENT : look_formatted_saved(l, &p->p, saved);
  const char *now = p->mixed ? LOOK_DIFFERENT : look_formatted(l, &p->p, p->value);
  if (!strcmp(text, now)) return; // As they are written: a difference nobody can see is none.
  spfx_ui_label(l->ui, fitting(l, p, text, SPFX_UI_STYLE_MUTED, c.pad, c.other),
                &(spfx_ui_box){.id = "saved",
                               .style = SPFX_UI_STYLE_MUTED,
                               .pad_x = c.pad,
                               .width = SPFX_UI_GROW,
                               .flags = SPFX_UI_TABULAR,
                               .tip = text});
}

// The tried one, or the saved one while the game runs: a click goes back to it, and the check mark beside it
// keeps what is new. What the game made has nothing saved, only what it had before the change.
static void tried_value(look *l, size_t prop, columns col) {
  const look_prop *p = &l->props[prop];
  bool mixed = false;
  const void *saved = p->live ? ses_property_saved(l->ses, &p->p, &mixed) : NULL;
  const char *other = p->other, *tip = look_discard_tip(l, p, false);
  if (saved) {
    other = mixed ? LOOK_DIFFERENT : look_formatted_saved(l, &p->p, saved);
    tip = mixed ? "Go back to the saved values" : look_text(l, "Go back to the saved value: %s", other);
  }
  uint16_t style = l->classes[p->live ? LOOK_CELL : LOOK_CELL_CHANGED];
  float room = col.other - col.keep - BAR_ROOM;
  if (spfx_ui_button(l->ui, fitting(l, p, other, style, col.pad, room),
                     &(spfx_ui_box){.id = "back",
                                    .label = tip,
                                    .tip = tip, // With the value, which may be cut here.
                                    .style = style,
                                    .pad_x = col.pad,
                                    // No wider than its words, which a button has in its middle.
                                    .width = {.kind = SPFX_UI_SIZE_FIT, .max = room},
                                    .flags = SPFX_UI_TABULAR}))
    look_ask_row(l, saved ? LOOK_DO_RESTORE : LOOK_DO_DISCARD, prop);
  look_space(l);
  if (spfx_ui_button(l->ui, NULL,
                     &(spfx_ui_box){.id = "keep",
                                    .label = "Keep",
                                    .tip = look_keep_tip(l, p),
                                    .icon = SPFX_UI_ICON_CHECK,
                                    .style = SPFX_UI_STYLE_QUIET,
                                    .pad_x = SPFX_UI_PT(2),
                                    .width = SPFX_UI_PT(col.keep),
                                    .text_align = SPFX_UI_CENTER,
                                    .flags = p->cannot_keep ? SPFX_UI_DISABLED : 0}))
    look_ask_row(l, LOOK_DO_KEEP, prop);
  look_gap(l, BAR_ROOM);
}

static void other_cell(look *l, size_t prop, columns c) {
  const look_prop *p = &l->props[prop];
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "other",
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .width = SPFX_UI_PT(c.other),
                                      .height = SPFX_UI_GROW});
  if (p->tuned)
    tried_value(l, prop, c);
  else if (l->play != SES_EDITING)
    saved_value(l, p, c);
  spfx_ui_end(l->ui);
}

// The room beside the words of a cell. A box to tick and a colour stand in none, and begin where the words
// above and below them do; the label gets that room, which the longest one needs in a narrow panel.
static float no_cell(const look *l, const look_prop *p) {
  bool bare = p->p.info->kind == SPFX_KIND_BOOL || p->p.info->kind == SPFX_KIND_COLOR;
  return bare && p->p.info->count == 1 ? spfx_ui_points(l->ui, SPFX_UI_N_SPACE_S) : 0;
}

// A place is half as wide again as its own column while nobody plays and nothing is tried, which is about
// four fifths of the empty second one. Three numbers with their letters need it, and each gets as much room
// as one of two in the rows below, so that they line up.
static bool goes_on(const look *l, const look_prop *p) {
  return p->p.info->kind == SPFX_KIND_VEC3 && p->p.info->count == 1 && l->play == SES_EDITING &&
         !l->tried_count;
}

static void table_row(look *l, size_t prop, columns c) {
  const look_prop *p = &l->props[prop];
  bool wide = goes_on(l, p);
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = p->p.key,
                                      .label = p->p.label,
                                      .role = SPFX_UI_ROLE_GROUP,
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .style = p->tuned ? l->classes[LOOK_CHANGED] : 0,
                                      .width = SPFX_UI_GROW,
                                      .height = LOOK_TOKEN(ROW_H)});
  look_value_ways(l, p);
  look_set_mark(l, prop);
  spfx_ui_label(l->ui, p->p.label,
                &(spfx_ui_box){.id = "label",
                               .width = SPFX_UI_PT(c.label - LOOK_MARK_W + no_cell(l, p)),
                               .style = p->set ? 0 : SPFX_UI_STYLE_MUTED,
                               .tip = p->p.doc});
  // The table stays where it is scrolled to when something else is chosen, but its fields are other ones:
  // what is being typed was meant for the thing before.
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "now",
                                      .key = look_chosen_key(l),
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .width = wide ? SPFX_UI_PT(c.now * 1.5f) : SPFX_UI_GROW});
  look_value(l, p, LOOK_IN_CELL);
  spfx_ui_end(l->ui);
  // While nothing stands there, the name of a file that is gone may use the empty column: it is what to look
  // for.
  if (!wide && (p->tuned || l->play != SES_EDITING || !look_file_gone(l, p))) other_cell(l, prop, c);
  spfx_ui_end(l->ui);
  spfx_ui_separator(l->ui);
}

// The band with a component's name lies at the top of the table while a row of its component is in view. The
// hairline under it goes with it.
static void section(look *l, const look_section *s, columns c) {
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "section",
                                      .key = s->type,
                                      .label = s->name,
                                      .role = SPFX_UI_ROLE_GROUP,
                                      .width = SPFX_UI_GROW});
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "band",
                                      .style = l->classes[LOOK_BAND],
                                      .flags = SPFX_UI_STICKY,
                                      .width = SPFX_UI_GROW});
  look_section_name(l, s);
  spfx_ui_separator(l->ui);
  spfx_ui_end(l->ui);
  for (size_t p = s->first; p < s->first + s->count; p++) table_row(l, p, c);
  spfx_ui_end(l->ui);
  look_part_seen(l, s->type);
}

// A scene has no values of its own, so there are none to show: what is in it, and where to begin.
static void nothing_chosen(look *l) {
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "nothing",
                                      .width = SPFX_UI_GROW,
                                      .gap = LOOK_TOKEN(SPACE_S),
                                      .pad_x = SPFX_UI_PT(LOOK_MARK_W),
                                      .pad_y = LOOK_TOKEN(SPACE_M)});
  size_t things = l->node_count - 1;
  if (things) {
    spfx_ui_label(l->ui, things == 1 ? "1 thing" : look_text(l, "%zu things", things),
                  &(spfx_ui_box){.id = "things", .style = SPFX_UI_STYLE_MUTED});
    spfx_ui_label(
        l->ui, "Choose something in the scene or in the outline to see its values.",
        &(spfx_ui_box){
            .id = "how", .style = SPFX_UI_STYLE_MUTED, .flags = SPFX_UI_WRAP, .width = SPFX_UI_GROW});
  }
  look_start_with(l);
  spfx_ui_end(l->ui);
}

void look_bench_table(look *l, float width) {
  columns c = columns_of(width);
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "right",
                                      .label = "Properties",
                                      .style = l->classes[LOOK_SIDE],
                                      .width = SPFX_UI_PT(width),
                                      .height = SPFX_UI_GROW});
  head(l, c, width);
  spfx_ui_begin(l->ui,
                &(spfx_ui_box){
                    .id = "table", .flags = SPFX_UI_SCROLL_Y, .width = SPFX_UI_GROW, .height = SPFX_UI_GROW});
  if (!l->chosen_count) nothing_chosen(l);
  for (size_t i = 0; i < l->section_count; i++) section(l, &l->sections[i], c);
  // The components of a running game are its own.
  if (l->chosen_count && l->play == SES_EDITING) look_add_part(l, SPFX_UI_STYLE_QUIET);
  spfx_ui_end(l->ui);
  spfx_ui_end(l->ui);
}
