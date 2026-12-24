// The state behind the screen, and what was read from the session for this build.
#ifndef LOOK_STATE_H
#define LOOK_STATE_H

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
  unsigned mixed_parts; // Which numbers of it are (ses_property_differing).
  bool tuned;           // Tried while playing and neither kept nor discarded.
  bool live;            // And that try is what the control shows, because the game still runs.
  size_t change;        // Its place in look.tried.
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
  bool to_edge;     // Letting go now pins it.
  float least;      // How far to the left it may stand, in the last build.
  bool slides;      // On its way to another place, because the outline needs this one.
  bool aside;       // Its place was chosen beside the open outline.
  float read;       // The height that the last build went by. -1: none did.
  double waits;     // Until then the view is on its way to what is chosen. By look.clock.
  bool looks_again; // The thing moves or gets larger on that way: once it is over, is the card clear of it?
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

#define LOOK_PLACES (LOOK_WAYS + 3)

typedef struct look_view { // What an arrangement shows of the scene. Zeroed: nothing is known.
  ses_pose pose;
  ses_view_mode mode;
  float width, height; // Of the scene's box, in points.
  spfx_rect scene_at;  // The same box in window pixels,
  spfx_rect free;      // and the part of it that nothing covers.
  look_way way;
  uint8_t place; // The arrangement with the panels it has at its sides, 0 to LOOK_PLACES - 1.
  spfx_id scene;
  uint64_t chosen;  // look_chosen_now,
  uint32_t choice;  // and look.choice.
  ses_place thing;  // Where all of that was, to tell whether it was moved since,
  ses_place player; // and the one who is played.
} look_view;

typedef struct look_showed { // What was chosen in a list has been brought into view:
  ses_pose pose;             // here,
  float low;                 // above so much at the lower edge.
  double until;              // Whatever stands there by then came with it. By look.clock.
} look_showed;

typedef struct look_slide { // While panels come and go at the sides, the view goes from one to the other.
  bool on;
  look_view from, to;
  uint64_t chosen; // With what the end was worked out.
  spfx_rect rest;  // The box of the scene at the end of it.
} look_slide;

typedef struct look_lifted { // The sheet of a narrow window has moved the view for what is chosen:
  look_view from;            // from here. Zeroed: it hasn't.
  ses_pose to;
  look_view home; // look.home before that, and for which width of the scene.
  float width;
  bool since; // look.since and look.close before that.
  uint64_t close;
} look_lifted;

typedef struct look_room { // What the scene is as wide as it is by.
  look_way way;
  float width; // Once no panel slides any more.
  float wide;  // The window, in Canvas.
  float side[2];
  bool pinned[2]; // The outline and the card, by somebody. A narrow window has neither all the same.
  bool by_hand;   // Somebody has just changed these, and the panel is still on its way.
} look_room;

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
  // What the view of the scene goes by when the arrangement or its panels change (view.c).
  look_view shown; // In the last frame while editing.
  look_view home;  // What somebody last chose to see. The other arrangements show the same stretch.
  uint64_t close;  // What F brought close there (look_chosen_key). 0: nothing, or it is over.
  bool since;      // Something else was chosen since, or what is chosen was moved.
  look_view views[LOOK_PLACES]; // What each place showed last, until somebody moves the view.
  float scale;                  // Of the screen, by which all of these measure.
  look_slide slide;
  look_room room; // In the last frame.
  look_showed showed;
  look_view unturned; // The one before the last change between flat and depth, until it is moved.
  look_lifted lifted;
  bool refit;         // The arrangement changed, and the view has yet to follow.
  look_way built_way; // The arrangement of the last build, and so of `scene_box`.
  uint8_t settling;   // Builds until another arrangement stands and the scene is shown in it.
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
  uint64_t chosen_key;     // look_chosen_key,
  uint64_t chosen_by_hand; // and what somebody chose, also while a game has taken some of it.
  uint32_t chosen_times;   // ses_selected_times
  uint32_t choice;         // Another one each time something is chosen, also if it's what was chosen before.
  ses_item chosen;         // Whose properties are shown.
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
  ses_item by_name;     // What was just chosen in the outline, alone.
  uint64_t first_click; // What a plain click in a list chose last, which a second one is about too. 0: none.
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
  bool name_cut; // The name of what is chosen had no room in the last build.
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
  look_hsv picked;    // The hue a grey was mixed from.
  uint64_t told;      // The vector whose sentence has the keyboard or the pointer in one of its numbers,
  uint64_t told_with; // with this chosen,
  unsigned told_out;  // and which numbers it has left out since (value.c).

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
  spfx_button held_by;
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
  uint64_t sheet_for;  // For what the view has moved, if it had to,
  bool sheet_for_open; // and whether the sheet was open then.
  look_card card;
  uint64_t card_for;
  look_cut cut;
  spfx_ui_id card_box;
  spfx_vec2 card_size;
  uint64_t problem_open; // The key of the one that "Next problem" went to last; 0: none.
  size_t problem_at;     // Where it stands in the list, or the one after it once it is solved.
  // The strip of the Workbench.
  bool strip_reveal; // Where the problems are listed, problem_open comes into view.
  bool strip_clear;  // "Clear" was pressed; done once the strip is built.
  // The top bar of the Workbench, as measured in the build before: the widths of Play's group, and of both
  // ends with all that may stand there.
  float bar_transport, bar_left, bar_right;
  bool bar_no_step; // The step of the magnet was left out of it.
  // Pages.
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
  spfx_ui_id bar_room;   // The room that is left in it, zero without that line,
  float bar_was;         // and how wide it was when that was decided.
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

#endif
