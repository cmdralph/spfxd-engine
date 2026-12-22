#include "assets/internal.h"

#include <math.h>

#define NARROW_VERTICES 65536u // At most this many are numbered with 16 bits.

SPFX_STATIC_ASSERT(sizeof(spfx_mesh_vertex) == 24, "spfx_mesh_vertex layout");

bool ast_mesh_wide(const spfx_mesh_payload *mesh) {
  return mesh->vertex_count > NARROW_VERTICES;
}

static uint32_t index_size(const spfx_mesh_payload *m) {
  return ast_mesh_wide(m) ? 4 : 2;
}

static bool range_ok(size_t whole, uint32_t offset, uint64_t bytes) {
  return offset >= sizeof(spfx_mesh_payload) && offset <= whole && bytes <= whole - offset;
}

static bool bounds_ok(const spfx_mesh_payload *m) {
  for (int i = 0; i < 3; i++)
    if (!isfinite(m->min[i]) || !isfinite(m->max[i]) || m->min[i] > m->max[i]) return false;
  return true;
}

static spfx_mesh_part part_at(spfx_bytes payload, const spfx_mesh_payload *m, uint32_t index) {
  spfx_mesh_part part;
  memcpy(&part, (const uint8_t *)payload.ptr + m->parts_offset + index * sizeof(part), sizeof(part));
  return part;
}

static bool mesh_check(spfx_diag_sink diag, spfx_id asset, spfx_bytes payload, spfx_mesh_payload *m) {
  if (payload.len < sizeof(*m)) return ast_damaged(diag, asset, "the mesh is cut short");
  memcpy(m, payload.ptr, sizeof(*m));
  if (m->zero || m->zero2) return ast_damaged(diag, asset, "the mesh has unknown settings");
  if (!m->vertex_count || !m->index_count || m->index_count % 3)
    return ast_damaged(diag, asset, "a mesh can't have %u corners from %u points", m->index_count,
                       m->vertex_count);
  if (!m->part_count || m->part_count > SPFX_MESH_MAX_PARTS)
    return ast_damaged(diag, asset, "a mesh can't have %u parts", m->part_count);
  if (!range_ok(payload.len, m->parts_offset, (uint64_t)m->part_count * sizeof(spfx_mesh_part)) ||
      !range_ok(payload.len, m->vertices_offset, (uint64_t)m->vertex_count * sizeof(spfx_mesh_vertex)) ||
      !range_ok(payload.len, m->indices_offset, (uint64_t)m->index_count * index_size(m)))
    return ast_damaged(diag, asset, "part of the mesh lies outside it");
  if (!bounds_ok(m)) return ast_damaged(diag, asset, "the size of the mesh makes no sense");
  for (uint32_t i = 0; i < m->part_count; i++) {
    spfx_mesh_part part = part_at(payload, m, i);
    if (!part.index_count || part.index_count % 3 || part.first_index > m->index_count ||
        part.index_count > m->index_count - part.first_index)
      return ast_damaged(diag, asset, "part %u of the mesh has triangles outside it", i);
  }
  return true;
}

static bool vertices_ok(const uint8_t *at, uint64_t bytes) {
  for (const uint8_t *end = at + bytes; at < end; at += sizeof(spfx_mesh_vertex)) {
    spfx_mesh_vertex v;
    memcpy(&v, at, sizeof(v));
    if (!isfinite(v.position[0]) || !isfinite(v.position[1]) || !isfinite(v.position[2]) ||
        !isfinite(v.uv[0]) || !isfinite(v.uv[1]))
      return false;
  }
  return true;
}

static bool indices_ok(const uint8_t *at, uint64_t bytes, uint32_t size, uint32_t vertex_count) {
  if (size == 2) {
    for (const uint8_t *end = at + bytes; at < end; at += 2) {
      uint16_t index;
      memcpy(&index, at, sizeof(index));
      if (index >= vertex_count) return false;
    }
    return true;
  }
  for (const uint8_t *end = at + bytes; at < end; at += 4) {
    uint32_t index;
    memcpy(&index, at, sizeof(index));
    if (index >= vertex_count) return false;
  }
  return true;
}

static bool mesh_begin(gfx_device *gfx, const spfx_mesh_payload *m, uint32_t vertex_bytes,
                       uint32_t index_bytes, ast_job *job) {
  *job = (ast_job){.type = SPFX_BLOB_MESH, .mesh = *m};
  if (!gfx) return true;
  job->vertices = gfx_buffer_create(gfx, &(gfx_buffer_desc){.bytes = vertex_bytes, .name = "mesh vertices"});
  if (!job->vertices.id) return false;
  job->indices =
      gfx_buffer_create(gfx, &(gfx_buffer_desc){.bytes = index_bytes, .index = true, .name = "mesh indices"});
  return job->indices.id != 0;
}

ast_step ast_mesh_step(gfx_device *gfx, spfx_diag_sink diag, spfx_id asset, spfx_bytes payload,
                       uint64_t limit, ast_job *job) {
  spfx_mesh_payload m;
  if (!mesh_check(diag, asset, payload, &m)) return AST_BROKEN;
  // Both fit the payload, whose size has 32 bits.
  uint32_t vertex_bytes = m.vertex_count * (uint32_t)sizeof(spfx_mesh_vertex);
  uint32_t index_bytes = m.index_count * index_size(&m);
  if (job->type != SPFX_BLOB_MESH || memcmp(&job->mesh, &m, sizeof(m)) != 0) {
    ast_job_cancel(gfx, job);
    if (!mesh_begin(gfx, &m, vertex_bytes, index_bytes, job)) return AST_REFUSED;
  }

  // The contents are checked piece by piece as they go up, because each piece may come from new bytes.
  bool points = job->done < vertex_bytes;
  uint32_t offset = (uint32_t)(points ? job->done : job->done - vertex_bytes);
  uint32_t left = (points ? vertex_bytes : index_bytes) - offset;
  uint32_t unit = (uint32_t)sizeof(spfx_mesh_vertex); // Whole points; also whole indices, at multiples of 4.
  uint32_t bytes = (uint32_t)BAS_MIN(BAS_MAX(limit / unit, 1) * unit, (uint64_t)left);
  const uint8_t *data =
      (const uint8_t *)payload.ptr + (points ? m.vertices_offset : m.indices_offset) + offset;
  if (points && !vertices_ok(data, bytes)) {
    ast_damaged(diag, asset, "a point of the mesh isn't a number");
    return AST_BROKEN;
  }
  if (!points && !indices_ok(data, bytes, index_size(&m), m.vertex_count)) {
    ast_damaged(diag, asset, "a triangle of the mesh uses a point that doesn't exist");
    return AST_BROKEN;
  }
  if (gfx && !gfx_buffer_write(gfx, points ? job->vertices : job->indices, offset, data, bytes))
    return AST_REFUSED;
  job->done += bytes;
  return job->done == (uint64_t)vertex_bytes + index_bytes ? AST_DONE : AST_MORE;
}

ast_mesh_part *ast_mesh_parts(spfx_bytes payload, spfx_allocator allocator) {
  spfx_mesh_payload m;
  memcpy(&m, payload.ptr, sizeof(m));
  ast_mesh_part *parts = BAS_NEW_ARRAY(allocator, ast_mesh_part, m.part_count);
  for (uint32_t i = 0; i < m.part_count; i++) {
    spfx_mesh_part part = part_at(payload, &m, i);
    parts[i] = (ast_mesh_part){part.first_index, part.index_count, part.material};
  }
  return parts;
}
