// Feeds arbitrary bytes to the font loader. A face it accepts is shaped and drawn in several ways.
#include "text/text.h"

#include <math.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

extern const unsigned char txt_builtin_font[];
extern const size_t txt_builtin_font_size;

static void count_report(void *user, const spfx_diag *diag) {
  if (diag->code && diag->message && diag->message[0]) ++*(int *)user;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  int reports = 0;
  txt_desc desc = {.diag = {count_report, &reports}, .builtin_ui = {txt_builtin_font, txt_builtin_font_size}};
  txt_system *txt = txt_create(&desc);
  if (!txt || reports) __builtin_trap();
  txt_font font = txt_font_add(txt, (spfx_bytes){data, size});
  if ((font.id == 0) != (reports == 1)) __builtin_trap();
  static const char *const texts[] = {"abc ABC fi 012", "\u0627\u0644\u0633\u0644\u0627\u0645",
                                      "\u0930\u0941\u094D\u0905 \u660E\u4E00"};
  static const float sizes[] = {9, 40, 300};
  for (int i = 0; font.id && i < 6; i++) {
    const char *text = texts[i % 3];
    txt_layout_desc layout = {.text = {text, strlen(text)},
                              .font = font,
                              .px = sizes[i % 3],
                              .weight = i & 1 ? 700 : 400,
                              .flags = i & 1 ? TXT_ELLIPSIS | TXT_TABULAR : 0,
                              .max_width = 100};
    const txt_layout *l = txt_layout_get(txt, &layout);
    txt_size s = txt_layout_size(l);
    if (!isfinite((double)s.width) || !isfinite((double)s.height) || s.width < 0 || s.height <= 0)
      __builtin_trap();
    txt_glyph glyphs[64];
    int count = txt_layout_glyphs(txt, l, 0, 0, glyphs, 64);
    txt_atlas atlas;
    txt_atlas_get(txt, &atlas);
    for (int k = 0; k < count && k < 64; k++)
      if (glyphs[k].u + glyphs[k].uw > atlas.width || glyphs[k].v + glyphs[k].vh > atlas.height)
        __builtin_trap();
  }
  txt_destroy(txt);
  return 0;
}
