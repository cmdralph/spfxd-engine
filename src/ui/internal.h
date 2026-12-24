// What the files of src/ui share. Nothing outside src/ui includes this, except its tests.
//
// How an update goes, per surface: ui_route applies queued events up to the next one that some box must see;
// the program's build function declares boxes with ui_open and ui_close; ui_build_end heals and drops nodes;
// ui_layout places them; and the whole repeats until nothing new happened. ui_record then writes the draw
// list. Widgets are functions that open a box, read ui_signal_of and ui_event_of, and fill in its ui_decl.
#ifndef UI_INTERNAL_H
#define UI_INTERNAL_H

#include "base/base.h"
#include "text/text.h"
#include "ui/paint.h"
#include <math.h>
#include <spfx/ui_widgets.h>

#define UI_MAX_BOXES      65536u
#define UI_MAX_DEPTH      64
#define UI_MAX_PASSES     8
#define UI_MAX_SURFACES   64
#define UI_MAX_EVENTS     1024
#define UI_MAX_POPUPS     16
#define UI_MAX_STYLES     1024
#define UI_MAX_EVENT_TEXT (1024u * 1024u)
#define UI_SCROLL_MEMORY  1024
#define UI_NODE_BLOCK     256u
#define UI_HELD_KEYS      32
#define UI_SLOP_MOUSE     4.0f // How far a pointer moves before a press becomes a drag, points.
#define UI_SLOP_TOUCH     8.0f
#define UI_SLOP_CLICK     4.0f // Between two clicks a hand that means the same place moves no further, points.

typedef enum ui_widget { // What made the box; decides its default role, style, keys and cursor.
  UI_W_BOX = 0,
  UI_W_LABEL,
  UI_W_BUTTON,
  UI_W_CHECKBOX,
  UI_W_PROGRESS,
  UI_W_IMAGE,
  UI_W_SEPARATOR,
  UI_W_SPACER,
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
  UI_W_MENU, // The popup that holds a menu's items.
  UI_W_MENU_BAR,
  UI_W_MENU_ITEM,
  UI_W_TOOLTIP,
  UI_W_OVERLAY, // The layer that holds popups. Made by the toolkit.
  UI_W_COUNT
} ui_widget;

enum { UI_IS_CHECKED = 1, UI_IS_SELECTED = 2, UI_IS_EXPANDED = 4, UI_IS_COLLAPSED = 8 }; // ui_decl.state

// Keys a focused box wants. What it doesn't take goes on to shortcuts and then to navigation. ui_open fills
// in the widget's usual ones; a widget may change them after opening.
enum {
  UI_KEYS_ACTIVATE = 1, // Enter, Space and pad accept, reported as an activation.
  UI_KEYS_X = 2,        // Left and right.
  UI_KEYS_Y = 4,        // Up and down.
  UI_KEYS_PAGES = 8,    // Home, End, Page Up and Page Down.
  UI_KEYS_TEXT = 16,    // Text, compositions, pastes and editing keys.
  UI_KEYS_FIND = 32,    // Typed characters, to find a row by name.
  // A field inside a row: up, down, the pages and Escape are its own too, so that the row never sees them.
  UI_KEYS_ROW = 64
};

typedef enum ui_place { // Where a popup goes. The layout flips and clamps it to stay inside the surface.
  UI_PLACE_CENTER = 0,
  UI_PLACE_BELOW,  // Under its anchor, else above: lists and the menu bar's menus, which touch it.
  UI_PLACE_APART,  // As BELOW with a little space between: menus and popups that hang from a box.
  UI_PLACE_BESIDE, // Right of its anchor, else left: submenus.
  UI_PLACE_POINT   // Top left at the anchor's corner, else on the other sides of it.
} ui_place;

typedef struct ui_node ui_node;
typedef struct ui_surface ui_surface;
typedef void (*ui_paint_fn)(spfx_ui_draw *draw, const ui_node *node); // Carets, selections, fills.
typedef void (*ui_placed_fn)(spfx_ui *ui, ui_surface *surface, ui_node *node);

// Everything declared in one build. Strings live in the surface's build arena, until its next build ends.
typedef struct ui_decl {
  spfx_ui_box box;
  const char *value;   // Shown in dumps and to screen readers.
  ui_paint_fn paint;   // Drawn over the box's own look.
  ui_paint_fn over;    // Drawn over the box and all it holds: where a dragged row would go.
  ui_placed_fn placed; // Called after each layout, when the rectangles are known.
  int32_t level, position, set_size;
  uint8_t widget;      // ui_widget
  uint8_t state;       // UI_IS_*
  uint8_t keys;        // UI_KEYS_*
  uint8_t cursor;      // spfx_ui_cursor, never DEFAULT.
  uint16_t actions;    // Bit 1 << spfx_ui_action for those it handles besides activate, focus, show and menu.
  bool no_tab;         // Focusable, but Tab passes it by: rows of a list.
  bool drags;          // Uses drags itself, so a finger moving on it doesn't scroll.
  bool chevron;        // Opens and closes its row of a tree.
  bool reachable;      // Disabled, but the focus can stand on it, to read why.
  bool context_menu;   // Takes secondary clicks.
  bool no_click_focus; // A press never gives it the focus, so the keyboard stays with a game being tuned.
  bool cancels;        // While it is edited, Escape goes to it, whatever has the focus.
  bool keyed_cells;    // A list whose rows hold boxes that are known by their keys alone.
  float grab;          // Points its hit area reaches beyond it, over its neighbours: splitters.
  // Popups only.
  uint8_t place;    // ui_place
  uint64_t beside;  // The box it belongs to, or 0 to use `anchor`.
  spfx_rect anchor; // Surface points.
  // Virtual lists. The list says how long all its rows are and which part of that its rows cover; if what
  // shows after layout isn't covered, the surface builds again. Rows say where they sit.
  double extent; // Points; 0: measured from the children.
  double covered_from, covered_to;
  double at; // Offset from the top of the parent's content, when `placed_at` is set.
  bool placed_at;
} ui_decl;

typedef struct ui_animation {
  struct ui_animation *next;
  uint32_t channel;
  float from, to;
  uint64_t start_ns, length_ns;
} ui_animation;

enum { UI_X = 0, UI_Y = 1 }; // Axes, for the arrays below.

struct ui_node {
  uint64_t id;
  uint32_t index, parent, first_child, last_child, next; // Node indices; 0 is none.
  uint32_t ordinal, child_count;                         // Its place among its siblings; its children.
  uint32_t repeats;                                      // Later siblings of the same name in this build.
  uint32_t order, end; // Its place in ui_surface.order, and one past its last descendant's.
  uint64_t born, pass; // The builds that made it and that last declared it.
  ui_decl decl;

  spfx_rect rect, clip; // From the last layout, surface points. `clip` holds what its ancestors show.
  double scroll[2];     // Points.
  double content[2];    // Size of what it holds with its padding: scrolls when larger than the box.
  bool disabled;        // Itself or an ancestor.
  uint32_t sticks;      // A sticky box: the scrolling box whose top it keeps to; else 0.
  spfx_color ink;       // What those inside inherit, as last recorded.
  float alpha;
  bool passthrough; // Itself or an ancestor.
  bool invisible;   // Itself or an ancestor is faded out, so it takes no input.
  bool takes;       // Takes the pointer.

  double pos[2], size[2], pad[2][2], gap; // Layout, before snapping to pixels.
  double fit[2], least[2];                // The size it wants, and how far it shrinks when space is short.
  double holds;                           // Height of its text or children, with padding around text only.
  double base;                            // Its first text's baseline below its top; negative: none.
  double capitals;                        // How far that text's capital letters reach above the baseline.
  double safe[2][2];                      // Insets it overlaps, from the last layout.
  const txt_layout *text;                 // NULL, or valid while text_frame is the current one.
  uint64_t text_frame;
  float text_limit; // Pixels its text may take across; 0: all it wants.
  int text_lines;   // Most lines; 0: all.

  float hover_t, press_t; // Built-in fades, 0..1.
  float shown_t;          // A popup or tooltip that has just opened fades in; 1 for every other box.
  float bar_t;            // How much its scrollbars show, 0..1.
  float bar_hot_t[2];     // Per axis: the pointer is on the bar or holds it, 0..1.
  double scroll_seen[2];  // To notice that it scrolled, and when.
  uint64_t scrolled_ns;
  ui_animation *animations;
  void *state; // spfx_ui_state
  size_t state_size;
  void *widget; // The widget's own memory, apart from the program's `state`.
  void (*widget_free)(spfx_ui *ui, void *widget);
  uint64_t looks; // Hash of what it shows, in audit mode only.
};

// A queued event. Positions are points already. A performed action has type NONE and `action` set.
typedef struct ui_event {
  spfx_ui_event e;
  uint64_t target;
  uint8_t action; // spfx_ui_action
  bool taken;     // What spfx_ui_feed answered.
} ui_event;

typedef struct ui_popup {
  uint64_t id, focus_before;
  uint64_t from;   // The box it was opened in.
  uint64_t opened; // The build that opened it. It closes if a later one doesn't declare it.
  bool shown, modal;
  // Decided when it opened, for the widget to copy into the popup's ui_decl. Pushing leaves them zero.
  uint8_t place;
  uint64_t beside;
  spfx_rect anchor;
} ui_popup;

typedef struct ui_shortcut {
  uint64_t scope;
  uint32_t key;
  uint8_t mods;
} ui_shortcut;

typedef struct ui_scroll_memory {
  uint64_t id;
  double scroll[2];
} ui_scroll_memory;

// A theme under someone's preferences: what every token, size and duration is looked up in.
typedef struct ui_scheme {
  spfx_ui_theme theme;
  spfx_ui_prefs prefs;
  spfx_ui_mode mode;                  // Which of the theme's colours the preferences ask for.
  spfx_color colors[SPFX_UI_C_COUNT]; // Those, with the person's accent.
  float points[SPFX_UI_N_COUNT];      // The theme's numbers at the density asked for, none below zero.
} ui_scheme;

struct ui_surface {
  spfx_ui_surface handle;
  spfx_ui_surface_desc desc;
  float scale;    // Pixels per point, with the user's zoom.
  spfx_vec2 size; // Points.
  // Its own theme, preferences or both, with the context's for what it lacks. Allocated when first given one
  // and then kept, because ui.scheme may point here when the program takes them away.
  ui_scheme *scheme;
  bool own_theme, own_prefs;

  // Room for the last build's nodes beside this one's. Blocks never move, so a ui_node * is good for a build.
  ui_node *blocks[UI_MAX_BOXES * 2 / UI_NODE_BLOCK + 1];
  uint32_t node_count; // Indices handed out so far, with the unused 0.
  BAS_ARRAY(uint32_t) free_nodes;
  bas_map by_id; // Identity to node index.
  uint32_t root, overlay;
  bool grabs;                // Some box has a `grab`.
  uint32_t box_count;        // Declared in this build.
  BAS_ARRAY(uint32_t) order; // The tree's order: parents before children, popups last.
  // The order of drawing when something is sticky, which lies over what was declared after it; else empty.
  BAS_ARRAY(uint32_t) painted, waiting;
  bas_arena build_arenas[2]; // This build's strings and the last one's.
  int build_arena;           // Which is this build's.
  ui_scroll_memory forgotten[UI_SCROLL_MEMORY];
  uint32_t forgotten_next;

  BAS_ARRAY(ui_event) events;
  int event_head;
  bas_arena event_text;

  uint64_t hot, active, focus; // The clickable box under the pointer, the one holding it, the keyboard's.
  uint64_t under;              // Front-most box under the pointer that takes it.
  int under_bar;               // Axis + 1 when the pointer is on that box's scrollbar.
  uint64_t through; // Front-most box there with a cursor that lets the pointer through, if none takes it.
  uint64_t over;    // Front-most box under the pointer that has a tip, taking it or not.
  uint64_t over_since_ns;
  uint64_t editing;   // The field or number being edited. The widget sets and clears it.
  bool was_editing;   // As of the last finished build.
  bool commit_edit;   // This build must end the edit, because the user is going elsewhere.
  bool focus_visible; // Keys or a pad are in use.
  bool pointer_inside, pointer_locked, touch;
  spfx_vec2 pointer, press_at, drag;
  uint8_t press_mods, press_clicks;
  uint64_t press_on;     // What the last press landed on,
  uint8_t press_earlier; // and how many of the platform's quick series went to something else before it.
  uint8_t mods;          // As of the last pointer event.
  // Whoever acted last leads: true once the pointer moved, pressed or scrolled after the last key, pad press
  // or text. A pointer that only rests doesn't take over from keys.
  bool pointer_led;
  uint32_t takeovers; // Counts each change of pointer_led.
  bool dragging;
  uint8_t feed_down, feed_taken; // Buttons held, as spfx_ui_feed saw them, and those the UI took.
  bool game_drag;                // A press the UI didn't take is held, so nothing here is hovered.
  uint32_t held_keys[UI_HELD_KEYS];
  int held_key_count;

  // What this build is told. Each is told to one build only.
  uint64_t signal_id; // Whom `signal` and `routed` are for.
  spfx_ui_signal signal;
  ui_event routed;
  uint64_t released;        // The box the pointer was let go from.
  ui_shortcut hit_shortcut; // Key 0: none.
  bool redeliver;           // The box had been renamed, so the next build is told instead.

  ui_popup popups[UI_MAX_POPUPS];
  int popup_count;
  BAS_ARRAY(ui_shortcut) shortcuts;

  uint64_t bar_node; // Whose scrollbar is held, with the axis and where on the thumb.
  int bar_axis;
  float bar_grab;
  uint64_t pan_node; // Moved by a finger, or still gliding.
  bool panning, gliding;
  spfx_vec2 pan_speed, pan_moved; // Points per second; points since the last update.
  uint64_t pan_ns;

  // Set by each build for a row that is being dragged: Escape gives it up, and the cursor says whether the
  // place it is over takes it.
  bool context_by_key; // This build's context request came from the Menu key or the pad.
  uint64_t carrying;
  uint8_t drag_cursor; // spfx_ui_cursor; 0: nothing is dragged.

  uint64_t reveal; // Scrolled into view after the next layout.
  bool dirty;      // Build at the next update, or once more in this one.
  bool force_present, built, doomed, fading;
  uint64_t wake_ns, fade_ns;
  uint64_t audit_reported;
  spfx_ui_cursor cursor;
  bool text_input_on;
  spfx_rect text_input_at;

  BAS_ARRAY(ui_quad) quads;
  BAS_ARRAY(ui_cmd) cmds;
  ui_draw_list list;
};

typedef struct ui_style_entry {
  uint64_t name_hash;
  spfx_ui_style style;
} ui_style_entry;

struct spfx_ui {
  spfx_allocator allocator;
  spfx_diag_sink diag;
  spfx_ui_host host;
  ui_scheme usual;         // The context's own.
  const ui_scheme *scheme; // The one of the surface being worked on, otherwise the usual one. Never NULL.
  bool audit;
  bool system_fonts; // Not bundled_fonts_only.
  txt_system *text;
  ui_painter painter;
  bas_slots surface_slots;
  ui_surface *surfaces[UI_MAX_SURFACES];
  BAS_ARRAY(ui_style_entry) styles; // The index is the class number.
  char *clipboard;                  // Used when the host has none.
  size_t clipboard_size;
  uint64_t frame, now_ns;
  bool updating;
  bool said_boxes, said_depth, said_duplicate, said_dead;

  // Only while a build function runs.
  ui_surface *building;
  bas_arena *arena; // For strings of the boxes being declared.
  uint32_t stack[UI_MAX_DEPTH + 1];
  int depth;   // Of the innermost open box. The root is 0.
  int ignored; // Boxes open beyond a limit.
  uint64_t last, pass;
  ui_node spare; // Stands in for a box beyond a limit. Its id is 0.
};

static inline ui_node *ui_at(const ui_surface *surface, uint32_t index) {
  return &surface->blocks[index / UI_NODE_BLOCK][index % UI_NODE_BLOCK];
}
static inline bool ui_within(const ui_node *node, const ui_node *ancestor) { // Or the same box.
  return node->order >= ancestor->order && node->order < ancestor->end;
}
static inline bool ui_inert(const ui_node *node) {
  return node->disabled || node->invisible;
}
static inline bool ui_contains(spfx_rect r, spfx_vec2 p) {
  return p.x >= r.x && p.y >= r.y && p.x < r.x + r.w && p.y < r.y + r.h;
}
// The boxes from back to front, `order.count` of them.
static inline const uint32_t *ui_painted(const ui_surface *surface) {
  return surface->painted.count ? surface->painted.items : surface->order.items;
}

// ---- sticky.c ----

// Moves a sticky box to where it is seen, once its parent and scrolling box are placed.
void ui_stick(const ui_surface *surface, ui_node *node);
void ui_paint_order(spfx_ui *ui, ui_surface *surface); // After a layout.
// How much of the top of `scroller` the headings above `node` can cover.
double ui_sticky_cover(const ui_surface *surface, const ui_node *node, uint32_t scroller);

// ---- context.c ----

ui_surface *ui_surface_of(spfx_ui *ui, spfx_ui_surface surface); // NULL, and said once, if dead.
// The node with this identity on whichever surface has it, the one being built first. NULL if none.
ui_node *ui_find_node(const spfx_ui *ui, uint64_t id, ui_surface **surface);
void ui_changed(spfx_ui *ui); // Theme, preferences or fonts: every surface builds and draws again.

// ---- host.c ----

// The host's clipboard, or one of the toolkit's own. Reading answers with a PASTE event.
void ui_clipboard_write(spfx_ui *ui, const char *text);
void ui_clipboard_read(spfx_ui *ui, ui_surface *surface);
// Starts or moves text input, or stops it when `caret` (points) is NULL. Cheap to repeat.
void ui_text_input(spfx_ui *ui, ui_surface *surface, const spfx_rect *caret);
// Holds the pointer while a number is dragged. Letting go of the box ends it.
void ui_pointer_lock(spfx_ui *ui, ui_surface *surface, bool locked);
void ui_show_cursor(spfx_ui *ui, ui_surface *surface);

// ---- build.c ----

// Declares a box and returns its node, never NULL (the spare node takes overflow). `name` is the identity
// when the box gives no key or id, and the accessible name when it gives no label. Popups and tooltips go to
// the overlay whatever box is open.
ui_node *ui_open(spfx_ui *ui, const spfx_ui_box *box, ui_widget widget, const char *name);
void ui_close(spfx_ui *ui);
ui_node *ui_node_by_id(const ui_surface *surface, uint64_t id); // NULL if absent.
// The identity that a popup or tooltip of this name has when opened inside the current box.
uint64_t ui_popup_id(const spfx_ui *ui, const char *name);
void ui_build_begin(spfx_ui *ui, ui_surface *surface);
void ui_build_end(spfx_ui *ui, ui_surface *surface);
void ui_nodes_free(spfx_ui *ui, ui_surface *surface);

// ---- layout.c, text_box.c ----

// Places every box of the last build.
void ui_layout(spfx_ui *ui, ui_surface *surface);
// The node's text as it was laid out, or NULL if it has none. Good until the update ends.
const txt_layout *ui_text_of(spfx_ui *ui, const ui_surface *surface, ui_node *node);
// Where the node's icon and text go, in surface points, with the text at its own size. Zero for what it
// lacks.
void ui_content_of(spfx_ui *ui, const ui_surface *surface, ui_node *node, spfx_rect *icon, spfx_rect *text);
// The layout's own use: the width that the icon and text want on their own; then the height they take in the
// width they got, and the fewest points of it that still show a line; then what a smaller height leaves of
// them. All in points, without padding.
double ui_text_width(spfx_ui *ui, const ui_surface *surface, ui_node *node);
double ui_text_height(spfx_ui *ui, const ui_surface *surface, ui_node *node, double width, double *least);
void ui_text_cut(spfx_ui *ui, const ui_surface *surface, ui_node *node, double height);
// The height of the line that fields, numbers and combos draw themselves; 0 for every other box.
double ui_value_height(spfx_ui *ui, const ui_surface *surface, const ui_node *node);
// Sets `base` and `capitals` for the box's own text or value in a box of this height. False if it has none.
bool ui_text_base(spfx_ui *ui, const ui_surface *surface, ui_node *node, double height);
float ui_text_points(const spfx_ui *ui, const ui_node *node); // Its text size with the user's scale.
// A row height as whole pixels, in points and exact enough to multiply by ten million. A row token grows with
// the user's text size.
double ui_row_height(const spfx_ui *ui, const ui_surface *surface, spfx_ui_size height);

// ---- scroll.c ----

// How far the node can scroll along an axis, in points.
double ui_scroll_max(const ui_node *node, int axis);
// Scrolls the innermost box from `from` outwards that can move that way, per axis. True if one moved.
bool ui_scroll_by(ui_surface *surface, ui_node *from, double dx, double dy);
// Scrolls ancestors until the node shows. True if one moved, so boxes need placing again.
bool ui_scroll_to(ui_surface *surface, const ui_node *node);
// The scrollbar along an axis, over the content. False if there is nothing to scroll.
bool ui_scrollbar(const spfx_ui *ui, const ui_node *node, int axis, spfx_rect *track, spfx_rect *thumb);
void ui_bar_press(const spfx_ui *ui, ui_surface *surface, ui_node *node, int axis);
void ui_bar_drag(const spfx_ui *ui, ui_surface *surface);
// A finger moving content: begin after the slop, move, let go with the speed it had, and glide each update.
bool ui_pan_begin(const spfx_ui *ui, ui_surface *surface, ui_node *from, spfx_vec2 moved);
void ui_pan_move(ui_surface *surface, spfx_vec2 delta);
void ui_pan_end(ui_surface *surface);
void ui_pan_step(const spfx_ui *ui, ui_surface *surface);

// ---- input.c, route.c ----

typedef struct ui_hit {
  ui_node *node; // The front-most box that takes the pointer, or NULL.
  int bar;       // Scrollbar axis + 1 when it is the node's scrollbar.
  bool blocked;  // A modal popup is in front of everything there.
} ui_hit;
ui_hit ui_hit_test(const spfx_ui *ui, const ui_surface *surface, spfx_vec2 point, bool secondary);
// The front-most box there that lets the pointer through but has a cursor, or 0.
uint64_t ui_through(const ui_surface *surface, spfx_vec2 point);
ui_node *ui_click_target(const ui_surface *surface, ui_node *hit); // Innermost clickable box, or NULL.
ui_node *ui_context_target(const ui_surface *surface,
                           ui_node *hit);        // Innermost with a context menu, or NULL.
void ui_hover(spfx_ui *ui, ui_surface *surface); // Finds `hot` and `over` in the current layout.

// What a focused box does with keys; nothing while it is disabled or hidden. NULL is allowed.
uint8_t ui_keys_of(const ui_node *focus);
typedef enum ui_use { // What a key or pad press does, decided the same way when fed and when routed.
  UI_USE_NONE = 0,
  UI_USE_FOCUS,   // The focused box handles it itself.
  UI_USE_CANCEL,  // The edited box does, which need not be the focused one.
  UI_USE_ABANDON, // Escape and pad cancel while something is dragged.
  UI_USE_ACTIVATE,
  UI_USE_CONTEXT,
  UI_USE_SHORTCUT,
  UI_USE_CLOSE, // The newest popup.
  UI_USE_STEP,
  UI_USE_MOVE,
  UI_USE_SCROLL,
  UI_USE_BLOCKED // A popup keeps it from the program.
} ui_use;
ui_use ui_use_of(const ui_surface *surface, const spfx_ui_event *event);

// Applies queued events until one gives this build something to act on; true if it did. `*consumed` is set
// when any event was applied.
bool ui_route(spfx_ui *ui, ui_surface *surface, bool *consumed);
void ui_signals_clear(ui_surface *surface);
// True for a clickable box while the pointer is over it or anything in it, so a row keeps its look while the
// pointer is on a button inside. False while the pointer is held by a box elsewhere.
bool ui_hovered(const ui_surface *surface, const ui_node *node);
// What happened to the box, for this build only. The build told of a release still sees `dragging` and the
// final `drag`, so the last movement counts. A double click is reported with its second activation.
spfx_ui_signal ui_signal_of(const ui_surface *surface, const ui_node *node);
// The key, text, composition, paste, nav or performed action meant for this box in this build, or NULL.
const ui_event *ui_event_of(const spfx_ui *ui, const ui_node *node);
void ui_release_pointer(spfx_ui *ui, ui_surface *surface); // Ends a press without activating.

// ---- focus.c ----

void ui_focus_set(ui_surface *surface, uint64_t id);            // Also scrolls it into view.
bool ui_focus_step(ui_surface *surface, int step);              // Tab: +1 or -1. True if it moved.
bool ui_focus_move(ui_surface *surface, spfx_ui_nav direction); // Arrows and pad. True if it moved.
void ui_focus_settle(ui_surface *surface, uint64_t pass);       // After a build, before nodes are dropped.
void ui_focus_click(ui_surface *surface, ui_node *hit);         // What a press does to the focus.
// The popup stack. Pushing remembers the focus and takes it inside when the popup is first built; closing
// gives it back. Pushing an open popup closes those above it.
void ui_popup_push(spfx_ui *ui, ui_surface *surface, uint64_t id, bool modal);
// Whether the focus is in the box, or in a popup that was opened in it.
bool ui_focus_within(const ui_surface *surface, const ui_node *node);
void ui_popup_pop_to(ui_surface *surface, int count);       // Closes the newest until `count` are left.
int ui_popup_index(const ui_surface *surface, uint64_t id); // -1 if not open.
const ui_popup *ui_modal(const ui_surface *surface);        // The newest modal one, or NULL.
// The registration that a key event matches, innermost scope first, or NULL.
const ui_shortcut *ui_shortcut_for(const ui_surface *surface, const spfx_ui_event *event);

// ---- theme.c ----

// Every box asks for these several times a frame, so they are here to be inlined.
static inline spfx_color ui_color(const spfx_ui *ui, spfx_ui_color token) {
  return (unsigned)token < SPFX_UI_C_COUNT ? ui->scheme->colors[token] : (spfx_color){0};
}
static inline float ui_token(const spfx_ui *ui, unsigned token) {
  return token < SPFX_UI_N_COUNT ? ui->scheme->points[token] : 0;
}
static inline float ui_points(const spfx_ui *ui, spfx_ui_size size) { // PT and TOKEN; 0 for the others.
  if (size.kind == SPFX_UI_SIZE_TOKEN) return ui_token(ui, size.token);
  return size.kind == SPFX_UI_SIZE_PT && size.value > 0 ? size.value : 0;
}
extern const uint8_t ui_usual_styles[UI_W_COUNT]; // The class of a widget that names none.
static inline const spfx_ui_style *ui_style_of(const spfx_ui *ui, const ui_node *node) { // Never NULL.
  int style = node->decl.box.style;
  if (!style || style >= ui->styles.count) style = ui_usual_styles[node->decl.widget];
  return &ui->styles.items[style].style;
}
void ui_styles_init(spfx_ui *ui); // Adds the built-in classes.
// Makes every lookup answer for this surface, or for the context if NULL. Returns what was in force, for a
// caller that may itself be inside the work on another surface.
const ui_scheme *ui_scheme_use(spfx_ui *ui, const ui_surface *surface);
const ui_scheme *ui_scheme_of(const spfx_ui *ui, const ui_surface *surface);
// Copies what the surface has of its own. NULL: the context's.
void ui_scheme_set(spfx_ui *ui, ui_surface *surface, const spfx_ui_theme *theme, const spfx_ui_prefs *prefs);

// ---- anim.c ----

void ui_wake_at(spfx_ui *ui, uint64_t time_ns); // Builds the surface being built once more at that time.
void ui_fade(spfx_ui *ui, ui_surface *surface); // Moves hover_t and press_t along, once per update.
uint64_t ui_duration_ns(const spfx_ui *ui, spfx_ui_duration duration);

// ---- popup.c ----

// Builds the tooltip for `over` when its time has come. Runs after the program's build function.
void ui_tooltip(spfx_ui *ui);

// ---- dump.c ----

spfx_ui_role ui_role_of(const ui_node *node); // Never AUTO.
const char *ui_name_of(const ui_node *node);  // Accessible name; "" if it has none.

// ---- record.c ----

// Writes `quads`, `cmds` and `list`, with its hash, from the final layout.
void ui_record(spfx_ui *ui, ui_surface *surface);

// What a draw or paint callback draws with.
struct spfx_ui_draw {
  spfx_ui *ui;
  ui_surface *surface;
  uint16_t clip[4]; // Surface pixels: x0, y0, x1, y1.
  float alpha;      // Multiplied into every colour: popups fade with all they hold.
};

// Text laid out by a widget itself, with its top left rounded to a whole pixel.
void ui_draw_layout(spfx_ui_draw *draw, const txt_layout *layout, spfx_vec2 top_left, spfx_color color);
void ui_draw_icon(spfx_ui_draw *draw, spfx_ui_icon icon, spfx_rect rect, spfx_color color);

#endif
