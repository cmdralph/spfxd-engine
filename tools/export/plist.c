#include "export/plist.h"

// Text as XML holds it. Characters XML 1.0 has no way to write become spaces, and broken UTF-8 becomes the
// replacement character, so the file always parses.
static const char *escaped(bas_arena *arena, const char *text) {
  // The longest escape is six bytes for one.
  size_t length = strlen(text), at = 0;
  char *out = bas_arena_alloc(arena, bas_mul_size(length + 1, 6)), *to = out;
  uint32_t c;
  while ((c = bas_utf8_next((spfx_str){text, length}, &at)) != 0) {
    const char *entity = c == '&'    ? "&amp;"
                         : c == '<'  ? "&lt;"
                         : c == '>'  ? "&gt;"
                         : c == '"'  ? "&quot;"
                         : c == '\'' ? "&apos;"
                                     : NULL;
    if (entity) {
      size_t size = strlen(entity);
      memcpy(to, entity, size);
      to += size;
      continue;
    }
    if ((c < 0x20 && c != '\t' && c != '\n' && c != '\r') || c == 0xFFFE || c == 0xFFFF) c = ' ';
    to += bas_utf8_encode(c, to);
  }
  *to = 0;
  return out;
}

const char *exp_plist_write(bas_arena *arena, const exp_plist *plist) {
  const char *name = escaped(arena, plist->name);
  return bas_arena_printf(
      arena,
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
      "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
      "<plist version=\"1.0\">\n"
      "<dict>\n"
      "\t<key>CFBundleDevelopmentRegion</key>\n\t<string>en</string>\n"
      "\t<key>CFBundleDisplayName</key>\n\t<string>%s</string>\n"
      "\t<key>CFBundleExecutable</key>\n\t<string>%s</string>\n"
      "\t<key>CFBundleIdentifier</key>\n\t<string>%s</string>\n"
      "\t<key>CFBundleInfoDictionaryVersion</key>\n\t<string>6.0</string>\n"
      "\t<key>CFBundleName</key>\n\t<string>%s</string>\n"
      "\t<key>CFBundlePackageType</key>\n\t<string>APPL</string>\n"
      "\t<key>CFBundleShortVersionString</key>\n\t<string>1.0</string>\n"
      "\t<key>CFBundleVersion</key>\n\t<string>1.0</string>\n"
      "\t<key>LSApplicationCategoryType</key>\n\t<string>public.app-category.games</string>\n"
      "\t<key>LSMinimumSystemVersion</key>\n\t<string>14.0</string>\n"
      "\t<key>NSHighResolutionCapable</key>\n\t<true/>\n"
      "</dict>\n"
      "</plist>\n",
      name, escaped(arena, plist->executable), escaped(arena, plist->identifier), name);
}

bool exp_plist_names(const char *text, const char *identifier) {
  static const char key[] = "<key>CFBundleIdentifier</key>\n\t<string>";
  const char *found = strstr(text, key);
  if (!found) return false;
  found += sizeof(key) - 1;
  size_t length = strlen(identifier);
  return strncmp(found, identifier, length) == 0 && strncmp(found + length, "</string>", 9) == 0;
}

bool exp_plist_identifier_valid(const char *identifier) {
  size_t length = strlen(identifier);
  if (!length || length > 255 || *identifier == '.' || identifier[length - 1] == '.') return false;
  for (const char *c = identifier; *c; c++) {
    bool allowed = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') ||
                   *c == '-' || *c == '.';
    if (!allowed || (*c == '.' && c[1] == '.')) return false;
  }
  return true;
}
