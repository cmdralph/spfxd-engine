// Canvas: the game is the window. Everything else appears beside what it is about and leaves again
// (docs/design/canvas.md).
#include "look/parts.h"

#define MARGIN    16.0f
#define PILL_H    40.0f
#define PILL_PLAY 120.0f // The same while playing, when only "Playing a copy" and the problems are beside it.
#define PILL_SIDE 256.0f // Both halves of the pill are as wide, so that Play stands in the window's middle.
#define CLEAR     12.0f  // Between the card and the outline of what it is about.
#define LEAST     360.0f // A card that is lower than this shows too little of what it is for.
#define CARD_W    304.0f
#define OUTLINE_W 264.0f
#define BAR_WIDE  440.0f
#define FOLDED    3 // From so many tried values on, the bar shows only their number.

static spfx_ui_box floating(look *l, const char *id, const char *label, float width) {
  return (spfx_ui_box){.id = id,
                       .label = label,
                       .style = l->classes[LOOK_FLOAT],
                       .width = width > 0 ? SPFX_UI_PT(width) : (spfx_ui_size){0},
                       .flags = SPFX_UI_CLICKABLE, // Its ground is no part of the scene behind it.
                       .role = SPFX_UI_ROLE_GROUP};
}

// ---- The pill ----

static void pill(look *l) {
  spfx_ui_box box = floating(l, "pill", "Tools", 0);
  box.layout = SPFX_UI_ROW;
  box.align = SPFX_UI_CENTER;
  box.pad_x = LOOK_TOKEN(SPACE_S);
  box.height = SPFX_UI_PT(PILL_H);
  box.anchor = SPFX_UI_BOTTOM;
  box.offset = (spfx_vec2){0, -MARGIN};
  bool editing = l->play == SES_EDITING;
  spfx_ui_begin(l->ui, &box);

  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "before",
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_XS),
                                      .width = SPFX_UI_PT(editing ? PILL_SIDE : PILL_PLAY)});
  if (editing) {
    look_icon_button(l, SPFX_UI_ICON_OUTLINE, NULL, LOOK_DO_LIST, l->outline_open);
    look_scene_name(l, 104);
    look_unsaved_dot(l);
    look_space(l);
    look_add_button(l);
    look_history(l);
    look_gap(l, 4); // As much as there is on its other side.
  } else {
    look_gap(l, 4);
    spfx_ui_label(l->ui, "Playing a copy", &(spfx_ui_box){.id = "copy", .style = SPFX_UI_STYLE_MUTED});
  }
  spfx_ui_end(l->ui);

  look_transport(l, false, true);

  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "after",
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_XS),
                                      .width = SPFX_UI_PT(editing ? PILL_SIDE : PILL_PLAY - 60)});
  look_gap(l, 4);
  if (l->trouble_count &&
      spfx_ui_button(l->ui, look_text(l, "%zu", l->trouble_count),
                     &(spfx_ui_box){.id = "problems",
                                    .label = look_text(l, "%zu problems", l->trouble_count),
                                    .tip = look_tip(l, LOOK_DO_PROBLEM, "Show the next problem"),
                                    .icon = SPFX_UI_ICON_PROBLEM,
                                    .style = SPFX_UI_STYLE_QUIET}))
    look_ask(l, LOOK_DO_PROBLEM, 0);
  look_space(l);
  if (editing) {
    look_snap(l, false);
    look_icon_button(l, SPFX_UI_ICON_GRID, NULL, LOOK_DO_GRID, l->grid);
    look_zoom(l);
    look_scene_more(l);
  }
  spfx_ui_end(l->ui);
  spfx_ui_end(l->ui);
  look_cover(l);
  l->low = MARGIN + PILL_H;
}

// ---- Tried values ----

// What the card shows is kept or discarded there, beside its value. The bar has the rest: other things'
// values, and all of them when nothing is chosen.
static void changes(look *l) {
  size_t *rest = look_keep(l, (l->tried_count + 1) * sizeof(*rest)), count = 0;
  for (size_t i = 0; i < l->tried_count; i++)
    if (!look_form_shows_tried(l, !l->all_open, i)) rest[count++] = i;
  if (!count) return;
  bool others = count < l->tried_count;
  spfx_ui_box box = floating(l, "changes", "Tried while playing", BAR_WIDE);
  box.anchor = SPFX_UI_BOTTOM;
  box.offset = (spfx_vec2){0, -(MARGIN + PILL_H + 8)};
  box.pad_x = LOOK_TOKEN(SPACE_M);
  box.pad_y = LOOK_TOKEN(SPACE_XS);
  spfx_ui_begin(l->ui, &box);
  bool folded = count >= FOLDED;
  if (folded) {
    spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "all",
                                        .layout = SPFX_UI_ROW,
                                        .align = SPFX_UI_CENTER,
                                        .gap = LOOK_TOKEN(SPACE_S),
                                        .width = SPFX_UI_GROW,
                                        .height = LOOK_TOKEN(ROW_H)});
    if (spfx_ui_button(
            l->ui, look_text(l, others ? "%zu more values tried" : "%zu values tried", count),
            &(spfx_ui_box){.id = "open",
                           .icon = l->strip_open ? SPFX_UI_ICON_CHEVRON_DOWN : SPFX_UI_ICON_CHEVRON_RIGHT,
                           .style = SPFX_UI_STYLE_QUIET}))
      l->strip_open = !l->strip_open;
    look_space(l);
    if (spfx_ui_button(l->ui, "Discard all", &(spfx_ui_box){.style = SPFX_UI_STYLE_QUIET}))
      look_ask(l, LOOK_DO_DISCARD_ALL, 0);
    if (spfx_ui_button(l->ui, "Keep all", NULL)) look_ask(l, LOOK_DO_KEEP_ALL, 0);
    spfx_ui_end(l->ui);
  }
  if (!folded || l->strip_open)
    for (size_t i = 0; i < count; i++) look_change(l, rest[i], true);
  spfx_ui_end(l->ui);
  look_cover(l);
  l->low = fmaxf(l->low, MARGIN + PILL_H + 8 + spfx_ui_rect_of(l->ui, spfx_ui_last_id(l->ui)).h);
}

// A script that can't be read, for example. What is wrong with a thing stands on its card.
static void trouble(look *l) {
  if (l->chosen_count) l->trouble_open = false;
  size_t at = 0;
  while (at < l->problem_count && l->problems[at].key != l->seen_problem) at++;
  if (!l->trouble_open || at == l->problem_count) return;
  spfx_ui_box box = floating(l, "trouble", "What is wrong", BAR_WIDE);
  box.anchor = SPFX_UI_BOTTOM;
  box.offset = (spfx_vec2){0, -(l->low + 8)};
  box.pad_x = box.pad_y = LOOK_TOKEN(SPACE_M);
  spfx_ui_begin(l->ui, &box);
  look_problem(l, at, true);
  spfx_ui_end(l->ui);
  look_cover(l);
  l->low += 8 + spfx_ui_rect_of(l->ui, spfx_ui_last_id(l->ui)).h;
}

// ---- The outline ----

// How many rows show below a node, or `most` if there are more, so that a large scene isn't counted.
static size_t open_rows(const look *l, const look_node *n, size_t most) {
  size_t rows = 0;
  for (uint32_t i = 0; i < n->shown && rows < most; i++) {
    const look_node *child = look_child(l, n, i);
    rows++;
    if (child->shown && spfx_ui_tree_is_open(l->tree, child->id)) rows += open_rows(l, child, most - rows);
  }
  return rows;
}

static void outline(look *l) {
  if (!l->outline_open) return;
  float row = spfx_ui_points(l->ui, SPFX_UI_N_ROW_H);
  float most = fmaxf(l->scene.h - 2 * MARGIN - row - 24, 0);
  float wanted = row * (float)open_rows(l, l->nodes, (size_t)(most / row) + 1) + 8;
  if (wanted < row * 3) wanted = row * 3;
  spfx_ui_box box = floating(l, "outline", "Outline", OUTLINE_W);
  box.offset = (spfx_vec2){MARGIN, MARGIN};
  box.pad_x = box.pad_y = LOOK_TOKEN(SPACE_S);
  box.gap = LOOK_TOKEN(SPACE_XS);
  spfx_ui_begin(l->ui, &box);
  look_filter(l);
  look_outline(l, &(spfx_ui_box){.width = SPFX_UI_GROW, .height = SPFX_UI_PT(wanted < most ? wanted : most)});
  spfx_ui_end(l->ui);
  look_cover(l);
}

// ---- The card ----

static float clamped(float v, float lo, float hi) {
  return v > hi && hi >= lo ? hi : v < lo ? lo : v;
}

// How much a card at this place would hide, in things: a small one that vanishes weighs as much as a large
// one. The last jumps count too, and what the card is about most of all.
static float hidden_by(look *l, spfx_rect card, const ses_thing_shape *things, size_t count) {
  float k = look_scene_pixels(l).w / l->scene.w, hidden = 0;
  for (size_t i = 0; i < count; i++) {
    spfx_rect r = things[i].bounds;
    if (r.w >= l->scene.w * 0.7f || r.w * r.h <= 0) continue; // A backdrop is behind everything.
    float w = fminf(r.x + r.w, card.x + card.w) - fmaxf(r.x, card.x);
    float h = fminf(r.y + r.h, card.y + card.h) - fmaxf(r.y, card.y);
    if (w <= 0 || h <= 0) continue;
    hidden += w * h / (r.w * r.h) * (look_node_id(things[i].item) == look_node_id(l->chosen) ? 20 : 1);
  }
  for (int run = 0; run < 2; run++) {
    size_t length = ses_view_trail(l->ses, run, NULL, 0);
    spfx_vec2 *points = look_keep(l, (length + 1) * sizeof(*points));
    size_t got = ses_view_trail(l->ses, run, points, length);
    for (size_t i = 0; i < length && i < got; i++) {
      float x = points[i].x / k - card.x, y = points[i].y / k - card.y;
      if (x > 0 && y > 0 && x < card.w && y < card.h) hidden += 4 / (float)length;
    }
  }
  return hidden;
}

static bool touches(spfx_rect a, spfx_rect b, float room) {
  return a.x < b.x + b.w + room && b.x < a.x + a.w + room && a.y < b.y + b.h + room && b.y < a.y + a.h + room;
}

// How high a card at this place may be above what it is about. 0: nothing is below it, or too little is left.
static float room_above(spfx_vec2 at, spfx_rect thing, float high) {
  bool below = at.x < thing.x + thing.w + CLEAR && thing.x < at.x + CARD_W + CLEAR;
  float room = thing.y - CLEAR - at.y;
  return below && room >= fminf(LEAST, high) ? room : 0;
}

// Where the card opens: beside the thing or in a corner, whichever hides least. A place that touches the
// thing itself is taken only if every place does, and above the thing the card ends early and scrolls. It is
// asked once. After that the card stays, whatever runs, grows or moves, because a hand goes back to where a
// thing was.
static void place_card(look *l, uint64_t now, spfx_vec2 size) {
  look_card *card = &l->card;
  if (card->placed && l->card_for == now) return;
  l->card_for = now;
  card->placed = true;
  card->most = 0;
  if (card->moved) return;
  float left = l->outline_open ? MARGIN + OUTLINE_W + MARGIN : MARGIN, right = l->scene.w - CARD_W - MARGIN;
  float high = size.y + spfx_ui_points(l->ui, SPFX_UI_N_ROW_H); // A tried value takes a line.
  float lowest = fmaxf(MARGIN, l->scene.h - high - 2 * MARGIN - PILL_H);
  spfx_vec2 places[6] = {{right, MARGIN}, {left, MARGIN}, {right, lowest}, {left, lowest}};
  int count = 4;
  spfx_rect thing;
  bool seen = l->play == SES_EDITING && look_chosen_rect(l, &thing);
  if (seen) {
    float level = clamped(thing.y, MARGIN, lowest);
    places[count++] = (spfx_vec2){thing.x + thing.w + MARGIN, level};
    places[count++] = (spfx_vec2){thing.x - MARGIN - CARD_W, level};
  }
  size_t known;
  const ses_thing_shape *things = look_things(l, &known);
  float best = INFINITY;
  for (int i = 0; i < count; i++) {
    if (places[i].x < left || places[i].x > right) continue;
    float most = seen ? room_above(places[i], thing, high) : 0, room = most > 0 ? fminf(most, high) : high;
    spfx_rect there = {places[i].x, places[i].y, CARD_W, room};
    float cost = hidden_by(l, there, things, known) + 2 * (high - room) / high;
    if (seen && touches(there, thing, CLEAR)) cost += 1000;
    if (i == 2 || i == 3) cost += 0.3f; // The eye looks for it at the top.
    // In the middle it would cut the picture in two, and lie where the game goes on.
    cost += 4 * fminf(places[i].x - MARGIN, right - places[i].x) / l->scene.w;
    // Between places that hide as much, the nearest one.
    if (seen) cost += 0.5f * fabsf(places[i].x + CARD_W / 2 - thing.x - thing.w / 2) / l->scene.w;
    if (cost >= best) continue;
    best = cost;
    card->at = places[i];
    card->most = most;
  }
}

// Its place is remembered as it was chosen, also in a larger window, and only shown further in. So it is back
// where it was once there is room again.
static spfx_vec2 in_view(const look *l, spfx_vec2 at) {
  float edge = l->card.moved ? 0 : MARGIN, foot = l->card.moved ? 0 : 2 * MARGIN + PILL_H;
  return (spfx_vec2){clamped(at.x, edge, fmaxf(l->scene.w - CARD_W - edge, edge)),
                     clamped(at.y, edge, fmaxf(l->scene.h - l->card_size.y - foot, edge))};
}

static void card_head(look *l) {
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "head",
                                      .label = l->title,
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_XS),
                                      .width = SPFX_UI_GROW,
                                      .height = SPFX_UI_PT(32),
                                      .flags = SPFX_UI_CLICKABLE,
                                      .cursor = SPFX_UI_CURSOR_MOVE});
  look_gap(l, 0);
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "kind",
                                     .icon = look_title_icon(l),
                                     .style = SPFX_UI_STYLE_MUTED,
                                     .role = SPFX_UI_ROLE_HIDDEN});
  look_gap(l, 0);
  spfx_ui_signal name = look_name(l, l->classes[LOOK_STRONG], false);
  look_off_word(l);
  look_thing_more(l);
  spfx_ui_end(l->ui);
  spfx_ui_signal s = spfx_ui_get_signal(l->ui, spfx_ui_last_id(l->ui));
  if (s.pressed || name.pressed) l->card.grabbed = in_view(l, l->card.at);
  spfx_vec2 drag = name.dragging ? name.drag : s.drag; // The name moves the card like the rest of the header.
  if (s.dragging || name.dragging) {
    l->card.moved = true;
    l->card.most = 0;
    l->card.at = in_view(l, (spfx_vec2){l->card.grabbed.x + drag.x, l->card.grabbed.y + drag.y});
  }
  if (s.double_clicked) l->card.moved = l->card.placed = false;
}

static void card(look *l) {
  if (!l->chosen_count) l->card_for = 0;
  if (!l->chosen_count || l->scene.w <= 0) return;
  uint64_t now = look_node_id(l->chosen) + l->chosen_count;
  spfx_vec2 size = l->card_size;
  bool known = l->card_for == now && l->card.placed;
  if (known || size.y > 0) place_card(l, now, size);
  bool carrying =
      l->scene_held && l->grab != SES_GRAB_NONE && l->grab != SES_GRAB_PAN && l->play == SES_EDITING;

  spfx_ui_box box = floating(l, "card", l->title, CARD_W);
  box.key = now;
  box.offset = in_view(l, l->card.at);
  box.pad_x = box.pad_y = LOOK_TOKEN(SPACE_S);
  // Until its height is known it can't be placed, and while the thing is carried it would be in the way.
  bool cut_next = !known && l->card.most > 0; // It gets its height with the next frame.
  box.fade = carrying || size.y <= 0 || cut_next ? 1 : 0;
  spfx_ui_begin(l->ui, &box);
  card_head(l);
  for (size_t i = 0; i < l->problem_count; i++) {
    const ses_problem *p = &l->problems[i];
    if (p->severity == SPFX_NOTE || !p->item.id.value || p->item.id.value != l->chosen.id.value) continue;
    spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "trouble",
                                        .key = p->key,
                                        .style = l->classes[LOOK_TROUBLE],
                                        .width = SPFX_UI_GROW,
                                        .pad_x = LOOK_TOKEN(SPACE_S),
                                        .pad_y = LOOK_TOKEN(SPACE_S)});
    look_problem(l, i, false);
    spfx_ui_end(l->ui);
    look_gap(l, 8);
  }
  float rest = fmaxf(l->card.rest, 80);
  spfx_ui_size high = {.kind = SPFX_UI_SIZE_FIT, .max = fmaxf(l->scene.h - 3 * MARGIN - PILL_H - rest, 48)};
  // Not in the first frame, which finds out how high it would like to be.
  if (known && l->card.most > 0) high.max = fminf(high.max, fmaxf(l->card.most - rest, 48));
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "body", .layout = SPFX_UI_STACK, .width = SPFX_UI_GROW});
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "values",
                                      .flags = SPFX_UI_SCROLL_Y,
                                      .width = SPFX_UI_GROW,
                                      .height = high,
                                      .gap = LOOK_TOKEN(SPACE_S)});
  look_form(l, !l->all_open);
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "end", .width = SPFX_UI_GROW, .role = SPFX_UI_ROLE_HIDDEN});
  spfx_rect end = spfx_ui_rect_of(l->ui, spfx_ui_last_id(l->ui));
  spfx_ui_end(l->ui);
  spfx_rect values = spfx_ui_rect_of(l->ui, spfx_ui_last_id(l->ui));
  if (end.y > values.y + values.h + 1) look_goes_on(l);
  spfx_ui_end(l->ui);
  // Under the values and not among them, so that it is in view however low the card is.
  spfx_ui_begin(
      l->ui,
      &(spfx_ui_box){.id = "foot", .layout = SPFX_UI_ROW, .align = SPFX_UI_CENTER, .width = SPFX_UI_GROW});
  if (spfx_ui_button(l->ui, l->all_open ? "Only what matters" : look_text(l, "All %zu values", l->prop_count),
                     &(spfx_ui_box){.id = "all", .style = SPFX_UI_STYLE_QUIET, .pad_x = SPFX_UI_PT(14)}))
    l->all_open = !l->all_open;
  look_space(l);
  if (l->play == SES_EDITING) look_add_part(l, SPFX_UI_STYLE_QUIET);
  spfx_ui_end(l->ui);
  spfx_ui_end(l->ui);
  look_cover(l);

  spfx_rect r = spfx_ui_rect_of(l->ui, spfx_ui_last_id(l->ui));
  bool grew = fabsf(r.h - l->card_size.y) > 0.5f;
  l->card_size = (spfx_vec2){r.w, r.h};
  if (r.h > 0) l->card.rest = r.h - values.h;
  if (r.h <= 0 || cut_next)
    spfx_ui_invalidate(l->ui, l->screen); // Just opened: it shows once it is measured.
  if (!grew) return;
  // Once more with the height it turned out to have, still inside the window.
  if (!known) l->card.placed = false;
  spfx_ui_invalidate(l->ui, l->screen);
}

void look_canvas(look *l) {
  look_scene(l, &(spfx_ui_box){.width = SPFX_UI_GROW, .height = SPFX_UI_GROW});
  outline(l); // Before the card, so that Tab gets there first.
  card(l);
  pill(l);
  changes(l);
  trouble(l);
}
