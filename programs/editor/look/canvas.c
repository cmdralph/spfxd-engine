// Canvas: the game is the window. Everything else appears beside what it is about and leaves again
// (docs/design/canvas.md). Here: how the window is divided, and the outline.
#include "look/canvas.h"

#define SIDES_FROM    900.0f // In a narrower window nothing is pinned, and the card is a sheet.
#define SCENE_LEAST   440.0f // Between two pinned panels: the pill still fits.
#define PILL_ROOM     664.0f // Below this it leaves out what is also in the menu.
#define OUTLINE_LEAST 200.0f
#define OUTLINE_MOST  400.0f
#define CARD_LEAST    280.0f
#define CARD_MOST     480.0f

// Channels of what is animated here. Channel 0 of the scene's box is the notice's.
enum { SLIDE_LEFT = 1, SLIDE_RIGHT, SHOW_OUTLINE };

// ---- How the window is divided ----

static float wanted(const look *l, int side, float usual) {
  float dragged = l->side[LOOK_CANVAS][side];
  return dragged > 0 ? dragged : usual;
}

// How wide a pinned panel is now, on its way in or out. The scene follows it with the same stretch in view.
static float slid(look *l, int side, float to) {
  look_sides *s = &l->sides;
  if (to > 0) s->was[side] = to;
  float part = spfx_ui_animate(l->ui, l->scene_box, side ? SLIDE_RIGHT : SLIDE_LEFT, to > 0 ? 1.0f : 0.0f,
                               SPFX_UI_D_PANEL);
  if (part != s->part[side]) l->refit = true;
  s->part[side] = part;
  return roundf(s->was[side] * part);
}

static void divide(look *l) {
  look_sides *s = &l->sides;
  spfx_window_info window = spfx_get_window(l->app);
  const look_sides before = *s;
  s->wide = (float)window.width / l->zoom;
  s->high = (float)window.height / l->zoom;
  s->sheet = s->wide < SIDES_FROM;
  s->right = s->left = 0; // Whole points, where a slide ends, too.
  if (!s->sheet && l->card_pinned)
    s->right = floorf(
        canvas_clamp(wanted(l, 1, CANVAS_CARD_W), CARD_LEAST, fminf(CARD_MOST, s->wide - SCENE_LEAST)));
  // The card is what the work is about, so it is the outline that waits where both would be too much.
  float left = s->wide - s->right - SCENE_LEAST;
  s->no_room = left < OUTLINE_LEAST;
  if (!s->sheet && l->outline_pinned && !s->no_room)
    s->left = floorf(canvas_clamp(wanted(l, 0, CANVAS_OUTLINE_W), OUTLINE_LEAST, fminf(OUTLINE_MOST, left)));
  // It makes room for the card at once, before that begins to slide.
  if (s->left != before.left && s->right != before.right && s->wide == before.wide) l->refit = true;
  s->left_now = slid(l, 0, s->left);
  s->right_now = slid(l, 1, s->right);
  s->sliding = s->left_now != s->left || s->right_now != s->right;
  s->tight = s->wide - s->left - s->right < PILL_ROOM;
}

bool canvas_scene_fits(const look *l) {
  const look_sides *s = &l->sides;
  return fabsf(l->scene.w - (s->wide - s->left_now - s->right_now)) < 0.5f &&
         fabsf(l->scene.h - s->high) < 0.5f;
}

spfx_ui_box canvas_float(look *l, const char *id, const char *label, float width) {
  return (spfx_ui_box){.id = id,
                       .label = label,
                       .style = l->classes[LOOK_FLOAT],
                       .width = width > 0 ? SPFX_UI_PT(width) : (spfx_ui_size){0},
                       .flags = SPFX_UI_CLICKABLE, // Its ground is no part of the scene behind it.
                       .role = SPFX_UI_ROLE_GROUP};
}

spfx_ui_box canvas_bar(look *l, const char *id, const char *label, float width, float up) {
  const look_sides *s = &l->sides;
  float most = s->wide - s->left - s->right - 2 * CANVAS_MARGIN;
  spfx_ui_box box = canvas_float(l, id, label, width < most ? width : most);
  box.anchor = SPFX_UI_BOTTOM;
  box.offset = (spfx_vec2){roundf((s->left_now - s->right_now) / 2), -up};
  return box;
}

void canvas_pin(look *l, look_do what, bool pinned) {
  const char *name = pinned ? "Let it float again" : "Keep at the side";
  if (spfx_ui_button(l->ui, NULL,
                     &(spfx_ui_box){.id = "pin",
                                    .label = name,
                                    .tip = look_tip(l, what, name),
                                    .icon = SPFX_UI_ICON_PIN,
                                    .style = l->classes[pinned ? LOOK_ROW_CHOSEN : LOOK_FAINT],
                                    .width = LOOK_TOKEN(CONTROL_H),
                                    .height = LOOK_TOKEN(CONTROL_H),
                                    .justify = SPFX_UI_CENTER,
                                    .text_align = SPFX_UI_CENTER,
                                    .pad_x = SPFX_UI_PT(1),
                                    .flags = look_can(l, what, NULL) ? 0 : SPFX_UI_DISABLED}))
    look_ask(l, what, 0);
}

// What a panel leaves behind while the scene takes its place.
static void leaving(look *l, const char *id, spfx_ui_anchor anchor, float width) {
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = id,
                                     .style = l->classes[LOOK_SIDE],
                                     .role = SPFX_UI_ROLE_HIDDEN,
                                     .anchor = (uint8_t)anchor,
                                     .width = SPFX_UI_PT(width),
                                     .height = SPFX_UI_GROW});
}

// On the edge of a pinned panel. A splitter finds out from the row it stands in which way it goes.
static void divider(look *l, int side) {
  look_sides *s = &l->sides;
  float now = side ? s->right : s->left, other = side ? s->left : s->right;
  float least = side ? CARD_LEAST : OUTLINE_LEAST;
  float most = fminf(side ? CARD_MOST : OUTLINE_MOST, s->wide - other - SCENE_LEAST);
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = side ? "card's edge" : "outline's edge",
                                      .layout = SPFX_UI_ROW,
                                      .anchor = side ? SPFX_UI_TOP_RIGHT : SPFX_UI_TOP_LEFT,
                                      .offset = {side ? -now : now, 0},
                                      .height = SPFX_UI_GROW});
  look_divider(l, side ? "Width of the card" : "Width of the outline", side ? SPFX_UI_END : SPFX_UI_START,
               &l->side[LOOK_CANVAS][side], now, least, most);
  spfx_ui_end(l->ui);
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

static void outline_rows(look *l, spfx_ui_size high) {
  spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "tools",
                                      .layout = SPFX_UI_ROW,
                                      .align = SPFX_UI_CENTER,
                                      .gap = LOOK_TOKEN(SPACE_XS),
                                      .width = SPFX_UI_GROW,
                                      .height = SPFX_UI_PT(CANVAS_HEAD_H)});
  look_filter(l);
  if (!l->sides.sheet) canvas_pin(l, LOOK_DO_PIN_OUTLINE, l->sides.left > 0);
  spfx_ui_end(l->ui);
  look_outline(l, &(spfx_ui_box){.width = SPFX_UI_GROW, .height = high});
}

static void outline(look *l) {
  const look_sides *s = &l->sides;
  bool pinned = s->left > 0, floats = !pinned && l->outline_open;
  float shown = spfx_ui_animate(l->ui, l->scene_box, SHOW_OUTLINE, floats ? 1.0f : 0.0f, SPFX_UI_D_FADE);
  if (pinned) {
    spfx_ui_begin(l->ui, &(spfx_ui_box){.id = "outline",
                                        .label = "Outline",
                                        .style = l->classes[LOOK_SIDE],
                                        .role = SPFX_UI_ROLE_GROUP,
                                        .width = SPFX_UI_PT(s->left),
                                        .height = SPFX_UI_GROW,
                                        .pad_x = LOOK_TOKEN(SPACE_S),
                                        .pad_y = LOOK_TOKEN(SPACE_S),
                                        .gap = LOOK_TOKEN(SPACE_XS)});
    outline_rows(l, SPFX_UI_GROW);
    spfx_ui_end(l->ui);
    divider(l, 0);
    return;
  }
  if (s->left_now > 0) leaving(l, "outline was here", SPFX_UI_TOP_LEFT, s->left_now);
  if (!floats && shown <= 0) return;
  float row = spfx_ui_points(l->ui, SPFX_UI_N_ROW_H);
  // What is around its rows: its margins, the first row and the gap below that. It ends well above the pill.
  float foot = s->sheet ? l->low + CANVAS_GAP : CANVAS_MARGIN + CANVAS_PILL_H + 24;
  float most = fmaxf(s->high - CANVAS_MARGIN - foot - CANVAS_HEAD_H - 20, row * 3);
  float high = row * (float)open_rows(l, l->nodes, (size_t)(most / row) + 1) + 8;
  high = canvas_clamp(high, row * 3, most);
  spfx_ui_box box = canvas_float(l, "outline", "Outline", CANVAS_OUTLINE_W);
  // It comes from the edge it belongs to, and only fades when it leaves.
  float still_to_go = floats && !l->prefs.reduced_motion ? CANVAS_AWAY * (1 - shown) : 0;
  box.offset = (spfx_vec2){CANVAS_MARGIN - still_to_go, CANVAS_MARGIN};
  box.fade = 1 - shown;
  box.pad_x = box.pad_y = LOOK_TOKEN(SPACE_S);
  box.gap = LOOK_TOKEN(SPACE_XS);
  spfx_ui_begin(l->ui, &box);
  outline_rows(l, SPFX_UI_PT(high));
  spfx_ui_end(l->ui);
  if (floats) look_cover(l);
}

// ---- All of it ----

void look_canvas(look *l) {
  const look_sides *s = &l->sides;
  divide(l);
  look_scene(l, &(spfx_ui_box){.width = SPFX_UI_PT(s->wide - s->left_now - s->right_now),
                               .height = SPFX_UI_GROW,
                               .offset = {s->left_now, 0}});
  canvas_signs(l);
  outline(l); // Before the card, so that Tab gets there first.
  canvas_card(l);
  if (s->right > 0)
    divider(l, 1);
  else if (s->right_now > 0)
    leaving(l, "card was here", SPFX_UI_TOP_RIGHT, s->right_now);
  canvas_pill(l);
  canvas_changes(l);
  canvas_trouble(l);
  if (l->sheet_shows) look_uncover_chosen(l);
  l->sheet_shows = false;
  if (canvas_scene_fits(l)) look_show_above_bar(l);
}
