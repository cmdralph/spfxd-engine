// The one list of what a person can do on this screen: its words, its keys, and why not when it can't be
// done. Menus, keys, tooltips and a test that tries all of it are made from it (docs/design/actions.md).
#include "look/parts.h"

enum { CMD = SPFX_UI_MOD_PRIMARY, SHIFT = SPFX_UI_MOD_SHIFT, ALT = SPFX_UI_MOD_ALT };

#ifdef __APPLE__
#define REDO_KEYS {CMD | SHIFT, 'z'}
#define MENU_KEYS                                                                                            \
  {SPFX_UI_MOD_CTRL, SPFX_UI_KEY_ENTER}, {SHIFT, SPFX_UI_KEY_F10}, {                                         \
    0, SPFX_UI_KEY_MENU                                                                                      \
  }
#else
#define REDO_KEYS {CMD, 'y'}, {CMD | SHIFT, 'z'}
#define MENU_KEYS                                                                                            \
  {0, SPFX_UI_KEY_MENU}, {                                                                                   \
    SHIFT, SPFX_UI_KEY_F10                                                                                   \
  }
#endif

// In the order of the document.
static const look_action actions[LOOK_DO_COUNT] = {
    [LOOK_DO_NONE] = {"", "", {{0}}, true},

    [LOOK_DO_PLAY] = {"play", "Play", {{CMD, 'r'}}, true},
    [LOOK_DO_PAUSE] = {"pause", "Pause", {{0, SPFX_UI_KEY_F6}}, true},
    [LOOK_DO_STEP] = {"step", "One step", {{0, SPFX_UI_KEY_F7}}, true},
    [LOOK_DO_UNDO] = {"undo", "Undo", {{CMD, 'z'}}, false},
    [LOOK_DO_REDO] = {"redo", "Redo", {REDO_KEYS}, false},
    [LOOK_DO_SAVE] = {"save", "Save", {{CMD, 's'}}, true},
    [LOOK_DO_REVERT] = {"revert", "Go back to the saved version", {{0}}, false},
    [LOOK_DO_SCENES] = {"scenes", "Another scene…", {{CMD, 'o'}}, false},
    [LOOK_DO_OPEN_SCENE] = {"open-scene", "Open the scene", {{0}}, false},

    [LOOK_DO_RENAME] = {"rename", "Rename", {{0, SPFX_UI_KEY_F2}}, false},
    [LOOK_DO_CUT] = {"cut", "Cut", {{CMD, 'x'}}, false},
    [LOOK_DO_COPY] = {"copy", "Copy", {{CMD, 'c'}}, false},
    [LOOK_DO_PASTE] = {"paste", "Paste", {{CMD, 'v'}}, false},
    [LOOK_DO_DUPLICATE] = {"duplicate", "Duplicate", {{CMD, 'd'}}, false},
    [LOOK_DO_DELETE] = {"delete", "Delete", {{0, SPFX_UI_KEY_BACKSPACE}, {0, SPFX_UI_KEY_DELETE}}, false},
    [LOOK_DO_SWITCH] = {"switch", "Switch off", {{0, 'h'}}, false},
    [LOOK_DO_UP] = {"up", "Move up", {{ALT, SPFX_UI_KEY_UP}}, false},
    [LOOK_DO_DOWN] = {"down", "Move down", {{ALT, SPFX_UI_KEY_DOWN}}, false},
    [LOOK_DO_INTO] = {"into", "Put into the one above", {{ALT, SPFX_UI_KEY_RIGHT}}, false},
    [LOOK_DO_OUT] = {"out", "Take out", {{ALT, SPFX_UI_KEY_LEFT}}, false},
    [LOOK_DO_NUDGE] = {"nudge", "Move it a little", {{0}}, false}, // look_keys has all eight.
    [LOOK_DO_ALL] = {"all", "Choose everything", {{CMD, 'a'}}, false},
    [LOOK_DO_NOTHING] = {"none", "Choose nothing", {{0, SPFX_UI_KEY_ESCAPE}}, false},
    [LOOK_DO_CHOOSE] = {"choose", "Choose it", {{0}}, true},

    [LOOK_DO_ADD] = {"add", "Add something…", {{0, 'a'}}, false},
    [LOOK_DO_ADD_INSIDE] = {"add-inside", "Add inside it…", {{SHIFT, 'a'}}, false},
    [LOOK_DO_ADD_PART] = {"add-part", "Add a component…", {{0, 'c'}}, false},
    [LOOK_DO_REMOVE_PART] = {"remove-part", "Remove the component", {{0}}, false},
    [LOOK_DO_OPEN_FILE] = {"open-file", "Open the script", {{0, 'e'}}, true},
    [LOOK_DO_RESET] = {"reset", "Reset", {{CMD, 'u'}}, true}, // look_value_ways asks for the key.

    [LOOK_DO_FRAME] = {"frame", "Show everything", {{0, 'f'}}, false},
    [LOOK_DO_HOME] = {"home", "Show what the game sees", {{SHIFT, 'f'}}, false},
    [LOOK_DO_GRID] = {"grid", "Grid", {{0, 'g'}}, false},
    [LOOK_DO_SNAP] = {"snap", "Snap to steps", {{SHIFT, 'g'}}, false},
    [LOOK_DO_SNAP_SIZE] = {"snap-size", "Size of a step", {{0}}, false},
    [LOOK_DO_MODE] = {"mode", "3D view", {{0, 'd'}}, false},
    [LOOK_DO_CLOSER] = {"closer", "Closer", {{CMD, '+'}, {CMD, '='}, {CMD | SHIFT, '='}}, false},
    [LOOK_DO_FURTHER] = {"further", "Further away", {{CMD, '-'}}, false},
    [LOOK_DO_FULL_SIZE] = {"full-size", "Full size", {{CMD, '0'}}, false},
    [LOOK_DO_LIST] = {"outline", "The list of things", {{0, 'o'}}, false},
    [LOOK_DO_FIND] = {"find", "Find a thing", {{CMD, 'f'}}, false},
    [LOOK_DO_MENU] = {"menu", "Everything you can do", {MENU_KEYS}, false},
    [LOOK_DO_WAY] = {"way", "Arrangement", {{CMD, '1'}, {CMD, '2'}, {CMD, '3'}}, true},
    [LOOK_DO_PIN_OUTLINE] = {"pin-outline", "Keep the outline at the side", {{0}}, true},
    [LOOK_DO_PIN_CARD] = {"pin-card", "Keep the card at the side", {{0}}, true},

    [LOOK_DO_PROBLEM] = {"problem", "Next problem", {{0, SPFX_UI_KEY_F8}}, true},
    [LOOK_DO_GO] = {"go", "Show it", {{0}}, true},
    [LOOK_DO_FIX] = {"fix", "Fix it", {{0}}, false},
    [LOOK_DO_KEEP] = {"keep", "Keep", {{0}}, true},
    [LOOK_DO_DISCARD] = {"discard", "Discard", {{0}}, true},
    [LOOK_DO_RESTORE] = {"restore", "Go back to the saved value", {{0}}, true},
    [LOOK_DO_KEEP_ALL] = {"keep-all", "Keep all", {{0}}, true},
    [LOOK_DO_DISCARD_ALL] = {"discard-all", "Discard all", {{0}}, true},
};

const look_action *look_action_of(look_do what) {
  return &actions[(unsigned)what < LOOK_DO_COUNT ? what : LOOK_DO_NONE];
}

// ---- Words ----

#define SHORT 24 // Letters of a name in a menu's line.

const char *look_short(look *l, const char *name) {
  size_t at = 0, end = 0;
  for (int letters = 0; name[at]; letters++) {
    if (letters == SHORT - 1) end = at;
    if (letters == SHORT) return look_text(l, "%.*s…", (int)end, name);
    do at++;
    while (((unsigned char)name[at] & 0xC0) == 0x80);
  }
  return name;
}

const char *look_file_name(look *l, spfx_id file) {
  spfx_asset_info info;
  if (!file.value || !ses_file(l->ses, file, &info) || !info.path) return "";
  const char *slash = strrchr(info.path, '/');
  return look_text(l, "%s", slash ? slash + 1 : info.path);
}

spfx_id look_script_file(const look *l, size_t section) {
  if (section < l->section_count && l->sections[section].script)
    return ses_component_file(l->ses, l->sections[section].type);
  for (size_t i = 0; i < l->section_count; i++)
    if (l->sections[i].script) return ses_component_file(l->ses, l->sections[i].type);
  return (spfx_id){0};
}

static const char *chosen_name(look *l) {
  return l->chosen_count == 1 ? look_short(l, l->title) : NULL;
}

// The name of what the chosen things would go into, or come out of.
static const char *order_name(look *l, look_do what) {
  const look_node *lies_in = &l->nodes[l->family.parent];
  if (!l->family.count || l->family.apart) return NULL;
  if (what == LOOK_DO_OUT) return l->family.parent ? look_short(l, lies_in->row.name) : NULL;
  if (!l->family.first) return NULL;
  return look_short(l, l->nodes[lies_in->first + l->family.first - 1].row.name);
}

static const char *with_name(look *l, const char *format, const char *name, const char *otherwise) {
  const char *hole = strstr(format, "{}");
  if (!name || !hole) return otherwise;
  const char *rest = hole + 2, *more = "…";
  size_t dots = strlen(more), letters = strlen(name);
  // A name that is cut ends with it already.
  if (!strcmp(rest, more) && letters >= dots && !strcmp(name + letters - dots, more)) rest += dots;
  return look_text(l, "%.*s%s%s", (int)(hole - format), format, name, rest);
}

const char *look_words(look *l, look_do what) {
  const char *words = look_action_of(what)->words, *label;
  switch (what) {
  case LOOK_DO_PLAY: return l->play == SES_EDITING ? words : "Stop";
  case LOOK_DO_PAUSE: return l->play == SES_PAUSED ? "Go on" : words;
  case LOOK_DO_UNDO:
    label = ses_undo_label(l->ses);
    return label ? look_text(l, "Undo: %s", look_short(l, label)) : words;
  case LOOK_DO_REDO:
    label = ses_redo_label(l->ses);
    return label ? look_text(l, "Redo: %s", look_short(l, label)) : words;
  case LOOK_DO_SWITCH: return l->family.count && l->family.off ? "Switch on" : words;
  case LOOK_DO_INTO: return with_name(l, "Put into {}", order_name(l, what), words);
  case LOOK_DO_OUT: return with_name(l, "Take out of {}", order_name(l, what), words);
  case LOOK_DO_ADD_INSIDE: return with_name(l, "Add inside {}…", chosen_name(l), words);
  case LOOK_DO_OPEN_FILE: {
    spfx_id file = look_script_file(l, SIZE_MAX);
    return file.value ? look_text(l, "Open %s", look_short(l, look_file_name(l, file))) : words;
  }
  case LOOK_DO_FRAME:
    if (l->chosen_count > 1) return "Bring them into view";
    return with_name(l, "Bring {} into view", chosen_name(l), words);
  default: return words;
  }
}

const char *look_chord(look *l, look_do what) {
  look_key key = look_action_of(what)->keys[0];
  if (!key.key) return NULL;
  char text[32];
  spfx_ui_chord_text(l->ui, key.mods, key.key, text, sizeof(text));
  return look_text(l, "%s", text);
}

const char *look_tip(look *l, look_do what, const char *name) {
  const char *why = NULL, *keys = look_chord(l, what);
  if (!look_can(l, what, &why) && why) return why;
  return keys ? look_text(l, "%s  %s", name, keys) : name;
}

// ---- Whether it can be done ----

#define CHOOSE_FIRST "Choose something first."

static const char *why_no_pin(const look *l, look_do what) {
  if (l->way != LOOK_CANVAS) return "Nothing floats here. The panels are at the side already.";
  if (l->sides.sheet) return "There is no room for it in a window this narrow.";
  // What already waits for room can still be let go of.
  if (what == LOOK_DO_PIN_OUTLINE && l->sides.no_room && !l->outline_pinned)
    return "There is no room for it beside the card. Make the window wider.";
  return NULL;
}

static const char *why_not(const look *l, look_do what) {
  const size_t chosen = l->chosen_count, things = l->node_count ? l->node_count - 1 : 0;
  switch (what) {
  case LOOK_DO_PAUSE:
  case LOOK_DO_STEP: return l->play == SES_PLAYING || l->play == SES_PAUSED ? NULL : "Nothing is playing.";
  case LOOK_DO_UNDO: return ses_can_undo(l->ses) ? NULL : "There is nothing to take back.";
  case LOOK_DO_REDO: return ses_redo_label(l->ses) ? NULL : "There is nothing to do again.";
  case LOOK_DO_SAVE: return ses_unsaved(l->ses) ? NULL : "Everything is saved.";
  case LOOK_DO_REVERT:
    if (ses_can_revert(l->ses)) return NULL;
    return ses_file_unsaved(l->ses, ses_scene(l->ses))
               ? "It was never saved, so there is nothing to go back to."
               : "This scene is as it was saved.";
  case LOOK_DO_RENAME: return !chosen ? CHOOSE_FIRST : chosen > 1 ? "Rename them one by one." : NULL;
  case LOOK_DO_PASTE: return ses_can_paste(l->ses) ? NULL : "Nothing was copied yet.";
  case LOOK_DO_ADD_INSIDE:
    return !chosen ? CHOOSE_FIRST : chosen > 1 ? "Choose only one thing to add to." : NULL;
  case LOOK_DO_ADD_PART:
    if (!chosen) return CHOOSE_FIRST;
    return ses_addable(l->ses, NULL, 0) ? NULL : "It has every component there is.";
  case LOOK_DO_OPEN_FILE:
    return !chosen ? CHOOSE_FIRST : look_script_file(l, SIZE_MAX).value ? NULL : "It has no script.";
  case LOOK_DO_CUT:
  case LOOK_DO_COPY:
  case LOOK_DO_DUPLICATE:
  case LOOK_DO_DELETE:
  case LOOK_DO_SWITCH: return chosen ? NULL : CHOOSE_FIRST;
  case LOOK_DO_NUDGE:
    if (look_nowhere(l)) return "The surroundings are everywhere.";
    return chosen ? NULL : CHOOSE_FIRST;
  case LOOK_DO_UP:
  case LOOK_DO_DOWN:
  case LOOK_DO_INTO:
  case LOOK_DO_OUT: {
    ses_item parent, after;
    const char *why = NULL;
    return look_order(l, what, &parent, &after, &why) ? NULL : why;
  }
  case LOOK_DO_FRAME:
    if (look_nowhere(l)) return "The surroundings are everywhere.";
    return things ? NULL : "The scene is empty.";
  case LOOK_DO_ALL: return things ? NULL : "The scene is empty.";
  case LOOK_DO_NOTHING: return chosen ? NULL : "Nothing is chosen.";
  case LOOK_DO_PIN_OUTLINE:
  case LOOK_DO_PIN_CARD: return why_no_pin(l, what);
  case LOOK_DO_PROBLEM: return l->trouble_count ? NULL : "There are no problems.";
  case LOOK_DO_KEEP_ALL:
  case LOOK_DO_DISCARD_ALL: return l->tried_count ? NULL : "Nothing was tried.";
  default: return NULL;
  }
}

const char *look_why_no_reset(const look *l, const look_prop *p) {
  // What a running game has made of a value is known only once it is asked for (act.c).
  return l->play == SES_EDITING && !p->set ? LOOK_IS_DEFAULT : NULL;
}

bool look_can(const look *l, look_do what, const char **why) {
  const char *reason =
      l->play != SES_EDITING && !look_action_of(what)->playing ? "Stop the game first." : why_not(l, what);
  if (why) *why = reason;
  return !reason;
}
