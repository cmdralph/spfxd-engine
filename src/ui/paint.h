// The draw list and the painter. Internal to libspfx: `ui` writes lists, a painter draws them, and `app`
// creates the graphics painter and calls ui_render. Programs never see this.
#ifndef UI_PAINT_H
#define UI_PAINT_H

#include "base/base.h"
#include "gfx/gfx.h"
#include "text/text.h"
#include <spfx/ui.h>

typedef enum ui_quad_kind {
  UI_QUAD_BOX = 0, // Fill from color to color2, downwards or, with `softness` set, to the right; corner radii
                   // and border. `shape` holds the SPFX_UI_EDGE_* that have the border; 0 is all of them.
  UI_QUAD_SHADOW,  // Of the box `border` pixels further up, `softness` pixels wide, and not under that box.
  UI_QUAD_GLYPH,   // Coverage from the atlas; uv in texels.
  UI_QUAD_IMAGE,   // The command's texture; uv in 0..65535 across it.
  UI_QUAD_MARK,    // A shape drawn in the shader; `shape` is a spfx_ui_icon.
  UI_QUAD_LINE     // Round-ended line; radius holds x0, y0, x1, y1; softness is width in quarter pixels.
} ui_quad_kind;

// One instance, 64 bytes, eight vertex attributes. The vertex shader makes the four corners.
typedef struct ui_quad {
  float rect[4];   // x0, y0, x1, y1 in device pixels.
  float radius[4]; // Corners from the top left, clockwise.
  uint16_t uv[4];
  uint16_t clip[4]; // x0, y0, x1, y1 within the surface. Per quad, so clipping never splits a batch.
  uint8_t color[4]; // sRGB, straight alpha.
  uint8_t color2[4];
  uint8_t border_color[4];
  uint8_t kind, border; // ui_quad_kind; border width in quarter pixels. These four are read as one UINT.
  uint8_t softness, shape;
} ui_quad;
_Static_assert(sizeof(ui_quad) == 64, "ui_quad is shared with the shader");

// A run of quads drawn in one call. Only a change of user texture starts a new one.
typedef struct ui_cmd {
  spfx_texture image; // Zero: none needed.
  uint32_t first, count;
} ui_cmd;

typedef struct ui_draw_list {
  const ui_quad *quads;
  uint32_t quad_count;
  const ui_cmd *cmds;
  uint32_t cmd_count;
  int width, height; // Surface pixels.
  float text_weight; // Glyph coverage boost.
  uint64_t hash;     // Equal to the last one: nothing to present, unless invalidated.
} ui_draw_list;

typedef struct ui_painter {
  void *user;
  // Uploads the atlas's dirty rectangle, remaking the texture when its size changed. Called inside a gfx
  // frame, outside any pass, before the draws that need it.
  void (*atlas)(void *user, const txt_atlas *atlas);
  // Draws a list into `target`, a window image or an RGBA8 target: over what is there, or over nothing when
  // `clear` is set. Called inside a gfx frame, outside any pass.
  void (*draw)(void *user, const ui_draw_list *list, gfx_texture target, bool clear);
  void (*destroy)(void *user);
} ui_painter;

// What a texture handle stands for. `app` supplies it, because ui cannot include the asset module.
typedef struct ui_image_info {
  gfx_texture texture; // A 2D array, layer 0. Zero: not loaded yet; draw nothing.
  int width, height;
  bool srgb; // Sampled as linear, so the shader encodes it again.
} ui_image_info;
typedef ui_image_info (*ui_image_fn)(void *user, spfx_texture texture);

// One shader, one pipeline, one static index buffer, instanced quads into an RGBA8 (not sRGB) target. All
// zero, with a diagnostic, if the device cannot make them.
ui_painter ui_painter_gfx(gfx_device *gfx, spfx_allocator allocator, ui_image_fn image, void *user);
// Gives the context its painter, which it destroys with itself.
void ui_set_painter(spfx_ui *ui, ui_painter painter);
// Uploads the atlas if needed and draws the surface's recorded list and popups. `target` and `clear` are as
// for ui_painter.draw.
void ui_render(spfx_ui *ui, spfx_ui_surface surface, gfx_texture target, bool clear);
// The recorded list, for tests.
const ui_draw_list *ui_surface_list(const spfx_ui *ui, spfx_ui_surface surface);

#endif
