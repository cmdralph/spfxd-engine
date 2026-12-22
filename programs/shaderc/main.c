// Cooks shaders while the engine builds:
//
//   shaderc --languages msl,glsl410 --modules shaders --out build/gen/engine_shaders shaders/sprite.slang ...
//
// writes build/gen/engine_shaders.c and .h, which hold one container (spfx/shader_format.h) per shader. The
// output appears only when every shader is fine.
#include <SDL3/SDL.h>
#include <stdio.h>

#include "shader/cook.h"

typedef struct {
  const char *modules, *out;
  uint32_t targets;
  char **inputs;
  int input_count;
} options;

typedef struct {
  bas_arena *arena;
  const char *modules;
  size_t folder_length; // Of the shader's folder in its path, with the separator.
  const char *shader;
} disk;

static bool fail(const char *path, const char *hint, const char *format, ...) SPFX_PRINTF(3, 4);
static bool fail(const char *path, const char *hint, const char *format, ...) {
  char message[1024];
  va_list args;
  va_start(args, format);
  vsnprintf(message, sizeof(message), format, args);
  va_end(args);
  bas_report((spfx_diag_sink){0}, (spfx_diag){.path = path, .hint = hint}, "%s", message);
  return false;
}

static bool load(bas_arena *arena, const char *path, spfx_str *text) {
  size_t size = 0;
  char *data = SDL_LoadFile(path, &size);
  if (!data) return false;
  *text = (spfx_str){bas_arena_strdup(arena, (spfx_str){data, size}), size};
  SDL_free(data);
  return true;
}

// Slang asks for an import beside the shader. The engine's modules come first, so that nothing can take the
// place of "spfx", then files in the shader's own folder. Nothing outside these two exists.
static bool read_file(void *user, const char *path, spfx_str *text) {
  const disk *d = user;
  if (strncmp(path, d->shader, d->folder_length) != 0) return false;
  const char *name = path + d->folder_length;
  if (!name[0] || name[0] == '/' || strstr(name, "..") || strpbrk(name, "\\:")) return false;
  return load(d->arena, bas_arena_printf(d->arena, "%s/%s", d->modules, name), text) ||
         load(d->arena, path, text);
}

static size_t folder_length(const char *path) {
  size_t length = 0;
  for (size_t i = 0; path[i]; i++)
    if (path[i] == '/' || path[i] == '\\') length = i + 1;
  return length;
}

// "shaders/sprite.slang" is "sprite", which becomes part of a C name. NULL if it can't.
static const char *shader_name(bas_arena *arena, const char *path) {
  const char *file = path + folder_length(path);
  size_t n = strspn(file, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_");
  return n && !strcmp(file + n, ".slang") ? bas_arena_strdup(arena, (spfx_str){file, n}) : NULL;
}

static bool mentions(spfx_str text, const char *word) {
  size_t n = strlen(word);
  for (size_t i = 0; i + n <= text.len; i++)
    if (!memcmp(text.ptr + i, word, n)) return true;
  return false;
}

// A shader's file name says which vertex layout feeds it. It has a cutout variant if it asks for the macro.
static int find_variants(const char *name, spfx_str source, shd_variant out[2]) {
  spfx_shader_geometry geometry = !strcmp(name, "sprite") ? SPFX_SHADER_GEOMETRY_SPRITE
                                  : !strcmp(name, "mesh") ? SPFX_SHADER_GEOMETRY_MESH
                                                          : SPFX_SHADER_GEOMETRY_CUSTOM;
  out[0] = (shd_variant){geometry, SPFX_SHADER_PASS_COLOR, 0};
  out[1] = (shd_variant){geometry, SPFX_SHADER_PASS_COLOR, SPFX_SHADER_VARIANT_CUTOUT};
  return mentions(source, "SPFX_CUTOUT") ? 2 : 1;
}

static bool parse_languages(const char *list, uint32_t *targets) {
  static const char *const names[] = {[SPFX_SHADER_TARGET_SPIRV] = "spirv",
                                      [SPFX_SHADER_TARGET_MSL] = "msl",
                                      [SPFX_SHADER_TARGET_GLSL410] = "glsl410",
                                      [SPFX_SHADER_TARGET_ESSL300] = "essl300"};
  while (true) {
    size_t n = strcspn(list, ",");
    int found = 0;
    for (int t = SPFX_SHADER_TARGET_SPIRV; t <= SPFX_SHADER_TARGET_ESSL300; t++)
      if (strlen(names[t]) == n && !memcmp(names[t], list, n)) found = t;
    if (!found)
      return fail(NULL, "The languages are spirv, msl, glsl410 and essl300, with commas between them.",
                  "\"%.*s\" isn't a shader language.", (int)n, list);
    *targets |= 1u << found;
    if (!list[n]) return true;
    list += n + 1;
  }
}

static bool parse(int argc, char **argv, options *o) {
  static const char usage[] =
      "Usage: shaderc --languages <list> --modules <folder> --out <path> <file.slang>...";
  int at = 1;
  for (; at < argc && !strncmp(argv[at], "--", 2); at += 2) {
    const char *value = at + 1 < argc ? argv[at + 1] : NULL;
    if (value && !strcmp(argv[at], "--languages")) {
      if (!parse_languages(value, &o->targets)) return false;
    } else if (value && !strcmp(argv[at], "--modules")) {
      o->modules = value;
    } else if (value && !strcmp(argv[at], "--out")) {
      o->out = value;
    } else {
      return fail(NULL, usage, value ? "There's no option %s." : "%s needs a value.", argv[at]);
    }
  }
  o->inputs = argv + at;
  o->input_count = argc - at;
  if (!o->targets || !o->modules || !o->out || o->input_count <= 0)
    return fail(NULL, usage, "Something is missing on the command line.");
  return true;
}

static bool print_bytes(SDL_IOStream *file, const char *name, const shd_cooked *c) {
  // The reader needs the alignment, and SPIR-V is handed on as 32-bit words.
  bool ok = SDL_IOprintf(file, "\n_Alignas(16) const unsigned char spfx_shader_%s[] = {", name) > 0;
  char line[128];
  size_t used = 0;
  for (size_t i = 0; ok && i < c->size; i++) {
    used += (size_t)snprintf(line + used, sizeof(line) - used, "%s%u,", i % 24 ? "" : "\n", c->bytes[i]);
    if (i % 24 != 23 && i + 1 != c->size) continue;
    ok = SDL_WriteIO(file, line, used) == used;
    used = 0;
  }
  return ok && SDL_IOprintf(file, "\n};\nconst size_t spfx_shader_%s_size = sizeof(spfx_shader_%s);\n", name,
                            name) > 0;
}

// Writes beside the target and then renames, so that an interrupted build leaves no half file.
static bool write_file(bas_arena *arena, const char *path, const char *header, const char *const *names,
                       const shd_cooked *cooked, int count) {
  const char *part = bas_arena_printf(arena, "%s.part", path);
  SDL_IOStream *file = SDL_IOFromFile(part, "wb");
  bool ok = file && SDL_IOprintf(file, "// Written by shaderc from the shaders. Don't edit.\n") > 0;
  if (header) {
    ok = ok && SDL_IOprintf(file, "#include \"%s\"\n", header) > 0;
    for (int i = 0; ok && i < count; i++) ok = print_bytes(file, names[i], &cooked[i]);
  } else {
    ok = ok && SDL_IOprintf(file, "#pragma once\n#include <stddef.h>\n") > 0;
    for (int i = 0; ok && i < count; i++)
      ok = SDL_IOprintf(file,
                        "\nextern const unsigned char spfx_shader_%s[];\n"
                        "extern const size_t spfx_shader_%s_size;\n",
                        names[i], names[i]) > 0;
  }
  if (file) ok = SDL_CloseIO(file) && ok;
  if (ok && SDL_RenamePath(part, path)) return true;
  fail(path, NULL, "The file can't be written: %s.", SDL_GetError());
  SDL_RemovePath(part);
  return false;
}

static bool cook_all(bas_arena *arena, const options *o, const char **names, shd_cooked *cooked) {
  shd_slang *slang = shd_slang_open((spfx_allocator){0}, (spfx_diag_sink){0});
  bool ok = slang != NULL;
  for (int i = 0; slang && i < o->input_count; i++) {
    const char *path = o->inputs[i];
    spfx_str source;
    names[i] = shader_name(arena, path);
    if (!names[i]) {
      ok = fail(path, "Use letters, digits and _, and end the name in .slang.",
                "The file name can't be part of a C name.");
      continue;
    }
    for (int k = 0; k < i; k++)
      if (names[k] && !strcmp(names[k], names[i]))
        ok = fail(path, "Rename one of them.", "%s has the same name.", o->inputs[k]);
    if (!load(arena, path, &source)) {
      ok = fail(path, NULL, "The file can't be read: %s.", SDL_GetError());
      continue;
    }
    disk d = {arena, o->modules, folder_length(path), path};
    shd_variant variants[2];
    shd_cook_desc desc = {.path = path,
                          .source = source,
                          .variants = variants,
                          .variant_count = find_variants(names[i], source, variants),
                          .targets = o->targets,
                          .reader = {read_file, &d}};
    // Carry on after a mistake, so that one build shows the mistakes of all shaders.
    ok = shd_cook(slang, (spfx_allocator){0}, &desc, &cooked[i]) && ok;
  }
  shd_slang_close(slang);
  return ok;
}

int main(int argc, char **argv) {
  options o = {0};
  if (!parse(argc, argv, &o)) return 2;
  bas_arena arena;
  bas_arena_init(&arena, bas_allocator_or_default((spfx_allocator){0}), 0);
  const char **names = BAS_ARENA_ARRAY(&arena, const char *, o.input_count);
  shd_cooked *cooked = BAS_ARENA_ARRAY(&arena, shd_cooked, o.input_count);
  bool ok = cook_all(&arena, &o, names, cooked);
  if (ok) {
    size_t folder = folder_length(o.out);
    const char *header = bas_arena_printf(&arena, "%s.h", o.out);
    if (folder > 1) SDL_CreateDirectory(bas_arena_strdup(&arena, (spfx_str){o.out, folder - 1}));
    ok = write_file(&arena, bas_arena_printf(&arena, "%s.c", o.out), header + folder, names, cooked,
                    o.input_count) &&
         write_file(&arena, header, NULL, names, cooked, o.input_count);
  }
  for (int i = 0; i < o.input_count; i++) shd_cooked_free((spfx_allocator){0}, &cooked[i]);
  bas_arena_free(&arena);
  return ok ? 0 : 1;
}
