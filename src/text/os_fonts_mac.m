// Installed fonts on macOS, through CoreText. It only names faces; FreeType and HarfBuzz read their files.
#include "text/txt_internal.h"

#import <CoreText/CoreText.h>

#define BASE_SIZE 13.0 // Points. Fallback doesn't depend on it.
#define CASCADES  4    // Lists kept, one per language and weight in use.

// The system's fallback fonts for one language and weight, made once: making them for every question took
// milliseconds each time.
typedef struct cascade {
  char language[TXT_LANGUAGE_MAX];
  uint16_t weight;
  CFMutableArrayRef fonts;
} cascade;

typedef struct mac_fonts {
  spfx_allocator allocator;
  cascade lists[CASCADES];
  int next; // The one to replace.
} mac_fonts;

static bool describe(CTFontDescriptorRef descriptor, txt_face_ref *out) {
  CFURLRef url = CTFontDescriptorCopyAttribute(descriptor, kCTFontURLAttribute);
  CFStringRef name = CTFontDescriptorCopyAttribute(descriptor, kCTFontNameAttribute);
  out->index = -1;
  bool ok = url && name &&
            CFURLGetFileSystemRepresentation(url, true, (UInt8 *)out->path, (CFIndex)sizeof(out->path)) &&
            CFStringGetCString(name, out->postscript_name, (CFIndex)sizeof(out->postscript_name),
                               kCFStringEncodingUTF8);
  if (url) CFRelease(url);
  if (name) CFRelease(name);
  // The last resort font draws a labelled box for everything, which would hide that no font fits.
  return ok && !strstr(out->postscript_name, "LastResort");
}

static bool describe_font(CTFontRef font, txt_face_ref *out) {
  CTFontDescriptorRef descriptor = CTFontCopyFontDescriptor(font);
  bool ok = descriptor && describe(descriptor, out);
  if (descriptor) CFRelease(descriptor);
  return ok;
}

// From 100 to 900 to CoreText's scale, where 400 is 0.
static double core_text_weight(int weight) {
  static const double scale[] = {-0.8, -0.6, -0.4, 0.0, 0.23, 0.3, 0.4, 0.56, 0.62};
  int step = BAS_MAX(1, BAS_MIN(9, (weight + 50) / 100));
  return scale[step - 1];
}

// The fixed-pitch face that matches the UI face. CoreText has no public name for it, only its file.
static CTFontRef create_system_mono(uint16_t weight) {
  CFURLRef url = CFURLCreateWithFileSystemPath(NULL, CFSTR("/System/Library/Fonts/SFNSMono.ttf"),
                                               kCFURLPOSIXPathStyle, false);
  CFArrayRef styles = url ? CTFontManagerCreateFontDescriptorsFromURL(url) : NULL;
  if (url) CFRelease(url);
  if (!styles) return NULL;
  CTFontRef best = NULL;
  double wanted = core_text_weight(weight), best_distance = HUGE_VAL;
  for (CFIndex i = 0; i < CFArrayGetCount(styles); i++) {
    CTFontRef font = CTFontCreateWithFontDescriptor(CFArrayGetValueAtIndex(styles, i), BASE_SIZE, NULL);
    CFDictionaryRef traits = font ? CTFontCopyTraits(font) : NULL;
    CFNumberRef number = traits ? CFDictionaryGetValue(traits, kCTFontWeightTrait) : NULL;
    double value = 0;
    if (number) CFNumberGetValue(number, kCFNumberDoubleType, &value);
    if (traits) CFRelease(traits);
    if (font && fabs(value - wanted) < best_distance) {
      best_distance = fabs(value - wanted);
      if (best) CFRelease(best);
      best = font;
    } else if (font) {
      CFRelease(font);
    }
  }
  CFRelease(styles);
  return best;
}

// The UI font, or the fixed-pitch font the user has chosen.
static CTFontRef create_chosen(bool monospace, uint16_t weight) {
  CTFontRef font = CTFontCreateUIFontForLanguage(
      monospace ? kCTFontUIFontUserFixedPitch : kCTFontUIFontSystem, BASE_SIZE, NULL);
  if (!font || (weight >= 350 && weight <= 450)) return font;
  double value = core_text_weight(weight);
  CFNumberRef number = CFNumberCreate(NULL, kCFNumberDoubleType, &value);
  CFDictionaryRef traits =
      CFDictionaryCreate(NULL, (const void *[]){kCTFontWeightTrait}, (const void *[]){number}, 1,
                         &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
  CFStringRef family = CTFontCopyFamilyName(font);
  CFDictionaryRef attributes = CFDictionaryCreate(
      NULL, (const void *[]){kCTFontFamilyNameAttribute, kCTFontTraitsAttribute},
      (const void *[]){family, traits}, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
  CTFontDescriptorRef wanted = CTFontDescriptorCreateWithAttributes(attributes);
  CTFontRef heavier = CTFontCreateCopyWithAttributes(font, BASE_SIZE, NULL, wanted);
  CFRelease(wanted);
  CFRelease(attributes);
  CFRelease(family);
  CFRelease(traits);
  CFRelease(number);
  // Fixed-pitch families often have only a regular and a bold, and a weight alone doesn't find the bold.
  if (monospace && weight >= 600) {
    CTFontRef bold =
        CTFontCreateCopyWithSymbolicTraits(font, BASE_SIZE, NULL, kCTFontTraitBold, kCTFontTraitBold);
    if (bold && heavier) CFRelease(heavier);
    if (bold) heavier = bold;
  }
  if (!heavier) return font;
  CFRelease(font);
  return heavier;
}

static CTFontRef create_base(bool monospace, uint16_t weight) {
  CTFontRef font = monospace ? create_system_mono(weight) : NULL;
  return font ? font : create_chosen(monospace, weight);
}

static bool mac_ui_face(void *user, bool monospace, uint16_t weight, txt_face_ref *out) {
  (void)user;
  CTFontRef font = create_base(monospace, weight);
  bool ok = font && describe_font(font, out);
  if (font) CFRelease(font);
  return ok;
}

static bool has_characters(CTFontRef font, CFStringRef text) {
  UniChar units[128];
  CGGlyph glyphs[128];
  CFIndex count = CFStringGetLength(text);
  if (count <= 0 || count > BAS_COUNT(units)) return false;
  CFStringGetCharacters(text, CFRangeMake(0, count), units);
  // Marks and joiners may be missing as such, so the first character decides. The caller checks the rest.
  CTFontGetGlyphsForCharacters(font, units, glyphs, count);
  return glyphs[0] != 0;
}

static const cascade *cascade_for(mac_fonts *f, uint16_t weight, const char *language) {
  for (int i = 0; i < CASCADES; i++) {
    const cascade *c = &f->lists[i];
    if (c->fonts && c->weight == weight && !strcmp(c->language, language)) return c;
  }
  // The cascade of the UI font names stand-ins that have no file. This font's names real ones.
  CTFontRef base = create_chosen(true, weight);
  CFStringRef tag = CFStringCreateWithCString(NULL, language, kCFStringEncodingUTF8);
  CFArrayRef languages = tag ? CFArrayCreate(NULL, (const void *[]){tag}, 1, &kCFTypeArrayCallBacks) : NULL;
  CFArrayRef list = base && languages ? CTFontCopyDefaultCascadeListForLanguages(base, languages) : NULL;
  if (languages) CFRelease(languages);
  if (tag) CFRelease(tag);
  if (base) CFRelease(base);
  if (!list) return NULL;
  cascade *c = &f->lists[f->next];
  f->next = (f->next + 1) % CASCADES;
  if (c->fonts) CFRelease(c->fonts);
  *c = (cascade){.weight = weight, .fonts = CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks)};
  snprintf(c->language, sizeof(c->language), "%s", language);
  for (CFIndex i = 0; i < CFArrayGetCount(list); i++) {
    CTFontRef font = CTFontCreateWithFontDescriptor(CFArrayGetValueAtIndex(list, i), BASE_SIZE, NULL);
    if (!font) continue;
    CFArrayAppendValue(c->fonts, font);
    CFRelease(font);
  }
  CFRelease(list);
  return c;
}

// The nth font of the system's cascade for this language that has the text, not counting the first answer.
static bool from_cascade(mac_fonts *f, const txt_face_request *request, CFStringRef text, int n,
                         const txt_face_ref *first, txt_face_ref *out) {
  const cascade *list = cascade_for(f, request->weight, request->language);
  if (!list) return false;
  // The list repeats fonts, and the caller takes a repeated answer to mean that there are no more.
  CFMutableSetRef seen = CFSetCreateMutable(NULL, 0, &kCFTypeSetCallBacks);
  CFStringRef first_name = CFStringCreateWithCString(NULL, first->postscript_name, kCFStringEncodingUTF8);
  if (first_name) CFSetAddValue(seen, first_name);
  if (first_name) CFRelease(first_name);
  bool found = false;
  for (CFIndex i = 0; i < CFArrayGetCount(list->fonts) && !found; i++) {
    CTFontRef font = (CTFontRef)CFArrayGetValueAtIndex(list->fonts, i);
    if (!has_characters(font, text)) continue;
    CFStringRef name = CTFontCopyPostScriptName(font);
    if (!CFSetContainsValue(seen, name) && describe_font(font, out)) {
      CFSetAddValue(seen, name);
      found = --n < 0;
    }
    CFRelease(name);
  }
  CFRelease(seen);
  return found;
}

static bool mac_fallback_face(void *user, const txt_face_request *request, txt_face_ref *out) {
  if (request->count <= 0) return false;
  CFStringRef text =
      CFStringCreateWithBytes(NULL, (const UInt8 *)request->code_points,
                              (CFIndex)sizeof(uint32_t) * request->count, kCFStringEncodingUTF32LE, false);
  CFStringRef language = CFStringCreateWithCString(NULL, request->language, kCFStringEncodingUTF8);
  CTFontRef base = create_base(request->monospace, request->weight);
  bool ok = false;
  if (text && language && base && CFStringGetLength(text) > 0) {
    CTFontRef font =
        CTFontCreateForStringWithLanguage(base, text, CFRangeMake(0, CFStringGetLength(text)), language);
    ok = font && describe_font(font, out);
    if (font) CFRelease(font);
    if (ok && request->attempt > 0) {
      txt_face_ref first = *out;
      ok = from_cascade(user, request, text, request->attempt - 1, &first, out);
    }
  }
  if (base) CFRelease(base);
  if (language) CFRelease(language);
  if (text) CFRelease(text);
  return ok;
}

static void mac_destroy(void *user) {
  mac_fonts *f = user;
  for (int i = 0; i < CASCADES; i++)
    if (f->lists[i].fonts) CFRelease(f->lists[i].fonts);
  spfx_allocator allocator = f->allocator;
  BAS_DELETE(allocator, f);
}

txt_os_fonts txt_os_fonts_create(spfx_allocator allocator) {
  allocator = bas_allocator_or_default(allocator);
  mac_fonts *f = BAS_NEW(allocator, mac_fonts);
  f->allocator = allocator;
  return (txt_os_fonts){
      .user = f, .ui_face = mac_ui_face, .fallback_face = mac_fallback_face, .destroy = mac_destroy};
}
