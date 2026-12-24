// Keyboard, mouse, touch and gamepad, and the named actions a project binds to them.
//
// Games should ask for actions ("jump"), which players can rebind and gamepads trigger, and use raw keys only
// where the key itself matters. In `tick`, "pressed" and "released" mean since the last tick; in `frame`,
// since the last frame, so neither ever misses or repeats one. Input the UI took doesn't reach the game.
#ifndef SPFX_INPUT_H
#define SPFX_INPUT_H

#include <spfx/base.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct spfx_app spfx_app; // spfx/app.h

// ---- Actions ----

// An unknown action is reported once, with the nearest name, and counts as not held.
SPFX_API bool spfx_action_held(spfx_app *app, const char *action);
SPFX_API bool spfx_action_pressed(spfx_app *app, const char *action);
SPFX_API bool spfx_action_released(spfx_app *app, const char *action);
// From 0 to 1: how far a stick or trigger bound to the action is moved, or 1 for a held key.
SPFX_API float spfx_action_strength(spfx_app *app, const char *action);
// From -1 to 1, out of two actions.
SPFX_API float spfx_action_axis(spfx_app *app, const char *negative, const char *positive);
// Two axes as a direction no longer than 1, so that diagonals aren't faster.
SPFX_API spfx_vec2 spfx_action_vector(spfx_app *app, const char *left, const char *right, const char *down,
                                      const char *up);

// ---- Keys, pointer, gamepads ----

// Physical keys, named by what a US keyboard prints on them, so WASD stays in place on every layout. The
// numbers are the USB standard's, and files store the names.
typedef enum spfx_key {
  SPFX_KEY_NONE = 0,
  SPFX_KEY_A = 4, // Letters follow in order.
  SPFX_KEY_B,
  SPFX_KEY_C,
  SPFX_KEY_D,
  SPFX_KEY_E,
  SPFX_KEY_F,
  SPFX_KEY_G,
  SPFX_KEY_H,
  SPFX_KEY_I,
  SPFX_KEY_J,
  SPFX_KEY_K,
  SPFX_KEY_L,
  SPFX_KEY_M,
  SPFX_KEY_N,
  SPFX_KEY_O,
  SPFX_KEY_P,
  SPFX_KEY_Q,
  SPFX_KEY_R,
  SPFX_KEY_S,
  SPFX_KEY_T,
  SPFX_KEY_U,
  SPFX_KEY_V,
  SPFX_KEY_W,
  SPFX_KEY_X,
  SPFX_KEY_Y,
  SPFX_KEY_Z,
  SPFX_KEY_1, // Digits follow in order, 0 last.
  SPFX_KEY_2,
  SPFX_KEY_3,
  SPFX_KEY_4,
  SPFX_KEY_5,
  SPFX_KEY_6,
  SPFX_KEY_7,
  SPFX_KEY_8,
  SPFX_KEY_9,
  SPFX_KEY_0,
  SPFX_KEY_ENTER,
  SPFX_KEY_ESCAPE,
  SPFX_KEY_BACKSPACE,
  SPFX_KEY_TAB,
  SPFX_KEY_SPACE,
  SPFX_KEY_MINUS,
  SPFX_KEY_EQUALS,
  SPFX_KEY_LEFT_BRACKET,
  SPFX_KEY_RIGHT_BRACKET,
  SPFX_KEY_BACKSLASH,
  SPFX_KEY_SEMICOLON = 51,
  SPFX_KEY_APOSTROPHE,
  SPFX_KEY_GRAVE,
  SPFX_KEY_COMMA,
  SPFX_KEY_PERIOD,
  SPFX_KEY_SLASH,
  SPFX_KEY_CAPS_LOCK,
  SPFX_KEY_F1,
  SPFX_KEY_F2,
  SPFX_KEY_F3,
  SPFX_KEY_F4,
  SPFX_KEY_F5,
  SPFX_KEY_F6,
  SPFX_KEY_F7,
  SPFX_KEY_F8,
  SPFX_KEY_F9,
  SPFX_KEY_F10,
  SPFX_KEY_F11,
  SPFX_KEY_F12,
  SPFX_KEY_INSERT = 73,
  SPFX_KEY_HOME,
  SPFX_KEY_PAGE_UP,
  SPFX_KEY_DELETE,
  SPFX_KEY_END,
  SPFX_KEY_PAGE_DOWN,
  SPFX_KEY_RIGHT,
  SPFX_KEY_LEFT,
  SPFX_KEY_DOWN,
  SPFX_KEY_UP,
  SPFX_KEY_PAD_DIVIDE = 84, // The number pad.
  SPFX_KEY_PAD_MULTIPLY,
  SPFX_KEY_PAD_MINUS,
  SPFX_KEY_PAD_PLUS,
  SPFX_KEY_PAD_ENTER,
  SPFX_KEY_PAD_1,
  SPFX_KEY_PAD_2,
  SPFX_KEY_PAD_3,
  SPFX_KEY_PAD_4,
  SPFX_KEY_PAD_5,
  SPFX_KEY_PAD_6,
  SPFX_KEY_PAD_7,
  SPFX_KEY_PAD_8,
  SPFX_KEY_PAD_9,
  SPFX_KEY_PAD_0,
  SPFX_KEY_PAD_PERIOD,
  SPFX_KEY_LEFT_CTRL = 224,
  SPFX_KEY_LEFT_SHIFT,
  SPFX_KEY_LEFT_ALT,
  SPFX_KEY_LEFT_SUPER, // Command on a Mac, the Windows key elsewhere.
  SPFX_KEY_RIGHT_CTRL,
  SPFX_KEY_RIGHT_SHIFT,
  SPFX_KEY_RIGHT_ALT,
  SPFX_KEY_RIGHT_SUPER,
  SPFX_KEY_COUNT = 256
} spfx_key;

typedef enum spfx_button { // Mouse buttons. A finger is the left one.
  SPFX_BUTTON_LEFT = 0,
  SPFX_BUTTON_RIGHT,
  SPFX_BUTTON_MIDDLE,
  SPFX_BUTTON_BACK,
  SPFX_BUTTON_FORWARD,
  SPFX_BUTTON_COUNT
} spfx_button;

typedef enum spfx_pad_button { // By position, so they mean the same on every brand.
  SPFX_PAD_SOUTH = 0,          // A on Xbox, Cross on PlayStation, B on Nintendo.
  SPFX_PAD_EAST,
  SPFX_PAD_WEST,
  SPFX_PAD_NORTH,
  SPFX_PAD_BACK,
  SPFX_PAD_GUIDE,
  SPFX_PAD_START,
  SPFX_PAD_LEFT_STICK,
  SPFX_PAD_RIGHT_STICK,
  SPFX_PAD_LEFT_SHOULDER,
  SPFX_PAD_RIGHT_SHOULDER,
  SPFX_PAD_DPAD_UP,
  SPFX_PAD_DPAD_DOWN,
  SPFX_PAD_DPAD_LEFT,
  SPFX_PAD_DPAD_RIGHT,
  SPFX_PAD_BUTTON_COUNT
} spfx_pad_button;

typedef enum spfx_pad_axis { // Right and up are positive. Triggers go from 0 to 1.
  SPFX_PAD_LEFT_X = 0,
  SPFX_PAD_LEFT_Y,
  SPFX_PAD_RIGHT_X,
  SPFX_PAD_RIGHT_Y,
  SPFX_PAD_LEFT_TRIGGER,
  SPFX_PAD_RIGHT_TRIGGER,
  SPFX_PAD_AXIS_COUNT
} spfx_pad_axis;

SPFX_API bool spfx_key_held(const spfx_app *app, spfx_key key);
SPFX_API bool spfx_key_pressed(const spfx_app *app, spfx_key key);
SPFX_API bool spfx_button_held(const spfx_app *app, spfx_button button);
SPFX_API bool spfx_button_pressed(const spfx_app *app, spfx_button button);
// In pixels from the window's top-left, ready for spfx_view_to_world.
SPFX_API spfx_vec2 spfx_pointer(const spfx_app *app);
// Any connected gamepad.
SPFX_API bool spfx_pad_held(const spfx_app *app, spfx_pad_button button);
SPFX_API float spfx_pad_axis_value(const spfx_app *app, spfx_pad_axis axis);

// ---- Events ----

typedef enum spfx_event_kind {
  SPFX_EVENT_NONE = 0,
  SPFX_EVENT_KEY_DOWN, // key, repeat
  SPFX_EVENT_KEY_UP,
  SPFX_EVENT_BUTTON_DOWN, // button, position
  SPFX_EVENT_BUTTON_UP,
  SPFX_EVENT_POINTER_MOVE, // position, delta
  SPFX_EVENT_WHEEL,        // delta, in notches; positive is right and up
  SPFX_EVENT_TEXT,         // text the player typed
  SPFX_EVENT_PAD_DOWN,     // pad_button
  SPFX_EVENT_PAD_UP,
  SPFX_EVENT_WINDOW_RESIZED,
  SPFX_EVENT_FOCUS_GAINED,
  SPFX_EVENT_FOCUS_LOST,     // comes before what was held is let go, so that a drag can be given up
  SPFX_EVENT_FILE_DROPPED,   // text is the file's path
  SPFX_EVENT_CLOSE_REQUESTED // The app quits unless the callback calls spfx_event_keep_open.
} spfx_event_kind;

typedef struct spfx_event {
  spfx_event_kind kind;
  spfx_key key;
  bool repeat;
  spfx_button button;
  spfx_pad_button pad_button;
  spfx_vec2 position, delta; // Pixels.
  const char *text;          // Valid during the callback.
} spfx_event;

// During SPFX_EVENT_CLOSE_REQUESTED: don't quit, for instance to ask about unsaved work first.
SPFX_API void spfx_event_keep_open(spfx_app *app);

// Acts as if this had just happened, for tests, replays and on-screen buttons.
SPFX_API void spfx_input_send(spfx_app *app, const spfx_event *event);
// Holds an action down or lets it go, whatever it's bound to.
SPFX_API void spfx_action_send(spfx_app *app, const char *action, bool down);

#ifdef __cplusplus
}
#endif
#endif
