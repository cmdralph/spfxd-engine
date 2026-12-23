// What buttons, menus and keys do. A build only says what is wanted; it is done once everything is built.
#include "look/parts.h"

#include <stdarg.h>
#include <stdio.h>

#define MOVE_S     0.2f // How long the view takes to get somewhere.
#define ZOOM_STEP  1.25f
#define ZOOM_LEAST 0.05f
#define ZOOM_MOST  64.0f
#define NOTICE_S   4.0

void look_ask(look *l, look_do what, size_t index) {
  if (l->todo) return; // One press does one thing.
  l->todo = what;
  l->todo_index = index;
  l->todo_row = false;
}

void look_ask_row(look *l, look_do what, size_t prop) {
  if (l->todo) return;
  look_ask(l, what, prop);
  l->todo_row = true;
}

// For one tried value, or for a row, which stands for everything that is chosen.
static void keep_or_discard(look *l, bool keep, size_t index) {
  if (!l->todo_row) {
    if (keep)
      ses_tune_keep(l->ses, index);
    else
      ses_tune_discard(l->ses, index);
    return;
  }
  if (index >= l->prop_count) return;
  const spfx_property *p = &l->props[index].p;
  if (keep)
    ses_property_keep(l->ses, p);
  else
    ses_property_discard(l->ses, p);
}

void look_say(look *l, const char *format, ...) {
  char text[sizeof(l->notice.text)];
  va_list args;
  va_start(args, format);
  vsnprintf(text, sizeof(text), format, args);
  va_end(args);
  memcpy(l->notice.text, text, sizeof(text));
  l->notice.until = l->clock + NOTICE_S;
  l->notice.stays = false;
  spfx_ui_invalidate(l->ui, l->screen);
}

static float in_time(const look *l) {
  return l->prefs.reduced_motion ? 0 : MOVE_S;
}

// How much of two stretches is the same.
static float shared(float a, float a_size, float b, float b_size) {
  return fmaxf(fminf(a + a_size, b + b_size) - fmaxf(a, b), 0);
}

// The surroundings are everywhere: whoever chooses them wants to see their light where the view is now.
static bool is_nowhere(look *l) {
  size_t count = ses_selection(l->ses, NULL, 0);
  ses_item *items = look_keep(l, (count + 1) * sizeof(*items));
  ses_selection(l->ses, items, count);
  for (size_t i = 0; i < count; i++) {
    const look_node *n = look_node_of(l, look_node_id(items[i]));
    if (!n || n->row.kind != SES_KIND_ENVIRONMENT) return false;
  }
  return count > 0;
}

// Whether what is chosen can be seen already: half of it, or as much as fills an eighth of the free part. A
// sky or the ground never fits, and moving to its middle would only lose what somebody was looking at. From
// under the sheet a thing comes out altogether, if there is room for it.
static bool seen_well(look *l) {
  spfx_rect r, free = look_free_pixels(l);
  if (!look_chosen_rect(l, &r)) return is_nowhere(l);
  float k = look_pixels_per_point(l), w = fmaxf(r.w * k, 1), h = fmaxf(r.h * k, 1);
  if (l->sheet_shows && w <= free.w && h <= free.h) return false;
  float seen = shared(r.x * k, w, free.x, free.w) * shared(r.y * k, h, free.y, free.h);
  return seen >= w * h / 2 || seen >= free.w * free.h / 8;
}

static void on_the_way(look *l) { // The card finds its place once the thing is where it is going.
  if (ses_busy(l->ses)) l->card.waits = l->clock + (double)in_time(l);
}

void look_show_chosen(look *l) { // Without changing the zoom.
  if (l->play != SES_EDITING || seen_well(l)) return;
  ses_view_frame(l->ses, look_free_pixels(l), false, in_time(l));
  on_the_way(l);
}

// The way may lead into another scene, which opens only when a frame begins.
void look_go(look *l) {
  uint64_t key = l->going;
  if (!key) return;
  l->going = 0;
  size_t count = ses_problems(l->ses, NULL, 0), i = 0;
  ses_problem *all = look_keep(l, (count + 1) * sizeof(*all));
  ses_problems(l->ses, all, count);
  while (i < count && all[i].key != key) i++;
  if (i == count) return; // Solved meanwhile.
  spfx_id before = ses_scene(l->ses);
  if (!ses_go_to_problem(l->ses, i)) {
    look_say(l, "It couldn't be opened. The problems say why.");
  } else if (ses_scene(l->ses).value == before.value) {
    look_show_chosen(l);
  } else {
    look_place_stop(l); // Its place would have been in the other one.
  }
  spfx_ui_invalidate(l->ui, l->screen);
}

static void next_problem(look *l) {
  look_saw_all(l); // Whoever goes through them knows how many there are.
  // On from the last one, or from where it stood if it has been solved since.
  size_t from = l->problem_open ? l->problem_at : 0;
  for (size_t i = 0; i < l->problem_count; i++)
    if (l->problem_open && l->problems[i].key == l->problem_open) from = i + 1;
  size_t first = l->problem_count, after = l->problem_count;
  for (size_t i = 0; i < l->problem_count; i++) {
    if (l->problems[i].severity == SPFX_NOTE) continue;
    if (first == l->problem_count) first = i;
    if (after == l->problem_count && i >= from) after = i;
  }
  size_t to = after < l->problem_count ? after : first;
  if (to == l->problem_count) return;
  l->problem_at = to;
  l->seen_problem = l->problem_open = l->problems[to].key;
  l->strip_reveal = true;
  l->trouble_open = false;
  const look_node *thing = look_node_of(l, look_node_id(l->problems[to].item));
  if (thing) {
    ses_select_item(l->ses, thing->row.item, SES_SELECT_ONLY);
    look_show_chosen(l);
  } else {                   // It is about a file. Opening that is for whoever has read what is wrong.
    ses_select_none(l->ses); // What was chosen has nothing to do with it.
    l->strip_open |= l->way == LOOK_BENCH;
    l->trouble_open = l->way == LOOK_CANVAS;
  }
}

// It asks nothing first, so it says how to take it back: what changed may well be out of sight.
static void revert(look *l) {
  look_rename_stop(l, false);
  look_place_stop(l);
  if (ses_revert(l->ses))
    look_say(l, "%s is as it was saved. Undo brings your changes back.", ses_scene_name(l->ses));
  else
    look_say(l, "The saved version couldn't be read. The problems say why.");
}

static bool floats(const look *l) { // The outline, instead of standing at the side.
  return l->way == LOOK_CANVAS && l->sides.left <= 0;
}

static void play(look *l) {
  if (l->play != SES_EDITING) {
    ses_play_stop(l->ses);
    return;
  }
  look_rename_stop(l, false);
  look_place_stop(l);
  if (!ses_play_start(l->ses)) return;
  l->notice.until = 0;
  spfx_ui_focus(l->ui, (spfx_ui_id){0}); // The game has the keyboard at once.
  // A filter that goes out of sight goes altogether: nothing would say why things are missing.
  if (l->way == LOOK_PAGES || floats(l)) l->filter[0] = 0;
  l->outline_open = l->finding = false;
}

// ---- What is chosen ----

static void choose_everything(look *l) {
  const look_node *all = l->nodes;
  for (uint32_t i = 0; i < all->count; i++)
    ses_select_item(l->ses, l->nodes[all->first + i].row.item, i ? SES_SELECT_ADD : SES_SELECT_ONLY);
}

static bool among(const ses_item *items, size_t count, ses_item item) {
  for (size_t i = 0; i < count; i++)
    if (look_node_id(items[i]) == look_node_id(item)) return true;
  return false;
}

static void switch_things(look *l, bool only_wanted) {
  size_t count = only_wanted ? 1 : ses_selection(l->ses, NULL, 0);
  ses_item *items = look_keep(l, (count + 1) * sizeof(*items));
  if (only_wanted)
    items[0] = l->wanted;
  else
    ses_selection(l->ses, items, count);
  bool on = only_wanted || l->family.off;
  if (!ses_set_active(l->ses, items, count, on) || !on) return;
  const look_node *n = look_node_of(l, look_node_id(items[count - 1])),
                  *above = n ? look_off_above(l, n) : NULL;
  while (above && among(items, count, above->row.item)) above = look_off_above(l, above); // On by now.
  if (above)
    look_say(l, "%s is on, but %s, which it lies in, is still off.", look_short(l, n->row.name),
             look_short(l, above->row.name));
}

static void nudge(look *l, size_t index) {
  static const int way[4][2] = {{-1, 0}, {1, 0}, {0, 1}, {0, -1}};
  ses_view_nudge(l->ses, way[index % 4][0], way[index % 4][1], index >= 4);
}

// ---- Looking ----

static void set_zoom(look *l, float zoom) {
  ses_view_set_zoom(l->ses, fminf(fmaxf(zoom, ZOOM_LEAST), ZOOM_MOST));
}

static void to_list(look *l) {
  if (floats(l))
    l->outline_open = !l->outline_open;
  else
    spfx_ui_focus(l->ui, l->outline);
}

static void find_thing(look *l) {
  if (floats(l)) l->outline_open = true;
  if (l->way == LOOK_PAGES) l->finding = true;
  l->find = true;
}

// It is open once it floats again: whoever lets go of it still wants to see it.
static void pin_outline(look *l) {
  l->outline_pinned = !l->outline_pinned;
  l->outline_open = !l->outline_pinned;
}

static void open_menu(look *l) {
  l->menu_pointed = false;
  spfx_rect r;
  if (!l->chosen_count) {
    spfx_ui_perform(l->ui, l->screen, l->more, SPFX_UI_ACT_MENU, NULL);
    return;
  }
  l->menu = LOOK_MENU_THING;
  l->menu_at = (spfx_vec2){l->scene.w / 2, l->scene.h / 2};
  if (look_chosen_rect(l, &r)) // Below it, however little of it is in view.
    l->menu_at = (spfx_vec2){fminf(fmaxf(r.x - l->scene.x, 0), l->scene.w),
                             fminf(fmaxf(r.y + r.h - l->scene.y, 0), l->scene.h)};
}

static void open_list(look *l, look_list list, ses_item inside) {
  l->list = list;
  l->add_to = inside;
}

// ---- All of it ----

static void reset(look *l, size_t index) {
  if (index >= l->prop_count) return;
  const look_prop *p = &l->props[index];
  const char *why = look_why_no_reset(l, p);
  if (why) {
    look_say(l, "%s", why);
    return;
  }
  size_t size = p->p.info->size * (p->p.info->count > 1 ? p->p.info->count : 1);
  void *before = p->value && !p->mixed ? memcpy(look_keep(l, size), p->value, size) : NULL;
  if (!ses_property_reset(l->ses, &p->p) || l->play == SES_EDITING || !before) return;
  const void *now = ses_property_get(l->ses, &p->p, NULL);
  if (now && ses_property_same(&p->p, before, now)) look_say(l, "%s", LOOK_IS_DEFAULT);
}

static void undo(look *l, bool (*step)(ses_session *ses)) {
  look_rename_stop(l, false);
  step(l->ses);
}

static void paste(look *l, bool there) {
  float k = look_pixels_per_point(l);
  spfx_vec2 pixel = {(l->menu_at.x + l->scene.x) * k, (l->menu_at.y + l->scene.y) * k};
  if (ses_paste(l->ses, there && l->menu_pointed ? &pixel : NULL)) look_show_chosen(l);
}

static void do_it(look *l, look_do what, size_t index) {
  ses_session *ses = l->ses;
  switch (what) {
  case LOOK_DO_NONE:
  case LOOK_DO_COUNT: break;

  case LOOK_DO_PLAY: play(l); break;
  case LOOK_DO_PAUSE: ses_play_pause(ses, l->play == SES_PLAYING); break;
  case LOOK_DO_STEP: ses_play_step(ses); break;
  case LOOK_DO_UNDO: undo(l, ses_undo); break;
  case LOOK_DO_REDO: undo(l, ses_redo); break;
  case LOOK_DO_SAVE:
    if (!ses_save(ses)) look_say(l, "It couldn't be saved. The problems say why.");
    break;
  case LOOK_DO_REVERT: revert(l); break;
  case LOOK_DO_SCENES: open_list(l, LOOK_LIST_SCENES, (ses_item){0}); break;
  case LOOK_DO_OPEN_SCENE:
    if (l->wanted_scene.value == ses_scene(ses).value) { // Then it is the scene itself that is meant.
      ses_select_none(ses);
      break;
    }
    l->opening = true;
    spfx_app_redraw(l->app);
    break;

  case LOOK_DO_RENAME: look_rename(l); break;
  case LOOK_DO_CUT: ses_cut(ses); break;
  case LOOK_DO_COPY: ses_copy(ses); break;
  case LOOK_DO_PASTE: paste(l, index); break;
  case LOOK_DO_DUPLICATE: ses_duplicate_selection(ses); break;
  case LOOK_DO_DELETE: ses_delete_selection(ses); break;
  case LOOK_DO_SWITCH: switch_things(l, index); break;
  case LOOK_DO_UP:
  case LOOK_DO_DOWN:
  case LOOK_DO_INTO:
  case LOOK_DO_OUT: look_reorder(l, what); break;
  case LOOK_DO_NUDGE: nudge(l, index); break;
  case LOOK_DO_ALL: choose_everything(l); break;
  case LOOK_DO_NOTHING: ses_select_none(ses); break;
  case LOOK_DO_CHOOSE:
    ses_select_item(ses, l->wanted, SES_SELECT_ONLY);
    look_show_chosen(l);
    break;

  case LOOK_DO_ADD: open_list(l, LOOK_LIST_ADD, (ses_item){0}); break;
  case LOOK_DO_ADD_INSIDE: open_list(l, LOOK_LIST_ADD, l->chosen); break;
  case LOOK_DO_ADD_PART: open_list(l, LOOK_LIST_PART, (ses_item){0}); break;
  case LOOK_DO_REMOVE_PART:
    if (index < l->section_count) ses_remove_component(ses, l->sections[index].type);
    break;
  case LOOK_DO_OPEN_FILE:
    if (!ses_open_outside(ses, look_script_file(l, index), 0))
      look_say(l, "It couldn't be opened. The problems say why.");
    break;
  case LOOK_DO_RESET: reset(l, index); break;

  case LOOK_DO_FRAME:
    if (is_nowhere(l)) {
      look_say(l, "The surroundings are everywhere.");
      break;
    }
    ses_view_frame(ses, look_close_pixels(l), true, in_time(l));
    on_the_way(l);
    l->card.came_close = true;
    break;
  case LOOK_DO_HOME: ses_view_frame_camera(ses, look_free_pixels(l), in_time(l)); break;
  case LOOK_DO_GRID: l->grid = !l->grid; break;
  case LOOK_DO_SNAP: look_snap_switch(l); break;
  case LOOK_DO_SNAP_SIZE: look_snap_by(l, index ? (float)index / 100 : look_snap_size(l)); break;
  case LOOK_DO_MODE:
    ses_view_set_mode(ses, ses_view_get_mode(ses) == SES_VIEW_2D ? SES_VIEW_3D : SES_VIEW_2D);
    break;
  case LOOK_DO_CLOSER: set_zoom(l, ses_view_zoom(ses) * ZOOM_STEP); break;
  case LOOK_DO_FURTHER: set_zoom(l, ses_view_zoom(ses) / ZOOM_STEP); break;
  case LOOK_DO_FULL_SIZE: set_zoom(l, 1); break;
  case LOOK_DO_LIST: to_list(l); break;
  case LOOK_DO_FIND: find_thing(l); break;
  case LOOK_DO_MENU: open_menu(l); break;
  case LOOK_DO_WAY: look_set_way(l, (look_way)index); break;
  case LOOK_DO_PIN_OUTLINE: pin_outline(l); break;
  case LOOK_DO_PIN_CARD: l->card_pinned = !l->card_pinned; break;

  case LOOK_DO_PROBLEM: next_problem(l); break;
  case LOOK_DO_GO:
    if (index >= l->problem_count) break;
    l->seen_problem = l->going = l->problems[index].key;
    spfx_app_redraw(l->app);
    break;
  case LOOK_DO_FIX: ses_fix_problem(ses, index); break;
  case LOOK_DO_KEEP: keep_or_discard(l, true, index); break;
  case LOOK_DO_DISCARD: keep_or_discard(l, false, index); break;
  case LOOK_DO_RESTORE:
    if (index < l->prop_count) ses_property_restore(ses, &l->props[index].p);
    break;
  case LOOK_DO_KEEP_ALL: ses_tune_keep(ses, SPFX_TUNED_ALL); break;
  case LOOK_DO_DISCARD_ALL: ses_tune_discard(ses, SPFX_TUNED_ALL); break;
  }
}

void look_act(look *l) {
  look_rename_act(l);
  look_part_act(l);
  look_do what = l->todo;
  size_t index = l->todo_index;
  l->todo = LOOK_DO_NONE;
  if (!what) return;
  const char *why = NULL;
  bool for_wanted = what == LOOK_DO_SWITCH && index; // Which needn't be chosen.
  if (for_wanted || look_can(l, what, &why)) {
    if (!l->notice.stays) l->notice.until = 0; // It is about something that is over.
    do_it(l, what, index);
  } else {
    look_say(l, "%s", why); // Only a key asks for what a button doesn't offer.
  }
  spfx_ui_invalidate(l->ui, l->screen);
  spfx_app_redraw(l->app);
}

// ---- Keys ----

// One step back: what is held, what waits for its place, what was said, an open panel, what is chosen. A
// panel that only another arrangement has is still open there, but no step here.
static void escape(look *l) {
  if (ses_view_cancel(l->ses) || look_card_stop(l)) return;
  l->notice.until = 0;
  if (l->renaming.node) {
    look_rename_stop(l, true);
  } else if (l->placing.name[0]) {
    look_place_stop(l);
  } else if (l->trouble_open && l->way == LOOK_CANVAS) {
    l->trouble_open = false;
  } else if ((l->finding && l->way == LOOK_PAGES) || l->filter[0]) {
    l->finding = false;
    l->filter[0] = 0;
  } else if (l->outline_open && floats(l)) {
    l->outline_open = false;
  } else if (l->chosen_count) {
    look_ask(l, LOOK_DO_NOTHING, 0);
  }
}

void look_keys(look *l) {
  bool editing = l->play == SES_EDITING;
  for (int what = 1; what < LOOK_DO_COUNT; what++) {
    const look_action *action = look_action_of((look_do)what);
    // Escape takes one step after the other, and what is reset is the value that has the keyboard.
    if (what == LOOK_DO_NOTHING || what == LOOK_DO_RESET || (!editing && !action->playing)) continue;
    for (size_t i = 0; i < LOOK_COUNT(action->keys); i++) {
      look_key k = action->keys[i];
      bool plain = !(k.mods & SPFX_UI_MOD_PRIMARY) && k.key < SPFX_UI_KEY_LEFT;
      if (!k.key || (plain && !editing)) continue; // The game has the letters.
      if (spfx_ui_shortcut(l->ui, k.mods, k.key)) look_ask(l, (look_do)what, what == LOOK_DO_WAY ? i : 0);
    }
  }
  if (!editing) return;
  static const uint32_t arrows[] = {SPFX_UI_KEY_LEFT, SPFX_UI_KEY_RIGHT, SPFX_UI_KEY_UP, SPFX_UI_KEY_DOWN};
  for (size_t i = 0; l->chosen_count && i < LOOK_COUNT(arrows); i++) {
    if (spfx_ui_shortcut(l->ui, 0, arrows[i])) look_ask(l, LOOK_DO_NUDGE, i);
    if (spfx_ui_shortcut(l->ui, SPFX_UI_MOD_SHIFT, arrows[i])) look_ask(l, LOOK_DO_NUDGE, i + 4);
  }
  if (l->placing.name[0] && spfx_ui_shortcut(l->ui, 0, SPFX_UI_KEY_ENTER)) look_place_down(l, NULL, false);
  if (spfx_ui_shortcut(l->ui, 0, SPFX_UI_KEY_ESCAPE)) escape(l);
}
