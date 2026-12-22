// What buttons and keys do. A build only says what is wanted; it is done once everything is built.
#include "look/parts.h"

void look_ask(look *l, look_do what, size_t index) {
  if (l->todo) return; // One press does one thing.
  l->todo = what;
  l->todo_index = index;
}

bool look_can(const look *l, look_do what) {
  bool editing = l->play == SES_EDITING;
  switch (what) {
  case LOOK_DO_PAUSE:
  case LOOK_DO_STEP: return l->play == SES_PLAYING || l->play == SES_PAUSED;
  case LOOK_DO_UNDO: return ses_undo_label(l->ses) != NULL;
  case LOOK_DO_REDO: return ses_redo_label(l->ses) != NULL;
  case LOOK_DO_SAVE: return ses_unsaved(l->ses);
  case LOOK_DO_DELETE:
  case LOOK_DO_DUPLICATE: return editing && l->chosen_count;
  case LOOK_DO_FRAME:
  case LOOK_DO_GRID:
  case LOOK_DO_MODE:
  case LOOK_DO_FIX:
  case LOOK_DO_RESET: return editing;
  case LOOK_DO_PROBLEM: return l->trouble_count > 0;
  default: return true;
  }
}

// Shows what is selected if it is out of sight, without changing the zoom.
static void show_chosen(look *l) {
  if (l->play != SES_EDITING) return;
  ses_view_frame(l->ses, look_scene_pixels(l), false, l->prefs.reduced_motion ? 0 : 0.2f);
}

static void next_problem(look *l) {
  size_t first = l->problem_count, after = l->problem_count;
  for (size_t i = 0; i < l->problem_count; i++) {
    if (l->problems[i].severity == SPFX_NOTE) continue;
    if (first == l->problem_count) first = i;
    if (after == l->problem_count && l->problem_open && i + 1 > (size_t)l->problem_open) after = i;
  }
  size_t to = after < l->problem_count ? after : first;
  if (to == l->problem_count) return;
  l->problem_open = (int)to + 1;
  l->seen_problem = l->problems[to].key;
  if (ses_go_to_problem(l->ses, to)) show_chosen(l);
}

void look_act(look *l) {
  look_do what = l->todo;
  size_t index = l->todo_index;
  l->todo = LOOK_DO_NONE;
  if (!what || !look_can(l, what)) return;
  ses_session *ses = l->ses;
  switch (what) {
  case LOOK_DO_NONE: return;
  case LOOK_DO_PLAY:
    if (l->play != SES_EDITING) {
      ses_play_stop(ses);
    } else if (ses_play_start(ses)) {
      spfx_ui_focus(l->ui, (spfx_ui_id){0}); // The game has the keyboard at once.
      l->outline_open = l->adding = false;
    }
    break;
  case LOOK_DO_PAUSE: ses_play_pause(ses, l->play == SES_PLAYING); break;
  case LOOK_DO_STEP: ses_play_step(ses); break;
  case LOOK_DO_UNDO: ses_undo(ses); break;
  case LOOK_DO_REDO: ses_redo(ses); break;
  case LOOK_DO_SAVE: ses_save(ses); break;
  case LOOK_DO_DELETE: ses_delete_selection(ses); break;
  case LOOK_DO_DUPLICATE: ses_duplicate_selection(ses); break;
  case LOOK_DO_FRAME:
    ses_view_frame(ses, look_scene_pixels(l), true, l->prefs.reduced_motion ? 0 : 0.2f);
    break;
  case LOOK_DO_GRID: l->grid = !l->grid; break;
  case LOOK_DO_MODE:
    ses_view_set_mode(ses, ses_view_get_mode(ses) == SES_VIEW_2D ? SES_VIEW_3D : SES_VIEW_2D);
    break;
  case LOOK_DO_PROBLEM: next_problem(l); break;
  case LOOK_DO_GO:
    if (index < l->problem_count) l->seen_problem = l->problems[index].key;
    if (ses_go_to_problem(ses, index)) show_chosen(l);
    break;
  case LOOK_DO_FIX:
    ses_fix_problem(ses, index);
    l->problem_open = 0;
    break;
  case LOOK_DO_KEEP: ses_tune_keep(ses, index); break;
  case LOOK_DO_DISCARD: ses_tune_discard(ses, index); break;
  case LOOK_DO_KEEP_ALL: ses_tune_keep(ses, SPFX_TUNED_ALL); break;
  case LOOK_DO_DISCARD_ALL: ses_tune_discard(ses, SPFX_TUNED_ALL); break;
  case LOOK_DO_RESET:
    if (index < l->prop_count) ses_property_reset(ses, &l->props[index].p);
    break;
  case LOOK_DO_CHOOSE:
    ses_select_item(ses, l->wanted, SES_SELECT_ONLY);
    show_chosen(l);
    break;
  }
  spfx_ui_invalidate(l->ui, l->screen);
  spfx_app_redraw(l->app);
}

// ---- Keys ----

void look_keys(look *l) {
  enum { CMD = SPFX_UI_MOD_PRIMARY, SHIFT = SPFX_UI_MOD_SHIFT };
  static const struct {
    uint8_t mods;
    uint32_t key;
    look_do what;
    bool editing; // Only then: a running game has the plain keys.
  } keys[] = {
      {CMD, 'r', LOOK_DO_PLAY, false},
      {0, SPFX_UI_KEY_F6, LOOK_DO_PAUSE, false},
      {0, SPFX_UI_KEY_F7, LOOK_DO_STEP, false},
      {0, SPFX_UI_KEY_F8, LOOK_DO_PROBLEM, false},
      {CMD, 's', LOOK_DO_SAVE, false},
      {CMD, 'z', LOOK_DO_UNDO, true},
      {CMD | SHIFT, 'z', LOOK_DO_REDO, true},
      {CMD, 'd', LOOK_DO_DUPLICATE, true},
      {0, SPFX_UI_KEY_BACKSPACE, LOOK_DO_DELETE, true},
      {0, SPFX_UI_KEY_DELETE, LOOK_DO_DELETE, true},
      {0, 'f', LOOK_DO_FRAME, true},
      {0, 'g', LOOK_DO_GRID, true},
  };
  bool editing = l->play == SES_EDITING;
  for (size_t i = 0; i < LOOK_COUNT(keys); i++)
    if ((editing || !keys[i].editing) && spfx_ui_shortcut(l->ui, keys[i].mods, keys[i].key))
      look_ask(l, keys[i].what, 0);
  for (int way = 0; way < LOOK_WAYS; way++)
    if (spfx_ui_shortcut(l->ui, CMD, (uint32_t)('1' + way))) look_set_way(l, (look_way)way);
  if (!editing) return;
  static const struct {
    uint32_t key;
    int x, y;
  } arrows[] = {{SPFX_UI_KEY_LEFT, -1, 0},
                {SPFX_UI_KEY_RIGHT, 1, 0},
                {SPFX_UI_KEY_UP, 0, 1},
                {SPFX_UI_KEY_DOWN, 0, -1}};
  for (size_t i = 0; l->chosen_count && i < LOOK_COUNT(arrows); i++) {
    if (spfx_ui_shortcut(l->ui, 0, arrows[i].key)) ses_view_nudge(l->ses, arrows[i].x, arrows[i].y, false);
    if (spfx_ui_shortcut(l->ui, SHIFT, arrows[i].key)) ses_view_nudge(l->ses, arrows[i].x, arrows[i].y, true);
  }
  if (spfx_ui_shortcut(l->ui, 0, SPFX_UI_KEY_ESCAPE)) {
    if (ses_view_cancel(l->ses)) return;
    if (l->outline_open)
      l->outline_open = false;
    else
      ses_select_none(l->ses);
  }
}
