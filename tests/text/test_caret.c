#include "text_util.h"

// Georgian runs left to right and Hebrew right to left. The bundled face has neither, so every letter is a
// box of 0.6 em: 12 px at 20 px. That makes the expected positions below easy to check by hand.
#define G1 "\u10D0" // Three bytes each.
#define G2 "\u10D1"
#define G3 "\u10D2"
#define H1 "\u05D0" // Two bytes each.
#define H2 "\u05D1"
#define H3 "\u05D2"

static void check_caret(const txt_layout *l, uint32_t byte, bool trailing, float x) {
  float actual = txt_layout_caret(l, (txt_pos){byte, trailing}).x;
  if (fabsf(actual - x) > 0.01f)
    test_fail(__FILE__, __LINE__, "caret at %u%s is at %g, expected %g", byte, trailing ? " trailing" : "",
              (double)actual, (double)x);
}

static void check_hit(const txt_layout *l, float x, uint32_t byte, bool trailing) {
  txt_pos hit = txt_layout_hit(l, x, 1);
  if (hit.byte != byte || hit.trailing != trailing)
    test_fail(__FILE__, __LINE__, "a click at %g gives %u %d, expected %u %d", (double)x, hit.byte,
              hit.trailing, byte, trailing);
}

typedef struct step {
  uint32_t byte;
  bool trailing;
} step;

// Moves again and again from `from` and compares each stop.
static void check_moves(const txt_layout *l, txt_pos from, txt_move move, const step *steps, int count) {
  for (int i = 0; i < count; i++) {
    from = txt_layout_move(l, from, move, NULL);
    if (from.byte != steps[i].byte || from.trailing != steps[i].trailing)
      test_fail(__FILE__, __LINE__, "step %d of move %d gives %u %d, expected %u %d", i, (int)move, from.byte,
                from.trailing, steps[i].byte, steps[i].trailing);
  }
}
#define CHECK_MOVES(l, from, move, ...)                                                                      \
  check_moves(l, (txt_pos){from, false}, move, (step[])__VA_ARGS__, BAS_COUNT(((step[])__VA_ARGS__)))

TEST(caret_in_plain_text) {
  fixture f = {0};
  fixture_open(&f, false);
  const txt_layout *l = lay_out(&f, G1 G2 G3, 20, 0, 0);
  for (uint32_t i = 0; i <= 3; i++) check_caret(l, 3 * i, false, 12.0f * (float)i);
  check_caret(l, 3, true, 12);
  check_caret(l, 4, false, 12); // Inside a character counts as its start.
  check_caret(l, 99, false, 36);
  spfx_rect caret = txt_layout_caret(l, (txt_pos){0});
  CHECK_NEAR(caret.y, 0, 0);
  CHECK_NEAR(caret.h, txt_layout_size(l).line_height, 0);
  check_hit(l, -50, 0, false);
  check_hit(l, 5, 0, false);
  check_hit(l, 7, 3, false);
  check_hit(l, 500, 9, false);
  CHECK_MOVES(l, 0, TXT_RIGHT, {{3, 0}, {6, 0}, {9, 0}, {9, 0}});
  CHECK_MOVES(l, 9, TXT_LEFT, {{6, 0}, {3, 0}, {0, 0}, {0, 0}});
  fixture_close(&f);
}

// Shown as: G1 G2 H3 H2 H1 G3.
TEST(caret_with_hebrew_inside_left_to_right_text) {
  fixture f = {0};
  fixture_open(&f, false);
  const txt_layout *l = lay_out(&f, G1 G2 H1 H2 H3 G3, 20, 0, 0);
  check_caret(l, 0, false, 0);
  check_caret(l, 3, false, 12);
  check_caret(l, 6, true, 24);  // After G2,
  check_caret(l, 6, false, 60); // or before H1: two places for one offset.
  check_caret(l, 8, false, 48);
  check_caret(l, 10, false, 36);
  check_caret(l, 12, true, 24);
  check_caret(l, 12, false, 60);
  check_caret(l, 15, false, 72);

  check_hit(l, 23, 6, true);
  check_hit(l, 25, 12, true);
  check_hit(l, 35, 10, false);
  check_hit(l, 59, 6, false);
  check_hit(l, 61, 12, false);

  // The arrows go the way they point, one letter each.
  CHECK_MOVES(l, 0, TXT_RIGHT, {{3, 0}, {6, 1}, {10, 0}, {8, 0}, {6, 0}, {15, 0}, {15, 0}});
  CHECK_MOVES(l, 15, TXT_LEFT, {{12, 0}, {8, 0}, {10, 0}, {12, 1}, {3, 0}, {0, 0}, {0, 0}});
  fixture_close(&f);
}

// Shown as: H3 G1 G2 H2 H1.
TEST(caret_with_georgian_inside_right_to_left_text) {
  fixture f = {0};
  fixture_open(&f, false);
  const txt_layout *l = lay_out(&f, H1 H2 G1 G2 H3, 20, 0, 0);
  check_caret(l, 0, false, 60);
  check_caret(l, 2, false, 48);
  check_caret(l, 4, true, 36);
  check_caret(l, 4, false, 12);
  check_caret(l, 7, false, 24);
  check_caret(l, 10, true, 36);
  check_caret(l, 10, false, 12);
  check_caret(l, 12, false, 0);
  CHECK_MOVES(l, 0, TXT_LEFT, {{2, 0}, {4, 1}, {7, 0}, {4, 0}, {12, 0}, {12, 0}});
  CHECK_MOVES(l, 12, TXT_RIGHT, {{10, 0}, {7, 0}, {10, 1}, {2, 0}, {0, 0}, {0, 0}});
  CHECK_INT(txt_layout_move(l, (txt_pos){7}, TXT_LINE_START, NULL).byte, 0);
  CHECK_INT(txt_layout_move(l, (txt_pos){7}, TXT_LINE_END, NULL).byte, 12);
  fixture_close(&f);
}

TEST(selection_needs_a_rectangle_for_each_direction) {
  fixture f = {0};
  fixture_open(&f, false);
  const txt_layout *l = lay_out(&f, G1 G2 H1 H2 H3 G3, 20, 0, 0);
  spfx_rect r[4];
  // G2 and H1 follow each other in the text but not on screen.
  CHECK_INT(txt_layout_rects(l, 3, 8, r, 4), 2);
  CHECK_NEAR(r[0].x, 12, 0.01);
  CHECK_NEAR(r[0].w, 12, 0.01);
  CHECK_NEAR(r[1].x, 48, 0.01);
  CHECK_NEAR(r[1].w, 12, 0.01);
  CHECK_INT(txt_layout_rects(l, 6, 12, r, 4), 1);
  CHECK_NEAR(r[0].x, 24, 0.01);
  CHECK_NEAR(r[0].w, 36, 0.01);
  CHECK_INT(txt_layout_rects(l, 0, 99, r, 4), 1);
  CHECK_NEAR(r[0].w, 72, 0.01);
  // More rectangles than there's room for are counted but not written.
  r[1].x = -1;
  CHECK_INT(txt_layout_rects(l, 3, 8, r, 1), 2);
  CHECK_NEAR(r[1].x, -1, 0);
  CHECK_INT(txt_layout_rects(l, 3, 3, r, 4), 0);
  CHECK_INT(txt_layout_rects(l, 8, 3, r, 4), 0);
  CHECK_INT(txt_layout_rects(l, 50, 60, r, 4), 0);
  // Half a character selects it whole.
  CHECK_INT(txt_layout_rects(l, 1, 2, r, 4), 1);
  CHECK_NEAR(r[0].w, 12, 0.01);
  fixture_close(&f);
}

TEST(numbers_stay_left_to_right_in_hebrew) {
  fixture f = {0};
  fixture_open(&f, false);
  // Shown as: 12 H2 H1.
  const txt_layout *l = lay_out(&f, H1 H2 "12", 32, 0, 0);
  float digit = 1151 / 64.0f, box = 19.2f;
  check_caret(l, 0, false, 2 * digit + 2 * box);
  check_caret(l, 5, false, digit);
  check_caret(l, 4, false, 0);
  check_caret(l, 6, true, 2 * digit);
  fixture_close(&f);
}

TEST(base_direction_can_be_right_to_left) {
  fixture f = {0};
  fixture_open(&f, false);
  float space = 508 / 64.0f;
  const txt_layout *l = lay_out(&f, " ", 32, TXT_RTL, 0);
  check_caret(l, 0, false, space);
  check_caret(l, 1, false, 0);
  // A strong character decides against the flag.
  l = lay_out(&f, G1, 20, TXT_RTL, 0);
  check_caret(l, 0, false, 0);
  // Shorter lines of a right-to-left text end at the same right edge.
  l = lay_out(&f, H1 H2 H3 "\n" H1, 20, TXT_WRAP, 0);
  check_caret(l, 0, false, 36);
  check_caret(l, 7, false, 36);
  check_caret(l, 9, false, 24);
  // Cut text has its dots on the left.
  l = lay_out(&f, H1 H2 H3, 20, TXT_ELLIPSIS, 30);
  float dots = 1370 * 20 / 2048.0f;
  check_caret(l, 0, false, dots + 12);
  check_caret(l, 2, false, dots);
  fixture_close(&f);
}

TEST(caret_at_a_wrap_has_two_places) {
  fixture f = {0};
  fixture_open(&f, false);
  // Six boxes, two to a line, with no space to break at.
  const txt_layout *l = lay_out(&f, G1 G2 G3 G1, 20, TXT_WRAP, 25);
  float height = txt_layout_size(l).line_height;
  CHECK_INT(txt_layout_size(l).lines, 2);
  spfx_rect before = txt_layout_caret(l, (txt_pos){6, true}),
            after = txt_layout_caret(l, (txt_pos){6, false});
  CHECK_NEAR(before.x, 24, 0.01);
  CHECK_NEAR(before.y, 0, 0);
  CHECK_NEAR(after.x, 0, 0);
  CHECK_NEAR(after.y, height, 0);
  txt_pos hit = txt_layout_hit(l, 100, 1);
  CHECK(hit.byte == 6 && hit.trailing);
  hit = txt_layout_hit(l, 0, height + 1);
  CHECK(hit.byte == 6 && !hit.trailing);
  CHECK_MOVES(l, 0, TXT_RIGHT, {{3, 0}, {6, 0}, {9, 0}, {12, 0}});
  CHECK_MOVES(l, 12, TXT_LEFT, {{9, 0}, {6, 0}, {3, 0}, {0, 0}});
  txt_pos end = txt_layout_move(l, (txt_pos){0}, TXT_LINE_END, NULL);
  CHECK(end.byte == 6 && end.trailing);
  CHECK_INT(txt_layout_move(l, end, TXT_LINE_START, NULL).byte, 0);
  fixture_close(&f);
}

TEST(arrows_cross_spaces_and_newlines_between_lines) {
  fixture f = {0};
  fixture_open(&f, false);
  // The space at the wrap takes no room, so passing it is one step.
  const txt_layout *l = lay_out(&f, G1 " " G2, 20, TXT_WRAP, 13);
  CHECK_INT(txt_layout_size(l).lines, 2);
  CHECK_NEAR(txt_layout_size(l).width, 12, 0.01);
  CHECK_MOVES(l, 0, TXT_RIGHT, {{3, 0}, {4, 0}, {7, 0}});
  CHECK_MOVES(l, 7, TXT_LEFT, {{4, 0}, {3, 0}, {0, 0}});

  l = lay_out(&f, G1 "\n\n" G2 "\n", 20, TXT_WRAP, 0);
  CHECK_INT(txt_layout_size(l).lines, 4);
  CHECK_MOVES(l, 0, TXT_RIGHT, {{3, 0}, {4, 0}, {5, 0}, {8, 0}, {9, 0}, {9, 0}});
  CHECK_MOVES(l, 9, TXT_LEFT, {{8, 0}, {5, 0}, {4, 0}, {3, 0}, {0, 0}});
  // A click right of a line stays on it.
  CHECK_INT(txt_layout_hit(l, 500, 1).byte, 3);
  CHECK_NEAR(txt_layout_caret(l, (txt_pos){9, false}).y, 3 * txt_layout_size(l).line_height, 0);
  CHECK_NEAR(txt_layout_caret(l, (txt_pos){4, true}).y, txt_layout_size(l).line_height, 0);
  fixture_close(&f);
}

// The last line holds only the mark for what was cut. No caret stands there, so the way ends before it.
TEST(arrows_end_before_a_line_that_only_says_that_text_was_cut) {
  fixture f = {0};
  fixture_open(&f, false);
  txt_layout_desc d = {.text = SPFX_STR(G1 "\n" H1 H2 H3),
                       .px = 20,
                       .flags = TXT_WRAP | TXT_ELLIPSIS,
                       .max_width = 13,
                       .max_lines = 3};
  const txt_layout *l = txt_layout_get(f.txt, &d);
  CHECK_INT(txt_layout_size(l).lines, 3);
  CHECK_MOVES(l, 0, TXT_RIGHT, {{3, 0}, {6, 0}, {4, 0}, {4, 0}});
  CHECK_MOVES(l, 4, TXT_LEFT, {{6, 0}, {3, 0}, {0, 0}, {0, 0}});
  CHECK_MOVES(l, 0, TXT_WORD_RIGHT, {{3, 0}, {4, 0}, {4, 0}});
  CHECK_MOVES(l, 4, TXT_DOWN, {{4, 0}});
  fixture_close(&f);
}

// Changing lines goes to the edge the arrow comes in at, whichever way the words there run.
TEST(arrows_enter_the_next_line_at_the_edge_they_point_from) {
  fixture f = {0};
  fixture_open(&f, false);
  // Shown as two lines: "G1 G2 G3" and "H3 H2 H1".
  const txt_layout *l = lay_out(&f, G1 G2 G3 " " H1 H2 H3, 20, TXT_WRAP, 40);
  CHECK_INT(txt_layout_size(l).lines, 2);
  CHECK_MOVES(l, 0, TXT_RIGHT, {{3, 0}, {6, 0}, {9, 0}, {16, 0}, {14, 0}, {12, 0}, {10, 0}, {10, 0}});
  CHECK_MOVES(l, 10, TXT_LEFT, {{12, 0}, {14, 0}, {16, 0}, {9, 0}, {6, 0}, {3, 0}, {0, 0}});

  // Shown as "a b H3 H2 H1" and "x y".
  l = lay_out(&f, "ab " H1 H2 H3 "\nxy", 20, TXT_WRAP, 0);
  CHECK_MOVES(l, 10, TXT_LEFT, {{9, 0}, {5, 0}, {7, 0}, {9, 1}, {2, 0}, {1, 0}, {0, 0}});
  CHECK_MOVES(l, 0, TXT_RIGHT, {{1, 0}, {2, 0}, {3, 1}, {7, 0}, {5, 0}, {3, 0}, {10, 0}});

  // A word broken inside, whose last letter in reading order isn't at the line's edge.
  l = lay_out(&f, G1 H1 H2 H3 H1 H2, 20, TXT_WRAP, 37);
  CHECK_INT(txt_layout_size(l).lines, 2);
  txt_pos at = {3, false};
  float height = txt_layout_size(l).line_height;
  for (int i = 0; i < 2; i++) {
    at = txt_layout_move(l, at, TXT_LEFT, NULL);
    CHECK_NEAR(txt_layout_caret(l, at).y, 0, 0);
  }
  CHECK_INT(at.byte, 7);
  CHECK_NEAR(txt_layout_caret(l, at).x, 12, 0.01);
  CHECK(height > 0);
  fixture_close(&f);
}

// Walks every line of a text whose paragraphs all run one way. Each step must move on by one character on
// screen, or to the near edge of the next line, and the walk must end at the far edge of the last.
static void check_walk(const txt_layout *l, bool rtl, bool forward, const char *text) {
  float height = txt_layout_size(l).line_height;
  int lines = txt_layout_size(l).lines;
  bool right = forward != rtl;
  float far = right ? 1e6f : -1e6f;
  int line = forward ? 0 : lines - 1;
  txt_pos at = txt_layout_hit(l, -far, height * ((float)line + 0.5f));
  spfx_rect from = txt_layout_caret(l, at);
  for (int steps = 0; steps < 400; steps++) {
    txt_pos to = txt_layout_move(l, at, right ? TXT_RIGHT : TXT_LEFT, NULL);
    spfx_rect now = txt_layout_caret(l, to);
    int on = height > 0 ? (int)lroundf(now.y / height) : 0;
    float ahead = right ? now.x - from.x : from.x - now.x;
    if (on == line) {
      if (to.byte == at.byte && to.trailing == at.trailing) break;
      if (ahead < -0.01f || ahead > 12.01f) {
        test_fail(__FILE__, __LINE__, "\"%s\": on line %d the caret goes from %g to %g", text, on,
                  (double)from.x, (double)now.x);
        return;
      }
    } else {
      // Entering at the near edge, or one character in where the two edges are one place in the text.
      float edge = txt_layout_caret(l, txt_layout_hit(l, -far, height * ((float)on + 0.5f))).x;
      if (on != line + (forward ? 1 : -1) || fabsf(now.x - edge) > 12.01f) {
        test_fail(__FILE__, __LINE__, "\"%s\": the caret goes from line %d to line %d at %g, not %g", text,
                  line, on, (double)now.x, (double)edge);
        return;
      }
    }
    at = to;
    from = now;
    line = on;
  }
  float end = txt_layout_caret(l, txt_layout_hit(l, far, height * ((float)line + 0.5f))).x;
  if (line != (forward ? lines - 1 : 0) || fabsf(from.x - end) > 0.01f)
    test_fail(__FILE__, __LINE__, "\"%s\": the walk %s stops on line %d of %d at %g, not %g", text,
              forward ? "onwards" : "back", line, lines, (double)from.x, (double)end);
}

TEST(arrows_walk_every_line_of_mixed_text) {
  fixture f = {0};
  fixture_open(&f, false);
  static const char *const pieces[] = {G1, G2, G3, H1, H2, H3, " ", " ", "\n"};
  uint64_t r = 1;
  for (int round = 0; round < 1500; round++) {
    char text[256];
    bool rtl = round & 1;
    const char *first = rtl ? H1 : G1;
    int length = snprintf(text, sizeof(text), "%s", first);
    r = bas_hash_u64(r);
    int count = 1 + (int)(r % 24);
    for (int i = 0; i < count; i++) {
      r = bas_hash_u64(r);
      const char *piece = pieces[r % BAS_COUNT(pieces)];
      // Every paragraph starts the same way, so they all run one way.
      length += snprintf(text + length, sizeof(text) - (size_t)length, "%s%s", piece,
                         piece[0] == '\n' ? first : "");
    }
    float width = (float)(13 + r / 100 % 100);
    const txt_layout *l = lay_out(&f, text, 20, TXT_WRAP, width);
    check_walk(l, rtl, true, text);
    check_walk(l, rtl, false, text);
    if (round % 100 == 0) txt_frame(f.txt);
  }
  fixture_close(&f);
}

typedef struct stop {
  int line;
  float x;
} stop;

static stop stop_of(const txt_layout *l, txt_pos pos) {
  spfx_rect caret = txt_layout_caret(l, pos);
  return (stop){(int)lroundf(caret.y / txt_layout_size(l).line_height), caret.x};
}

static bool same_stop(stop a, stop b) {
  return a.line == b.line && fabsf(a.x - b.x) <= 0.01f;
}

// Repeats a move until nothing moves, and lists every place the caret stood at. Zero if it never ends.
static int walk(const txt_layout *l, txt_pos *at, txt_move move, stop *stops, int capacity) {
  int count = 0;
  stops[count++] = stop_of(l, *at);
  while (count < capacity) {
    txt_pos to = txt_layout_move(l, *at, move, NULL);
    stop now = stop_of(l, to);
    if (same_stop(now, stops[count - 1])) return count;
    stops[count++] = now;
    *at = to;
  }
  return 0;
}

// Paragraphs of either direction in one text. The direction of the first one says which way leads onwards.
static bool walks_both_ways(const txt_layout *l, bool rtl) {
  enum { MOST = 512 };
  static stop there[MOST], back[MOST];
  int lines = txt_layout_size(l).lines;
  float height = txt_layout_size(l).line_height, far = rtl ? -1e6f : 1e6f;
  txt_pos at = txt_layout_hit(l, -far, 0);
  int count = walk(l, &at, rtl ? TXT_LEFT : TXT_RIGHT, there, MOST);
  if (!count || there[count - 1].line != lines - 1) return false;
  stop end = stop_of(l, txt_layout_hit(l, far, height * ((float)lines - 0.5f)));
  if (!same_stop(there[count - 1], end)) return false;
  for (int i = 1; i < count; i++) {
    int down = there[i].line - there[i - 1].line;
    float ahead = rtl ? there[i - 1].x - there[i].x : there[i].x - there[i - 1].x;
    if (down ? down != 1 : ahead <= 0) return false; // Each line once, and always onwards within it.
  }
  if (walk(l, &at, rtl ? TXT_RIGHT : TXT_LEFT, back, MOST) != count) return false;
  for (int i = 0; i < count; i++)
    if (!same_stop(there[i], back[count - 1 - i])) return false;
  return true;
}

TEST(arrows_cross_paragraphs_of_opposite_directions) {
  fixture f = {0};
  fixture_open(&f, false);
  // "G1 G2", then "H2 H1", then "G3": through all of them to the right, though the second runs to the left.
  const txt_layout *l = lay_out(&f, G1 G2 "\n" H1 H2 "\n" G3, 20, TXT_WRAP, 0);
  CHECK_MOVES(l, 0, TXT_RIGHT, {{3, 0}, {6, 0}, {11, 0}, {9, 0}, {7, 0}, {12, 0}, {15, 0}, {15, 0}});
  CHECK_MOVES(l, 15, TXT_LEFT, {{12, 0}, {7, 0}, {9, 0}, {11, 0}, {6, 0}, {3, 0}, {0, 0}, {0, 0}});
  // A text that begins with Hebrew goes on to the left, through its Georgian paragraph too.
  l = lay_out(&f, H1 "\n" G1 G2 "\n" H2, 20, TXT_WRAP, 0);
  CHECK_MOVES(l, 0, TXT_LEFT, {{2, 0}, {9, 0}, {6, 0}, {3, 0}, {10, 0}, {12, 0}, {12, 0}});
  CHECK_MOVES(l, 12, TXT_RIGHT, {{10, 0}, {3, 0}, {6, 0}, {9, 0}, {2, 0}, {0, 0}, {0, 0}});
  // Without a letter that decides, the direction asked for does.
  l = lay_out(&f, "\n" G1, 20, TXT_WRAP | TXT_RTL, 0);
  CHECK_MOVES(l, 0, TXT_LEFT, {{4, 0}, {1, 0}, {1, 0}});
  CHECK_MOVES(l, 1, TXT_RIGHT, {{4, 0}, {0, 0}, {0, 0}});
  fixture_close(&f);
}

// Up to 30 of the pieces in a row, and a layout of them that wraps at some width or none.
static const txt_layout *random_text(fixture *f, uint64_t *r, const char *const *pieces, int piece_count,
                                     uint32_t flags, char *text, size_t size) {
  size_t length = 0;
  text[0] = 0;
  *r = bas_hash_u64(*r);
  int count = 1 + (int)(*r % 30);
  for (int i = 0; i < count; i++) {
    *r = bas_hash_u64(*r);
    length += (size_t)snprintf(text + length, size - length, "%s", pieces[*r % (uint64_t)piece_count]);
  }
  float width = *r / 10000 % 3 ? (float)(13 + *r / 100 % 100) : 0;
  return lay_out(f, text, 20, TXT_WRAP | flags, width);
}

// By the first strong letter of the first paragraph, else as asked for.
static bool starts_right_to_left(const char *text, bool asked) {
  const char *g = strstr(text, "\xE1"), *h = strstr(text, "\xD7"), *end = strchr(text, '\n');
  if (!end) end = text + strlen(text);
  if (g && g > end) g = NULL;
  if (h && h > end) h = NULL;
  return g && h ? h < g : h ? true : g ? false : asked;
}

static const char *const any_pieces[] = {G1, G2, G3, H1, H2, H3, "7", " ", " ", "\n", "\n"};

TEST(arrows_pass_every_line_of_any_paragraphs_once_and_come_back_the_same_way) {
  fixture f = {0};
  fixture_open(&f, false);
  uint64_t r = 7;
  for (int round = 0; round < 6000; round++) {
    char text[256];
    const txt_layout *l =
        random_text(&f, &r, any_pieces, BAS_COUNT(any_pieces), round & 1 ? TXT_RTL : 0, text, sizeof(text));
    if (!walks_both_ways(l, starts_right_to_left(text, round & 1))) {
      test_fail(__FILE__, __LINE__, "round %d: \"%s\" isn't walked line by line and back", round, text);
      break;
    }
    if (round % 100 == 0) txt_frame(f.txt);
  }
  fixture_close(&f);
}

TEST(vertical_moves_keep_the_column) {
  fixture f = {0};
  fixture_open(&f, false);
  const txt_layout *l = lay_out(&f, G1 G2 G3 "\n" G1 "\n" G1 G2 G3, 20, TXT_WRAP, 0);
  float goal = -1;
  txt_pos at = txt_layout_move(l, (txt_pos){9, false}, TXT_DOWN, &goal);
  CHECK_INT(at.byte, 13); // The short line's end,
  at = txt_layout_move(l, at, TXT_DOWN, &goal);
  CHECK_INT(at.byte, 23); // then back to the third column.
  CHECK_INT(txt_layout_move(l, at, TXT_DOWN, &goal).byte, 23);
  at = txt_layout_move(l, at, TXT_UP, &goal);
  CHECK_INT(txt_layout_move(l, at, TXT_UP, &goal).byte, 9);
  // Without a goal the column is lost, and another move resets it.
  CHECK_INT(txt_layout_move(l, (txt_pos){13}, TXT_DOWN, NULL).byte, 17);
  txt_layout_move(l, at, TXT_LEFT, &goal);
  CHECK(goal < 0);
  fixture_close(&f);
}

TEST(word_moves_go_the_way_the_arrow_points) {
  fixture f = {0};
  fixture_open(&f, false);
  // Shown as "G1 G2 _ H2 H1 _ G3". A word is passed whole, to the side the arrow leads to.
  const txt_layout *l = lay_out(&f, G1 G2 " " H1 H2 " " G3, 20, 0, 0);
  CHECK_MOVES(l, 0, TXT_WORD_RIGHT, {{6, 0}, {7, 0}, {15, 0}, {15, 0}});
  CHECK_MOVES(l, 15, TXT_WORD_LEFT, {{12, 0}, {11, 1}, {0, 0}, {0, 0}});
  // Paragraphs of either direction: through the middle one to the right, though it runs to the left.
  l = lay_out(&f, G1 "\n" H1 " " H2 "\n" G2, 20, TXT_WRAP, 0);
  CHECK_MOVES(l, 0, TXT_WORD_RIGHT, {{3, 0}, {7, 0}, {4, 0}, {13, 0}, {13, 0}});
  CHECK_MOVES(l, 13, TXT_WORD_LEFT, {{10, 0}, {6, 0}, {9, 0}, {0, 0}, {0, 0}});
  // Shown as "H3 _ 12 H2 H1". The digits belong to the word before them, and its end is at their left.
  l = lay_out(&f, H1 H2 "12 " H3, 20, 0, 0);
  CHECK_MOVES(l, 0, TXT_WORD_LEFT, {{6, 0}, {9, 0}, {9, 0}});
  CHECK_MOVES(l, 9, TXT_WORD_RIGHT, {{7, 0}, {0, 0}, {0, 0}});
  fixture_close(&f);
}

// Words of the random texts: whatever stands between spaces and newlines.
static bool letter_at(const char *text, size_t at) {
  return text[at] && text[at] != ' ' && text[at] != '\n';
}

static bool word_edge_at(const char *text, size_t at) {
  return letter_at(text, at) != (at > 0 && letter_at(text, at - 1));
}

TEST(word_moves_stop_where_they_always_did_in_text_of_one_direction) {
  fixture f = {0};
  fixture_open(&f, false);
  static const char *const left_to_right[] = {G1, G2, "7", "a", " ", " ", "\n"};
  static const char *const right_to_left[] = {H1, H2, H3, " ", " ", "\n"};
  uint64_t r = 3;
  for (int round = 0; round < 4000; round++) {
    char text[256];
    bool rtl = round & 1;
    const txt_layout *l =
        rtl ? random_text(&f, &r, right_to_left, BAS_COUNT(right_to_left), TXT_RTL, text, sizeof(text))
            : random_text(&f, &r, left_to_right, BAS_COUNT(left_to_right), 0, text, sizeof(text));
    size_t length = strlen(text), at = 0;
    txt_pos pos = {0};
    // Onwards to the end of each word, and back to the start of each.
    for (int steps = 0; steps < 64 && at < length; steps++) {
      do at++;
      while (at < length && !(word_edge_at(text, at) && !letter_at(text, at)));
      pos = txt_layout_move(l, pos, rtl ? TXT_WORD_LEFT : TXT_WORD_RIGHT, NULL);
      if (pos.byte != at || pos.trailing) {
        test_fail(__FILE__, __LINE__, "\"%s\": onwards to %u %d, expected %zu", text, pos.byte, pos.trailing,
                  at);
        break;
      }
    }
    pos = (txt_pos){(uint32_t)length, false};
    at = length;
    for (int steps = 0; steps < 64 && at > 0; steps++) {
      do at--;
      while (at > 0 && !(word_edge_at(text, at) && letter_at(text, at)));
      pos = txt_layout_move(l, pos, rtl ? TXT_WORD_RIGHT : TXT_WORD_LEFT, NULL);
      if (pos.byte != at || pos.trailing) {
        test_fail(__FILE__, __LINE__, "\"%s\": back to %u %d, expected %zu", text, pos.byte, pos.trailing,
                  at);
        break;
      }
    }
    if (round % 100 == 0) txt_frame(f.txt);
  }
  fixture_close(&f);
}

// Every stop of the word moves must be one of the plain arrow's, further along, and at the edge of a word
// unless it's the last. Then no line is skipped or seen twice.
static bool words_follow_arrows(const txt_layout *l, const char *text, txt_pos from, bool right) {
  enum { MOST = 512 };
  static stop plain[MOST];
  txt_pos at = from;
  int count = walk(l, &at, right ? TXT_RIGHT : TXT_LEFT, plain, MOST), reached = 0;
  if (!count) return false;
  at = from;
  while (reached < count - 1) {
    at = txt_layout_move(l, at, right ? TXT_WORD_RIGHT : TXT_WORD_LEFT, NULL);
    int next = reached + 1;
    while (next < count && !same_stop(plain[next], stop_of(l, at))) next++;
    if (next == count || (next < count - 1 && !word_edge_at(text, at.byte))) return false;
    reached = next;
  }
  return same_stop(stop_of(l, txt_layout_move(l, at, right ? TXT_WORD_RIGHT : TXT_WORD_LEFT, NULL)),
                   plain[count - 1]);
}

TEST(word_moves_take_the_arrows_way_through_any_paragraphs) {
  fixture f = {0};
  fixture_open(&f, false);
  uint64_t r = 11;
  for (int round = 0; round < 6000; round++) {
    char text[256];
    const txt_layout *l =
        random_text(&f, &r, any_pieces, BAS_COUNT(any_pieces), round & 1 ? TXT_RTL : 0, text, sizeof(text));
    bool rtl = starts_right_to_left(text, round & 1);
    float far = rtl ? -1e6f : 1e6f;
    txt_pos first = txt_layout_hit(l, -far, 0), last = txt_layout_hit(l, far, 1e6f);
    if (!words_follow_arrows(l, text, first, !rtl) || !words_follow_arrows(l, text, last, rtl)) {
      test_fail(__FILE__, __LINE__, "round %d: \"%s\" isn't walked word by word", round, text);
      break;
    }
    if (round % 100 == 0) txt_frame(f.txt);
  }
  fixture_close(&f);
}

TEST(word_moves_follow_the_paragraph) {
  fixture f = {0};
  fixture_open(&f, false);
  const txt_layout *l = lay_out(&f, "one, two  three", 20, 0, 0);
  CHECK_MOVES(l, 0, TXT_WORD_RIGHT, {{3, 0}, {8, 0}, {15, 0}, {15, 0}});
  CHECK_MOVES(l, 15, TXT_WORD_LEFT, {{10, 0}, {5, 0}, {0, 0}, {0, 0}});
  CHECK_MOVES(l, 6, TXT_WORD_LEFT, {{5, 0}});
  // Right to left: left is onwards.
  l = lay_out(&f, H1 H2 " " H3 H1, 20, 0, 0);
  CHECK_MOVES(l, 0, TXT_WORD_LEFT, {{4, 0}, {9, 0}});
  CHECK_MOVES(l, 9, TXT_WORD_RIGHT, {{5, 0}, {0, 0}});
  fixture_close(&f);
}

TEST(trailing_spaces_stay_inside_a_wrapped_box) {
  fixture f = {0};
  fixture_open(&f, false);
  const txt_layout *l = lay_out(&f, G1 "          ", 20, TXT_WRAP, 20);
  CHECK_INT(txt_layout_size(l).lines, 1);
  CHECK_NEAR(txt_layout_caret(l, (txt_pos){13, false}).x, 20, 0.01);
  CHECK_NEAR(txt_layout_caret(l, (txt_pos){4, false}).x, 12 + 508 * 20 / 2048.0, 0.05);
  fixture_close(&f);
}

TEST(arabic_joins_and_its_ligature_has_a_caret_inside) {
  fixture f = {0};
  fixture_open(&f, false);
  add_font(&f, FONT_ARABIC);
  // Lam and alef become one glyph for two letters.
  const txt_layout *l = lay_out(&f, "\u0644\u0627", 40, 0, 0);
  txt_glyph g[4];
  CHECK_INT(txt_layout_glyphs(f.txt, l, 0, 0, g, 4), 1);
  float width = txt_layout_size(l).width;
  CHECK(width > 5);
  check_caret(l, 0, false, width);
  check_caret(l, 2, false, width / 2);
  check_caret(l, 4, false, 0);
  check_hit(l, width * 0.6f, 2, false);
  CHECK_MOVES(l, 0, TXT_LEFT, {{2, 0}, {4, 0}});
  // Joined letters have other shapes than single ones, so three together aren't three apart.
  float together = width_of(&f, "\u0628\u0628\u0628", 40), apart = 3 * width_of(&f, "\u0628", 40);
  CHECK(fabsf(together - apart) > 1);
  fixture_close(&f);
}
