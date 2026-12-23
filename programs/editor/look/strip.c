// The strip at the bottom of the Workbench: closed, the latest problem in one line; open, a list of problems
// and of what scripts printed, the newest on top. Its rows are all one height, so that a list of thousands
// builds only those in view. A problem takes a second one for what to do about it.
#include "look/parts.h"

#define HEAD_H   26.0f
#define RULE_H   12.0f // The line between the number of problems and the newest of them.
#define SIGN_W   48.0f // The column of the signs and of the times.
#define BAR_ROOM 10.0f // For the scroll bar, so that the places don't lie under it.

typedef enum part {
  SAID,    // A problem's sentence, or a note's.
  REMEDY,  // Under it, what to do and the way out.
  PRINTED, // A line that a script printed.
  PLAYED   // Under everything of a play, when it began.
} part;

typedef struct line {
  uint32_t problem; // Into look.problems.
  uint8_t part;
} line;

typedef struct lines {
  const look *l;
  const line *line;
} lines;

// The newest that is no printed line, or NULL.
static const ses_problem *latest(const look *l) {
  for (size_t i = l->problem_count; i-- > 0;)
    if (l->problems[i].severity != SPFX_NOTE) return &l->problems[i];
  return NULL;
}

// What the closed strip says: the newest problem, or the one that "Next problem" went to for as long as its
// thing is chosen and nothing new has happened.
static const ses_problem *in_question(look *l) {
  const ses_problem *newest = latest(l);
  if (!l->problem_open || l->chosen_count != 1 || look_unseen(l)) return newest;
  for (size_t i = 0; i < l->problem_count; i++)
    if (l->problems[i].key == l->problem_open && look_about_chosen(l, &l->problems[i]))
      return &l->problems[i];
  return newest;
}

// ---- Words ----

static const char *counted(look *l, size_t count, const char *one, const char *many) {
  return look_text(l, "%zu %s", count, count == 1 ? one : many);
}

static const char *head_words(look *l) {
  size_t printed = l->printed_count;
  const char *problems = l->trouble_count ? counted(l, l->trouble_count, "problem", "problems") : NULL;
  const char *prints = printed ? counted(l, printed, "printed line", "printed lines") : NULL;
  if (problems && prints) return look_text(l, "%s, %s", problems, prints);
  return problems ? problems : prints ? prints : "No problems";
}

// ---- Parts of a row ----

// Words on one line, cut where the row ends, with all of them in the tooltip then. What tells that they are
// cut is the room behind them, which is gone, so the row remembers it from the build before.
static void words_of(look *l, spfx_ui_id row, const char *id, const char *text, uint16_t style) {
  const bool *cut = spfx_ui_state(l->ui, row, sizeof(*cut));
  spfx_ui_label(l->ui, text, &(spfx_ui_box){.id = id, .style = style, .tip = cut && *cut ? text : NULL});
}

// The room behind them, up to what stands at the row's right end.
static void rest_of(look *l, spfx_ui_id row) {
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "rest", .width = SPFX_UI_GROW, .role = SPFX_UI_ROLE_HIDDEN});
  spfx_rect room = spfx_ui_rect_of(l->ui, spfx_ui_last_id(l->ui));
  bool *cut = spfx_ui_state(l->ui, row, sizeof(*cut));
  if (cut) *cut = room.x > 0 && room.w < 0.5f;
}

// The place as a link, at the right end. Plain words if there is nowhere to go.
static void place(look *l, const ses_problem *p, size_t index) {
  if (!p->where || !p->where[0]) return;
  const look_node *thing = look_node_of(l, look_node_id(p->item));
  // In a box of its own, because a row takes what happens to its own boxes as meant for itself.
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "place", .layout = SPFX_UI_ROW, .align = SPFX_UI_CENTER});
  float small = spfx_ui_points(l->ui, SPFX_UI_N_TEXT_S);
  if (!p->goes)
    spfx_ui_label(l->ui, p->where, &(spfx_ui_box){.id = "where", .style = l->classes[LOOK_SMALL]});
  else if (spfx_ui_button(
               l->ui, p->where,
               &(spfx_ui_box){
                   .id = "go",
                   // Said as where any problem's way leads: "Show Signpost", "Open fox.luau".
                   .label = look_text(l, thing ? "Show %s" : "Open %s", thing ? thing->row.name : p->where),
                   .style = SPFX_UI_STYLE_LINK,
                   .text_size = small}))
    look_ask(l, LOOK_DO_GO, index);
  spfx_ui_end(l->ui);
}

// "× 12". In a box of its own, so that it is the line's words that give way, not the number.
static void count(look *l, const ses_problem *p) {
  if (p->count <= 1) return;
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "times", .layout = SPFX_UI_ROW});
  spfx_ui_label(l->ui, look_text(l, "× %d", p->count),
                &(spfx_ui_box){.id = "count", .style = l->classes[LOOK_SMALL], .flags = SPFX_UI_TABULAR});
  spfx_ui_end(l->ui);
}

static void sign_column(look *l, spfx_ui_icon icon, uint16_t style) {
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "sign",
                                     .icon = (uint8_t)icon,
                                     .style = style,
                                     .width = SPFX_UI_PT(SIGN_W),
                                     .role = SPFX_UI_ROLE_HIDDEN});
}

// ---- The rows ----

static void said(look *l, spfx_ui_id row, const ses_problem *p, size_t index) {
  bool note = p->severity == SPFX_NOTE;
  sign_column(l, note ? SPFX_UI_ICON_INFO : SPFX_UI_ICON_PROBLEM,
              note ? SPFX_UI_STYLE_MUTED : l->classes[LOOK_ALARM]);
  words_of(l, row, "what", p->what, note ? SPFX_UI_STYLE_MUTED : 0);
  count(l, p);
  rest_of(l, row);
  place(l, p, index);
}

static void remedy(look *l, spfx_ui_id row, const ses_problem *p, size_t index) {
  look_gap(l, SIGN_W);
  if (p->hint) words_of(l, row, "hint", p->hint, SPFX_UI_STYLE_MUTED);
  if (p->fix && l->play == SES_EDITING) {
    spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "ways", .layout = SPFX_UI_ROW, .align = SPFX_UI_CENTER});
    if (spfx_ui_button(l->ui, p->fix, &(spfx_ui_box){.id = "fix"})) look_ask(l, LOOK_DO_FIX, index);
    spfx_ui_end(l->ui);
  }
  rest_of(l, row);
}

static void printed(look *l, spfx_ui_id row, const ses_problem *p, size_t index) {
  spfx_ui_label(l->ui, look_text(l, "%.1f s", p->time),
                &(spfx_ui_box){.id = "time",
                               .style = l->classes[LOOK_SMALL],
                               .width = SPFX_UI_PT(SIGN_W),
                               .flags = SPFX_UI_TABULAR});
  words_of(l, row, "what", p->what, SPFX_UI_STYLE_MUTED);
  count(l, p);
  rest_of(l, row);
  place(l, p, index);
}

static void played(look *l) {
  int minutes = ses_played_at(l->ses);
  spfx_ui_label(l->ui, look_text(l, "Played at %02d:%02d", minutes / 60, minutes % 60),
                &(spfx_ui_box){.id = "played", .style = l->classes[LOOK_SMALL], .flags = SPFX_UI_TABULAR});
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "across", .width = SPFX_UI_GROW});
  spfx_ui_separator(l->ui);
  spfx_ui_end(l->ui);
}

// ---- The one that "Next problem" went to ----

// The ground of its rows, for the drawing.
typedef struct ground {
  float beside;     // From the row's content to the row's own edges.
  bool top, bottom; // Whether it is the first of the problem's rows, and the last.
  bool edges;       // High contrast: a fill alone must not be all that tells it apart.
} ground;

static void draw_ground(spfx_ui_draw *draw, spfx_rect r, void *user) {
  const ground *g = user;
  spfx_color line = spfx_ui_draw_color(draw, SPFX_UI_C_DANGER);
  float x0 = r.x - g->beside, x1 = r.x + r.w + g->beside, y1 = r.y + r.h;
  spfx_ui_draw_rect(draw, (spfx_rect){x0, r.y, x1 - x0, r.h}, spfx_ui_draw_color(draw, SPFX_UI_C_DANGER_WASH),
                    0, 0, line);
  if (!g->edges) return;
  spfx_ui_draw_rect(draw, (spfx_rect){x0, r.y, 1, r.h}, line, 0, 0, line);
  spfx_ui_draw_rect(draw, (spfx_rect){x1 - 1, r.y, 1, r.h}, line, 0, 0, line);
  if (g->top) spfx_ui_draw_rect(draw, (spfx_rect){x0, r.y, x1 - x0, 1}, line, 0, 0, line);
  if (g->bottom) spfx_ui_draw_rect(draw, (spfx_rect){x0, y1 - 1, x1 - x0, 1}, line, 0, 0, line);
}

// Without it, going on from one line in view to the next would change nothing on the screen. What is wrong
// with a thing is in question only as long as that is chosen.
static bool gone_to(const look *l, const line *all, size_t count, size_t at) {
  if (at >= count || !l->problem_open || (all[at].part != SAID && all[at].part != REMEDY)) return false;
  const ses_problem *p = &l->problems[all[at].problem];
  return p->key == l->problem_open && (!look_node_of(l, look_node_id(p->item)) || look_about_chosen(l, p));
}

// ---- The list ----

static uint64_t key_of(void *user, int64_t row) {
  const lines *all = user;
  line at = all->line[row];
  if (at.part == PLAYED) return look_hash("played");
  return all->l->problems[at.problem].key * 4 + at.part;
}

static void add(line *out, size_t *count, size_t problem, part what) {
  out[(*count)++] = (line){.problem = (uint32_t)problem, .part = (uint8_t)what};
}

// Everything of this play and what is wrong now, then the line that says when it began, then what the play
// before printed. The newest comes first in both.
static size_t lay_out(look *l, line *out) {
  size_t count = 0;
  for (size_t i = l->problem_count; i-- > 0;) {
    const ses_problem *p = &l->problems[i];
    if (p->severity == SPFX_NOTE) continue;
    add(out, &count, i, SAID);
    if (p->hint || (p->fix && l->play == SES_EDITING)) add(out, &count, i, REMEDY);
  }
  // Then what was printed, play by play. The line that says when the last one began stands under its lines.
  for (int earlier = 0; earlier < 2; earlier++) {
    for (size_t i = l->problem_count; i-- > 0;) {
      const ses_problem *p = &l->problems[i];
      if (p->printed && p->earlier == (earlier != 0)) add(out, &count, i, PRINTED);
    }
    if (!earlier && l->printed_count && ses_played_at(l->ses) >= 0) add(out, &count, 0, PLAYED);
  }
  // Last, what is only good to know.
  for (size_t i = l->problem_count; i-- > 0;) {
    if (l->problems[i].severity != SPFX_NOTE || l->problems[i].printed) continue;
    add(out, &count, i, SAID);
    if (l->problems[i].hint) add(out, &count, i, REMEDY);
  }
  return count;
}

// The line that "Next problem" has come to is scrolled into view, once.
static void follow(look *l, spfx_ui_id list, const line *all, size_t count) {
  if (!l->strip_reveal) return;
  l->strip_reveal = false;
  for (size_t i = 0; i < count; i++)
    if (all[i].part == SAID && l->problems[all[i].problem].key == l->problem_open) {
      spfx_ui_list_reveal(l->ui, list, (int64_t)i);
      return;
    }
}

static void list(look *l, float height) {
  line *all = look_keep(l, (2 * l->problem_count + 2) * sizeof(*all));
  size_t count = lay_out(l, all);
  if (!count) {
    spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "nothing",
                                        .width = SPFX_UI_GROW,
                                        .height = SPFX_UI_PT(height),
                                        .pad_x = LOOK_TOKEN(SPACE_M),
                                        .pad_y = LOOK_TOKEN(SPACE_S)});
    spfx_ui_label(l->ui, "What goes wrong, and what scripts print, is listed here.",
                  &(spfx_ui_box){.id = "words", .style = SPFX_UI_STYLE_MUTED});
    spfx_ui_end(l->ui);
    return;
  }
  lines *user = look_keep(l, sizeof(*user));
  *user = (lines){l, all};
  float edge = spfx_ui_points(l->ui, SPFX_UI_N_SPACE_M) - spfx_ui_points(l->ui, SPFX_UI_N_SPACE_S);
  spfx_ui_list_begin(
      l->ui, "Problems and printed lines",
      &(spfx_ui_list_desc){.box = {.id = "lines", .height = SPFX_UI_PT(height), .pad_x = SPFX_UI_PT(edge)},
                           .count = (int64_t)count,
                           .key = key_of,
                           .user = user});
  spfx_ui_id id = spfx_ui_last_id(l->ui);
  int64_t row;
  while (spfx_ui_list_next(l->ui, &row)) {
    spfx_ui_id box = spfx_ui_last_id(l->ui);
    spfx_ui_signal signal = spfx_ui_get_signal(l->ui, box);
    line at = all[row];
    const ses_problem *p = at.part == PLAYED ? NULL : &l->problems[at.problem];
    ground *g = NULL;
    if (gone_to(l, all, count, (size_t)row)) {
      g = look_keep(l, sizeof(*g));
      *g = (ground){.beside = spfx_ui_points(l->ui, SPFX_UI_N_SPACE_S),
                    .top = at.part == SAID,
                    .bottom = !gone_to(l, all, count, (size_t)row + 1),
                    .edges = l->prefs.high_contrast};
    }
    spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "row",
                                        .layout = SPFX_UI_ROW,
                                        .align = SPFX_UI_CENTER,
                                        .gap = LOOK_TOKEN(SPACE_XS),
                                        .width = SPFX_UI_GROW,
                                        .height = SPFX_UI_GROW,
                                        .draw = g ? draw_ground : NULL,
                                        .draw_user = g});
    // By the keyboard Tab passes the buttons in the rows by, so a row does what its button does: the one
    // with the fix fixes, any other goes to the place.
    if (p && signal.activated && signal.focus_ring) {
      bool fix = at.part == REMEDY && p->fix && l->play == SES_EDITING;
      if (fix || p->goes) look_ask(l, fix ? LOOK_DO_FIX : LOOK_DO_GO, at.problem);
    }
    switch ((part)at.part) {
    case SAID: said(l, box, p, at.problem); break;
    case REMEDY: remedy(l, box, p, at.problem); break;
    case PRINTED: printed(l, box, p, at.problem); break;
    case PLAYED: played(l); break;
    }
    look_gap(l, BAR_ROOM);
    spfx_ui_end(l->ui);
  }
  spfx_ui_list_end(l->ui);
  follow(l, id, all, count);
}

// ---- The head ----

// A problem in one line. With more than one, how many comes first, where the eye begins, and a line
// keeps it apart from the sentence, which is then in the text's colour.
static void closed_words(look *l, spfx_ui_id row, const ses_problem *shown, bool unseen) {
  uint16_t colour = unseen ? l->classes[LOOK_ALARM] : SPFX_UI_STYLE_MUTED;
  if (l->trouble_count > 1) {
    spfx_ui_label(l->ui, counted(l, l->trouble_count, "problem", "problems"),
                  &(spfx_ui_box){.id = "count", .style = colour, .flags = SPFX_UI_TABULAR});
    // 8 on both sides of it, with the gaps of the row.
    spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "rule",
                                        .layout = SPFX_UI_ROW,
                                        .pad_x = SPFX_UI_PT(8 - spfx_ui_points(l->ui, SPFX_UI_N_SPACE_S)),
                                        .height = SPFX_UI_PT(RULE_H)});
    spfx_ui_separator(l->ui);
    spfx_ui_end(l->ui);
    colour = 0;
  }
  words_of(l, row, "what", shown ? shown->what : "No problems", colour);
  rest_of(l, row);
}

static void head(look *l) {
  const ses_problem *shown = in_question(l);
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "latest",
                                      .label = l->strip_open ? "Close the problems" : "Open the problems",
                                      .role = SPFX_UI_ROLE_BUTTON,
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_S),
                                      .pad_x = LOOK_TOKEN(SPACE_M),
                                      .style = l->classes[LOOK_ROW],
                                      .cursor = SPFX_UI_CURSOR_HAND,
                                      .flags = SPFX_UI_CLICKABLE | SPFX_UI_FOCUSABLE,
                                      .width = SPFX_UI_GROW,
                                      .height = SPFX_UI_PT(HEAD_H)});
  spfx_ui_id row = spfx_ui_last_id(l->ui);
  bool unseen = !l->strip_open && look_unseen(l);
  // The sign keeps its colour while the list is open, so that opening doesn't take it away.
  bool alarmed = unseen || (l->strip_open && l->trouble_count);
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "sign",
                                     .icon = shown ? SPFX_UI_ICON_PROBLEM : SPFX_UI_ICON_CHECK,
                                     .style = alarmed ? l->classes[LOOK_ALARM] : SPFX_UI_STYLE_MUTED,
                                     .role = SPFX_UI_ROLE_HIDDEN});
  if (l->strip_open) {
    spfx_ui_label(l->ui, head_words(l),
                  &(spfx_ui_box){.id = "what", .style = SPFX_UI_STYLE_MUTED, .width = SPFX_UI_GROW});
    if (ses_can_clear_notes(l->ses) &&
        spfx_ui_button(l->ui, "Clear",
                       &(spfx_ui_box){.id = "clear",
                                      .style = SPFX_UI_STYLE_QUIET,
                                      .tip = "Take away the notes and what scripts printed"}))
      l->strip_clear = true;
  } else {
    closed_words(l, row, shown, unseen);
    if (shown) place(l, shown, (size_t)(shown - l->problems)); // "Expected an end" says nothing without it.
    if (shown && shown->fix && l->play == SES_EDITING &&
        spfx_ui_button(l->ui, shown->fix, &(spfx_ui_box){.id = "fix"}))
      look_ask(l, LOOK_DO_FIX, (size_t)(shown - l->problems));
  }
  spfx_ui_leaf(l->ui,
               &(spfx_ui_box){.id = "open",
                              .icon = l->strip_open ? SPFX_UI_ICON_CHEVRON_DOWN : SPFX_UI_ICON_CHEVRON_RIGHT,
                              .style = SPFX_UI_STYLE_MUTED,
                              .role = SPFX_UI_ROLE_HIDDEN});
  // So that the chevron ends where the places of the rows end, which leave room for the scroll bar.
  look_gap(l, BAR_ROOM - spfx_ui_points(l->ui, SPFX_UI_N_SPACE_S));
  spfx_ui_end(l->ui);
  if (!spfx_ui_get_signal(l->ui, row).activated) return;
  l->strip_open = !l->strip_open;
  look_saw_all(l);
  spfx_ui_invalidate(l->ui, l->screen);
}

void look_strip(look *l, float height) {
  spfx_ui_begin(
      l->ui, &(spfx_ui_box){
                 .id = "strip", .label = "Problems", .style = l->classes[LOOK_SIDE], .width = SPFX_UI_GROW});
  head(l);
  if (l->strip_open) {
    look_saw_all(l); // What the list shows has been in front of a person.
    spfx_ui_separator(l->ui);
    list(l, height - HEAD_H - spfx_ui_points(l->ui, SPFX_UI_N_BORDER_W));
  }
  spfx_ui_end(l->ui);
  // Last, because it takes away what the rows above were made of.
  if (l->strip_clear) {
    l->strip_clear = false;
    if (ses_clear_notes(l->ses)) spfx_ui_invalidate(l->ui, l->screen);
  }
}
