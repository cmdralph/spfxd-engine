// Adding a thing: the list of what there is, and then its place, by a click, by Enter, or by dragging it
// straight out of the list.
#include "look/parts.h"

#include <stdio.h>

static ses_new *creatable(look *l, size_t *count) {
  size_t room = ses_creatable(l->ses, NULL, 0);
  ses_new *all = look_keep(l, (room + 1) * sizeof(*all));
  *count = ses_creatable(l->ses, all, room);
  if (*count > room) *count = room;
  return all;
}

static size_t lines(look *l, look_pick **out) {
  size_t count;
  const ses_new *all = creatable(l, &count);
  look_pick *line = look_keep(l, (count + 1) * sizeof(*line));
  for (size_t i = 0; i < count; i++)
    line[i] =
        (look_pick){.label = all[i].label,
                    .icon = look_kind_icon(all[i].kind),
                    .picture = all[i].file.value ? ses_picture(l->ses, all[i].file) : (spfx_texture){0}};
  *out = line;
  return count;
}

static bool has_files(look *l) {
  size_t count;
  const ses_new *all = creatable(l, &count);
  return count && all[count - 1].file.value; // They come last.
}

void look_add_button(look *l) {
  look_icon_button(l, SPFX_UI_ICON_PLUS, "Add something", LOOK_DO_ADD, false);
  bool open = look_list_opens(l, LOOK_LIST_ADD); // Only then is it worth going through all files.
  const look_node *in = look_node_of(l, look_node_id(l->add_to));
  look_carry carry = {0};
  int64_t chosen = look_pick_list(
      l, &(look_pick_desc){.name = "things to add",
                           .open = open,
                           .hidden = l->placing.carried,
                           .lines = lines,
                           .above = in ? look_text(l, "Goes into %s", look_short(l, in->row.name)) : NULL,
                           .below = !open || has_files(l)
                                        ? NULL
                                        : "Put pictures and models into the project's folder, and "
                                          "they are listed here.",
                           .carry = &carry});
  size_t count = 0;
  const ses_new *all = chosen >= 0 || carry.on ? creatable(l, &count) : NULL;
  if (chosen >= 0 && (size_t)chosen < count) {
    spfx_ui_focus(l->ui, (spfx_ui_id){0}); // Enter means the scene now, and not the button.
    look_place_start(l, &all[chosen], false);
  } else if (carry.on && carry.line < count) {
    spfx_vec2 at = spfx_pointer(l->app);
    // It is carried from the moment the pointer has left the list.
    if (!l->placing.carried && look_place_free(l, at)) look_place_start(l, &all[carry.line], true);
    if (carry.held || !l->placing.carried) return;
    if (look_place_free(l, at)) look_place_down(l, &at, false);
    look_place_stop(l);
  } else if (l->placing.carried) {
    look_place_stop(l); // Escape closed the list.
  }
}

void look_place_start(look *l, const ses_new *what, bool carried) {
  l->placing =
      (look_placing){.kind = what->kind, .file = what->file, .parent = l->add_to, .carried = carried};
  snprintf(l->placing.name, sizeof(l->placing.name), "%s", what->name);
  snprintf(l->placing.label, sizeof(l->placing.label), "%s", what->label);
  spfx_ui_invalidate(l->ui, l->screen);
}

void look_place_stop(look *l) {
  if (!l->placing.name[0]) return;
  l->placing = (look_placing){0};
  spfx_ui_invalidate(l->ui, l->screen);
}

void look_place_check(look *l) {
  uint64_t in = look_node_id(l->placing.parent);
  if (l->placing.name[0] && in && !look_node_of(l, in)) l->placing = (look_placing){0};
}

void look_place_down(look *l, const spfx_vec2 *pixel, bool again) {
  look_placing p = l->placing;
  if (!p.name[0]) return;
  if (!again) look_place_stop(l);
  if (!ses_create(l->ses, p.name, p.parent, pixel))
    look_say(l, "%s couldn't be added. The problems say why.", look_short(l, p.label));
  spfx_app_redraw(l->app);
}

void look_cover(look *l) {
  if (l->covering_count < (int)LOOK_COUNT(l->covering))
    l->covering[l->covering_count++] = spfx_ui_last_id(l->ui);
}

bool look_place_free(const look *l, spfx_vec2 pixel) {
  float k = look_pixels_per_point(l);
  spfx_vec2 p = {pixel.x / k, pixel.y / k};
  for (int i = 0; i < l->cover_count; i++) {
    spfx_rect r = spfx_ui_rect_of(l->ui, l->covers[i]);
    if (p.x >= r.x && p.y >= r.y && p.x < r.x + r.w && p.y < r.y + r.h) return false;
  }
  return look_inside_scene(l, pixel);
}
