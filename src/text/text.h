// The text stack: fonts, shaping, direction, line breaking, caret geometry and the glyph atlas.
//
// Private to libspfx. Programs declare text through spfx/ui.h, which keeps FreeType, HarfBuzz, SheenBidi and
// libunibreak replaceable behind this file. It makes no graphics calls, so its tests need no window: the
// atlas is memory with a dirty rectangle that the UI's painter uploads.
//
// Rules that hold for every function here:
//  - Positions are device pixels, +Y down. Offsets are bytes into the UTF-8 given, on grapheme boundaries.
//  - A text system belongs to the thread that created it.
//  - Font bytes are hostile: a face FreeType or HarfBuzz rejects is reported and never used.
#ifndef TXT_TEXT_H
#define TXT_TEXT_H

#include "base/base.h"

#define TXT_LINE_MAX_BYTES      4096u  // Longer unwrapped text is cut.
#define TXT_PARAGRAPH_MAX_BYTES 65536u // Longer wrapped text is cut.
#define TXT_ATLAS_MIN           1024
#define TXT_ATLAS_MAX           2048
#define TXT_GLYPH_MAX_PX        256 // Larger text is rendered at this size and scaled.
// How long a frame may spend asking the system for fonts, in ms, beyond the one question under way.
// Characters still waiting show as boxes, and their layout says it is pending.
#define TXT_SYSTEM_FONT_MS 8

typedef struct txt_system txt_system;
typedef struct txt_layout txt_layout;
typedef struct txt_font {
  uint16_t id; // 0: the system's UI face, or the built-in one.
} txt_font;

// ---- Installed fonts ----

// One implementation per system: CoreText (_mac), DirectWrite (_win, a C++ shim), fontconfig loaded at run
// time (_linux). The web has none. Tests pass their own.
typedef struct txt_face_ref {
  char path[1024];
  int32_t index;             // Face within a collection; -1: find it by postscript_name.
  char postscript_name[128]; // CoreText names a face, not its position.
} txt_face_ref;

typedef struct txt_face_request {
  const uint32_t *code_points; // One grapheme cluster.
  int count;
  const char *language;
  uint16_t weight;
  bool monospace, emoji;
  int attempt; // 0: the best face; 1, 2...: the next ones, after a face that couldn't be used.
} txt_face_request;

typedef struct txt_os_fonts {
  void *user;
  bool (*ui_face)(void *user, bool monospace, uint16_t weight, txt_face_ref *out);
  bool (*fallback_face)(void *user, const txt_face_request *request, txt_face_ref *out);
  void (*destroy)(void *user);
} txt_os_fonts;

// For providers, whose lists can name one face several times: counts each face once, so that attempt n is the
// n-th different one. Starts cleared but for `skip`.
typedef struct txt_face_picker {
  int skip; // Different faces still to pass over.
  int count;
  uint64_t passed[16];
} txt_face_picker;
// True if this is the face wanted. A repeat of one seen before doesn't count, and isn't wanted.
bool txt_face_pick(txt_face_picker *picker, const txt_face_ref *candidate);
// Marks a face as seen, such as one that was offered already.
void txt_face_pass(txt_face_picker *picker, const txt_face_ref *face);

// The provider for this system; all NULL where there is none.
txt_os_fonts txt_os_fonts_create(spfx_allocator allocator);

// ---- System and fonts ----

typedef struct txt_desc {
  spfx_allocator allocator;
  spfx_diag_sink diag;
  spfx_bytes builtin_ui;   // The bundled face. Not copied; must outlive the system.
  spfx_bytes builtin_mono; // Empty: use builtin_ui.
  txt_os_fonts os;         // Zero: bundled and added fonts only. Owned from here on.
  const char *language;    // BCP 47; NULL: "en".
  // What TXT_SYSTEM_FONT_MS is measured with; NULL: the system's clock. Tests pass their own.
  uint64_t (*clock_ns)(void *user);
  void *clock_user;
} txt_desc;

// Creates the system with its own FreeType library. NULL if the built-in face cannot be loaded.
txt_system *txt_create(const txt_desc *desc);
// Frees fonts, layouts and the atlas. NULL is ignored.
void txt_destroy(txt_system *txt);
// Adds a face; the bytes are copied. It is also a fallback, in the order added. Id 0 if unreadable.
txt_font txt_font_add(txt_system *txt, spfx_bytes data);
// Starts a frame: layouts used from now on stay valid until the next call, and so do glyphs unless the atlas
// starts over, which changes its epoch.
void txt_frame(txt_system *txt);

// ---- Layouts ----

enum {
  TXT_WRAP = 1 << 0,     // Break at max_width.
  TXT_ELLIPSIS = 1 << 1, // Mark cut text.
  TXT_MONOSPACE = 1 << 2,
  TXT_TABULAR = 1 << 3,       // The font's tabular digits.
  TXT_SHOW_CONTROLS = 1 << 4, // Draw direction controls as visible marks.
  TXT_PASSWORD = 1 << 5,      // A bullet per grapheme; offsets still refer to the real text.
  TXT_RTL = 1 << 6            // Base direction right to left when no strong character decides it.
};

typedef struct txt_layout_desc {
  spfx_str text;
  txt_font font;
  float px;        // Device pixels per em.
  float points;    // Size in points, for the optical size axis.
  uint16_t weight; // 0: 400.
  uint32_t flags;
  float max_width;      // Pixels; 0: no limit.
  int max_lines;        // 0: no limit.
  const char *language; // NULL: the system's.
  // Pixels from one baseline to the next, rounded to whole ones; 0: the font's. The difference is split
  // evenly above and below each line, so lines may also overlap. Negative or not finite counts as 0.
  float line_height;
} txt_layout_desc;

// Shapes, orders and breaks the text, or returns the cached layout of an equal description. Owned by the
// system and valid until the next txt_frame. Never NULL.
const txt_layout *txt_layout_get(txt_system *txt, const txt_layout_desc *desc);

typedef struct txt_size {
  float width, height;
  // Of the first line. An empty text still has them. `capitals`: how far capital letters reach above the
  // baseline, not rounded.
  float ascent, line_height, capitals;
  int lines;
  bool cut; // Text was left out: ellipsis, max_lines or a byte limit.
  // Some characters show as boxes or in another face for now. Ask again in later frames: the layout will
  // change, and its size may too.
  bool pending;
} txt_size;
txt_size txt_layout_size(const txt_layout *layout);
// Whether a layout given out since txt_frame is pending, so another frame is worth making.
bool txt_pending(const txt_system *txt);

// ---- Caret, selection and movement ----

typedef struct txt_pos {
  uint32_t byte;
  bool trailing; // Which side, where a wrap or a change of direction gives one offset two places.
} txt_pos;

// Where to draw the caret: top left and height, relative to the layout's top left.
spfx_rect txt_layout_caret(const txt_layout *layout, txt_pos pos);
// The position nearest a point, always on a grapheme boundary.
txt_pos txt_layout_hit(const txt_layout *layout, float x, float y);
// Rectangles covering bytes [from, to); direction changes need several per line. Writes at most `capacity`
// and returns how many there are.
int txt_layout_rects(const txt_layout *layout, uint32_t from, uint32_t to, spfx_rect *out, int capacity);

typedef enum txt_move {
  TXT_LEFT,
  TXT_RIGHT, // One grapheme on screen. The first paragraph's direction says which way leads to the next line.
  TXT_WORD_LEFT,
  TXT_WORD_RIGHT, // The same way, to the next place where a word begins or ends.
  TXT_UP,
  TXT_DOWN,
  TXT_LINE_START,
  TXT_LINE_END
} txt_move;
// `goal_x` keeps the column over several vertical moves; pass it back unchanged, or negative to reset.
txt_pos txt_layout_move(const txt_layout *layout, txt_pos from, txt_move move, float *goal_x);

// Boundaries in plain text, for editing. Offsets are clamped to the text.
size_t txt_grapheme_next(spfx_str text, size_t offset);
size_t txt_grapheme_prev(spfx_str text, size_t offset);
void txt_word_at(spfx_str text, size_t offset, size_t *start, size_t *end);
// The longest prefix of at most `capacity` bytes that ends on a grapheme boundary.
size_t txt_fit_bytes(spfx_str text, size_t capacity);

// ---- Glyphs and the atlas ----

typedef struct txt_glyph {
  float x, y, w, h;      // Destination, device pixels.
  uint16_t u, v, uw, vh; // Source, atlas texels.
} txt_glyph;

// Glyph rectangles for a layout whose top left is at (x, y), rasterising what is missing. Baselines snap to
// whole pixels; the horizontal fraction picks one of four phases. Writes at most `capacity` and returns how
// many there are. A layout that needs more than the whole atlas misses glyphs, starts the atlas over only the
// first time, and after that leaves part of it to other text.
int txt_layout_glyphs(txt_system *txt, const txt_layout *layout, float x, float y, txt_glyph *out,
                      int capacity);

// Writes a picture of `w` by `h` texels, row by row without gaps, into memory that starts out clear. It must
// not call the text system.
typedef void (*txt_fill_fn)(void *user, int w, int h, uint8_t *coverage);
// Finds the picture stored under this key and size, or makes room and has `fill` draw it. The keys belong to
// src/ui. Sets the source rectangle of `out` and its w and h, one pixel per texel; x and y are 0. Like a
// glyph, it can start the atlas over (see `epoch`) and is drawn again after that. False, with `out` cleared,
// if the size is zero or too large even for an empty atlas.
bool txt_atlas_picture(txt_system *txt, uint64_t key, int w, int h, txt_fill_fn fill, void *user,
                       txt_glyph *out);

typedef struct txt_atlas {
  const uint8_t *pixels; // One byte of coverage per texel, width * height.
  int width, height;
  int dirty_x, dirty_y, dirty_w, dirty_h; // Changed since txt_atlas_uploaded.
  uint32_t epoch;                         // Changes when glyphs moved: everything recorded before is stale.
} txt_atlas;

void txt_atlas_get(const txt_system *txt, txt_atlas *out);
void txt_atlas_uploaded(txt_system *txt);

#endif
