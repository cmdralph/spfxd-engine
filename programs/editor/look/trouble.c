// Which problems a person has looked at. One that wasn't gives the number of them its colour.
#include "look/parts.h"

static bool looked_at(const look *l, uint64_t key) {
  for (size_t i = 0; i < l->looked_count; i++)
    if (l->looked[i] == key) return true;
  return false;
}

static bool is_trouble(const ses_problem *p) {
  return p->severity != SPFX_NOTE;
}

bool look_about_chosen(const look *l, const ses_problem *p) {
  // Things made by the game have no lasting ID, and a problem may still know one that is gone.
  return is_trouble(p) && p->item.entity.id && p->item.entity.id == l->chosen.entity.id;
}

void look_saw(look *l, uint64_t key) {
  if (looked_at(l, key)) return;
  if (l->looked_count == l->looked_room) {
    l->looked_room = l->looked_room ? l->looked_room * 2 : 16;
    l->looked = look_grow(l->looked, l->looked_room, sizeof(*l->looked));
  }
  l->looked[l->looked_count++] = key;
  l->looked_for = 0;
}

void look_saw_all(look *l) {
  for (size_t i = 0; i < l->problem_count; i++)
    if (is_trouble(&l->problems[i])) look_saw(l, l->problems[i].key);
}

static uint64_t what_there_is(const look *l) {
  uint64_t hash = 1469598103934665603u;
  for (size_t i = 0; i < l->problem_count; i++)
    if (is_trouble(&l->problems[i])) hash = (hash ^ l->problems[i].key) * 1099511628211u;
  return hash | 1; // 0 is for "not known".
}

// What was solved is forgotten, so that the same problem is new when it comes back.
static void forget_solved(look *l) {
  size_t kept = 0;
  for (size_t i = 0; i < l->looked_count; i++)
    for (size_t p = 0; p < l->problem_count; p++)
      if (is_trouble(&l->problems[p]) && l->problems[p].key == l->looked[i]) {
        l->looked[kept++] = l->looked[i];
        break;
      }
  l->looked_count = kept;
}

bool look_unseen(look *l) {
  uint64_t now = what_there_is(l);
  if (now == l->looked_for) return l->unseen;
  l->looked_for = now;
  forget_solved(l);
  l->unseen = false;
  for (size_t i = 0; i < l->problem_count && !l->unseen; i++)
    l->unseen = is_trouble(&l->problems[i]) && !looked_at(l, l->problems[i].key);
  return l->unseen;
}
