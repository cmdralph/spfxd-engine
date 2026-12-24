// The editor's screen in a hidden window, used the way a person uses it: with the pointer and the keyboard.
// Positions are points of the window, which is 1440 by 900 unless said otherwise.
#ifndef TEST_EDITOR_SUPPORT_H
#define TEST_EDITOR_SUPPORT_H

#include "test.h"

#include "app/app.h"
#include "look/parts.h"

typedef struct desk {
  char base[700], root[800], user[800];
  ses_session *ses;
  look *look;
  spfx_app *app;
  spfx_vec2 pointer;
  uint8_t mods;
  float scale;
  int width, height;
  int updates; // Since it was opened. Only every tenth is drawn, and what a test looks at.
  bool uncooked;
  bool early;
  look_kept kept; // What the editor remembers from the last time.
  spfx_graphics graphics;
} desk;

// Copies examples/lantern into a fresh folder and opens it. `scale` 2 draws twice the pixels, as a Retina
// screen does. False, failing the test, if it doesn't open. The test ends with desk_close.
bool desk_open(desk *d, const char *name, look_way way, look_shade shade, int scale);
bool desk_open_on(desk *d, const char *name, look_way way, look_shade shade, int scale,
                  spfx_graphics graphics);
// As on a computer that has never opened this project: nothing is cooked yet. Dark.
bool desk_open_uncooked(desk *d, const char *name, look_way way);
// While its pictures and models are still being read. Dark.
bool desk_open_early(desk *d, const char *name, look_way way);
// In a window of another size, light.
bool desk_open_sized(desk *d, const char *name, look_way way, int width, int height);
// The same on a screen with `scale` pixels to a point, such as 1.25.
bool desk_open_scaled(desk *d, const char *name, look_way way, int width, int height, float scale);
// Closes everything and opens the same folder once more, as on the next day. Another width and height may be
// set before.
bool desk_open_again(desk *d);
// The same, but the project is opened in another window first, which the test closes with ses_close.
bool desk_open_beside(desk *d, ses_session **other);
void desk_close(desk *d); // And removes the folder.
void desk_frames(desk *d, int count);
// As a person resizes the window, whose points must be pixels.
void desk_resize(desk *d, int width, int height);
void desk_until(desk *d, ses_play state); // Fails the test if that takes more than 20 seconds.
void desk_settle(desk *d);                // Until pictures and models are there and nothing moves.

void desk_move(desk *d, float x, float y);
void desk_down(desk *d);
void desk_up(desk *d);
void desk_click(desk *d, float x, float y);
// One more click of a quick series. The platform counts on within half a second and 32 points, so it says 2
// or more, also where the pointer has gone to another row.
void desk_click_again(desk *d, float x, float y, int clicks);
void desk_double_click(desk *d, float x, float y);
// As a slow hand does it: so many frames between the clicks, and so many while the second one is held.
void desk_double_click_slowly(desk *d, float x, float y, int between, int held);
void desk_drag(desk *d, float x0, float y0, float x1, float y1); // In several moves.
void desk_right_click(desk *d, float x, float y);
void desk_right_click_here(desk *d); // Where the pointer rests, without having moved.
void desk_right_drag(desk *d, float x0, float y0, float x1, float y1);
void desk_wheel(desk *d, float x, float y);
void desk_key(desk *d, uint8_t mods, uint32_t key); // SPFX_UI_KEY_*, or a character.
void desk_hold(desk *d, spfx_key key, bool down);   // For the game.
void desk_type(desk *d, const char *text);          // Into the field that has the focus.

// The box with this path (spfx_ui_find), in points. False, failing the test, if there is none on the screen.
bool desk_find(desk *d, const char *path, spfx_rect *out);
bool desk_has(desk *d, const char *path);
bool desk_press(desk *d, const char *path); // Clicks its middle.
// A place in the scene, in points.
spfx_vec2 desk_place(desk *d, float x, float y);
// The number a property of the selected thing has, by its key. NAN, failing the test, if it has none.
double desk_number(desk *d, const char *key);

// Saves what is on the screen as <SPFX_TEST_OUTPUT>/editor/<name>.bmp and returns how many colours it has,
// which is few if something went missing.
int desk_picture(desk *d, const char *name);
// How much of a piece of the screen (in points) looks different after `change`: 0 to 1.
float desk_changed_by(desk *d, spfx_rect piece, void (*change)(desk *d));
// The thing with this name in the outline. Zero, failing the test, if there is none.
ses_item desk_item(desk *d, const char *name);
// Fails the test unless the thing is what one sees between `low` and `high`, in metres: the picture changes
// there when it is hidden, and doesn't change by itself. `when` is for the message.
void desk_check_drawn(desk *d, const char *when, const char *name, spfx_vec2 low, spfx_vec2 high);
// Chooses only the thing with this name, as a script would, and lets the screen follow.
void desk_select(desk *d, const char *name);
// Whether any box has this text or value.
bool desk_shows(desk *d, const char *text);
void desk_dump(desk *d); // Every box, to stderr.
// Presses the first key of an action, as a person who knows it by heart.
void desk_do(desk *d, look_do what);
// The name of what is chosen. "" unless it is one thing.
const char *desk_chosen(desk *d);
size_t desk_things(desk *d); // How many the scene has.
// The name of what the thing with this name lies in. "" for the scene itself.
const char *desk_parent(desk *d, const char *name);
int desk_place_in_order(desk *d, const char *name); // Among its neighbours, from 0.
ses_row desk_row(desk *d, const char *name);
// Fails the test unless this sentence is in the notice line, and then waits until that has gone.
void desk_check_says(desk *d, const char *text);

// What the stories have in common. The sample's scene must be open.
#define JUMP "script.fox.jump_height"
extern const char *const desk_way_names[LOOK_WAYS];
const char *desk_jump(look_way way);                                // The path of the control for JUMP.
void desk_choose_fox(desk *d);                                      // By clicking on it.
void desk_type_number(desk *d, const char *path, const char *text); // Into a field, and Enter.
void desk_play(desk *d);
void desk_stop(desk *d);
void desk_run_and_jump(desk *d); // To the right, long enough to land again.
// Saves what is on the screen as <arrangement>-<what> and fails the test if hardly anything is on it.
void desk_check_picture(desk *d, const char *what);
// Tries another jump height while the game runs, then stops it.
void try_jump(desk *d, float height);

#endif
