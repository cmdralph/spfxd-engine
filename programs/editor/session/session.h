// The editor without its looks: the open project, the selection, playing, the viewport's camera and tools,
// problems and commands. It draws nothing, holds no text style and is tested without a window.
//
// `look/` calls this to show things and to act. Everything returned by pointer is valid until the next
// ses_update. Lists write up to max entries and return how many there are.
#ifndef SES_SESSION_H
#define SES_SESSION_H

#include <spfx/render.h>
#include <spfx/tools/command.h>
#include <spfx/tools/inspect.h>
#include <spfx/tools/project.h>
#include <spfx/tools/script.h>

typedef struct ses_session ses_session;

typedef struct ses_desc {
  const char *project;  // The project folder.
  const char *scene;    // By path or "@id". NULL: the project's start scene.
  const char *user_dir; // Where cooked files are kept. NULL: the person's own app folder.
  spfx_allocator allocator;
  // Neither puts back nor keeps unsaved changes, as for pictures that must be the same everywhere.
  bool forget_unsaved;
} ses_desc;

// Opens a project without an app, so that the app can be given its asset source. NULL, reported, on failure.
ses_session *ses_open(const ses_desc *desc);
// For spfx_app_desc.assets.
const spfx_asset_source *ses_assets(ses_session *ses);
// For spfx_app_desc.diag: errors of the running game and what its scripts print end up in ses_problems.
spfx_diag_sink ses_diag(ses_session *ses);
// Call from the app's start.
bool ses_attach(ses_session *ses, spfx_app *app);
// Call first in every frame: files changed outside, finished imports, live tuning, the state of play.
void ses_update(ses_session *ses, float dt);
// Call after the app is gone. Nothing is lost and nothing needs to be asked: unsaved changes, a drag still
// going on included, are there again at the next open, still unsaved, and the scene that was open opens.
void ses_close(ses_session *ses);

// True while something will change without input, such as an import or a running game.
bool ses_busy(const ses_session *ses);

// ---- Project and documents ----

const char *ses_project_name(const ses_session *ses);
size_t ses_files(const ses_session *ses, spfx_asset_info *out, size_t max);
bool ses_file(const ses_session *ses, spfx_id id, spfx_asset_info *out);
// A small picture of an image file, or zero if it has none (yet).
spfx_texture ses_picture(ses_session *ses, spfx_id file);

spfx_id ses_scene(const ses_session *ses);
const char *ses_scene_name(const ses_session *ses);
// Shows another scene. False while playing, or if it can't be read.
bool ses_open_scene(ses_session *ses, spfx_id scene);

bool ses_unsaved(const ses_session *ses);
bool ses_save(ses_session *ses);
// Whether the open scene has unsaved changes and a file to go back to. False while playing.
bool ses_can_revert(const ses_session *ses);
typedef enum ses_back {
  SES_BACK_NOT = 0,
  SES_BACK_FROM_WINDOW, // Another window of the project closed, and this one has its unsaved changes now.
  SES_BACK_WITH_FILE,   // They waited for a file that was away.
  SES_BACK_LATE         // They are from last time, and couldn't be read or looked after until now.
} ses_back;
// Whether unsaved changes came in since the last call while the project was open. They look as if nobody had
// made them, so the screen has to say so.
ses_back ses_came_back(ses_session *ses);

// Puts the open scene back to what its file says, as one step that can be undone; it then counts as saved.
// Other documents, such as the project's settings, keep their changes. False, with the scene as it was, if
// there is nothing to go back to or the file can't be read, which the problems then say.
bool ses_revert(ses_session *ses);

// What the step would be called: "Move Fox". NULL: nothing to undo, and always while playing. Only steps of
// the open scene are undone and redone.
const char *ses_undo_label(const ses_session *ses);
const char *ses_redo_label(const ses_session *ses);
// Whether ses_undo would do something: also while a change is still being made, which then goes back.
bool ses_can_undo(const ses_session *ses);
bool ses_undo(ses_session *ses);
bool ses_redo(ses_session *ses);

// Changes whenever anything the session says about the scene, its values, files or problems may have changed.
uint64_t ses_version(const ses_session *ses);
// Whether this one document has unsaved changes. Cheap enough to ask in every frame.
bool ses_file_unsaved(const ses_session *ses, spfx_id file);

// ---- Things in the scene ----

// `id` is the object in the scene's document. While playing, things made by the game have only an `entity`.
// What is returned has all that is known, and either is enough to ask with while playing.
typedef struct ses_item {
  spfx_id id;
  spfx_entity entity;
} ses_item;

typedef enum ses_kind { // For its icon.
  SES_KIND_EMPTY = 0,
  SES_KIND_SPRITE,
  SES_KIND_MESH,
  SES_KIND_LIGHT,
  SES_KIND_CAMERA,
  SES_KIND_ENVIRONMENT,
  SES_KIND_GROUP
} ses_kind;

typedef struct ses_row {
  ses_item item;
  const char *name; // "" if it has none.
  ses_kind kind;
  bool has_children;
  bool active;   // False: switched off, itself or through a parent.
  bool off;      // Switched off itself, not through a parent.
  bool scripted; // Has a script or an event sheet.
  int problems;
} ses_row;

// The first thing with the tag "player", or zero.
ses_item ses_player(ses_session *ses);
// The children of an item; a zero item is the scene itself.
size_t ses_children(ses_session *ses, ses_item parent, ses_row *out, size_t max);
bool ses_row_of(ses_session *ses, ses_item item, ses_row *out);
// Whether this is surroundings with nothing in them. They are everywhere, so that a place, also the one that
// they have in the file, means nothing for them.
bool ses_nowhere(const ses_session *ses, ses_item item);
// Changes only when something ses_children says changes: a name, a kind, the order or the parents, what is
// switched on, what is scripted or how many problems a thing has. A value that is edited leaves it as it is.
uint64_t ses_outline_version(const ses_session *ses);

typedef enum ses_select { SES_SELECT_ONLY = 0, SES_SELECT_ADD, SES_SELECT_TOGGLE } ses_select;

size_t ses_selection(const ses_session *ses, ses_item *out, size_t max);
bool ses_selected(const ses_session *ses, ses_item item);
void ses_select_item(ses_session *ses, ses_item item, ses_select how);
void ses_select_none(ses_session *ses);
// Another number each time something is selected or nothing is, also if that was so before. A rectangle
// counts once it is let go.
uint32_t ses_selected_times(const ses_session *ses);
// The thing under the pointer, in a list or in the viewport: both sides light it up.
void ses_set_hovered(ses_session *ses, ses_item item);
ses_item ses_hovered(const ses_session *ses);

typedef struct ses_new { // Something that can be added to the scene.
  const char *name;      // For ses_create.
  const char *label;     // "Sprite", "stone.png"
  ses_kind kind;
  spfx_id file; // The image or model it shows; zero: none.
} ses_new;

// The basic kinds first, then the project's images and models, whose name is "@id".
size_t ses_creatable(ses_session *ses, ses_new *out, size_t max);
// Adds one and selects it, in one step. `pixel` is a place in the viewport; NULL: the middle of the view.
bool ses_create(ses_session *ses, const char *name, ses_item parent, const spfx_vec2 *pixel);

// Each is one step that can be undone. Not while playing.
bool ses_rename(ses_session *ses, ses_item item, const char *name);
// It stays where it is in the world, or as close to it as a turned and unevenly scaled parent allows; below a
// parent scaled to nothing it can't, which is refused. `after` is the sibling above it: zero puts it last,
// and an item with the id SPFX_DOC_FIRST puts it first.
bool ses_move_item(ses_session *ses, ses_item item, ses_item parent, ses_item after);
// The same for several in one step, all or none. They keep the order they have in the outline, whatever the
// order in `items`, and what lies below another chosen thing goes with it. An `after` that is itself being
// moved stands for the sibling before it. Moving things to where they are is no step.
bool ses_move_items(ses_session *ses, const ses_item *items, size_t count, ses_item parent, ses_item after);
// Whether it would work, without changing anything. If not, *why (may be NULL) says it in plain words that
// stay until the next call of this or ses_move_items.
bool ses_can_move_items(ses_session *ses, const ses_item *items, size_t count, ses_item parent,
                        ses_item after, const char **why);
bool ses_delete_selection(ses_session *ses);
bool ses_duplicate_selection(ses_session *ses);
// Switches them on or off, in one step; what lies below goes off with them and keeps its own setting. Those
// that are that way already are left alone. False, without a step, if all are, and while playing.
bool ses_set_active(ses_session *ses, const ses_item *items, size_t count, bool active);

// The copy is the session's own: it stays when the original goes, after undo and saving, and in another scene
// of the project. False, with the last copy kept, if nothing is selected, and while playing.
bool ses_copy(ses_session *ses);
// Copies, then deletes, as one step.
bool ses_cut(ses_session *ses);
bool ses_can_paste(const ses_session *ses);
// One step that selects what it adds. With `pixel` the common middle of the copy lands there; without, a
// little beside the original, and every further time a little further. A thing goes below the parent it had,
// if the scene has that one, else to the top. A reference within the copy points at the new things; one to
// anything else stays if the scene has it and is cleared otherwise.
bool ses_paste(ses_session *ses, const spfx_vec2 *pixel);

// ---- Properties of the selection ----

// Those of the components that all selected things have, in the order of the one selected last.
size_t ses_properties(ses_session *ses, spfx_property *out, size_t max);
// The value in the edited scene, or in the running game while playing. `mixed`: selected things differ.
const void *ses_property_get(ses_session *ses, const spfx_property *property, bool *mixed);
// Which numbers of a vector, rectangle or colour differ, as the bits of ses_property_set_parts. SES_WHOLE for
// anything else that differs, and 0 if nothing does.
unsigned ses_property_differing(ses_session *ses, const spfx_property *property);
// The value in the edited scene, also while playing: what a tried one goes back to. An entity in it is the
// running game's. NULL if the scene has no such thing or component. Valid until the next update or change.
const void *ses_property_saved(ses_session *ses, const spfx_property *property, bool *mixed);
// What the edited scene calls the thing that element `index` of a saved reference points at, whatever the
// running game has made of it. NULL if it points at nothing. Valid until the next change of the scene.
const char *ses_property_saved_name(ses_session *ses, const spfx_property *property, size_t index);
// Whether two values of a property are the same to the last bit.
bool ses_property_same(const spfx_property *property, const void *a, const void *b);
// True if it was set by hand rather than being the default.
bool ses_property_is_set(ses_session *ses, const spfx_property *property);

typedef enum ses_edit {
  SES_EDIT_LIVE = 0, // Still dragging or typing: shows at once, joins the same step.
  SES_EDIT_DONE,
  SES_EDIT_CANCEL // Back to the value from before the first LIVE.
} ses_edit;

// Changes every selected thing that has it. While playing it changes the game at once and is listed by
// spfx_tune_list until kept or discarded.
bool ses_property_set(ses_session *ses, const spfx_property *property, const void *value, ses_edit edit);
// The same for some of the numbers of a vector, rectangle or colour, bit 0 being the first of them. Each
// thing keeps the others as they were. Anything else is changed whole.
#define SES_WHOLE (~0u)
bool ses_property_set_parts(ses_session *ses, const spfx_property *property, const void *value,
                            unsigned parts, ses_edit edit);
bool ses_property_reset(ses_session *ses, const spfx_property *property);

// Something that a property pointing at files can be set to.
typedef struct ses_choice {
  spfx_id id;       // The value for ses_property_set.
  const char *name; // "well.glb"
  bool missing;     // It is the value now, but its file, or this part of the file, is gone.
} ses_choice;

// What such a property can be set to, sorted by name, with the parts of models that suit it: shapes for a
// model, pictures for an image, materials for a material. Nothing for any other property.
//
// A shape is called "well.glb" if it is the only one in its file, or else "well.glb, bucket". A model is no
// picture and no material, so of those the part is always named, "arch.glb, stone", also if it is the only
// one, and they all come after the files, each group sorted by name. Files of the same name get as much of
// their folders as tells them apart: "old/well.glb". A missing one may have the same name as one that took
// its place.
//
// The value now is always listed; of a list of files, each one that is set. Setting nothing isn't listed:
// that is a zero ID.
//
// The parts of a model are known once it has been read. This starts reading, and until it is done the list
// lacks that model, unless it is the value now, which is then not `missing`: a shape is called by its file,
// a picture or material by the file and the part that documents name. While something is being read,
// ses_busy is true and the app draws again, so ask in every frame that shows it. A model that can't be read
// isn't listed either, unless it is the value now. ses_problems says why.
size_t ses_choices(ses_session *ses, const spfx_property *p, ses_choice *out, size_t max);

typedef struct ses_component {
  const char *name;  // In documents.
  const char *label; // For people.
  const char *doc;
} ses_component;

// What could still be added to the selection.
size_t ses_addable(ses_session *ses, ses_component *out, size_t max);
bool ses_add_component(ses_session *ses, const char *name);
bool ses_remove_component(ses_session *ses, spfx_type type);
// The script or sheet behind a component's type; zero for one of the engine's own and for an unknown type.
spfx_id ses_component_file(ses_session *ses, spfx_type type);
// Opens a script or sheet in the person's own editor, at a line (0: none). The environment variable
// SPFX_EDITOR may name one, as in `code -g {file}:{line}`; otherwise it's what the system opens text files
// with.
bool ses_open_outside(ses_session *ses, spfx_id file, int line);

// Values changed while playing: spfx_tune_list on this inspector, or SPFX_TUNED_ALL as the index.
spfx_inspector *ses_inspector(ses_session *ses);
bool ses_tune_keep(ses_session *ses, size_t index);
void ses_tune_discard(ses_session *ses, size_t index);
// On how many of the chosen things this property is among them, and where. The thing that is shown comes
// first. Writes up to max.
size_t ses_property_tuned(ses_session *ses, const spfx_property *property, size_t *out, size_t max);
typedef struct ses_tuned_state {
  // They didn't all have one value before the change, or, once the game is stopped, there isn't one that was
  // tried on all. A thing whose value wasn't changed counts with the one it has.
  bool differ;
  // Only while the game runs: what one of them has in the scene isn't what it had before the change, because
  // the game had changed it first.
  bool saved_is_another;
} ses_tuned_state;
ses_tuned_state ses_property_tuned_state(ses_session *ses, const spfx_property *property);
// Keeps or discards it for everything chosen. Keeping is one step; false if none of them could be kept.
bool ses_property_keep(ses_session *ses, const spfx_property *property);
void ses_property_discard(ses_session *ses, const spfx_property *property);
// Discards it and puts back what ses_property_saved says, for each its own. What the game made has nothing
// saved and gets back what it had before the change.
void ses_property_restore(ses_session *ses, const spfx_property *property);

// ---- Playing ----

typedef enum ses_play { SES_EDITING = 0, SES_STARTING, SES_PLAYING, SES_PAUSED } ses_play;

ses_play ses_play_state(const ses_session *ses);
// Plays a copy of the scene as it is now, unsaved changes included. False, with the reason among the
// problems, if it can't start.
bool ses_play_start(ses_session *ses);
// Back to editing, with the same things selected. Tuned values stay listed until kept or discarded, or until
// the same property is changed in the scene, which then counts.
void ses_play_stop(ses_session *ses);
void ses_play_pause(ses_session *ses, bool paused);
void ses_play_step(ses_session *ses);
// Seconds of game time since this play began: it stands still while paused and a step adds one tick. 0 while
// editing and while the game is still starting.
double ses_play_time(const ses_session *ses);
// The time of day when the last play began, in minutes since midnight where the person is. -1: nothing was
// played yet.
int ses_played_at(const ses_session *ses);

// ---- The viewport ----

// How the viewport feels under the hand. Change any of it at any time: it acts at once. Sizes and distances
// are in screen points. Values outside their range are brought into it.
typedef struct ses_feel {
  float drag_start;    // pt, 0 to 32: how far a press has to move before it drags.
  float pick_slop;     // pt, 0 to 32: how far beside a thing still hits it, if nothing else is there.
  float marker_size;   // pt, 0 to 128: the area that stands for a light, a camera or an empty thing.
  float axis_length;   // pt, 0 to 512: handles of the move tool.
  float axis_reach;    // pt, 0 to 64: how far beside a handle still grabs it.
  float zoom_min;      // 0.001 to 1: in 2D.
  float zoom_max;      // 1 to 1024
  float distance_min;  // m, 0.001 to 1: from the camera to what it turns around, in 3D.
  float distance_max;  // m, 1 to 100000
  float wheel_zoom;    // doublings per pt, 0 to 0.1: zooming by scrolling.
  float pinch_zoom;    // 0 to 8: 1 follows the fingers.
  float zoom_settle;   // s, 0 to 1: half of what is left of a zoom is done in this time.
  float orbit_speed;   // deg per pt, 0 to 4
  float ground_pitch;  // deg, 0 to 90: looking down by more than this, things are dragged along the ground.
  float field_of_view; // deg, 10 to 120: of the 3D camera.
  float frame_margin;  // pt, 0 to 512: kept free around what ses_view_frame shows.
  float frame_zoom;    // 0.01 to 64: ses_view_frame doesn't zoom in further than this in 2D.
  float frame_least;   // pt, 0 to 512: things that would be smaller together are shown one kind at a time.
  bool box_live;       // Things are selected while the rectangle is drawn, not only at its end.
  bool empty_pans;     // Dragging empty space pans, and draws a rectangle only with shift.
} ses_feel;

ses_feel *ses_view_feel(ses_session *ses);

typedef enum ses_view_mode { SES_VIEW_2D = 0, SES_VIEW_3D } ses_view_mode;

// Where the scene is drawn, in window pixels. Call every frame before ses_view_draw.
void ses_view_set_rect(ses_session *ses, spfx_rect rect);
// Queues the scene for drawing: the edited one through the editor's camera, or the running game.
void ses_view_draw(ses_session *ses);
// Where the scene's X, Y and Z point in the 3D view that is edited, each of length 1: x to the right on the
// screen, y up on it, z towards the eye. False in 2D, while playing and without a scene.
bool ses_view_compass(const ses_session *ses, spfx_vec3 out[3]);
ses_view_mode ses_view_get_mode(const ses_session *ses);
// Between flat and depth. What is in the middle of the view stays there, as large as it was.
void ses_view_set_mode(ses_session *ses, ses_view_mode mode);
// 1: one image pixel is one screen point.
float ses_view_zoom(const ses_session *ses);
void ses_view_set_zoom(ses_session *ses, float zoom);
// Brings the selection, or everything if nothing is selected, into a part of the window that no panel covers.
// Without `zoom` it only moves, and only if it isn't inside already. With depth it also steps back if it
// would stand in the selection otherwise. Models and pictures in layers lie apart then: both are shown, or
// from far aside and from behind the larger kind. `seconds` 0: at once.
void ses_view_frame(ses_session *ses, spfx_rect free, bool zoom, float seconds);
// Shows what the scene's own active camera sees in a window of the project's size, all of it inside `free`. A
// scene opens like this. Without such a camera, everything is shown.
void ses_view_frame_camera(ses_session *ses, spfx_rect free, float seconds);
typedef struct ses_pose { // Where the editor's own camera is.
  spfx_vec2 center;       // 2D
  float zoom;             // 2D
  spfx_vec3 focus;        // 3D: what it turns around
  float yaw, pitch;       // 3D, degrees
  float distance;         // 3D
} ses_pose;

// Of a movement that isn't over: where it ends. Nothing but the camera changes it, so two that are the same
// to the last bit show that nobody has moved the view.
ses_pose ses_view_pose(const ses_session *ses);
void ses_view_set_pose(ses_session *ses, ses_pose pose);          // At once. Not while playing.
void ses_view_go(ses_session *ses, ses_pose pose, float seconds); // The same, but it takes a while.
ses_pose ses_view_pose_now(const ses_session *ses);               // On the way there.
typedef struct ses_measure { // In window pixels, also of what lies outside the view.
  spfx_rect bounds;
  float area;   // Of what is seen of it, each picture and model by itself. That is far less than the bounds
                // if one reaches behind the camera.
  float inside; // How much of that lies in the part of the view asked about.
  bool behind;  // Some of it is behind the camera, and in none of the numbers above.
} ses_measure;

// Where all of a thing would be if the editor's camera stood at `pose` and the view at `view`, and how much
// of it `part` would show. NULL: all of the selection. False while playing, and if there is no such thing, or
// only what is everywhere or behind the camera.
bool ses_view_measure(ses_session *ses, const ses_item *item, const ses_pose *pose, spfx_rect view,
                      spfx_rect part, ses_measure *out);
// How many things that has measured so far: what a search for a view costs.
uint64_t ses_view_measured(const ses_session *ses);
// Where a thing, or the selection, is in the scene, wherever the camera is: what is to be seen of it, or a
// light or camera by its middle. Zeroed if there is no such thing.
typedef struct ses_place {
  uint32_t parts; // Pictures and models.
  spfx_vec3 min, max, middle;
  spfx_vec3 half[3]; // The mean of their sides, so that turning them counts.
} ses_place;

ses_place ses_place_of(ses_session *ses, const ses_item *item);
// False if it was moved, turned or got another size: by a tenth of a millimetre at its ends, or as the mean
// of all its parts. The last digits change with the group that something is in, and tell nothing.
bool ses_same_place(const ses_place *a, const ses_place *b);
// The pose that shows a thing, or the selection, this many pixels further right and down, neither turned nor
// zoomed. The same pose if there is no such thing.
ses_pose ses_view_shifted(ses_session *ses, const ses_item *item, ses_pose pose, spfx_vec2 pixels);
// Where ses_view_frame would bring the camera from `pose`, for a thing or the selection. The same pose if
// there is no such thing.
ses_pose ses_view_framed(ses_session *ses, const ses_item *item, ses_pose pose, spfx_rect free, bool zoom);
// Like ses_view_set_mode, but it is a thing, or the selection, that stays where it is and as large as it is:
// a metre of it, where it stands, is as many pixels as before.
void ses_view_turn(ses_session *ses, ses_view_mode mode, const ses_item *item);
// Lines at every unit behind the scene, or on the ground in 3D, further apart when zoomed out.
void ses_view_set_grid(ses_session *ses, bool on, spfx_color color);
float ses_view_snap(const ses_session *ses); // World units; 0: off.
void ses_view_set_snap(ses_session *ses, float snap);

typedef enum ses_grab { // What is under the pointer or held, for its cursor.
  SES_GRAB_NONE = 0,
  SES_GRAB_ITEM,
  SES_GRAB_ITEM_MOVE,
  SES_GRAB_AXIS_X, // The handles of the move tool.
  SES_GRAB_AXIS_Y,
  SES_GRAB_AXIS_Z,
  SES_GRAB_BOX, // A selection rectangle.
  SES_GRAB_PAN,
  SES_GRAB_ORBIT
} ses_grab;

typedef struct ses_pointer {
  spfx_vec2 position; // Window pixels.
  int button;         // As in spfx/input.h.
  bool shift, command, alt, space;
  int clicks;
} ses_pointer;

// Pointer work inside the viewport: selecting, dragging, boxes, panning and orbiting. A drag is one step.
// Shift adds to the selection and `command` toggles; during a drag, shift keeps to one axis and `command`
// turns snapping around. The middle button and space pan; the right button pans in 2D and orbits in 3D, as
// alt does. A button pressed and let go without moving neither pans nor orbits. What covers the whole
// viewport counts as empty space unless it's selected: a click selects it, a drag doesn't move it. While
// playing, things can be selected but not dragged, and the camera is the game's.
void ses_view_press(ses_session *ses, const ses_pointer *pointer);
ses_grab ses_view_move(ses_session *ses, const ses_pointer *pointer);
void ses_view_release(ses_session *ses, const ses_pointer *pointer);
// Gives up a drag: everything goes back. False if nothing was held.
bool ses_view_cancel(ses_session *ses);
// Ends a drag where it is, as if the button had been let go. Nothing if none was held.
void ses_view_let_go(ses_session *ses);
// Scroll wheel or trackpad, in points; `pinch` is the change of size, 0 if none: 0.1 is a tenth larger. In
// 2D, scrolling pans, sideways with shift, and zooms with `command`. In 3D it moves closer, and pans with
// shift.
void ses_view_scroll(ses_session *ses, const ses_pointer *pointer, spfx_vec2 delta, float pinch);
// Arrow keys: moves the selection by one snap step (or one pixel's worth when snapping is off).
void ses_view_nudge(ses_session *ses, int x, int y, bool ten);

#define SES_OUTLINE_POINTS 16

typedef struct ses_outline_point {
  spfx_vec2 at; // In window pixels.
  bool cut;     // The side from here to the next point is no side of the thing: it is cut off there, by the
                // edge of the view or because the rest reaches behind the eye.
} ses_outline_point;

typedef struct ses_outline_shape {
  ses_item item;
  // The line around it as it appears, in order. The last point is joined to the first. In a 3D view it runs
  // around the thing's own turned box, as far as that is in the view: 3 to 10 or so points, 2 if it is seen
  // exactly from its edge, and 0 for a sprite out of sight. That of a group runs around all of its parts. A
  // mark and everything in a 2D view has 4.
  ses_outline_point point[SES_OUTLINE_POINTS];
  size_t point_count;
  spfx_vec2 corner[4]; // Its bounds in window pixels, in order around the shape.
  spfx_rect bounds;
  bool selected, hovered;
  bool off; // Switched off, itself or through a parent. The outline has the size it would have when on.
} ses_outline_shape;

// Outlines to draw over the scene for selected and hovered things.
// In a 3D view, a model is outlined by the part of it that is in the view, and one out of sight has no
// outline.
size_t ses_view_shapes(ses_session *ses, ses_outline_shape *out, size_t max);
// The same for one thing, selected or not, for a sign beside it. False while the game runs or starts, and for
// a thing that has no outline or is out of sight.
bool ses_view_shape(ses_session *ses, ses_item item, ses_outline_shape *out);

// What ses_create with these arguments would add, as it would be outlined where it would stand, snapping
// included. All corners of something without a size (a light, a camera, an empty thing, or a picture or model
// that is still being read) are its place. It changes nothing, so it can be asked in every frame. False if
// it can't be added. A thing that would be out of sight has no points.
bool ses_new_shape(ses_session *ses, const char *name, ses_item parent, const spfx_vec2 *pixel,
                   ses_outline_shape *out);

typedef struct ses_thing_shape {
  ses_item item;
  spfx_rect bounds; // In window pixels. It may reach beyond the view.
} ses_thing_shape;

// Every sprite and model that is at least partly in the view, backdrops included, in the order of the scene.
// Writes at most `max` and returns how many there are. While the game runs there are none.
size_t ses_view_things(ses_session *ses, ses_thing_shape *out, size_t max);

typedef struct ses_marker {
  ses_item item;
  ses_kind kind;
  spfx_vec2 pixel;  // Its place, in window pixels.
  bool active;      // False: switched off, itself or through a parent.
  bool seen_inside; // A light with a picture in it, such as a lantern with a flame. An icon would hide that,
                    // so draw it only to point the light out: a click there takes what is seen.
  bool missing;     // A model whose file is gone or damaged, so there is nothing else to see where it stands.
  bool off;         // The thing itself is switched off.
} ses_marker;

// Where to draw the icons of lights, cameras, empty things and lost models, which show nothing themselves. A
// click on one selects it. Groups have none, nor have the surroundings, which are everywhere. While the game
// runs there are none. A sprite, model or group that is switched off itself has one too, in the middle of
// the outline ses_view_shapes gives for it, and is selected only through that. What is off only through a
// parent has none.
size_t ses_view_markers(ses_session *ses, ses_marker *out, size_t max);
// The selection rectangle being drawn. False: none.
bool ses_view_box(const ses_session *ses, spfx_rect *out);
// The handles of the move tool: whether they can be grabbed, and where they start and end, in window pixels.
// In 2D the third one has no length. False if they are off or nothing movable is selected.
void ses_view_show_axes(ses_session *ses, bool on);
bool ses_view_axes(ses_session *ses, spfx_vec2 *origin, spfx_vec2 ends[3]);
bool ses_view_to_pixel(ses_session *ses, spfx_vec3 point, spfx_vec2 *out);

// Where the selected thing went during its last 4 seconds of play, in window pixels, oldest first. Run 0 is
// this or the last play and 1 the one before, so an old jump can be compared with a new one. They stay after
// Stop.
size_t ses_view_trail(ses_session *ses, int run, spfx_vec2 *out, size_t max);

// ---- Problems, and what scripts print ----

typedef struct ses_problem {
  uint64_t key;           // The same for as long as it's the same problem.
  spfx_severity severity; // SPFX_NOTE: something a script printed, or that is only good to know.
  bool printed;           // The first of these.
  bool earlier;           // Printed by the play before the last one.
  double time;            // Seconds into its play, of the last time it happened; 0 while editing.
  const char *what;       // A sentence or two that make sense alone, naming the thing and the field.
  const char *where;      // "guard.luau, line 12", "Level 1, Door"
  const char *hint;       // What to do. NULL: nothing known.
  const char *fix;        // What ses_fix_problem would do: "Use gate_creak.wav". NULL: it can't. Only for
                          // the open scene, where undo takes it back.
  bool goes;              // ses_go_to_problem leads somewhere.
  int count;              // How often it happened.
  ses_item item;          // Zero: none.
  spfx_id file;
  int line;
} ses_problem;

// In the order they first happened. One that happens again, or is printed again, keeps its place and counts
// up.
size_t ses_problems(const ses_session *ses, ses_problem *out, size_t max);
// In one step that can be undone.
bool ses_fix_problem(ses_session *ses, size_t index);
// Takes away what scripts printed, in every play, and the other notes but those that stay true: that this
// computer draws slowly, or lacks a font. False if there was nothing.
bool ses_clear_notes(ses_session *ses);
// Whether it would take something away.
bool ses_can_clear_notes(const ses_session *ses);
// Selects the thing it is about, in another scene after opening that one, and opens a script at its line in
// the person's own editor. A sheet is shown by `look`, at the row given by `line`. False if there is nowhere
// to go.
bool ses_go_to_problem(ses_session *ses, size_t index);

// ---- Commands ----

spfx_commands *ses_commands(ses_session *ses);
// With the selection and the open scene filled in. Result lines go to `print` (may be NULL).
bool ses_run(ses_session *ses, const char *line, void (*print)(void *user, const char *line), void *user);

// ---- Event sheets ----

typedef enum ses_sheet_part { SES_SHEET_ROW = 0, SES_SHEET_CONDITION, SES_SHEET_ACTION } ses_sheet_part;

typedef struct ses_sheet_line {
  spfx_at at;
  ses_sheet_part part;
  int row;              // Counted from 1.
  const char *sentence; // "When Fox touches Coin"
  int problems;
} ses_sheet_line;

// A sheet as sentences, top to bottom.
size_t ses_sheet(ses_session *ses, spfx_id sheet, ses_sheet_line *out, size_t max);

#endif
