// Translates SPIR-V to Metal and OpenGL source with SPIRV-Cross.
#include "shader/cook.h"

#include <spirv_cross_c.h>
#include <stdio.h>

typedef struct {
  spvc_compiler_option option;
  unsigned value;
} setting;

static const setting metal[] = {
    {SPVC_COMPILER_OPTION_MSL_VERSION, SPVC_MAKE_MSL_VERSION(2, 1, 0)},
    // Metal's indices are then our binding numbers, which is what SDL expects.
    {SPVC_COMPILER_OPTION_MSL_ENABLE_DECORATION_BINDING, 1},
};

// OpenGL's depth runs from -1 to 1 and its images start at the bottom. With the first two, everything else
// about a picture is the same as on the other systems (docs/modules/graphics.md, "Coordinates").
static const setting any_gl[] = {
    {SPVC_COMPILER_OPTION_FIXUP_DEPTH_CONVENTION, 1},
    {SPVC_COMPILER_OPTION_FLIP_VERTEX_Y, 1},
    {SPVC_COMPILER_OPTION_GLSL_ENABLE_420PACK_EXTENSION, 0},
    // Otherwise every min, max and clamp gets several isnan() tests around it, which costs far too much per
    // pixel.
    {SPVC_COMPILER_OPTION_RELAX_NAN_CHECKS, 1},
};

static const setting desktop_gl[] = {
    {SPVC_COMPILER_OPTION_GLSL_VERSION, 410},
    {SPVC_COMPILER_OPTION_GLSL_ES, 0},
};

static const setting embedded_gl[] = {
    {SPVC_COMPILER_OPTION_GLSL_VERSION, 300},
    {SPVC_COMPILER_OPTION_GLSL_ES, 1},
    // A constant buffer that both stages read must have the same precision in both.
    {SPVC_COMPILER_OPTION_GLSL_ES_DEFAULT_FLOAT_PRECISION_HIGHP, 1},
    {SPVC_COMPILER_OPTION_GLSL_ES_DEFAULT_INT_PRECISION_HIGHP, 1},
};

static bool apply(spvc_compiler_options options, const setting *settings, int count) {
  for (int i = 0; i < count; i++) {
    spvc_compiler_option option = settings[i].option;
    bool number = option == SPVC_COMPILER_OPTION_MSL_VERSION || option == SPVC_COMPILER_OPTION_GLSL_VERSION;
    spvc_result result =
        number ? spvc_compiler_options_set_uint(options, option, settings[i].value)
               : spvc_compiler_options_set_bool(options, option, settings[i].value ? SPVC_TRUE : SPVC_FALSE);
    if (result != SPVC_SUCCESS) return false;
  }
  return true;
}

static bool configure(spvc_compiler compiler, spfx_shader_target target) {
  spvc_compiler_options options;
  if (spvc_compiler_create_compiler_options(compiler, &options) != SPVC_SUCCESS) return false;
  bool ok = false;
  if (target == SPFX_SHADER_TARGET_MSL)
    ok = apply(options, metal, BAS_COUNT(metal));
  else if (apply(options, any_gl, BAS_COUNT(any_gl)))
    ok = target == SPFX_SHADER_TARGET_ESSL300 ? apply(options, embedded_gl, BAS_COUNT(embedded_gl))
                                              : apply(options, desktop_gl, BAS_COUNT(desktop_gl));
  return ok && spvc_compiler_install_compiler_options(compiler, options) == SPVC_SUCCESS;
}

// Names every resource of one type after the number in one of its decorations.
static bool rename_all(spvc_compiler compiler, spvc_resources resources, spvc_resource_type type,
                       const char *prefix, SpvDecoration number) {
  const spvc_reflected_resource *items;
  size_t count;
  if (spvc_resources_get_resource_list_for_type(resources, type, &items, &count) != SPVC_SUCCESS)
    return false;
  for (size_t i = 0; i < count; i++) {
    char name[32];
    snprintf(name, sizeof(name), "%s%u", prefix, spvc_compiler_get_decoration(compiler, items[i].id, number));
    spvc_compiler_set_name(compiler, items[i].id, name);
    // A constant buffer is declared under the name of its type, but several can share a type. Without that
    // name, SPIRV-Cross takes the one of the buffer itself.
    if (type == SPVC_RESOURCE_TYPE_UNIFORM_BUFFER)
      spvc_compiler_set_name(compiler, items[i].base_type_id, "");
  }
  return true;
}

// OpenGL 4.1 has no binding numbers and OpenGL ES 3.0 connects the stages by name, so names carry the
// numbers.
static bool rename_for_gl(spvc_compiler compiler, shd_stage stage) {
  bool vertex = stage == SHD_VERTEX;
  spvc_resources resources;
  return spvc_compiler_create_shader_resources(compiler, &resources) == SPVC_SUCCESS &&
         rename_all(compiler, resources, SPVC_RESOURCE_TYPE_UNIFORM_BUFFER, "spfx_u", SpvDecorationBinding) &&
         rename_all(compiler, resources, SPVC_RESOURCE_TYPE_SAMPLED_IMAGE, vertex ? "spfx_v" : "spfx_f",
                    SpvDecorationBinding) &&
         rename_all(compiler, resources,
                    vertex ? SPVC_RESOURCE_TYPE_STAGE_OUTPUT : SPVC_RESOURCE_TYPE_STAGE_INPUT, "spfx_io",
                    SpvDecorationLocation);
}

const char *shd_cross(bas_arena *arena, const shd_sources *sources, const shd_unit *unit,
                      spfx_shader_target target) {
  bool msl = target == SPFX_SHADER_TARGET_MSL;
  spvc_context context = NULL;
  spvc_parsed_ir ir;
  spvc_compiler compiler;
  const char *text = NULL, *out = NULL;
  if (spvc_context_create(&context) == SPVC_SUCCESS &&
      spvc_context_parse_spirv(context, unit->code, unit->words, &ir) == SPVC_SUCCESS &&
      spvc_context_create_compiler(context, msl ? SPVC_BACKEND_MSL : SPVC_BACKEND_GLSL, ir,
                                   SPVC_CAPTURE_MODE_TAKE_OWNERSHIP, &compiler) == SPVC_SUCCESS &&
      configure(compiler, target) && (msl || rename_for_gl(compiler, unit->stage)) &&
      spvc_compiler_compile(compiler, &text) == SPVC_SUCCESS)
    out = bas_arena_strdup(arena, bas_str(text));
  else
    shd_refuse(sources, unit->stage == SHD_VERTEX ? SHD_VERTEX_ENTRY : SHD_FRAGMENT_ENTRY, NULL,
               "The shader can't be translated to %s: %s.",
               msl                                    ? "Metal"
               : target == SPFX_SHADER_TARGET_ESSL300 ? "OpenGL ES 3.0"
                                                      : "OpenGL 4.1",
               context ? spvc_context_get_last_error_string(context) : "out of memory");
  if (context) spvc_context_destroy(context);
  return out;
}
