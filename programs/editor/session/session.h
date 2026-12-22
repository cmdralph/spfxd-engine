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
  const char *project; // The project folder.
  const char *scene;   // By path or "@id". NULL: the project's start scene.
  spfx_allocator allocator;
} ses_desc;

// Opens a project without an app, so that the app can be given its asset source. NULL, reported, on failure.
ses_session *ses_open(const ses_desc *desc);
const spfx_asset_source *ses_assets(ses_session *ses);
// Call from the app's start.
bool ses_attach(ses_session *ses, spfx_app *app);
// Call first in every frame: files changed outside, finished imports, live tuning, the state of play.
void ses_update(ses_session *ses, float dt);
// Call after the app is gone. Unsaved changes are lost, so ask first.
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

// What the step would be called: "Move Fox". NULL: nothing to undo, and always while playing.
const char *ses_undo_label(const ses_session *ses);
const char *ses_redo_label(const ses_session *ses);
bool ses_undo(ses_session *ses);
bool ses_redo(ses_session *ses);

// ---- Things in the scene ----

// While editing, `id` names it. While playing, things made by the game have only an `entity`.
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
  const char *name;
  ses_kind kind;
  bool has_children;
  bool active;   // False: switched off, itself or through a parent.
  bool scripted; // Has a script or an event sheet.
  int problems;
} ses_row;

// The children of an item; a zero item is the scene itself.
size_t ses_children(ses_session *ses, ses_item parent, ses_row *out, size_t max);
bool ses_row_of(ses_session *ses, ses_item item, ses_row *out);
// Changes whenever what ses_children says may have changed.
uint64_t ses_outline_version(const ses_session *ses);

typedef enum ses_select { SES_SELECT_ONLY = 0, SES_SELECT_ADD, SES_SELECT_TOGGLE } ses_select;

size_t ses_selection(const ses_session *ses, ses_item *out, size_t max);
bool ses_selected(const ses_session *ses, ses_item item);
void ses_select_item(ses_session *ses, ses_item item, ses_select how);
void ses_select_none(ses_session *ses);
// The thing under the pointer, in a list or in the viewport: both sides light it up.
void ses_set_hovered(ses_session *ses, ses_item item);
ses_item ses_hovered(const ses_session *ses);

typedef struct ses_new { // Something that can be added to the scene.
  const char *name;      // For ses_create.
  const char *label;     // "Sprite", "stone.png"
  ses_kind kind;
  spfx_id file; // The image or model it shows; zero: none.
} ses_new;

// The basic kinds first, then the project's images and models.
size_t ses_creatable(ses_session *ses, ses_new *out, size_t max);
// Adds one and selects it, in one step. `pixel` is a place in the viewport; NULL: the middle of the view.
bool ses_create(ses_session *ses, const char *name, ses_item parent, const spfx_vec2 *pixel);

// Each is one step that can be undone. Not while playing.
bool ses_rename(ses_session *ses, ses_item item, const char *name);
bool ses_move_item(ses_session *ses, ses_item item, ses_item parent, ses_item after);
bool ses_delete_selection(ses_session *ses);
bool ses_duplicate_selection(ses_session *ses);

// ---- Properties of the selection ----

size_t ses_properties(ses_session *ses, spfx_property *out, size_t max);
// The value in the edited scene, or in the running game while playing. `mixed`: selected things differ.
const void *ses_property_get(ses_session *ses, const spfx_property *property, bool *mixed);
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
bool ses_property_reset(ses_session *ses, const spfx_property *property);

typedef struct ses_component {
  const char *name;  // In documents.
  const char *label; // For people.
  const char *doc;
} ses_component;

// What could still be added to the selection.
size_t ses_addable(ses_session *ses, ses_component *out, size_t max);
bool ses_add_component(ses_session *ses, const char *name);
bool ses_remove_component(ses_session *ses, spfx_type type);
// Opens the script or sheet of a component in the person's own editor, at a line (0: none).
bool ses_open_outside(ses_session *ses, spfx_id file, int line);

// Values changed while playing: spfx_tune_list on this inspector, or SPFX_TUNED_ALL as the index.
spfx_inspector *ses_inspector(ses_session *ses);
bool ses_tune_keep(ses_session *ses, size_t index);
void ses_tune_discard(ses_session *ses, size_t index);
// Whether this property of the selection is among them, and where.
bool ses_property_tuned(ses_session *ses, const spfx_property *property, size_t *index);

// ---- Playing ----

typedef enum ses_play { SES_EDITING = 0, SES_STARTING, SES_PLAYING, SES_PAUSED } ses_play;

ses_play ses_play_state(const ses_session *ses);
// Plays a copy of the scene as it is now, unsaved changes included. False, with the reason among the
// problems, if it can't start.
bool ses_play_start(ses_session *ses);
// Back to editing, with the same things selected. Tuned values stay listed until kept or discarded.
void ses_play_stop(ses_session *ses);
void ses_play_pause(ses_session *ses, bool paused);
void ses_play_step(ses_session *ses);

// ---- The viewport ----

typedef enum ses_view_mode { SES_VIEW_2D = 0, SES_VIEW_3D } ses_view_mode;

// Where the scene is drawn, in window pixels. Call every frame before ses_view_draw.
void ses_view_set_rect(ses_session *ses, spfx_rect rect);
// Queues the scene for drawing: the edited one through the editor's camera, or the running game.
void ses_view_draw(ses_session *ses);
ses_view_mode ses_view_get_mode(const ses_session *ses);
void ses_view_set_mode(ses_session *ses, ses_view_mode mode);
// 1: one image pixel is one screen point.
float ses_view_zoom(const ses_session *ses);
void ses_view_set_zoom(ses_session *ses, float zoom);
// Brings the selection, or everything if nothing is selected, into a part of the window that no panel covers.
// Without `zoom` it only moves, and only if it isn't inside already. `seconds` 0: at once.
void ses_view_frame(ses_session *ses, spfx_rect free, bool zoom, float seconds);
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
void ses_view_press(ses_session *ses, const ses_pointer *pointer);
ses_grab ses_view_move(ses_session *ses, const ses_pointer *pointer);
void ses_view_release(ses_session *ses, const ses_pointer *pointer);
// Gives up a drag: everything goes back. False if nothing was held.
bool ses_view_cancel(ses_session *ses);
// Scroll wheel or trackpad, in points; `pinch` is the change of size, 0 if none.
void ses_view_scroll(ses_session *ses, const ses_pointer *pointer, spfx_vec2 delta, float pinch);
// Arrow keys: moves the selection by one snap step (or one pixel's worth when snapping is off).
void ses_view_nudge(ses_session *ses, int x, int y, bool ten);

typedef struct ses_outline_shape {
  ses_item item;
  spfx_vec2 corner[4]; // Its bounds in window pixels, in order around the shape.
  spfx_rect bounds;
  bool selected, hovered;
} ses_outline_shape;

// Outlines to draw over the scene for selected and hovered things.
size_t ses_view_shapes(ses_session *ses, ses_outline_shape *out, size_t max);
// The selection rectangle being drawn. False: none.
bool ses_view_box(const ses_session *ses, spfx_rect *out);
// Where the move tool's axes start and end, in window pixels. False if nothing movable is selected.
bool ses_view_axes(ses_session *ses, spfx_vec2 *origin, spfx_vec2 ends[3]);
bool ses_view_to_pixel(ses_session *ses, spfx_vec3 point, spfx_vec2 *out);

// Where the selected thing went during its last 4 seconds of play, in window pixels, oldest first. Run 0 is
// this or the last play and 1 the one before, so an old jump can be compared with a new one. They stay after
// Stop.
size_t ses_view_trail(ses_session *ses, int run, spfx_vec2 *out, size_t max);

// ---- Problems, and what scripts print ----

typedef struct ses_problem {
  uint64_t key;           // The same for as long as it's the same problem.
  spfx_severity severity; // SPFX_NOTE: something a script printed.
  double time;            // Seconds into the play; 0 while editing.
  const char *what;       // One sentence.
  const char *where;      // "guard.luau, line 12", "Level 1, Door"
  const char *hint;       // What to do. NULL: nothing known.
  const char *fix;        // What ses_fix_problem would do: "Use gate_creak.wav". NULL: it can't.
  int count;              // How often it happened.
  ses_item item;          // Zero: none.
  spfx_id file;
  int line;
} ses_problem;

size_t ses_problems(const ses_session *ses, ses_problem *out, size_t max);
// In one step that can be undone.
bool ses_fix_problem(ses_session *ses, size_t index);
// Selects the thing, or opens the sheet row or the script's line.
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
