// Shared by the files of the text module only.
#ifndef TXT_INTERNAL_H
#define TXT_INTERNAL_H

#include "text/text.h"

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_MODULE_H
#include <hb.h>
#include <math.h>

#define TXT_CLUSTER_MAX  64   // Longer grapheme clusters are split; no language comes near.
#define TXT_LANGUAGE_MAX 36   // Room for a language tag and its NUL.
#define TXT_FACES_MAX    1024 // Fonts open at once.
#define TXT_AXES_MAX     16   // Later axes of a variable font keep their default.
#define TXT_NO_FACE      0xffff
#define TXT_BOX          0xffffffffu // Glyph number of the missing-glyph box, which belongs to no face.

// ---- Code points and boundaries (segment.c) ----

enum { TXT_WORD_START = 1, TXT_WORD_END = 2 };

// Sets ends[i] to 1 where a grapheme ends after code point i, else to 0.
void txt_mark_graphemes(const uint32_t *code_points, int count, uint8_t *ends);
// Sets TXT_WORD_START on the first and TXT_WORD_END on the last code point of each word, leaving out spaces
// and punctuation. Words begin and end on the grapheme boundaries given. `scratch` holds a byte for each code
// point.
void txt_mark_words(const uint32_t *code_points, int count, char *scratch, const uint8_t *grapheme_ends,
                    uint8_t *marks);
bool txt_is_newline(uint32_t code_point);
bool txt_is_space(uint32_t code_point);     // Any space, also one that never breaks.
bool txt_is_ignorable(uint32_t code_point); // Draws nothing and needs no glyph.
// "RLO" and so on for a character that only steers direction, else NULL.
const char *txt_direction_control(uint32_t code_point);

// ---- Font files (font_file.c) ----

// Maps a file for reading. False if it can't be opened or is empty.
bool txt_file_map(const char *path, spfx_bytes *out);
void txt_file_unmap(spfx_bytes bytes);

// ---- Faces (font.c, fallback.c) ----

// A face at one size, with the values of the axes it has. Eight bytes without gaps, so it's its own key.
typedef struct txt_style {
  uint16_t face;
  uint16_t weight; // 0 if the face has no weight axis.
  uint16_t points; // Eighths of a point; 0 if the face looks the same at every size.
  uint16_t size;   // Pixels per em in 64ths, at most TXT_GLYPH_MAX_PX.
} txt_style;
SPFX_STATIC_ASSERT(sizeof(txt_style) == 8, "txt_style is compared as memory");

typedef enum txt_storage { TXT_BORROWED, TXT_COPIED, TXT_MAPPED } txt_storage;

typedef struct txt_face {
  FT_Face ft; // NULL: this face couldn't be used, and is remembered so it isn't tried again.
  hb_face_t *hb;
  hb_font_t *probe; // Answers which characters the face has.
  spfx_bytes data;
  txt_storage storage;
  txt_face_ref *ref; // What the system called it; NULL for bundled and added faces.
  bool added;        // By the program, so it's a fallback.
  bool uses_points;
  int axis_count, weight_axis, size_axis; // Axis -1: none.
  float axis_min[TXT_AXES_MAX], axis_default[TXT_AXES_MAX], axis_max[TXT_AXES_MAX];
  uint32_t axis_tag[TXT_AXES_MAX];
  txt_style ft_style; // What `ft` is set to now. Size 0: nothing.
} txt_face;

typedef struct txt_shaper {
  txt_style style;
  hb_font_t *font;
  uint64_t used;
} txt_shaper;

typedef struct txt_metrics {
  float ascent, descent, gap; // Pixels, none negative.
  float capitals;             // Height of capital letters.
} txt_metrics;

// ---- Layouts (layout.c, shape.c, lines.c, caret.c) ----

enum {
  TXT_CLUSTER_SPACE = 1 << 0,   // May hang over the end of a line.
  TXT_CLUSTER_NEWLINE = 1 << 1, // Ends its line and draws nothing.
  TXT_CLUSTER_PART = 1 << 2,    // Shares the glyphs of the cluster before it, as in a ligature.
  TXT_CLUSTER_BREAK = 1 << 3,   // A line may end after it.
  TXT_CLUSTER_WORD_START = 1 << 4,
  TXT_CLUSTER_WORD_END = 1 << 5,
  TXT_CLUSTER_MARK = 1 << 6 // Stands for a direction control.
};

// One grapheme while its layout is being built.
typedef struct txt_cluster {
  uint32_t byte;    // Where it starts in the text.
  uint32_t display; // Where it starts in the code points that are drawn.
  float advance;
  int glyph, glyph_count; // Its shaped glyphs, from left to right.
  uint16_t face, style;   // The style is an index into the build's styles.
  uint8_t level, flags;
} txt_cluster;

typedef struct txt_shaped_glyph {
  uint32_t glyph;
  float dx, dy, advance;
} txt_shaped_glyph;

typedef struct txt_line {
  uint32_t first, end; // Clusters. A newline belongs to the line it ends.
  float x, width;
  bool rtl;
  bool soft; // The text goes on in the next line without a newline.
  bool ellipsis;
} txt_line;

// One grapheme of a finished layout.
typedef struct txt_cell {
  uint32_t byte;
  float x, w;
  uint8_t level, flags;
} txt_cell;

typedef struct txt_placed_glyph {
  uint32_t glyph;
  float x, y; // Of its origin. y is a whole number.
  uint16_t style;
  uint32_t entry; // Where the atlas had it last, index + 1. Only a hint: the entry's key decides.
} txt_placed_glyph;

// Everything that decides how a text looks, apart from its bytes. Compared as memory, so it starts cleared.
typedef struct txt_key {
  uint32_t text_len, flags, generation;
  float scale;                  // From the size glyphs are made at to the size they are shown at.
  float max_width, line_height; // Line height 0: the font's.
  int32_t max_lines;
  uint16_t face, weight, points, size;
  uint32_t over; // The text was longer than allowed.
  char language[TXT_LANGUAGE_MAX];
} txt_key;

struct txt_layout {
  txt_key key;
  uint64_t hash;
  txt_layout *same_hash;     // Next with an equal hash.
  txt_layout *newer, *older; // By last use.
  size_t block_size;
  uint32_t used;  // Frame.
  uint32_t built; // Frame.
  bool oversized; // Needs more glyphs than an empty atlas holds, so it never starts the atlas over again.

  txt_size size;
  int cell_count, line_count, glyph_count;
  uint32_t end_byte; // After the last visible cell.
  const char *text;
  txt_line *lines;
  txt_cell *cells;
  uint32_t *order; // Per line, its cells from left to right.
  txt_placed_glyph *glyphs;
  txt_style *styles;
};

// A text on its way to becoming a layout. Its arrays live in the scratch arena.
typedef struct txt_build {
  const txt_key *key;
  spfx_str text;
  hb_language_t language;
  float px;          // Size glyphs are made at. Widths while building are for this size, before `key->scale`.
  float limit;       // Width a line may have; 0: no limit.
  uint32_t *display; // Code points as drawn: bullets for passwords, marks for controls.
  uint32_t *display_cluster;
  txt_cluster *clusters; // One more than cluster_count; the last holds the ends.
  int cluster_count;
  int content_end;    // After the last cluster that isn't a space or newline.
  uint8_t base_level; // Of the paragraph shaped last.
  uint32_t ellipsis_glyph;
  uint16_t ellipsis_style;
  float ellipsis_width;
  bool cut;
  bool pending; // A font is still to be asked for.
} txt_build;

// ---- Atlas (atlas.c) ----

// A picture of the UI's has a style of size 0, which no glyph has, with its width and height as face and
// weight. Its own key is split over `glyph` and `phase`.
typedef struct txt_glyph_key {
  txt_style style;
  uint32_t glyph, phase;
} txt_glyph_key;

typedef struct txt_glyph_entry {
  txt_glyph_key key;
  uint32_t same_hash;  // Index + 1.
  uint16_t x, y, w, h; // Texels; w is 0 for a glyph without ink.
  float left, top;     // From the origin to the top left corner, +Y up.
  float scale;         // Over 1 for a glyph too large for the atlas.
} txt_glyph_entry;

typedef struct txt_shelf {
  int y, height, x; // x: where the next glyph goes.
} txt_shelf;

typedef struct txt_glyph_cache {
  uint8_t *pixels;
  int size; // Width and height.
  int dirty_x0, dirty_y0, dirty_x1, dirty_y1;
  uint32_t epoch;
  BAS_ARRAY(txt_shelf) shelves;
  BAS_ARRAY(txt_glyph_entry) entries;
  bas_map map; // Hash to index + 1.
  bool full_reported;
  bool sparing; // Leaving room for others, while a text that fills the atlas is drawn.
} txt_glyph_cache;

// ---- Fallback (fallback.c) ----

// What a cluster needs a face for.
typedef struct txt_request {
  const uint32_t *code_points;
  int count;
  uint16_t wanted, weight;
  bool monospace;
  const char *language;
} txt_request;

uint64_t txt_request_hash(const txt_request *request); // Never zero.

// A request and the face it got.
typedef struct txt_answer {
  uint32_t same_hash;    // Index + 1.
  uint32_t first, count; // Its code points, in `answer_text`.
  uint16_t face, wanted, weight;
  bool monospace;
  char language[TXT_LANGUAGE_MAX];
} txt_answer;

// A face the system named for a script, tried on other text of that script before the system is asked again.
typedef struct txt_system_answer {
  hb_script_t script;
  uint16_t face, weight;
  bool monospace;
  char language[TXT_LANGUAGE_MAX];
} txt_system_answer;

#define TXT_SYSTEM_ANSWERS 32

typedef struct txt_ft_block txt_ft_block;

#define TXT_BLOCK_CLASSES 12 // Layout blocks kept for reuse: 512 bytes to 1 MB.

struct txt_system {
  spfx_allocator allocator;
  spfx_diag_sink diag;
  txt_os_fonts os;
  char language[TXT_LANGUAGE_MAX];

  struct FT_MemoryRec_ ft_memory;
  txt_ft_block *ft_blocks; // All memory FreeType holds.
  size_t ft_bytes;
  FT_Library ft;
  BAS_ARRAY(txt_face) faces;
  uint16_t builtin_ui, builtin_mono;
  uint16_t system_faces[2][10]; // By monospace and weight. Face + 1; 0: not asked yet.
  bas_map fallbacks;            // Hash of a request to the index + 1 of its answer.
  BAS_ARRAY(txt_answer) answers;
  BAS_ARRAY(uint32_t) answer_text;
  txt_system_answer system_answers[TXT_SYSTEM_ANSWERS];
  int system_answer_count, system_answer_next;
  // The request the last frame ran out of time on, so that it goes on where it stopped.
  struct {
    uint64_t hash;
    int attempt;
    txt_face_picker offered;
  } asking;
  uint64_t (*clock_ns)(void *user);
  void *clock_user;
  uint64_t asked_ns; // Spent asking the system in this frame.
  bool pending;      // A layout given out in this frame is.
  bool no_fonts_reported;
  txt_shaper shapers[64];
  uint64_t shaper_clock;

  uint32_t frame;
  uint32_t generation; // Changes with the set of fonts, so older layouts no longer match.
  bas_map layouts;     // Hash to pointer.
  txt_layout *newest, *oldest;
  size_t layout_bytes;
  void *free_blocks[TXT_BLOCK_CLASSES];
  uint32_t block_taken[TXT_BLOCK_CLASSES]; // Frame in which a block of the class was last asked for.
  size_t free_bytes;

  bas_arena scratch;
  hb_buffer_t *buffer;
  BAS_ARRAY(txt_shaped_glyph) shaped;
  BAS_ARRAY(txt_style) styles;
  BAS_ARRAY(txt_line) lines;

  txt_glyph_cache atlas;
};

// ---- Between files ----

// Opens a face. The system takes the bytes over as `storage` says, also on failure. Returns TXT_NO_FACE,
// after reporting why, if the face can't be used.
uint16_t txt_face_open(txt_system *txt, spfx_bytes data, txt_storage storage, int index,
                       const txt_face_ref *ref);
void txt_faces_free(txt_system *txt);
bool txt_face_covers(const txt_face *face, const uint32_t *code_points, int count);
// Fits weight and point size to the axes the face has, so equal looks share glyphs.
txt_style txt_style_make(const txt_system *txt, uint16_t face, uint16_t size, uint16_t weight,
                         uint16_t points);
hb_font_t *txt_shaper_get(txt_system *txt, txt_style style); // Valid until many other styles were used.
txt_metrics txt_metrics_get(txt_system *txt, txt_style style);
// Sets the face up for drawing in a style. NULL if FreeType refuses.
FT_Face txt_face_prepare(txt_system *txt, txt_style style);

// The face for text that asks for none: the system's, or the bundled one.
uint16_t txt_default_face(txt_system *txt, bool monospace, uint16_t weight);
// The face for one cluster, or TXT_NO_FACE for the missing-glyph box. Sets *pending if this is only for now,
// because the frame has no time left to ask the system.
uint16_t txt_face_for(txt_system *txt, const txt_request *request, bool *pending);
void txt_fallbacks_forget(txt_system *txt); // When the set of fonts changes.
void txt_fallbacks_free(txt_system *txt);

void txt_layouts_age(txt_system *txt);
void txt_layouts_free(txt_system *txt);

// Splits the text into clusters and fills in what is drawn for each.
void txt_build_clusters(txt_system *txt, txt_build *b);
// Resolves direction, picks fonts, shapes, and finds the breaks of clusters [first, end), one paragraph.
void txt_build_paragraph(txt_system *txt, txt_build *b, int first, int end);
// Adds the lines of that paragraph. False once the text is cut, so nothing after it shows.
bool txt_build_lines(txt_system *txt, txt_build *b, int first, int end);
// Puts the clusters of one line in the order they are drawn.
void txt_order_line(txt_cluster *clusters, const txt_line *line, uint32_t *order);
uint16_t txt_build_style(txt_system *txt, const txt_build *b, uint16_t face);

void txt_glyphs_init(txt_system *txt);
void txt_glyphs_free(txt_system *txt);

#endif
