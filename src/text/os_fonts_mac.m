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

static CTFontRef create_base(bool monospace, uint16_t weight) {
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
  if (!heavier) return font;
  CFRelease(font);
  return heavier;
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

// The nth font of the system's cascade for this language that has the text.
static bool from_cascade(CTFontRef base, CFStringRef text, CFStringRef language, int n, txt_face_ref *out) {
  CFArrayRef languages = CFArrayCreate(NULL, (const void *[]){language}, 1, &kCFTypeArrayCallBacks);
  CFArrayRef cascade = CTFontCopyDefaultCascadeListForLanguages(base, languages);
  CFRelease(languages);
  if (!cascade) return false;
  bool ok = false;
  for (CFIndex i = 0; i < CFArrayGetCount(cascade) && !ok; i++) {
    CTFontDescriptorRef descriptor = CFArrayGetValueAtIndex(cascade, i);
    CTFontRef font = CTFontCreateWithFontDescriptor(descriptor, BASE_SIZE, NULL);
    if (!font) continue;
    if (has_characters(font, text) && --n < 0) ok = describe_font(font, out);
    CFRelease(font);
    if (n < 0) break;
  }
  CFRelease(cascade);
  return ok;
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
    if (request->attempt == 0) {
      CTFontRef font =
          CTFontCreateForStringWithLanguage(base, text, CFRangeMake(0, CFStringGetLength(text)), language);
      ok = font && describe_font(font, out);
      if (font) CFRelease(font);
    } else {
      ok = from_cascade(base, text, language, request->attempt - 1, out);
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
