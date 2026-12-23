// From bytes to shaped clusters: what is drawn for each grapheme, its direction, font and glyphs.
#include "text/txt_internal.h"

#include <SheenBidi/SheenBidi.h>
#include <linebreak.h>

#define BULLET 0x2022

// ---- Clusters ----

// The code points drawn for one of the text. Returns how many; `out` has room for five.
static int display_of(uint32_t c, uint32_t flags, uint32_t *out) {
  const char *name = flags & TXT_SHOW_CONTROLS ? txt_direction_control(c) : NULL;
  if (name) {
    // Drawn as text, the control no longer steers anything, so the real order of the letters shows.
    out[0] = '[';
    for (int i = 0; i < 3; i++) out[1 + i] = (uint32_t)name[i];
    out[4] = ']';
    return 5;
  }
  if (c == '\t' || txt_is_newline(c))
    out[0] = ' ';
  else
    out[0] = c < 0x20 || (c >= 0x7f && c < 0xa0) ? 0xfffd : c;
  return 1;
}

static bool hangs(uint32_t c) {
  return txt_is_space(c) && c != 0xa0 && c != 0x2007 && c != 0x202f;
}

static uint8_t cluster_flags(uint32_t first, int count, uint32_t flags) {
  if (txt_is_newline(first)) return flags & TXT_WRAP ? TXT_CLUSTER_NEWLINE : TXT_CLUSTER_SPACE;
  if (flags & TXT_SHOW_CONTROLS && txt_direction_control(first)) return TXT_CLUSTER_MARK;
  return count == 1 && hangs(first) ? TXT_CLUSTER_SPACE : 0;
}

void txt_build_clusters(txt_system *txt, txt_build *b) {
  bas_arena *arena = &txt->scratch;
  uint32_t flags = b->key->flags;
  bool password = flags & TXT_PASSWORD;

  // No text has more code points than bytes.
  uint32_t *cp = bas_arena_alloc(arena, sizeof(*cp) * (b->text.len + 1));
  uint32_t *byte = bas_arena_alloc(arena, sizeof(*byte) * (b->text.len + 1));
  int count = 0, controls = 0;
  for (size_t at = 0; at < b->text.len; count++) {
    byte[count] = (uint32_t)at;
    cp[count] = bas_utf8_next(b->text, &at);
    controls += txt_direction_control(cp[count]) != NULL;
  }
  byte[count] = (uint32_t)b->text.len;

  uint8_t *ends = bas_arena_alloc_zero(arena, (size_t)count + 1);
  uint8_t *words = bas_arena_alloc_zero(arena, (size_t)count + 1);
  txt_mark_graphemes(cp, count, ends);
  // Where the words of a password end is nobody's business.
  if (!password) txt_mark_words(cp, count, bas_arena_alloc(arena, (size_t)count + 1), ends, words);

  int clusters = 0;
  for (int i = 0; i < count; i++) clusters += ends[i];
  size_t display_max = (size_t)count + 4 * (size_t)controls + 1;
  b->clusters = BAS_ARENA_ARRAY(arena, txt_cluster, clusters + 1);
  b->cluster_count = clusters;
  b->display = BAS_ARENA_ARRAY(arena, uint32_t, display_max);
  b->display_cluster = BAS_ARENA_ARRAY(arena, uint32_t, display_max);

  int start = 0, shown = 0;
  for (int c = 0; c < clusters; c++) {
    int end = start;
    while (!ends[end]) end++;
    end++;
    txt_cluster *cluster = &b->clusters[c];
    cluster->byte = byte[start];
    cluster->display = (uint32_t)shown;
    cluster->flags = cluster_flags(cp[start], end - start, flags);
    if (words[start] & TXT_WORD_START) cluster->flags |= TXT_CLUSTER_WORD_START;
    if (words[end - 1] & TXT_WORD_END) cluster->flags |= TXT_CLUSTER_WORD_END;
    if (cluster->flags & TXT_CLUSTER_NEWLINE) {
      // Nothing is drawn.
    } else if (password) {
      cluster->flags &= (uint8_t)~(TXT_CLUSTER_SPACE | TXT_CLUSTER_MARK);
      b->display[shown++] = BULLET;
    } else if (cluster->flags & TXT_CLUSTER_SPACE) {
      b->display[shown++] = cp[start] == '\t' || txt_is_newline(cp[start]) ? ' ' : cp[start];
    } else {
      for (int i = start; i < end; i++) shown += display_of(cp[i], flags, &b->display[shown]);
    }
    for (int i = (int)cluster->display; i < shown; i++) b->display_cluster[i] = (uint32_t)c;
    if (!(cluster->flags & (TXT_CLUSTER_SPACE | TXT_CLUSTER_NEWLINE))) b->content_end = c + 1;
    start = end;
  }
  b->clusters[clusters].byte = byte[count];
  b->clusters[clusters].display = (uint32_t)shown;
}

// ---- Direction ----

// Whether a character can make text run right to left. Most text has none, which saves the whole algorithm.
static bool needs_bidi(uint32_t c) {
  return c >= 0x590 &&
         ((c <= 0x8ff) || c == 0x200f || (c >= 0x202a && c <= 0x202e) || (c >= 0x2066 && c <= 0x2069) ||
          (c >= 0xfb1d && c <= 0xfdff) || (c >= 0xfe70 && c <= 0xfeff) || (c >= 0x10800 && c <= 0x10fff) ||
          (c >= 0x1e800 && c <= 0x1efff));
}

static void resolve_direction(txt_build *b, int first, int end) {
  uint32_t d0 = b->clusters[first].display, d1 = b->clusters[end].display;
  bool rtl_default = b->key->flags & TXT_RTL;
  bool needed = rtl_default;
  for (uint32_t i = d0; i < d1 && !needed; i++) needed = needs_bidi(b->display[i]);
  b->base_level = rtl_default;
  for (int c = first; c < end; c++) b->clusters[c].level = b->base_level;
  if (!needed || d0 == d1) return;

  SBCodepointSequence sequence = {SBStringEncodingUTF32, b->display + d0, d1 - d0};
  SBAlgorithmRef algorithm = SBAlgorithmCreate(&sequence);
  if (!algorithm) return;
  SBParagraphRef paragraph =
      SBAlgorithmCreateParagraph(algorithm, 0, d1 - d0, rtl_default ? SBLevelDefaultRTL : SBLevelDefaultLTR);
  if (paragraph) {
    const SBLevel *levels = SBParagraphGetLevelsPtr(paragraph);
    SBUInteger length = SBParagraphGetLength(paragraph);
    b->base_level = SBParagraphGetBaseLevel(paragraph);
    for (int c = first; c < end; c++) {
      txt_cluster *cluster = &b->clusters[c];
      uint32_t at = cluster->display - d0;
      cluster->level = at < length ? levels[at] : b->base_level;
      // The letters of a mark read left to right whatever surrounds it.
      if (cluster->flags & TXT_CLUSTER_MARK) cluster->level += cluster->level & 1;
    }
    SBParagraphRelease(paragraph);
  }
  SBAlgorithmRelease(algorithm);
}

// ---- Runs ----

uint16_t txt_build_style(txt_system *txt, const txt_build *b, uint16_t face) {
  txt_style style = txt_style_make(txt, face, b->key->size, b->key->weight, b->key->points);
  for (int i = 0; i < txt->styles.count; i++)
    if (!memcmp(&txt->styles.items[i], &style, sizeof(style))) return (uint16_t)i;
  BAS_PUSH(txt->allocator, &txt->styles, style);
  return (uint16_t)(txt->styles.count - 1);
}

static bool is_real_script(hb_script_t s) {
  return s != HB_SCRIPT_COMMON && s != HB_SCRIPT_INHERITED && s != HB_SCRIPT_UNKNOWN;
}

// Punctuation and digits take the script before them, or at the start the one after.
static hb_script_t *find_scripts(txt_system *txt, const txt_build *b, int first, int end) {
  hb_script_t *scripts = BAS_ARENA_ARRAY(&txt->scratch, hb_script_t, end - first);
  hb_unicode_funcs_t *unicode = hb_unicode_funcs_get_default();
  hb_script_t current = HB_SCRIPT_COMMON;
  int waiting = 0; // Clusters before the first real script.
  for (int c = first; c < end; c++) {
    for (uint32_t i = b->clusters[c].display; i < b->clusters[c + 1].display; i++) {
      hb_script_t s = hb_unicode_script(unicode, b->display[i]);
      if (!is_real_script(s)) continue;
      if (!is_real_script(current))
        for (int k = 0; k < waiting; k++) scripts[k] = s;
      current = s;
      break;
    }
    scripts[c - first] = current;
    if (!is_real_script(current)) waiting++;
  }
  return scripts;
}

static void find_faces(txt_system *txt, txt_build *b, int first, int end) {
  const txt_key *key = b->key;
  bool monospace = key->flags & TXT_MONOSPACE;
  for (int c = first; c < end; c++) {
    txt_cluster *cluster = &b->clusters[c];
    const uint32_t *cp = b->display + cluster->display;
    int count = (int)(b->clusters[c + 1].display - cluster->display);
    txt_request request = {cp, count, key->face, key->weight, monospace, key->language};
    cluster->face = txt_face_for(txt, &request, &b->pending);
    cluster->style = txt_build_style(txt, b, cluster->face == TXT_NO_FACE ? key->face : cluster->face);
  }
}

// One box for each cluster, however many code points it has.
static void shape_as_boxes(txt_system *txt, txt_build *b, int first, int end) {
  for (int c = first; c < end; c++) {
    txt_shaped_glyph box = {.glyph = TXT_BOX, .advance = b->px * 0.6f};
    b->clusters[c].glyph = txt->shaped.count;
    b->clusters[c].glyph_count = 1;
    b->clusters[c].advance = box.advance;
    BAS_PUSH(txt->allocator, &txt->shaped, box);
  }
}

static float limited(const txt_build *b, hb_position_t v) {
  // A damaged font can ask for any distance. No real glyph is this wide.
  float limit = b->px * 32.0f;
  return BAS_MAX(-limit, BAS_MIN(limit, (float)v / 64.0f));
}

static void shape_run(txt_system *txt, txt_build *b, int para_first, int para_end, int first, int end,
                      hb_script_t script) {
  const txt_cluster *head = &b->clusters[first];
  if (head->face == TXT_NO_FACE) {
    shape_as_boxes(txt, b, first, end);
    return;
  }
  uint32_t d0 = b->clusters[para_first].display, d1 = b->clusters[para_end].display;
  uint32_t from = head->display, length = b->clusters[end].display - from;
  bool rtl = head->level & 1;
  hb_buffer_t *buffer = txt->buffer;
  hb_buffer_clear_contents(buffer);
  hb_buffer_set_content_type(buffer, HB_BUFFER_CONTENT_TYPE_UNICODE);
  // The whole paragraph goes along as context, so letters join across a change of font.
  hb_buffer_add_utf32(buffer, b->display + d0, (int)(d1 - d0), from - d0, (int)length);
  hb_buffer_set_direction(buffer, rtl ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
  hb_buffer_set_script(buffer, script);
  hb_buffer_set_language(buffer, b->language);
  hb_buffer_set_flags(buffer, (hb_buffer_flags_t)((first == para_first ? HB_BUFFER_FLAG_BOT : 0) |
                                                  (end == para_end ? HB_BUFFER_FLAG_EOT : 0)));
  hb_feature_t tabular = {HB_TAG('t', 'n', 'u', 'm'), 1, HB_FEATURE_GLOBAL_START, HB_FEATURE_GLOBAL_END};
  hb_shape(txt_shaper_get(txt, txt->styles.items[head->style]), buffer, &tabular,
           b->key->flags & TXT_TABULAR ? 1 : 0);

  unsigned count = 0, position_count = 0;
  const hb_glyph_info_t *info = hb_buffer_get_glyph_infos(buffer, &count);
  const hb_glyph_position_t *position = hb_buffer_get_glyph_positions(buffer, &position_count);
  // Substitution in a hostile font can multiply glyphs, and HarfBuzz itself can run out of memory.
  if (!hb_buffer_allocation_successful(buffer) || position_count != count || count > length * 16 + 64) {
    shape_as_boxes(txt, b, first, end);
    return;
  }

  int base = txt->shaped.count;
  for (unsigned i = 0; i < count; i++)
    BAS_PUSH(txt->allocator, &txt->shaped,
             (txt_shaped_glyph){info[i].codepoint, limited(b, position[i].x_offset),
                                limited(b, position[i].y_offset), limited(b, position[i].x_advance)});

  // HarfBuzz gives glyphs from left to right with the cluster each came from. Walk them in text order and
  // share the width of glyphs that stand for several clusters.
  int cursor = first;
  for (unsigned k = 0; k < count;) {
    unsigned from_k = k;
    float advance = 0;
    int next = end;
    for (; k < count; k++) {
      unsigned i = rtl ? count - 1 - k : k;
      int c = (int)b->display_cluster[d0 + info[i].cluster];
      if (k > from_k && c > cursor) {
        next = c;
        break;
      }
      advance += txt->shaped.items[base + (int)i].advance;
    }
    // What comes before the first glyph's cluster, if anything, was removed by the font.
    int glyphs = (int)(k - from_k), clusters = next - cursor;
    float share = BAS_MAX(advance, 0.0f) / (float)clusters;
    for (int c = cursor; c < next; c++) {
      b->clusters[c].advance = share;
      if (c > cursor) b->clusters[c].flags |= TXT_CLUSTER_PART;
    }
    b->clusters[cursor].glyph = base + (int)(rtl ? count - k : from_k);
    b->clusters[cursor].glyph_count = glyphs;
    cursor = next;
  }
}

// ---- Breaks ----

static void find_breaks(txt_system *txt, txt_build *b, int first, int end) {
  uint32_t d0 = b->clusters[first].display, count = b->clusters[end].display - d0;
  char *breaks = bas_arena_alloc(&txt->scratch, count + 1);
  set_linebreaks_utf32(b->display + d0, count, b->key->language, breaks);
  for (int c = first; c + 1 < end; c++) {
    uint32_t last = b->clusters[c + 1].display - 1 - d0;
    if (breaks[last] == LINEBREAK_ALLOWBREAK && !(b->clusters[c + 1].flags & TXT_CLUSTER_PART))
      b->clusters[c].flags |= TXT_CLUSTER_BREAK;
  }
}

void txt_build_paragraph(txt_system *txt, txt_build *b, int first, int end) {
  resolve_direction(b, first, end);
  if (first == end) return;
  hb_script_t *scripts = find_scripts(txt, b, first, end);
  find_faces(txt, b, first, end);
  for (int start = first; start < end;) {
    const txt_cluster *head = &b->clusters[start];
    int stop = start + 1;
    while (stop < end && b->clusters[stop].face == head->face && b->clusters[stop].level == head->level &&
           scripts[stop - first] == scripts[start - first])
      stop++;
    shape_run(txt, b, first, end, start, stop, scripts[start - first]);
    start = stop;
  }
  if (b->key->flags & TXT_WRAP && b->key->max_width > 0) find_breaks(txt, b, first, end);
}
