// The name of the scene, with the list of all of them, what isn't saved, and saving.
#include "look/parts.h"

static spfx_asset_info *scenes(look *l, size_t *count) {
  size_t room = ses_files(l->ses, NULL, 0);
  spfx_asset_info *all = look_grow(NULL, room + 1, sizeof(*all));
  size_t got = ses_files(l->ses, all, room), kept = 0;
  if (got > room) got = room;
  for (size_t i = 0; i < got; i++)
    if (!all[i].missing && !strcmp(all[i].type, "scene")) all[kept++] = all[i];
  spfx_asset_info *out = look_keep(l, (kept + 1) * sizeof(*out));
  if (kept) memcpy(out, all, kept * sizeof(*out));
  free(all);
  *count = kept;
  return out;
}

// "levels/dusk.scene.toml" is "dusk", as in the window's title.
static const char *stem(look *l, const char *path) {
  const char *slash = strrchr(path, '/'), *name = slash ? slash + 1 : path, *dot = strchr(name, '.');
  return look_text(l, "%.*s", (int)(dot ? (size_t)(dot - name) : strlen(name)), name);
}

static size_t lines(look *l, look_pick **out) {
  size_t count;
  const spfx_asset_info *all = scenes(l, &count);
  look_pick *line = look_keep(l, (count + 1) * sizeof(*line));
  for (size_t i = 0; i < count; i++)
    line[i] = (look_pick){.label = stem(l, all[i].path),
                          .icon = SPFX_UI_ICON_SCENE,
                          .checked = all[i].id.value == ses_scene(l->ses).value};
  for (size_t i = 0; i < count; i++) {
    bool twice = false;
    for (size_t k = 0; k < count; k++) twice |= k != i && !strcmp(line[k].label, line[i].label);
    const char *slash = strrchr(all[i].path, '/');
    const char *folder =
        twice && slash ? look_text(l, "%.*s", (int)(slash - all[i].path), all[i].path) : NULL;
    bool unsaved = ses_file_unsaved(l->ses, all[i].id);
    line[i].note = folder && unsaved ? look_text(l, "%s, not saved", folder) : unsaved ? "not saved" : folder;
  }
  *out = line;
  return count;
}

void look_scene_name(look *l, float most) {
  const char *name = ses_scene_name(l->ses);
  // While playing it is still the scene's name, and no less true than before. It only opens nothing.
  if (!look_can(l, LOOK_DO_SCENES, NULL)) {
    spfx_ui_label(l->ui, name[0] ? name : "No scene",
                  &(spfx_ui_box){.id = "scenes",
                                 .tip = look_tip(l, LOOK_DO_SCENES, name),
                                 .pad_x = LOOK_TOKEN(SPACE_S),
                                 .width = {.kind = SPFX_UI_SIZE_FIT, .max = most}});
    return;
  }
  if (spfx_ui_button(l->ui, name[0] ? name : "No scene",
                     &(spfx_ui_box){.id = "scenes",
                                    .label = look_text(l, "The scene %s", name),
                                    .tip = look_tip(l, LOOK_DO_SCENES, "The scenes, and saving"),
                                    .style = SPFX_UI_STYLE_QUIET,
                                    .width = {.kind = SPFX_UI_SIZE_FIT, .max = most}}))
    look_ask(l, LOOK_DO_SCENES, 0);
  look_scene_list(l);
}

void look_scene_list(look *l) {
  bool open = look_list_opens(l, LOOK_LIST_SCENES);
  int64_t chosen = look_pick_list(l, &(look_pick_desc){.name = "all scenes",
                                                       .open = open,
                                                       .lines = lines,
                                                       .empty = "This project has no scene yet.",
                                                       .last = {LOOK_DO_SAVE, LOOK_DO_REVERT}});
  size_t count;
  const spfx_asset_info *all = chosen < 0 ? NULL : scenes(l, &count);
  if (!all || (size_t)chosen >= count) return;
  l->wanted_scene = all[chosen].id;
  look_ask(l, LOOK_DO_OPEN_SCENE, 0);
}

void look_unsaved_dot(look *l) {
  if (!ses_unsaved(l->ses)) return;
  spfx_ui_leaf(l->ui, &(spfx_ui_box){.id = "unsaved",
                                     .label = "Changed and not saved yet",
                                     .tip = look_tip(l, LOOK_DO_SAVE, "Changed and not saved yet. Save"),
                                     .icon = SPFX_UI_ICON_DOT,
                                     .style = SPFX_UI_STYLE_MUTED,
                                     .flags = SPFX_UI_CLICKABLE,
                                     .cursor = SPFX_UI_CURSOR_HAND,
                                     .width = SPFX_UI_PT(14),
                                     .height = SPFX_UI_PT(18)});
  if (spfx_ui_get_signal(l->ui, spfx_ui_last_id(l->ui)).activated) look_ask(l, LOOK_DO_SAVE, 0);
}
