// The vertex layout of cooked meshes. The importer writes it, the assets module uploads it and the renderer
// draws it. Public because tools use libspfx through public headers alone.
#ifndef SPFX_MESH_FORMAT_H
#define SPFX_MESH_FORMAT_H

#include <stdint.h>

// Triangles, counter-clockwise front faces, 16-bit or 32-bit indices. +Y up, one unit is one metre.
typedef struct spfx_mesh_vertex {
  float position[3];
  int8_t normal[4]; // Signed normalised; w is 0.
  float uv[2];      // (0, 0) is the top-left of the image.
} spfx_mesh_vertex;

#endif
