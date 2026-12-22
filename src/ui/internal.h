// What the files of src/ui share. Nothing outside src/ui includes this.
#ifndef UI_INTERNAL_H
#define UI_INTERNAL_H

#include "base/base.h"
#include "text/text.h"
#include "ui/paint.h"
#include <spfx/ui_widgets.h>

#define UI_MAX_BOXES     65536u
#define UI_MAX_DEPTH     64
#define UI_MAX_PASSES    8
#define UI_MAX_SURFACES  64
#define UI_MAX_EVENTS    1024
#define UI_MAX_POPUPS    16
#define UI_SCROLL_MEMORY 1024

typedef enum ui_widget { // What made the box; decides its default role, style and keys.
  UI_W_BOX = 0,
  UI_W_LABEL,
  UI_W_BUTTON,
  UI_W_CHECKBOX,
  UI_W_PROGRESS,
  UI_W_IMAGE,
  UI_W_SEPARATOR,
  UI_W_FIELD,
  UI_W_NUMBER,
  UI_W_SLIDER,
  UI_W_LIST,
  UI_W_ROW,
  UI_W_TREE,
  UI_W_TREE_ROW,
  UI_W_COMBO,
  UI_W_TABS,
  UI_W_TAB,
  UI_W_SPLITTER,
  UI_W_POPUP,
  UI_W_MENU,
  UI_W_MENU_ITEM,
  UI_W_TOOLTIP
} ui_widget;

enum { UI_IS_CHECKED = 1, UI_IS_SELECTED = 2, UI_IS_EXPANDED = 4, UI_IS_COLLAPSED = 8, UI_IS_EDITING = 16 };

typedef struct ui_node ui_node;
typedef void (*ui_paint_fn)(spfx_ui_draw *draw, const ui_node *node); // Carets, selections, fills.

typedef struct ui_decl { // Everything declared this pass. Strings live in the pass arena.
  spfx_ui_box box;
  const char *value; // Shown in dumps and to screen readers.
  ui_paint_fn paint;
  int32_t level, position, set_size;
  uint8_t widget; // ui_widget
  uint8_t state;  // UI_IS_*
} ui_decl;

struct ui_node {
  uint64_t id;
  uint32_t parent, first_child, last_child, next; // Node indices; 0 is none.
  uint32_t pass;                                  // Last pass that declared it.
  ui_decl decl;
  spfx_rect rect, clip;   // From the last layout, surface points.
  spfx_vec2 fit, content; // Layout scratch and scrollable extent.
  double scroll_x, scroll_y;
  float hover_t, press_t; // Built-in fades.
  void *state;            // spfx_ui_state
  size_t state_size;
};

typedef struct ui_surface {
  spfx_ui_surface_desc desc;
  BAS_ARRAY(ui_node) nodes; // Index 0 unused.
  BAS_ARRAY(uint32_t) free_nodes;
  bas_map by_id; // Identity to node index.
  uint32_t root;
  BAS_ARRAY(spfx_ui_event) events; // Text is copied into event_text.
  bas_arena event_text;
  uint64_t hot, active, focus; // Under the pointer, holding it, with the keyboard.
  uint64_t popups[UI_MAX_POPUPS], focus_before[UI_MAX_POPUPS];
  int popup_count;
  uint64_t signal_id; // What this pass's routed event targets.
  spfx_ui_signal signal;
  const spfx_ui_event *routed; // Valid during the pass.
  spfx_vec2 pointer, press_at;
  bool focus_visible, dirty, force_present;
  BAS_ARRAY(ui_quad) quads;
  BAS_ARRAY(ui_cmd) cmds;
  ui_draw_list list;
} ui_surface;

typedef struct ui_style_entry {
  uint64_t name_hash;
  spfx_ui_style style;
} ui_style_entry;

struct spfx_ui {
  spfx_allocator allocator;
  spfx_diag_sink diag;
  spfx_ui_host host;
  spfx_ui_theme theme;
  spfx_ui_prefs prefs;
  txt_system *text;
  ui_painter painter;
  bas_slots surface_slots;
  ui_surface *surfaces[UI_MAX_SURFACES];
  BAS_ARRAY(ui_style_entry) styles;
  // Only while a build function runs.
  ui_surface *building;
  uint32_t stack[UI_MAX_DEPTH], last;
  int depth;
  bas_arena pass_arena;
  uint32_t pass;
  uint64_t editing; // Identity of the box being edited, or 0.
  uint64_t now_ns, wake_ns;
};

// build.c: declares a box and returns its node, never NULL (a spare node takes overflow). `name` is used
// for identity when the box gives no key or id.
ui_node *ui_open(spfx_ui *ui, const spfx_ui_box *box, ui_widget widget, const char *name);
void ui_close(spfx_ui *ui);
ui_node *ui_node_by_id(ui_surface *surface, uint64_t id); // NULL if absent.

// layout.c, scroll.c
void ui_layout(spfx_ui *ui, ui_surface *surface);
void ui_scroll_by(ui_surface *surface, ui_node *from, spfx_vec2 delta);

// input.c: routes queued events up to the next discrete one that targets something; true if it did.
bool ui_route(spfx_ui *ui, ui_surface *surface);
spfx_ui_signal ui_signal_of(spfx_ui *ui, const ui_node *node);

// focus.c
void ui_focus_step(spfx_ui *ui, ui_surface *surface, int step);
void ui_focus_move(spfx_ui *ui, ui_surface *surface, spfx_ui_nav direction);
void ui_focus_settle(spfx_ui *ui, ui_surface *surface); // Healing and restore, after a build.

// theme.c
spfx_color ui_color(const spfx_ui *ui, spfx_ui_color token);
float ui_points(const spfx_ui *ui, spfx_ui_size size);
const spfx_ui_style *ui_style_of(const spfx_ui *ui, const ui_node *node);

// anim.c
float ui_ease(spfx_ui *ui, float *value, float target, spfx_ui_duration duration);
void ui_wake_at(spfx_ui *ui, uint64_t time_ns);

// record.c
void ui_record(spfx_ui *ui, ui_surface *surface);

#endif
