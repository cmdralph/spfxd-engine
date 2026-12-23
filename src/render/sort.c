#include "render/render.h"

enum { RADIX = 256, SEQUENCE_BYTES = 4, KEY_BYTES = 8, PASSES = SEQUENCE_BYTES + KEY_BYTES };

uint64_t rnd_layer_key(int32_t layer, int32_t order) {
  // Flipping the sign bit makes signed numbers compare correctly as unsigned ones.
  uint32_t high = (uint32_t)layer ^ 0x80000000u, low = (uint32_t)order ^ 0x80000000u;
  return (uint64_t)high << 32 | low;
}

// The byte a pass sorts by: the sequence first because it is the less significant part, then the key.
static inline uint32_t digit(const rnd_sort_item *item, int pass) {
  if (pass < SEQUENCE_BYTES) return item->sequence >> (pass * 8) & 0xffu;
  return (uint32_t)(item->key >> ((pass - SEQUENCE_BYTES) * 8)) & 0xffu;
}

static bool in_order(const rnd_sort_item *items, int count) {
  for (int i = 1; i < count; i++) {
    const rnd_sort_item *a = &items[i - 1], *b = &items[i];
    if (a->key > b->key || (a->key == b->key && a->sequence > b->sequence)) return false;
  }
  return true;
}

void rnd_sort(rnd_sort_item *items, rnd_sort_item *scratch, int count) {
  // Items are usually gathered in tree order on one layer, so checking first often saves the whole sort.
  if (count < 2 || in_order(items, count)) return;

  uint32_t histogram[PASSES][RADIX];
  memset(histogram, 0, sizeof histogram);
  for (int i = 0; i < count; i++) {
    uint32_t sequence = items[i].sequence;
    uint64_t key = items[i].key;
    for (int b = 0; b < SEQUENCE_BYTES; b++) histogram[b][sequence >> (b * 8) & 0xffu]++;
    for (int b = 0; b < KEY_BYTES; b++) histogram[SEQUENCE_BYTES + b][key >> (b * 8) & 0xffu]++;
  }

  rnd_sort_item *from = items, *to = scratch;
  for (int pass = 0; pass < PASSES; pass++) {
    uint32_t *counts = histogram[pass];
    // Every item has the same byte, so this pass would change nothing.
    if (counts[digit(&from[0], pass)] == (uint32_t)count) continue;
    uint32_t at = 0;
    for (int d = 0; d < RADIX; d++) {
      uint32_t n = counts[d];
      counts[d] = at;
      at += n;
    }
    for (int i = 0; i < count; i++) to[counts[digit(&from[i], pass)]++] = from[i];
    rnd_sort_item *swap = from;
    from = to;
    to = swap;
  }
  if (from != items) memcpy(items, from, sizeof *items * (size_t)count);
}

int rnd_batch_build(const rnd_sort_item *sorted, const uint32_t *state_of_item, int count, rnd_batch *out) {
  int batches = 0;
  for (int i = 0; i < count; i++) {
    uint32_t state = state_of_item[sorted[i].item];
    if (batches > 0 && out[batches - 1].state == state)
      out[batches - 1].count++;
    else
      out[batches++] = (rnd_batch){state, (uint32_t)i, 1};
  }
  return batches;
}
