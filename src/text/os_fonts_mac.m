// Installed fonts on macOS, through CoreText. It only names faces; FreeType and HarfBuzz read their files.
#include "text/txt_internal.h"

#import <CoreText/CoreText.h>

#define BASE_SIZE 13.0 // Points. Fallback doesn't depend on it.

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

// The nth font of the system's cascade for this language that has the text, not counting the first answer.
static bool from_cascade(uint16_t weight, CFStringRef text, CFStringRef language, int n,
                         const txt_face_ref *first, txt_face_ref *out) {
  // The cascade of the UI font names stand-ins that have no file. This font's names real ones.
  CTFontRef base = create_chosen(true, weight);
  if (!base) return false;
  CFArrayRef languages = CFArrayCreate(NULL, (const void *[]){language}, 1, &kCFTypeArrayCallBacks);
  CFArrayRef cascade = CTFontCopyDefaultCascadeListForLanguages(base, languages);
  CFRelease(languages);
  CFRelease(base);
  if (!cascade) return false;
  // The list repeats fonts, and the caller takes a repeated answer to mean that there are no more.
  CFMutableSetRef seen = CFSetCreateMutable(NULL, 0, &kCFTypeSetCallBacks);
  CFStringRef first_name = CFStringCreateWithCString(NULL, first->postscript_name, kCFStringEncodingUTF8);
  if (first_name) CFSetAddValue(seen, first_name);
  if (first_name) CFRelease(first_name);
  bool found = false;
  for (CFIndex i = 0; i < CFArrayGetCount(cascade) && !found; i++) {
    CTFontRef font = CTFontCreateWithFontDescriptor(CFArrayGetValueAtIndex(cascade, i), BASE_SIZE, NULL);
    if (!font) continue;
    CFStringRef name = CTFontCopyPostScriptName(font);
    if (!CFSetContainsValue(seen, name) && has_characters(font, text) && describe_font(font, out)) {
      CFSetAddValue(seen, name);
      found = --n < 0;
    }
    CFRelease(name);
    CFRelease(font);
  }
  CFRelease(seen);
  CFRelease(cascade);
  return found;
}

static bool mac_fallback_face(void *user, const txt_face_request *request, txt_face_ref *out) {
  (void)user;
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
      ok = from_cascade(request->weight, text, language, request->attempt - 1, &first, out);
    }
  }
  if (base) CFRelease(base);
  if (language) CFRelease(language);
  if (text) CFRelease(text);
  return ok;
}

txt_os_fonts txt_os_fonts_create(spfx_allocator allocator) {
  (void)allocator;
  return (txt_os_fonts){.ui_face = mac_ui_face, .fallback_face = mac_fallback_face};
}
