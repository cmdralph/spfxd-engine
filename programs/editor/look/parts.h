// What the files in this folder share: the components that all three arrangements are made of.
#ifndef LOOK_PARTS_H
#define LOOK_PARTS_H

#include "look/state.h"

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
void look_tell(look *l, const look_prop *p, uint32_t phases, const void *value, unsigned parts);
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
// The same in any case. It never gets closer by that, and steps back only if the thing wouldn't be in view
// otherwise, as halfway between coins that lie far apart, or the camera would stand in it.
void look_bring_chosen(look *l, float seconds);
bool look_sees_chosen(look *l); // Whether that is so. True for what is everywhere, false for nothing chosen.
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

#define LOOK_PAGE_LINE 1.5f  // How far apart the lines of a page are, times the size of the text.
#define LOOK_NAME_H    42.0f // Where the name leads a page, also as a field, so that nothing moves.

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

// "Jump height of Fox 2.5 → 3.4", Discard, Keep. Without "of Fox" while that alone is chosen.
void look_change(look *l, size_t index);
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
// The same from the session itself: a step may have been taken back since the panels were built. `last`,
// which may be NULL, is the one chosen last, and stays as it is if nothing is chosen.
uint64_t look_chosen_now(const look *l, ses_item *last);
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
// The same without the side that the card takes. For what is chosen, when it is shown as large as it gets.
spfx_rect look_close_pixels(look *l);
// Whether only surroundings with nothing in them are chosen (ses_nowhere), now and not when the build began.
bool look_nowhere(const look *l);
// The part of the scene the selected things cover, in points. False: nothing is selected or it isn't in view.
bool look_chosen_rect(look *l, spfx_rect *out);
const spfx_rect *look_chosen_rects(look *l, size_t *count); // Each of them, as long as this build lasts.
bool look_rect_around(const spfx_rect *all, size_t count, spfx_rect *out); // False: there are none.
void look_come_close(look *l, float seconds); // F: what is chosen, as large as it gets.
// From under a sheet or a bar that came with it. That is no movement by somebody.
void look_uncover_chosen(look *l);
// Whether somebody has chosen something since the last time, or nothing. A game that takes something hasn't.
void look_note_choice(look *l);
// Fewer things are chosen than in the last frame, and nobody has chosen anything: taking a step back removed
// one of them. That is no reason to go to the rest, so the views from before are about those now.
void look_follow_the_rest(look *l);
void look_show_above_bar(look *l);
void look_turn(look *l); // Between flat and depth, with what the work is about in the same place.
// The view has changed at once. A card that would lie over what it is about now gets another place.
void look_card_check(look *l);
// Fits the view to the hole that the last build left for the scene, and draws it there. True if it has moved.
bool look_show_scene(look *l);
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

// The size of the page's text.
float look_prose_size(look *l);
// A line of a sentence with a value in it, and of the value: all of them are as high as this. The text's own
// line of 21 has whole points above and below it, or some lines would be rounded to one more than others.
#define LOOK_SAYS_H 25.0f
void look_prose_above(look *l); // Before a heading: the room above it.
void look_prose_heading(look *l, const char *text);
// Begins a part of the page; spfx_ui_end closes it.
void look_prose_part(look *l, const char *id, uint64_t key);
// A line of words that wraps, to be closed with spfx_ui_end.
void look_prose_begin(look *l, const char *id, const char *label);
// One word of it. `glued` stays with what came before, as a comma does.
void look_prose_word(look *l, const char *from, size_t length, bool glued);
// Before a comma or a full stop right behind a value that is drawn as a field: with high contrast that has an
// edge, which they would touch.
void look_prose_clear(look *l);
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

void look_pages_bar(look *l);               // The line under the scene.
bool look_bar_moved(const look *l);         // Its room is another one than what stands in it was chosen for.
void look_pages_head(look *l, bool narrow); // Where it lies, the name, what it is.
void look_pages_thing(look *l);             // What the page says about its thing.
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
