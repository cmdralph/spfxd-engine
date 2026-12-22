// Every control in every state, one row each.
#include "page.h"

#define MARGIN  24.0f
#define NAMES   150.0f
#define COLUMN  152.0f
#define CONTROL 132.0f // Width of a control in its column.
#define LINE    38.0f
#define HEAD    48.0f

static const char *const control_names[CONTROL_COUNT] = {
    "Plain text",  "Field",  "Field, empty", "Field, icon", "Number",   "Number, mixed", "Button",
    "Main button", "Danger", "Quiet button", "Icon button", "Link",     "Check box",     "Checked",
    "Several",     "Slider", "Choice",       "Tabs",        "Progress", "Keycap"};
static const char *const state_names[STATE_COUNT] = {"At rest", "Pointer over it", "Pressed", "With the keys",
                                                     "Switched off"};

static spfx_vec2 cell_corner(int row, cell_state state) {
  return (spfx_vec2){MARGIN + NAMES + (float)state * COLUMN, HEAD + (float)row * LINE};
}

spfx_vec2 control_place(const spfx_ui *ui, const control_page *cell) {
  spfx_vec2 at = cell_corner(cell->row, cell->state);
  at.x += spfx_ui_points(ui, SPFX_UI_N_MARK) / 2 + 2; // Over the square of a check box as well.
  at.y += LINE / 2;
  return at;
}

static void frame(spfx_ui *ui) {
  spfx_ui_begin(ui, BOX(.id = "page", .style = SPFX_UI_STYLE_PANEL, .layout = SPFX_UI_STACK,
                        .width = SPFX_UI_GROW, .height = SPFX_UI_GROW));
  for (int i = 0; i < STATE_COUNT; i++)
    spfx_ui_label(ui, state_names[i],
                  BOX(.style = SPFX_UI_STYLE_MUTED, .offset = {cell_corner(0, (cell_state)i).x, 18}));
  for (int i = 0; i < CONTROL_COUNT; i++)
    spfx_ui_label(ui, control_names[i],
                  BOX(.style = SPFX_UI_STYLE_MUTED, .height = SPFX_UI_PT(LINE),
                      .offset = {MARGIN, cell_corner(i, AT_REST).y}));
  spfx_ui_end(ui);
}

static void control(spfx_ui *ui, int row, uint32_t flags) {
  const spfx_ui_size width = SPFX_UI_PT(CONTROL);
  const spfx_ui_box wide = {.width = width, .flags = flags}, fit = {.flags = flags};
  spfx_ui_box box = fit;
  char text[32] = "240 m/s", empty[32] = "";
  double number = 240;
  bool on = row == 13;
  int choice = 1;
  static const char *const items[] = {"Dynamic", "Static", "Moved by code"}, *const tabs[] = {"Rules", "Log"};
  switch (row) {
  case 0: spfx_ui_label(ui, text, &wide); break;
  case 1: spfx_ui_field(ui, "field", text, sizeof(text), &(spfx_ui_field_desc){.box = wide}); break;
  case 2:
    spfx_ui_field(ui, "field", empty, sizeof(empty),
                  &(spfx_ui_field_desc){.box = wide, .placeholder = "Name"});
    break;
  case 3:
    box = wide;
    box.icon = SPFX_UI_ICON_SEARCH;
    spfx_ui_field(ui, "field", empty, sizeof(empty),
                  &(spfx_ui_field_desc){.box = box, .placeholder = "Find a thing"});
    break;
  case 4:
  case 5:
    box = wide;
    if (row == 5) box.flags |= SPFX_UI_MIXED;
    spfx_ui_number(ui, "number", &number, &(spfx_ui_number_desc){.box = box, .prefix = "X", .unit = "m"});
    break;
  case 6: spfx_ui_button(ui, "Add sprite", &fit); break;
  case 7:
    box.style = SPFX_UI_STYLE_PRIMARY;
    box.icon = SPFX_UI_ICON_PLAY;
    spfx_ui_button(ui, "Play", &box);
    break;
  case 8:
    box.style = SPFX_UI_STYLE_DANGER;
    spfx_ui_button(ui, "Delete", &box);
    break;
  case 9:
    box.style = SPFX_UI_STYLE_QUIET;
    spfx_ui_button(ui, "Discard", &box);
    break;
  case 10:
    box.style = SPFX_UI_STYLE_QUIET;
    box.icon = SPFX_UI_ICON_CLOSE;
    box.label = "Close";
    spfx_ui_button(ui, NULL, &box);
    break;
  case 11:
    box.style = SPFX_UI_STYLE_LINK;
    spfx_ui_button(ui, "What changed this?", &box);
    break;
  case 12:
  case 13: spfx_ui_checkbox(ui, "Visible", &on, &fit); break;
  case 14:
    box.flags |= SPFX_UI_MIXED;
    spfx_ui_checkbox(ui, "Visible", &on, &box);
    break;
  case 15: spfx_ui_slider(ui, "slider", &number, 0, 400, &wide); break;
  case 16: spfx_ui_combo(ui, "choice", &choice, items, BAS_COUNT(items), &wide); break;
  case 17: spfx_ui_tabs(ui, "tabs", &choice, tabs, BAS_COUNT(tabs), &fit); break;
  case 18: spfx_ui_progress(ui, "Loading", 0.6f, &wide); break;
  default:
    box.style = SPFX_UI_STYLE_KEYCAP;
    spfx_ui_label(ui, "Ctrl+K", &box);
    break;
  }
}

void build_control_page(spfx_ui *ui, void *user) {
  const control_page *cell = user;
  if (cell->row < 0) {
    frame(ui);
    return;
  }
  // The cell has its own identity, so nothing of the one before it stays.
  spfx_ui_begin(ui, BOX(.key = (uint64_t)(cell->row * STATE_COUNT + (int)cell->state) + 1,
                        .offset = cell_corner(cell->row, cell->state), .height = SPFX_UI_PT(LINE),
                        .justify = SPFX_UI_CENTER));
  control(ui, cell->row, cell->state == DISABLED ? SPFX_UI_DISABLED : 0);
  spfx_ui_end(ui);
}
