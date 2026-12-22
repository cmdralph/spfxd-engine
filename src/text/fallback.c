// Which face draws a cluster: the one asked for, one the program added, the system's answer, the bundled one,
// or none.
#include "text/txt_internal.h"

#define ATTEMPTS_MAX       8     // Faces asked of the system for one cluster.
#define FALLBACKS_REMEMBER 16384 // Clusters whose answer is kept.

static bool same_ref(const txt_face_ref *a, const txt_face_ref *b) {
  return a->index == b->index && !strcmp(a->path, b->path) &&
         (a->index >= 0 || !strcmp(a->postscript_name, b->postscript_name));
}

static uint64_t ref_hash(const txt_face_ref *ref) {
  uint64_t hash = bas_hash(ref->path, strnlen(ref->path, sizeof(ref->path)), (uint64_t)(uint32_t)ref->index);
  if (ref->index >= 0) return hash;
  return bas_hash(ref->postscript_name, strnlen(ref->postscript_name, sizeof(ref->postscript_name)), hash);
}

static bool seen(const txt_face_picker *picker, uint64_t hash) {
  for (int i = 0; i < picker->count; i++)
    if (picker->passed[i] == hash) return true;
  return false;
}

void txt_face_pass(txt_face_picker *picker, const txt_face_ref *face) {
  uint64_t hash = ref_hash(face);
  if (!seen(picker, hash) && picker->count < BAS_COUNT(picker->passed))
    picker->passed[picker->count++] = hash;
}

bool txt_face_pick(txt_face_picker *picker, const txt_face_ref *candidate) {
  if (seen(picker, ref_hash(candidate))) return false;
  txt_face_pass(picker, candidate);
  return picker->skip-- <= 0;
}

// Opens the face the system named, unless it is open already.
static uint16_t open_system_face(txt_system *txt, txt_face_ref *ref) {
  ref->path[sizeof(ref->path) - 1] = 0;
  ref->postscript_name[sizeof(ref->postscript_name) - 1] = 0;
  for (int i = 0; i < txt->faces.count; i++) {
    const txt_face *face = &txt->faces.items[i];
    if (face->ref && same_ref(face->ref, ref)) return face->ft ? (uint16_t)i : TXT_NO_FACE;
  }
  spfx_bytes data;
  txt_file_map(ref->path, &data); // On failure there's no data, which is reported like any unusable font.
  return txt_face_open(txt, data, TXT_MAPPED, ref->index, ref);
}

uint16_t txt_default_face(txt_system *txt, bool monospace, uint16_t weight) {
  uint16_t builtin = monospace ? txt->builtin_mono : txt->builtin_ui;
  if (!txt->os.ui_face) return builtin;
  int step = BAS_MAX(1, BAS_MIN(9, (weight + 50) / 100));
  uint16_t *known = &txt->system_faces[monospace][step];
  if (!*known) {
    txt_face_ref ref = {0};
    uint16_t face = TXT_NO_FACE;
    if (txt->os.ui_face(txt->os.user, monospace, (uint16_t)(step * 100), &ref))
      face = open_system_face(txt, &ref);
    *known = (uint16_t)((face == TXT_NO_FACE ? builtin : face) + 1);
  }
  return (uint16_t)(*known - 1);
}

// Whether a cluster is normally shown as a colour picture. Only a hint for the system's choice.
static bool looks_like_emoji(const uint32_t *cp, int count) {
  for (int i = 0; i < count; i++)
    if (cp[i] == 0xfe0f || cp[i] == 0x20e3 || (cp[i] >= 0x1f1e6 && cp[i] <= 0x1f1ff) ||
        (cp[i] >= 0x1f300 && cp[i] <= 0x1faff))
      return true;
  return false;
}

static uint16_t ask_system(txt_system *txt, const uint32_t *cp, int count, const char *language,
                           uint16_t weight, bool monospace) {
  if (!txt->os.fallback_face) {
    if (!txt->no_fonts_reported)
      bas_report(txt->diag,
                 (spfx_diag){.severity = SPFX_NOTE,
                             .code = "text.no-system-fonts",
                             .hint = "Add a font that has these characters to the project."},
                 "Some text shows as boxes, because no font here has the character U+%04X.", (unsigned)cp[0]);
    txt->no_fonts_reported = true;
    return TXT_NO_FACE;
  }
  txt_face_ref given[ATTEMPTS_MAX];
  for (int attempt = 0; attempt < ATTEMPTS_MAX; attempt++) {
    txt_face_request request = {.code_points = cp,
                                .count = count,
                                .language = language,
                                .weight = weight,
                                .monospace = monospace,
                                .emoji = looks_like_emoji(cp, count),
                                .attempt = attempt};
    txt_face_ref *ref = &given[attempt];
    memset(ref, 0, sizeof(*ref));
    if (!txt->os.fallback_face(txt->os.user, &request, ref)) break;
    uint16_t face = open_system_face(txt, ref);
    if (face != TXT_NO_FACE && txt_face_covers(&txt->faces.items[face], cp, count)) return face;
    // A provider that starts over has nothing else to offer.
    for (int i = 0; i < attempt; i++)
      if (same_ref(&given[i], ref)) return TXT_NO_FACE;
  }
  return TXT_NO_FACE;
}

static uint16_t find_face(txt_system *txt, uint16_t wanted, const uint32_t *cp, int count,
                          const char *language, uint16_t weight, bool monospace) {
  for (int i = 0; i < txt->faces.count; i++) {
    const txt_face *face = &txt->faces.items[i];
    if (face->added && i != wanted && txt_face_covers(face, cp, count)) return (uint16_t)i;
  }
  uint16_t builtin[2] = {monospace ? txt->builtin_mono : txt->builtin_ui, txt->builtin_ui};
  // With no system to ask, the bundled face comes before the note that something is missing.
  uint16_t face = TXT_NO_FACE;
  if (txt->os.fallback_face) face = ask_system(txt, cp, count, language, weight, monospace);
  for (int i = 0; i < 2 && face == TXT_NO_FACE; i++)
    if (txt_face_covers(&txt->faces.items[builtin[i]], cp, count)) face = builtin[i];
  if (face == TXT_NO_FACE && !txt->os.fallback_face) ask_system(txt, cp, count, language, weight, monospace);
  return face;
}

uint16_t txt_face_for(txt_system *txt, uint16_t wanted, const uint32_t *cp, int count, const char *language,
                      uint16_t weight, bool monospace) {
  if (txt_face_covers(&txt->faces.items[wanted], cp, count)) return wanted;
  uint64_t hash =
      bas_hash(cp, sizeof(*cp) * (size_t)count, (uint64_t)wanted << 32 | (uint32_t)weight << 1 | monospace);
  hash = bas_hash(language, strlen(language), hash);
  hash = hash ? hash : 1;
  uint64_t known;
  if (bas_map_get(&txt->fallbacks, hash, &known)) {
    uint16_t face = (uint16_t)(known - 1);
    // Two requests could share a hash, so check that the answer fits this one.
    if (face == TXT_NO_FACE || txt_face_covers(&txt->faces.items[face], cp, count)) return face;
  }
  uint16_t face = find_face(txt, wanted, cp, count, language, weight, monospace);
  if (txt->fallbacks.count >= FALLBACKS_REMEMBER) bas_map_clear(&txt->fallbacks);
  bas_map_set(&txt->fallbacks, hash, (uint64_t)face + 1);
  return face;
}
