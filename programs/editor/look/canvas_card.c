// The card: the values of what is chosen, beside it, pinned to the side, or in a narrow window as a sheet at
// the lower edge. The same box in all three, so a drag goes on when one becomes the other.
#include "look/canvas.h"

#define CLEAR 12.0f  // Between the card and the outline of what it is about.
#define LEAST 360.0f // A card that is lower than this shows too little of what it is for.
// A strip at a side that is narrower than this is lost beside a card. A wider one is a picture by itself.
#define OWN         500.0f
#define SMALL       64.0f  // A thing no larger than this looks like a mistake once the card cuts into it, so
#define CUT         2.0f   // it counts more than one that is gone, and more than a long way for the eye.
#define EDGE        24.0f  // The pointer is this close to the window's edge to pin the card there,
#define PULL        24.0f  // and pulls it this far away to let it float again.
#define CLOSE_LEAST 280.0f // Narrower than this, a thing is better large and partly under the card.
#define SHEET_MOST  0.45f  // Of the window's height.
#define TWO_WIDE    640.0f
#define BUTTONS_W   64.0f // At the end of the header.

enum { SHOWN = 0, CARRIED, AT_X, AT_Y }; // Channels of what is animated in the card's box.

// ---- Where it stands ----

// How much a card at this place would hide, in things: a small one that vanishes weighs as much as a large
// one. The last jumps count too, and what the card is about most of all.
static float hidden_by(look *l, spfx_rect card, const ses_thing_shape *things, size_t count) {
  spfx_rect room = canvas_room(l);
  float k = look_pixels_per_point(l), hidden = 0;
  for (size_t i = 0; i < count; i++) {
    spfx_rect r = things[i].bounds;
    if (r.w >= room.w * 0.7f || r.w * r.h <= 0) continue; // A backdrop is behind everything.
    r.x -= room.x;
    float w = fminf(r.x + r.w, card.x + card.w) - fmaxf(r.x, card.x);
    float h = fminf(r.y + r.h, card.y + card.h) - fmaxf(r.y, card.y);
    if (w <= 0 || h <= 0) continue;
    float part = r.w <= SMALL && r.h <= SMALL ? CUT : w * h / (r.w * r.h);
    hidden += part * (look_node_id(things[i].item) == look_node_id(l->chosen) ? 20 : 1);
  }
  for (int run = 0; run < 2; run++) {
    size_t length = ses_view_trail(l->ses, run, NULL, 0);
    spfx_vec2 *points = look_keep(l, (length + 1) * sizeof(*points));
    size_t got = ses_view_trail(l->ses, run, points, length);
    for (size_t i = 0; i < length && i < got; i++) {
      float x = points[i].x / k - room.x - card.x, y = points[i].y / k - card.y;
      if (x > 0 && y > 0 && x < card.w && y < card.h) hidden += 4 / (float)length;
    }
  }
  return hidden;
}

static bool touches(spfx_rect a, spfx_rect b, float room) {
  return a.x < b.x + b.w + room && b.x < a.x + a.w + room && a.y < b.y + b.h + room && b.y < a.y + a.h + room;
}

// How high a card at this place may become before it reaches what it is about: downwards from its upper edge,
// or upwards where it stands on `foot`. 0: the thing isn't in its way, or less would be left than the card is
// `high` now and than it needs to scroll.
static float room_to(spfx_vec2 at, spfx_rect thing, float high, float foot) {
  if (at.x >= thing.x + thing.w + CLEAR || thing.x >= at.x + CANVAS_CARD_W + CLEAR) return 0;
  float room = foot > 0 ? foot - thing.y - thing.h - CLEAR : thing.y - CLEAR - at.y;
  return room >= fminf(LEAST, high) ? room : 0;
}

typedef struct about { // The things that the card is about, asked for once: there may be thousands.
  const spfx_rect *things;
  size_t count;
} about;

static about about_chosen(look *l) {
  about a;
  a.things = look_chosen_rects(l, &a.count);
  return a;
}

// Whether a card at this place would lie over any of them, or closer to one than `room`.
static bool lies_over(const look *l, const about *a, spfx_rect card, float room) {
  card.x += canvas_room(l).x;
  for (size_t i = 0; i < a->count; i++)
    if (touches(card, a->things[i], room)) return true;
  return false;
}

// Around all of them, in the room between the pinned panels.
static bool chosen_rect(const look *l, const about *a, spfx_rect *out) {
  if (!look_rect_around(a->things, a->count, out)) return false;
  out->x -= canvas_room(l).x;
  return true;
}

// Where the card opens: beside the thing or in a corner, whichever hides least. A place that touches the
// thing itself is taken only if every place does, and above the thing the card ends early and scrolls. It is
// asked once. After that the card stays, whatever runs, grows or moves, because a hand goes back to where a
// thing was. One at the lower edge grows upwards.
static void place(look *l, uint64_t now, spfx_vec2 size) {
  look_card *card = &l->card;
  if (card->placed && l->card_for == now) return;
  l->card_for = now;
  card->placed = true;
  card->most = 0;
  if (card->moved) return;
  if (l->play != SES_EDITING) card->looks_again = true; // The editor's view is another one.
  spfx_rect room = canvas_room(l);
  card->aside = canvas_left(l) > CANVAS_MARGIN;
  float left = fmaxf(canvas_left(l), CANVAS_MARGIN), right = room.w - CANVAS_CARD_W - CANVAS_MARGIN;
  float high = size.y + spfx_ui_points(l->ui, SPFX_UI_N_ROW_H); // A tried value takes a line.
  float foot = room.h - 2 * CANVAS_MARGIN - CANVAS_PILL_H, lowest = fmaxf(CANVAS_MARGIN, foot - high);
  spfx_vec2 places[7] = {{right, CANVAS_MARGIN}, {left, CANVAS_MARGIN}, {right, lowest}, {left, lowest}};
  int count = 4;
  spfx_rect thing;
  const about a = about_chosen(l);
  bool seen = l->play == SES_EDITING && chosen_rect(l, &a, &thing); // In a game it moves, or the view does.
  if (seen) {
    float level = canvas_clamp(thing.y, CANVAS_MARGIN, lowest);
    places[count++] = (spfx_vec2){thing.x + thing.w + CANVAS_MARGIN, level};
    places[count++] = (spfx_vec2){thing.x - CANVAS_MARGIN - CANVAS_CARD_W, level};
    // Above it, which in a large window is far nearer than any corner.
    places[count++] =
        (spfx_vec2){canvas_clamp(roundf(thing.x + thing.w / 2 - CANVAS_CARD_W / 2), left, right),
                    fmaxf(roundf(thing.y - CANVAS_MARGIN - high), CANVAS_MARGIN)};
  }
  size_t known;
  const ses_thing_shape *things = look_things(l, &known);
  float best = INFINITY;
  card->at = places[0]; // Where not even the narrowest place is left.
  for (int i = 0; i < count; i++) {
    if (places[i].x < left || places[i].x > right) continue;
    bool low = i == 2 || i == 3;
    float most = seen ? room_to(places[i], thing, size.y, low ? foot : 0) : 0;
    float lower = most > 0 ? fminf(most, high) : high;
    if (low && most > 0) places[i].y = foot - lower;
    spfx_rect there = {places[i].x, places[i].y, CANVAS_CARD_W, lower};
    float cost = hidden_by(l, there, things, known) + 2 * (high - lower) / high;
    // Over them as high as it is now, or only too close, or once a tried value has added its line.
    const spfx_rect is = {there.x, there.y, there.w, fminf(there.h, size.y)};
    if (lies_over(l, &a, there, CLEAR)) cost += lies_over(l, &a, is, 0) ? 1000 : 100;
    if (low) cost += 0.3f; // The eye looks for it at the top.
    float strip = fminf(fminf(places[i].x - CANVAS_MARGIN, right - places[i].x) / OWN, 1);
    cost += 5 * strip * (1 - strip);
    // Between places that hide as much, the nearest one: a long way for the eye is as bad as a hidden thing.
    if (seen) cost += 2 * fabsf(places[i].x + CANVAS_CARD_W / 2 - thing.x - thing.w / 2) / room.w;
    if (cost >= best) continue;
    best = cost;
    card->at = places[i];
    card->most = most;
  }
}

// Its place is remembered as it was chosen, also in a larger window, and only shown further in. So it is back
// where it was once there is room again.
static spfx_vec2 in_view(const look *l, spfx_vec2 at) {
  spfx_rect room = canvas_room(l);
  float edge = l->card.moved ? 0 : CANVAS_MARGIN,
        foot = l->card.moved ? 0 : 2 * CANVAS_MARGIN + CANVAS_PILL_H;
  return (spfx_vec2){canvas_clamp(at.x, edge, fmaxf(room.w - CANVAS_CARD_W - edge, edge)),
                     canvas_clamp(at.y, edge, fmaxf(room.h - l->card_size.y - foot, edge))};
}

// Whether what is chosen fits into this part of the view once it is as small as it gets there.
static bool gets_as_narrow(look *l, spfx_rect part) {
  spfx_rect thing;
  if (ses_view_get_mode(l->ses) ==
      SES_VIEW_3D) { // Pictures and models get no closer together from further away.
    const ses_pose close = ses_view_framed(l->ses, NULL, ses_view_pose(l->ses), part, true);
    ses_measure m;
    return !ses_view_measure(l->ses, NULL, &close, look_scene_pixels(l), part, &m) ||
           (!m.behind && m.inside >= m.area * 0.98f);
  }
  if (!look_chosen_rect(l, &thing)) return true;
  float least = ses_view_feel(l->ses)->zoom_min / ses_view_zoom(l->ses);
  return thing.w * look_pixels_per_point(l) * least <= part.w;
}

// The card needs a side of its own beside what is shown as large as it gets. One that was dragged stays where
// it is, so what is shown gets the larger side of it. Any other goes to a free place if it has to
// (make_way_once), and has the left side if it stands there, or else the right one. Beside a pinned outline a
// small window has no such room, and what is very wide needs all there is.
spfx_rect look_close_pixels(look *l) {
  spfx_rect free = look_free_pixels(l);
  float k = look_pixels_per_point(l), left = canvas_left(l), right = canvas_room(l).w;
  if (l->way != LOOK_CANVAS || l->sides.sheet || l->sides.right > 0 || !ses_selection(l->ses, NULL, 0))
    return free;
  bool at_left = l->card.placed && l->card.at.x <= fmaxf(left, CANVAS_MARGIN);
  float take = CANVAS_CARD_W + CANVAS_MARGIN;
  if (l->card.placed && l->card.moved) {
    float at = fmaxf(in_view(l, l->card.at).x, left);
    at_left = at + CANVAS_CARD_W / 2 < (left + right) / 2;
    take = at_left ? at + CANVAS_CARD_W - left : right - at;
  }
  float rest = free.w - take * k;
  const spfx_rect beside = {at_left ? free.x + take * k : free.x, free.y, rest, free.h};
  return rest < CLOSE_LEAST * k || !gets_as_narrow(l, beside) ? free : beside;
}

static bool is_in_the_way(look *l) {
  const look_card *c = &l->card;
  const about a = about_chosen(l);
  return lies_over(l, &a, (spfx_rect){c->at.x, c->at.y, l->card_size.x, l->card_size.y}, CLEAR);
}

// What was brought close, or has moved with a panel at the side, may have come to lie under the card.
static void make_way_once(look *l) {
  look_card *c = &l->card;
  if (!c->looks_again || l->clock < c->waits) return;
  c->looks_again = false;
  if (!c->placed || c->moved || !is_in_the_way(l)) return;
  c->placed = false;
  c->slides = true;
}

void look_card_check(look *l) {
  look_card *c = &l->card;
  if (c->placed && !c->moved && is_in_the_way(l)) c->placed = false;
}

// The outline opens where the card may stand. Then the card steps aside until the outline closes: one that
// was moved by hand is back at its place then, and any other gets a new one. The outline also closes when
// play starts, but then nothing moves, so the card waits until the game has stopped.
static void make_way(look *l) {
  look_card *c = &l->card;
  float least = canvas_left(l);
  bool closed = least < c->least;
  if (least == c->least || (closed && l->play != SES_EDITING)) return;
  c->least = least;
  c->slides = true;
  if (!c->moved && (closed ? c->aside : c->at.x < least)) c->placed = false;
}

static spfx_vec2 on_its_way(look *l, spfx_vec2 to) {
  look_card *c = &l->card;
  if (c->drag == LOOK_DRAG_ON) c->slides = false;
  uint32_t time = c->slides ? SPFX_UI_D_PANEL : SPFX_UI_D_NONE;
  spfx_vec2 at = {spfx_ui_animate(l->ui, l->card_box, AT_X, to.x, time),
                  spfx_ui_animate(l->ui, l->card_box, AT_Y, to.y, time)};
  if (at.x == to.x && at.y == to.y) c->slides = false;
  return at;
}

// ---- Dragging it ----

static void draw_edge(spfx_ui_draw *draw, spfx_rect r, void *user) {
  (void)user;
  spfx_color line = spfx_ui_draw_color(draw, SPFX_UI_C_ACCENT_FILL);
  spfx_ui_draw_rect(draw, r, line, 0, 0, line);
}

static void drag(look *l, spfx_ui_signal head, spfx_ui_signal name) {
  look_card *c = &l->card;
  bool pinned = l->sides.right > 0, held = head.held || name.held;
  spfx_vec2 by =
      name.dragging ? name.drag : head.drag; // The name moves the card like the rest of the header.
  if (head.pressed || name.pressed) {
    spfx_rect r = spfx_ui_rect_of(l->ui, l->card_box);
    c->drag = LOOK_DRAG_READY;
    c->from = (spfx_vec2){r.x, r.y};
    c->before = c->at;
    c->had_moved = c->moved;
    c->had_pinned = pinned;
  }
  if (!held) {
    if (c->drag == LOOK_DRAG_ON &&
        c->to_edge) { // It floats in its old place when it is let go again one day.
      l->card_pinned = true;
      c->at = c->before;
      c->moved = c->had_moved;
    }
    c->drag = LOOK_DRAG_NONE;
    c->to_edge = false;
    return;
  }
  if (c->drag == LOOK_DRAG_NONE || l->sides.sheet || !(head.dragging || name.dragging)) return;
  if (pinned) {
    if (by.x > -PULL) return;
    l->card_pinned = false;
    // It floats narrower than it may have been at the side, and still has to be under the hand.
    float in = spfx_pointer(l->app).x / look_pixels_per_point(l) - by.x - c->from.x;
    c->from.x += fmaxf(in - (CANVAS_CARD_W - BUTTONS_W), 0);
  }
  c->drag = LOOK_DRAG_ON;
  c->moved = true;
  c->placed = true;
  c->most = 0;
  c->at = (spfx_vec2){c->from.x + by.x - l->sides.left, c->from.y + by.y};
  c->to_edge = !pinned && spfx_pointer(l->app).x / look_pixels_per_point(l) >= l->sides.wide - EDGE;
  if (!pinned) c->at = in_view(l, c->at); // It is, once the scene has the room it still took.
}

bool look_card_stop(look *l) {
  look_card *c = &l->card;
  if (c->drag != LOOK_DRAG_ON) return false;
  c->drag = LOOK_DRAG_NONE;
  c->to_edge = false;
  c->at = c->before;
  c->moved = c->had_moved;
  l->card_pinned = c->had_pinned;
  return true;
}

// ---- What is in it ----

static bool carrying(const look *l) {
  return l->scene_held && l->grab != SES_GRAB_NONE && l->grab != SES_GRAB_PAN && l->play == SES_EDITING;
}

// A game is played in all of the window, so then only its header is there unless it is asked for.
static bool sheet_open(const look *l) {
  return l->play == SES_EDITING ? !l->sheet_closed && !carrying(l) : l->sheet_plays;
}

static void head(look *l) {
  const look_sides *s = &l->sides;
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "head",
                                      .label = l->title,
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_XS),
                                      .width = SPFX_UI_GROW,
                                      .height = SPFX_UI_PT(CANVAS_HEAD_H),
                                      .flags = SPFX_UI_CLICKABLE,
                                      .cursor = s->sheet || !l->chosen_count ? SPFX_UI_CURSOR_ARROW
                                                                             : SPFX_UI_CURSOR_MOVE});
  look_gap(l, 0);
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "kind",
                                     .icon = look_title_icon(l),
                                     .style = SPFX_UI_STYLE_MUTED,
                                     .role = SPFX_UI_ROLE_HIDDEN});
  look_gap(l, 0);
  spfx_ui_signal name = {0};
  if (l->chosen_count) {
    name = look_name(l, l->classes[LOOK_STRONG], false);
    look_off_word(l);
  } else {
    spfx_ui_label(l->ui, l->title,
                  &(spfx_ui_box){.id = "name", .style = l->classes[LOOK_STRONG], .width = SPFX_UI_GROW});
  }
  if (s->sheet) {
    bool playing = l->play != SES_EDITING, closed = playing ? !l->sheet_plays : l->sheet_closed;
    const char *what = closed ? "Show the values" : "Show only the name";
    if (spfx_ui_button(l->ui, NULL,
                       &(spfx_ui_box){.id = "fold",
                                      .label = what,
                                      .tip = what,
                                      .icon = closed ? SPFX_UI_ICON_CHEVRON_RIGHT : SPFX_UI_ICON_CHEVRON_DOWN,
                                      .style = l->classes[LOOK_FAINT],
                                      .width = LOOK_TOKEN(CONTROL_H),
                                      .justify = SPFX_UI_CENTER,
                                      .text_align = SPFX_UI_CENTER,
                                      .pad_x = SPFX_UI_PT(1)})) {
      if (playing)
        l->sheet_plays = closed;
      else
        l->sheet_closed = !closed;
    }
  } else {
    canvas_pin(l, LOOK_DO_PIN_CARD, s->right > 0);
  }
  if (l->chosen_count) look_thing_more(l);
  spfx_ui_end(l->ui);
  spfx_ui_signal signal = spfx_ui_get_signal(l->ui, spfx_ui_last_id(l->ui));
  if (!l->chosen_count) return;
  drag(l, signal, name);
  if (signal.double_clicked && !s->sheet && !s->right) l->card.moved = l->card.placed = false;
}

static void problems(look *l) {
  for (size_t i = 0; i < l->problem_count; i++) {
    const ses_problem *p = &l->problems[i];
    if (!look_about_chosen(l, p)) continue;
    spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "trouble",
                                        .key = p->key,
                                        .style = l->classes[LOOK_TROUBLE],
                                        .width = SPFX_UI_GROW,
                                        .pad_x = LOOK_TOKEN(SPACE_S),
                                        .pad_y = LOOK_TOKEN(SPACE_S)});
    look_problem(l, i, false);
    look_saw(l, p->key);
    spfx_ui_end(l->ui);
    look_gap(l, 8);
  }
}

static void column(look *l, const char *id, look_form_part part) {
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = id, .width = SPFX_UI_GROW, .gap = LOOK_TOKEN(SPACE_S)});
  look_form(l, !l->all_open, part);
  spfx_ui_end(l->ui);
}

// They scroll once the card is `most` high. Returns how high it is without them.
static float values(look *l, float most) {
  float room = fmaxf(most - fmaxf(l->card.rest, 80), 48);
  // As the last build found it: the rows keep their places among each other, whatever is cut off or scrolled.
  bool known = l->cut.most == room, more = known && l->cut.at > 48 && l->card.values > room + 0.5f;
  spfx_ui_size high = {.kind = SPFX_UI_SIZE_FIT, .max = more ? l->cut.at : room};
  l->cut.most = room;
  bool two = l->sides.sheet && l->sides.wide >= TWO_WIDE;
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "body", .layout = SPFX_UI_STACK, .width = SPFX_UI_GROW});
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "values",
                                      .flags = SPFX_UI_SCROLL_Y,
                                      .width = SPFX_UI_GROW,
                                      .height = high,
                                      .gap = two ? (spfx_ui_size){0} : LOOK_TOKEN(SPACE_S)});
  if (two) {
    spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "columns",
                                        .layout = SPFX_UI_ROW,
                                        .width = SPFX_UI_GROW,
                                        .gap = LOOK_TOKEN(SPACE_L)});
    column(l, "first", LOOK_FORM_MAIN);
    column(l, "second", LOOK_FORM_REST);
    spfx_ui_end(l->ui);
  } else {
    look_form(l, !l->all_open, LOOK_FORM_ALL);
  }
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "end", .width = SPFX_UI_GROW, .role = SPFX_UI_ROLE_HIDDEN});
  spfx_rect end = spfx_ui_rect_of(l->ui, spfx_ui_last_id(l->ui));
  l->card.values = end.y - l->cut.top;
  spfx_ui_end(l->ui);
  spfx_rect shown = spfx_ui_rect_of(l->ui, spfx_ui_last_id(l->ui));
  spfx_ui_end(l->ui);
  // A row that is cut in two by a line goes on behind it.
  if (end.y > shown.y + shown.h + 1)
    spfx_ui_separator(l->ui);
  else
    look_gap(l, spfx_ui_points(l->ui, SPFX_UI_N_BORDER_W));
  if (!known && l->card.values > room + 0.5f) spfx_ui_invalidate(l->ui, l->screen); // Now it is.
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
  spfx_rect foot = spfx_ui_rect_of(l->ui, spfx_ui_last_id(l->ui)), all = spfx_ui_rect_of(l->ui, l->card_box);
  return shown.y - all.y + foot.y + foot.h - shown.y - shown.h + spfx_ui_points(l->ui, SPFX_UI_N_SPACE_S);
}

static void nothing_chosen(look *l) {
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "nothing",
                                      .width = SPFX_UI_GROW,
                                      .gap = LOOK_TOKEN(SPACE_S),
                                      .pad_x = LOOK_TOKEN(SPACE_XS),
                                      .pad_y = LOOK_TOKEN(SPACE_S)});
  if (l->node_count > 1)
    spfx_ui_label(
        l->ui, "Choose something to see its values.",
        &(spfx_ui_box){
            .id = "how", .style = SPFX_UI_STYLE_MUTED, .flags = SPFX_UI_WRAP, .width = SPFX_UI_GROW});
  look_start_with(l);
  spfx_ui_end(l->ui);
}

// ---- The three ways it is there ----

static void at_side(look *l, uint64_t now) {
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "card",
                                      .key = now,
                                      .label = l->title,
                                      .style = l->classes[LOOK_SIDE],
                                      .role = SPFX_UI_ROLE_GROUP,
                                      .flags = SPFX_UI_CLICKABLE,
                                      .anchor = SPFX_UI_TOP_RIGHT,
                                      .width = SPFX_UI_PT(l->sides.right),
                                      .height = SPFX_UI_GROW,
                                      .pad_x = LOOK_TOKEN(SPACE_S),
                                      .pad_y = LOOK_TOKEN(SPACE_S)});
  l->card_box = spfx_ui_last_id(l->ui);
  head(l);
  if (l->chosen_count) {
    problems(l);
    l->card.rest = values(l, l->sides.high);
  } else {
    nothing_chosen(l);
  }
  spfx_ui_end(l->ui);
  if (!l->card.moved) l->card.placed = false; // Where it floats is asked when it does.
}

static void sheet(look *l, uint64_t now) {
  bool open = sheet_open(l);
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "card",
                                      .key = now,
                                      .label = l->title,
                                      .style = l->classes[LOOK_SHEET],
                                      .role = SPFX_UI_ROLE_GROUP,
                                      .flags = SPFX_UI_CLICKABLE,
                                      .anchor = SPFX_UI_BOTTOM,
                                      .width = SPFX_UI_PT(l->sides.wide),
                                      .pad_x = LOOK_TOKEN(SPACE_S),
                                      .pad_y = open ? LOOK_TOKEN(SPACE_S) : LOOK_TOKEN(SPACE_XS)});
  l->card_box = spfx_ui_last_id(l->ui);
  head(l);
  if (open) {
    problems(l);
    l->card.rest = values(l, l->sides.high * SHEET_MOST);
  }
  spfx_ui_end(l->ui);
  look_cover(l);
  float high = spfx_ui_rect_of(l->ui, l->card_box).h;
  // The height is that of the last build, when it may still have been closed under the hand.
  bool still = fabsf(high - l->sheet_high) < 0.5f && high > 0 && open == l->sheet_open;
  l->sheet_high = l->card.read = high;
  l->sheet_open = open;
  l->low = high;
  // The pill stands on it, and in a window of another size the scene gets its new one only after this build.
  if (!still || !canvas_scene_fits(l)) {
    spfx_ui_invalidate(l->ui, l->screen);
    return;
  }
  // What was chosen may lie where the sheet is now. Once, not under a hand that still holds it, and once more
  // when the sheet opens, if only its header was there before. The view of a game is the game's, and after
  // another arrangement fit_view sees to it.
  if (l->scene_held || l->play != SES_EDITING || l->refit) return;
  if (l->sheet_for == now && (l->sheet_for_open || !open)) return;
  l->sheet_for = now;
  l->sheet_for_open = open;
  l->sheet_shows = true; // Once the pill stands on it.
}

static void floating(look *l, uint64_t now) {
  look_card *c = &l->card;
  spfx_vec2 size = l->card_size;
  bool known = l->card_for == l->chosen_by_hand && c->placed; // It stays also when a game takes some of that.
  make_way(l);
  // Its place depends on where the thing is, so it comes once the view has arrived there. After another
  // arrangement the view changes its size first, which it only does while editing (fit_view).
  bool fits = !l->refit || l->play != SES_EDITING;
  if (fits && l->play == SES_EDITING) make_way_once(l);
  if (fits && (known || size.y > 0) && !l->sides.sliding && (known || l->clock >= c->waits))
    place(l, l->chosen_by_hand, size);
  bool ready = known && size.y > 0;
  float shown = ready ? spfx_ui_animate(l->ui, l->card_box, SHOWN, 1, SPFX_UI_D_FADE) : 0;
  // While the thing is carried it would be in the way.
  float gone =
      ready ? spfx_ui_animate(l->ui, l->card_box, CARRIED, carrying(l) ? 1.0f : 0.0f, SPFX_UI_D_FADE) : 1;
  if (c->drag == LOOK_DRAG_ON) shown = 1;

  spfx_ui_box box = canvas_float(l, "card", l->title, CANVAS_CARD_W);
  box.key = now;
  spfx_vec2 to = in_view(l, c->at);
  if (c->drag != LOOK_DRAG_ON) to.x = fmaxf(to.x, c->least);
  box.offset = on_its_way(l, to);
  box.offset.x += l->sides.left;
  spfx_rect thing;
  if (shown < 1 && !l->prefs.reduced_motion &&
      look_chosen_rect(l, &thing)) { // It comes from what it is about.
    float side = box.offset.x + CANVAS_CARD_W / 2 - thing.x - thing.w / 2;
    box.offset.x += (side > 0 ? -CANVAS_AWAY : CANVAS_AWAY) * (1 - shown);
  }
  box.pad_x = box.pad_y = LOOK_TOKEN(SPACE_S);
  box.fade = 1 - shown * (1 - gone);
  spfx_ui_begin(l->ui, &box);
  l->card_box = spfx_ui_last_id(l->ui);
  if (!ready) spfx_ui_animate(l->ui, l->card_box, SHOWN, 0, SPFX_UI_D_FADE);
  head(l);
  problems(l);
  float most = canvas_room(l).h - 3 * CANVAS_MARGIN - CANVAS_PILL_H;
  // Not in the first frame, which finds out how high it would like to be.
  if (known && c->most > 0) most = fminf(most, c->most);
  float rest = values(l, most);
  spfx_ui_end(l->ui);
  look_cover(l);

  spfx_rect r = spfx_ui_rect_of(l->ui, l->card_box);
  bool grew = fabsf(r.h - size.y) > 0.5f;
  l->card_size = (spfx_vec2){r.w, c->read = r.h};
  if (r.h > 0) c->rest = rest;
  // Just opened: it shows once it is measured. Before it has a place, only another frame can give it one.
  bool waits = !c->placed && (l->sides.sliding || l->clock < c->waits);
  if ((!ready && !waits) || grew) spfx_ui_invalidate(l->ui, l->screen);
  // Once more with the height it turned out to have, still inside the window.
  if (grew && !known) c->placed = false;
}

bool look_card_grew(const look *l) {
  return l->built_way == LOOK_CANVAS && l->card.read >= 0 &&
         fabsf(spfx_ui_rect_of(l->ui, l->card_box).h - l->card.read) > 0.5f;
}

bool canvas_card_shows(const look *l) {
  return l->chosen_count && !(l->sides.sheet && !sheet_open(l));
}

void canvas_card(look *l) {
  bool pinned = l->sides.right > 0;
  // What a game took away is back once it stops, and nobody has chosen it anew then (look_note_choice).
  if (!l->chosen_count && l->play == SES_EDITING) l->card_for = l->sheet_for = 0;
  l->low = 0;
  l->card.read = -1;
  uint64_t now = look_chosen_key(l);
  if (pinned)
    at_side(l, now);
  else if (!l->chosen_count || l->scene.w <= 0)
    return;
  else if (l->sides.sheet)
    sheet(l, now);
  else
    floating(l, now);
  if (!l->card.to_edge) return;
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "to the side",
                                     .role = SPFX_UI_ROLE_HIDDEN,
                                     .flags = SPFX_UI_PASSTHROUGH,
                                     .anchor = SPFX_UI_TOP_RIGHT,
                                     .width = SPFX_UI_PT(2),
                                     .height = SPFX_UI_GROW,
                                     .draw = draw_edge});
}
