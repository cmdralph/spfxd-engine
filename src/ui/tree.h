// What the virtual tree (tree.c) and the dragging of its rows (tree_drag.c) share.
#ifndef UI_TREE_PRIVATE_H
#define UI_TREE_PRIVATE_H

#include "ui/widgets.h"

#define TREE_MAX_ROWS  (1 << 24) // A model with a loop in it ends here instead of never.
#define TREE_MAX_DEPTH 1024

typedef struct tree_entry {
  uint64_t node;
  int32_t depth, position, siblings;
  int32_t up, previous; // The rows of its parent and of the sibling shown above it; -1: none.
  bool has_children, open;
} tree_entry;

struct spfx_ui_tree {
  spfx_allocator allocator;
  bas_map open;     // Node to 1.
  uint64_t changes; // Counts changes to `open`.
  BAS_ARRAY(tree_entry) rows;
  uint64_t built_version, built_changes;
  void *built_user;
  bool built;
  uint64_t anchor; // Where a range selection starts.
  uint64_t reveal;
  char find[64];
  size_t find_length;
  uint64_t find_ns;
};

// A node that goes along, and where it was last seen, to notice cheaply when it is gone.
typedef struct tree_carried {
  uint64_t node, parent;
  int64_t index;
} tree_carried;

// A place between or on the rows, as the model's move() wants it and as it is drawn.
typedef struct tree_place {
  bool offered; // There is a place under the pointer and the program takes the nodes there.
  bool into;
  int64_t line;   // Into: the row. Else: the row the line lies above, up to the number of rows.
  int32_t level;  // Of the line, from 0.
  int64_t holder; // The row of `parent`, or -1.
  uint64_t parent, after;
} tree_place;

typedef struct tree_drag {
  uint64_t row;  // The box of the pressed row; 0: nothing that could be dragged is held.
  uint64_t node; // What it showed when pressed, and at which row.
  int64_t at;
  uint8_t mods;
  bool defers; // The press left the selection as it was: it changes if the row is let go without a drag.
  bool on;
  bool dropping; // spfx_ui_tree_end calls move() with `place`.
  BAS_ARRAY(tree_carried) carried;
  BAS_ARRAY(uint64_t) nodes; // Those, as the callbacks take them.
  bas_map among;             // Each of them, to 1.
  uint64_t version;          // The model's when they were last looked for.
  tree_place place;
  uint64_t rest, rest_ns;     // The node the pointer rests on, and since when.
  BAS_ARRAY(uint64_t) sprung; // Closed rows that the drag opened.
  uint64_t scrolled_ns;       // The last step of scrolling near an edge; 0: not near one.
} tree_drag;

typedef struct ui_tree_view {
  ui_rows rows;
  spfx_ui_tree *tree;
  spfx_ui_tree_model model;
  int64_t cursor; // The row that has, or last had, the focus.
  uint64_t cursor_node;
  int64_t reveal, target; // Row + 1: to be scrolled to; to be focused when built.
  int64_t heir;
  uint64_t heir_id, activated;
  ui_anchor anchor;
  tree_drag drag;
} ui_tree_view;

// ---- tree.c ----

// Rebuilds the list of rows if the model or what is open changed.
void ui_tree_flatten(spfx_ui_tree *tree, const spfx_ui_tree_model *model);
// The row that shows a node, or -1. `near` is where it was.
int64_t ui_tree_row_of(const spfx_ui_tree *tree, uint64_t node, int64_t near);

// ---- tree_drag.c ----

void ui_tree_drag_init(spfx_ui *ui, ui_tree_view *v);
void ui_tree_drag_free(spfx_ui *ui, ui_tree_view *v);
// True if the model lets rows be dragged.
bool ui_tree_draggable(const ui_tree_view *v);
// A row was pressed. `defers` when the selection has not been changed for it yet.
void ui_tree_drag_press(ui_tree_view *v, uint64_t row_id, uint64_t node, int64_t at, uint8_t mods,
                        bool defers);
// Before the rows are built: starts, drops or gives up a drag and opens rows it rests on. The list of rows is
// current afterwards.
void ui_tree_drag_update(spfx_ui *ui, ui_surface *s, const ui_node *n, ui_tree_view *v);
// Scrolls while the pointer is near an edge. Before the rows are planned.
void ui_tree_drag_scroll(spfx_ui *ui, ui_node *n, ui_tree_view *v, double height);
// After the rows are planned: finds the place under the pointer and keeps the dragged row built.
void ui_tree_drag_show(spfx_ui *ui, ui_surface *s, ui_node *n, ui_tree_view *v);
// The label that follows the pointer. After the rows, inside the tree's box.
void ui_tree_drag_label(spfx_ui *ui, ui_tree_view *v);

#endif
