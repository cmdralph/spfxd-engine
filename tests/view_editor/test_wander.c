// Random walks through the arrangements: wander.c says what they do and what they check.
#include "test.h"
#include "view_editor/wander.h"

// These are walks that found something. The list of seeds ends with 0. Few in each test, because a machine
// that draws without a graphics card takes ten seconds for some.
static void walk_all(const uint32_t *seeds, bool deep, bool large) {
  while (*seeds) wander_on(*seeds++, deep, large);
}

TEST(what_is_promised_on_arrival_holds_wherever_somebody_comes_from) {
  walk_all((const uint32_t[]){286, 1087, 73, 0}, false, false);
}

TEST(what_is_promised_on_arrival_holds_beside_things_at_the_edge) {
  walk_all((const uint32_t[]){97, 41, 899, 0}, false, false);
}

TEST(what_is_promised_on_arrival_holds_in_narrow_windows) {
  walk_all((const uint32_t[]){1790, 470, 0}, false, false);
}

TEST(what_is_promised_on_arrival_holds_with_depth) {
  walk_all((const uint32_t[]){210, 297, 44, 0}, true, false);
}

TEST(what_is_promised_on_arrival_holds_with_depth_behind_the_camera) {
  walk_all((const uint32_t[]){27, 702, 3267, 0}, true, false);
}

TEST(what_is_promised_on_arrival_holds_with_large_things) {
  walk_all((const uint32_t[]){220, 133, 0}, false, true);
}

TEST(what_is_promised_on_arrival_holds_with_groups) {
  walk_all((const uint32_t[]){255, 2441, 0}, false, true);
}

TEST(what_is_promised_on_arrival_holds_with_large_things_and_depth) {
  walk_all((const uint32_t[]){753, 127, 2145, 0}, true, true);
}
