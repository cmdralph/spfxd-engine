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
  LOOK_SHEET,      // One that lies along the lower edge.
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
  LOOK_HEADING,     // Over a part of a page.
  LOOK_STRONG,      // A name among other text.
  LOOK_SMALL,       // Muted and small: counts, places, times.
  LOOK_ALARM,       // Text of a problem.
  LOOK_SIGN,        // A problem in the scene, at its thing.
  LOOK_ALARM_BUTTON,
  LOOK_FAINT, // A button that waits at the edge: muted until the pointer comes.
  LOOK_DOT,   // The mark of a value that was set by hand.
  LOOK_STOP,  // The main button while the game runs.
  LOOK_CLASSES
} look_class;

// ---- What was read from the session ----

#define LOOK_DIFFERENT "—"

typedef struct look_prop {
  spfx_property p;
  uint64_t id; // Of its key.
  const void *value;
  bool mixed, set;
  bool tuned;    // Tried while playing and neither kept nor discarded.
  bool live;     // And that try is what the control shows, because the game still runs.
  size_t change; // Its place in look.tried.
  // What a tuned one was while the game runs, and what was tried after it, for people. LOOK_DIFFERENT if that
  // isn't the same for all chosen things.
  const char *other;
  bool differ;             // It isn't.
  bool restores;           // The saved value is another one than `other`, so there are two ways back.
  const char *cannot_keep; // Why a tuned one can't be kept for any of the chosen things. NULL: it can.
} look_prop;

typedef struct look_tried { // A value changed while playing. Copied, because changing another one moves the
                            // list.
  const char *label, *thing, *before, *now;
  const char *cannot_keep; // NULL: it can.
  uint64_t row;            // The id of the property that stands for it, if its thing is chosen; else 0.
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
  uint32_t shown;                // How many of its children are visible. They come first in look.order.
  bool visible;                  // It or something in it matches the filter.
  size_t name_at;
  ses_row row;
} look_node;

typedef struct look_entry { // One thing in the index of Pages.
  uint32_t node;
  int depth;
  bool folded; // Its parts are listed on its own page.
} look_entry;

typedef struct look_place { // To find a node by its number.
  uint64_t id;
  uint32_t index;
} look_place;

typedef struct look_block { // Text that lives until the next frame.
  struct look_block *next;
  size_t used, size;
  _Alignas(16) char bytes[];
} look_block;

typedef enum look_do { // Everything a person can do here (actions.c, docs/design/actions.md).
  LOOK_DO_NONE = 0,
  // Playing and the project.
  LOOK_DO_PLAY,
  LOOK_DO_PAUSE,
  LOOK_DO_STEP,
  LOOK_DO_UNDO,
  LOOK_DO_REDO,
  LOOK_DO_SAVE,
  LOOK_DO_REVERT,
  LOOK_DO_SCENES,
  LOOK_DO_OPEN_SCENE, // The one in look.wanted_scene.
  // What is chosen.
  LOOK_DO_RENAME,
  LOOK_DO_CUT,
  LOOK_DO_COPY,
  LOOK_DO_PASTE, // Index 1: to where the scene's menu was asked for.
  LOOK_DO_DUPLICATE,
  LOOK_DO_DELETE,
  LOOK_DO_SWITCH,
  LOOK_DO_UP,
  LOOK_DO_DOWN,
  LOOK_DO_INTO,
  LOOK_DO_OUT,
  LOOK_DO_NUDGE, // An index into the arrow keys, plus four for the long way.
  LOOK_DO_ALL,
  LOOK_DO_NOTHING,
  LOOK_DO_CHOOSE, // The thing in look.wanted.
  // Adding, and what a thing is made of.
  LOOK_DO_ADD,
  LOOK_DO_ADD_INSIDE,
  LOOK_DO_ADD_PART,
  LOOK_DO_REMOVE_PART, // The section with the index.
  LOOK_DO_OPEN_FILE,   // Of the section with the index, or else the first script's.
  LOOK_DO_RESET,       // The property with the index.
  // Looking.
  LOOK_DO_FRAME,
  LOOK_DO_HOME,
  LOOK_DO_GRID,
  LOOK_DO_SNAP,
  LOOK_DO_SNAP_SIZE, // With it in hundredths, or 0 for the one there is.
  LOOK_DO_MODE,      // Between 2D and 3D.
  LOOK_DO_CLOSER,
  LOOK_DO_FURTHER,
  LOOK_DO_FULL_SIZE,
  LOOK_DO_LIST,
  LOOK_DO_FIND,
  LOOK_DO_MENU,
  LOOK_DO_WAY,         // The arrangement with the index.
  LOOK_DO_PIN_OUTLINE, // Canvas: at the side, or floating again.
  LOOK_DO_PIN_CARD,
  // Problems and tried values.
  LOOK_DO_PROBLEM, // The next one.
  LOOK_DO_GO,      // To the problem with the index.
  LOOK_DO_FIX,     // It.
  LOOK_DO_KEEP,    // The tried value with the index.
  LOOK_DO_DISCARD, // The same.
  LOOK_DO_RESTORE, // The saved value of the property with the index.
  LOOK_DO_KEEP_ALL,
  LOOK_DO_DISCARD_ALL,
  LOOK_DO_COUNT
} look_do;

typedef struct look_key {
  uint8_t mods;
  uint32_t key; // 0: none.
} look_key;

typedef struct look_action {
  const char *id;    // In docs/design/actions.md.
  const char *words; // When there is nothing better to say. look_words has what fits this moment.
  look_key keys[3];  // The first one is the one that is shown.
  bool playing;      // It works while the game runs, too.
} look_action;

typedef enum look_list { // A list to choose from that opens at its button.
  LOOK_NO_LIST = 0,
  LOOK_LIST_ADD,
  LOOK_LIST_PART,
  LOOK_LIST_SCENES
} look_list;

typedef struct look_pick { // One line of such a list.
  uint64_t key;
  const char *label;
  const char *note; // Muted, at its end. NULL: none.
  const char *tip;
  spfx_ui_icon icon;
  spfx_texture picture; // Instead of the icon.
  bool checked;
} look_pick;

typedef struct look_family { // The chosen things as places in the outline, for what moves all of them.
  uint32_t parent;           // What they lie in, as an index into look.nodes. 0: the scene.
  uint32_t first, last;      // The first and the last of them among its children.
  size_t count;              // How many of them the outline has.
  bool apart;                // They lie in different places.
  bool off;                  // Each of them is switched off itself.
} look_family;

typedef struct look_renaming {
  uint64_t node; // 0: nothing is being renamed.
  bool in_list;  // In its row, not where the name leads the card, the table or the page.
  bool listed;   // It was asked for in the list, where the keyboard goes back to.
  bool fresh;    // Its field has yet to get the keyboard.
  int waits;     // Builds until it has to have it.
  bool done;     // The name is to be taken after this build,
  bool by_key;   // because of Enter, so the keyboard goes back to where it was.
  char name[512];
} look_renaming;

#define LOOK_SIGNS 20 // More would hide the scene. The bar counts all problems.

typedef struct look_sign { // Of a problem, at its thing in the scene.
  ses_item item;
  spfx_ui_id box;
} look_sign;

typedef struct look_placing { // Something that is about to be added.
  char name[64];              // For ses_create. "": nothing.
  char label[128];
  ses_kind kind;
  spfx_id file;
  ses_item parent;
  bool carried; // Out of the list with the button held: it lands where that is let go.
} look_placing;

typedef struct look_notice { // One sentence over the scene.
  char text[320];
  double until; // By look.clock. It keeps its words after that, to fade out with them.
  bool stays;   // Until then, whatever is done meanwhile.
} look_notice;

typedef enum look_menu { LOOK_NO_MENU = 0, LOOK_MENU_THING, LOOK_MENU_SCENE } look_menu;

typedef enum look_drag { LOOK_DRAG_NONE = 0, LOOK_DRAG_READY, LOOK_DRAG_ON } look_drag;

typedef struct look_card { // A floating panel's place, in points of the room the pinned ones leave.
  bool placed, moved;      // `moved`: by hand, so it stays.
  spfx_vec2 at;
  float rest;   // Its height without the values, which scroll.
  float values; // The height of all of them.
  float most;   // How high it may become without covering what it is about. 0: as high as the window allows.
  look_drag drag;
  spfx_vec2 from;   // Its corner in the window when the drag began,
  spfx_vec2 before; // and what is right again if that is given up.
  bool had_moved, had_pinned;
  bool to_edge; // Letting go now pins it.
  float least;  // How far to the left it may stand, in the last build.
  bool slides;  // On its way to another place, because the outline needs this one.
  bool aside;   // Its place was chosen beside the open outline.
  float read;   // The height that the last build went by. -1: none did.
} look_card;

// Where a list of values may end while more of them follow: in the middle of a row, so that it doesn't look
// complete, nor cut off by accident.
typedef struct look_cut {
  float top;  // Of the first section, in points.
  float most; // The room for the rows.
  float at;   // The last middle of a row in it, below `top`. 0: none is.
} look_cut;

typedef struct look_sides {  // Canvas: how the window is divided, in points.
  float wide, high;          // The window.
  float left, right;         // The pinned outline and card. 0: it floats.
  float left_now, right_now; // The same while one comes or goes.
  float was[2], part[2];     // Of each its last width, and how much of that is there.
  bool sliding;
  bool sheet;   // Too narrow for panels at the sides.
  bool no_room; // For the outline beside the pinned card.
  bool tight;   // The pill has to leave something out.
} look_sides;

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
  size_t problem_count;
  size_t trouble_count, printed_count; // Of these: what is wrong, and what scripts printed.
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
  bool todo_row; // For "Keep" and "Discard": see look_ask_row.
  ses_item wanted;
  spfx_id wanted_scene;
  bool opening;   // The wanted scene opens when the next frame begins.
  uint64_t going; // The key of the problem that is gone to then. 0: none.

  // What is going on: a list or a menu that is asked for, a name that is typed, a thing without a place.
  look_list list;       // To be opened by the next build.
  spfx_rect list_at;    // Where its button was in the last build. It opens once that rests in view.
  char pick_filter[64]; // What was typed into it.
  ses_item add_to;      // What the thing to be added will lie in. Zero: the scene.
  look_menu menu;       // To be opened by the next build,
  spfx_vec2 menu_at;    // here, in points of the scene's box.
  bool menu_pointed;    // A pointer asked for the scene's menu, so pasting goes there.
  spfx_ui_id more;      // The "..." of the bar, which has the scene's menu.
  struct {              // The menu of what is chosen, made once in a build.
    spfx_ui_menu_item *item;
    int count;
  } thing_menu;
  look_sign signs[LOOK_SIGNS]; // Those of the last build.
  int sign_count;
  look_renaming renaming;
  look_placing placing;
  look_notice notice;
  bool greeted;            // Whether what is left from last time has been said.
  float notice_shown;      // 0 to 1, while it comes and goes.
  char new_part[80];       // The component to be added after this build.
  spfx_type had_parts[64]; // What there was before it.
  size_t had_part_count;
  bool looks_for_part;    // The one that is new gets opened,
  spfx_type reveals_part; // and is scrolled into view.
  bool find;              // The filter gets the keyboard with the next build.
  bool finding;           // Pages: the filter shows.
  bool listed;            // The keyboard is in the list of things.
  spfx_ui_id outline;     // That list.
  spfx_ui_id covers[8];   // What lies over the scene, so that nothing is added below it.
  int cover_count;
  spfx_ui_id covering[8]; // The same, while it is being built.
  int covering_count;
  bool holding;       // A value is being dragged or typed,
  uint64_t held_with; // with this chosen (look_chosen_key).
  uint64_t held;
  look_hsv picked; // The hue a grey was mixed from.

  // The outline.
  look_family family;
  look_node *nodes; // The first one is the scene itself.
  look_place *by_id;
  size_t node_count, node_room;
  uint64_t nodes_version;
  uint64_t matched; // The version and the filter that `visible`, `shown` and `order` belong to.
  uint32_t *order;  // For every child its index, beside its siblings, the visible ones first.
  size_t match_room;
  size_t marker_room; // How many marks of the scene there was room for the last time.
  size_t matches;     // How often all of them were gone through. For tests.
  char *names;
  size_t names_used, names_room;
  spfx_ui_tree *tree;
  bool any_off, any_wrong; // Whether any row has the sign for it.
  uint32_t *scripted;      // The nodes with a script or an event sheet.
  size_t scripted_count, scripted_room;
  uint64_t revealed;
  look_entry *entries; // The index of Pages,
  size_t entry_count, entry_room;
  // For which outline and filter they were read, folded for which choice, and with which one marked.
  uint64_t entries_matched, entries_folded, entries_chosen;
  size_t entry_chosen;  // Where in it the chosen thing is. entry_count: nowhere.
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
  bool turning;          // It is held by the right button,
  bool as_right;         // which may be the left one with Ctrl held, on a Mac,
  spfx_vec2 turned_from; // and went down here, in pixels,
  ses_item turned_on;    // on this. Zero: on nothing that lights up.
  float snap_step;       // The last one, for when snapping is switched on again.
  float low;             // Points of the scene's lower edge that panels lie over.
  double pressed_at;
  spfx_vec2 pressed_pixel;
  int clicks;
  bool grid;
  uint64_t seen_problem; // The newest one a person has looked at.
  uint64_t *looked;      // The keys of all that were looked at (trouble.c),
  size_t looked_count, looked_room;
  uint64_t looked_for; // and the problems for which `unseen` is right.
  bool unseen;
  bool trouble_open; // Canvas: it is about a file, so it is said over the pill and not at a thing.

  // The arrangements' own.
  float side[LOOK_WAYS][2]; // Widths that a divider changes.
  float strip;              // Height of the open list of problems.
  bool strip_open, outline_open, all_open, all_lively;
  bool changes_open;                // Canvas: the bar lists each of many tried values.
  bool outline_pinned, card_pinned; // Canvas: wanted at the side. look.sides says whether they are.
  look_sides sides;
  bool sheet_closed, sheet_plays; // `sheet_plays`: open while playing too, where it covers the game.
  bool sheet_shows;               // What was chosen comes into view above it.
  bool sheet_open;                // In the last build.
  float sheet_high;
  uint64_t sheet_for;
  look_card card;
  uint64_t card_for;
  look_cut cut;
  spfx_ui_id card_box;
  spfx_vec2 card_size;
  uint64_t problem_open; // The key of the one that "Next problem" went to last; 0: none.
  size_t problem_at;     // Where it stands in the list, or the one after it once it is solved.
  // The strip of the Workbench.
  bool strip_reveal; // Its list scrolls to problem_open.
  bool strip_clear;  // "Clear" was pressed; done once the strip is built.
  // The top bar of the Workbench, as measured in the build before: the widths of Play's group, and of both
  // ends with all that may stand there.
  float bar_transport, bar_left, bar_right;
  bool bar_no_step; // The step of the magnet was left out of it.
  // Pages.
  size_t index_whole;    // Entries of the index when nothing is looked for.
  uint64_t page_about;   // What the page is about, as a number,
  uint32_t page_turns;   // and how often that changed, which fades the text in.
  uint64_t all_parts;    // The thing all of whose parts are named.
  uint64_t rest[128];    // The values that were opened under "Everything else" and stay there,
  size_t rest_count;     // so that none moves up into a sentence under the hand,
  uint64_t rest_for;     // of this thing.
  spfx_ui_id rest_box;   // What opens there, for how far it is open,
  float rest_height;     // and how high it is when it is.
  bool to_scene;         // The link to the scene's page was pressed. Chosen nothing once the screen is built.
  int bar_level;         // How much has left the line under the scene for want of room.
  uint64_t index_cursor; // The entry of the index that the keyboard is on.
  bool index_go;         // It gets the keyboard with this build.
  bool index_chose;      // The next choice was made in the index, so the keyboard stays where it is.
  uint64_t index_anchor; // Where a range that is chosen with Shift starts.
  spfx_ui_id index_on;   // The entry that had the keyboard last,
  size_t index_on_at, index_on_rows; // and where it stood.
  float index_scroll;                // How far the index is scrolled,
  double index_still;                // and since when, by look.clock, it hasn't moved.
  float index_high;                  // How high it was then,
  int index_tries;                   // and how often it was since asked to come to rest.
  bool index_again;     // Something is carried or coming to rest, so the next frame has work to do.
  char index_typed[64]; // What it was last filtered by.
  size_t builds;        // How often the screen was built. For tests.
  struct {              // Where the columns of the index were laid out, for what is dragged over them.
    spfx_ui_id box, list;
    spfx_vec2 origin; // Of the first column's first row, also while that is scrolled away.
    float each, apart, row;
    size_t rows, columns;
  } index_at;
  struct {               // An entry that is being dragged.
    spfx_ui_id id;       // Zero: none.
    uint64_t node, over; // What was pressed, and the entry the pointer is on.
    uint64_t parent, after;
    int where; // Before `over`, into it or after it.
    int depth; // Of the line.
    bool offered;
    bool given_up; // Escape. The button is still down.
    bool told;     // Why it can't go there is being said.
    spfx_vec2 pointer;
    double scrolled; // When the list last went on by itself, by look.clock.
  } drag;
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
const char *look_kind_word(const look *l, ses_kind kind); // "Sprite", "Model"
spfx_ui_icon look_kind_icon(ses_kind kind);
uint8_t look_title_icon(const look *l); // Beside look.title.
void look_open_section(look *l, spfx_type type, bool open);
bool look_shown(const look *l, const look_section *s, const look_prop *p);
// A stored value as a person reads it: "2.5 m", "on", "Smooth".
// What a property that points at a file can be set to. Valid until the next frame.
ses_choice *look_choices(look *l, const spfx_property *p, size_t *count);
const char *look_readable(look *l, const spfx_property *p, const char *text);
const char *look_formatted(look *l, const spfx_property *p, const void *value);
// The same of what ses_property_saved gave: a thing in it is called what the scene calls it, even if the
// running game has removed it.
const char *look_formatted_saved(look *l, const spfx_property *p, const void *saved);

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

// Tells the session what a field did with its value.
void look_tell(look *l, const look_prop *p, uint32_t phases, const void *value);
// What is being typed can't be read any more: the value goes back to what it was, and the typing goes on.
void look_untell(look *l, const look_prop *p);
// The control for a property's value. Everything a person does with it reaches the session at once.
void look_value(look *l, const look_prop *p, look_shape shape);
// Forgets that a field is being typed into. The session has every letter already and ends the change by
// itself, so what the field still has to say would be about whatever is chosen by then.
void look_value_take(look *l);
// Whether the value names a file that is no longer there.
bool look_file_gone(look *l, const look_prop *p);
// A value that is only shown, muted.
void look_plain_value(look *l, const char *text, const spfx_ui_box *box);
void look_color(look *l, const look_prop *p, look_shape shape);

// ---- What can be done (actions.c, act.c) ----

const look_action *look_action_of(look_do what);
// What it is called right now: "Undo: Move Fox", "Bring Fox into view".
const char *look_words(look *l, look_do what);
// The keys for it as this system writes them, or NULL.
const char *look_chord(look *l, look_do what);
// For a tooltip: `name` and the keys for it, or why it can't be done now.
const char *look_tip(look *l, look_do what, const char *name);
// `why`, which may be NULL, gets the reason in words if it can't be done now.
bool look_can(const look *l, look_do what, const char **why);
#define LOOK_IS_DEFAULT "It has its default already."
// Why this one can't go back to its default. NULL: it can.
const char *look_why_no_reset(const look *l, const look_prop *p);
// Remembers it for after the build, so that nothing changes under the rows that are still to come.
void look_ask(look *l, look_do what, size_t index);
// "Keep" or "Discard" for look.props[prop], and so for everything that is chosen. look_ask with the same
// words is about one tried value.
void look_ask_row(look *l, look_do what, size_t prop);
void look_act(look *l); // Does it.
void look_go(look *l);  // To the problem in look.going, when a frame begins.
// Brings what is chosen into the part of the scene that no panel covers, if it isn't there. Not while
// playing.
void look_show_chosen(look *l);
void look_keys(look *l);
// The sentence over the scene, for what a person couldn't know otherwise. It goes by itself.
void look_say(look *l, const char *format, ...) SPFX_PRINTF(2, 3);
// A name for a menu's line or a sentence, cut if it is long.
const char *look_short(look *l, const char *name);
// The script or sheet to open for a thing: that of the section, or of the first one with a script. Zero:
// none.
spfx_id look_script_file(const look *l, size_t section);
const char *look_file_name(look *l, spfx_id file); // "player.luau"

// ---- Order (order.c) ----

void look_family_read(look *l);
// Where the chosen things would go. False, with the reason, if they can't.
bool look_order(const look *l, look_do what, ses_item *parent, ses_item *after, const char **why);
void look_reorder(look *l, look_do what);
// For the outline's tree.
bool look_can_move(void *user, const uint64_t *nodes, int64_t count, uint64_t parent, uint64_t after);
void look_move(void *user, const uint64_t *nodes, int64_t count, uint64_t parent, uint64_t after);

// ---- Menus (menu.c) ----

// Gives the box the menu of what is chosen. The box chooses its thing itself on a secondary click. True in
// the build where something was chosen from it.
bool look_thing_menu(look *l, spfx_ui_id target);
// The "..." of a thing's name, of a component, and of the arrangement's bar.
void look_thing_more(look *l);
void look_part_more(look *l, size_t section);
// Right after the box of a value began: the key and the menu that take it back to its default. They are
// about whatever is in that box. The value's mark does the same, for the pointer.
void look_value_ways(look *l, const look_prop *p);
void look_scene_more(look *l);
// Where the scene's own menus hang: at the pointer or at what is chosen. Inside the scene's box.
void look_menu_spot(look *l);
// The first thing that lights up under the pointer. False if there is none.
bool look_pointed(look *l, ses_item *out);

// ---- Lists to choose from (pick.c, place.c, part.c, scenes.c) ----

// A line that is being dragged out of a list. In the build where it is let go, `held` is false.
typedef struct look_carry {
  bool on, held;
  size_t line;
} look_carry;

typedef struct look_pick_desc {
  const char *name;
  bool open;                                 // From this build on. Its button has to be the box built last.
  bool hidden;                               // Something is being dragged out of it.
  size_t (*lines)(look *l, look_pick **out); // Only called while it is open.
  const char *above, *below;                 // Muted lines around it. NULL: none.
  const char *empty;                         // Instead of the lines, if there are none.
  look_do last[2];                           // Buttons at its end, below a line.
  look_carry *carry;                         // NULL: its lines can't be dragged.
} look_pick_desc;

// Returns the line that was chosen, or -1. The list is closed then.
// Behind a button: whether its list opens now. The button has to be in view first, or the list would hang
// from a place that nobody sees.
bool look_list_opens(look *l, look_list list);
int64_t look_pick_list(look *l, const look_pick_desc *desc);
// Whether the filter is somewhere in the name, whatever the case. An empty one is in all.
bool look_matches(const char *name, const char *filter);

void look_add_button(look *l);
void look_place_start(look *l, const ses_new *what, bool carried);
void look_place_stop(look *l);
void look_place_check(look *l); // Ends it when the thing it was to lie in is gone. For the build.
// Adds it there, in window pixels. NULL: in the middle of the view.
void look_place_down(look *l, const spfx_vec2 *pixel, bool again);
// Whether something that is let go here, in window pixels, lands in the scene.
bool look_place_free(const look *l, spfx_vec2 pixel);
void look_cover(look *l); // The box built last lies over the scene.

void look_add_part(look *l, uint16_t style);  // "Add a component", with its list.
void look_part_list(look *l);                 // That list alone. It hangs from the box built last.
void look_part_act(look *l);                  // Adds what was chosen there.
void look_part_find(look *l);                 // Once everything is read: opens what is new.
void look_part_seen(look *l, spfx_type type); // Behind a section: scrolls to it if it is that one.
void look_scene_name(look *l, float most);    // The name of the scene, with the list of scenes.
void look_scene_list(look *l);                // That list alone. It hangs from the box built last.
void look_unsaved_dot(look *l);               // Behind it. Nothing if everything is saved.

// ---- Names (name.c) ----

void look_rename(look *l);
void look_rename_stop(look *l, bool by_key);
void look_rename_act(look *l);  // Takes the new name, after the build.
void look_rename_take(look *l); // Ends the renaming and takes what has been typed, at once.
// The name of what is chosen, where it leads the card, the table or the page, and the free room behind it in
// that row. A click on it renames; what else the pointer does with it is for the caller.
spfx_ui_signal look_name(look *l, uint16_t style, bool leads_page);
// Whether the node's name is a field in its row now. Then look_name_field builds it.
bool look_renames(const look *l, uint64_t node);
void look_name_field(look *l, const spfx_ui_box *box);
// The next thing around this one that is switched off itself, or NULL.
const look_node *look_off_above(const look *l, const look_node *n);
// Behind a name: "Off", as a button that switches it on, or why it is off all the same.
void look_off_word(look *l);
bool look_off_sign(look *l); // The same without the word, where there is no room for it. False if it is on.

// ---- Problems that were looked at (trouble.c) ----

void look_saw(look *l, uint64_t key);
void look_saw_all(look *l);
bool look_unseen(look *l); // Whether there is one that wasn't. Scripts' printed lines don't count.

// ---- Components (parts.c, outline.c, scene.c, hand.c) ----

void look_space(look *l); // Takes up what is left.
void look_gap(look *l, float points);
// At the lower edge of a STACK over a list that goes on below: its end fades into the surface.
void look_goes_on(look *l);
void look_goes_back(look *l); // The same at its upper edge, for a list that is scrolled.
// `name` NULL: what the action is called now.
bool look_icon_button(look *l, spfx_ui_icon icon, const char *name, look_do what, bool on);
// Play or Stop, Pause and Step. With `all`, the last two are there while editing as well, disabled.
void look_transport(look *l, bool all, bool words);
void look_zoom(look *l);
void look_history(look *l); // Undo and redo.
// A divider for a width or height that is 0 in `kept` for as long as it is as it comes: `now` is what it is
// on the screen. Dragging it sets `kept`, a double click makes that 0 again. `panel` as for spfx_ui_splitter.
void look_divider(look *l, const char *name, spfx_ui_align panel, float *kept, float now, float min,
                  float max);
// How long the game has run: "0:12", from an hour on "1:02:03", and "0:12.4" while it is paused.
const char *look_play_time(look *l);
// The magnet and the size of its steps, behind it. Not `always`: in front of it, and only while it is on.
void look_snap(look *l, bool always);
void look_snap_switch(look *l);
float look_snap_size(const look *l);    // Of a step, also while snapping is off.
void look_snap_by(look *l, float size); // Switches it on with steps of this size.
// For when nothing is selected: a link to the thing a person plays, or to adding something if there is
// nothing.
void look_start_with(look *l);

// "Jump height 2.5 → 3.4", Keep, Discard.
void look_change(look *l, size_t index, bool name);
// The tooltips of "Keep" and "Discard" for a tuned property. `beside`: what it goes back to stands there.
const char *look_keep_tip(look *l, const look_prop *p);
const char *look_discard_tip(look *l, const look_prop *p, bool beside);
// `text` is another value of `p`, as look_prop.other has it. Leaves out the numbers that the sentence about
// `p` leaves out, too, such as how deep a thing stands in a flat view.
const char *look_as_said(look *l, const look_prop *p, const char *text);
// What went wrong, where, and the way out.
void look_problem(look *l, size_t index, bool where);
// Whether it is wrong with the thing whose properties are shown.
bool look_about_chosen(const look *l, const ses_problem *p);

void look_outline_read(look *l);
void look_outline(look *l, const spfx_ui_box *box);
void look_list_empty(
    look *l);              // Why no list of things has a row, where the first would be. Nothing if one has.
void look_filter(look *l); // The field above it.
const look_node *look_node_of(const look *l, uint64_t id);
uint64_t look_chosen_key(const look *l); // Another one for everything else that is chosen; 0: nothing.
// The thing to light up in a list because the pointer is on it in the scene, or 0.
uint64_t look_lit(const look *l);
uint64_t look_node_id(ses_item item);
// Goes through the outline only if it or the filter changed since the last time.
void look_match(look *l);
// The visible children of a node, `shown` of them.
const look_node *look_child(const look *l, const look_node *n, uint32_t index);
// The eye of something that is switched off itself, in a list. It switches it on.
void look_off_eye(look *l, const look_node *n, float width);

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
// The thing whose sign was there in the last build. NULL: none.
const ses_item *look_sign_at(const look *l, spfx_vec2 pixel);
bool look_inside_scene(const look *l, spfx_vec2 pixel);
// Whether it fills the view, like a sky. It is always under the pointer, so it isn't lit up.
bool look_backdrop(const look *l, const ses_outline_shape *shape, float pixels_per_point);
float look_pixels_per_point(const look *l);
bool look_command_held(const look *l); // Cmd on macOS, Ctrl elsewhere.
// Whether the lines of the steps show, because something is moved or placed along them.
bool look_steps_show(const look *l);
spfx_rect look_scene_pixels(const look *l);
spfx_rect look_free_pixels(const look *l); // Without what the open outline and the panels below cover.
// The part of the scene the selected things cover, in points. False: nothing is selected or it isn't in view.
bool look_chosen_rect(look *l, spfx_rect *out);
// The same for what the work is about: the selected things, or else what a person plays.
bool look_subject_rect(look *l, spfx_rect *out);
// Everything in the view that has a picture or a shape, in points. It lives until the next frame.
const ses_thing_shape *look_things(look *l, size_t *count);

// ---- Property rows (rows.c) ----

// One line of a form: what it is called, its value, and under it what it was if it is only tried.
void look_form_row(look *l, size_t prop);
typedef enum look_form_part { LOOK_FORM_ALL = 0, LOOK_FORM_MAIN, LOOK_FORM_REST } look_form_part;

// Every section as a form. `few`: only the position and the scripts, and the other components by name, to be
// opened. The parts are for two columns: what matters most, and the rest.
void look_form(look *l, bool few, look_form_part part);
// Whether look_form shows this tried value, with its own way out below it.
bool look_form_shows_tried(const look *l, bool few, size_t change);
void look_section_name(look *l, const look_section *s);
// At the end of that name: opening its file, and the "..." of a component.
void look_section_ways(look *l, const look_section *s);
#define LOOK_MARK_W 14.0f // Before every label, for the mark of a value that was set.
// The mark before a value that was set by hand; a click takes it back to its default.
void look_set_mark(look *l, size_t prop);

// ---- The three ----

void look_canvas(look *l);
bool look_card_stop(look *l);       // Gives up dragging the card of Canvas. False if nobody does.
bool look_card_grew(const look *l); // Or shrank, so that where it stands was decided with its old height.
void look_bench(look *l);
void look_bench_table(look *l, float width); // Its properties: a head and the table (bench_table.c).
void look_strip(look *l, float height);      // Its problems and printed lines; `height`: when open (strip.c).
void look_pages(look *l);

// ---- Pages (pages*.c, index.c) ----

// The entries of the index when nothing is looked for: what it needs height for.
size_t look_index_entries(look *l);

// The size of the page's text.
float look_prose_size(look *l);
void look_prose_above(look *l); // Before a heading: the room above it.
void look_prose_heading(look *l, const char *text);
// Begins a part of the page; spfx_ui_end closes it.
void look_prose_part(look *l, const char *id, uint64_t key);
// A line of words that wraps, to be closed with spfx_ui_end.
void look_prose_begin(look *l, const char *id, const char *label);
// One word of it. `glued` stays with what came before, as a comma does.
void look_prose_word(look *l, const char *from, size_t length, bool glued);
void look_prose(look *l, const char *text); // Word by word.
// A word that is a link. True when it was pressed.
bool look_prose_link(look *l, const char *id, uint64_t key, const char *text, const char *tip);
// The same for the name of a thing or a scene, which is cut short if it is long.
bool look_prose_name(look *l, uint64_t key, const char *name);
// What can be done about a sentence, as links behind it that go to the next line together. Closed with
// spfx_ui_end.
void look_prose_links_begin(look *l);

typedef struct look_piece { // Some words of a paragraph, or a link among them.
  const char *text;
  look_do what;      // Of a link. LOOK_DO_NONE: words.
  bool muted, glued; // Glued: a mark that stays with what came before.
} look_piece;

// A paragraph that is put together before it is built, so that its box has all of it as its name.
typedef struct look_para {
  look_piece piece[64];
  size_t count;
} look_para;

void look_para_words(look_para *p, const char *words);
void look_para_muted(look_para *p, const char *words);
void look_para_mark(look_para *p, const char *mark); // "." or ","
void look_para_link(look_para *p, const char *words, look_do what);

typedef struct look_verb { // Something that can be done, as words of a sentence around its link.
  const char *before, *link, *after;
  look_do what;
} look_verb;

// Keeps of `verbs` those that can be done now and returns how many.
size_t look_prose_can(const look *l, look_verb *verbs, size_t count);
// "a, b or c". `first` begins the sentence with it; `comma` puts one before "or" too.
void look_para_list(look *l, look_para *p, const look_verb *verbs, size_t count, bool first, bool comma);
// What a page says while the game runs instead of what can be done.
void look_para_stop_first(look_para *p);
// Builds it. Returns what the pressed link is for, for the caller to do.
look_do look_para_show(look *l, const char *id, const look_para *p);
// A property as a sentence with its value in it.
void look_prose_prop(look *l, const look_prop *p);

void look_pages_bar(look *l);                       // The line under the scene.
void look_pages_head(look *l, bool narrow);         // Where it lies, the name, what it is.
void look_pages_thing(look *l);                     // What the page says about its thing.
bool look_pages_says(const look *l, size_t change); // The page shows this tried value with its ways out.
void look_pages_scene(look *l);                     // And about the scene, with nothing chosen.

void look_index(look *l, float width, float height);
float look_index_find_height(look *l); // Of the field for finding, which lies in that height.
// Before the index is built: where what is dragged would land, and the drop.
void look_index_drag(look *l);
// Ends a drag that moves nothing.
void look_index_give_up(look *l);
// Behind the list: what the pointer carries.
void look_index_carried(look *l);
// For an entry: draws the line or the edge that shows where it would land.
void look_index_mark(look *l, const look_node *n, spfx_ui_box *box);

#endif
