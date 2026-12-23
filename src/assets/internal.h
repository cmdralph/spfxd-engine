// Private to the assets module: reading blobs, and turning one payload at a time into something to draw.
#ifndef AST_INTERNAL_H
#define AST_INTERNAL_H

#include "assets/assets.h"

// ---- blob.c ----

// One blob, checked: magic, version, type, layout, asset and sizes. Borrows the source's bytes.
typedef struct ast_blob {
  spfx_blob_type type;
  uint32_t need_count;
  const uint8_t *needs; // need_count ids, not aligned.
  spfx_bytes payload;
} ast_blob;

// False, with a diagnostic, if the bytes aren't a whole blob for this asset that this version can read.
bool ast_blob_read(spfx_id asset, spfx_bytes bytes, spfx_diag_sink diag, ast_blob *out);
spfx_id ast_blob_need(const ast_blob *blob, uint32_t index);

// "a picture", "a mesh" and so on.
const char *ast_type_name(spfx_blob_type type);
// Reports a damaged asset and returns false.
bool ast_damaged(spfx_diag_sink diag, spfx_id asset, const char *format, ...) SPFX_PRINTF(3, 4);

// ---- Uploads ----

// An upload spread over several updates. What it has made so far belongs to it until it's published.
typedef struct ast_job {
  spfx_blob_type type; // NONE: not begun.
  uint64_t done;       // Payload bytes checked and uploaded.
  spfx_texture_payload image;
  gfx_texture texture;
  spfx_mesh_payload mesh;
  gfx_buffer vertices, indices;
} ast_job;

typedef enum ast_step {
  AST_WAIT = 0, // The source doesn't have it yet.
  AST_MORE,     // Some of it went up.
  AST_DONE,
  AST_BROKEN, // Reported.
  AST_REFUSED // The graphics card didn't take it. gfx has said why, but not which asset it was.
} ast_step;

// Each uploads about `limit` bytes more. `payload` may lie elsewhere each time. If its header has changed
// since the last call the upload starts over. gfx NULL: everything is checked, nothing is uploaded.
ast_step ast_image_step(gfx_device *gfx, spfx_diag_sink diag, spfx_id asset, spfx_bytes payload,
                        uint64_t limit, ast_job *job);
ast_step ast_mesh_step(gfx_device *gfx, spfx_diag_sink diag, spfx_id asset, spfx_bytes payload,
                       uint64_t limit, ast_job *job);
// Gives back what an unfinished upload holds.
void ast_job_cancel(gfx_device *gfx, ast_job *job);

bool ast_mesh_wide(const spfx_mesh_payload *mesh); // 32-bit indices.
// Copies the parts of a mesh whose upload is done.
ast_mesh_part *ast_mesh_parts(spfx_bytes payload, spfx_allocator allocator);

bool ast_material_read(spfx_diag_sink diag, spfx_id asset, spfx_bytes payload, ast_material *out);

// A small picture made here. Zero, after gfx has said why, if it can't be made.
gfx_texture ast_image_make(gfx_device *gfx, const char *name, uint32_t side, const uint32_t *pixels);

#endif
