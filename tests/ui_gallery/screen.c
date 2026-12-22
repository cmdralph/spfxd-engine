// An imaginary editor, because controls that look right alone can still look wrong together.
#include "page.h"

#define FILL .width = SPFX_UI_GROW, .height = SPFX_UI_GROW

// ---- A small hierarchy: node 0 is the root, 1 to 4 its children, and 2 and 3 have children of their own
// ----

typedef struct thing {
  const char *name;
  uint64_t parent;
  spfx_ui_icon icon;
} thing;
static const thing things[] = {
    {"", 0, SPFX_UI_ICON_NONE},
    {"Lantern Hollow", 0, SPFX_UI_ICON_SCENE},
    {"Fox", 1, SPFX_UI_ICON_IMAGE},
    {"Lantern", 2, SPFX_UI_ICON_LIGHT},
    {"Follow", 2, SPFX_UI_ICON_CAMERA},
    {"Ground", 1, SPFX_UI_ICON_GROUP},
    {"Stone, mossy and rather long in name", 5, SPFX_UI_ICON_IMAGE},
    {"Gate", 1, SPFX_UI_ICON_PROBLEM},
    {"Rules", 1, SPFX_UI_ICON_SHEET},
    {"Wind", 1, SPFX_UI_ICON_SOUND},
};

static int64_t child_count(void *user, uint64_t node) {
  (void)user;
  int64_t n = 0;
  for (int i = 1; i < BAS_COUNT(things); i++) n += things[i].parent == node;
  return n;
}
static uint64_t child(void *user, uint64_t node, int64_t index) {
  (void)user;
  for (int i = 1; i < BAS_COUNT(things); i++)
    if (things[i].parent == node && index-- == 0) return (uint64_t)i;
  return 0;
}
static uint64_t parent(void *user, uint64_t node) {
  (void)user;
  return node < (uint64_t)BAS_COUNT(things) ? things[node].parent : 0;
}
static const char *name_of(void *user, uint64_t node) {
  (void)user;
  return node < (uint64_t)BAS_COUNT(things) ? things[node].name : "";
}
static bool is_selected(void *user, uint64_t node) {
  return ((const screen_page *)user)->selected == node;
}
static void select_nodes(void *user, const uint64_t *nodes, int64_t count, spfx_ui_select_mode mode) {
  if (count && mode == SPFX_UI_SELECT_SET) ((screen_page *)user)->selected = nodes[0];
}

// ---- The panels ----

static void outline(spfx_ui *ui, screen_page *page) {
  const spfx_ui_tree_model model = {.user = page,
                                    .version = 1,
                                    .child_count = child_count,
                                    .child = child,
                                    .parent = parent,
                                    .name = name_of,
                                    .selected = is_selected,
                                    .select = select_nodes};
  spfx_ui_begin(ui, BOX(.id = "outline", .style = SPFX_UI_STYLE_PANEL, .width = SPFX_UI_PT(220),
                        .height = SPFX_UI_GROW));
  spfx_ui_label(
      ui, "Scene",
      BOX(.style = SPFX_UI_STYLE_HEADING, .height = SPFX_UI_TOKEN(BAR_H), .pad_x = SPFX_UI_TOKEN(SPACE_M)));
  spfx_ui_tree_row row;
  spfx_ui_tree_begin(ui, "things", page->tree, &model, BOX(FILL));
  while (spfx_ui_tree_next(ui, &row))
    spfx_ui_label(ui, things[row.node].name, BOX(.icon = (uint8_t)things[row.node].icon, FILL));
  spfx_ui_tree_end(ui);
  spfx_ui_end(ui);
}

static void draw_scene(spfx_ui_draw *draw, spfx_rect r, void *user) {
  (void)user;
  spfx_color line = spfx_ui_draw_color(draw, SPFX_UI_C_OVERLAY);
  spfx_color edge = spfx_ui_draw_color(draw, SPFX_UI_C_OVERLAY_EDGE);
  spfx_ui_draw_gradient(draw, r, SPFX_UI_RGBA(0x1C2A44FF), SPFX_UI_RGBA(0xC98350FF), true);
  float ground = r.y + r.h * 0.8f;
  spfx_ui_draw_rect(draw, (spfx_rect){r.x, ground, r.w, r.y + r.h - ground}, SPFX_UI_RGBA(0x2B2620FF), 0, 0,
                    line);
  spfx_vec2 trail[25];
  for (int i = 0; i < 25; i++) {
    float t = (float)i / 24;
    trail[i] = (spfx_vec2){r.x + 40 + t * (r.w - 140), ground - 14 - 4 * t * (1 - t) * r.h * 0.45f};
  }
  spfx_ui_draw_path(draw, trail, 25, 3.5f, edge, 6, 5);
  spfx_ui_draw_path(draw, trail, 25, 1.5f, line, 6, 5);
  const spfx_rect fox = {trail[14].x - 16, trail[14].y - 16, 32, 32};
  spfx_ui_draw_rect(draw, fox, SPFX_UI_RGBA(0xE8742CFF), 6, 0, line);
  const spfx_rect around = {fox.x - 5, fox.y - 5, 42, 42};
  spfx_ui_draw_rect(draw, around, (spfx_color){0}, 3, 3.5f, edge);
  spfx_ui_draw_rect(draw, (spfx_rect){around.x + 1, around.y + 1, 40, 40}, (spfx_color){0}, 2, 1.5f, line);
}

static void property(spfx_ui *ui, const char *name) {
  spfx_ui_label(
      ui, name,
      BOX(.width = SPFX_UI_TOKEN(LABEL_W), .style = SPFX_UI_STYLE_MUTED, .height = SPFX_UI_TOKEN(CONTROL_H)));
}

static void begin_row(spfx_ui *ui, const char *id) {
  spfx_ui_begin(ui, BOX(.id = id, .layout = SPFX_UI_ROW, .width = SPFX_UI_GROW, .align = SPFX_UI_CENTER,
                        .gap = SPFX_UI_TOKEN(SPACE_S)));
}

static void inspector(spfx_ui *ui, screen_page *page) {
  spfx_ui_begin(ui, BOX(.id = "inspector", .style = SPFX_UI_STYLE_PANEL,
                        .width = SPFX_UI_PT(2.5f * spfx_ui_points(ui, SPFX_UI_N_LABEL_W)),
                        .height = SPFX_UI_GROW, .pad_x = SPFX_UI_TOKEN(SPACE_M),
                        .pad_y = SPFX_UI_TOKEN(SPACE_M), .gap = SPFX_UI_TOKEN(SPACE_XS)));
  spfx_ui_label(ui, "Fox",
                BOX(.text_size = spfx_ui_points(ui, SPFX_UI_N_TEXT_XL), .icon = SPFX_UI_ICON_IMAGE));
  spfx_ui_label(ui, "A sprite in Lantern Hollow", BOX(.style = SPFX_UI_STYLE_MUTED));
  spfx_ui_separator(ui);
  begin_row(ui, "name");
  property(ui, "Name");
  spfx_ui_field(ui, "name", page->name, sizeof(page->name),
                &(spfx_ui_field_desc){.box = {.width = SPFX_UI_GROW}});
  spfx_ui_end(ui);
  begin_row(ui, "position");
  property(ui, "Position");
  spfx_ui_number(ui, "x", &page->x, &(spfx_ui_number_desc){.box = {.width = SPFX_UI_GROW}, .prefix = "X"});
  spfx_ui_number(ui, "y", &page->y, &(spfx_ui_number_desc){.box = {.width = SPFX_UI_GROW}, .prefix = "Y"});
  spfx_ui_end(ui);
  begin_row(ui, "speed");
  property(ui, "Speed");
  spfx_ui_number(ui, "speed", &page->speed,
                 &(spfx_ui_number_desc){.box = {.width = SPFX_UI_GROW}, .unit = "m/s"});
  spfx_ui_end(ui);
  begin_row(ui, "weight");
  property(ui, "Smoothing");
  spfx_ui_slider(ui, "smoothing", &page->speed, 0, 10, BOX(.width = SPFX_UI_GROW));
  spfx_ui_end(ui);
  begin_row(ui, "visible");
  property(ui, "Shown");
  spfx_ui_checkbox(ui, "In the game", &page->visible, NULL);
  spfx_ui_end(ui);
  spfx_ui_separator(ui);
  begin_row(ui, "actions");
  spfx_ui_button(ui, "Keep", BOX(.style = SPFX_UI_STYLE_PRIMARY));
  spfx_ui_button(ui, "Discard", BOX(.style = SPFX_UI_STYLE_QUIET));
  spfx_ui_spacer(ui);
  spfx_ui_button(ui, "Delete",
                 BOX(.style = SPFX_UI_STYLE_DANGER, .icon = SPFX_UI_ICON_TRASH,
                     .tip = "Takes the fox out of the scene. Undo brings it back."));
  spfx_ui_end(ui);
  spfx_ui_end(ui);
}

static void bottom(spfx_ui *ui, screen_page *page) {
  static const char *const titles[] = {"Problems", "Log", "Rules"};
  static const char *const lines[] = {"The gate has no picture. gate.png was moved or deleted.",
                                      "Scene saved.", "fox.luau was changed and loaded again.",
                                      "Playing a copy.", "Stopped after 41 s."};
  spfx_ui_begin(ui, BOX(.id = "bottom", .style = SPFX_UI_STYLE_PANEL, .width = SPFX_UI_GROW,
                        .height = SPFX_UI_PT(150)));
  spfx_ui_tabs(ui, "tabs", &page->tab, titles, BAS_COUNT(titles), NULL);
  spfx_ui_list_begin(ui, "log", &(spfx_ui_list_desc){.box = {FILL}, .count = 40});
  for (int64_t row; spfx_ui_list_next(ui, &row);)
    spfx_ui_label(ui, lines[row % BAS_COUNT(lines)],
                  BOX(.icon = row % BAS_COUNT(lines) ? SPFX_UI_ICON_INFO : SPFX_UI_ICON_PROBLEM, FILL,
                      .pad_x = SPFX_UI_TOKEN(SPACE_M)));
  spfx_ui_list_end(ui);
  spfx_ui_end(ui);
}

static void popups(spfx_ui *ui, screen_page *page) {
  if (page->popup == NO_POPUP) return;
  const char *name = page->popup == MENU_POPUP ? "things to add" : "delete";
  if (!page->opened) spfx_ui_popup_open(ui, name);
  page->opened = true;
  bool dialog = page->popup == DIALOG_POPUP;
  if (!spfx_ui_popup_begin(ui, name,
                           BOX(.flags = dialog ? SPFX_UI_MODAL : 0, .width = SPFX_UI_PT(dialog ? 340 : 260),
                               .pad_x = SPFX_UI_TOKEN(SPACE_L), .pad_y = SPFX_UI_TOKEN(SPACE_L),
                               .gap = SPFX_UI_TOKEN(SPACE_S))))
    return;
  spfx_ui_label(ui, dialog ? "Delete the fox and what is in it?" : "Add a thing",
                BOX(.style = SPFX_UI_STYLE_HEADING, .width = SPFX_UI_GROW, .flags = SPFX_UI_WRAP));
  spfx_ui_label(ui,
                dialog ? "The lantern and the camera go with it. Undo brings all of them back."
                       : "It appears in the middle of the view.",
                BOX(.style = SPFX_UI_STYLE_MUTED, .width = SPFX_UI_GROW, .flags = SPFX_UI_WRAP));
  begin_row(ui, "answers");
  spfx_ui_spacer(ui);
  spfx_ui_button(ui, "Keep it", NULL);
  spfx_ui_button(ui, dialog ? "Delete" : "Add sprite", BOX(.style = SPFX_UI_STYLE_PRIMARY));
  spfx_ui_end(ui);
  spfx_ui_popup_end(ui);
}

void build_screen_page(spfx_ui *ui, void *user) {
  screen_page *page = user;
  static const spfx_ui_menu_item file[] = {
      {.command = 1, .label = "Save", .mods = SPFX_UI_MOD_PRIMARY, .key = 's'},
      {0},
      {.command = 2, .label = "Export game"}};
  static const spfx_ui_menu_item menus[] = {{.label = "File", .items = file, .count = BAS_COUNT(file)},
                                            {.label = "Edit", .items = file, .count = BAS_COUNT(file)},
                                            {.label = "View", .items = file, .count = BAS_COUNT(file)}};
  uint16_t window =
      spfx_ui_style_set(ui, "window", &(spfx_ui_style){.normal = {.fill = {.token = SPFX_UI_C_SURFACE_0}}});
  spfx_ui_begin(ui, BOX(.id = "window", .style = window, FILL));
  spfx_ui_menu_bar(ui, menus, BAS_COUNT(menus));
  spfx_ui_separator(ui);
  spfx_ui_begin(ui, BOX(.id = "middle", .layout = SPFX_UI_ROW, FILL));
  outline(ui, page);
  spfx_ui_separator(ui);
  spfx_ui_begin(ui, BOX(.id = "center", FILL));
  spfx_ui_leaf(ui, BOX(.id = "scene", .draw = draw_scene, .flags = SPFX_UI_CLIP, FILL));
  spfx_ui_separator(ui);
  bottom(ui, page);
  popups(ui, page);
  spfx_ui_end(ui);
  spfx_ui_separator(ui);
  inspector(ui, page);
  spfx_ui_end(ui);
  spfx_ui_end(ui);
}

void screen_page_open(screen_page *page, screen_popup popup) {
  *page = (screen_page){.popup = popup, .selected = 2, .visible = true, .x = 12.5, .y = -3, .speed = 6.25};
  SDL_strlcpy(page->name, "Fox", sizeof(page->name));
  page->tree = spfx_ui_tree_create((spfx_allocator){0});
  for (uint64_t node = 1; node < (uint64_t)BAS_COUNT(things); node++)
    spfx_ui_tree_set_open(page->tree, node, true);
}

void screen_page_close(screen_page *page) {
  spfx_ui_tree_destroy(page->tree);
}
