// Opening faces and setting them to a size, weight and optical size. FreeType draws outlines, HarfBuzz reads
// characters, metrics and shaping tables; both read the same bytes.
#include "text/txt_internal.h"

#include FT_MULTIPLE_MASTERS_H
#include <hb-ot.h>

#define UPEM_MIN 16
#define UPEM_MAX 16384

// ---- Reading tables ----

static bool has_table(hb_face_t *face, hb_tag_t tag) {
  hb_blob_t *blob = hb_face_reference_table(face, tag);
  bool found = hb_blob_get_length(blob) > 0;
  hb_blob_destroy(blob);
  return found;
}

static bool name_is(hb_face_t *face, hb_ot_name_id_t id, const char *wanted) {
  char name[128];
  unsigned size = sizeof(name);
  hb_ot_name_get_utf8(face, id, HB_LANGUAGE_INVALID, &size, name);
  return !strcmp(name, wanted);
}

// True if the face, or one of the named styles of a variable face, has this PostScript name.
static bool face_is_called(hb_face_t *face, const char *postscript_name) {
  if (name_is(face, HB_OT_NAME_ID_POSTSCRIPT_NAME, postscript_name)) return true;
  unsigned count = BAS_MIN(hb_ot_var_get_named_instance_count(face), 256);
  for (unsigned i = 0; i < count; i++) {
    hb_ot_name_id_t id = hb_ot_var_named_instance_get_postscript_name_id(face, i);
    if (id != HB_OT_NAME_ID_INVALID && name_is(face, id, postscript_name)) return true;
  }
  return false;
}

// Finds the face within a file. Without a match it's the first one, whose characters are checked before use.
static int find_face(hb_blob_t *blob, int index, const char *postscript_name) {
  if (index >= 0) return index;
  int count = (int)BAS_MIN(hb_face_count(blob), 256);
  for (int i = 0; i < count; i++) {
    hb_face_t *face = hb_face_create(blob, (unsigned)i);
    bool found = face_is_called(face, postscript_name);
    hb_face_destroy(face);
    if (found) return i;
  }
  return 0;
}

static float finite_or(float value, float fallback) {
  return isfinite(value) ? value : fallback;
}

static void read_axes(txt_face *face) {
  hb_ot_var_axis_info_t axes[TXT_AXES_MAX];
  unsigned count = TXT_AXES_MAX;
  hb_ot_var_get_axis_infos(face->hb, 0, &count, axes);
  face->axis_count = (int)count;
  for (int i = 0; i < face->axis_count; i++) {
    face->axis_tag[i] = axes[i].tag;
    face->axis_default[i] = finite_or(axes[i].default_value, 0);
    face->axis_min[i] = finite_or(axes[i].min_value, face->axis_default[i]);
    face->axis_max[i] = finite_or(axes[i].max_value, face->axis_default[i]);
    if (axes[i].tag == HB_OT_TAG_VAR_AXIS_WEIGHT) face->weight_axis = i;
    if (axes[i].tag == HB_OT_TAG_VAR_AXIS_OPTICAL_SIZE) face->size_axis = i;
  }
}

// ---- Opening ----

static void face_close(txt_system *txt, txt_face *face) {
  if (face->ft) FT_Done_Face(face->ft);
  hb_font_destroy(face->probe);
  hb_face_destroy(face->hb);
  if (face->storage == TXT_MAPPED) txt_file_unmap(face->data);
  if (face->storage == TXT_COPIED)
    bas_free(txt->allocator, (void *)(uintptr_t)face->data.ptr, face->data.len);
  face->ft = NULL;
  face->hb = NULL;
  face->probe = NULL;
  face->data = (spfx_bytes){0};
  face->storage = TXT_BORROWED;
}

// Fills in the face. Returns why it can't be used, or NULL. An empty reason needs no report.
static const char *face_load(txt_system *txt, txt_face *face, int index) {
  if (!face->data.ptr || !face->data.len || face->data.len > 0x7fffffff) return "it has no usable data";
  hb_blob_t *blob =
      hb_blob_create(face->data.ptr, (unsigned)face->data.len, HB_MEMORY_MODE_READONLY, NULL, NULL);
  index = find_face(blob, index, face->ref ? face->ref->postscript_name : "");
  face->hb = hb_face_create(blob, (unsigned)index);
  hb_blob_destroy(blob);
  if (FT_New_Memory_Face(txt->ft, face->data.ptr, (FT_Long)face->data.len, index, &face->ft)) {
    face->ft = NULL;
    return "its format is unknown or it's damaged";
  }
  // Colour pictures aren't drawn yet, and such a font's outlines, if any, are empty.
  if (has_table(face->hb, HB_TAG('s', 'b', 'i', 'x')) || has_table(face->hb, HB_TAG('C', 'B', 'D', 'T')))
    return face->ref ? "" : "it holds pictures instead of outlines";
  unsigned upem = hb_face_get_upem(face->hb);
  if (!FT_IS_SCALABLE(face->ft) || !hb_face_get_glyph_count(face->hb) || upem < UPEM_MIN || upem > UPEM_MAX)
    return "it has no outlines";
  face->probe = hb_font_create(face->hb);
  read_axes(face);
  if (face->axis_count) {
    FT_Fixed defaults[TXT_AXES_MAX];
    for (int i = 0; i < face->axis_count; i++)
      defaults[i] =
          (FT_Fixed)((double)BAS_MAX(-32000.0f, BAS_MIN(32000.0f, face->axis_default[i])) * 65536.0);
    // If the libraries disagree about the axes, shapes and widths would too. Use the font as it is.
    if (FT_Set_Var_Design_Coordinates(face->ft, (FT_UInt)face->axis_count, defaults)) {
      face->axis_count = 0;
      face->weight_axis = face->size_axis = -1;
    }
  }
  face->uses_points = face->size_axis >= 0 || has_table(face->hb, HB_TAG('t', 'r', 'a', 'k'));
  return NULL;
}

uint16_t txt_face_open(txt_system *txt, spfx_bytes data, txt_storage storage, int index,
                       const txt_face_ref *ref) {
  txt_face face = {.data = data, .storage = storage, .weight_axis = -1, .size_axis = -1};
  if (ref) {
    face.ref = BAS_NEW(txt->allocator, txt_face_ref);
    *face.ref = *ref;
  }
  const char *problem =
      txt->faces.count < TXT_FACES_MAX ? face_load(txt, &face, index) : "too many fonts are open";
  if (problem) {
    face_close(txt, &face);
    if (problem[0])
      bas_report(txt->diag,
                 (spfx_diag){.severity = SPFX_WARNING,
                             .code = "text.font-unreadable",
                             .path = ref ? ref->path : NULL,
                             .hint = "Use a TrueType or OpenType font, a .ttf or .otf file."},
                 "This font can't be used: %s.", problem);
  }
  // A face the system offered stays on the list, so it isn't opened again for every character.
  bool keep = !problem || (ref && txt->faces.count < TXT_FACES_MAX);
  if (!keep) {
    if (face.ref) BAS_DELETE(txt->allocator, face.ref);
    return TXT_NO_FACE;
  }
  BAS_PUSH(txt->allocator, &txt->faces, face);
  return problem ? TXT_NO_FACE : (uint16_t)(txt->faces.count - 1);
}

void txt_faces_free(txt_system *txt) {
  for (int i = 0; i < BAS_COUNT(txt->shapers); i++) hb_font_destroy(txt->shapers[i].font);
  for (int i = 0; i < txt->faces.count; i++) {
    face_close(txt, &txt->faces.items[i]);
    if (txt->faces.items[i].ref) BAS_DELETE(txt->allocator, txt->faces.items[i].ref);
  }
  BAS_ARRAY_FREE(txt->allocator, &txt->faces);
}

// ---- Coverage ----

static bool has_glyph(const txt_face *face, uint32_t c) {
  hb_codepoint_t glyph = 0;
  return hb_font_get_nominal_glyph(face->probe, c, &glyph) && glyph;
}

// HarfBuzz composes, decomposes and replaces characters while it shapes. This follows the same rules.
static bool covers_one(const txt_face *face, uint32_t c, int depth) {
  if (txt_is_ignorable(c) || has_glyph(face, c)) return true;
  if (txt_is_space(c)) return has_glyph(face, ' ');
  if (c == 0x2011) return has_glyph(face, 0x2010);
  hb_codepoint_t a, b;
  return depth < 4 && hb_unicode_decompose(hb_unicode_funcs_get_default(), c, &a, &b) &&
         covers_one(face, a, depth + 1) && (!b || covers_one(face, b, depth + 1));
}

bool txt_face_covers(const txt_face *face, const uint32_t *cp, int count) {
  if (!face->ft) return false;
  if (count <= 0) return true;
  hb_unicode_funcs_t *unicode = hb_unicode_funcs_get_default();
  hb_codepoint_t base = cp[0];
  for (int i = 1; i < count; i++) {
    // A letter or a mark that's missing may still exist as one glyph together with its neighbour.
    if (!covers_one(face, cp[i], 0) || !covers_one(face, base, 0)) {
      if (!hb_unicode_compose(unicode, base, cp[i], &base)) return false;
    }
  }
  return covers_one(face, base, 0);
}

// ---- Styles ----

static float clamp_axis(const txt_face *face, int axis, float value) {
  return BAS_MAX(face->axis_min[axis], BAS_MIN(face->axis_max[axis], value));
}

txt_style txt_style_make(const txt_system *txt, uint16_t face, uint16_t size, uint16_t weight,
                         uint16_t points) {
  const txt_face *f = &txt->faces.items[face];
  return (txt_style){.face = face,
                     .weight = f->weight_axis >= 0 ? weight : 0,
                     .points = f->uses_points ? points : 0,
                     .size = size};
}

// The value of each axis for a style.
static void style_axes(const txt_face *face, txt_style style, float out[TXT_AXES_MAX]) {
  for (int i = 0; i < face->axis_count; i++) out[i] = face->axis_default[i];
  if (face->weight_axis >= 0) out[face->weight_axis] = clamp_axis(face, face->weight_axis, style.weight);
  if (face->size_axis >= 0)
    out[face->size_axis] = clamp_axis(face, face->size_axis, (float)style.points / 8.0f);
}

static bool same_style(txt_style a, txt_style b) {
  return !memcmp(&a, &b, sizeof(a));
}

hb_font_t *txt_shaper_get(txt_system *txt, txt_style style) {
  txt_shaper *oldest = &txt->shapers[0];
  for (int i = 0; i < BAS_COUNT(txt->shapers); i++) {
    txt_shaper *s = &txt->shapers[i];
    if (s->font && same_style(s->style, style)) {
      s->used = ++txt->shaper_clock;
      return s->font;
    }
    if (s->used < oldest->used) oldest = s;
  }
  const txt_face *face = &txt->faces.items[style.face];
  hb_font_destroy(oldest->font);
  hb_font_t *font = hb_font_create(face->hb);
  hb_font_set_scale(font, style.size, style.size);
  hb_font_set_ptem(font, (float)style.points / 8.0f);
  if (face->axis_count) {
    float values[TXT_AXES_MAX];
    hb_variation_t variations[TXT_AXES_MAX];
    style_axes(face, style, values);
    for (int i = 0; i < face->axis_count; i++) variations[i] = (hb_variation_t){face->axis_tag[i], values[i]};
    hb_font_set_variations(font, variations, (unsigned)face->axis_count);
  }
  *oldest = (txt_shaper){style, font, ++txt->shaper_clock};
  return font;
}

static float capital_height(hb_font_t *font, float ascent, float em) {
  hb_position_t stated = 0;
  hb_ot_metrics_get_position(font, HB_OT_METRICS_TAG_CAP_HEIGHT, &stated);
  float height = (float)stated / 64.0f;
  if (height > 0 && height <= ascent) return height;
  hb_codepoint_t glyph = 0;
  hb_glyph_extents_t box = {0};
  if (hb_font_get_nominal_glyph(font, 'H', &glyph)) hb_font_get_glyph_extents(font, glyph, &box);
  height = (float)box.y_bearing / 64.0f;
  return height > 0 && height <= ascent ? height : 0.7f * em;
}

txt_metrics txt_metrics_get(txt_system *txt, txt_style style) {
  float em = (float)style.size / 64.0f;
  hb_font_extents_t e = {0};
  hb_font_t *font = txt_shaper_get(txt, style);
  hb_font_get_h_extents(font, &e);
  txt_metrics m = {(float)e.ascender / 64.0f, (float)-e.descender / 64.0f, (float)e.line_gap / 64.0f};
  // A damaged font may claim anything.
  if (!(m.ascent > 0 && m.ascent <= 4 * em)) m.ascent = 0.8f * em;
  if (!(m.descent >= 0 && m.descent <= 4 * em)) m.descent = 0.2f * em;
  if (!(m.gap >= 0 && m.gap <= 4 * em)) m.gap = 0;
  m.capitals = capital_height(font, m.ascent, em);
  return m;
}

FT_Face txt_face_prepare(txt_system *txt, txt_style style) {
  txt_face *face = &txt->faces.items[style.face];
  if (!face->ft) return NULL;
  if (face->ft_style.size && same_style(face->ft_style, style)) return face->ft;
  bool same_axes =
      face->ft_style.size && face->ft_style.weight == style.weight && face->ft_style.points == style.points;
  face->ft_style = (txt_style){0};
  if (face->axis_count && !same_axes) {
    float values[TXT_AXES_MAX];
    FT_Fixed coords[TXT_AXES_MAX];
    style_axes(face, style, values);
    for (int i = 0; i < face->axis_count; i++)
      coords[i] = (FT_Fixed)((double)BAS_MAX(-32000.0f, BAS_MIN(32000.0f, values[i])) * 65536.0);
    if (FT_Set_Var_Design_Coordinates(face->ft, (FT_UInt)face->axis_count, coords)) return NULL;
  }
  if (FT_Set_Char_Size(face->ft, 0, style.size, 72, 72)) return NULL;
  face->ft_style = style;
  return face->ft;
}
