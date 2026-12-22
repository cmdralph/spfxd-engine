// Drawing.
//
// Most games call nothing here. Sprites, meshes, lights, cameras and environment are components from the
// schema, and the active camera draws its world into the main window. These functions add views and
// convert between the screen and the world.
//
// Positions on screen are in pixels from the top-left, as pointer events report them. Colours are sRGB with
// straight alpha. Calls belong to the thread that created the app. Dead handles are reported once and
// ignored. Functions that take spfx_app are implemented in the app module, which sits above the renderer.
#ifndef SPFX_RENDER_H
#define SPFX_RENDER_H

#include <spfx/base.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct spfx_app spfx_app;     // spfx/app.h
typedef struct spfx_world spfx_world; // spfx/world.h

// ---- Views ----

typedef struct spfx_view_desc {
  spfx_world *world;  // NULL: the app's world.
  spfx_entity camera; // Zero: the world's active camera.
  spfx_rect rect;     // In pixels. Zero: the whole window.
  // Lines at every unit: behind everything for a flat camera, on the ground for one with perspective. Further
  // apart when seen from afar. Zero: none. For editors and debugging.
  spfx_color grid;
} spfx_view_desc;

// Adds a view to this frame. Call from `frame`, back to front. The active camera fills the main window first,
// unless one of your views already shows it there or covers the whole window.
SPFX_API void spfx_render_view(spfx_app *app, const spfx_view_desc *view);
// The ray under a view pixel: its start on the near plane and its unit direction. For 3D picking and physics
// queries. A NULL view is the main window's. False without a camera.
SPFX_API bool spfx_view_ray(spfx_app *app, const spfx_view_desc *view, spfx_vec2 pixel, spfx_vec3 *origin,
                            spfx_vec3 *direction);
// The 2D question: the world point under a view pixel on the plane z = `z`. False if the ray misses it.
SPFX_API bool spfx_view_to_world(spfx_app *app, const spfx_view_desc *view, spfx_vec2 pixel, float z,
                                 spfx_vec3 *out);
// Where a world point appears in a view. False behind the camera.
SPFX_API bool spfx_view_to_pixel(spfx_app *app, const spfx_view_desc *view, spfx_vec3 point, spfx_vec2 *out);

// ---- Numbers ----

typedef struct spfx_render_stats { // The last finished frame.
  uint32_t draws, sprites, meshes, lights;
  uint32_t lights_dropped;    // Over 256 in a view or 32 in one cluster.
  uint32_t pipelines_created; // Above 0 during play means a possible hitch.
  uint64_t uploaded_bytes;
  float cpu_ms;
} spfx_render_stats;

SPFX_API spfx_render_stats spfx_render_get_stats(const spfx_app *app);

#ifdef __cplusplus
}
#endif
#endif
