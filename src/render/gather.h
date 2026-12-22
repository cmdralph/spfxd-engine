// Turns a world into a render list. Reads the world and the assets; draws nothing itself.
#ifndef RND_GATHER_H
#define RND_GATHER_H

#include "assets/assets.h"
#include "render/render.h"

// Keeps the renderer materials made for cooked ones, and scratch memory, from frame to frame.
typedef struct rnd_gatherer rnd_gatherer;

// `renderer` NULL: meshes get no material, for tests without graphics. `jobs` NULL: everything runs inline.
// Destroy it before the renderer.
rnd_gatherer *rnd_gatherer_create(rnd_renderer *renderer, plt_jobs *jobs, spfx_allocator allocator);
void rnd_gatherer_destroy(rnd_gatherer *gatherer); // NULL is ignored.

typedef struct rnd_view {
  spfx_world *world;
  spfx_assets *assets; // The same one every time.
  spfx_entity camera;
  uint32_t width, height; // Pixels.
  float pixels_per_unit;  // Size of sprites that don't give one. 0 is 100.
  spfx_color grid;        // As in rnd_environment.
} rnd_view;

// Resets the list and fills it with everything the camera can see. Call after the world's frame_sync. The
// result doesn't depend on the number of workers. What is out of sight leaves a hidden slot or none. Without
// a living camera the list stays empty.
//
// False if something is still loading, so that the picture will change without anything else happening.
bool rnd_gather(rnd_gatherer *gatherer, rnd_list *list, const rnd_view *view);

// The camera a world is seen with: the switched-on one with the highest priority, the first in the tree among
// equals. Zero if there is none.
spfx_entity rnd_active_camera(spfx_world *world);
// What a camera entity sees with, where it is drawn this frame. False if it isn't a living camera.
bool rnd_camera_read(const spfx_world *world, spfx_entity camera, rnd_camera *out);

#endif
