// Feeds arbitrary bytes to the reader of compiled shaders. A failure must be explained once, and whatever a
// container that opened hands out must lie inside it.
#include "gfx/gfx.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

static void count_report(void *user, const spfx_diag *diag) {
  if (diag->code && diag->message && diag->message[0]) ++*(int *)user;
}

static void check_code(const gfx_stage_code *code, const uint8_t *data, size_t size, bool source) {
  const uint8_t *at = code->code;
  if (at < data || at >= data + size || !code->bytes || code->bytes > (size_t)(data + size - at))
    __builtin_trap();
  if (source ? strlen(code->code) + 1 != code->bytes : (uintptr_t)at % 4 || code->bytes % 4) __builtin_trap();
  if (code->uniform_count > SPFX_SHADER_UNIFORM_SLOTS || code->texture_count > SPFX_SHADER_MAX_TEXTURES)
    __builtin_trap();
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  int reports = 0;
  gfx_container container;
  bool ok = gfx_container_open(data, size, (spfx_diag_sink){count_report, &reports}, &container);
  if (ok != (reports == 0) || reports > 1 || ok != (container.bytes != NULL)) __builtin_trap();
  // Without `ok` the container is empty, and asking it must still be safe.
  for (int geometry = 0; geometry <= SPFX_SHADER_GEOMETRY_SKINNED; geometry++)
    for (int pass = 0; pass <= SPFX_SHADER_PASS_SHADOW; pass++)
      for (uint32_t flags = 0; flags <= SPFX_SHADER_VARIANT_CUTOUT; flags++)
        for (int target = SPFX_SHADER_TARGET_NONE; target <= SPFX_SHADER_TARGET_ESSL300; target++) {
          gfx_shader_desc desc;
          if (!gfx_container_variant(&container, (spfx_shader_geometry)geometry, (spfx_shader_pass)pass,
                                     flags, (spfx_shader_target)target, &desc))
            continue;
          if (!ok) __builtin_trap();
          bool source = target != SPFX_SHADER_TARGET_SPIRV;
          check_code(&desc.vertex, data, size, source);
          if (desc.fragment.code) check_code(&desc.fragment, data, size, source);
        }
  return 0;
}
