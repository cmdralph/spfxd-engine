// Baking the meshes of a model: every object that shows one is put where it stands in the model.
#include "import/model.h"

#include <math.h>
#include <stdio.h>

// What one primitive adds to a baked mesh.
typedef struct piece {
  const cgltf_accessor *position, *normal, *uv, *indices;
  size_t material, triangles, vertices; // material == materials_count: none.
} piece;

typedef struct baking {
  spfx_mesh_part parts[SPFX_MESH_MAX_PARTS];
  uint32_t *cursor; // [material] The next free index of its part.
  uint32_t *slot;   // [material] Its part + 1, or zero.
  uint32_t part_count, pieces;
  uint64_t vertices, indices;
  uint8_t *vertex_at, *index_at;
  uint32_t next_vertex;
  bool wide;
  float min[3], max[3];
} baking;

// Where one object puts its mesh: the matrix, and the one that turns normals with it.
typedef struct placement {
  float m[16], normal[9];
  bool mirrored;
} placement;

static void cross(const float *a, const float *b, float *out) {
  out[0] = a[1] * b[2] - a[2] * b[1];
  out[1] = a[2] * b[0] - a[0] * b[2];
  out[2] = a[0] * b[1] - a[1] * b[0];
}

static placement place(const cgltf_node *node) {
  placement p = {.m = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
  // A skinned mesh is placed by its skeleton, which is not read: it keeps the pose it was made in.
  if (!node->skin) cgltf_node_transform_world(node, p.m);
  cross(p.m + 4, p.m + 8, p.normal);
  cross(p.m + 8, p.m, p.normal + 3);
  cross(p.m, p.m + 4, p.normal + 6);
  p.mirrored = p.m[0] * p.normal[0] + p.m[1] * p.normal[1] + p.m[2] * p.normal[2] < 0;
  if (p.mirrored)
    for (int i = 0; i < 9; i++) p.normal[i] = -p.normal[i];
  return p;
}

// Fills `out` for a primitive that has triangles. 0: nothing to draw; -1: refused.
static int piece_of(imp_model *m, const cgltf_primitive *prim, piece *out) {
  *out = (piece){.indices = prim->indices, .material = m->data->materials_count};
  if (prim->type != cgltf_primitive_type_triangles && prim->type != cgltf_primitive_type_triangle_strip &&
      prim->type != cgltf_primitive_type_triangle_fan) {
    if (!m->warned_shapes)
      imp_model_warn(m, "import.model-lines", "Turn them into triangles if they should show.",
                     "holds points or lines, which are left out");
    m->warned_shapes = true;
    return 0;
  }
  int uv_set = 0;
  if (prim->material) {
    out->material = (size_t)(prim->material - m->data->materials);
    uv_set = prim->material->pbr_metallic_roughness.base_color_texture.texcoord;
  }
  out->position = cgltf_find_accessor(prim, cgltf_attribute_type_position, 0);
  out->normal = cgltf_find_accessor(prim, cgltf_attribute_type_normal, 0);
  out->uv = cgltf_find_accessor(prim, cgltf_attribute_type_texcoord, uv_set);
  if (!out->position || out->position->type != cgltf_type_vec3 ||
      (out->normal && out->normal->type != cgltf_type_vec3) ||
      (out->uv && out->uv->type != cgltf_type_vec2) || (out->indices && out->indices->is_sparse)) {
    imp_model_damaged(m, "its points or triangles are stored in an impossible way");
    return -1;
  }
  size_t corners = out->indices ? out->indices->count : out->position->count;
  bool list = prim->type == cgltf_primitive_type_triangles;
  out->triangles = list ? corners / 3 : corners >= 3 ? corners - 2 : 0;
  // Without normals every triangle is flat, so it needs corners of its own.
  out->vertices = out->normal ? out->position->count : out->triangles * 3;
  return out->triangles ? 1 : 0;
}

static bool count_piece(imp_model *m, baking *b, const piece *p) {
  if (++b->pieces > IMP_MODEL_MAX_PRIMITIVES) return imp_model_too_large(m, "many pieces");
  b->vertices += p->vertices;
  b->indices += (uint64_t)p->triangles * 3;
  if (b->vertices > IMP_MODEL_MAX_VERTICES || b->indices > IMP_MODEL_MAX_INDICES)
    return imp_model_too_large(m, "many triangles");
  if (!b->slot[p->material]) {
    if (b->part_count == SPFX_MESH_MAX_PARTS) return imp_model_too_large(m, "many materials in one mesh");
    b->parts[b->part_count] = (spfx_mesh_part){.material = m->material_ids[p->material]};
    b->slot[p->material] = ++b->part_count;
  }
  b->parts[b->slot[p->material] - 1].index_count += (uint32_t)(p->triangles * 3);
  return true;
}

// The three corners of triangle t, as numbers of the primitive's points.
static bool corners_of(const cgltf_primitive *prim, const piece *p, size_t t, bool mirrored, size_t out[3]) {
  if (prim->type == cgltf_primitive_type_triangle_strip) {
    out[0] = t, out[1] = t + 1 + t % 2, out[2] = t + 2 - t % 2;
  } else if (prim->type == cgltf_primitive_type_triangle_fan) {
    out[0] = t + 1, out[1] = t + 2, out[2] = 0;
  } else {
    out[0] = t * 3, out[1] = t * 3 + 1, out[2] = t * 3 + 2;
  }
  for (int i = 0; i < 3; i++) {
    if (p->indices) out[i] = cgltf_accessor_read_index(p->indices, out[i]);
    if (out[i] >= p->position->count) return false;
  }
  if (mirrored) { // Keeps the front face in front.
    size_t swap = out[1];
    out[1] = out[2], out[2] = swap;
  }
  return true;
}

static bool vertex_of(const imp_model *m, const placement *at, const piece *p, size_t index,
                      spfx_mesh_vertex *out, float normal[3]) {
  float v[3] = {0}, n[3] = {0, 1, 0}, uv[2] = {0};
  *out = (spfx_mesh_vertex){0};
  if (!cgltf_accessor_read_float(p->position, index, v, 3) ||
      (p->normal && !cgltf_accessor_read_float(p->normal, index, n, 3)) ||
      (p->uv && !cgltf_accessor_read_float(p->uv, index, uv, 2)))
    return false;
  for (int i = 0; i < 3; i++) {
    out->position[i] =
        (at->m[i] * v[0] + at->m[4 + i] * v[1] + at->m[8 + i] * v[2] + at->m[12 + i]) * m->scale;
    normal[i] = at->normal[i] * n[0] + at->normal[3 + i] * n[1] + at->normal[6 + i] * n[2];
    if (!isfinite(out->position[i])) return false;
  }
  out->uv[0] = uv[0], out->uv[1] = uv[1];
  return isfinite(uv[0]) && isfinite(uv[1]);
}

static bool bad_point(const imp_model *m) {
  return imp_model_fail(m, "import.model-point", "Look for objects scaled to infinity and export again.",
                        "has a point that is not a number");
}

static void put_vertex(baking *b, uint32_t index, spfx_mesh_vertex *v, const float normal[3]) {
  float length = sqrtf(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]);
  bool usable = length > 1e-20f && isfinite(length);
  for (int i = 0; i < 3; i++)
    v->normal[i] = usable ? (int8_t)lroundf(normal[i] / length * 127) : i == 1 ? 127 : 0;
  memcpy(b->vertex_at + (size_t)index * sizeof(*v), v, sizeof(*v));
  for (int i = 0; i < 3; i++) {
    b->min[i] = fminf(b->min[i], v->position[i]);
    b->max[i] = fmaxf(b->max[i], v->position[i]);
  }
}

static void put_index(baking *b, uint32_t at, uint32_t value) {
  uint16_t narrow = (uint16_t)value;
  if (b->wide)
    memcpy(b->index_at + (size_t)at * 4, &value, 4);
  else
    memcpy(b->index_at + (size_t)at * 2, &narrow, 2);
}

static bool write_piece(imp_model *m, baking *b, const placement *at, const cgltf_primitive *prim,
                        const piece *p) {
  uint32_t first = b->next_vertex, *cursor = &b->cursor[p->material];
  b->next_vertex += (uint32_t)p->vertices;
  spfx_mesh_vertex v;
  float normal[3];
  for (size_t i = 0; p->normal && i < p->position->count; i++) {
    if (!vertex_of(m, at, p, i, &v, normal)) return bad_point(m);
    put_vertex(b, first + (uint32_t)i, &v, normal);
  }
  for (size_t t = 0; t < p->triangles; t++) {
    size_t corner[3];
    if (!corners_of(prim, p, t, at->mirrored, corner))
      return imp_model_damaged(m, "a triangle uses a point that does not exist");
    if (p->normal) {
      for (int i = 0; i < 3; i++) put_index(b, (*cursor)++, first + (uint32_t)corner[i]);
      continue;
    }
    spfx_mesh_vertex flat[3];
    for (int i = 0; i < 3; i++)
      if (!vertex_of(m, at, p, corner[i], &flat[i], normal)) return bad_point(m);
    float u[3], w[3];
    for (int i = 0; i < 3; i++) {
      u[i] = flat[1].position[i] - flat[0].position[i];
      w[i] = flat[2].position[i] - flat[0].position[i];
    }
    cross(u, w, normal);
    for (int i = 0; i < 3; i++) {
      uint32_t index = first + (uint32_t)(t * 3) + (uint32_t)i;
      put_vertex(b, index, &flat[i], normal);
      put_index(b, (*cursor)++, index);
    }
  }
  return true;
}

// Visits every drawable primitive of the objects, counting them and then writing them.
static bool bake_pass(imp_model *m, baking *b, const cgltf_node *const *nodes, size_t count, bool write) {
  size_t visited = 0;
  for (size_t n = 0; n < count; n++) {
    const cgltf_mesh *mesh = nodes[n]->mesh;
    placement at = write ? place(nodes[n]) : (placement){0};
    // Bounds the walk even over meshes that draw nothing.
    visited += mesh->primitives_count + 1;
    if (visited > (size_t)IMP_MODEL_MAX_PRIMITIVES + IMP_MODEL_MAX_NODES)
      return imp_model_too_large(m, "many pieces");
    for (size_t i = 0; i < mesh->primitives_count; i++) {
      piece p;
      int drawn = piece_of(m, &mesh->primitives[i], &p);
      if (drawn < 0) return false;
      if (!drawn) continue;
      if (write ? !write_piece(m, b, &at, &mesh->primitives[i], &p) : !count_piece(m, b, &p)) return false;
    }
  }
  return true;
}

// Writes the payload of the objects' meshes as they stand in the model, one part per material. *drawn is
// false, and nothing is sent, if they hold no triangles.
static bool bake(imp_model *m, const char *part, const cgltf_node *const *nodes, size_t count, bool *drawn) {
  size_t materials = m->data->materials_count + 1;
  bas_arena_mark mark = bas_arena_save(&m->arena);
  baking b = {.cursor = BAS_ARENA_ARRAY(&m->arena, uint32_t, materials),
              .slot = BAS_ARENA_ARRAY(&m->arena, uint32_t, materials),
              .min = {INFINITY, INFINITY, INFINITY},
              .max = {-INFINITY, -INFINITY, -INFINITY}};
  bool good = bake_pass(m, &b, nodes, count, false);
  *drawn = good && b.part_count;
  if (!*drawn) {
    bas_arena_restore(&m->arena, mark);
    return good;
  }
  b.wide = b.vertices > 65536;
  spfx_mesh_payload head = {.vertex_count = (uint32_t)b.vertices,
                            .index_count = (uint32_t)b.indices,
                            .part_count = b.part_count,
                            .parts_offset = sizeof(head)};
  head.vertices_offset = head.parts_offset + b.part_count * (uint32_t)sizeof(spfx_mesh_part);
  head.indices_offset = head.vertices_offset + head.vertex_count * (uint32_t)sizeof(spfx_mesh_vertex);
  size_t size = head.indices_offset + (size_t)head.index_count * (b.wide ? 4 : 2);
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  uint8_t *payload = bas_alloc_zero(heap, size);
  b.vertex_at = payload + head.vertices_offset;
  b.index_at = payload + head.indices_offset;
  uint32_t next = 0;
  for (uint32_t i = 0; i < b.part_count; i++) {
    b.parts[i].first_index = next;
    next += b.parts[i].index_count;
  }
  for (size_t i = 0; i < materials; i++)
    if (b.slot[i]) b.cursor[i] = b.parts[b.slot[i] - 1].first_index;
  good = bake_pass(m, &b, nodes, count, true);
  if (good) {
    memcpy(head.min, b.min, sizeof(head.min));
    memcpy(head.max, b.max, sizeof(head.max));
    memcpy(payload, &head, sizeof(head));
    memcpy(payload + head.parts_offset, b.parts, b.part_count * sizeof(spfx_mesh_part));
    for (uint32_t i = 0; i < b.part_count; i++)
      if (b.parts[i].material.value) m->io->needs(m->io->user, b.parts[i].material);
    good = m->io->emit(m->io->user, part, SPFX_BLOB_MESH, SPFX_MESH_LAYOUT, (spfx_bytes){payload, size});
  }
  bas_free(heap, payload, size);
  bas_arena_restore(&m->arena, mark);
  return good;
}

// The objects of the file's scene that show a mesh, in file order.
static size_t shown_nodes(imp_model *m, const cgltf_node **out) {
  const cgltf_data *d = m->data;
  const cgltf_scene *scene = d->scene ? d->scene : d->scenes_count ? &d->scenes[0] : NULL;
  uint8_t *root = bas_arena_alloc_zero(&m->arena, d->nodes_count + 1);
  for (size_t i = 0; scene && i < scene->nodes_count; i++) root[scene->nodes[i] - d->nodes] = 1;
  size_t count = 0;
  for (size_t i = 0; i < d->nodes_count; i++) {
    const cgltf_node *top = &d->nodes[i];
    while (top->parent) top = top->parent;
    if (d->nodes[i].mesh && (!scene || root[top - d->nodes])) out[count++] = &d->nodes[i];
  }
  return count;
}

// Adds what the shown meshes will need to the model's memory. Every mesh is baked on its own and once more as
// part of the whole.
static bool count_shapes(imp_model *m, const imp_model_meshes *plan) {
  uint64_t vertices = 0, indices = 0;
  size_t visited = 0;
  for (size_t n = 0; n < plan->count; n++) {
    const cgltf_mesh *mesh = plan->shown[n]->mesh;
    const char *name = plan->names[mesh - m->data->meshes];
    snprintf(m->subject, sizeof(m->subject), "mesh \"%s\"", strchr(name, '/') + 1);
    visited += mesh->primitives_count + 1;
    if (visited > (size_t)IMP_MODEL_MAX_PRIMITIVES + IMP_MODEL_MAX_NODES)
      return imp_model_too_large(m, "many pieces");
    for (size_t i = 0; i < mesh->primitives_count; i++) {
      piece p;
      int drawn = piece_of(m, &mesh->primitives[i], &p);
      if (drawn < 0) return false;
      if (!drawn) continue;
      vertices += p.vertices;
      indices += (uint64_t)p.triangles * 3;
      if (vertices <= IMP_MODEL_MAX_VERTICES && indices <= IMP_MODEL_MAX_INDICES) continue;
      m->subject[0] = 0;
      return imp_model_too_large(m, "many triangles");
    }
  }
  m->subject[0] = 0;
  return imp_model_reserve(m, 2 * (vertices * sizeof(spfx_mesh_vertex) + indices * sizeof(uint32_t)));
}

bool imp_model_plan_meshes(imp_model *m) {
  const cgltf_data *d = m->data;
  imp_model_meshes *plan = &m->meshes;
  plan->shown = BAS_ARENA_ARRAY(&m->arena, const cgltf_node *, d->nodes_count + 1);
  plan->grouped = BAS_ARENA_ARRAY(&m->arena, const cgltf_node *, d->nodes_count + 1);
  plan->names = BAS_ARENA_ARRAY(&m->arena, const char *, d->meshes_count + 1);
  size_t *start = plan->start = BAS_ARENA_ARRAY(&m->arena, size_t, d->meshes_count + 2);
  plan->count = shown_nodes(m, plan->shown);
  for (size_t i = 0; i < plan->count; i++) start[plan->shown[i]->mesh - d->meshes + 2]++;
  for (size_t i = 2; i < d->meshes_count + 2; i++) start[i] += start[i - 1];
  for (size_t i = 0; i < plan->count; i++)
    plan->grouped[start[plan->shown[i]->mesh - d->meshes + 1]++] = plan->shown[i];
  for (size_t i = 0; i < d->meshes_count; i++) {
    if (start[i + 1] == start[i]) continue;
    char part[IMP_MODEL_PART_SIZE];
    const char *name = d->meshes[i].name ? d->meshes[i].name : plan->grouped[start[i]]->name;
    imp_model_part_name(m, "mesh", "mesh", name, i, part);
    plan->names[i] = bas_arena_strdup(&m->arena, bas_str(part));
  }
  return count_shapes(m, plan);
}

bool imp_model_cook_meshes(imp_model *m) {
  const imp_model_meshes *plan = &m->meshes;
  bool any = false, drawn = false;
  for (size_t i = 0; i < m->data->meshes_count; i++) {
    const char *part = plan->names[i];
    if (!part) continue;
    snprintf(m->subject, sizeof(m->subject), "mesh \"%s\"", strchr(part, '/') + 1);
    size_t first = plan->start[i], objects = plan->start[i + 1] - first;
    if (!bake(m, part, plan->grouped + first, objects, &drawn)) return false;
    if (!drawn)
      imp_model_warn(m, "import.model-no-triangles", "Remove it, or give it faces.",
                     "has no triangles, so it is left out");
    any |= drawn;
  }
  m->subject[0] = 0;
  if (!any)
    return imp_model_fail(m, "import.model-empty", "Export a model that holds at least one mesh.",
                          "has nothing to draw");
  return bake(m, NULL, plan->shown, plan->count, &drawn);
}
