#include "text/txt_internal.h"

#include <SDL3/SDL_timer.h>

// Only what fonts of today need, which leaves out old formats' parsers and a third of FreeType.
extern const FT_Module_Class autofit_module_class;
extern const FT_Module_Class tt_driver_class;
extern const FT_Module_Class cff_driver_class;
extern const FT_Module_Class psaux_module_class;
extern const FT_Module_Class psnames_module_class;
extern const FT_Module_Class pshinter_module_class;
extern const FT_Module_Class sfnt_module_class;
extern const FT_Module_Class ft_smooth_renderer_class;
#if defined(__APPLE__)
extern const FT_Module_Class hvf_driver_class;
#endif

// A damaged font can ask for any amount of memory. FreeType handles a refusal.
#define FT_BLOCK_MAX ((size_t)64 << 20)
#define FT_TOTAL_MAX ((size_t)512 << 20)

// Ahead of every block given to FreeType: its size, and links to the others. FreeType 2.15 forgets the
// variation tables of Apple's outline format when such a face is closed, so what's left at the end is freed
// from here.
struct txt_ft_block {
  size_t size; // With this header.
  txt_ft_block *previous, *next;
  void *padding; // Keeps what follows aligned to 16 bytes.
};
SPFX_STATIC_ASSERT(sizeof(txt_ft_block) % 16 == 0, "FreeType's blocks stay aligned");

static void ft_unlink(txt_system *txt, txt_ft_block *block) {
  *(block->previous ? &block->previous->next : &txt->ft_blocks) = block->next;
  if (block->next) block->next->previous = block->previous;
  txt->ft_bytes -= block->size;
}

static void *ft_realloc(FT_Memory memory, long old_size, long new_size, void *ptr) {
  txt_system *txt = memory->user;
  (void)old_size; // Not always what was asked for; the header is.
  txt_ft_block *block = ptr ? (txt_ft_block *)ptr - 1 : NULL;
  size_t old = block ? block->size : 0, size = (size_t)new_size + sizeof(*block);
  if (new_size <= 0 || size > FT_BLOCK_MAX || txt->ft_bytes - old + size > FT_TOTAL_MAX) return NULL;
  if (block) ft_unlink(txt, block);
  block = bas_realloc(txt->allocator, block, old, size);
  *block = (txt_ft_block){.size = size, .next = txt->ft_blocks};
  if (block->next) block->next->previous = block;
  txt->ft_blocks = block;
  txt->ft_bytes += size;
  return block + 1;
}

static void *ft_alloc(FT_Memory memory, long size) {
  return ft_realloc(memory, 0, size, NULL);
}

static void ft_free(FT_Memory memory, void *ptr) {
  txt_system *txt = memory->user;
  if (!ptr) return;
  txt_ft_block *block = (txt_ft_block *)ptr - 1;
  ft_unlink(txt, block);
  bas_free(txt->allocator, block, block->size);
}

static bool start_freetype(txt_system *txt) {
  static const FT_Module_Class *const modules[] = {
      &sfnt_module_class,       &psnames_module_class, &psaux_module_class, &pshinter_module_class,
      &autofit_module_class,    &tt_driver_class,      &cff_driver_class,
#if defined(__APPLE__)
      &hvf_driver_class,
#endif
      &ft_smooth_renderer_class};
  txt->ft_memory = (struct FT_MemoryRec_){txt, ft_alloc, ft_free, ft_realloc};
  if (FT_New_Library(&txt->ft_memory, &txt->ft)) {
    txt->ft = NULL;
    return false;
  }
  for (int i = 0; i < BAS_COUNT(modules); i++)
    if (FT_Add_Module(txt->ft, modules[i])) return false;
  return true;
}

static uint64_t system_clock(void *user) {
  (void)user;
  return SDL_GetTicksNS();
}

txt_system *txt_create(const txt_desc *desc) {
  spfx_allocator a = bas_allocator_or_default(desc->allocator);
  txt_system *txt = BAS_NEW(a, txt_system);
  txt->allocator = a;
  txt->diag = desc->diag;
  txt->os = desc->os;
  txt->clock_ns = desc->clock_ns ? desc->clock_ns : system_clock;
  txt->clock_user = desc->clock_user;
  spfx_str language = bas_str(desc->language && desc->language[0] ? desc->language : "en");
  if (language.len >= TXT_LANGUAGE_MAX) language = SPFX_STR("en");
  memcpy(txt->language, language.ptr, language.len);
  bas_arena_init(&txt->scratch, a, 0);
  bas_map_init(&txt->fallbacks, a);
  bas_map_init(&txt->layouts, a);
  txt->buffer = hb_buffer_create();
  txt_glyphs_init(txt);

  bool ready = start_freetype(txt);
  if (!ready)
    bas_report(txt->diag, (spfx_diag){.severity = SPFX_ERROR, .code = "text.no-freetype"},
               "Text can't be drawn, because the font library didn't start.");
  if (ready) {
    txt->builtin_ui = txt_face_open(txt, desc->builtin_ui, TXT_BORROWED, 0, NULL);
    ready = txt->builtin_ui != TXT_NO_FACE;
  }
  if (ready) {
    txt->builtin_mono = desc->builtin_mono.len ? txt_face_open(txt, desc->builtin_mono, TXT_BORROWED, 0, NULL)
                                               : txt->builtin_ui;
    if (txt->builtin_mono == TXT_NO_FACE) txt->builtin_mono = txt->builtin_ui;
  }
  if (ready) return txt;
  txt_destroy(txt);
  return NULL;
}

void txt_destroy(txt_system *txt) {
  if (!txt) return;
  txt_layouts_free(txt);
  txt_glyphs_free(txt);
  txt_faces_free(txt);
  if (txt->ft) FT_Done_Library(txt->ft);
  while (txt->ft_blocks) ft_free(&txt->ft_memory, txt->ft_blocks + 1);
  hb_buffer_destroy(txt->buffer);
  if (txt->os.destroy) txt->os.destroy(txt->os.user);
  txt_fallbacks_free(txt);
  bas_map_free(&txt->layouts);
  BAS_ARRAY_FREE(txt->allocator, &txt->shaped);
  BAS_ARRAY_FREE(txt->allocator, &txt->styles);
  BAS_ARRAY_FREE(txt->allocator, &txt->lines);
  bas_arena_free(&txt->scratch);
  spfx_allocator a = txt->allocator;
  BAS_DELETE(a, txt);
}

txt_font txt_font_add(txt_system *txt, spfx_bytes data) {
  spfx_bytes copy = {0};
  if (data.ptr && data.len && data.len <= 0x7fffffff) {
    void *bytes = bas_alloc(txt->allocator, data.len);
    memcpy(bytes, data.ptr, data.len);
    copy = (spfx_bytes){bytes, data.len};
  }
  uint16_t face = txt_face_open(txt, copy, TXT_COPIED, 0, NULL);
  if (face == TXT_NO_FACE) return (txt_font){0};
  txt->faces.items[face].added = true;
  // Texts laid out so far may look different now.
  txt->generation++;
  txt_fallbacks_forget(txt);
  return (txt_font){(uint16_t)(face + 1)};
}

void txt_frame(txt_system *txt) {
  txt->frame++;
  txt->asked_ns = 0;
  txt->pending = false;
  txt_layouts_age(txt);
}
