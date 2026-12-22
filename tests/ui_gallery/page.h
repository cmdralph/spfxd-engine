// What the gallery shows, separate from how it is photographed.
#ifndef UI_GALLERY_PAGE_H
#define UI_GALLERY_PAGE_H

#include "ui_look/canvas.h"

#include <spfx/ui_widgets.h>

#define BOX(...) (&(spfx_ui_box){__VA_ARGS__})

typedef enum cell_state { AT_REST, HOVERED, PRESSED, FOCUSED, DISABLED, STATE_COUNT } cell_state;

// The page of controls is photographed one cell at a time, because only one box at a time can be hovered or
// focused.
#define CONTROL_COUNT       20
#define CONTROL_PAGE_WIDTH  960
#define CONTROL_PAGE_HEIGHT 840
typedef struct control_page {
  int row; // Which control to build; -1: the headings and names around the cells.
  cell_state state;
} control_page;
void build_control_page(spfx_ui *ui, void *user);
// The middle of a control, in points.
spfx_vec2 control_place(const spfx_ui *ui, const control_page *cell);

// Text in every size with an icon beside it, weights, wrapping, and all icons.
#define TEXT_PAGE_WIDTH  960
#define TEXT_PAGE_HEIGHT 720
void build_text_page(spfx_ui *ui, void *user);

// An imaginary editor: a menu bar, a tree, a scene with drawing over it, a form, tabs, a list, and a menu or
// a dialog over all of that.
typedef enum screen_popup { NO_POPUP, MENU_POPUP, DIALOG_POPUP } screen_popup;
#define SCREEN_PAGE_WIDTH  960
#define SCREEN_PAGE_HEIGHT 600
typedef struct screen_page {
  spfx_ui_tree *tree;
  screen_popup popup;
  bool opened; // Has asked for the popup.
  uint64_t selected;
  int tab;
  bool visible;
  double x, y, speed;
  char name[64];
} screen_page;
void screen_page_open(screen_page *page, screen_popup popup);
void screen_page_close(screen_page *page);
void build_screen_page(spfx_ui *ui, void *user);

#endif
