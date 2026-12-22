#include "test.h"

#include "render/render.h"

#include <stdlib.h>

static uint64_t next_random(uint64_t *state) {
  *state ^= *state << 13;
  *state ^= *state >> 7;
  *state ^= *state << 17;
  return *state;
}

// What a stable sort must give: by key, then sequence, then the order the items came in.
static int expected_order(const void *a, const void *b) {
  const rnd_sort_item *x = a, *y = b;
  if (x->key != y->key) return x->key < y->key ? -1 : 1;
  if (x->sequence != y->sequence) return x->sequence < y->sequence ? -1 : 1;
  return x->item < y->item ? -1 : x->item > y->item;
}

static void check_sorts(rnd_sort_item *items, int count) {
  size_t bytes = sizeof *items * (size_t)count;
  rnd_sort_item *expected = malloc(bytes), *scratch = malloc(bytes);
  memcpy(expected, items, bytes);
  qsort(expected, (size_t)count, sizeof *expected, expected_order);
  rnd_sort(items, scratch, count);
  int wrong = 0;
  for (int i = 0; i < count; i++) wrong += expected_order(&items[i], &expected[i]) != 0;
  CHECK_INT(wrong, 0);
  free(expected);
  free(scratch);
}

TEST(sort_is_stable_over_many_equal_keys) {
  const int count = 100000;
  rnd_sort_item *items = malloc(sizeof *items * count);
  uint64_t state = 1;
  for (int i = 0; i < count; i++) {
    uint64_t r = next_random(&state);
    items[i] = (rnd_sort_item){rnd_layer_key((int)(r % 5) - 2, (int)(r >> 8 & 7) - 3),
                               (uint32_t)(r >> 16 & 63), (uint32_t)i};
  }
  check_sorts(items, count);
  free(items);
}

TEST(sort_handles_every_bit_of_key_and_sequence) {
  const int count = 100000;
  rnd_sort_item *items = malloc(sizeof *items * count);
  uint64_t state = 7;
  for (int i = 0; i < count; i++) {
    uint64_t key = next_random(&state);
    items[i] = (rnd_sort_item){key, (uint32_t)next_random(&state), (uint32_t)i};
  }
  check_sorts(items, count);
  free(items);
}

TEST(sort_handles_short_sorted_and_reversed_lists) {
  rnd_sort_item one = {5, 1, 9}, spare;
  rnd_sort(&one, &spare, 1);
  rnd_sort(&one, &spare, 0);
  CHECK_INT(one.item, 9);

  rnd_sort_item items[300];
  for (int i = 0; i < 300; i++) items[i] = (rnd_sort_item){(uint64_t)i, 0, (uint32_t)i};
  check_sorts(items, 300);
  // One differing byte, so an odd number of passes runs and the result must be copied back.
  for (int i = 0; i < 200; i++) items[i] = (rnd_sort_item){(uint64_t)(199 - i), 0, (uint32_t)i};
  check_sorts(items, 200);
  CHECK_INT(items[0].item, 199);
  // Equal keys: the sequence decides.
  for (int i = 0; i < 300; i++) items[i] = (rnd_sort_item){42, (uint32_t)(299 - i), (uint32_t)i};
  check_sorts(items, 300);
}

TEST(sort_layer_keys_order_signed_layers_then_orders) {
  CHECK(rnd_layer_key(INT32_MIN, INT32_MAX) < rnd_layer_key(-1, INT32_MIN));
  CHECK(rnd_layer_key(-1, INT32_MAX) < rnd_layer_key(0, INT32_MIN));
  CHECK(rnd_layer_key(0, -1) < rnd_layer_key(0, 0));
  CHECK(rnd_layer_key(0, 0) < rnd_layer_key(0, 1));
  CHECK(rnd_layer_key(0, INT32_MAX) < rnd_layer_key(1, INT32_MIN));
  CHECK(rnd_layer_key(1, 0) < rnd_layer_key(INT32_MAX, 0));
}

TEST(sort_batches_merge_neighbours_and_never_reorder) {
  enum { COUNT = 5000 };
  static const int runs[] = {1, 2, 3, 100};
  rnd_sort_item *sorted = malloc(sizeof *sorted * COUNT);
  uint32_t *states = malloc(sizeof *states * COUNT);
  rnd_batch *batches = malloc(sizeof *batches * COUNT);
  uint64_t state = 3;
  for (int round = 0; round < BAS_COUNT(runs); round++) {
    uint32_t current = 0;
    for (int i = 0; i < COUNT; i++) {
      if (i % runs[round] == 0) current = (uint32_t)(next_random(&state) % 3);
      // Items are stored back to front, so a batcher that read states by position would be caught.
      sorted[i] = (rnd_sort_item){0, (uint32_t)i, (uint32_t)(COUNT - 1 - i)};
      states[COUNT - 1 - i] = current;
    }
    int n = rnd_batch_build(sorted, states, COUNT, batches);
    uint32_t at = 0;
    int wrong = 0;
    for (int b = 0; b < n; b++) {
      wrong += batches[b].first != at || batches[b].count == 0;
      wrong += b > 0 && batches[b].state == batches[b - 1].state;
      for (uint32_t i = 0; i < batches[b].count; i++, at++)
        wrong += states[sorted[at].item] != batches[b].state;
    }
    CHECK_INT(at, COUNT);
    CHECK_INT(wrong, 0);
  }
  CHECK_INT(rnd_batch_build(sorted, states, 0, batches), 0);
  free(sorted);
  free(states);
  free(batches);
}
