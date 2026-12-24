// Somebody who works in no order, and the rules of the view after every step (wander.c).
#ifndef TEST_VIEW_EDITOR_WANDER_H
#define TEST_VIEW_EDITOR_WANDER_H

#include <stdbool.h>
#include <stdint.h>

// Sixty steps. `deep`: from a view with depth. `large`: the ground, the sky and groups are chosen as well.
void wander_on(uint32_t seed, bool deep, bool large);

#endif
