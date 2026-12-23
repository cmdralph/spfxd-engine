// Installed fonts on Linux, through fontconfig. It's loaded while running, so a game also starts on a system
// that doesn't have it; then only bundled and added fonts are used.
#include "text/txt_internal.h"

#include <dlfcn.h>

// The part of fontconfig's stable interface used here, declared by hand so that building needs no headers.
typedef struct FcConfig FcConfig;
typedef struct FcPattern FcPattern;
typedef struct FcCharSet FcCharSet;
typedef struct FcFontSet {
  int nfont, sfont;
  FcPattern **fonts;
} FcFontSet;
enum { FC_RESULT_MATCH = 0, FC_MATCH_PATTERN = 0, FC_MONO = 100 };

#define FC_FUNCTIONS(X)                                                                                      \
  X(FcConfig *, FcInitLoadConfigAndFonts, (void))                                                            \
  X(void, FcConfigDestroy, (FcConfig *))                                                                     \
  X(int, FcConfigSubstitute, (FcConfig *, FcPattern *, int))                                                 \
  X(void, FcDefaultSubstitute, (FcPattern *))                                                                \
  X(FcPattern *, FcPatternCreate, (void))                                                                    \
  X(void, FcPatternDestroy, (FcPattern *))                                                                   \
  X(int, FcPatternAddString, (FcPattern *, const char *, const unsigned char *))                             \
  X(int, FcPatternAddInteger, (FcPattern *, const char *, int))                                              \
  X(int, FcPatternAddBool, (FcPattern *, const char *, int))                                                 \
  X(int, FcPatternAddCharSet, (FcPattern *, const char *, const FcCharSet *))                                \
  X(int, FcPatternGetString, (const FcPattern *, const char *, int, unsigned char **))                       \
  X(int, FcPatternGetInteger, (const FcPattern *, const char *, int, int *))                                 \
  X(int, FcPatternGetCharSet, (const FcPattern *, const char *, int, FcCharSet **))                          \
  X(FcCharSet *, FcCharSetCreate, (void))                                                                    \
  X(int, FcCharSetAddChar, (FcCharSet *, uint32_t))                                                          \
  X(int, FcCharSetHasChar, (const FcCharSet *, uint32_t))                                                    \
  X(void, FcCharSetDestroy, (FcCharSet *))                                                                   \
  X(FcFontSet *, FcFontSort, (FcConfig *, FcPattern *, int, FcCharSet **, int *))                            \
  X(void, FcFontSetDestroy, (FcFontSet *))

typedef struct fontconfig {
  spfx_allocator allocator;
  void *library; // Never closed once used.
  FcConfig *config;
#define X(result, name, args) result(*name) args;
  FC_FUNCTIONS(X)
#undef X
} fontconfig;

static int weight_to_fontconfig(uint16_t weight) {
  static const int scale[] = {0, 40, 50, 80, 100, 180, 200, 205, 210};
  int step = BAS_MAX(1, BAS_MIN(9, (weight + 50) / 100));
  return scale[step - 1];
}

static bool describe(const fontconfig *fc, const FcPattern *font, txt_face_ref *out) {
  unsigned char *file = NULL;
  int index = 0;
  if (fc->FcPatternGetString(font, "file", 0, &file) != FC_RESULT_MATCH || !file) return false;
  if (fc->FcPatternGetInteger(font, "index", 0, &index) != FC_RESULT_MATCH) index = 0;
  size_t length = strlen((const char *)file);
  if (length >= sizeof(out->path)) return false;
  memcpy(out->path, file, length + 1);
  out->index = index & 0xffff; // The upper half numbers a named style of a variable font.
  return true;
}

static bool has_first_character(const fontconfig *fc, const FcPattern *font,
                                const txt_face_request *request) {
  FcCharSet *characters = NULL;
  // Marks and joiners may be missing as such, so the first character decides. The caller checks the rest.
  return !request || (fc->FcPatternGetCharSet(font, "charset", 0, &characters) == FC_RESULT_MATCH &&
                      characters && fc->FcCharSetHasChar(characters, request->code_points[0]));
}

// The best font for a family and weight that has the cluster, passing over as many different ones as were
// tried before.
static bool find(const fontconfig *fc, bool monospace, uint16_t weight, const txt_face_request *request,
                 txt_face_ref *out) {
  FcPattern *pattern = fc->FcPatternCreate();
  if (!pattern) return false;
  const char *family = request && request->emoji ? "emoji" : monospace ? "monospace" : "sans-serif";
  fc->FcPatternAddString(pattern, "family", (const unsigned char *)family);
  fc->FcPatternAddInteger(pattern, "weight", weight_to_fontconfig(weight));
  fc->FcPatternAddInteger(pattern, "slant", 0);
  fc->FcPatternAddBool(pattern, "scalable", 1);
  if (monospace) fc->FcPatternAddInteger(pattern, "spacing", FC_MONO);
  if (request) {
    fc->FcPatternAddString(pattern, "lang", (const unsigned char *)request->language);
    FcCharSet *wanted = fc->FcCharSetCreate();
    if (wanted) {
      for (int i = 0; i < request->count; i++) fc->FcCharSetAddChar(wanted, request->code_points[i]);
      fc->FcPatternAddCharSet(pattern, "charset", wanted); // The pattern keeps its own reference.
      fc->FcCharSetDestroy(wanted);
    }
  }
  fc->FcConfigSubstitute(fc->config, pattern, FC_MATCH_PATTERN);
  fc->FcDefaultSubstitute(pattern);

  int result = 0;
  txt_face_picker picker = {.skip = request ? request->attempt : 0};
  FcFontSet *sorted = fc->FcFontSort(fc->config, pattern, 0, NULL, &result);
  bool found = false;
  for (int i = 0; sorted && i < sorted->nfont && !found; i++) {
    if (!has_first_character(fc, sorted->fonts[i], request)) continue;
    found = describe(fc, sorted->fonts[i], out) && txt_face_pick(&picker, out);
  }
  if (sorted) fc->FcFontSetDestroy(sorted);
  fc->FcPatternDestroy(pattern);
  return found;
}

static bool linux_ui_face(void *user, bool monospace, uint16_t weight, txt_face_ref *out) {
  return find(user, monospace, weight, NULL, out);
}

static bool linux_fallback_face(void *user, const txt_face_request *request, txt_face_ref *out) {
  return request->count > 0 && find(user, request->monospace, request->weight, request, out);
}

static void linux_destroy(void *user) {
  fontconfig *fc = user;
  fc->FcConfigDestroy(fc->config);
  // The library stays loaded: other parts of the program may use it, and it isn't made to be unloaded.
  BAS_DELETE(fc->allocator, fc);
}

txt_os_fonts txt_os_fonts_create(spfx_allocator allocator) {
  allocator = bas_allocator_or_default(allocator);
  void *library = dlopen("libfontconfig.so.1", RTLD_NOW | RTLD_LOCAL);
  if (!library) return (txt_os_fonts){0};
  fontconfig loaded = {.allocator = allocator, .library = library};
  bool complete = true;
  // POSIX guarantees that dlsym's result fits a function pointer; C only allows the copy.
#define X(result, name, args)                                                                                \
  {                                                                                                          \
    void *symbol = dlsym(library, #name);                                                                    \
    memcpy(&loaded.name, &symbol, sizeof(symbol));                                                           \
    complete = complete && symbol;                                                                           \
  }
  FC_FUNCTIONS(X)
#undef X
  if (complete) loaded.config = loaded.FcInitLoadConfigAndFonts();
  if (!loaded.config) {
    dlclose(library);
    return (txt_os_fonts){0};
  }
  fontconfig *fc = BAS_NEW(allocator, fontconfig);
  *fc = loaded;
  return (txt_os_fonts){
      .user = fc, .ui_face = linux_ui_face, .fallback_face = linux_fallback_face, .destroy = linux_destroy};
}
