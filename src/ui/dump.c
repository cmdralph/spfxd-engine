// The tree as tests, tools and screen readers see it: roles, names, the text dump and finding by path.
#include "ui/internal.h"

#include <stdio.h>

spfx_ui_role ui_role_of(const ui_node *node) {
  static const uint8_t usual[UI_W_COUNT] = {
      [UI_W_BUTTON] = SPFX_UI_ROLE_BUTTON,      [UI_W_CHECKBOX] = SPFX_UI_ROLE_CHECKBOX,
      [UI_W_PROGRESS] = SPFX_UI_ROLE_PROGRESS,  [UI_W_IMAGE] = SPFX_UI_ROLE_IMAGE,
      [UI_W_SEPARATOR] = SPFX_UI_ROLE_HIDDEN,   [UI_W_SPACER] = SPFX_UI_ROLE_HIDDEN,
      [UI_W_FIELD] = SPFX_UI_ROLE_TEXT_FIELD,   [UI_W_NUMBER] = SPFX_UI_ROLE_NUMBER,
      [UI_W_SLIDER] = SPFX_UI_ROLE_SLIDER,      [UI_W_LIST] = SPFX_UI_ROLE_LIST,
      [UI_W_ROW] = SPFX_UI_ROLE_LIST_ITEM,      [UI_W_TREE] = SPFX_UI_ROLE_TREE,
      [UI_W_TREE_ROW] = SPFX_UI_ROLE_TREE_ITEM, [UI_W_COMBO] = SPFX_UI_ROLE_COMBO,
      [UI_W_TABS] = SPFX_UI_ROLE_TAB_LIST,      [UI_W_TAB] = SPFX_UI_ROLE_TAB,
      [UI_W_SPLITTER] = SPFX_UI_ROLE_SPLITTER,  [UI_W_MENU] = SPFX_UI_ROLE_MENU,
      [UI_W_MENU_BAR] = SPFX_UI_ROLE_MENU,      [UI_W_MENU_ITEM] = SPFX_UI_ROLE_MENU_ITEM,
      [UI_W_TOOLTIP] = SPFX_UI_ROLE_TOOLTIP,
  };
  const spfx_ui_box *box = &node->decl.box;
  if (box->role != SPFX_UI_ROLE_AUTO && box->role <= SPFX_UI_ROLE_SPLITTER) return (spfx_ui_role)box->role;
  if (usual[node->decl.widget]) return (spfx_ui_role)usual[node->decl.widget];
  if (box->flags & SPFX_UI_MODAL) return SPFX_UI_ROLE_DIALOG;
  if (box->flags & SPFX_UI_CLICKABLE) return SPFX_UI_ROLE_BUTTON;
  if (box->text && !node->first_child)
    return box->style == SPFX_UI_STYLE_HEADING ? SPFX_UI_ROLE_HEADING : SPFX_UI_ROLE_LABEL;
  return box->image.id && !node->first_child ? SPFX_UI_ROLE_IMAGE : SPFX_UI_ROLE_GROUP;
}

const char *ui_name_of(const ui_node *node) {
  const spfx_ui_box *box = &node->decl.box;
  if (box->label) return box->label;
  return box->text ? box->text : "";
}

// ---- Dump ----

typedef struct writer {
  spfx_ui_write_fn write;
  void *user;
} writer;

static void put(const writer *w, const char *text) {
  w->write(w->user, text, strlen(text));
}

static void put_quoted(const writer *w, const char *text) {
  spfx_str str = bas_str(text);
  size_t at = 0, plain = 0; // Start of what hasn't been written yet.
  put(w, "\"");
  while (at < str.len) {
    size_t from = at;
    uint32_t c = bas_utf8_next(str, &at);
    bool broken = c == 0xFFFD && at - from < 3;
    if (c >= 0x20 && c != 0x7f && c != '"' && c != '\\' && !broken) continue;
    if (from > plain) w->write(w->user, str.ptr + plain, from - plain);
    plain = at;
    char escape[8];
    if (c == '"' || c == '\\')
      snprintf(escape, sizeof(escape), "\\%c", (char)c);
    else if (c == '\n')
      snprintf(escape, sizeof(escape), "\\n");
    else
      snprintf(escape, sizeof(escape), "\\x%02X", (unsigned)(unsigned char)str.ptr[from]);
    put(w, escape);
  }
  if (at > plain) w->write(w->user, str.ptr + plain, at - plain);
  put(w, "\"");
}

static void put_flags(const writer *w, const ui_surface *s, const ui_node *n) {
  const struct {
    const char *name;
    bool on;
  } flags[] = {
      {" disabled", n->disabled},
      {" focused", s->focus == n->id},
      {" editing", s->editing == n->id},
      {" selected", n->decl.state & UI_IS_SELECTED},
      {" checked", n->decl.state & UI_IS_CHECKED},
      {" mixed", n->decl.box.flags & SPFX_UI_MIXED},
      {" expanded", n->decl.state & UI_IS_EXPANDED},
      {" collapsed", n->decl.state & UI_IS_COLLAPSED},
  };
  for (int i = 0; i < BAS_COUNT(flags); i++)
    if (flags[i].on) put(w, flags[i].name);
}

static long whole(float v) {
  return lroundf(v);
}

static void put_node(const writer *w, const ui_surface *s, const ui_node *n, int depth) {
  static const char *const roles[] = {"group",    "hidden", "group",    "label",     "heading", "button",
                                      "checkbox", "slider", "number",   "textfield", "combo",   "list",
                                      "listitem", "tree",   "treeitem", "tablist",   "tab",     "menu",
                                      "menuitem", "dialog", "tooltip",  "progress",  "image",   "splitter"};
  _Static_assert(sizeof(roles) / sizeof(roles[0]) == SPFX_UI_ROLE_SPLITTER + 1, "one name per role");
  char part[128];
  for (int i = 0; i < depth; i++) put(w, "  ");
  put(w, roles[ui_role_of(n)]);
  const char *name = ui_name_of(n);
  if (!name[0] && n->decl.box.id) name = n->decl.box.id;
  if (name[0]) {
    put(w, " ");
    put_quoted(w, name);
  }
  if (n->decl.value) {
    put(w, " value=");
    put_quoted(w, n->decl.value);
  }
  if (n->decl.level > 0) {
    snprintf(part, sizeof(part), " level=%d", (int)n->decl.level);
    put(w, part);
  }
  if (n->decl.set_size > 0) {
    snprintf(part, sizeof(part), " pos=%d/%d", (int)n->decl.position, (int)n->decl.set_size);
    put(w, part);
  }
  put_flags(w, s, n);
  snprintf(part, sizeof(part), " [%ld %ld %ld %ld]\n", whole(n->rect.x), whole(n->rect.y), whole(n->rect.w),
           whole(n->rect.h));
  put(w, part);
}

void spfx_ui_dump(const spfx_ui *ui, spfx_ui_surface surface, spfx_ui_write_fn write, void *user) {
  uint32_t index;
  if (!bas_slots_find(&ui->surface_slots, surface.id, &index)) return;
  const ui_surface *s = ui->surfaces[index];
  writer w = {write, user};
  char line[96];
  snprintf(line, sizeof(line), "surface %ldx%ld scale=%g\n", whole(s->size.x), whole(s->size.y),
           (double)s->scale);
  put(&w, line);
  uint32_t ends[UI_MAX_DEPTH + 2]; // Where each open box's descendants end.
  int depth = 0;
  for (uint32_t i = 1; i < (uint32_t)s->order.count; i++) {
    const ui_node *n = ui_at(s, s->order.items[i]);
    while (depth && i >= ends[depth - 1]) depth--;
    if (n->index == s->overlay) continue;
    if (ui_role_of(n) == SPFX_UI_ROLE_HIDDEN) { // With all that is in it, as for a screen reader.
      i = n->end - 1;
      continue;
    }
    put_node(&w, s, n, depth + 1);
    ends[depth++] = n->end;
  }
}

// ---- Find ----

// Compares a part of a path, in which a backslash makes the next character ordinary, with a name.
static bool part_is(const char *part, size_t length, const char *name) {
  if (!name) return false;
  for (size_t i = 0; i < length; i++) {
    if (part[i] == '\\' && i + 1 < length) i++;
    if (*name++ != part[i]) return false;
  }
  return !*name;
}

static const ui_node *find_part(const ui_surface *s, const ui_node *in, const char *part, size_t length,
                                uint32_t skip) {
  for (int kind = 0; kind < 3; kind++) { // By id, else by label, else by text.
    uint32_t left = skip;
    bool any = false;
    for (uint32_t i = in->order + 1; i < in->end; i++) {
      const ui_node *n = ui_at(s, s->order.items[i]);
      const spfx_ui_box *b = &n->decl.box;
      if (!part_is(part, length, kind == 0 ? b->id : kind == 1 ? b->label : b->text)) continue;
      if (!left--) return n;
      any = true;
    }
    if (any) return NULL;
  }
  return NULL;
}

spfx_ui_id spfx_ui_find(const spfx_ui *ui, spfx_ui_surface surface, const char *path) {
  uint32_t index;
  if (!path || !bas_slots_find(&ui->surface_slots, surface.id, &index)) return (spfx_ui_id){0};
  const ui_surface *s = ui->surfaces[index];
  if (!s->order.count) return (spfx_ui_id){0};
  const ui_node *at = ui_at(s, s->root);
  while (at) {
    size_t end = 0, hash = SIZE_MAX;
    for (; path[end] && path[end] != '/'; end++) {
      if (path[end] == '\\' && path[end + 1])
        end++;
      else if (path[end] == '#')
        hash = end;
    }
    size_t length = end;
    uint32_t skip = 0;
    if (hash != SIZE_MAX && hash + 1 < end) {
      size_t i = hash + 1;
      for (; i < end && path[i] >= '0' && path[i] <= '9'; i++)
        skip = BAS_MIN(skip * 10 + (uint32_t)(path[i] - '0'), UI_MAX_BOXES);
      if (i == end)
        length = hash;
      else
        skip = 0;
    }
    at = find_part(s, at, path, length, skip);
    if (!path[end]) break;
    path += end + 1;
  }
  return (spfx_ui_id){at ? at->id : 0};
}
