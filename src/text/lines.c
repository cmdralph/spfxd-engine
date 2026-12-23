// Breaking a paragraph into lines, cutting text that doesn't fit, and ordering a line for drawing.
#include "text/txt_internal.h"

// A label is often laid out in exactly the width measured for it. Rounding on the way mustn't break its line.
#define SLACK 0.05f

// The end of the clusters that share glyphs with the one at `at`.
static int group_end(const txt_build *b, int at, int end) {
  do at++;
  while (at < end && b->clusters[at].flags & TXT_CLUSTER_PART);
  return at;
}

static double width_of(const txt_build *b, int first, int end) {
  double width = 0;
  for (int c = first; c < end; c++) width += (double)b->clusters[c].advance;
  return width;
}

// The end of clusters [first, end) without the spaces and the newline they end in.
static int without_spaces(const txt_build *b, int first, int end) {
  while (end > first && b->clusters[end - 1].flags & (TXT_CLUSTER_SPACE | TXT_CLUSTER_NEWLINE) &&
         !(b->clusters[end - 1].flags & TXT_CLUSTER_PART))
    end--;
  return end;
}

// The end of a line that starts at `first`: the last allowed break that fits, or as much of a long word as
// fits. Always moves on, however narrow the line.
static int fit_line(const txt_build *b, int first, int end) {
  double width = 0;
  int at = first, last_break = first;
  while (at < end) {
    int next = group_end(b, at, end);
    double w = width_of(b, at, next);
    bool space = b->clusters[at].flags & TXT_CLUSTER_SPACE;
    if (!space && at > first && width + w > (double)(b->limit + SLACK))
      return last_break > first ? last_break : at;
    width += w;
    at = next;
    if (b->clusters[at - 1].flags & TXT_CLUSTER_BREAK) last_break = at;
  }
  return end;
}

// Shortens a line to make room for the ellipsis at its end.
static void add_ellipsis(const txt_build *b, txt_line *line, int end) {
  double width = (double)b->ellipsis_width;
  int at = (int)line->first;
  while (at < end) {
    int next = group_end(b, at, end);
    double w = width_of(b, at, next);
    if (b->limit > 0 && width + w > (double)(b->limit + SLACK)) break;
    width += w;
    at = next;
  }
  line->end = (uint32_t)without_spaces(b, (int)line->first, at);
  line->ellipsis = true;
}

// Spaces at the end of a wrapped line take no room; at the end of a paragraph or a label they take what is
// left, so the caret still moves while someone types them.
static void measure_line(txt_build *b, txt_line *line) {
  int first = (int)line->first, end = (int)line->end, text_end = without_spaces(b, first, end);
  double width = width_of(b, first, text_end);
  bool limited = b->limit > 0; // Only wrapped text and text that may be cut have a limit.
  for (int c = text_end; c < end; c++) {
    float room = line->soft ? 0.0f : BAS_MAX(0.0f, b->limit - (float)width);
    if (limited) b->clusters[c].advance = BAS_MIN(b->clusters[c].advance, room);
    width += (double)b->clusters[c].advance;
  }
  if (line->ellipsis) width += (double)b->ellipsis_width;
  line->width = (float)width;
}

bool txt_build_lines(txt_system *txt, txt_build *b, int first, int end) {
  const txt_key *key = b->key;
  bool wrap = key->flags & TXT_WRAP, ellipsis = key->flags & TXT_ELLIPSIS;
  int at = first;
  do {
    int stop = wrap && b->limit > 0 ? fit_line(b, at, end) : end;
    txt_line line = {
        .first = (uint32_t)at, .end = (uint32_t)stop, .rtl = b->base_level & 1, .soft = stop < end};
    bool last_allowed = key->max_lines && txt->lines.count + 1 >= key->max_lines;
    bool cut = last_allowed ? stop < b->content_end || key->over : stop == b->cluster_count && key->over;
    // Spaces at the end don't count: a name that fits isn't cut for them.
    if (!wrap && ellipsis && b->limit > 0 &&
        width_of(b, at, without_spaces(b, at, end)) > (double)(b->limit + SLACK))
      cut = true;
    if (cut || last_allowed) line.soft = false;
    if (cut && ellipsis)
      add_ellipsis(b, &line, end);
    else if (cut)
      line.end = (uint32_t)without_spaces(b, at, stop);
    // The newline goes with the line it ends, unless there's no line after it to move to.
    if (stop == end && end < b->cluster_count && !last_allowed) line.end++;
    measure_line(b, &line);
    BAS_PUSH(txt->allocator, &txt->lines, line);
    b->cut = b->cut || cut;
    if (cut || last_allowed) return false;
    at = stop;
  } while (at < end);
  return true;
}

void txt_order_line(txt_cluster *clusters, const txt_line *line, uint32_t *order) {
  int first = (int)line->first, count = (int)(line->end - line->first);
  uint8_t base = line->rtl;
  // Spaces at the end of a line belong to the paragraph, not to the word before them.
  for (int i = count - 1; i >= 0; i--) {
    txt_cluster *c = &clusters[first + i];
    if (!(c->flags & (TXT_CLUSTER_SPACE | TXT_CLUSTER_NEWLINE)) || c->flags & TXT_CLUSTER_PART) break;
    c->level = base;
  }
  int highest = 0;
  for (int i = 0; i < count; i++) {
    order[i] = (uint32_t)(first + i);
    highest = BAS_MAX(highest, clusters[first + i].level);
  }
  // From the deepest level up, turn around every stretch at that level or deeper.
  for (int level = highest; level > 0; level--) {
    for (int i = 0; i < count;) {
      if (clusters[order[i]].level < level) {
        i++;
        continue;
      }
      int end = i;
      while (end < count && clusters[order[end]].level >= level) end++;
      for (int a = i, z = end - 1; a < z; a++, z--) {
        uint32_t swap = order[a];
        order[a] = order[z];
        order[z] = swap;
      }
      i = end;
    }
  }
}
