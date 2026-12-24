// The order of things: moving what is chosen up, down, into something and out again, by keys and by dragging
// it in the outline.
#include "look/parts.h"

#define NOT_FILTERED "Clear the filter first, to see where it goes."

void look_family_read(look *l) {
  l->family = (look_family){0};
  if (!l->chosen_count) return;
  ses_item *items = look_keep(l, l->chosen_count * sizeof(*items));
  size_t count = ses_selection(l->ses, items, l->chosen_count);
  if (count > l->chosen_count) count = l->chosen_count;
  look_family f = {.off = true};
  for (size_t i = 0; i < count; i++) {
    const look_node *n = look_node_of(l, look_node_id(items[i]));
    if (!n) continue;
    uint32_t place = (uint32_t)(n - l->nodes) - l->nodes[n->parent].first;
    if (!f.count) {
      f.parent = n->parent;
      f.first = f.last = place;
    }
    f.apart |= n->parent != f.parent;
    if (place < f.first) f.first = place;
    if (place > f.last) f.last = place;
    f.off &= n->row.off;
    f.count++;
  }
  if (f.count) l->family = f;
}

static ses_item *chosen_items(const look *l, size_t *count) {
  size_t room = ses_selection(l->ses, NULL, 0);
  ses_item *items = look_grow(NULL, room + 1, sizeof(*items));
  *count = ses_selection(l->ses, items, room);
  if (*count > room) *count = room;
  return items;
}

static bool refuse(const char **why, const char *reason) {
  *why = reason;
  return false;
}

bool look_order(const look *l, look_do what, ses_item *parent, ses_item *after, const char **why) {
  const look_family *f = &l->family;
  if (!f->count) return refuse(why, "Choose something first.");
  if (f->apart) return refuse(why, "They lie in different places. Drag them instead.");
  if (l->filter[0]) return refuse(why, NOT_FILTERED);
  const look_node *in = &l->nodes[f->parent], *child = &l->nodes[in->first];
  bool gaps = f->last - f->first + 1 > f->count; // Then moving up or down also brings them together.
  *parent = in->row.item;
  *after = (ses_item){.id = SPFX_DOC_FIRST};
  switch (what) {
  case LOOK_DO_UP:
    if (!f->first && !gaps) return refuse(why, "It is the first one.");
    if (f->first > 1) *after = child[f->first - 2].row.item;
    break;
  case LOOK_DO_DOWN:
    if (f->last + 1 == in->count && !gaps) return refuse(why, "It is the last one.");
    *after = f->last + 1 < in->count ? child[f->last + 1].row.item : (ses_item){0}; // Zero: the last place.
    break;
  case LOOK_DO_INTO:
    if (!f->first) return refuse(why, "Nothing stands above it to put it into.");
    *parent = child[f->first - 1].row.item;
    *after = (ses_item){0};
    break;
  default:
    if (!f->parent) return refuse(why, "It lies in nothing.");
    *parent = l->nodes[in->parent].row.item;
    *after = in->row.item;
    break;
  }
  return true;
}

void look_reorder(look *l, look_do what) {
  ses_item parent, after;
  const char *why = NULL;
  size_t count;
  ses_item *items = chosen_items(l, &count);
  if (!look_order(l, what, &parent, &after, &why) ||
      !ses_can_move_items(l->ses, items, count, parent, after, &why)) {
    if (why) look_say(l, "%s", why);
  } else if (ses_move_items(l->ses, items, count, parent, after)) {
    spfx_ui_tree_set_open(l->tree, look_node_id(parent), true);
    l->revealed = 0; // It went somewhere else, and stays in view.
  }
  free(items);
}

// ---- By dragging ----

// False if one of them is something the running game made.
static bool items_of(const look *l, const uint64_t *nodes, int64_t count, ses_item *out) {
  for (int64_t i = 0; i < count; i++) {
    const look_node *n = look_node_of(l, nodes[i]);
    if (!n || !n->row.item.id.value) return false;
    out[i] = n->row.item;
  }
  return true;
}

static bool may_move(look *l, const uint64_t *nodes, int64_t count, uint64_t parent, uint64_t after,
                     ses_item **items, ses_item *to, ses_item *behind, const char **why) {
  *why = NULL;
  const look_node *in = parent ? look_node_of(l, parent) : l->nodes, *above = look_node_of(l, after);
  if (l->play != SES_EDITING) return refuse(why, "Stop the game first.");
  if (l->filter[0]) return refuse(why, NOT_FILTERED);
  *items = look_keep(l, (size_t)(count + 1) * sizeof(**items));
  if (!in || !items_of(l, nodes, count, *items)) return false;
  *to = in->row.item;
  *behind = above ? above->row.item : (ses_item){.id = SPFX_DOC_FIRST};
  return ses_can_move_items(l->ses, *items, (size_t)count, *to, *behind, why);
}

bool look_can_move(void *user, const uint64_t *nodes, int64_t count, uint64_t parent, uint64_t after) {
  ses_item *items, to, behind;
  const char *why;
  look *l = user;
  bool good = may_move(l, nodes, count, parent, after, &items, &to, &behind, &why);
  // The tree draws no line where it can't go. Why not is said over the scene, for as long as that is so.
  if (!good && why) look_say(l, "%s", why);
  return good;
}

void look_move(void *user, const uint64_t *nodes, int64_t count, uint64_t parent, uint64_t after) {
  ses_item *items, to, behind;
  const char *why;
  look *l = user;
  if (!may_move(l, nodes, count, parent, after, &items, &to, &behind, &why)) return;
  if (ses_move_items(l->ses, items, (size_t)count, to, behind) && parent)
    spfx_ui_tree_set_open(l->tree, parent, true);
}
