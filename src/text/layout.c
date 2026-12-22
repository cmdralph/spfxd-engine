// Finished layouts: putting them together, and keeping them for as long as they are used.
#include "text/txt_internal.h"

#define KEEP_FRAMES 240                // An unused layout goes after this many frames,
#define KEEP_BYTES  ((size_t)16 << 20) // or sooner while layouts hold more than this.
#define FREE_BYTES  ((size_t)4 << 20)  // Blocks kept for reuse, over all sizes.
#define BLOCK_MIN   512
#define PX_MAX      16384.0f
#define ELLIPSIS    0x2026

// ---- Memory ----

// Blocks come in powers of two and are used again, so a counter that changes every frame allocates nothing.
static txt_layout *block_take(txt_system *txt, size_t size) {
  size_t rounded = BLOCK_MIN;
  int class = 0;
  while (rounded < size) {
    rounded *= 2;
    class++;
  }
  txt_layout *layout = NULL;
  if (class < TXT_BLOCK_CLASSES) {
    txt->block_taken[class] = txt->frame;
    layout = txt->free_blocks[class];
  }
  if (layout) {
    txt->free_blocks[class] = layout->older;
    txt->free_bytes -= rounded;
  } else {
    layout = bas_alloc(txt->allocator, rounded);
  }
  memset(layout, 0, sizeof(*layout));
  layout->block_size = rounded;
  return layout;
}

static void block_give(txt_system *txt, txt_layout *layout) {
  for (int class = 0; class < TXT_BLOCK_CLASSES; class++) {
    if (layout->block_size != (size_t)BLOCK_MIN << class) continue;
    if (txt->free_bytes + layout->block_size > FREE_BYTES) break;
    txt->free_bytes += layout->block_size;
    layout->older = txt->free_blocks[class];
    txt->free_blocks[class] = layout;
    return;
  }
  bas_free(txt->allocator, layout, layout->block_size);
}

static void free_class(txt_system *txt, int class) {
  for (txt_layout *layout = txt->free_blocks[class], *next; layout; layout = next) {
    next = layout->older;
    txt->free_bytes -= layout->block_size;
    bas_free(txt->allocator, layout, layout->block_size);
  }
  txt->free_blocks[class] = NULL;
}

// ---- The cache ----

static void list_remove(txt_system *txt, txt_layout *layout) {
  *(layout->newer ? &layout->newer->older : &txt->newest) = layout->older;
  *(layout->older ? &layout->older->newer : &txt->oldest) = layout->newer;
  layout->newer = layout->older = NULL;
}

static void list_add_newest(txt_system *txt, txt_layout *layout) {
  layout->older = txt->newest;
  *(txt->newest ? &txt->newest->newer : &txt->oldest) = layout;
  txt->newest = layout;
}

static txt_layout *first_with_hash(const txt_system *txt, uint64_t hash) {
  uint64_t value = 0;
  bas_map_get(&txt->layouts, hash, &value);
  return (txt_layout *)(uintptr_t)value;
}

static void forget(txt_system *txt, txt_layout *layout) {
  txt_layout *first = first_with_hash(txt, layout->hash);
  if (first != layout) {
    while (first->same_hash != layout) first = first->same_hash;
    first->same_hash = layout->same_hash;
  } else if (layout->same_hash) {
    bas_map_set(&txt->layouts, layout->hash, (uint64_t)(uintptr_t)layout->same_hash);
  } else {
    bas_map_remove(&txt->layouts, layout->hash);
  }
  list_remove(txt, layout);
  txt->layout_bytes -= layout->block_size;
  block_give(txt, layout);
}

void txt_layouts_age(txt_system *txt) {
  while (txt->oldest) {
    uint32_t age = txt->frame - txt->oldest->used;
    // What the last frame showed stays, or a full screen would be laid out anew every time.
    if (age <= 2 || (age <= KEEP_FRAMES && txt->layout_bytes <= KEEP_BYTES)) break;
    forget(txt, txt->oldest);
  }
  // Blocks of a size nothing has asked for in a long while.
  for (int class = 0; class < TXT_BLOCK_CLASSES; class++)
    if (txt->frame - txt->block_taken[class] > KEEP_FRAMES) free_class(txt, class);
}

void txt_layouts_free(txt_system *txt) {
  while (txt->oldest) forget(txt, txt->oldest);
  for (int class = 0; class < TXT_BLOCK_CLASSES; class++) free_class(txt, class);
}

// ---- Putting a layout together ----

static void find_ellipsis(txt_system *txt, txt_build *b) {
  if (!(b->key->flags & TXT_ELLIPSIS)) return;
  static const uint32_t dots = ELLIPSIS;
  uint16_t face = b->key->face;
  if (!txt_face_covers(&txt->faces.items[face], &dots, 1)) face = txt->builtin_ui;
  b->ellipsis_style = txt_build_style(txt, b, face);
  hb_font_t *font = txt_shaper_get(txt, txt->styles.items[b->ellipsis_style]);
  hb_codepoint_t glyph = 0;
  if (!hb_font_get_nominal_glyph(font, ELLIPSIS, &glyph)) return;
  b->ellipsis_glyph = glyph;
  float advance = (float)hb_font_get_glyph_h_advance(font, glyph) / 64.0f;
  b->ellipsis_width = BAS_MAX(0.0f, BAS_MIN(advance, 4.0f * b->px));
}

typedef struct placer {
  const txt_system *txt;
  const txt_build *b;
  txt_layout *layout;
  float baseline; // Of the current line, from the top of the layout.
} placer;

static void place_glyph(placer *p, const txt_shaped_glyph *g, uint16_t style, double x) {
  float scale = p->b->key->scale;
  p->layout->glyphs[p->layout->glyph_count++] =
      (txt_placed_glyph){.glyph = g->glyph,
                         .x = (float)((x + (double)g->dx) * (double)scale),
                         .y = p->baseline - roundf(g->dy * scale),
                         .style = style};
}

// The glyphs of the group that ends at cluster `last`, starting at x.
static void place_group(placer *p, int last, double x) {
  const txt_cluster *owner = &p->b->clusters[last];
  while (owner->flags & TXT_CLUSTER_PART) owner--;
  for (int i = 0; i < owner->glyph_count; i++) {
    const txt_shaped_glyph *g = &p->txt->shaped.items[owner->glyph + i];
    place_glyph(p, g, owner->style, x);
    x += (double)g->advance;
  }
}

static void place_line(placer *p, const txt_line *line) {
  const txt_build *b = p->b;
  double scale = (double)b->key->scale;
  double x = (double)line->x;
  txt_shaped_glyph dots = {.glyph = b->ellipsis_glyph};
  bool has_dots = line->ellipsis && b->ellipsis_glyph;
  if (line->ellipsis && line->rtl) {
    if (has_dots) place_glyph(p, &dots, b->ellipsis_style, x);
    x += (double)b->ellipsis_width;
  }
  for (uint32_t i = line->first; i < line->end; i++) {
    uint32_t c = p->layout->order[i];
    const txt_cluster *cluster = &b->clusters[c];
    bool part = cluster->flags & TXT_CLUSTER_PART;
    bool goes_on = c + 1 < line->end && b->clusters[c + 1].flags & TXT_CLUSTER_PART;
    // At the left end of a group, which is its last cluster if it runs right to left.
    if (cluster->level & 1 ? !goes_on : !part) {
      int last = (int)c;
      while (last + 1 < (int)line->end && b->clusters[last + 1].flags & TXT_CLUSTER_PART) last++;
      place_group(p, last, x);
    }
    p->layout->cells[c] = (txt_cell){.byte = cluster->byte,
                                     .x = (float)(x * scale),
                                     .w = (float)((double)cluster->advance * scale),
                                     .level = cluster->level,
                                     .flags = cluster->flags};
    x += (double)cluster->advance;
  }
  if (has_dots && !line->rtl) place_glyph(p, &dots, b->ellipsis_style, x);
}

static txt_layout *finish(txt_system *txt, txt_build *b) {
  int line_count = txt->lines.count;
  uint32_t cells = txt->lines.items[line_count - 1].end;
  size_t glyphs = 0;
  float width = 0;
  for (uint32_t c = 0; c < cells; c++) glyphs += (size_t)b->clusters[c].glyph_count;
  for (int i = 0; i < line_count; i++) {
    width = BAS_MAX(width, txt->lines.items[i].width);
    glyphs += txt->lines.items[i].ellipsis;
  }

  size_t lines_at = sizeof(txt_layout);
  size_t cells_at = lines_at + sizeof(txt_line) * (size_t)line_count;
  size_t order_at = cells_at + sizeof(txt_cell) * cells;
  size_t glyphs_at = order_at + sizeof(uint32_t) * cells;
  size_t styles_at = glyphs_at + sizeof(txt_placed_glyph) * glyphs;
  size_t text_at = styles_at + sizeof(txt_style) * (size_t)txt->styles.count;
  txt_layout *layout = block_take(txt, text_at + b->text.len);
  char *memory = (char *)layout;
  layout->lines = (txt_line *)(void *)(memory + lines_at);
  layout->cells = (txt_cell *)(void *)(memory + cells_at);
  layout->order = (uint32_t *)(void *)(memory + order_at);
  layout->glyphs = (txt_placed_glyph *)(void *)(memory + glyphs_at);
  layout->styles = (txt_style *)(void *)(memory + styles_at);
  layout->text = memory + text_at;
  memcpy(layout->lines, txt->lines.items, sizeof(txt_line) * (size_t)line_count);
  if (txt->styles.count)
    memcpy(layout->styles, txt->styles.items, sizeof(txt_style) * (size_t)txt->styles.count);
  if (b->text.len) memcpy(memory + text_at, b->text.ptr, b->text.len);
  memcpy(&layout->key, b->key, sizeof(txt_key));
  layout->cell_count = (int)cells;
  layout->line_count = line_count;
  layout->end_byte = b->clusters[cells].byte;

  // Whole pixels, so every baseline falls on one. A metric that is whole but for rounding isn't rounded up.
  float scale = b->key->scale;
  txt_metrics m =
      txt_metrics_get(txt, txt_style_make(txt, b->key->face, b->key->size, b->key->weight, b->key->points));
  float gap = roundf(m.gap * scale), above = ceilf(m.ascent * scale - 0.01f);
  layout->size.ascent = floorf(gap / 2) + above;
  layout->size.line_height = gap + above + ceilf(m.descent * scale - 0.01f);
  layout->size.capitals = m.capitals * scale;
  if (b->key->line_height > 0) {
    layout->size.ascent += floorf((b->key->line_height - layout->size.line_height) / 2);
    layout->size.line_height = b->key->line_height;
  }
  layout->size.width = width * scale;
  layout->size.height = layout->size.line_height * (float)line_count;
  layout->size.lines = line_count;
  layout->size.cut = b->cut;
  layout->size.pending = b->pending;

  placer p = {.txt = txt, .b = b, .layout = layout};
  for (int i = 0; i < line_count; i++) {
    txt_line *line = &layout->lines[i];
    line->x = line->rtl ? width - line->width : 0;
    p.baseline = layout->size.line_height * (float)i + layout->size.ascent;
    txt_order_line(b->clusters, line, layout->order + line->first);
    place_line(&p, line);
    line->x *= scale;
    line->width *= scale;
  }
  return layout;
}

static txt_layout *build(txt_system *txt, const txt_key *key, spfx_str text) {
  bas_arena_reset(&txt->scratch);
  txt->shaped.count = txt->styles.count = txt->lines.count = 0;
  txt_build b = {.key = key,
                 .text = text,
                 .language = hb_language_from_string(key->language, -1),
                 .px = (float)key->size / 64.0f,
                 .limit = key->scale > 0 ? key->max_width / key->scale : 0};
  txt_build_clusters(txt, &b);
  find_ellipsis(txt, &b);
  for (int first = 0;;) {
    int end = first;
    while (end < b.cluster_count && !(b.clusters[end].flags & TXT_CLUSTER_NEWLINE)) end++;
    txt_build_paragraph(txt, &b, first, end);
    if (!txt_build_lines(txt, &b, first, end) || end == b.cluster_count) break;
    first = end + 1;
  }
  return finish(txt, &b);
}

// ---- Asking for a layout ----

// Whether a layout that waits for fonts is worth making anew: on its first use in a frame that has time left
// to ask. A long one costs more to make, so it waits longer between tries.
static bool try_again(const txt_system *txt, const txt_layout *layout) {
  return layout->size.pending && layout->used != txt->frame &&
         txt->frame - layout->built >= 1 + layout->key.text_len / 8192 &&
         txt->asked_ns < (uint64_t)TXT_SYSTEM_FONT_MS * 1000000u;
}

// NaN, infinity and negative numbers count as zero.
static float sane(float v, float max) {
  return v > 0 && isfinite(v) ? BAS_MIN(v, max) : 0;
}

static void make_key(txt_system *txt, const txt_layout_desc *desc, txt_key *key, spfx_str *text) {
  memset(key, 0, sizeof(*key));
  key->flags = desc->flags & (TXT_WRAP | TXT_ELLIPSIS | TXT_MONOSPACE | TXT_TABULAR | TXT_SHOW_CONTROLS |
                              TXT_PASSWORD | TXT_RTL);
  size_t limit = key->flags & TXT_WRAP ? TXT_PARAGRAPH_MAX_BYTES : TXT_LINE_MAX_BYTES;
  *text = desc->text.ptr ? desc->text : SPFX_STR("");
  if (text->len > limit) {
    text->len = txt_fit_bytes(*text, limit);
    key->over = 1;
  }
  key->text_len = (uint32_t)text->len;
  key->generation = txt->generation;

  // Glyphs are made at the size asked for, in 64ths, unless that's too large or nothing at all.
  float px = sane(desc->px, PX_MAX), made = BAS_MAX(1.0f, BAS_MIN(px, (float)TXT_GLYPH_MAX_PX));
  key->size = (uint16_t)lroundf(made * 64.0f);
  key->scale = px == made ? 1.0f : px / made;
  float points = sane(desc->points, 4096.0f);
  key->points = (uint16_t)lroundf((points > 0 ? points : BAS_MIN(px, 4096.0f)) * 8.0f);
  key->weight = desc->weight ? (uint16_t)BAS_MAX(1, BAS_MIN(1000, desc->weight)) : 400;
  if (key->flags & (TXT_WRAP | TXT_ELLIPSIS)) key->max_width = sane(desc->max_width, 1e7f);
  if (key->flags & TXT_WRAP) key->max_lines = BAS_MAX(0, desc->max_lines);
  float line_height = sane(desc->line_height, PX_MAX);
  // Text of size zero takes no room, whatever its lines would.
  if (line_height > 0 && px > 0) key->line_height = BAS_MAX(1.0f, roundf(line_height));

  size_t language = desc->language ? strlen(desc->language) : 0;
  if (language && language < TXT_LANGUAGE_MAX)
    memcpy(key->language, desc->language, language);
  else
    memcpy(key->language, txt->language, TXT_LANGUAGE_MAX);

  int asked = (int)desc->font.id - 1;
  key->face = asked >= 0 && asked < txt->faces.count && txt->faces.items[asked].added
                  ? (uint16_t)asked
                  : txt_default_face(txt, key->flags & TXT_MONOSPACE, key->weight);
}

const txt_layout *txt_layout_get(txt_system *txt, const txt_layout_desc *desc) {
  txt_key key;
  spfx_str text;
  make_key(txt, desc, &key, &text);
  uint64_t hash = bas_hash(&key, sizeof(key), bas_hash_str(text));
  hash = hash ? hash : 1;
  txt_layout *first = first_with_hash(txt, hash);
  for (txt_layout *layout = first; layout; layout = layout->same_hash) {
    if (memcmp(&layout->key, &key, sizeof(key)) || (text.len && memcmp(layout->text, text.ptr, text.len)))
      continue;
    if (try_again(txt, layout)) {
      forget(txt, layout);
      first = first_with_hash(txt, hash);
      break;
    }
    layout->used = txt->frame;
    txt->pending |= layout->size.pending;
    if (layout != txt->newest) {
      list_remove(txt, layout);
      list_add_newest(txt, layout);
    }
    return layout;
  }
  txt_layout *layout = build(txt, &key, text);
  layout->hash = hash;
  layout->same_hash = first;
  layout->used = layout->built = txt->frame;
  bas_map_set(&txt->layouts, hash, (uint64_t)(uintptr_t)layout);
  list_add_newest(txt, layout);
  txt->layout_bytes += layout->block_size;
  txt->pending |= layout->size.pending;
  return layout;
}

bool txt_pending(const txt_system *txt) {
  return txt->pending;
}

txt_size txt_layout_size(const txt_layout *layout) {
  return layout->size;
}
