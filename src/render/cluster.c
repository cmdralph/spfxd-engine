#include "render/render.h"

enum { TILES_X = RND_CLUSTERS_X, TILES_Y = RND_CLUSTERS_Y };

// Cells and light reach are widened by this much, so a pixel the shader rounds into a neighbouring cell
// still finds its light.
#define SLACK 1e-4f

// A light as the grid sees it: across, up, and the distance ahead of the camera.
typedef struct reach {
  float x, y, depth, radius_squared;
  uint32_t number;
} reach;

// A light that reaches the current slice or row, and what is left of its squared radius there.
typedef struct candidate {
  const reach *light;
  float left;
} candidate;

void rnd_cluster_slices(const rnd_cluster_grid *grid, float *scale, float *bias) {
  *scale = *bias = 0.0f;
  if (grid->slices <= 1 || !(grid->near_plane > 0.0f) || !(grid->far_plane > grid->near_plane)) return;
  float range = logf(grid->far_plane) - logf(grid->near_plane);
  *scale = (float)grid->slices / range;
  *bias = -logf(grid->near_plane) * *scale;
}

// The distance from a point to the interval [lo, hi].
static float outside(float value, float lo, float hi) {
  return value < lo ? lo - value : value > hi ? value - hi : 0.0f;
}

// The view-space extent of the tile between two clip coordinates, over a range of depths.
static void extent(float ndc_lo, float ndc_hi, float scale, float near_depth, float far_depth,
                   bool orthographic, float *lo, float *hi) {
  if (orthographic) {
    *lo = ndc_lo / scale;
    *hi = ndc_hi / scale;
    return;
  }
  *lo = spfx_min(ndc_lo * near_depth, ndc_lo * far_depth) / scale;
  *hi = spfx_max(ndc_hi * near_depth, ndc_hi * far_depth) / scale;
}

// Puts the lights into view space, leaving out any that cannot reach anything.
static uint32_t view_lights(const rnd_cluster_grid *grid, const rnd_gpu_light *lights, uint32_t count,
                            reach *out) {
  const float *v = grid->view.m;
  uint32_t n = 0;
  for (uint32_t i = 0; i < count; i++) {
    const float *p = lights[i].position;
    float range = lights[i].range;
    float x = v[0] * p[0] + v[4] * p[1] + v[8] * p[2] + v[12];
    float y = v[1] * p[0] + v[5] * p[1] + v[9] * p[2] + v[13];
    float z = v[2] * p[0] + v[6] * p[1] + v[10] * p[2] + v[14];
    if (!(range > 0.0f) || !isfinite(range) || !isfinite(x) || !isfinite(y) || !isfinite(z)) continue;
    // Rounding grows with the distance from the camera. It is capped, or a light absurdly far away would
    // swell until it reached everything.
    float rounding = spfx_min(1e-6f * (fabsf(x) + fabsf(y) + fabsf(z)), range * 0.01f);
    float radius = range * (1.0f + SLACK) + rounding;
    out[n++] = (reach){x, y, -z, radius * radius, i};
  }
  return n;
}

// A projection or depth range that makes no sense leaves every cell empty.
static bool usable_grid(const rnd_cluster_grid *grid) {
  if (!(grid->proj_x > 0.0f) || !(grid->proj_y > 0.0f) || !isfinite(grid->proj_x) || !isfinite(grid->proj_y))
    return false;
  return grid->flat ||
         (grid->near_plane > 0.0f && grid->far_plane > grid->near_plane && isfinite(grid->far_plane));
}

uint32_t rnd_cluster_build(const rnd_cluster_grid *grid, const rnd_gpu_light *lights, uint32_t light_count,
                           float (*cells)[4], float *indices, uint32_t index_capacity, uint32_t first_index,
                           uint32_t *dropped) {
  uint32_t taken = light_count < RND_MAX_LIGHTS ? light_count : RND_MAX_LIGHTS;
  uint32_t slices = grid->flat || grid->slices < 1 ? 1 : grid->slices;
  if (slices > RND_CLUSTERS_Z) slices = RND_CLUSTERS_Z;
  bool orthographic = grid->flat || grid->orthographic;
  bool usable = usable_grid(grid);

  reach seen[RND_MAX_LIGHTS];
  uint32_t seen_count = usable ? view_lights(grid, lights, taken, seen) : 0;
  bool lost[RND_MAX_LIGHTS] = {false};
  uint32_t written = 0;

  for (uint32_t k = 0; k < slices; k++) {
    float near_depth = grid->near_plane, far_depth = grid->far_plane;
    if (slices > 1 && usable) {
      float ratio = grid->far_plane / grid->near_plane;
      near_depth = grid->near_plane * powf(ratio, (float)k / (float)slices);
      far_depth = grid->near_plane * powf(ratio, (float)(k + 1) / (float)slices);
    }
    near_depth *= 1.0f - SLACK;
    far_depth *= 1.0f + SLACK;

    candidate in_slice[RND_MAX_LIGHTS];
    uint32_t slice_count = 0;
    for (uint32_t i = 0; i < seen_count; i++) {
      float d = grid->flat ? 0.0f : outside(seen[i].depth, near_depth, far_depth);
      float left = seen[i].radius_squared - d * d;
      if (left >= 0.0f) in_slice[slice_count++] = (candidate){&seen[i], left};
    }

    for (uint32_t j = 0; j < TILES_Y; j++) {
      // Row 0 is the top of the view, where clip y is +1.
      float top = 1.0f - 2.0f * (float)j / (float)TILES_Y + SLACK;
      float bottom = 1.0f - 2.0f * (float)(j + 1) / (float)TILES_Y - SLACK;
      float y_lo = 0.0f, y_hi = 0.0f;
      if (usable) extent(bottom, top, grid->proj_y, near_depth, far_depth, orthographic, &y_lo, &y_hi);
      candidate in_row[RND_MAX_LIGHTS];
      uint32_t row_count = 0;
      for (uint32_t c = 0; c < slice_count; c++) {
        float d = outside(in_slice[c].light->y, y_lo, y_hi);
        float left = in_slice[c].left - d * d;
        if (left >= 0.0f) in_row[row_count++] = (candidate){in_slice[c].light, left};
      }

      for (uint32_t i = 0; i < TILES_X; i++) {
        float left_edge = -1.0f + 2.0f * (float)i / (float)TILES_X - SLACK;
        float right_edge = -1.0f + 2.0f * (float)(i + 1) / (float)TILES_X + SLACK;
        float x_lo = 0.0f, x_hi = 0.0f;
        if (usable)
          extent(left_edge, right_edge, grid->proj_x, near_depth, far_depth, orthographic, &x_lo, &x_hi);
        uint32_t first = written;
        for (uint32_t c = 0; c < row_count; c++) {
          float d = outside(in_row[c].light->x, x_lo, x_hi);
          if (!(d * d <= in_row[c].left)) continue;
          if (written - first < RND_MAX_LIGHTS_PER_CLUSTER && written < index_capacity)
            indices[written++] = (float)in_row[c].light->number;
          else
            lost[in_row[c].light->number] = true;
        }
        float *cell = cells[i + TILES_X * (j + TILES_Y * k)];
        cell[0] = (float)(first_index + first);
        cell[1] = (float)(written - first);
        cell[2] = cell[3] = 0.0f;
      }
    }
  }

  uint32_t lost_count = light_count - taken;
  for (uint32_t i = 0; i < taken; i++) lost_count += lost[i];
  *dropped = lost_count;
  return written;
}
