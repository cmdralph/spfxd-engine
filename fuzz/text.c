// Lays out arbitrary bytes in arbitrary sizes and checks what must hold for any text: offsets stay on
// grapheme boundaries, sizes are finite, and every caret move ends somewhere in the text.
//
// The first eight bytes choose flags and sizes; the rest is the text.
#include "text/text.h"

#include <math.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

extern const unsigned char txt_builtin_font[];
extern const size_t txt_builtin_font_size;

static void ignore(void *user, const spfx_diag *diag) {
  (void)user;
  if (!diag->message || !diag->message[0]) __builtin_trap();
}

static void must(bool ok) {
  if (!ok) __builtin_trap();
}

static bool on_boundary(spfx_str text, size_t at) {
  return at == 0 || at == text.len || txt_grapheme_next(text, txt_grapheme_prev(text, at)) == at;
}

static void check_layout(txt_system *txt, const txt_layout_desc *desc) {
  const txt_layout *l = txt_layout_get(txt, desc);
  must(l == txt_layout_get(txt, desc));
  txt_size s = txt_layout_size(l);
  must(isfinite((double)s.width) && isfinite((double)s.height) && s.width >= 0 && s.height >= 0 &&
       s.lines >= 1);
  must(desc->max_lines <= 0 || !(desc->flags & TXT_WRAP) || s.lines <= desc->max_lines);

  for (int i = 0; i < 24; i++) {
    float x = s.width * (float)(i % 6) / 5.0f, y = s.height * (float)(i / 6) / 3.0f;
    txt_pos hit = txt_layout_hit(l, x, y);
    must(hit.byte <= desc->text.len && on_boundary(desc->text, hit.byte));
    spfx_rect caret = txt_layout_caret(l, hit);
    must(caret.x >= -1 && caret.x <= s.width + 1 && caret.y >= 0 && caret.y <= s.height);
  }
  float goal = -1;
  txt_pos at = {0};
  for (int i = 0; i < 64; i++) {
    at = txt_layout_move(l, at, (txt_move)(i * 5 % 8), &goal);
    must(at.byte <= desc->text.len && on_boundary(desc->text, at.byte));
  }
  // An arrow always comes to an end. So does a move by word in one paragraph; between two of opposite
  // directions, the same key leads back.
  static const txt_move moves[] = {TXT_LEFT, TXT_RIGHT, TXT_WORD_LEFT, TXT_WORD_RIGHT};
  for (int i = 0; i < (desc->flags & TXT_WRAP ? 2 : 4); i++) {
    size_t steps = 0;
    for (txt_pos from = {0}, to;; from = to) {
      to = txt_layout_move(l, from, moves[i], NULL);
      if (to.byte == from.byte && to.trailing == from.trailing) break;
      must(++steps <= desc->text.len + (size_t)s.lines + 1);
    }
  }

  spfx_rect rects[8];
  uint32_t length = (uint32_t)desc->text.len;
  must(txt_layout_rects(l, length / 4, length, rects, 8) >= 0);
  txt_glyph glyphs[64];
  int count = txt_layout_glyphs(txt, l, 0.3f, 0.6f, glyphs, 64);
  txt_atlas atlas;
  txt_atlas_get(txt, &atlas);
  for (int i = 0; i < count && i < 64; i++)
    must(glyphs[i].u + glyphs[i].uw <= atlas.width && glyphs[i].v + glyphs[i].vh <= atlas.height);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  if (size < 8) return 0;
  spfx_str text = {(const char *)data + 8, size - 8};
  for (size_t at = 0, steps = 0; at < text.len && steps < 300; steps++) {
    size_t next = txt_grapheme_next(text, at), start, end;
    must(next > at && next <= text.len && txt_grapheme_prev(text, next) == at);
    if (steps < 20) {
      txt_word_at(text, at, &start, &end);
      must(start <= at && at < end && end <= text.len && on_boundary(text, start) && on_boundary(text, end));
    }
    at = next;
  }
  size_t fit = txt_fit_bytes(text, data[0]);
  must(fit <= data[0] && fit <= text.len && on_boundary(text, fit));

  txt_desc desc = {.diag = {ignore, NULL}, .builtin_ui = {txt_builtin_font, txt_builtin_font_size}};
  txt_system *txt = txt_create(&desc);
  must(txt != NULL);
  static const char *const languages[] = {"en", "ja", "ar", "not a language", ""};
  txt_layout_desc layout = {.text = text,
                            .px = (float)data[1] / 4.0f,
                            .points = data[2],
                            .weight = (uint16_t)(data[3] * 4),
                            .flags = data[4],
                            .max_width = data[5],
                            .max_lines = data[6] % 5,
                            .language = languages[data[7] % 5],
                            .line_height = (float)(data[6] / 5)};
  check_layout(txt, &layout);
  layout.flags ^= TXT_WRAP;
  check_layout(txt, &layout);
  txt_frame(txt);
  txt_destroy(txt);
  return 0;
}
