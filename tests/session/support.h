// A project on disk with a small scene, opened in a session without a window.
//
// The viewport is 800 by 600 pixels and starts at zoom 1 with the origin in its middle. A unit is 32 pixels,
// the size of stone.png.
#ifndef TEST_SESSION_SUPPORT_H
#define TEST_SESSION_SUPPORT_H

#include "internal.h"
#include "test.h"

#include <spfx/app.h>
#include <spfx/input.h>

#define FOX    "25b9ee0zbgj0" // A sprite of one unit at the origin.
#define TREES  "1hy43kwjrp1x" // A group at (5, 0), turned by 90 degrees and twice as large.
#define OAK    "5a7z3dj8fssz" // In it, one unit along its x: at (5, 2) in the world, two units large.
#define ELM    "1awsh8vhtpre" // In it, at its middle.
#define SUN    "7s3c4dwa7n36"
#define CAMERA "59zt24mnpzx4"
#define STONE  "8j47e65gh2bh" // art/stone.png
#define KNIGHT "1h15g5e4g7x0" // models/knight.glb
#define SCENE  "2f5kznwj47ta" // scenes/one.scene.toml
#define SECOND "1fv4dk79q9g8" // scenes/two.scene.toml
#define WALKER "5th82f7ag3bc" // scripts/walker.luau
#define UNIT   32.0f
#define MIDDLE SPFX_VEC2(400, 300)

typedef struct rig {
  char base[700], root[800], user[800];
  ses_session *ses;
  spfx_app *app;
  long long blocks; // Of memory the session holds.
} rig;

// Writes the project and opens it. The test ends with rig_end.
void rig_start(rig *r, const char *name);
// The same with this text for the first scene, below its head.
void rig_start_with(rig *r, const char *name, const char *objects);
void rig_open(rig *r);  // Opens the project as it is on disk.
void rig_close(rig *r); // Checks that nothing is left in memory.
void rig_end(rig *r);
void rig_play(rig *r); // Gives the session an app without a window.
void rig_frames(rig *r, int count);
// Updates until the pictures and models are there.
void rig_ready(rig *r);
// Updates until the game that was started runs. Both wait by the clock, because loading does too.
void rig_playing(rig *r);

void rig_write(const rig *r, const char *path, const char *text);
void rig_remove(const rig *r, const char *path);
char *rig_read(const rig *r, const char *path); // Freed with free(). NULL if there's no such file.

spfx_id id_of(const char *text);
ses_item item_of(const char *object);
spfx_vec3 local_of(const rig *r, const char *object); // Its own position in the edited scene.
spfx_vec3 world_of(const rig *r, const char *object);
const char *name_of(rig *r, ses_item item);
const char *only_selected(rig *r); // The name of the only selected thing, "(none)" or "(several)".
void select_only(rig *r, const char *object);
void select_also(rig *r, const char *object);
bool property_of(rig *r, const char *key, spfx_property *out); // Of the thing whose properties are shown.
size_t problems_with(rig *r, const char *words, ses_problem *first); // How many say this.
// Updates until so many say this, as after a change made outside.
void wait_for(rig *r, const char *words, size_t count);

// The scene's file as it would be saved now. Freed with free().
char *scene_text(const rig *r);
// Undoing the last step gives back this text, redoing it the text of now.
void check_undo(rig *r, const char *before, const char *label, const char *file, int line);
#define CHECK_UNDO(r, before, label) check_undo((r), (before), (label), __FILE__, __LINE__)
// The edited world is the one that a new link to the document gives.
void check_fresh(rig *r, const char *after, const char *file, int line);
#define CHECK_FRESH(r, after) check_fresh((r), (after), __FILE__, __LINE__)

// Turns the editor's own camera in 3D, with its eye at a place.
void look_from(rig *r, spfx_vec3 eye, float pitch, float yaw);
// The outline of the only selected thing, and how many there are.
size_t outline(rig *r, ses_outline_shape *out);

ses_pointer at_pixel(float x, float y);
void press(rig *r, float x, float y);
ses_grab move(rig *r, float x, float y);
void release(rig *r, float x, float y);
void drag(rig *r, float x0, float y0, float x1, float y1); // In several moves.
void click(rig *r, float x, float y);

#define CHECK_VEC3(actual, x_, y_, z_, tolerance)                                                            \
  do {                                                                                                       \
    spfx_vec3 v_ = (actual);                                                                                 \
    if (!(fabsf(v_.x - (float)(x_)) <= (float)(tolerance) &&                                                 \
          fabsf(v_.y - (float)(y_)) <= (float)(tolerance) &&                                                 \
          fabsf(v_.z - (float)(z_)) <= (float)(tolerance)))                                                  \
      test_fail(__FILE__, __LINE__, "%s is (%g, %g, %g), expected (%g, %g, %g)", #actual, (double)v_.x,      \
                (double)v_.y, (double)v_.z, (double)(x_), (double)(y_), (double)(z_));                       \
  } while (0)

#endif
