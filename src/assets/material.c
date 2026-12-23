#include "assets/internal.h"

#include <math.h>

#define KNOWN_FLAGS (SPFX_MATERIAL_DOUBLE_SIDED | SPFX_MATERIAL_CUTOUT)

// Emissive light may be brighter than 1.
static bool color_ok(spfx_color c) {
  return isfinite(c.r) && isfinite(c.g) && isfinite(c.b) && c.r >= 0 && c.g >= 0 && c.b >= 0 && c.a >= 0 &&
         c.a <= 1;
}

static bool fraction_ok(float value) {
  return value >= 0 && value <= 1;
}

bool ast_material_read(spfx_diag_sink diag, spfx_id asset, spfx_bytes payload, ast_material *out) {
  spfx_material_payload m;
  if (payload.len != sizeof(m)) return ast_damaged(diag, asset, "the material has the wrong size");
  memcpy(&m, payload.ptr, sizeof(m));
  if (m.flags & ~(uint32_t)KNOWN_FLAGS || m.zero)
    return ast_damaged(diag, asset, "the material has unknown settings");
  if (!color_ok(m.color) || !color_ok(m.emissive))
    return ast_damaged(diag, asset, "a colour is out of range");
  if (!fraction_ok(m.roughness) || !fraction_ok(m.metallic))
    return ast_damaged(diag, asset, "the roughness or metallic value isn't between 0 and 1");
  *out = (ast_material){.image = m.image,
                        .color = m.color,
                        .emissive = m.emissive,
                        .roughness = m.roughness,
                        .metallic = m.metallic,
                        .flags = m.flags};
  return true;
}
