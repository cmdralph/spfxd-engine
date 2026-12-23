#include "world/wld_internal.h"

// ---- Links ----

static uint32_t *first_of(spfx_world *w, uint32_t parent) {
  return parent ? &wld_record_at(w, parent - 1)->first_child : &w->first_root;
}
static uint32_t *last_of(spfx_world *w, uint32_t parent) {
  return parent ? &wld_record_at(w, parent - 1)->last_child : &w->last_root;
}

void wld_link(spfx_world *w, uint32_t slot, uint32_t parent, uint32_t before) {
  wld_record *r = wld_record_at(w, slot);
  r->parent = parent;
  r->depth = parent ? (uint16_t)(wld_record_at(w, parent - 1)->depth + 1) : 1;
  r->next = before;
  r->prev = before ? wld_record_at(w, before - 1)->prev : *last_of(w, parent);
  *(r->prev ? &wld_record_at(w, r->prev - 1)->next : first_of(w, parent)) = slot + 1;
  *(r->next ? &wld_record_at(w, r->next - 1)->prev : last_of(w, parent)) = slot + 1;
  w->order_stale = true;
}

void wld_unlink(spfx_world *w, uint32_t slot) {
  wld_record *r = wld_record_at(w, slot);
  *(r->prev ? &wld_record_at(w, r->prev - 1)->next : first_of(w, r->parent)) = r->next;
  *(r->next ? &wld_record_at(w, r->next - 1)->prev : last_of(w, r->parent)) = r->prev;
  r->prev = r->next = WLD_NONE;
  w->order_stale = true;
}

// ---- Switching off ----

// Brings WLD_OFF_TREE up to date from `top` down. Where it doesn't change, nothing below does.
static void update_off(spfx_world *w, uint32_t top) {
  bool same = false;
  for (uint32_t at = top; at; at = wld_walk(w, at, top, same)) {
    wld_record *r = wld_record_at(w, at - 1);
    bool off = r->flags & WLD_OFF || (r->parent && wld_record_at(w, r->parent - 1)->flags & WLD_OFF_TREE);
    same = off == !!(r->flags & WLD_OFF_TREE);
    if (same) continue;
    r->flags ^= WLD_OFF_TREE;
    wld_components_set_off(w, at - 1, off);
  }
}

void spfx_set_active_at(spfx_world *w, spfx_entity e, bool active, const char *file, int line) {
  uint32_t slot;
  if (!wld_find_write(w, e, &slot, file, line, active ? "switched on" : "switched off")) return;
  wld_record *r = wld_record_at(w, slot);
  r->flags = active ? r->flags & ~(uint32_t)WLD_OFF : r->flags | WLD_OFF;
  update_off(w, slot + 1);
}

bool spfx_active(const spfx_world *w, spfx_entity e) {
  uint32_t slot;
  return spfx_alive(w, e) && wld_find(w, e, &slot) && !(wld_record_at(w, slot)->flags & WLD_OFF_TREE);
}

// ---- Reading the tree ----

static spfx_entity handle_of(const spfx_world *w, uint32_t link) {
  return link ? wld_handle_at(w, link - 1) : (spfx_entity){0};
}

spfx_entity spfx_parent(const spfx_world *w, spfx_entity e) {
  uint32_t slot;
  return handle_of(w, wld_find(w, e, &slot) ? wld_record_at(w, slot)->parent : WLD_NONE);
}
spfx_entity spfx_first_child(const spfx_world *w, spfx_entity e) {
  uint32_t slot;
  if (!e.id) return handle_of(w, w->first_root);
  return handle_of(w, wld_find(w, e, &slot) ? wld_record_at(w, slot)->first_child : WLD_NONE);
}
spfx_entity spfx_next_sibling(const spfx_world *w, spfx_entity e) {
  uint32_t slot;
  return handle_of(w, wld_find(w, e, &slot) ? wld_record_at(w, slot)->next : WLD_NONE);
}

uint32_t spfx_tree_order(spfx_world *w, spfx_entity e) {
  uint32_t slot, order = 0;
  if (!wld_find(w, e, &slot)) return UINT32_MAX;
  if (w->order_stale) {
    for (uint32_t root = w->first_root; root; root = wld_record_at(w, root - 1)->next)
      for (uint32_t at = root; at; at = wld_walk(w, at, root, false))
        wld_record_at(w, at - 1)->order = order++;
    w->order_stale = false;
  }
  return wld_record_at(w, slot)->order;
}

// ---- Finding by path ----

static size_t segment_length(const char *text) {
  const char *slash = strchr(text, '/');
  return slash ? (size_t)(slash - text) : strlen(text);
}

static bool named(const spfx_world *w, uint32_t link, const char *text, size_t length) {
  const char *name = wld_name_at(w, link - 1);
  return length && strncmp(name, text, length) == 0 && !name[length];
}

// Several entities may share a name, so a wrong turn is taken back. Each entity is looked at once at most.
spfx_entity spfx_find(const spfx_world *w, spfx_entity root, const char *path) {
  uint32_t slot, top = WLD_NONE;
  if (!path) return (spfx_entity){0};
  if (root.id) {
    if (!wld_find(w, root, &slot)) return (spfx_entity){0};
    top = slot + 1;
  }
  const char *text = path;
  size_t length = segment_length(text);
  uint32_t at = top ? wld_record_at(w, top - 1)->first_child : w->first_root;
  while (at) {
    const wld_record *r = wld_record_at(w, at - 1);
    if (named(w, at, text, length)) {
      if (!text[length]) return wld_handle_at(w, at - 1);
      if (r->first_child) {
        text += length + 1;
        length = segment_length(text);
        at = r->first_child;
        continue;
      }
    }
    while (!r->next && r->parent != top) { // Back up one level and one name.
      at = r->parent;
      r = wld_record_at(w, at - 1);
      text--;
      while (text > path && text[-1] != '/') text--;
      length = segment_length(text);
    }
    at = r->next;
  }
  return (spfx_entity){0};
}

// ---- Moving ----

static bool refuse(const spfx_world *w, uint32_t slot, const char *code, const char *file, int line,
                   const char *hint, const char *why) {
  wld_report(w, code, wld_handle_at(w, slot), file, line, hint, "%s can't move %s there: %s.",
             wld_site_text(w, file, line).text, wld_entity_text(w, slot).text, why);
  return false;
}

static uint32_t subtree_height(const spfx_world *w, uint32_t top) {
  uint32_t first = wld_record_at(w, top - 1)->depth, deepest = first;
  for (uint32_t at = top; at; at = wld_walk(w, at, top, false))
    deepest = BAS_MAX(deepest, wld_record_at(w, at - 1)->depth);
  return deepest - first + 1;
}

bool spfx_set_parent_at(spfx_world *w, spfx_entity e, spfx_entity parent, spfx_entity before, bool keep_world,
                        const char *file, int line) {
  uint32_t slot, found, up = WLD_NONE, next = WLD_NONE;
  if (!wld_find_write(w, e, &slot, file, line, "changed the parent of")) return false;
  if (parent.id) {
    if (!wld_find_write(w, parent, &found, file, line, "added a child to")) return false;
    up = found + 1;
  }
  if (before.id) {
    if (!wld_find_write(w, before, &found, file, line, "placed an entity before")) return false;
    next = found + 1;
  }
  wld_record *r = wld_record_at(w, slot);
  for (uint32_t at = up; at; at = wld_record_at(w, at - 1)->parent)
    if (at == slot + 1)
      return refuse(w, slot, "world.parent-cycle", file, line, "Move the child out first.",
                    "it would end up inside itself");
  if (next && wld_record_at(w, next - 1)->parent != up)
    return refuse(w, slot, "world.not-a-sibling", file, line,
                  "Pass a child of the new parent, or zero for last.",
                  "the entity it should come before has another parent");
  uint32_t depth = up ? wld_record_at(w, up - 1)->depth : 0;
  if (depth + subtree_height(w, slot + 1) > SPFX_MAX_DEPTH)
    return refuse(w, slot, "world.too-deep", file, line, "Use a flatter tree.",
                  "the tree would be more than 256 levels deep");

  if (next == slot + 1) next = r->next; // Before itself: where it is.
  bool moves = r->parent != up;
  wld_affine world = {0};
  if (moves && keep_world) world = wld_transform_current(w, slot);
  wld_unlink(w, slot);
  wld_link(w, slot, up, next);
  if (!moves) return true;
  for (uint32_t at = slot + 1; (at = wld_walk(w, at, slot + 1, false));) {
    wld_record *child = wld_record_at(w, at - 1);
    child->depth = (uint16_t)(wld_record_at(w, child->parent - 1)->depth + 1);
  }
  update_off(w, slot + 1);
  if (keep_world)
    wld_transform_keep(w, slot, &world);
  else
    wld_transform_reparented(w, slot);
  return true;
}
