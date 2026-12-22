#include "assets/internal.h"

#define KNOWN_FLAGS (SPFX_TEXTURE_SHARP | SPFX_TEXTURE_LINEAR | SPFX_TEXTURE_REPEAT)

static bool image_check(spfx_diag_sink diag, spfx_id asset, spfx_bytes payload, spfx_texture_payload *out) {
  if (payload.len < sizeof(*out)) return ast_damaged(diag, asset, "the picture is cut short");
  memcpy(out, payload.ptr, sizeof(*out));
  if (!out->width || !out->height || out->width > SPFX_TEXTURE_MAX_SIDE ||
      out->height > SPFX_TEXTURE_MAX_SIDE)
    return ast_damaged(diag, asset, "a picture can't be %u x %u pixels", out->width, out->height);
  if (out->flags & ~(uint32_t)KNOWN_FLAGS || out->zero)
    return ast_damaged(diag, asset, "the picture has unknown settings");
  uint64_t pixels = (uint64_t)out->width * out->height * 4;
  if (payload.len - sizeof(*out) != pixels)
    return ast_damaged(diag, asset, "a picture of %u x %u pixels can't have %zu bytes", out->width,
                       out->height, payload.len - sizeof(*out));
  return true;
}

static ast_step image_begin(gfx_device *gfx, spfx_diag_sink diag, spfx_id asset,
                            const spfx_texture_payload *head, ast_job *job) {
  *job = (ast_job){.type = SPFX_BLOB_TEXTURE, .image = *head};
  if (!gfx) return AST_MORE;
  uint32_t most = gfx_get_caps(gfx)->max_texture_size;
  if (head->width > most || head->height > most) {
    bas_report(diag,
               (spfx_diag){.severity = SPFX_ERROR,
                           .code = "asset.image-size",
                           .hint = "Make the picture smaller, or split it.",
                           .asset = asset},
               "A picture of %u x %u pixels is too big for this graphics card, which allows %u.", head->width,
               head->height, most);
    return AST_BROKEN;
  }
  job->texture = gfx_texture_create(
      gfx, &(gfx_texture_desc){.width = head->width,
                               .height = head->height,
                               .layers = 1,
                               .format = head->flags & SPFX_TEXTURE_LINEAR ? GFX_RGBA8 : GFX_RGBA8_SRGB,
                               .name = "picture"});
  return job->texture.id ? AST_MORE : AST_REFUSED;
}

ast_step ast_image_step(gfx_device *gfx, spfx_diag_sink diag, spfx_id asset, spfx_bytes payload,
                        uint64_t limit, ast_job *job) {
  spfx_texture_payload head;
  if (!image_check(diag, asset, payload, &head)) return AST_BROKEN;
  if (job->type != SPFX_BLOB_TEXTURE || memcmp(&job->image, &head, sizeof(head)) != 0) {
    ast_job_cancel(gfx, job);
    ast_step begun = image_begin(gfx, diag, asset, &head, job);
    if (begun != AST_MORE) return begun;
  }
  if (!gfx) return AST_DONE;

  uint32_t row = head.width * 4, y = (uint32_t)(job->done / row);
  uint64_t rows = BAS_MIN(BAS_MAX(limit / row, 1), (uint64_t)(head.height - y));
  const uint8_t *pixels = (const uint8_t *)payload.ptr + sizeof(head) + job->done;
  gfx_region region = {.y = y, .width = head.width, .height = (uint32_t)rows};
  if (!gfx_texture_write(gfx, job->texture, &region, pixels, (size_t)(rows * row))) return AST_REFUSED;
  job->done += rows * row;
  return job->done == (uint64_t)row * head.height ? AST_DONE : AST_MORE;
}

gfx_texture ast_image_make(gfx_device *gfx, const char *name, uint32_t side, const uint32_t *pixels) {
  gfx_texture texture = gfx_texture_create(
      gfx, &(gfx_texture_desc){
               .width = side, .height = side, .layers = 1, .format = GFX_RGBA8_SRGB, .name = name});
  if (texture.id && !gfx_texture_write(gfx, texture, NULL, pixels, (size_t)side * side * 4)) {
    gfx_texture_destroy(gfx, texture);
    texture = (gfx_texture){0};
  }
  return texture;
}

void ast_job_cancel(gfx_device *gfx, ast_job *job) {
  if (gfx) {
    if (job->texture.id) gfx_texture_destroy(gfx, job->texture);
    if (job->vertices.id) gfx_buffer_destroy(gfx, job->vertices);
    if (job->indices.id) gfx_buffer_destroy(gfx, job->indices);
  }
  *job = (ast_job){0};
}
