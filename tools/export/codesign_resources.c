#include "export/macho.h"
#include "export/macho_sign.h"
#include "tools.h"

#include <stdio.h>
#include <stdlib.h>

enum { MAX_PATH_LENGTH = 1024 }; // macOS allows no longer ones.

typedef struct entry {
  const exp_sign_file *file;
  bool optional; // Translations may be deleted without breaking the signature.
} entry;

typedef enum seal_kind { SEAL_REQUIRED, SEAL_OPTIONAL, SEAL_SKIP, SEAL_CODE_ONLY, SEAL_RESERVED } seal_kind;

// The rules that Apple's codesign writes. macOS checks the bundle against the ones stored in it, so
// seal_for() below must decide the same way.
static const char RULES[] =
    "\t<key>rules</key>\n"
    "\t<dict>\n"
    "\t\t<key>^Resources/</key>\n\t\t<true/>\n"
    "\t\t<key>^Resources/.*\\.lproj/</key>\n"
    "\t\t<dict>\n\t\t\t<key>optional</key>\n\t\t\t<true/>\n"
    "\t\t\t<key>weight</key>\n\t\t\t<real>1000</real>\n\t\t</dict>\n"
    "\t\t<key>^Resources/.*\\.lproj/locversion.plist$</key>\n"
    "\t\t<dict>\n\t\t\t<key>omit</key>\n\t\t\t<true/>\n"
    "\t\t\t<key>weight</key>\n\t\t\t<real>1100</real>\n\t\t</dict>\n"
    "\t\t<key>^Resources/Base\\.lproj/</key>\n"
    "\t\t<dict>\n\t\t\t<key>weight</key>\n\t\t\t<real>1010</real>\n\t\t</dict>\n"
    "\t\t<key>^version.plist$</key>\n\t\t<true/>\n"
    "\t</dict>\n"
    "\t<key>rules2</key>\n"
    "\t<dict>\n"
    "\t\t<key>.*\\.dSYM($|/)</key>\n"
    "\t\t<dict>\n\t\t\t<key>weight</key>\n\t\t\t<real>11</real>\n\t\t</dict>\n"
    "\t\t<key>^(.*/)?\\.DS_Store$</key>\n"
    "\t\t<dict>\n\t\t\t<key>omit</key>\n\t\t\t<true/>\n"
    "\t\t\t<key>weight</key>\n\t\t\t<real>2000</real>\n\t\t</dict>\n"
    "\t\t<key>^(Frameworks|SharedFrameworks|PlugIns|Plug-ins|XPCServices|Helpers|MacOS|"
    "Library/(Automator|Spotlight|LoginItems))/</key>\n"
    "\t\t<dict>\n\t\t\t<key>nested</key>\n\t\t\t<true/>\n"
    "\t\t\t<key>weight</key>\n\t\t\t<real>10</real>\n\t\t</dict>\n"
    "\t\t<key>^.*</key>\n\t\t<true/>\n"
    "\t\t<key>^Info\\.plist$</key>\n"
    "\t\t<dict>\n\t\t\t<key>omit</key>\n\t\t\t<true/>\n"
    "\t\t\t<key>weight</key>\n\t\t\t<real>20</real>\n\t\t</dict>\n"
    "\t\t<key>^PkgInfo$</key>\n"
    "\t\t<dict>\n\t\t\t<key>omit</key>\n\t\t\t<true/>\n"
    "\t\t\t<key>weight</key>\n\t\t\t<real>20</real>\n\t\t</dict>\n"
    "\t\t<key>^Resources/</key>\n"
    "\t\t<dict>\n\t\t\t<key>weight</key>\n\t\t\t<real>20</real>\n\t\t</dict>\n"
    "\t\t<key>^Resources/.*\\.lproj/</key>\n"
    "\t\t<dict>\n\t\t\t<key>optional</key>\n\t\t\t<true/>\n"
    "\t\t\t<key>weight</key>\n\t\t\t<real>1000</real>\n\t\t</dict>\n"
    "\t\t<key>^Resources/.*\\.lproj/locversion.plist$</key>\n"
    "\t\t<dict>\n\t\t\t<key>omit</key>\n\t\t\t<true/>\n"
    "\t\t\t<key>weight</key>\n\t\t\t<real>1100</real>\n\t\t</dict>\n"
    "\t\t<key>^Resources/Base\\.lproj/</key>\n"
    "\t\t<dict>\n\t\t\t<key>weight</key>\n\t\t\t<real>1010</real>\n\t\t</dict>\n"
    "\t\t<key>^[^/]+$</key>\n"
    "\t\t<dict>\n\t\t\t<key>nested</key>\n\t\t\t<true/>\n"
    "\t\t\t<key>weight</key>\n\t\t\t<real>10</real>\n\t\t</dict>\n"
    "\t\t<key>^embedded\\.provisionprofile$</key>\n"
    "\t\t<dict>\n\t\t\t<key>weight</key>\n\t\t\t<real>20</real>\n\t\t</dict>\n"
    "\t\t<key>^version\\.plist$</key>\n"
    "\t\t<dict>\n\t\t\t<key>weight</key>\n\t\t\t<real>20</real>\n\t\t</dict>\n"
    "\t</dict>\n";

static void append(exp_text *text, spfx_str more) {
  if (more.len > text->capacity - text->len) {
    size_t grown = BAS_MAX(text->capacity + text->capacity / 2, text->len + more.len);
    text->ptr = bas_realloc(text->allocator, text->ptr, text->capacity, grown);
    text->capacity = grown;
  }
  if (more.len) memcpy(text->ptr + text->len, more.ptr, more.len);
  text->len += more.len;
}

static void append_escaped(exp_text *text, spfx_str raw) {
  for (size_t i = 0; i < raw.len; i++) {
    char c = raw.ptr[i];
    append(text, c == '&'   ? SPFX_STR("&amp;")
                 : c == '<' ? SPFX_STR("&lt;")
                 : c == '>' ? SPFX_STR("&gt;")
                            : (spfx_str){&raw.ptr[i], 1});
  }
}

static void append_base64(exp_text *text, const uint8_t bytes[32]) {
  static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  char out[44];
  for (int i = 0, o = 0; i < 32; i += 3, o += 4) {
    uint32_t v = (uint32_t)bytes[i] << 16 | (i + 1 < 32 ? (uint32_t)bytes[i + 1] << 8 : 0) |
                 (i + 2 < 32 ? (uint32_t)bytes[i + 2] : 0);
    for (int k = 0; k < 4; k++) out[o + k] = digits[v >> (18 - 6 * k) & 63];
  }
  out[43] = '='; // 32 bytes leave the last digit unused.
  append(text, (spfx_str){out, sizeof(out)});
}

void exp_text_free(exp_text *text) {
  bas_free(text->allocator, text->ptr, text->capacity);
  *text = (exp_text){0};
}

static bool starts_with(spfx_str text, spfx_str start) {
  return text.len >= start.len && !memcmp(text.ptr, start.ptr, start.len);
}

static bool ends_with(spfx_str text, spfx_str end) {
  return text.len >= end.len && !memcmp(text.ptr + text.len - end.len, end.ptr, end.len);
}

static bool contains(spfx_str text, spfx_str part) {
  for (; text.len >= part.len; text.ptr++, text.len--)
    if (starts_with(text, part)) return true;
  return false;
}

static bool is_locversion(spfx_str in_resources) {
  static const spfx_str end = SPFX_STR(".lproj/locversion.plist");
  if (in_resources.len < end.len) return false;
  const char *p = in_resources.ptr + in_resources.len - end.len;
  // The dot before "plist" isn't escaped in Apple's rule, so any character matches there.
  return !memcmp(p, end.ptr, end.len - 6) && !memcmp(p + end.len - 5, "plist", 5);
}

// Applies RULES, heaviest first.
static seal_kind seal_for(spfx_str path) {
  static const spfx_str code_folders[] = {SPFX_STR("Frameworks/"),
                                          SPFX_STR("SharedFrameworks/"),
                                          SPFX_STR("PlugIns/"),
                                          SPFX_STR("Plug-ins/"),
                                          SPFX_STR("XPCServices/"),
                                          SPFX_STR("Helpers/"),
                                          SPFX_STR("MacOS/"),
                                          SPFX_STR("Library/Automator/"),
                                          SPFX_STR("Library/Spotlight/"),
                                          SPFX_STR("Library/LoginItems/")};
  if (bas_str_eq(path, SPFX_STR("_CodeSignature/CodeResources"))) return SEAL_SKIP; // About to be replaced.
  if (starts_with(path, SPFX_STR("_CodeSignature/")) || starts_with(path, SPFX_STR("_MASReceipt/")))
    return SEAL_RESERVED;
  if (bas_str_eq(path, SPFX_STR(".DS_Store")) || ends_with(path, SPFX_STR("/.DS_Store"))) return SEAL_SKIP;
  if (starts_with(path, SPFX_STR("Resources/"))) {
    spfx_str rest = {path.ptr + 10, path.len - 10};
    if (is_locversion(rest)) return SEAL_SKIP;
    if (starts_with(rest, SPFX_STR("Base.lproj/"))) return SEAL_REQUIRED;
    return contains(rest, SPFX_STR(".lproj/")) ? SEAL_OPTIONAL : SEAL_REQUIRED;
  }
  if (bas_str_eq(path, SPFX_STR("Info.plist")) || bas_str_eq(path, SPFX_STR("PkgInfo"))) return SEAL_SKIP;
  if (bas_str_eq(path, SPFX_STR("version.plist")) || bas_str_eq(path, SPFX_STR("embedded.provisionprofile")))
    return SEAL_REQUIRED;
  if (contains(path, SPFX_STR(".dSYM/")) || ends_with(path, SPFX_STR(".dSYM"))) return SEAL_REQUIRED;
  for (int i = 0; i < BAS_COUNT(code_folders); i++)
    if (starts_with(path, code_folders[i])) return SEAL_CODE_ONLY;
  return contains(path, SPFX_STR("/")) ? SEAL_REQUIRED : SEAL_CODE_ONLY;
}

static bool path_valid(spfx_str path) {
  if (!path.len || path.len > MAX_PATH_LENGTH || !bas_utf8_valid(path)) return false;
  size_t start = 0;
  for (size_t i = 0; i <= path.len; i++) {
    if (i < path.len && ((unsigned char)path.ptr[i] < 0x20 || path.ptr[i] == 0x7f || path.ptr[i] == '\\'))
      return false;
    if (i < path.len && path.ptr[i] != '/') continue;
    spfx_str part = {path.ptr + start, i - start};
    if (!part.len || bas_str_eq(part, SPFX_STR(".")) || bas_str_eq(part, SPFX_STR(".."))) return false;
    start = i + 1;
  }
  // XML has no way to write these two.
  return !contains(path, SPFX_STR("\xef\xbf\xbe")) && !contains(path, SPFX_STR("\xef\xbf\xbf"));
}

static bool refuse(spfx_diag_sink diag, const char *code, const char *hint, spfx_str path,
                   const char *problem) {
  char text[MAX_PATH_LENGTH + 1];
  memcpy(text, path.ptr, path.len);
  text[path.len] = 0;
  bas_report(diag, (spfx_diag){.code = code, .hint = hint, .path = text}, "\"%.300s\" %s.", text, problem);
  return false;
}

static bool check_file(const exp_sign_file *file, seal_kind seal, spfx_diag_sink diag) {
  if (exp_macho_is(file->data))
    return refuse(diag, "export.sign-nested-code", "Link everything into the game's own program.", file->path,
                  "is a second program or library, and only apps with a single program can be signed");
  if (seal == SEAL_CODE_ONLY)
    return refuse(diag, "export.sign-misplaced-file", "Put it in Resources.", file->path,
                  "is in a place where macOS allows only programs");
  if (seal == SEAL_RESERVED)
    return refuse(diag, "export.sign-misplaced-file", "Put it in Resources.", file->path,
                  "is in a folder that macOS keeps for signatures");
  return true;
}

static int compare_entries(const void *left, const void *right) {
  spfx_str a = ((const entry *)left)->file->path, b = ((const entry *)right)->file->path;
  int order = memcmp(a.ptr, b.ptr, BAS_MIN(a.len, b.len));
  return order ? order : (a.len > b.len) - (a.len < b.len);
}

// Fills entries with the files to list, sorted by path.
static bool collect(const exp_sign_desc *desc, entry *entries, int *count) {
  for (int i = 0; i < desc->file_count; i++) {
    const exp_sign_file *file = &desc->files[i];
    if (!path_valid(file->path)) {
      bas_report(desc->diag,
                 (spfx_diag){.code = "export.sign-bad-path",
                             .hint = "Use paths inside Contents, such as Resources/game.pack."},
                 "File %d of the app has a path that can't be in an app.", i + 1);
      return false;
    }
    seal_kind seal = seal_for(file->path);
    if (!check_file(file, seal, desc->diag)) return false;
    if (seal != SEAL_SKIP) entries[(*count)++] = (entry){file, seal == SEAL_OPTIONAL};
  }
  if (*count) qsort(entries, (size_t)*count, sizeof(*entries), compare_entries);
  for (int i = 1; i < *count; i++)
    if (!compare_entries(&entries[i - 1], &entries[i]))
      return refuse(desc->diag, "export.sign-duplicate-file", "Rename or remove one of them.",
                    entries[i].file->path, "is in the app twice");
  return true;
}

bool exp_sign_resources(const exp_sign_desc *desc, exp_text *out) {
  spfx_allocator a = bas_allocator_or_default(desc->allocator);
  *out = (exp_text){.allocator = a};
  int capacity = BAS_MAX(desc->file_count, 0), count = 0;
  entry *entries = BAS_NEW_ARRAY(a, entry, capacity);
  bool ok = collect(desc, entries, &count);
  if (ok) {
    // Older systems read a list called "files" with SHA-1 hashes. Everything since OS X 10.9 reads "files2".
    append(out, SPFX_STR("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                         "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
                         "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
                         "<plist version=\"1.0\">\n<dict>\n"
                         "\t<key>files</key>\n\t<dict/>\n"
                         "\t<key>files2</key>\n\t<dict>\n"));
    for (int i = 0; i < count; i++) {
      append(out, SPFX_STR("\t\t<key>"));
      append_escaped(out, entries[i].file->path);
      append(out, SPFX_STR("</key>\n\t\t<dict>\n\t\t\t<key>hash2</key>\n\t\t\t<data>\n\t\t\t"));
      append_base64(out, tls_sha256_of(entries[i].file->data.ptr, entries[i].file->data.len).bytes);
      append(out, SPFX_STR("\n\t\t\t</data>\n"));
      if (entries[i].optional) append(out, SPFX_STR("\t\t\t<key>optional</key>\n\t\t\t<true/>\n"));
      append(out, SPFX_STR("\t\t</dict>\n"));
    }
    append(out, SPFX_STR("\t</dict>\n"));
    append(out, bas_str(RULES));
    append(out, SPFX_STR("</dict>\n</plist>\n"));
  }
  BAS_FREE_ARRAY(a, entries, capacity);
  return ok;
}
