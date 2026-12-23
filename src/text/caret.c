// Where the caret goes, what a click hits, and how the arrow keys move.
//
// A caret stands at an edge of a cell. A cell that runs right to left starts at its right edge. The position
// after one cell and the position before the next are the same byte but can be far apart on screen;
// `trailing` picks the first.
#include "text/txt_internal.h"

static int line_of_cell(const txt_layout *l, uint32_t cell) {
  int low = 0, high = l->line_count - 1;
  while (low < high) {
    int middle = (low + high + 1) / 2;
    if (l->lines[middle].first <= cell)
      low = middle;
    else
      high = middle - 1;
  }
  return low;
}

// The cell a byte falls in; cell_count from the end of the visible text on.
static uint32_t cell_at_byte(const txt_layout *l, uint32_t byte) {
  if (byte >= l->end_byte) return (uint32_t)l->cell_count;
  uint32_t low = 0, high = (uint32_t)l->cell_count - 1;
  while (low < high) {
    uint32_t middle = (low + high + 1) / 2;
    if (l->cells[middle].byte <= byte)
      low = middle;
    else
      high = middle - 1;
  }
  return low;
}

static uint32_t cell_byte(const txt_layout *l, uint32_t cell) {
  return cell < (uint32_t)l->cell_count ? l->cells[cell].byte : l->end_byte;
}

// The last line with a place for the caret. One that holds only the mark for text that was cut has none: the
// end of what is shown is the end of the line before it.
static int last_line(const txt_layout *l) {
  int last = l->line_count - 1;
  bool only_mark = last > 0 && l->lines[last].first == l->lines[last].end && l->lines[last - 1].soft;
  return only_mark ? last - 1 : last;
}

static float line_start_x(const txt_line *line) {
  return line->rtl ? line->x + line->width : line->x;
}

typedef struct place {
  int line;
  float x;
} place;

static place find_place(const txt_layout *l, txt_pos pos) {
  uint32_t cell = cell_at_byte(l, pos.byte), count = (uint32_t)l->cell_count;
  bool after_newline = cell > 0 && l->cells[cell - 1].flags & TXT_CLUSTER_NEWLINE;
  if (cell > 0 && !after_newline && (pos.trailing || cell == count)) {
    const txt_cell *before = &l->cells[cell - 1];
    return (place){line_of_cell(l, cell - 1), before->level & 1 ? before->x : before->x + before->w};
  }
  if (cell == count) {
    // No text at all, or an empty last line.
    int line = l->line_count - 1;
    return (place){line, line_start_x(&l->lines[line])};
  }
  const txt_cell *at = &l->cells[cell];
  return (place){line_of_cell(l, cell), at->level & 1 ? at->x + at->w : at->x};
}

// Drops `trailing` where it makes no difference, so equal places are equal positions.
static txt_pos simplest(const txt_layout *l, txt_pos pos) {
  if (!pos.trailing) return pos;
  place a = find_place(l, pos), b = find_place(l, (txt_pos){pos.byte, false});
  pos.trailing = a.line != b.line || fabsf(a.x - b.x) > 0.01f;
  return pos;
}

spfx_rect txt_layout_caret(const txt_layout *l, txt_pos pos) {
  place p = find_place(l, pos);
  return (spfx_rect){p.x, (float)p.line * l->size.line_height, 0, l->size.line_height};
}

// ---- Hit testing ----

// The position at the left or right edge of a cell.
static txt_pos cell_edge(const txt_layout *l, uint32_t cell, bool right) {
  bool rtl = l->cells[cell].level & 1;
  bool start = rtl == right || l->cells[cell].flags & TXT_CLUSTER_NEWLINE;
  return start ? (txt_pos){l->cells[cell].byte, false} : (txt_pos){cell_byte(l, cell + 1), true};
}

static txt_pos hit_line(const txt_layout *l, int line, float x) {
  const txt_line *at = &l->lines[line];
  if (at->first == at->end) return (txt_pos){cell_byte(l, at->first), false};
  for (uint32_t i = at->first; i < at->end; i++) {
    const txt_cell *cell = &l->cells[l->order[i]];
    if (x < cell->x + cell->w / 2) return simplest(l, cell_edge(l, l->order[i], false));
    if (x < cell->x + cell->w) return simplest(l, cell_edge(l, l->order[i], true));
  }
  return simplest(l, cell_edge(l, l->order[at->end - 1], true));
}

txt_pos txt_layout_hit(const txt_layout *l, float x, float y) {
  float row = l->size.line_height > 0 ? floorf(y / l->size.line_height) : 0;
  int line = row >= (float)l->line_count ? l->line_count - 1 : row > 0 ? (int)row : 0;
  return hit_line(l, line, isnan(x) ? 0 : x);
}

// ---- Selection ----

int txt_layout_rects(const txt_layout *l, uint32_t from, uint32_t to, spfx_rect *out, int capacity) {
  if (from >= to || !l->cell_count) return 0;
  uint32_t first = cell_at_byte(l, from), end = cell_at_byte(l, to);
  // Part of a grapheme selects all of it.
  if (end < (uint32_t)l->cell_count && l->cells[end].byte < to) end++;
  if (first >= end) return 0;
  int count = 0;
  for (int i = line_of_cell(l, first); i < l->line_count && l->lines[i].first < end; i++) {
    const txt_line *line = &l->lines[i];
    spfx_rect rect = {0, (float)i * l->size.line_height, 0, l->size.line_height};
    for (uint32_t k = line->first; k <= line->end; k++) {
      bool more = k < line->end;
      uint32_t cell = more ? l->order[k] : 0;
      if (more && cell >= first && cell < end) {
        if (rect.w <= 0) rect.x = l->cells[cell].x;
        rect.w = l->cells[cell].x + l->cells[cell].w - rect.x;
        continue;
      }
      if (rect.w > 0) {
        if (count < capacity) out[count] = rect;
        count++;
      }
      rect.w = 0;
    }
  }
  return count;
}

// ---- Movement ----

// How many cells of its line are left of a position.
static uint32_t cells_before(const txt_layout *l, txt_pos pos, int line_index) {
  const txt_line *line = &l->lines[line_index];
  uint32_t cell = cell_at_byte(l, pos.byte), count = (uint32_t)l->cell_count;
  bool after_newline = cell > 0 && l->cells[cell - 1].flags & TXT_CLUSTER_NEWLINE;
  bool after = cell > 0 && !after_newline && (pos.trailing || cell == count);
  if (!after && cell == count) return 0;
  if (after) cell--;
  uint32_t slot = 0;
  while (l->order[line->first + slot] != cell) slot++;
  bool right_edge = after != (bool)(l->cells[cell].level & 1);
  return slot + right_edge;
}

// The end of a line that a caret can stand at: before its newline, or before spaces that hang over the edge.
static txt_pos line_end(const txt_layout *l, const txt_line *line) {
  uint32_t end = line->end;
  while (end > line->first && l->cells[end - 1].w <= 0) end--;
  return simplest(l, (txt_pos){cell_byte(l, end), end > line->first});
}

// Where an arrow comes into a line: at its left edge going right, at its right edge going left.
static txt_pos enter_line(const txt_layout *l, const txt_line *line, bool right) {
  uint32_t count = line->end - line->first, unseen = line->first;
  for (uint32_t k = 0; k < count; k++) {
    uint32_t cell = l->order[right ? line->first + k : line->end - 1 - k];
    if (l->cells[cell].w > 0) {
      if (k == 0) return simplest(l, cell_edge(l, cell, !right));
      break;
    }
    unseen = cell;
  }
  // A newline or hanging spaces take no room, so the position before them is the one at this edge.
  return simplest(l, (txt_pos){cell_byte(l, unseen), false});
}

// Whether no cell that takes room is left that way.
static bool at_edge(const txt_layout *l, const txt_line *line, uint32_t slot, bool right) {
  while (right ? slot < line->end - line->first : slot > 0) {
    uint32_t cell = l->order[line->first + (right ? slot++ : --slot)];
    if (l->cells[cell].w > 0) return false;
  }
  return true;
}

static txt_pos move_visually(const txt_layout *l, txt_pos from, bool right) {
  int line_index = find_place(l, from).line;
  const txt_line *line = &l->lines[line_index];
  uint32_t cells = line->end - line->first, slot = cells_before(l, from, line_index);
  // One direction for the whole text, its first paragraph's. If each line had its own, the same arrow would
  // lead back and forth between two paragraphs of opposite directions.
  bool forward = right != l->lines[0].rtl;
  txt_pos passed = from; // Past characters that take no room.
  while (right ? slot < cells : slot > 0) {
    uint32_t cell = l->order[line->first + (right ? slot : slot - 1)];
    slot = right ? slot + 1 : slot - 1;
    txt_pos to = simplest(l, cell_edge(l, cell, right));
    passed = to;
    if (l->cells[cell].w <= 0) continue; // Stopping here would show no movement.
    // The end of a wrapped line and the start of the next are one place in the text. At the line's edge the
    // latter is shown, if that's where the arrow would come in.
    if (forward && to.trailing && line->soft && to.byte == cell_byte(l, line->end) &&
        at_edge(l, line, slot, right)) {
      txt_pos next = enter_line(l, line + 1, right);
      if (next.byte == to.byte && !next.trailing) return next;
    }
    return to;
  }
  int next = line_index + (forward ? 1 : -1);
  if (next < 0 || next > last_line(l)) return passed;
  txt_pos to = enter_line(l, &l->lines[next], right);
  // Coming back over a wrap, the edge can be the very place in the text that's being left.
  bool same = !forward && l->lines[next].soft && to.byte == passed.byte;
  return same ? move_visually(l, (txt_pos){to.byte, true}, right) : to;
}

// ---- Moving by word ----

#define NO_CELL UINT32_MAX

typedef struct walker {
  int line;
  uint32_t slot; // How many cells of the line are left of it.
} walker;

// The next cell on the way an arrow takes through the lines, which is passed by that. NO_CELL at the end.
static uint32_t pass_cell(const txt_layout *l, walker *at, bool right) {
  int onwards = right != l->lines[0].rtl ? 1 : -1;
  for (;;) {
    const txt_line *line = &l->lines[at->line];
    if (right ? at->slot < line->end - line->first : at->slot > 0)
      return l->order[line->first + (right ? at->slot++ : --at->slot)];
    int next = at->line + onwards;
    if (next < 0 || next > last_line(l)) return NO_CELL;
    at->line = next;
    at->slot = right ? 0 : l->lines[next].end - l->lines[next].first;
  }
}

static bool word_boundary(const txt_layout *l, uint32_t cell) {
  return (cell < (uint32_t)l->cell_count && l->cells[cell].flags & TXT_CLUSTER_WORD_START) ||
         (cell > 0 && l->cells[cell - 1].flags & TXT_CLUSTER_WORD_END);
}

// The first cell of the word a cell is in, NO_CELL between words.
static uint32_t word_of(const txt_layout *l, uint32_t cell) {
  for (;; cell--) {
    if (l->cells[cell].flags & TXT_CLUSTER_WORD_START) return cell;
    if (!cell || l->cells[cell - 1].flags & TXT_CLUSTER_WORD_END) return NO_CELL;
  }
}

// Which cell the text goes on with at the left or right edge of this one.
static uint32_t edge_cell(const txt_layout *l, uint32_t cell, bool right) {
  bool start = (bool)(l->cells[cell].level & 1) == right || l->cells[cell].flags & TXT_CLUSTER_NEWLINE;
  return start ? cell : cell + 1;
}

// The plain arrow's way, up to the next place where a word is left behind: its end where the arrow points
// along the word, its start where it points against it. Between two words that show as one, neither edge may
// be there.
static txt_pos move_by_word(const txt_layout *l, txt_pos from, bool right) {
  place start = find_place(l, from);
  walker at = {start.line, cells_before(l, from, start.line)};
  txt_pos to = from;
  for (uint32_t cell = pass_cell(l, &at, right), next; cell != NO_CELL; cell = next) {
    int line = at.line;
    next = pass_cell(l, &at, right);
    bool edge = word_boundary(l, edge_cell(l, cell, right));
    bool leaves = false;
    if (next != NO_CELL && (edge || word_boundary(l, edge_cell(l, next, !right)))) {
      uint32_t word = word_of(l, cell);
      leaves = word != NO_CELL && word != word_of(l, next);
    }
    if (next != NO_CELL && !leaves) continue;
    if (next == NO_CELL && at.line != line) return (txt_pos){l->end_byte, false}; // An empty last line.
    // Digits inside a right-to-left word end in its middle; the word's own end is what follows them.
    if (leaves && !edge)
      to = simplest(l, cell_edge(l, next, !right));
    else if (l->cells[cell].w > 0)
      to = move_visually(l, cell_edge(l, cell, !right), right);
    else
      to = simplest(l, cell_edge(l, cell, right));
    place now = find_place(l, to);
    // Characters without width can end a word. Stopping there would show no movement.
    if (leaves && (now.line != start.line || fabsf(now.x - start.x) > 0.01f)) return to;
  }
  return to;
}

txt_pos txt_layout_move(const txt_layout *l, txt_pos from, txt_move move, float *goal_x) {
  // Start from a real position, whatever was passed in.
  from.byte = cell_byte(l, cell_at_byte(l, from.byte));
  from = simplest(l, from);
  if (goal_x && move != TXT_UP && move != TXT_DOWN) *goal_x = -1;
  place at = find_place(l, from);
  const txt_line *line = &l->lines[at.line];
  switch (move) {
  case TXT_LEFT:
  case TXT_RIGHT: return move_visually(l, from, move == TXT_RIGHT);
  case TXT_WORD_LEFT:
  case TXT_WORD_RIGHT: return move_by_word(l, from, move == TXT_WORD_RIGHT);
  case TXT_UP:
  case TXT_DOWN: {
    float x = goal_x && *goal_x >= 0 ? *goal_x : at.x;
    if (goal_x) *goal_x = x;
    int to = at.line + (move == TXT_DOWN ? 1 : -1);
    return to < 0 || to > last_line(l) ? from : hit_line(l, to, x);
  }
  case TXT_LINE_START: return (txt_pos){cell_byte(l, line->first), false};
  case TXT_LINE_END: return line_end(l, line);
  }
  return from;
}
