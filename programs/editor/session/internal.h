// What the files of the session share. Only the session and its tests include this.
//
// Two worlds are never mixed up: `edit` follows the documents through spfx_project_link and never ticks, and
// the app's own world is the running game. ses_world() is the one the person is looking at.
#ifndef SES_INTERNAL_H
#define SES_INTERNAL_H

#include "session.h"

#include <math.h>
#include <spfx/math.h>
#include <spfx/sprite.h>
#include <stdio.h>
#include <string.h>

// ---- Memory (memory.c). Running out ends the program with a message, as everywhere in the engine. ----

#define SES_LIST(T)                                                                                          \
  struct {                                                                                                   \
    T *items;                                                                                                \
    size_t count, capacity;                                                                                  \
  }

void *ses_resize(spfx_allocator a, void *items, size_t *capacity, size_t needed, size_t item_size);
void ses_release(spfx_allocator a, void *items, size_t bytes);
void *ses_make(spfx_allocator a, size_t size); // Cleared. Released with the same size.

#define SES_ROOM(a, list, needed)                                                                            \
  ((list)->items = ses_resize((a), (list)->items, &(list)->capacity, (needed), sizeof(*(list)->items)))
#define SES_PUSH(a, list, ...)                                                                               \
  (SES_ROOM((a), (list), (list)->count + 1), (void)((list)->items[(list)->count++] = (__VA_ARGS__)))
#define SES_FREE(a, list)                                                                                    \
  (ses_release((a), (list)->items, (list)->capacity * sizeof(*(list)->items)), (list)->items = NULL,         \
   (list)->count = (list)->capacity = 0)

// Text and lists that stay valid until the next ses_update.
typedef struct ses_block {
  struct ses_block *next;
  size_t size, used;
} ses_block;
typedef struct ses_arena {
  spfx_allocator a;
  ses_block *first, *now;
} ses_arena;

void *ses_arena_alloc(ses_arena *arena, size_t size); // Cleared, aligned to 16 bytes.
void ses_arena_reset(ses_arena *arena);
void ses_arena_free(ses_arena *arena);
char *ses_text(ses_arena *arena, const char *format, ...) SPFX_PRINTF(2, 3);
char *ses_dup(spfx_allocator a, const char *text); // NULL stays NULL.
void ses_copy_free(spfx_allocator a, char *text);

// ---- Pictures and models, as far as picking needs them (assets.c) ----

typedef enum ses_size_kind { SES_SIZE_NONE = 0, SES_SIZE_IMAGE, SES_SIZE_MESH } ses_size_kind;

typedef struct ses_size {
  spfx_id id;
  ses_size_kind kind; // NONE: not known, or no such thing.
  bool pending;
  bool answered;  // The file has been read, or can't be.
  uint64_t asked; // The update in which it was last asked for.
  uint32_t width, height;
  spfx_vec3 min, max;
} ses_size;

// ---- The camera of the viewport (camera.c, lens.c) ----

typedef struct ses_lens { // How places in the world and pixels of the window belong together.
  spfx_vec3 position, right, up, forward;
  bool flat;
  float height, field_of_view; // Of the flat and of the other kind.
  spfx_rect rect;
} ses_lens;

bool ses_lens_to_pixel(const ses_lens *lens, spfx_vec3 point, spfx_vec2 *out);
void ses_lens_ray(const ses_lens *lens, spfx_vec2 pixel, spfx_vec3 *origin, spfx_vec3 *direction);
// Where the ray under a pixel meets a plane. False if it doesn't.
bool ses_lens_on_plane(const ses_lens *lens, spfx_vec2 pixel, spfx_vec3 point, spfx_vec3 normal,
                       spfx_vec3 *out);
typedef struct ses_spot { // A corner of what is left of a shape, in pixels.
  spfx_vec2 at;
  unsigned edges; // Where it was cut off, as bits: at the eye, and at each edge of the view.
} ses_spot;
#define SES_MOST_SPOTS 32 // More than four corners can become in five cuts, even if the numbers are nonsense.

// What is left of a flat convex shape of three or four corners, in order around it. What lies behind the eye
// is cut off, and with `in_view` everything outside the view as well. Returns how many corners are left, or
// 0.
int ses_lens_cut(const ses_lens *lens, const spfx_vec3 *corners, int count, bool in_view,
                 ses_spot out[SES_MOST_SPOTS]);
// The area within an outline without dents, or of the part of it that lies in a rectangle.
float ses_area(const ses_outline_shape *shape, const spfx_rect *within);
// Pixels that one unit at a place takes up.
float ses_lens_scale(const ses_lens *lens, spfx_vec3 at);
// The lens of the 2D layers, which look down -Z whatever the camera does.
ses_lens ses_lens_of_layers(const ses_lens *lens);
// The switched-on camera a game is seen through: the highest priority, and the first in the scene among
// equals. `but` is passed over. Zero if there is none.
spfx_entity ses_game_camera(spfx_world *world, spfx_entity but);
bool ses_lens_of_camera(spfx_world *world, spfx_entity camera, spfx_rect rect, ses_lens *out);

typedef struct ses_view {
  spfx_rect rect;
  float scale; // Pixels per point.
  ses_view_mode mode;
  ses_pose pose;
  ses_feel feel;
  bool shown;         // The first frame of a scene has been chosen.
  bool looked;        // It has been framed once, though maybe not yet for the last time.
  bool seeking;       // The scene was opened for what is selected in it, which that frame must hold.
  spfx_entity camera; // In the edit world.

  // A zoom that glides: what is left of it, as the logarithm of the factor.
  float zoom_left;
  spfx_vec2 zoom_at;
  // A move that takes a while.
  bool moving;
  float move_time, move_seconds;
  ses_pose from, to;

  bool grid;
  spfx_color grid_color;
  float snap, last_snap; // The last one that wasn't 0.
  bool axes;
  spfx_vec3 pivot; // What orbiting turns around.
  uint64_t measured;
} ses_view;

ses_lens ses_lens_now(ses_session *ses);  // What the viewport shows the world through at the moment.
ses_lens ses_lens_edit(ses_session *ses); // The editor's own camera.
void ses_camera_reset(ses_session *ses);  // For a scene that has just been opened.
void ses_camera_update(ses_session *ses, float dt);
void ses_camera_stop(ses_session *ses); // Ends gliding and moving.
void ses_camera_pan(ses_session *ses, spfx_vec2 pixels);
void ses_camera_orbit_begin(ses_session *ses); // Chooses what to turn around.
void ses_camera_orbit(ses_session *ses, spfx_vec2 pixels);
void ses_feel_check(ses_feel *feel);
ses_lens ses_lens_at(const ses_session *ses, const ses_pose *pose); // In the view, for the mode it has now,
ses_lens ses_lens_in(const ses_session *ses, const ses_pose *pose, spfx_rect rect); // or in another place.
float ses_pixels_per_unit(const ses_session *ses, float zoom);                      // Of a flat view.
float ses_tan_half(const ses_session *ses); // Of the angle of a view with depth.
spfx_rect ses_usable(spfx_rect rect);       // At least a pixel wide and high.
#define SES_STEEPEST 89.0f                  // Degrees. Straight up or down has no "right way up".

// ---- What things look like to the pointer (shape.c) ----

typedef struct ses_body { // A flat or solid box, or only a place.
  spfx_vec3 centre, half[3];
  int axes; // 2: a sprite, 3: a model, 0: only a place.
  bool layer;
  int32_t layer_number, order;
} ses_body;

bool ses_body_of(ses_session *ses, spfx_world *world, spfx_entity entity, const ses_lens *lens,
                 ses_body *out);
// The body it has when it is on, whether it is or not. The entity is alive.
void ses_body_as_on(ses_session *ses, spfx_world *world, spfx_entity entity, const ses_lens *lens,
                    ses_body *out);
// The same of what stands at `m` and shows this sprite (may be NULL) or else this model (may be zero).
void ses_body_from(ses_session *ses, const spfx_sprite *sprite, spfx_id mesh, const spfx_mat4 *m,
                   const ses_lens *lens, ses_body *out);
// What is seen at a pixel, and which point of it is (may be NULL).
spfx_entity ses_pick(ses_session *ses, spfx_vec2 pixel, spfx_vec3 *point);
// The front picture or model at a pixel of the edited scene: which point of it that is, and whether it is a
// picture in a 2D layer. False: there is none.
bool ses_front_at(ses_session *ses, spfx_vec2 pixel, spfx_vec3 *point, bool *layer);
// Whether something without looks has a mark in the view, and where. It may be switched off.
bool ses_marked(ses_session *ses, spfx_world *world, spfx_entity entity, ses_body *out);
// Whether a light is seen by a picture or model in it, which its icon would hide.
bool ses_seen_inside(ses_session *ses, spfx_world *world, spfx_entity entity);
// Whether something is a model that can't be shown: its file, or the wanted part of it, is gone or damaged.
bool ses_model_gone(ses_session *ses, const spfx_world *world, spfx_entity entity);
bool ses_body_shape(ses_session *ses, const ses_body *body, const ses_lens *lens, ses_outline_shape *out);
// ---- Lines around things (outline.c) ----

// What is left of a sprite or model before the eye, or in the view, as the corners of each of its sides.
int ses_spots_of(const ses_body *body, const ses_lens *lens, bool in_view, ses_spot out[6 * SES_MOST_SPOTS]);
// The box in pixels around them. False: nothing is seen, and what only touches the edge of the view isn't.
bool ses_spots_bounds(const ses_spot *spots, int count, spfx_rect *out);
// The line around the first ones of ses->spots, like a rubber band. Sorts and merges them.
void ses_points_around(ses_session *ses, int count, ses_outline_shape *out);

#define SES_BAND_POINTS 64

typedef struct ses_band { // The same around several things. Zeroed: around nothing.
  ses_spot at[SES_BAND_POINTS];
  int count;
} ses_band;

// Widens it by the line of one more.
void ses_band_add(ses_session *ses, const ses_outline_shape *one, spfx_rect view, ses_band *to);
// Sets only the points. If it has more than an outline can have, the line gets a little too wide.
void ses_band_shape(ses_band *band, ses_outline_shape *out);

// ---- Shapes on the screen (shape.c) ----

// Its place on the screen, with that of its children if it shows nothing itself.
bool ses_shape(ses_session *ses, spfx_entity entity, const ses_lens *lens, ses_outline_shape *out);
// Where all of it is that lies before the eye, also outside the view. False: nowhere.
bool ses_measure_one(ses_session *ses, spfx_entity entity, const ses_lens *lens, spfx_rect part,
                     ses_measure *out);
typedef struct ses_extent {
  bool any;
  spfx_vec3 min, max;
} ses_extent;

typedef struct ses_box { // Around several bodies.
  bool any;
  bool layers; // Only 2D layers are in it, which are seen through a lens of their own.
  spfx_vec3 min, max;
  ses_extent bodies, flats; // Around what stands in the world itself, and around the 2D layers.
} ses_box;

// Widens a box to hold a body.
void ses_box_add(ses_box *box, const ses_body *body);
// Widens a box to hold an entity of the edited world (zero: the whole scene) and everything below it.
void ses_bounds(ses_session *ses, spfx_entity entity, const ses_lens *lens, ses_box *box);

// ---- Changes that are not finished ----

typedef struct ses_start { // What a value was before the first change of an unfinished one.
  ses_item item;
  size_t offset; // Into ses_live.bytes.
} ses_start;

typedef struct ses_live { // A property being dragged or typed.
  bool on, playing;
  char key[160];
  spfx_type type;
  SES_LIST(ses_start) items;
  SES_LIST(unsigned char) bytes;
} ses_live;

typedef struct ses_dragged {
  spfx_id object;
  spfx_vec3 local;    // Its position when the drag began.
  spfx_mat4 to_local; // From the world into its parent.
  float size;         // The longest side of the parent's unit, in the world.
} ses_dragged;

typedef enum ses_hold {
  SES_HOLD_NONE = 0,
  SES_HOLD_PRESS,
  SES_HOLD_MOVE,
  SES_HOLD_BOX,
  SES_HOLD_LOOK
} ses_hold;

typedef struct ses_held { // What the pointer holds in the viewport.
  ses_hold hold;
  ses_grab grab;
  int button;
  spfx_vec2 start, last;
  bool far; // It has moved far enough to be a drag.
  // The right button is down and hasn't moved yet: until it does, the view stays as it is.
  bool still;
  bool add, toggle;
  bool empty;       // Nothing to drag was pressed. `item` may still be a backdrop, which a click selects.
  ses_item item;    // The one pressed.
  bool on_click;    // It was selected already, so only a click without a drag changes the selection.
  spfx_vec3 anchor; // The place in the world that was grabbed.
  spfx_vec2 off;    // How far from a mark's middle it was taken, in pixels.
  spfx_vec3 normal; // Of the plane it is dragged on.
  spfx_vec3 origin; // Where the thing that was grabbed stood.
  bool layer;       // It is seen the way 2D layers are.
  float along;      // Where on a handle it was grabbed.
  SES_LIST(ses_dragged) things;
  SES_LIST(ses_item) before; // The selection when a rectangle was begun.
} ses_held;

// ---- Playing (play.c) ----

#define SES_TRAIL_SECONDS 4.0
#define SES_TRAIL_POINTS  512  // More than 4 seconds at 120 a second.
#define SES_TRAIL_THINGS  1024 // That are followed at once.

typedef struct ses_trail {
  ses_item item;
  spfx_entity seen; // Another one: the scene began again, so the trail does too.
  spfx_vec3 still;  // Where it stood before it first moved.
  uint32_t first, count;
  struct ses_trail_point {
    double time;
    spfx_vec3 at;
  } *points; // NULL until it moves.
} ses_trail;
typedef SES_LIST(ses_trail) ses_trails; // Sorted by what they follow: the lasting ID, else the entity.

typedef struct ses_game {
  ses_play state;
  bool wanted; // Load the scene once the last game is gone.
  double started, sampled;
  int minute; // Of the day, when it was started. -1: never.
  ses_trails runs[2];
} ses_game;

void ses_play_update(ses_session *ses);
// Ends a change of a value once the game has removed one of the things it is for.
void ses_live_update(ses_session *ses);
void ses_trails_free(ses_session *ses, ses_trails *trails);

// ---- Problems (problems.c) ----

typedef enum ses_origin { SES_FROM_PROJECT = 0, SES_FROM_GAME } ses_origin;

typedef struct ses_known { // A problem as it is kept.
  uint64_t key;
  ses_origin origin;
  spfx_severity severity;
  bool earlier;
  double time;
  char *code, *what, *hint, *path;
  // A problem is about one file, one thing in it (object) and one field of that, which it goes and is fixed
  // with.
  char *field; // The field's key, or "script.<slot>". NULL: the thing as a whole.
  int count, line;
  ses_item item; // Of a game's problem, and `scene` is the one that was played.
  spfx_id scene;
  spfx_id file, object;
  spfx_id part;  // What the engine wanted of the file, if it isn't the file itself.
  uint64_t seen; // How often the project's events had been taken in when it was last said.
  // A missing file may have a likely replacement.
  bool fix_known;
  char *fix, *fix_key; // NULL: none.
  spfx_id fix_asset;
  char *fix_name; // The right name of a misspelt field, instead of an asset.
} ses_known;

void ses_problem_add(ses_session *ses, ses_origin origin, const spfx_diag *diag);
// What the engine says of a component and its fields. NULL for scripts and what it doesn't know. (wording.c)
const struct spfx_item_meta *ses_meta_of(const char *type);
typedef struct ses_wording {
  const char *what, *hint; // Valid as long as the problem and this frame. `hint` may be NULL.
} ses_wording;
ses_wording ses_problem_wording(ses_session *ses, const ses_known *p); // (wording.c)
// Says something of the session's own.
void ses_say(ses_session *ses, spfx_severity severity, const char *code, const char *hint, const char *format,
             ...) SPFX_PRINTF(5, 6);
// A new play begins: the last one's problems go, and what it printed stays until the next.
void ses_problems_new_play(ses_session *ses);
// Forgets what a project said about a thing that an edit changes, because it is about to be looked at again.
void ses_problems_forget(ses_session *ses, const spfx_doc_edit *edit);
// The same for a whole file that has been read again, or cooked again. What was said since the last events
// stays.
void ses_problems_forget_file(ses_session *ses, spfx_id file);
void ses_problems_forget_cooked(ses_session *ses, spfx_id file);
bool ses_problems_forget_code(ses_session *ses, const char *code); // Whether there was one.
void ses_problems_forget_save(ses_session *ses);                   // Why the last save didn't work.
// What was said about unsaved changes to a file that have since been thrown away.
void ses_problems_forget_dropped(ses_session *ses, spfx_id file);
void ses_problems_locate(ses_session *ses);  // Finds the field of what only names a line, after a check.
void ses_problems_place(ses_session *ses);   // A scene was opened: finds the things its problems are about.
void ses_problems_refresh(ses_session *ses); // Files came or went, so other ones may be the fix.
void ses_problems_free(ses_session *ses);
// A number that changes when a thing of the open scene has other problems.
uint64_t ses_problems_mark(const ses_session *ses);
void ses_choices_free(ses_session *ses);
int ses_problems_of(const ses_session *ses, ses_item item);

// ---- What documents refer to (references.c) ----

typedef enum ses_file_state {
  SES_FILE_THERE = 0,
  SES_FILE_GONE,
  SES_FILE_ANOTHER,  // Its place is taken by one with another ID.
  SES_FILE_UNUSABLE, // It is there and has a problem of its own, such as being a link.
} ses_file_state;

// `path` is where it was, or "" to go by what the project remembers.
ses_file_state ses_look_for(ses_session *ses, spfx_id file, const char *path);
// Whether the file behind an ID, or the part of the file that it means, is known to be gone, or to be there.
// Neither until somebody has read the file.
bool ses_asset_gone(ses_session *ses, spfx_id id);
bool ses_asset_there(ses_session *ses, spfx_id id);
// One of the references in the text of a field that name a file, and the path beside it, which may be "".
// False if there are no more than `index`.
bool ses_named_file(ses_session *ses, spfx_at at, const char *key, size_t index, spfx_ref *ref,
                    const char **path);
// The parts of a file. NULL and 0 if they aren't known (yet).
const spfx_asset_part *ses_parts_of(ses_session *ses, spfx_id file, size_t *count);
const char *ses_part_name(const char *part); // "Helmet" of "mesh/Helmet".
// Looks for references that lead nowhere: in all files, or only for parts of files in the open scene.
void ses_check_references(ses_session *ses);
void ses_check_parts(ses_session *ses);

// ---- What was copied (clipboard.c) ----

typedef struct ses_clip_field {
  char *key, *value;
} ses_clip_field;

typedef struct ses_clip_object { // One object of a copy. Every parent comes before what is below it.
  size_t parent;                 // Index into the copy, or SIZE_MAX for one that was chosen.
  spfx_id from;                  // The object it was copied from.
  char *kind;
  SES_LIST(ses_clip_field) fields;
  // Of the chosen ones only:
  spfx_id under;      // The parent it had.
  spfx_mat4 world;    // Where it stood.
  spfx_transform own; // What the fields say of that.
  char *name;         // NULL: it has none.
} ses_clip_object;

typedef struct ses_clip {
  SES_LIST(ses_clip_object) objects;
  spfx_vec3 middle; // Of everything chosen, in the world.
  spfx_id scene;    // It was copied from.
  unsigned pasted;  // Times it was pasted without a place.
} ses_clip;

void ses_clip_free(ses_session *ses, ses_clip *clip);

// ---- The session ----

typedef struct ses_found { // Where the selected thing at the same place in the selection was found last.
  uint64_t scene, object, stable;
  spfx_entity entity;
} ses_found;

typedef struct ses_found_list {
  SES_LIST(ses_found) all;
} ses_found_list;

typedef struct ses_named { // An entity's lasting ID and the object it comes from.
  uint64_t stable, object;
} ses_named;

typedef struct ses_kept_list { // What ses_choices once named and sorted, in one block, the names behind.
  uint64_t of;                 // A hash of everything it was made of.
  ses_choice *items;           // NULL: none. Each `name` points into the block.
  size_t count, bytes;
  uint64_t used; // The update in which it was last asked for.
} ses_kept_list;

typedef struct ses_kept_lists {
  SES_LIST(ses_kept_list) lists; // Those in use, and older ones until their place is needed.
  size_t made;                   // How often one has been made.
} ses_kept_lists;

struct ses_session {
  spfx_allocator allocator;
  ses_arena *frame; // Emptied by every update.
  uint64_t updates;
  spfx_app *app;

  spfx_project *project;
  spfx_store *store;
  uint32_t listener;
  const spfx_asset_source *source; // The project's.
  spfx_asset_source watched;       // Handed to the app: the same, but the session hears of changes too.
  spfx_script_env *env;            // The project's, which knows every script and sheet.
  spfx_registry *registry;
  spfx_inspector *inspector;
  spfx_inspector
      *saved_inspector; // For the edited scene during a game: a list is lost when the next is made.
  struct {
    spfx_entity entity;
    uint64_t made; // The update it is of.
    spfx_property *items;
    size_t count;
  } saved;
  spfx_commands *commands;
  char *name, *root;
  uint64_t events;      // How often they have been taken in.
  bool unchecked;       // References may lead nowhere since the last look.
  bool parts_unchecked; // The same for those to parts of files.
  bool unsaved, unsaved_known;

  spfx_id scene;
  char *scene_name;
  spfx_world *edit;
  // Of the open scene, sorted by lasting ID and by object. Working one out takes longer than looking it up.
  SES_LIST(ses_named) names, objects;
  bool names_known;
  // What the outline showed last, to tell whether it shows something else now.
  uint64_t version, outline, tree_mark, problem_mark;
  bool tree_stale, problems_stale;
  bool scripts_unasked; // The scene may name scripts that haven't been asked for.
  // What an undo or redo brought back, to select it.
  bool gathering;
  SES_LIST(spfx_id) returned;

  SES_LIST(ses_item) selection;
  uint32_t selected_times;
  ses_found_list *found; // Asked for many times in an update (ses_chosen).
  ses_item hovered;

  float pixels_per_unit;
  float window_shape;       // Width over height of the window the project asks for.
  SES_LIST(ses_size) sizes; // Sorted by ID.
  bool waiting;             // For some of them.
  uint64_t reading;         // The update after the one in which ses_choices last found a file unread.

  ses_live live;
  ses_clip clip;
  bool forget; // Unsaved changes go when it closes.
  bool keeps;  // They are kept here, and not in another window.
  ses_back back;
  char *why; // What the last ses_can_move_items said.
  ses_held held;
  ses_view view;
  // For working out one outline. Not on the stack, because groups are gone through to any depth.
  ses_spot spots[6 * SES_MOST_SPOTS], band[12 * SES_MOST_SPOTS + 1];
  ses_game game;
  SES_LIST(ses_known) problems;
  ses_kept_lists choices;
};

// Finishes a change that is still being dragged or typed. Everything that changes documents, scenes or the
// state of play calls this first, so that one step never swallows another.
void ses_settle(ses_session *ses);
bool ses_can_edit(ses_session *ses); // Settles. False while playing.
bool ses_finish(ses_session *ses);   // Commits the open step.
// Something the session says is different. `rows` or `problems`: maybe also what the outline shows, which is
// then looked at when it is next asked for.
void ses_changed(ses_session *ses, bool rows, bool problems);
// The values that differ between two local transforms, written into an object of the scene.
void ses_write_local(ses_session *ses, spfx_id object, const spfx_transform *before, const spfx_mat4 *local);
bool ses_flattened(const ses_session *ses, spfx_entity parent); // Scaled to nothing.
// Where something new goes: under a pixel, or in the middle of the view. Snapped.
spfx_vec3 ses_new_place(ses_session *ses, const spfx_vec2 *pixel);
void ses_finish_drag(
    ses_session *ses);                 // The same for one that moves things, or gives it up if nothing moved.
void ses_finish_box(ses_session *ses); // Selects what the rectangle holds, as when it is let go.

spfx_world *ses_world(const ses_session *ses); // The edited one, or the running game while playing.
// The game's, from the moment its scene is placed: before ses_running, which waits for the next update.
const spfx_world *ses_game_world(const ses_session *ses);
bool ses_playing(const ses_session *ses); // Not SES_EDITING.
bool ses_running(const ses_session *ses); // The game is there, so ses_world() is its world.
spfx_at ses_at(const ses_session *ses, spfx_id object);
spfx_id ses_stable(const ses_session *ses, spfx_id object); // The lasting ID of its entity.

spfx_entity ses_entity(const ses_session *ses, ses_item item); // In ses_world(), or zero.
ses_item ses_item_of(ses_session *ses, spfx_entity entity);
ses_item ses_item_in(ses_session *ses, const spfx_world *world, spfx_entity entity);
bool ses_same(ses_item a, ses_item b);
bool ses_above(const spfx_world *world, spfx_entity above, spfx_entity entity);
// "Fox", or what kind of thing it is if it has no name. "3 things" for several.
const char *ses_call_it(ses_session *ses, ses_item item);
const char *ses_call_all(ses_session *ses, const ses_item *items, size_t count);
// The same of an object in the edited scene, also while a game runs. NULL if it isn't there.
const char *ses_call_edited(ses_session *ses, spfx_id object);
// The selected things that exist, in the order they were selected.
ses_item *ses_chosen(const ses_session *ses, size_t *count);
// The same without those below another selected one, in the order of the scene.
ses_item *ses_chosen_tops(const ses_session *ses, size_t *count);
// Those of the items that have no other one above them, in the order of the scene, each once.
ses_item *ses_tops(const ses_session *ses, const ses_item *items, size_t count, size_t *tops);
void ses_selection_update(ses_session *ses);
void ses_scene_close(ses_session *ses);
ses_kind ses_kind_of(const ses_session *ses, spfx_entity entity);
// Whether it is switched off itself, not only through something above it.
bool ses_off_itself(ses_session *ses, spfx_world *world, spfx_entity entity);
// Whether a component is a script, and which.
bool ses_script_of(const spfx_registry *registry, spfx_type type, spfx_id *script);
// Has the scripts and sheets of the open scene compiled, so that what is wrong with them is known before
// anybody presses Play.
void ses_scripts_ask(ses_session *ses);
const char *ses_file_stem(const ses_session *ses, const char *path); // "stone" from "art/stone.png".
// A name none of the parent's children has: "Coin 2".
const char *ses_free_name(ses_session *ses, spfx_id parent, const char *wanted);

const ses_size *ses_size_of(ses_session *ses, spfx_id asset);
void ses_assets_init(ses_session *ses);
void ses_assets_update(ses_session *ses);

const char *ses_script_type(ses_session *ses, spfx_id script); // The name of its component: "script:<ID>".
// Where a property of a thing stands in its document.
const char *ses_property_key(ses_session *ses, ses_item item, const spfx_property *p);
// Writes a property that points at files or at parts of them. False if one of them is unknown to the project
// and to the documents of what is selected, so that nothing could follow the reference.
bool ses_write_assets(ses_session *ses, spfx_at at, const char *key, const spfx_property *p,
                      const void *value);

#define SES_FARTHEST 8.0f // Times the camera's distance: further away than that nobody looks.

// The longest of the three sides of a unit of a parent, in the world.
float ses_longest_side(const spfx_mat4 *parent);
// Writes a position into a scene without digits that nobody can see. `precision` is a length in its units.
spfx_vec3 ses_tidy(spfx_vec3 v, float precision);
bool ses_set_vec3(ses_session *ses, spfx_id object, const char *key, spfx_vec3 value);

// Minutes since midnight, in the person's time zone. -1 if the system doesn't know. (outside_*.c)
int ses_minute_now(void);
// What SPFX_EDITOR says, as UTF-8, or NULL. (outside_*.c)
const char *ses_wanted_editor(ses_session *ses);
// Starts another program without a shell. argv ends with NULL. (outside_*.c)
bool ses_start_program(const char *const *argv);
bool ses_open_with_system(const char *path);
// Whether a word means only itself in quotes on the line of a batch file, which cmd.exe reads once more.
bool ses_batch_can_take(const char *word);

#endif
