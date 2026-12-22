// The glyph atlas: shelves of glyphs in one square of coverage, and the lookup from a glyph to its place.
#include "text/txt_internal.h"

#include FT_OUTLINE_H

#define SIDE_MAX 1000 // Texels; a glyph wider or taller than this is made smaller and scaled up.

enum { PHASES = 4, PHASE_SIZE_MAX = 32 * 64 };

void txt_glyphs_init(txt_system *txt) {
  txt_glyph_cache *atlas = &txt->atlas;
  atlas->size = TXT_ATLAS_MIN;
  atlas->pixels = bas_alloc_zero(txt->allocator, (size_t)atlas->size * (size_t)atlas->size);
  bas_map_init(&atlas->map, txt->allocator);
}

void txt_glyphs_free(txt_system *txt) {
  txt_glyph_cache *atlas = &txt->atlas;
  bas_free(txt->allocator, atlas->pixels, (size_t)atlas->size * (size_t)atlas->size);
  BAS_ARRAY_FREE(txt->allocator, &atlas->shelves);
  BAS_ARRAY_FREE(txt->allocator, &atlas->entries);
  bas_map_free(&atlas->map);
}

static void mark_dirty(txt_glyph_cache *atlas, int x, int y, int w, int h) {
  if (w <= 0 || h <= 0) return;
  bool clean = atlas->dirty_x1 <= atlas->dirty_x0;
  atlas->dirty_x0 = clean ? x : BAS_MIN(atlas->dirty_x0, x);
  atlas->dirty_y0 = clean ? y : BAS_MIN(atlas->dirty_y0, y);
  atlas->dirty_x1 = clean ? x + w : BAS_MAX(atlas->dirty_x1, x + w);
  atlas->dirty_y1 = clean ? y + h : BAS_MAX(atlas->dirty_y1, y + h);
}

void txt_atlas_get(const txt_system *txt, txt_atlas *out) {
  const txt_glyph_cache *atlas = &txt->atlas;
  *out = (txt_atlas){.pixels = atlas->pixels,
                     .width = atlas->size,
                     .height = atlas->size,
                     .dirty_x = atlas->dirty_x0,
                     .dirty_y = atlas->dirty_y0,
                     .dirty_w = atlas->dirty_x1 - atlas->dirty_x0,
                     .dirty_h = atlas->dirty_y1 - atlas->dirty_y0,
                     .epoch = atlas->epoch};
}

void txt_atlas_uploaded(txt_system *txt) {
  txt_glyph_cache *atlas = &txt->atlas;
  atlas->dirty_x0 = atlas->dirty_y0 = atlas->dirty_x1 = atlas->dirty_y1 = 0;
}

// ---- Finding room ----

// Every glyph has a clear texel on each side, shared with its neighbours, so filtering picks up nothing else.
static bool place(txt_system *txt, int w, int h, int *x, int *y) {
  txt_glyph_cache *atlas = &txt->atlas;
  int need_w = w + 1, need_h = h + 1;
  txt_shelf *best = NULL, *loose = NULL;
  int next_y = 1, bottom = atlas->sparing ? atlas->size - atlas->size / 4 : atlas->size;
  for (int i = 0; i < atlas->shelves.count; i++) {
    txt_shelf *shelf = &atlas->shelves.items[i];
    next_y = shelf->y + shelf->height;
    if (shelf->height < need_h || shelf->x + need_w > atlas->size) continue;
    if (!loose || shelf->height < loose->height) loose = shelf;
  }
  // A shelf much taller than the glyph is kept for others while there's space for a new one.
  if (loose && loose->height <= need_h + need_h / 4 + 2) best = loose;
  if (!best && next_y + need_h <= bottom && 1 + need_w <= atlas->size) {
    int height = BAS_MIN((need_h + 3) & ~3, bottom - next_y);
    BAS_PUSH(txt->allocator, &atlas->shelves, (txt_shelf){next_y, height, 1});
    best = &atlas->shelves.items[atlas->shelves.count - 1];
  }
  if (!best) best = loose;
  if (!best) return false;
  *x = best->x;
  *y = best->y;
  best->x += need_w;
  return true;
}

static void grow(txt_system *txt) {
  txt_glyph_cache *atlas = &txt->atlas;
  int old = atlas->size, size = TXT_ATLAS_MAX;
  uint8_t *pixels = bas_alloc_zero(txt->allocator, (size_t)size * (size_t)size);
  for (int row = 0; row < old; row++)
    memcpy(pixels + (size_t)row * (size_t)size, atlas->pixels + (size_t)row * (size_t)old, (size_t)old);
  bas_free(txt->allocator, atlas->pixels, (size_t)old * (size_t)old);
  atlas->pixels = pixels;
  atlas->size = size;
  mark_dirty(atlas, 0, 0, size, size);
}

static void reset(txt_glyph_cache *atlas) {
  memset(atlas->pixels, 0, (size_t)atlas->size * (size_t)atlas->size);
  atlas->shelves.count = 0;
  atlas->entries.count = 0;
  bas_map_clear(&atlas->map);
  atlas->epoch++;
  mark_dirty(atlas, 0, 0, atlas->size, atlas->size);
}

// ---- Drawing glyphs ----

typedef enum outcome { DRAWN, NO_ROOM, FAILED } outcome;

static bool find_room(txt_system *txt, txt_glyph_entry *entry) {
  int x, y;
  while (!place(txt, entry->w, entry->h, &x, &y)) {
    if (txt->atlas.size >= TXT_ATLAS_MAX) return false;
    grow(txt);
  }
  entry->x = (uint16_t)x;
  entry->y = (uint16_t)y;
  mark_dirty(&txt->atlas, x, y, entry->w, entry->h);
  return true;
}

static uint8_t *texel(const txt_glyph_cache *atlas, int x, int y) {
  return atlas->pixels + (size_t)y * (size_t)atlas->size + (size_t)x;
}

// A hollow box, for a character no font has. It must look the same everywhere, so it isn't taken from a font.
static outcome draw_box(txt_system *txt, txt_glyph_entry *entry) {
  float em = (float)entry->key.style.size / 64.0f;
  entry->w = (uint16_t)BAS_MAX(2, lroundf(em * 0.5f));
  entry->h = (uint16_t)BAS_MAX(3, lroundf(em * 0.7f));
  entry->left = (float)lroundf(em * 0.05f);
  entry->top = entry->h;
  if (!find_room(txt, entry)) return NO_ROOM;
  int line = BAS_MAX(1, (int)lroundf(em / 16.0f));
  for (int y = 0; y < entry->h; y++) {
    uint8_t *row = texel(&txt->atlas, entry->x, entry->y + y);
    bool edge = y < line || y >= entry->h - line;
    for (int x = 0; x < entry->w; x++) row[x] = edge || x < line || x >= entry->w - line ? 255 : 0;
  }
  return DRAWN;
}

static outcome draw_outline(txt_system *txt, txt_glyph_entry *entry) {
  FT_Face face = txt_face_prepare(txt, entry->key.style);
  if (!face || FT_Load_Glyph(face, entry->key.glyph, FT_LOAD_TARGET_LIGHT | FT_LOAD_NO_BITMAP)) return FAILED;
  FT_GlyphSlot slot = face->glyph;
  if (slot->format != FT_GLYPH_FORMAT_OUTLINE) return FAILED;
  if (slot->outline.n_points <= 0) return DRAWN; // A space.
  FT_Outline_Translate(&slot->outline, (FT_Pos)entry->key.phase * (64 / PHASES), 0);

  FT_BBox box;
  FT_Outline_Get_CBox(&slot->outline, &box);
  double side = BAS_MAX((double)box.xMax - (double)box.xMin, (double)box.yMax - (double)box.yMin) / 64.0;
  if (side > SIDE_MAX) {
    if (side > SIDE_MAX * 64.0) return FAILED;
    double shrink = SIDE_MAX / side;
    FT_Fixed scale = (FT_Fixed)(shrink * 65536.0);
    FT_Outline_Transform(&slot->outline, &(FT_Matrix){scale, 0, 0, scale});
    entry->scale = (float)(1.0 / shrink);
  }
  if (FT_Render_Glyph(slot, FT_RENDER_MODE_NORMAL)) return FAILED;
  const FT_Bitmap *bitmap = &slot->bitmap;
  if (!bitmap->width || !bitmap->rows) return DRAWN;
  if (bitmap->pixel_mode != FT_PIXEL_MODE_GRAY || bitmap->width > SIDE_MAX + 4 || bitmap->rows > SIDE_MAX + 4)
    return FAILED;
  entry->w = (uint16_t)bitmap->width;
  entry->h = (uint16_t)bitmap->rows;
  entry->left = (float)slot->bitmap_left;
  entry->top = (float)slot->bitmap_top;
  if (!find_room(txt, entry)) return NO_ROOM;
  for (int y = 0; y < entry->h; y++)
    memcpy(texel(&txt->atlas, entry->x, entry->y + y), bitmap->buffer + (ptrdiff_t)y * bitmap->pitch,
           entry->w);
  return DRAWN;
}

static uint64_t hash_key(const txt_glyph_key *key) {
  // Asked for every letter in every frame. Equal hashes only cost a second comparison.
  uint64_t words[2];
  _Static_assert(sizeof(*key) == sizeof(words), "the whole key is hashed");
  memcpy(words, key, sizeof(words));
  uint64_t hash = (words[0] ^ words[0] >> 32) * 0x9e3779b97f4a7c15u + words[1] * 0xd6e8feb86659fd93u;
  return hash ? hash : 1;
}

static const txt_glyph_entry *find_entry(const txt_glyph_cache *atlas, const txt_glyph_key *key) {
  uint64_t first = 0;
  bas_map_get(&atlas->map, hash_key(key), &first);
  for (uint32_t i = (uint32_t)first; i; i = atlas->entries.items[i - 1].same_hash)
    if (!memcmp(&atlas->entries.items[i - 1].key, key, sizeof(*key))) return &atlas->entries.items[i - 1];
  return NULL;
}

static const txt_glyph_entry *add_entry(txt_system *txt, txt_glyph_entry entry) {
  txt_glyph_cache *atlas = &txt->atlas;
  uint64_t hash = hash_key(&entry.key), first = 0;
  bas_map_get(&atlas->map, hash, &first);
  entry.same_hash = (uint32_t)first;
  BAS_PUSH(txt->allocator, &atlas->entries, entry);
  bas_map_set(&atlas->map, hash, (uint64_t)atlas->entries.count);
  return &atlas->entries.items[atlas->entries.count - 1];
}

// The place of a glyph in the atlas, drawing it first if needed. NULL if the atlas is full.
static const txt_glyph_entry *glyph_get(txt_system *txt, const txt_glyph_key *key) {
  const txt_glyph_entry *known = find_entry(&txt->atlas, key);
  if (known) return known;

  txt_glyph_entry entry = {.key = *key, .scale = 1};
  outcome result = key->glyph == TXT_BOX ? draw_box(txt, &entry) : draw_outline(txt, &entry);
  if (result == FAILED) {
    // The font has the character but not a usable outline. Remembering the box avoids trying again.
    entry = (txt_glyph_entry){.key = *key, .scale = 1};
    result = draw_box(txt, &entry);
  }
  return result == NO_ROOM ? NULL : add_entry(txt, entry);
}

bool txt_atlas_picture(txt_system *txt, uint64_t key, int w, int h, txt_fill_fn fill, void *user,
                       txt_glyph *out) {
  *out = (txt_glyph){0};
  int most = TXT_ATLAS_MAX - 2; // The clear texels around it.
  if (w <= 0 || h <= 0 || w > most || h > most) return false;
  txt_glyph_entry made = {.key = {.style = {.face = (uint16_t)w, .weight = (uint16_t)h},
                                  .glyph = (uint32_t)(key >> 32),
                                  .phase = (uint32_t)key},
                          .w = (uint16_t)w,
                          .h = (uint16_t)h,
                          .scale = 1};
  const txt_glyph_entry *entry = find_entry(&txt->atlas, &made.key);
  if (!entry) {
    if (!find_room(txt, &made)) {
      reset(&txt->atlas);
      if (!find_room(txt, &made)) return false;
    }
    size_t size = (size_t)w * (size_t)h;
    uint8_t *coverage = bas_alloc_zero(txt->allocator, size);
    fill(user, w, h, coverage);
    for (int y = 0; y < h; y++)
      memcpy(texel(&txt->atlas, made.x, made.y + y), coverage + (size_t)y * (size_t)w, (size_t)w);
    bas_free(txt->allocator, coverage, size);
    entry = add_entry(txt, made);
  }
  *out =
      (txt_glyph){.w = (float)w, .h = (float)h, .u = entry->x, .v = entry->y, .uw = entry->w, .vh = entry->h};
  return true;
}

// ---- Glyphs of a layout ----

// The entry a letter remembers, if it is still this glyph's. Entries move and go when the atlas starts over,
// and the letter may be shown at another phase now, so the whole key is compared and nothing else has to be
// right.
static const txt_glyph_entry *remembered(const txt_glyph_cache *atlas, uint32_t entry,
                                         const txt_glyph_key *key) {
  if (!entry || entry > (uint32_t)atlas->entries.count) return NULL;
  const txt_glyph_entry *known = &atlas->entries.items[entry - 1];
  return memcmp(&known->key, key, sizeof(*key)) ? NULL : known;
}

static float finite_or_zero(float v) {
  // Beyond this, whole pixels can't be told apart, and conversions to int would overflow.
  return v > -1e7f && v < 1e7f ? v : 0;
}

int txt_layout_glyphs(txt_system *txt, const txt_layout *layout, float x, float y, txt_glyph *out,
                      int capacity) {
  x = finite_or_zero(x);
  y = roundf(finite_or_zero(y));
  float layout_scale = layout->key.scale;
  if (layout_scale <= 0) return 0; // Text of size zero.
  bool fine = layout->key.size <= PHASE_SIZE_MAX && layout_scale == 1.0f;
  int count = 0;
  bool was_reset = false, full = false;
  // The layout is the system's own. Drawing finds out whether it fits and where its letters are.
  txt_layout *drawn = (txt_layout *)(uintptr_t)layout;
  txt->atlas.sparing = drawn->oversized;
  for (int i = 0; i < layout->glyph_count; i++) {
    txt_placed_glyph *g = &drawn->glyphs[i];
    float gx = finite_or_zero(x + g->x), left = roundf(gx);
    uint32_t phase = 0;
    if (fine && g->glyph != TXT_BOX) {
      float quarters = floorf(gx * PHASES + 0.5f);
      left = floorf(quarters / PHASES);
      phase = (uint32_t)(quarters - left * PHASES);
    }
    txt_glyph_key key = {.style = layout->styles[g->style], .glyph = g->glyph, .phase = phase};
    // Once a text that doesn't fit has filled the room, the rest of it isn't drawn only to be thrown away.
    const txt_glyph_entry *entry = remembered(&txt->atlas, g->entry, &key);
    if (!entry) entry = full ? find_entry(&txt->atlas, &key) : glyph_get(txt, &key);
    if (!entry && !was_reset && !drawn->oversized) {
      // Glyphs already written point into the old atlas, so begin again with an empty one.
      reset(&txt->atlas);
      was_reset = true;
      count = 0;
      i = -1;
      continue;
    }
    if (!entry) {
      drawn->oversized = full = true;
      if (!txt->atlas.full_reported)
        bas_report(txt->diag,
                   (spfx_diag){.severity = SPFX_WARNING,
                               .code = "text.atlas-full",
                               .hint = "Show less text at once, or fewer different large sizes."},
                   "Some letters are missing, because one text needs more different glyphs than fit.");
      txt->atlas.full_reported = true;
      continue;
    }
    g->entry = (uint32_t)(entry - txt->atlas.entries.items) + 1;
    if (!entry->w) continue;
    if (count < capacity) {
      float scale = layout_scale * entry->scale;
      // Scaled glyphs are filtered, so their soft edge needs the clear texels around them.
      int border = scale != 1.0f;
      out[count] = (txt_glyph){.x = left + (entry->left - (float)border) * scale,
                               .y = y + g->y - (entry->top + (float)border) * scale,
                               .w = (float)(entry->w + 2 * border) * scale,
                               .h = (float)(entry->h + 2 * border) * scale,
                               .u = (uint16_t)(entry->x - border),
                               .v = (uint16_t)(entry->y - border),
                               .uw = (uint16_t)(entry->w + 2 * border),
                               .vh = (uint16_t)(entry->h + 2 * border)};
    }
    count++;
  }
  txt->atlas.sparing = false;
  return count;
}
