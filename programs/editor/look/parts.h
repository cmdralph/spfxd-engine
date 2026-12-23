// What the files in this folder share: the state behind the screen, what was read from the session for this
// build, and the components that all three arrangements are made of.
#ifndef LOOK_PARTS_H
#define LOOK_PARTS_H

#include "look/look.h"

#include <spfx/app_ui.h>
#include <spfx/input.h>
#include <spfx/ui_widgets.h>

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define LOOK_COUNT(array) (sizeof(array) / sizeof((array)[0]))
#define LOOK_TOKEN(name)  SPFX_UI_TOKEN(name)

// ---- Classes the theme adds (theme.c) ----

typedef enum look_class {
  LOOK_WINDOW = 0, // What lies behind the panels.
  LOOK_SIDE,       // A panel that touches its neighbours.
  LOOK_FLOAT,      // A panel that floats over the scene.
  LOOK_CELL,       // A value in a table: no fill of its own, an edge when the pointer is over it.
  LOOK_CELL_CHANGED,
  LOOK_WORD, // A value inside a sentence.
  LOOK_WORD_CHANGED,
  LOOK_ROW, // Something in a list that can be chosen.
  LOOK_ROW_CHOSEN,
  LOOK_ROW_HOVERED, // Lit up because the pointer is on the thing in the scene.
  LOOK_CHANGED,     // A quiet fill behind a value that is only tried.
  LOOK_TROUBLE,     // The same behind a problem.
  LOOK_BAND,        // Behind the name of a group of rows in a table.
  LOOK_NAME,        // The selected thing's name, where it leads a page.
  LOOK_STRONG,      // A name among other text.
  LOOK_SMALL,       // Muted and small: counts, places, times.
  LOOK_ALARM,       // Text of a problem.
  LOOK_DOT,         // The mark of a value that was set by hand.
  LOOK_STOP,        // The main button while the game runs.
  LOOK_CLASSES
} look_class;

// ---- What was read from the session ----

typedef struct look_prop {
  spfx_property p;
  uint64_t id; // Of its key.
  const void *value;
  bool mixed, set;
  bool tuned;         // Tried while playing and neither kept nor discarded.
  bool live;          // And that try is what the control shows, because the game still runs.
  size_t change;      // Its place in look.tried.
  const char *before; // What a tuned one was, for people.
} look_prop;

typedef struct look_tried { // A value changed while playing. Copied, because changing another one moves the
                            // list.
  const char *label, *thing, *before, *now;
  const char *cannot_keep; // NULL: it can.
} look_tried;

typedef struct look_section { // One component.
  const char *name;
  spfx_type type;
  bool script;
  size_t first, count;
  size_t folded; // Of them, how many are at their default and not shown until asked for.
  bool open;     // They were asked for.
} look_section;

typedef struct look_node { // One thing in the outline, with a copy of its name.
  uint64_t id;
  uint32_t parent, first, count; // Indices; the children of a node lie beside each other.
  bool visible;                  // It or something in it matches the filter.
  size_t name_at;
  ses_row row;
} look_node;

typedef struct look_place { // To find a node by its number.
  uint64_t id;
  uint32_t index;
} look_place;

typedef struct look_block { // Text that lives until the next frame.
  struct look_block *next;
  size_t used, size;
  _Alignas(16) char bytes[];
} look_block;

typedef enum look_do { // What buttons, menus and keys ask for.
  LOOK_DO_NONE = 0,
  LOOK_DO_PLAY,
  LOOK_DO_PAUSE,
  LOOK_DO_STEP,
  LOOK_DO_UNDO,
  LOOK_DO_REDO,
  LOOK_DO_SAVE,
  LOOK_DO_DELETE,
  LOOK_DO_DUPLICATE,
  LOOK_DO_FRAME,
  LOOK_DO_GRID,
  LOOK_DO_MODE,    // Between 2D and 3D.
  LOOK_DO_PROBLEM, // The next one.
  LOOK_DO_GO,      // To the problem with the index.
  LOOK_DO_FIX,     // It.
  LOOK_DO_KEEP,    // The tried value with the index.
  LOOK_DO_DISCARD, // The same.
  LOOK_DO_KEEP_ALL,
  LOOK_DO_DISCARD_ALL,
  LOOK_DO_RESET, // The property with the index.
  LOOK_DO_CHOOSE // The thing in look.wanted.
} look_do;

typedef struct look_card { // A floating panel's place.
  bool placed, moved;      // `moved`: by hand, so it stays.
  spfx_vec2 at;            // Points.
  spfx_vec2 grabbed;
  float rest; // Its height without the values, which scroll.
  float most; // How high it may become without covering what it is about. 0: as high as the window allows.
} look_card;

typedef struct look_hsv { // Hue, how strong, how bright: 0 to 1.
  float h, s, v;
} look_hsv;

typedef struct look_stretch { // Of a flat scene. Zeroed: nothing is known.
  spfx_vec2 middle;           // In the scene.
  float zoom, unit;           // `unit`: pixels for each metre.
  float width, height;        // Of the scene's box, in points.
} look_stretch;

struct look {
  ses_session *ses;
  spfx_app *app;
  spfx_ui *ui;
  spfx_ui_surface screen;
  look_way way;
  look_shade shade;
  spfx_ui_prefs prefs;
  float zoom; // Of the UI.
  uint16_t classes[LOOK_CLASSES];
  double clock;
  look_stretch stretch;      // What the view shows while editing.
  look_stretch home, fitted; // Before the arrangement changed, and what was made of it.
  bool refit;                // The arrangement changed, and the view has yet to follow.
  look_way built_way;        // The arrangement `scene` was measured in.
  bool stale_theme;
  uint64_t named; // The window's title, as a number.
  uint64_t news;  // What there was to tell when the last frame was made.

  // Read once per build.
  look_block *text;
  ses_play play;
  ses_problem *problems;
  size_t problem_count, trouble_count; // `trouble`: without what scripts printed.
  look_tried *tried;
  size_t tried_count;
  look_prop *props;
  size_t prop_count, prop_room;
  look_section *sections;
  size_t section_count, section_room;
  size_t chosen_count;
  ses_item chosen; // Whose properties are shown.
  ses_row chosen_row;
  const char *title; // "Fox", "3 things", or the scene's name.

  // What stays from build to build.
  uint64_t *seen; // Fields that were shown for this selection, so none disappears under the hand.
  size_t seen_count, seen_room;
  uint64_t seen_for;
  uint64_t opened[64]; // Components whose defaults are shown.
  size_t opened_count;
  look_do todo;
  size_t todo_index;
  ses_item wanted;
  bool holding; // A value is being dragged or typed.
  uint64_t held;
  look_hsv picked; // The hue a grey was mixed from.

  // The outline.
  look_node *nodes; // The first one is the scene itself.
  look_place *by_id;
  size_t node_count, node_room;
  uint64_t nodes_version;
  char *names;
  size_t names_used, names_room;
  spfx_ui_tree *tree;
  uint64_t revealed;
  uint64_t index_shows; // The same for the index of Pages.
  size_t index_place;   // Where in the list that was,
  bool index_seen;      // and whether it was in view.
  int index_settles;    // Frames it still takes to scroll there.
  bool lit_by_list;     // The thing lit up in the scene is the one under the pointer in a list.
  char filter[64];

  // The scene's part of the window.
  spfx_ui_id scene_box;
  spfx_rect scene; // Points.
  ses_grab grab;
  bool scene_held, over_scene;
  double pressed_at;
  spfx_vec2 pressed_pixel;
  int clicks;
  bool grid;
  uint64_t seen_problem; // The newest one a person has looked at.

  // The arrangements' own.
  float side[LOOK_WAYS][2]; // Widths that a divider changes.
  float strip;              // Height of the open list of problems.
  bool strip_open, outline_open, all_open, all_lively, adding;
  look_card card;
  uint64_t card_for;
  spfx_vec2 card_size;
  int problem_open; // One more than the index; 0: none.
};

// ---- Memory and text (read.c) ----

// Ends the program with a message if there is no memory, as the engine does.
void *look_grow(void *old, size_t count, size_t size);
// Text that lives until the next frame.
const char *look_text(look *l, const char *format, ...) SPFX_PRINTF(2, 3);
// Zeroed, for drawing callbacks, for as long.
void *look_keep(look *l, size_t size);
void look_text_reset(look *l);
void look_text_free(look *l);

void look_read(look *l); // At the start of every build.
uint64_t look_hash(const char *text);
const char *look_kind_word(const look *l, ses_kind kind); // "Picture", "Model"
spfx_ui_icon look_kind_icon(ses_kind kind);
uint8_t look_title_icon(const look *l); // Beside look.title.
void look_open_section(look *l, spfx_type type, bool open);
bool look_shown(const look *l, const look_section *s, const look_prop *p);
// A stored value as a person reads it: "2.5 m", "on", "Smooth".
// What a property that points at a file can be set to. Valid until the next frame.
ses_choice *look_choices(look *l, const spfx_property *p, size_t *count);
const char *look_readable(look *l, const spfx_property *p, const char *text);
const char *look_formatted(look *l, const spfx_property *p, const void *value);

// ---- Appearance (theme.c, theme_canvas.c, theme_pages.c) ----

void look_theme(look *l); // Sets the theme, the density and the classes of the current arrangement.
void look_theme_canvas(spfx_ui_theme *theme);
void look_theme_pages(spfx_ui_theme *theme);

// ---- Values (value.c, color.c) ----

typedef enum look_shape {
  LOOK_IN_FIELD = 0, // In a form: fills its column.
  LOOK_IN_CELL,      // In a table: no box until the pointer comes.
  LOOK_IN_SENTENCE   // As wide as what it says.
} look_shape;

// The control for a property's value. Everything a person does with it reaches the session at once.
void look_value(look *l, const look_prop *p, look_shape shape);
// Whether the value names a file that is no longer there.
bool look_file_gone(look *l, const look_prop *p);
// A value that is only shown, muted.
void look_plain_value(look *l, const char *text, const spfx_ui_box *box);
void look_color(look *l, const look_prop *p, look_shape shape);

// ---- Components (parts.c, outline.c, scene.c) ----

// Remembers it for after the build, so that nothing changes under the rows that are still to come.
void look_ask(look *l, look_do what, size_t index);
void look_act(look *l); // Does it.
bool look_can(const look *l, look_do what);
void look_keys(look *l);

void look_space(look *l); // Takes up what is left.
void look_gap(look *l, float points);
// At the lower edge of a STACK over a list that goes on below: its end fades into the surface.
void look_goes_on(look *l);
bool look_icon_button(look *l, spfx_ui_icon icon, const char *name, look_do what, bool on);
// Play or Stop, Pause and Step. With `all`, the last two are there while editing as well, disabled.
void look_transport(look *l, bool all, bool words);
void look_zoom(look *l);
void look_history(look *l); // Undo and redo.
// For when nothing is selected: a link to the thing a person plays.
void look_start_with(look *l);
// The keys for it as this system writes them, or NULL.
const char *look_chord(look *l, look_do what);

// "Jump height 2.5 → 3.4", Keep, Discard.
void look_change(look *l, size_t index, bool name);
// The other value of a tried one: what it was while the game runs, what was tried once it stopped.
const char *look_other(look *l, const look_prop *p, const char **word);
// What went wrong, where, and the way out.
void look_problem(look *l, size_t index, bool where);

void look_outline_read(look *l);
void look_outline(look *l, const spfx_ui_box *box);
void look_filter(look *l); // The field above it.
const look_node *look_node_of(const look *l, uint64_t id);
// The thing to light up in a list because the pointer is on it in the scene, or 0.
uint64_t look_lit(const look *l);
uint64_t look_node_id(ses_item item);
// The things that can be added, as a menu at the button built last.
void look_add_menu(look *l, const char *name);

// The hole in the panels where the scene shows, with outlines, handles and trails drawn over it.
void look_scene(look *l, const spfx_ui_box *box);
// Where a falling thing is caught, it is lifted onto the ground within one step, and that bends the end of
// its path. This moves such points to where the path meets the ground.
void look_land(spfx_vec2 *points, int count);
typedef struct look_line {
  spfx_vec2 at[SES_OUTLINE_POINTS + 1];
  int count;
} look_line;

// The lines to draw for an outline, without its cut sides: the thing goes on there, and a line along the edge
// of the view would frame the view. Writes at most `count` lines and returns how many.
int look_outline_lines(const ses_outline_point *point, size_t count, look_line *line);
void look_scene_event(look *l, const spfx_event *event);
spfx_rect look_scene_pixels(const look *l);
// The part of the scene the selected things cover, in points. False: nothing is selected or it isn't in view.
bool look_chosen_rect(look *l, spfx_rect *out);
// The same for what the work is about: the selected things, or else what a person plays.
bool look_subject_rect(look *l, spfx_rect *out);
// Everything in the view that has a picture or a shape, in points. It lives until the next frame.
const ses_thing_shape *look_things(look *l, size_t *count);

// ---- Property rows (rows.c) ----

// One line of a form: what it is called, its value, and under it what it was if it is only tried.
void look_form_row(look *l, size_t prop);
// Every section as a form. `few`: only the position and the scripts, and the other components by name, to be
// opened.
void look_form(look *l, bool few);
// Whether look_form shows this tried value, with its own way out below it.
bool look_form_shows_tried(const look *l, bool few, size_t change);
void look_section_name(look *l, const look_section *s);
// The mark before a value that was set by hand; a click takes it back to its default.
void look_set_mark(look *l, size_t prop);

// ---- The three ----

void look_canvas(look *l);
void look_bench(look *l);
void look_pages(look *l);

#endif
