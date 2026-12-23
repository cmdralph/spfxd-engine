// What the control files of src/ui share among themselves: design values without a token, widget memory, the
// one-line editor behind fields and typed numbers, and the machinery of virtual rows.
#ifndef UI_WIDGETS_PRIVATE_H
#define UI_WIDGETS_PRIVATE_H

#include "ui/internal.h"

// ---- From the design's control sheet ----

#define UI_XS            SPFX_UI_N_SPACE_XS
#define UI_S             SPFX_UI_N_SPACE_S
#define UI_TOKEN_SIZE(t) ((spfx_ui_size){.kind = SPFX_UI_SIZE_TOKEN, .token = (uint16_t)(t)})

#define UI_CONTROL_MIN_W 48.0f // Fields, numbers, sliders, combos and bars.
#define UI_PROGRESS_H    6.0f
#define UI_TRACK_H       4.0f // A slider's.
#define UI_ACCENT_LINE   2.0f // Under the active tab, a number's range, a dragged splitter.
#define UI_SIGN_GAP      1.0f // Between a number and a unit that stands close to it, as in 70% and 45°.
#define UI_CARET_W       1.5f
#define UI_CARET_START   1.0f // How much further out it stands before the first letter.
#define UI_SPLIT_GRAB    3.5f // Reach on each side of a splitter's point of layout.
#define UI_MENU_MIN_W    160.0f
#define UI_MENU_MAX_W    360.0f
#define UI_TIP_W         280.0f
#define UI_TIP_GAP       4.0f

#define UI_BLINK_NS      500000000ull   // Half a caret period.
#define UI_BLINK_STOP_NS 10000000000ull // Without input, the caret then stays.
#define UI_BURST_NS      1000000000ull  // Typing that undoes in one step, and finds as one word.
#define UI_SUBMENU_NS    250000000ull
#define UI_TIP_WARM_NS   500000000ull // After a tooltip, the next one shows at once for this long.

// ---- widgets.c ----

// The widget's own memory on a node, zeroed when new. `drop` frees it and also tells the kinds apart.
void *ui_widget_state(spfx_ui *ui, ui_node *node, size_t size, void (*drop)(spfx_ui *, void *));
// True if the innermost open box or one around it is declared disabled.
bool ui_declared_disabled(const spfx_ui *ui);
// The box a widget was given, or an empty one.
spfx_ui_box ui_box_or_empty(const spfx_ui_box *box);
// Fills in a size the program left alone, keeping its bounds.
void ui_default_size(spfx_ui_size *size, spfx_ui_size fallback, float min);
spfx_color ui_ink(const spfx_ui *ui, spfx_ui_ink ink, spfx_ui_color fallback);
// A style class by name, or `fallback` while the theme has none of that name.
uint16_t ui_class(const spfx_ui *ui, const char *name, uint16_t fallback);
// One uncut line in the node's font. Valid until the next update.
const txt_layout *ui_plain_text(spfx_ui *ui, const ui_surface *surface, const ui_node *node,
                                const char *text);
// One line in the node's font, with an ellipsis if it is wider than `width` points.
const txt_layout *ui_cut_text(spfx_ui *ui, const ui_surface *surface, const ui_node *node, const char *text,
                              float width);
// The colour of what stands beside a value: muted, and as pale as the value itself when disabled.
spfx_color ui_muted(const spfx_ui *ui, const ui_node *node);
// Keeps what is drawn from here on inside `area`, on top of what clips it already.
void ui_clip(spfx_ui_draw *draw, spfx_rect area);
// The width in points of one line in the node's font; 0 for no text.
float ui_text_span(spfx_ui *ui, const ui_surface *surface, const ui_node *node, const char *text);
// A width of kind FIT with a minimum asks for a value as wide as its text, as one in a sentence is.
bool ui_fits_text(spfx_ui_size width);
// Gives such a box the width of `content` points and its padding. `*kept` holds it, so that while the value
// is edited the box only grows and the caret doesn't move under the hand.
void ui_fit_width(const spfx_ui *ui, ui_node *node, float content, float *kept, bool editing);
// Raises the box's smallest width to `content` points and its padding, so that what it says is never cut.
// A width the program gave in points or as a token stays as it is.
void ui_keep_room(const spfx_ui *ui, ui_node *node, float content);
// A rounded track with `filled` points of it filled. Outlined, as high contrast wants it: the track is the
// panel's colour with an edge, and the filled part lies inside.
void ui_draw_track(spfx_ui_draw *draw, spfx_rect track, float filled, spfx_color rest, spfx_color fill,
                   bool outlined);
// Whether `text` begins with `start`, letter by letter, capitals and small letters being the same in the
// Latin, Greek, Cyrillic and Armenian alphabets.
bool ui_starts_with(const char *text, spfx_str start);
// A child that is only drawn: screen readers and dumps have the widget's own name instead.
void ui_part(spfx_ui *ui, spfx_ui_box box);
// The same for words, in the text size of the control they belong to.
void ui_part_text(spfx_ui *ui, const ui_node *whole, spfx_ui_box box);

// ---- number.c ----

// The room a number's prefix and unit take, with their gap, in points; 0 for one that is left out because the
// value would be cut.
void ui_number_sides(spfx_ui *ui, const ui_surface *s, const ui_node *n, float *before, float *after);

// Where a slider's handle is, in points. False while there is none, such as for several values.
bool ui_slider_handle(const spfx_ui *ui, const ui_node *node, spfx_rect *out);

// ---- expr.c ----

// The value of a number or a sum such as 3*16+2. False, leaving `*out` alone, if the text is neither or the
// result is not finite.
bool ui_expr_eval(spfx_str text, double *out);

// ---- field.c: one line of editable text ----

#define UI_UNDO_MAX 64

typedef struct ui_snapshot {
  char *text;
  size_t len, caret, anchor;
} ui_snapshot;

typedef struct ui_line {
  char *text;
  size_t len, cap; // Bytes allocated, the NUL included.
  size_t max;      // Most bytes it may hold.
  size_t caret, anchor;
  bool trailing;

  char *compose; // What an input method shows and has not committed.
  size_t compose_len, compose_cap, compose_from, compose_to;
  bool composing;
  uint64_t composed_ns; // The update in which a composition ended.

  ui_snapshot undo[UI_UNDO_MAX], redo[UI_UNDO_MAX];
  int undo_count, redo_count;
  int burst; // The kind of the last change, so that a burst of typing is one step.
  uint64_t burst_ns;

  uint64_t typed_ns; // The caret blinks from here.
  float scroll;      // Points.
} ui_line;

// The line as it is drawn: with a composition in place of the selection. The text lives as long as the build.
typedef struct ui_line_view {
  const char *text;
  size_t len, caret, select_from, select_to, under_from, under_to;
  bool trailing;
} ui_line_view;

enum { UI_LINE_CHANGED = 1, UI_LINE_ENTER = 2, UI_LINE_ESCAPE = 4 };

void ui_line_set(spfx_ui *ui, ui_line *line, const char *text, size_t length, size_t max);
void ui_line_select_all(ui_line *line);
void ui_line_forget(spfx_ui *ui, ui_line *line); // Drops the undo steps and any composition.
void ui_line_free(spfx_ui *ui, ui_line *line);
// Applies a key, text, paste, composition, pad or SET_VALUE event. Returns UI_LINE_ flags.
unsigned ui_line_event(spfx_ui *ui, ui_surface *surface, const ui_node *node, ui_line *line,
                       const ui_event *event);
// Puts a running composition into the text and ends text input, because the user is going elsewhere.
bool ui_line_force(spfx_ui *ui, ui_surface *surface, ui_line *line);
// Moves the caret to a press or a drag. `area` is where the text shows, `at` a point in surface points.
void ui_line_pointer(spfx_ui *ui, const ui_surface *surface, const ui_node *node, ui_line *line,
                     spfx_rect area, spfx_vec2 at, int clicks, bool extend);
ui_line_view ui_line_look(spfx_ui *ui, const ui_line *line);
// After layout: scrolls the caret into view and tells the input method where it is.
void ui_line_follow(spfx_ui *ui, ui_surface *surface, const ui_node *node, ui_line *line,
                    const ui_line_view *view, spfx_rect area, bool focused);
// Draws selection, text, composition underline and caret into `area`.
void ui_line_paint(spfx_ui_draw *draw, const ui_node *node, const ui_line *line, const ui_line_view *view,
                   spfx_rect area, bool focused);
// Asks for the build that blinks the caret.
void ui_line_blink(spfx_ui *ui, const ui_line *line);

// ---- list.c: virtual rows ----

#define UI_ROW_EXTRAS 4

typedef struct ui_rows {
  int64_t count;
  double height;                // Of one row, points.
  int64_t first, end;           // Those in view and four beyond each edge.
  int64_t extra[UI_ROW_EXTRAS]; // Built although out of view, ascending.
  int extras;
  int64_t next; // Where ui_rows_next goes on.
  int extra_next;
} ui_rows;

// The row that lay across the top edge at the last build. It stays there when rows change height, or are
// added or removed above it; a view at its very start stays at the start.
typedef struct ui_anchor {
  bool held;
  uint64_t key;           // Of that row; this and the two beside it are the caller's to set.
  uint64_t before, after; // Its neighbours' keys, or 0.
  int64_t row, count;     // Where it was, and among how many.
  double into;            // The share of the row above the edge.
  double scroll, height;
} ui_anchor;

// Notes the top row of the container as planned.
void ui_anchor_take(ui_anchor *anchor, const ui_node *container, int64_t count, double height);
// Whether the noted row, found at `row` between these keys, is still with a neighbour, as rows are when
// others come and go above them. One that was moved by itself, as by sorting or dragging, isn't followed.
bool ui_anchor_follows(const ui_anchor *anchor, int64_t row, uint64_t before, uint64_t after);
// Scrolls so that the noted row, now at `row`, is where it was. What was scrolled since is kept.
void ui_anchor_hold(const ui_anchor *anchor, ui_node *container, int64_t row, double height);
// Works out which rows the container shows, and tells the layout how long they all are.
void ui_rows_plan(ui_rows *rows, ui_node *container, int64_t count, double height);
void ui_rows_keep(ui_rows *rows, int64_t row); // Builds this one too.
bool ui_rows_next(ui_rows *rows, int64_t *row);
// Opens the box of one row.
ui_node *ui_rows_open(spfx_ui *ui, const ui_rows *rows, int64_t row, spfx_ui_box box, ui_widget widget,
                      const char *name);
// Scrolls the laid out container until the row shows. True if it moved.
bool ui_rows_show(ui_node *container, double height, int64_t row);
// The row of the container, in the last build, that is the box `id` or holds it.
ui_node *ui_rows_holding(const ui_surface *surface, const ui_node *container, uint64_t id);
// Whether a row gets the focus back when a menu closes. That row, the one at the cursor, is built wherever it
// is: the menu may hang from it, and goes when it isn't built.
bool ui_rows_await(const ui_surface *surface, const ui_node *container);
// The id of the row of a list or tree around the box being built, or 0.
uint64_t ui_row_around(const spfx_ui *ui);
// Gives the focus back to `row`, the one numbered `at`, if a field in it has been scrolled wholly out of
// view.
void ui_rows_leave(ui_surface *surface, const ui_node *container, const ui_node *row, int64_t at,
                   double height);
// Where Up, Down, Home, End and the page keys or the pad lead from `row`, or -1.
int64_t ui_rows_step(const ui_rows *rows, const ui_node *container, const spfx_ui_event *event, int64_t row);
// Starts a list just opened with its cursor on `row` and that row in view.
void ui_list_start(spfx_ui *ui, int64_t row);

// ---- popup.c ----

// Opens the popup on the stack and says where it goes; `beside` 0 means at `anchor`.
// The points along `axis` that a popup may take: the window, or its safe area, less the margin on both sides.
float ui_popup_room(const spfx_ui *ui, const ui_surface *s, int axis);
void ui_popup_show(spfx_ui *ui, uint64_t id, ui_place place, uint64_t beside, spfx_rect anchor);
// Begins an open popup as `widget`; false if it isn't open.
bool ui_popup_box(spfx_ui *ui, const char *name, const spfx_ui_box *box, ui_widget widget);

#endif
