// The toolkit's icons: line drawings on a 16-point grid with 1.5-point strokes and round ends, drawn sharp at
// any size with no files. The shapes are in src/ui/icons.c and docs/design.md says when to use one.
//
// Public because games use them in menus and the editor is made of them.
#ifndef SPFX_UI_ICONS_H
#define SPFX_UI_ICONS_H

// name, what it shows. Append only: the numbers are part of dumps and saved layouts.
// clang-format off
#define SPFX_UI_ICONS(X) \
  X(CHECK,         "check mark") \
  X(DASH,          "dash") \
  X(DOT,           "filled dot") \
  X(PLUS,          "plus") \
  X(CLOSE,         "cross") \
  X(CHEVRON_RIGHT, "chevron right") \
  X(CHEVRON_DOWN,  "chevron down") \
  X(PLAY,          "filled triangle") \
  X(PAUSE,         "two filled bars") \
  X(STOP,          "filled square") \
  X(STEP,          "bar and triangle: one tick") \
  X(RESTART,       "arrow around a circle") \
  X(UNDO,          "arrow turning left") \
  X(REDO,          "arrow turning right") \
  X(SEARCH,        "magnifying glass") \
  X(EXPORT,        "arrow leaving a tray") \
  X(IMPORT,        "arrow entering a tray") \
  X(DUPLICATE,     "two sheets") \
  X(TRASH,         "bin") \
  X(RENAME,        "pencil") \
  X(MORE,          "three dots") \
  X(PIN,           "pin") \
  X(OUTSIDE,       "arrow leaving a box: opens another program") \
  X(EYE,           "eye: shown") \
  X(EYE_OFF,       "eye crossed out: hidden") \
  X(LOCK,          "closed lock") \
  X(POINTER,       "arrow pointer") \
  X(MOVE,          "four arrows") \
  X(ROTATE,        "arc with an arrow") \
  X(SCALE,         "square growing from a corner") \
  X(GRID,          "grid") \
  X(SNAP,          "magnet") \
  X(FRAME,         "corners around a dot: fit the view") \
  X(OUTLINE,       "indented lines") \
  X(PROBLEM,       "triangle with an exclamation mark") \
  X(INFO,          "circle with an i") \
  X(HISTORY,       "clock: what changed this") \
  X(EMPTY,         "dashed square: a thing with no looks") \
  X(IMAGE,         "picture: sprites and image files") \
  X(MESH,          "cube") \
  X(LIGHT,         "sun") \
  X(CAMERA,        "camera") \
  X(ENVIRONMENT,   "horizon") \
  X(GROUP,         "stacked squares") \
  X(SCENE,         "frame with a ground line") \
  X(SCRIPT,        "angle brackets") \
  X(SHEET,         "table rows") \
  X(MATERIAL,      "shaded ball") \
  X(SOUND,         "loudspeaker") \
  X(FONT,          "letter T") \
  X(FILE,          "sheet of paper") \
  X(FOLDER,        "folder")
// clang-format on

#define SPFX_UI_ENUM_ICON_(name, shows) SPFX_UI_ICON_##name,
typedef enum spfx_ui_icon {
  SPFX_UI_ICON_NONE = 0,
  SPFX_UI_ICONS(SPFX_UI_ENUM_ICON_) SPFX_UI_ICON_COUNT
} spfx_ui_icon;
#undef SPFX_UI_ENUM_ICON_

#endif
