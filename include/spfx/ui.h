// The UI toolkit: surfaces, boxes, identity, input, appearance and test access. Widgets are in
// ui_widgets.h and token names in ui_tokens.h.
//
// Public because games build menus and HUDs with it, and the editor, which may include only include/spfx,
// is made of it.
//
// A surface (a window, the game screen, later a panel in the world) is described by a build function as
// nested boxes. The toolkit keeps one node per box identity between builds: state, animation and the last
// rectangle. Input is routed against the boxes the user was looking at, and the next build reads the result.
// A build function may run several times for one update: act on what widgets return, never once per call.
//
// Rules that hold for every function here:
//  - Lengths are points; a surface's `scale` is pixels per point. The origin is top left and +Y is down.
//  - All calls belong to the thread that created the context.
//  - A zero id is none. Asking about an id that is not in the tree returns zeros and is not an error.
//    A dead surface is reported once and does nothing.
//  - Strings are UTF-8, NUL-terminated and copied during the call. Broken bytes show as U+FFFD.
//  - Running out of memory ends the program with a message, as everywhere in the engine.
#ifndef SPFX_UI_H
#define SPFX_UI_H

#include <spfx/base.h> // spfx_allocator, spfx_diag_sink, spfx_vec2, spfx_rect, spfx_color, spfx_texture
#include <spfx/ui_icons.h>
#include <spfx/ui_tokens.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct spfx_ui spfx_ui; // Fonts, theme and surfaces.
typedef struct spfx_ui_surface {
  uint64_t id;
} spfx_ui_surface;
typedef struct spfx_ui_id {
  uint64_t id;
} spfx_ui_id;                             // Identity of a box.
typedef struct spfx_ui_draw spfx_ui_draw; // Valid only inside a draw callback.

// ---- Lengths ----

typedef enum spfx_ui_size_kind {
  SPFX_UI_SIZE_FIT = 0, // The text or children inside, plus padding.
  SPFX_UI_SIZE_PT,      // `value` points.
  SPFX_UI_SIZE_GROW,    // A share of the space left over, weighted by `value` (0 means 1).
  SPFX_UI_SIZE_PERCENT, // `value` (0..100) percent of the parent's inner size.
  SPFX_UI_SIZE_TOKEN    // A number token, resolved for the current density.
} spfx_ui_size_kind;

typedef struct spfx_ui_size {
  uint8_t kind;   // spfx_ui_size_kind
  uint16_t token; // spfx_ui_number_token
  float value;
  float min, max; // Points; max 0 means no limit. Ignored for gaps and padding.
} spfx_ui_size;

#define SPFX_UI_PT(v)      ((spfx_ui_size){.kind = SPFX_UI_SIZE_PT, .value = (v)})
#define SPFX_UI_GROW       ((spfx_ui_size){.kind = SPFX_UI_SIZE_GROW, .value = 1.0f})
#define SPFX_UI_PERCENT(p) ((spfx_ui_size){.kind = SPFX_UI_SIZE_PERCENT, .value = (p)})
#define SPFX_UI_TOKEN(n)   ((spfx_ui_size){.kind = SPFX_UI_SIZE_TOKEN, .token = SPFX_UI_N_##n})

// ---- One box ----

typedef enum spfx_ui_layout { SPFX_UI_COLUMN = 0, SPFX_UI_ROW, SPFX_UI_STACK } spfx_ui_layout;
typedef enum spfx_ui_align {
  SPFX_UI_START = 0,
  SPFX_UI_CENTER,
  SPFX_UI_END,
  SPFX_UI_STRETCH,
  SPFX_UI_BETWEEN // `justify` only.
} spfx_ui_align;

// Where a child of a STACK sits. Its `offset` is then added, +x right and +y down.
typedef enum spfx_ui_anchor {
  SPFX_UI_TOP_LEFT = 0,
  SPFX_UI_TOP,
  SPFX_UI_TOP_RIGHT,
  SPFX_UI_LEFT,
  SPFX_UI_MIDDLE,
  SPFX_UI_RIGHT,
  SPFX_UI_BOTTOM_LEFT,
  SPFX_UI_BOTTOM,
  SPFX_UI_BOTTOM_RIGHT
} spfx_ui_anchor;

enum {                           // spfx_ui_box.flags
  SPFX_UI_DISABLED = 1u << 0,    // This box and its children take no input and look dimmed.
  SPFX_UI_CLICKABLE = 1u << 1,   // Takes the pointer and reports activation.
  SPFX_UI_FOCUSABLE = 1u << 2,   // Reachable by Tab, arrows and gamepad.
  SPFX_UI_PASSTHROUGH = 1u << 3, // Neither it nor anything unclickable in it takes the pointer.
  SPFX_UI_SCROLL_X = 1u << 4,
  SPFX_UI_SCROLL_Y = 1u << 5,
  SPFX_UI_CLIP = 1u << 6,
  SPFX_UI_SAFE_AREA = 1u << 7,   // Pads by the surface's safe insets.
  SPFX_UI_FOCUS_SCOPE = 1u << 8, // Directional and Tab focus stay inside.
  SPFX_UI_AUTOFOCUS = 1u << 9,   // Focused when it first appears.
  // Wraps text; the default is one line with an ellipsis. A ROW with children starts new lines instead of
  // shrinking them; with `align` START, the text on a line shares one baseline. A box without text, such as a
  // slider or an icon button, is then centred on the height of the line's capital letters.
  SPFX_UI_WRAP = 1u << 10,
  SPFX_UI_MONOSPACE = 1u << 11,
  SPFX_UI_TABULAR = 1u << 12,       // Digits of equal width, so a changing number does not jitter.
  SPFX_UI_SHOW_CONTROLS = 1u << 13, // Draws direction-override characters visibly (file names).
  SPFX_UI_MIXED = 1u << 14, // Several values selected: a dash until edited, also to the value that is given.
  SPFX_UI_MODAL = 1u << 15, // Popups: dims and blocks what is behind.
  SPFX_UI_GLUE = 1u << 16, // In a wrapping ROW: stays with the box before it, no gap and no new line between.
  // The box stays at the top of the scrolling box around it (SPFX_UI_SCROLL_Y) for as long as its parent box
  // is in view, and is pushed out by the parent's end: a section's heading. It draws over what scrolls and
  // takes the pointer there, so give it a style with a fill, or what passes under it shows through. Moving
  // focus to a box below it scrolls that box clear of it. Without a scrolling box around it, nothing happens.
  SPFX_UI_STICKY = 1u << 17
};

// Accessible role. AUTO derives it from the widget, flags and text.
typedef enum spfx_ui_role {
  SPFX_UI_ROLE_AUTO = 0,
  SPFX_UI_ROLE_HIDDEN,
  SPFX_UI_ROLE_GROUP,
  SPFX_UI_ROLE_LABEL,
  SPFX_UI_ROLE_HEADING,
  SPFX_UI_ROLE_BUTTON,
  SPFX_UI_ROLE_CHECKBOX,
  SPFX_UI_ROLE_SLIDER,
  SPFX_UI_ROLE_NUMBER,
  SPFX_UI_ROLE_TEXT_FIELD,
  SPFX_UI_ROLE_COMBO,
  SPFX_UI_ROLE_LIST,
  SPFX_UI_ROLE_LIST_ITEM,
  SPFX_UI_ROLE_TREE,
  SPFX_UI_ROLE_TREE_ITEM,
  SPFX_UI_ROLE_TAB_LIST,
  SPFX_UI_ROLE_TAB,
  SPFX_UI_ROLE_MENU,
  SPFX_UI_ROLE_MENU_ITEM,
  SPFX_UI_ROLE_DIALOG,
  SPFX_UI_ROLE_TOOLTIP,
  SPFX_UI_ROLE_PROGRESS,
  SPFX_UI_ROLE_IMAGE,
  SPFX_UI_ROLE_SPLITTER
} spfx_ui_role;

// Built-in style classes. A theme may redefine them; spfx_ui_style_set adds more.
enum {
  SPFX_UI_STYLE_DEFAULT = 0, // The widget's own class; a plain box paints nothing.
  SPFX_UI_STYLE_PANEL,
  SPFX_UI_STYLE_POPUP,
  SPFX_UI_STYLE_BUTTON,
  SPFX_UI_STYLE_PRIMARY,
  SPFX_UI_STYLE_DANGER,
  SPFX_UI_STYLE_QUIET,
  SPFX_UI_STYLE_FIELD,
  SPFX_UI_STYLE_HEADING,
  SPFX_UI_STYLE_MUTED,
  SPFX_UI_STYLE_CHANGED,
  SPFX_UI_STYLE_SELECTED,
  SPFX_UI_STYLE_TOOLTIP,
  SPFX_UI_STYLE_TAB,
  SPFX_UI_STYLE_MENU_ITEM,
  SPFX_UI_STYLE_KEYCAP, // A key's name beside what it does.
  SPFX_UI_STYLE_LINK,
  SPFX_UI_STYLE_BUILTIN_COUNT
};

typedef enum spfx_ui_cursor {
  SPFX_UI_CURSOR_DEFAULT = 0, // The widget's own. The host is never given this one.
  SPFX_UI_CURSOR_ARROW,
  SPFX_UI_CURSOR_HAND,
  SPFX_UI_CURSOR_TEXT,
  SPFX_UI_CURSOR_RESIZE_X,
  SPFX_UI_CURSOR_RESIZE_Y,
  SPFX_UI_CURSOR_MOVE,
  SPFX_UI_CURSOR_CROSSHAIR,
  SPFX_UI_CURSOR_NO
} spfx_ui_cursor;

typedef void (*spfx_ui_draw_fn)(spfx_ui_draw *draw, spfx_rect rect, void *user);

// Everything about one box. A zeroed field means the default; a NULL box pointer means all defaults.
//
// Identity is the parent's identity plus a name, plus the count of earlier siblings with that name. The name
// is `key` if set, else `id`, else `text` for a box that is clickable or focusable, else the widget kind. So
// a changing number needs no id. Give rows made from data a `key`. Text is shown exactly as given: there is
// no "##" syntax.
typedef struct spfx_ui_box {
  const char *id;
  uint64_t key; // An entity or object id.
  const char *text;
  const char *label; // Accessible name, when it is not the text.
  const char *tip; // Tooltip and accessible description. One that only repeats `text` shows while it is cut.
  spfx_ui_size width, height;
  spfx_ui_size gap, pad_x, pad_y; // PT or TOKEN.
  uint32_t flags;
  uint16_t style;       // 0: the widget's own.
  uint8_t layout;       // spfx_ui_layout
  uint8_t align;        // Children across the layout axis.
  uint8_t justify;      // Children along it.
  uint8_t text_align;   // START, CENTER or END.
  uint8_t anchor;       // spfx_ui_anchor, inside a STACK parent.
  uint8_t role;         // spfx_ui_role
  uint8_t icon;         // spfx_ui_icon, drawn before the text in its colour.
  uint8_t cursor;       // spfx_ui_cursor while the pointer is over it; 0: the widget's own. Also shown over a
                        // PASSTHROUGH box, where nothing else is under the pointer.
  spfx_vec2 offset;     // Points, from the anchor.
  float text_size;      // Points; 0: from the style.
  float fade;           // 0 opaque to 1 invisible, with all inside. At 1 it takes no input.
  spfx_texture image;   // Drawn behind the text.
  spfx_ui_draw_fn draw; // Custom drawing, run after layout.
  void *draw_user;      // Must stay valid until spfx_ui_update returns.
} spfx_ui_box;

// What happened to a box. Each press, release and activation is reported to exactly one build.
typedef struct spfx_ui_signal {
  bool hovered, held, focused, focus_ring;
  bool focus_within; // It has the focus, or something in it or opened from it has.
  bool pressed, activated, double_clicked;
  bool context;    // Secondary click, Menu key, pad menu button or SPFX_UI_ACT_MENU.
  bool at_pointer; // With `context`: a secondary click, so what it opens belongs at `pointer`, else at the
                   // box.
  bool dragging;
  uint8_t mods;      // SPFX_UI_MOD_* when pressed.
  spfx_vec2 pointer; // Points, relative to the box.
  spfx_vec2 drag;    // Points moved since the press.
} spfx_ui_signal;

// ---- Context and surfaces ----

// What the program around the toolkit provides. Every member may be NULL.
typedef struct spfx_ui_host {
  void *user;
  void (*clipboard_write)(void *user, const char *utf8);
  // Asks for the clipboard; answer later, or at once, with an SPFX_UI_EVENT_PASTE event.
  void (*clipboard_read)(void *user, spfx_ui_surface surface);
  // Starts or moves text input at `caret` (surface pixels), or stops it when `caret` is NULL. A stop must
  // also discard text events still queued from the input method.
  void (*text_input)(void *user, spfx_ui_surface surface, const spfx_rect *caret);
  void (*cursor)(void *user, spfx_ui_surface surface, spfx_ui_cursor cursor);
  // Hides and holds the pointer while a number is dragged; moves then carry dx and dy.
  void (*pointer_lock)(void *user, spfx_ui_surface surface, bool locked);
} spfx_ui_host;

typedef struct spfx_ui_desc {
  spfx_allocator allocator;   // Zero: the C heap.
  spfx_diag_sink diag;        // No function: diagnostics go to stderr.
  const spfx_ui_host *host;   // Copied. NULL: no IME and a private clipboard.
  const spfx_ui_theme *theme; // Copied. NULL: built in.
  const char *language;       // BCP 47; NULL: "en". Picks Han forms and line breaking.
  bool bundled_fonts_only;    // No installed fonts, so output is the same on every machine.
  bool audit_redraw;          // Development: report on_demand surfaces that missed an invalidate.
} spfx_ui_desc;

// Creates a context with no painter: it lays out, routes input and dumps, but draws nothing. A program with
// a window gets a drawing context from spfx_app_ui. NULL if the built-in font cannot be loaded.
SPFX_API spfx_ui *spfx_ui_create(const spfx_ui_desc *desc);
// Destroys the context and every surface. NULL is ignored.
SPFX_API void spfx_ui_destroy(spfx_ui *ui);

typedef void (*spfx_ui_build_fn)(spfx_ui *ui, void *user);

typedef struct spfx_ui_prefs spfx_ui_prefs; // Below, with the themes.

typedef struct spfx_ui_surface_desc {
  float width, height; // Pixels.
  float scale;         // Pixels per point; 0 means 1.
  spfx_rect safe_area; // Unobscured part, pixels; zero means all of it.
  bool on_demand;      // false: build every update. true: only on input, invalidate and animation.
  spfx_ui_build_fn build;
  void *user;
  const spfx_ui_theme *theme; // Copied. NULL: the context's.
  const spfx_ui_prefs *prefs; // Copied. NULL: the context's.
} spfx_ui_surface_desc;

// Adds a surface. Its root is a STACK the size of the surface. Zero, with a diagnostic, if `build` is NULL.
SPFX_API spfx_ui_surface spfx_ui_surface_create(spfx_ui *ui, const spfx_ui_surface_desc *desc);
// Removes a surface with its nodes and popups. Inside a build, it happens when the update ends.
SPFX_API void spfx_ui_surface_destroy(spfx_ui *ui, spfx_ui_surface surface);
// Replaces size, scale, safe area and on_demand, and rebuilds. A NULL `build` keeps the old one.
SPFX_API void spfx_ui_surface_set(spfx_ui *ui, spfx_ui_surface surface, const spfx_ui_surface_desc *desc);
// Says that data or a texture shown by a surface changed; zero means every surface. Cheap to repeat. Inside
// a build it asks for one more pass.
SPFX_API void spfx_ui_invalidate(spfx_ui *ui, spfx_ui_surface surface);

#define SPFX_UI_SLEEP UINT64_MAX

typedef struct spfx_ui_update_result {
  bool redraw;            // A surface's picture changed: present.
  uint64_t wake_after_ns; // Call update again after this long without input; 0: next frame (animating).
} spfx_ui_update_result;

// Routes queued events, builds and lays out what needs it and records what to draw. `now_ns` is a monotonic
// time; tests pass their own.
SPFX_API spfx_ui_update_result spfx_ui_update(spfx_ui *ui, uint64_t now_ns);

// ---- Input ----

typedef enum spfx_ui_event_type {
  SPFX_UI_EVENT_NONE = 0,
  SPFX_UI_EVENT_POINTER_MOVE,
  SPFX_UI_EVENT_POINTER_DOWN,
  SPFX_UI_EVENT_POINTER_UP,
  SPFX_UI_EVENT_POINTER_LEAVE,
  SPFX_UI_EVENT_SCROLL,
  SPFX_UI_EVENT_KEY_DOWN,
  SPFX_UI_EVENT_KEY_UP,
  SPFX_UI_EVENT_TEXT,        // Committed text.
  SPFX_UI_EVENT_COMPOSITION, // Input method preview; empty text ends it.
  SPFX_UI_EVENT_PASTE,
  SPFX_UI_EVENT_NAV,
  SPFX_UI_EVENT_FOCUS_LOST // The window lost focus.
} spfx_ui_event_type;

// PRIMARY is Cmd on macOS and Ctrl elsewhere, and is set together with the real one.
enum {
  SPFX_UI_MOD_SHIFT = 1,
  SPFX_UI_MOD_CTRL = 2,
  SPFX_UI_MOD_ALT = 4,
  SPFX_UI_MOD_SUPER = 8,
  SPFX_UI_MOD_PRIMARY = 16
};

// A key that types a character is that character, lower case. Others are these.
enum {
  SPFX_UI_KEY_LEFT = 0x40000000,
  SPFX_UI_KEY_RIGHT,
  SPFX_UI_KEY_UP,
  SPFX_UI_KEY_DOWN,
  SPFX_UI_KEY_HOME,
  SPFX_UI_KEY_END,
  SPFX_UI_KEY_PAGE_UP,
  SPFX_UI_KEY_PAGE_DOWN,
  SPFX_UI_KEY_BACKSPACE,
  SPFX_UI_KEY_DELETE,
  SPFX_UI_KEY_ENTER,
  SPFX_UI_KEY_ESCAPE,
  SPFX_UI_KEY_TAB,
  SPFX_UI_KEY_MENU,
  SPFX_UI_KEY_F1,
  SPFX_UI_KEY_F2,
  SPFX_UI_KEY_F3,
  SPFX_UI_KEY_F4,
  SPFX_UI_KEY_F5,
  SPFX_UI_KEY_F6,
  SPFX_UI_KEY_F7,
  SPFX_UI_KEY_F8,
  SPFX_UI_KEY_F9,
  SPFX_UI_KEY_F10,
  SPFX_UI_KEY_F11,
  SPFX_UI_KEY_F12
};

// Gamepad and remote. The program maps its pad to these.
typedef enum spfx_ui_nav {
  SPFX_UI_NAV_NONE = 0,
  SPFX_UI_NAV_UP,
  SPFX_UI_NAV_DOWN,
  SPFX_UI_NAV_LEFT,
  SPFX_UI_NAV_RIGHT,
  SPFX_UI_NAV_NEXT,
  SPFX_UI_NAV_PREV,
  SPFX_UI_NAV_ACCEPT,
  SPFX_UI_NAV_CANCEL,
  SPFX_UI_NAV_MENU
} spfx_ui_nav;

typedef struct spfx_ui_event {
  uint8_t type;   // spfx_ui_event_type
  uint8_t button; // Pointer: 0 primary, 1 secondary, 2 middle.
  uint8_t clicks; // 2 for a double click; 0 means 1.
  uint8_t mods;   // SPFX_UI_MOD_*
  uint8_t nav;    // spfx_ui_nav
  bool touch;     // The pointer is a finger.
  bool repeat;    // Key held down.
  uint32_t key;
  float x, y;       // Surface pixels.
  float dx, dy;     // Scroll: wheel notches, positive right and down the page. Locked pointer: pixels moved.
  const char *text; // Text, composition and paste events. Copied.
  int32_t sel_start, sel_length; // Composition: code points, -1 unset.
} spfx_ui_event;

// Queues an event. True if the UI takes it, decided now from what is on screen, so a game can drop it at
// once. A release is taken exactly when its press was. Text beyond 1 MiB is cut. On macOS the UI treats a
// primary press with Ctrl, and without Cmd, as a secondary one.
SPFX_API bool spfx_ui_feed(spfx_ui *ui, spfx_ui_surface surface, const spfx_ui_event *event);

// ---- Building (only inside a build function) ----

// Adds a box and makes it the parent of what follows until spfx_ui_end.
SPFX_API void spfx_ui_begin(spfx_ui *ui, const spfx_ui_box *box);
// Closes the innermost box. One too many is a programming mistake.
SPFX_API void spfx_ui_end(spfx_ui *ui);
// Adds a box with no children.
SPFX_API void spfx_ui_leaf(spfx_ui *ui, const spfx_ui_box *box);

// The box most recently added or closed.
SPFX_API spfx_ui_id spfx_ui_last_id(const spfx_ui *ui);
// The signals of a box added in this build or the previous one.
SPFX_API spfx_ui_signal spfx_ui_get_signal(spfx_ui *ui, spfx_ui_id id);
// The rectangle from the last layout, surface points; zero before the first.
SPFX_API spfx_rect spfx_ui_rect_of(const spfx_ui *ui, spfx_ui_id id);
// Zeroed memory that lives as long as the box. NULL if the box is unknown or `size` changed.
SPFX_API void *spfx_ui_state(spfx_ui *ui, spfx_ui_id id, size_t size);
// Eases towards `target`, returns the current value and asks for frames until it arrives.
SPFX_API float spfx_ui_animate(spfx_ui *ui, spfx_ui_id id, uint32_t channel, float target,
                               spfx_ui_duration duration);
// Moves keyboard and pad focus and scrolls the box into view. Zero clears it.
SPFX_API void spfx_ui_focus(spfx_ui *ui, spfx_ui_id id);
// Scrolls every scrolling ancestor until the box shows.
SPFX_API void spfx_ui_reveal(spfx_ui *ui, spfx_ui_id id);
// True once when the chord is pressed and no focused field used it. Modifiers must match exactly. Inside a
// box it fires only while focus is within that box; at the root it is global.
SPFX_API bool spfx_ui_shortcut(spfx_ui *ui, uint8_t mods, uint32_t key);
// Writes a chord the way this system does, such as "⌘K" or "Ctrl+K". Returns the length needed and truncates
// like snprintf.
SPFX_API size_t spfx_ui_chord_text(const spfx_ui *ui, uint8_t mods, uint32_t key, char *out, size_t size);
// True while a field or number is being edited, as of the last finished build. An edit also ends if its box
// stops being built, without a COMMITTED or CANCELLED; one more build then runs, so a program holding an
// undo step open cancels it when this turns false.
SPFX_API bool spfx_ui_is_editing(const spfx_ui *ui);
// A number token at the current density, in points.
SPFX_API float spfx_ui_points(const spfx_ui *ui, spfx_ui_number_token token);

// ---- Drawing, inside a draw callback (points) ----

// A rectangle with rounded corners and an optional border.
SPFX_API void spfx_ui_draw_rect(spfx_ui_draw *draw, spfx_rect rect, spfx_color fill, float radius,
                                float border_width, spfx_color border);
// A straight line with round ends.
SPFX_API void spfx_ui_draw_line(spfx_ui_draw *draw, spfx_vec2 a, spfx_vec2 b, float width, spfx_color color);
// Lines through `points` with round joints and ends. With `dash` above 0, dashes of that length with `space`
// between them. A see-through colour shows darker where pieces overlap. Repeat the first point to close it.
SPFX_API void spfx_ui_draw_path(spfx_ui_draw *draw, const spfx_vec2 *points, int count, float width,
                                spfx_color color, float dash, float space);
// A rectangle that runs from one colour to another, left to right or top to bottom.
SPFX_API void spfx_ui_draw_gradient(spfx_ui_draw *draw, spfx_rect rect, spfx_color from, spfx_color to,
                                    bool down);
// An icon, `size` points square, with its top left at `position`.
SPFX_API void spfx_ui_draw_icon(spfx_ui_draw *draw, spfx_ui_icon icon, spfx_vec2 position, float size,
                                spfx_color color);
// Part of a texture; `uv` in 0..1, zero means all of it.
SPFX_API void spfx_ui_draw_image(spfx_ui_draw *draw, spfx_texture texture, spfx_rect rect, spfx_rect uv,
                                 spfx_color tint);
// One line of text with its top left at `position`; returns its width.
SPFX_API float spfx_ui_draw_text(spfx_ui_draw *draw, spfx_vec2 position, const char *utf8, float size,
                                 spfx_color color);
// The current value of a colour token, so custom drawing follows the theme.
SPFX_API spfx_color spfx_ui_draw_color(const spfx_ui_draw *draw, spfx_ui_color token);

// ---- Appearance ----

// Adds an OpenType font; the bytes are copied. Added fonts also serve as fallbacks, in the order added,
// before installed ones. Returns 0, with a diagnostic, if the font cannot be read.
SPFX_API uint16_t spfx_ui_font_add(spfx_ui *ui, const void *data, size_t size);

// A colour in a style: a token when `token` is set, so it follows dark and contrast modes, else `color`.
// No token and zero alpha means inherit, or derive from the normal state.
typedef struct spfx_ui_ink {
  uint16_t token; // spfx_ui_color
  spfx_color color;
} spfx_ui_ink;
typedef struct spfx_ui_look {
  spfx_ui_ink fill, text, border;
} spfx_ui_look;

enum { // spfx_ui_style.edges
  SPFX_UI_EDGE_TOP = 1,
  SPFX_UI_EDGE_RIGHT = 2,
  SPFX_UI_EDGE_BOTTOM = 4,
  SPFX_UI_EDGE_LEFT = 8
};

typedef struct spfx_ui_style {
  spfx_ui_look normal, hover, pressed, disabled;
  spfx_ui_size radius, border_width, pad_x, pad_y, text_size; // PT or TOKEN.
  uint16_t font;                                              // 0: the theme's.
  uint16_t weight;                                            // 100..900; 0 means 400.
  spfx_ui_size shadow; // How far the shadow under the box spreads. Zero: none.
  uint8_t edges;       // Sides that have the border, SPFX_UI_EDGE_*. 0: all.
} spfx_ui_style;

// Adds or replaces the style class called `name`; the built-in ones are called "panel", "button", "menu-item"
// and so on. Returns its number; 0 if the name is empty.
SPFX_API uint16_t spfx_ui_style_set(spfx_ui *ui, const char *name, const spfx_ui_style *style);
// The number of a style class, or 0.
SPFX_API uint16_t spfx_ui_style_find(const spfx_ui *ui, const char *name);

// Fills `out` with the built-in theme.
SPFX_API void spfx_ui_theme_default(spfx_ui_theme *out);
// Copies the theme and redraws everything.
SPFX_API void spfx_ui_set_theme(spfx_ui *ui, const spfx_ui_theme *theme);

typedef struct spfx_ui_prefs {
  bool dark, high_contrast, reduced_motion;
  spfx_color accent; // Zero alpha: the theme's. Adjusted if it would fail contrast.
  float zoom;        // Multiplies every surface's scale; 0 means 1.
  float text_scale;  // Multiplies text; rows grow to fit. 0 means 1.
  uint8_t density;   // spfx_ui_density
} spfx_ui_prefs;

// Applies the user's and the system's preferences and redraws everything.
SPFX_API void spfx_ui_set_prefs(spfx_ui *ui, const spfx_ui_prefs *prefs);

// ---- Tests, tools and screen readers ----

typedef enum spfx_ui_action {
  SPFX_UI_ACT_ACTIVATE = 1,
  SPFX_UI_ACT_FOCUS,
  SPFX_UI_ACT_SET_VALUE,
  SPFX_UI_ACT_INCREMENT,
  SPFX_UI_ACT_DECREMENT,
  SPFX_UI_ACT_EXPAND,
  SPFX_UI_ACT_COLLAPSE,
  SPFX_UI_ACT_SHOW,
  SPFX_UI_ACT_MENU
} spfx_ui_action;

// Does what a user could do to a box, queued like input. `value` is for SET_VALUE. False if the box is gone,
// disabled or cannot do that.
SPFX_API bool spfx_ui_perform(spfx_ui *ui, spfx_ui_surface surface, spfx_ui_id id, spfx_ui_action action,
                              const char *value);
// Finds a box by names, such as "inspector/position/X". Each part names a descendant of the one before by
// id, label or text; "name#1" is the second match. Zero if there is none.
SPFX_API spfx_ui_id spfx_ui_find(const spfx_ui *ui, spfx_ui_surface surface, const char *path);

typedef void (*spfx_ui_write_fn)(void *user, const char *bytes, size_t length);
// Writes the tree, one box per line: indent, role, name, value, state, rectangle. No ids or addresses, so it
// can be compared with a saved copy.
SPFX_API void spfx_ui_dump(const spfx_ui *ui, spfx_ui_surface surface, spfx_ui_write_fn write, void *user);

#ifdef __cplusplus
}
#endif
#endif
