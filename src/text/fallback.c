// Which face draws a cluster: the one asked for, one the program added, the system's answer, the bundled one,
// or none.
#include "text/txt_internal.h"

#include <stdio.h>

#define ATTEMPTS_MAX       8      // Faces asked of the system for one cluster.
#define FALLBACKS_REMEMBER 65536  // Clusters whose answer is kept: more than one text can have.
#define LATER              0xfffe // No time left to ask in this frame.
#define PROGRESS_WORDS     (1 + sizeof(txt_face_picker) / sizeof(uint32_t)) // Attempt, then the faces offered.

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

static bool out_of_time(const txt_system *txt) {
  return txt->asked_ns >= (uint64_t)TXT_SYSTEM_FONT_MS * 1000000u;
}

// The face of an earlier answer for text like this, or TXT_NO_FACE. Without it, a page of Japanese would ask
// once for every character and fill in over many frames. Emoji are left to the system: a text face may have a
// plain outline of one.
static uint16_t known_system_face(const txt_system *txt, const txt_request *r, hb_script_t script) {
  for (int i = 0; i < txt->system_answer_count; i++) {
    const txt_system_answer *a = &txt->system_answers[i];
    if (a->script == script && a->weight == r->weight && a->monospace == r->monospace &&
        !strcmp(a->language, r->language) &&
        txt_face_covers(&txt->faces.items[a->face], r->code_points, r->count))
      return a->face;
  }
  return TXT_NO_FACE;
}

static void keep_system_face(txt_system *txt, const txt_request *r, hb_script_t script, uint16_t face) {
  // The oldest makes room: a program uses only a few scripts, languages and weights at a time.
  if (txt->system_answer_count < TXT_SYSTEM_ANSWERS) txt->system_answer_count++;
  txt_system_answer *a = &txt->system_answers[txt->system_answer_next];
  txt->system_answer_next = (txt->system_answer_next + 1) % TXT_SYSTEM_ANSWERS;
  *a = (txt_system_answer){.script = script, .face = face, .weight = r->weight, .monospace = r->monospace};
  snprintf(a->language, sizeof(a->language), "%s", r->language);
}

// Asks one face after another until one has the cluster, going on from txt->asking. Returns LATER once the
// frame's time is used up.
static uint16_t ask_system(txt_system *txt, const txt_request *r) {
  if (!txt->os.fallback_face) {
    if (!txt->no_fonts_reported)
      bas_report(txt->diag,
                 (spfx_diag){.severity = SPFX_NOTE,
                             .code = "text.no-system-fonts",
                             .hint = "Add a font that has these characters to the project."},
                 "Some text shows as boxes, because no font here has the character U+%04X.",
                 (unsigned)r->code_points[0]);
    txt->no_fonts_reported = true;
    return TXT_NO_FACE;
  }
  bool emoji = looks_like_emoji(r->code_points, r->count);
  hb_script_t script = hb_unicode_script(hb_unicode_funcs_get_default(), r->code_points[0]);
  bool shared =
      !emoji && script != HB_SCRIPT_COMMON && script != HB_SCRIPT_INHERITED && script != HB_SCRIPT_UNKNOWN;
  if (shared) {
    uint16_t face = known_system_face(txt, r, script);
    if (face != TXT_NO_FACE) return face;
  }
  while (txt->asking.attempt < ATTEMPTS_MAX) {
    if (out_of_time(txt)) return LATER;
    txt_face_request request = {.code_points = r->code_points,
                                .count = r->count,
                                .language = r->language,
                                .weight = r->weight,
                                .monospace = r->monospace,
                                .emoji = emoji,
                                .attempt = txt->asking.attempt++};
    txt_face_ref ref = {0};
    uint64_t start = txt->clock_ns(txt->clock_user);
    bool offered = txt->os.fallback_face(txt->os.user, &request, &ref);
    uint16_t face = offered ? open_system_face(txt, &ref) : TXT_NO_FACE;
    bool fits = face != TXT_NO_FACE && txt_face_covers(&txt->faces.items[face], r->code_points, r->count);
    txt->asked_ns += txt->clock_ns(txt->clock_user) - start;
    if (fits) {
      if (shared) keep_system_face(txt, r, script, face);
      return face;
    }
    // A provider that starts over has nothing else to offer.
    if (!offered || !txt_face_pick(&txt->asking.offered, &ref)) break;
  }
  return TXT_NO_FACE;
}

static uint16_t find_face(txt_system *txt, const txt_request *r, bool *pending) {
  for (int i = 0; i < txt->faces.count; i++) {
    const txt_face *face = &txt->faces.items[i];
    if (face->added && i != r->wanted && txt_face_covers(face, r->code_points, r->count)) return (uint16_t)i;
  }
  uint16_t builtin[2] = {r->monospace ? txt->builtin_mono : txt->builtin_ui, txt->builtin_ui};
  // With no system to ask, the bundled face comes before the note that something is missing.
  uint16_t face = TXT_NO_FACE;
  if (txt->os.fallback_face) face = ask_system(txt, r);
  if (face == LATER) {
    *pending = true;
    face = TXT_NO_FACE;
  }
  for (int i = 0; i < 2 && face == TXT_NO_FACE; i++)
    if (txt_face_covers(&txt->faces.items[builtin[i]], r->code_points, r->count)) face = builtin[i];
  if (face == TXT_NO_FACE && !txt->os.fallback_face) ask_system(txt, r);
  return face;
}

uint64_t txt_request_hash(const txt_request *r) {
  uint64_t hash = bas_hash(r->code_points, sizeof(*r->code_points) * (size_t)r->count,
                           (uint64_t)r->wanted << 32 | (uint32_t)r->weight << 1 | r->monospace);
  hash = bas_hash(r->language, strlen(r->language), hash);
  return hash ? hash : 1;
}

static bool answers(const txt_system *txt, const txt_answer *a, const txt_request *r) {
  return a->wanted == r->wanted && a->weight == r->weight && a->monospace == r->monospace &&
         a->count == (uint32_t)r->count && !strcmp(a->language, r->language) &&
         !memcmp(txt->answer_text.items + a->first, r->code_points, sizeof(*r->code_points) * a->count);
}

// Adds an answer for this request. With LATER as its face it is a search still under way, and its progress
// follows the request's code points.
static uint32_t remember(txt_system *txt, const txt_request *r, uint64_t hash, uint16_t face) {
  if (txt->answers.count >= FALLBACKS_REMEMBER) {
    bas_map_clear(&txt->fallbacks);
    txt->answers.count = txt->answer_text.count = 0;
  }
  uint64_t first = 0;
  bas_map_get(&txt->fallbacks, hash, &first);
  txt_answer a = {.same_hash = (uint32_t)first,
                  .first = (uint32_t)txt->answer_text.count,
                  .count = (uint32_t)r->count,
                  .face = face,
                  .wanted = r->wanted,
                  .weight = r->weight,
                  .monospace = r->monospace};
  snprintf(a.language, sizeof(a.language), "%s", r->language);
  for (int i = 0; i < r->count; i++) BAS_PUSH(txt->allocator, &txt->answer_text, r->code_points[i]);
  if (face == LATER)
    for (size_t i = 0; i < PROGRESS_WORDS; i++) BAS_PUSH(txt->allocator, &txt->answer_text, 0);
  BAS_PUSH(txt->allocator, &txt->answers, a);
  bas_map_set(&txt->fallbacks, hash, (uint64_t)txt->answers.count);
  return (uint32_t)txt->answers.count;
}

// Every unfinished search keeps its own progress, so that texts waiting side by side don't start each other's
// over, and each comes to an end.
static void progress_load(txt_system *txt, uint32_t found) {
  txt->asking.attempt = 0;
  txt->asking.offered = (txt_face_picker){0};
  if (!found) return;
  const txt_answer *a = &txt->answers.items[found - 1];
  const uint32_t *words = txt->answer_text.items + a->first + a->count;
  txt->asking.attempt = (int)words[0];
  memcpy(&txt->asking.offered, words + 1, sizeof(txt->asking.offered));
}

static void progress_keep(txt_system *txt, uint32_t found) {
  const txt_answer *a = &txt->answers.items[found - 1];
  uint32_t *words = txt->answer_text.items + a->first + a->count;
  words[0] = (uint32_t)txt->asking.attempt;
  memcpy(words + 1, &txt->asking.offered, sizeof(txt->asking.offered));
}

uint16_t txt_face_for(txt_system *txt, const txt_request *r, bool *pending) {
  if (txt_face_covers(&txt->faces.items[r->wanted], r->code_points, r->count)) return r->wanted;
  uint64_t hash = txt_request_hash(r), first = 0;
  bas_map_get(&txt->fallbacks, hash, &first);
  uint32_t found = (uint32_t)first;
  while (found && !answers(txt, &txt->answers.items[found - 1], r))
    found = txt->answers.items[found - 1].same_hash;
  if (found && txt->answers.items[found - 1].face != LATER) return txt->answers.items[found - 1].face;
  progress_load(txt, found);
  bool later = false;
  uint16_t face = find_face(txt, r, &later);
  if (later) {
    *pending = true;
    // A search that hasn't asked anything yet has nothing to keep.
    if (txt->asking.attempt) {
      if (!found) found = remember(txt, r, hash, LATER);
      progress_keep(txt, found);
    }
  } else if (found) {
    txt->answers.items[found - 1].face = face;
  } else {
    remember(txt, r, hash, face);
  }
  return face;
}

void txt_fallbacks_forget(txt_system *txt) {
  bas_map_clear(&txt->fallbacks);
  txt->answers.count = txt->answer_text.count = 0;
  txt->system_answer_count = txt->system_answer_next = 0;
}

void txt_fallbacks_free(txt_system *txt) {
  bas_map_free(&txt->fallbacks);
  BAS_ARRAY_FREE(txt->allocator, &txt->answers);
  BAS_ARRAY_FREE(txt->allocator, &txt->answer_text);
}
