// Controls, editable values, virtual lists and trees, popups and menus. Everything here is made of ui.h
// boxes. Every `box` argument may be NULL; when given, its size, style, tip, id, key and flags apply to the
// widget's outer box. A widget's own arguments override the same fields of its box. A `name` argument is the
// accessible name and, unless the box gives an id or key, the identity.
#ifndef SPFX_UI_WIDGETS_H
#define SPFX_UI_WIDGETS_H

#include <spfx/ui.h>

#ifdef __cplusplus
extern "C" {
#endif

// ---- Controls ----

// A line of text, wrapped with SPFX_UI_WRAP.
SPFX_API void spfx_ui_label(spfx_ui *ui, const char *text, const spfx_ui_box *box);
// A button. True in the one build where pointer, keyboard, pad or a test activated it.
SPFX_API bool spfx_ui_button(spfx_ui *ui, const char *text, const spfx_ui_box *box);
// A check box bound to `*value`; true when it changed. SPFX_UI_MIXED shows a dash.
SPFX_API bool spfx_ui_checkbox(spfx_ui *ui, const char *text, bool *value, const spfx_ui_box *box);
// A progress or health bar; `fraction` is clamped to 0..1. `name` is spoken, not drawn.
SPFX_API void spfx_ui_progress(spfx_ui *ui, const char *name, float fraction, const spfx_ui_box *box);
// An image; `uv` in 0..1, zero means all of it. An empty `name` marks it as decoration.
SPFX_API void spfx_ui_image(spfx_ui *ui, const char *name, spfx_texture texture, spfx_rect uv,
                            const spfx_ui_box *box);
// Takes up the free space between siblings.
SPFX_API void spfx_ui_spacer(spfx_ui *ui);
// A dividing line across the parent's layout.
SPFX_API void spfx_ui_separator(spfx_ui *ui);
// A drop-down choice among `count` items; true when `*index` changed. Long lists are virtual.
SPFX_API bool spfx_ui_combo(spfx_ui *ui, const char *name, int *index, const char *const *items, int count,
                            const spfx_ui_box *box);
// A row of tabs; true when `*active` changed. The caller builds the active page.
SPFX_API bool spfx_ui_tabs(spfx_ui *ui, const char *name, int *active, const char *const *titles, int count,
                           const spfx_ui_box *box);
// A divider that drags `*size` (points) within [min, max]. `panel` says which neighbour the caller sizes
// with it: SPFX_UI_START the one before, SPFX_UI_END the one after.
SPFX_API void spfx_ui_splitter(spfx_ui *ui, const char *name, spfx_ui_align panel, float *size, float min,
                               float max);

// ---- Editable values ----

// An edit has phases, so a program can preview while it moves and record one undo step when it ends: BEGAN,
// CHANGED any number of times, then one of COMMITTED or CANCELLED, unless the box stops being built (see
// spfx_ui_is_editing). Several may arrive together.
enum {
  SPFX_UI_EDIT_BEGAN = 1u << 0,
  SPFX_UI_EDIT_CHANGED = 1u << 1, // The value was written.
  SPFX_UI_EDIT_COMMITTED = 1u << 2,
  SPFX_UI_EDIT_CANCELLED = 1u << 3, // Escape: the value is what it was at BEGAN.
  // Enter (or a pad's accept) was pressed in a spfx_ui_field: with COMMITTED if there was an edit, alone if
  // nothing had been changed. An edit that ends any other way doesn't have it. Numbers and sliders never
  // return it.
  SPFX_UI_EDIT_ENTERED = 1u << 4
};

typedef struct spfx_ui_field_desc {
  spfx_ui_box box;
  const char *placeholder;
  bool select_all_on_focus;
} spfx_ui_field_desc;

// A one-line text field over a NUL-terminated buffer of `capacity` bytes. Once the user has typed, the
// field's own text wins over outside writes and is put in the buffer on every call until the edit ends;
// before that it follows the buffer. Text that does not fit is cut between graphemes. A NULL `desc` means
// all defaults.
//
// A field built inside a row of a list or tree has the keys while it has the focus: arrows, letters, Home,
// End, Page Up and Down, Delete, Enter and Escape don't reach the row. Enter and Escape give the focus back
// to the row. If the row is scrolled wholly out of view the field loses the focus to the row and the edit is
// finished, not lost: this call returns SPFX_UI_EDIT_COMMITTED, without ENTERED, and the buffer holds what
// was typed; if nothing had been typed it returns 0. A number in such a row behaves the same way.
SPFX_API uint32_t spfx_ui_field(spfx_ui *ui, const char *name, char *buffer, size_t capacity,
                                const spfx_ui_field_desc *desc);

typedef struct spfx_ui_number_desc {
  spfx_ui_box box;
  double min, max;    // Both 0: unlimited.
  double step;        // Per point dragged; 0 means 0.01.
  int decimals;       // 0 means up to 3, without trailing zeros.
  const char *prefix; // A drag handle inside the box, such as "X".
  const char *unit;   // "m", "deg".
} spfx_ui_number_desc;

// A number that is dragged, or clicked and typed, including sums such as 3*16+2. While it is edited its own
// value is written to `*value` on every call. Text that does not give a finite number is not applied. The
// wheel never changes it.
SPFX_API uint32_t spfx_ui_number(spfx_ui *ui, const char *name, double *value,
                                 const spfx_ui_number_desc *desc);
// A slider over [min, max].
SPFX_API uint32_t spfx_ui_slider(spfx_ui *ui, const char *name, double *value, double min, double max,
                                 const spfx_ui_box *box);

// ---- Virtual list ----

typedef struct spfx_ui_list_desc {
  spfx_ui_box box;
  int64_t count;
  spfx_ui_size row_height;                  // Zero means the ROW_H token.
  uint64_t (*key)(void *user, int64_t row); // Stable row identity; NULL uses the row number.
  void *user;
  bool stick_to_end;  // Logs: follows new rows while scrolled to the end.
  uint16_t row_style; // Of every row; 0: its usual one. For rows that hold several things side by side, which
                      // light up one by one and not as a whole.
  // A box with a `key` inside a row is known by it in whatever row it stands, so that the focus, a press and
  // what it remembers go with it there. For a grid of things that move up when one before them goes.
  bool keyed_cells;
} spfx_ui_list_desc;

// Starts a scrolling list of `count` rows of one height.
SPFX_API void spfx_ui_list_begin(spfx_ui *ui, const char *name, const spfx_ui_list_desc *desc);
// Yields the next row to build: those in view, a few around them, and the focused or edited one. Opens that
// row's box (its content lays out in a row), closing the one before. False when there are no more.
SPFX_API bool spfx_ui_list_next(spfx_ui *ui, int64_t *row);
// Ends the list.
SPFX_API void spfx_ui_list_end(spfx_ui *ui);
// Scrolls the list with this id until `row` shows.
SPFX_API void spfx_ui_list_reveal(spfx_ui *ui, spfx_ui_id list, int64_t row);

// ---- Virtual tree ----

typedef struct spfx_ui_tree spfx_ui_tree; // What is open and scrolled to. The caller owns it.

typedef enum spfx_ui_select_mode {
  SPFX_UI_SELECT_SET = 0,
  SPFX_UI_SELECT_ADD,
  SPFX_UI_SELECT_REMOVE
} spfx_ui_select_mode;

// The caller's hierarchy. Node 0 is the invisible root; the others are stable non-zero ids. The tree never
// edits it itself: it asks for a move, and the program does it. A callback may be asked about a node that has
// just gone, and returns zero. All up to `select` are needed.
typedef struct spfx_ui_tree_model {
  void *user;
  uint64_t version; // Change it when children or their order change; 0: read again every build.
  int64_t (*child_count)(void *user, uint64_t node);
  uint64_t (*child)(void *user, uint64_t node, int64_t index);
  uint64_t (*parent)(void *user, uint64_t node);
  const char *(*name)(void *user, uint64_t node); // For type-to-find and screen readers.
  bool (*selected)(void *user, uint64_t node);
  void (*select)(void *user, const uint64_t *nodes, int64_t count, spfx_ui_select_mode mode);
  // Rows can be dragged to another place when both of these are set. A press on a row that isn't selected
  // still selects it at once, and with Shift a range. A press on a selected row, a press with Cmd (Ctrl) and
  // a finger's press change the selection when let go without a drag. Dragging a selected row takes the
  // whole selection in the order of the tree; another row goes alone. Dragging itself never changes the
  // selection, and giving a drag up leaves it as the press did. A node inside another node that goes along is
  // not listed: it travels with it.

  // Whether these nodes may go below `parent` (0: the root), right after its child `after` (0: first). Asked
  // every frame while the drag is over a place, so keep it cheap. A place inside one of the nodes is refused
  // without asking.
  bool (*can_move)(void *user, const uint64_t *nodes, int64_t count, uint64_t parent, uint64_t after);
  // Moves them there, keeping their order. Called at most once per drop, by spfx_ui_tree_end, when all rows
  // are built; change `version` if it is not 0. `after` is never one of `nodes`. A drop where the nodes
  // already are is passed on like any other.
  void (*move)(void *user, const uint64_t *nodes, int64_t count, uint64_t parent, uint64_t after);
  bool no_find; // Typed letters don't look for a row, so they stay shortcuts.
} spfx_ui_tree_model;

typedef struct spfx_ui_tree_row {
  uint64_t node;
  spfx_ui_id id; // The row's box, for signals and context menus.
  int depth;
  bool open, has_children, selected;
} spfx_ui_tree_row;

typedef struct spfx_ui_tree_result {
  uint64_t activated; // Double click or Enter on this node, else 0.
} spfx_ui_tree_result;

// Creates empty tree state. A zero allocator means the C heap.
SPFX_API spfx_ui_tree *spfx_ui_tree_create(spfx_allocator allocator);
// Destroys it. NULL is ignored.
SPFX_API void spfx_ui_tree_destroy(spfx_ui_tree *tree);
// Opens or closes a node.
SPFX_API void spfx_ui_tree_set_open(spfx_ui_tree *tree, uint64_t node, bool open);
// True if the node is open.
SPFX_API bool spfx_ui_tree_is_open(const spfx_ui_tree *tree, uint64_t node);
// At the next build, opens the node's ancestors and scrolls to it.
SPFX_API void spfx_ui_tree_reveal(spfx_ui_tree *tree, uint64_t node);

// Starts a tree with arrow keys, type-to-find, range and multiple selection, and dragging if the model
// allows it.
SPFX_API void spfx_ui_tree_begin(spfx_ui *ui, const char *name, spfx_ui_tree *tree,
                                 const spfx_ui_tree_model *model, const spfx_ui_box *box);
// Yields the next visible row, with its box open and its indent and chevron already in it, closing the one
// before. False when there are no more.
SPFX_API bool spfx_ui_tree_next(spfx_ui *ui, spfx_ui_tree_row *row);
// Ends the tree.
SPFX_API spfx_ui_tree_result spfx_ui_tree_end(spfx_ui *ui);

// ---- Popups and menus ----

// A popup's name belongs to the box that is open where it is used, so open it and begin it inside the same
// box. Popups draw above everything, keep a small distance from every edge of the surface and close on
// Escape, pad cancel or a press outside. To cover the whole surface, as a pause screen may, use an ordinary
// box.

// Opens the popup `name` below the last box, SPFX_UI_N_SPACE_S apart from it (above it when there is no
// room), or at the pointer when a pointer opened it.
SPFX_API void spfx_ui_popup_open(spfx_ui *ui, const char *name);
// True while it is open: build its content, then call spfx_ui_popup_end.
SPFX_API bool spfx_ui_popup_begin(spfx_ui *ui, const char *name, const spfx_ui_box *box);
// Ends the popup content.
SPFX_API void spfx_ui_popup_end(spfx_ui *ui);
// Closes the innermost open popup.
SPFX_API void spfx_ui_popup_close(spfx_ui *ui);

// Menus are data, so one array can feed context menus, the menu bar and, later, the system's own.
typedef struct spfx_ui_menu_item {
  uint32_t command; // Returned when chosen. Zero with no label is a separator.
  const char *label;
  uint8_t mods; // Shortcut: shown beside the item, and live while the menu bar is built.
  uint32_t key;
  bool disabled, checked;
  const struct spfx_ui_menu_item *items; // Submenu.
  int count;
  // The item's tooltip, also when it is disabled: that is where a menu says why something can't be done now.
  // Arrows reach a disabled item that has one, without being able to choose it. It is also the item's
  // description for screen readers. NULL: none.
  const char *tip;
} spfx_ui_menu_item;

// Gives the box `target` a context menu. A secondary click opens it at the pointer; the Menu key and the
// pad's menu button open it below the box that has the focus, and spfx_ui_perform with SPFX_UI_ACT_MENU
// below `target`, or below the part of them that is in view. A menu that hangs from a box keeps
// SPFX_UI_N_SPACE_S from it, above it as well. Returns the chosen command once, else 0.
SPFX_API uint32_t spfx_ui_context_menu(spfx_ui *ui, spfx_ui_id target, const spfx_ui_menu_item *items,
                                       int count);
// A menu bar across the current box. Returns the chosen command once, else 0.
SPFX_API uint32_t spfx_ui_menu_bar(spfx_ui *ui, const spfx_ui_menu_item *menus, int count);

#ifdef __cplusplus
}
#endif
#endif
