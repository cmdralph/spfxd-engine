// What the pointer does in the scene's part of the window. A running game has it to itself; otherwise it
// chooses, drags, pans, puts down what waits for its place, and asks for a menu.
#include "look/canvas.h"

#define DOUBLE_CLICK_S 0.4
#define NOTCH_PT       48.0f // One click of a mouse wheel.
#define FINGER_PT      10.0f // A trackpad's distances arrive as tenths.
#define STILL_PT       4.0f  // A right button that moves less than this asks for a menu.

float look_pixels_per_point(const look *l) {
  float scale = spfx_get_window(l->app).scale;
  return (scale > 0 ? scale : 1) * l->zoom;
}

spfx_rect look_scene_pixels(const look *l) {
  float k = look_pixels_per_point(l);
  return (spfx_rect){l->scene.x * k, l->scene.y * k, l->scene.w * k, l->scene.h * k};
}

spfx_rect look_free_pixels(const look *l) {
  spfx_rect r = look_scene_pixels(l);
  float left = fminf(canvas_left(l) * look_pixels_per_point(l), r.w / 2);
  r.x += left;
  r.w -= left;
  r.h = fmaxf(r.h - l->low * look_pixels_per_point(l), r.h / 4);
  return r;
}

// ---- The pointer ----

static bool held(const look *l, spfx_key left, spfx_key right) {
  return spfx_key_held(l->app, left) || spfx_key_held(l->app, right);
}

bool look_command_held(const look *l) {
#ifdef __APPLE__
  return held(l, SPFX_KEY_LEFT_SUPER, SPFX_KEY_RIGHT_SUPER);
#else
  return held(l, SPFX_KEY_LEFT_CTRL, SPFX_KEY_RIGHT_CTRL);
#endif
}

static ses_pointer pointer_at(const look *l, spfx_vec2 position, int button) {
  return (ses_pointer){.position = position,
                       .button = button,
                       .shift = held(l, SPFX_KEY_LEFT_SHIFT, SPFX_KEY_RIGHT_SHIFT),
                       .command = look_command_held(l),
                       .alt = held(l, SPFX_KEY_LEFT_ALT, SPFX_KEY_RIGHT_ALT),
                       .space = spfx_key_held(l->app, SPFX_KEY_SPACE),
                       .clicks = l->clicks};
}

bool look_inside_scene(const look *l, spfx_vec2 p) {
  spfx_rect r = look_scene_pixels(l);
  return p.x >= r.x && p.y >= r.y && p.x < r.x + r.w && p.y < r.y + r.h;
}

// The right button pans or turns the view. Where it is let go without having moved, it asks for a menu: that
// of what lights up under it, or else the scene's.
static void ask_menu(look *l, spfx_vec2 pixel) {
  if (l->placing.name[0]) {
    look_place_stop(l);
    return;
  }
  float k = look_pixels_per_point(l);
  l->menu_at = (spfx_vec2){pixel.x / k - l->scene.x, pixel.y / k - l->scene.y};
  l->menu_pointed = true;
  l->menu = l->turned_on.entity.id || l->turned_on.id.value ? LOOK_MENU_THING : LOOK_MENU_SCENE;
  if (l->menu == LOOK_MENU_THING && !ses_selected(l->ses, l->turned_on))
    ses_select_item(l->ses, l->turned_on, SES_SELECT_ONLY);
}

static bool near(spfx_vec2 a, spfx_vec2 b, float pixels) {
  return fabsf(a.x - b.x) + fabsf(a.y - b.y) < pixels;
}

// On a Mac, Ctrl and a click is the right button, for whoever has only one. Not for a running game.
static bool as_right(const look *l, const spfx_event *event) {
#ifdef __APPLE__
  return event->button == SPFX_BUTTON_LEFT && held(l, SPFX_KEY_LEFT_CTRL, SPFX_KEY_RIGHT_CTRL) &&
         !look_command_held(l) && ses_play_state(l->ses) != SES_PLAYING;
#else
  (void)l, (void)event;
  return false;
#endif
}

static void press(look *l, const spfx_event *event) {
  // Another button in the middle of a drag does nothing, and only the one that began it ends it.
  if (l->scene_held || !look_inside_scene(l, event->position)) return;
  bool again = near(event->position, l->pressed_pixel, 8) && l->clock - l->pressed_at < DOUBLE_CLICK_S;
  l->clicks = again ? l->clicks + 1 : 1;
  l->pressed_at = l->clock;
  l->pressed_pixel = event->position;
  l->as_right = as_right(l, event);
  ses_pointer p = pointer_at(l, event->position, l->as_right ? SPFX_BUTTON_RIGHT : (int)event->button);
  ses_play play = ses_play_state(l->ses);
  // A running game has the pointer to itself, except with the command key held.
  if (play == SES_STARTING || (play == SES_PLAYING && !p.command)) return;
  if (play == SES_PLAYING) p.command = false;
  spfx_ui_focus(l->ui, (spfx_ui_id){0});
  look_value_take(l); // The press ends the change, and may choose something else or begin a drag.
  if (l->placing.name[0] && p.button == SPFX_BUTTON_LEFT && !p.space) {
    look_place_down(l, &p.position, p.shift);
    return;
  }
  look_rename_take(l); // Taking the name later would end the drag that begins here.
  const ses_item *signed_by = p.button == SPFX_BUTTON_LEFT && !p.space ? look_sign_at(l, p.position) : NULL;
  if (signed_by) {
    l->wanted = *signed_by;
    look_ask(l, LOOK_DO_CHOOSE, 0);
    spfx_ui_invalidate(l->ui, l->screen);
    return;
  }
  l->turning = p.button == SPFX_BUTTON_RIGHT;
  l->turned_from = p.position;
  if (l->turning) { // The view may have moved under a pointer that didn't.
    ses_pointer rests = p;
    rests.button = 0;
    ses_view_move(l->ses, &rests);
  }
  if (!l->turning || !look_pointed(l, &l->turned_on)) l->turned_on = (ses_item){0};
  l->scene_held = true;
  l->held_by = event->button;
  ses_view_press(l->ses, &p);
}

static void release(look *l, const spfx_event *event) {
  if (!l->scene_held || event->button != l->held_by) return;
  bool right = l->as_right && event->button == SPFX_BUTTON_LEFT; // Until it is let go, whatever the keys do.
  ses_pointer p = pointer_at(l, event->position, right ? SPFX_BUTTON_RIGHT : (int)event->button);
  ses_view_release(l->ses, &p);
  l->scene_held = false;
  if (l->turning && p.button == SPFX_BUTTON_RIGHT &&
      near(p.position, l->turned_from, STILL_PT * look_pixels_per_point(l)))
    ask_menu(l, p.position);
  l->turning = false;
}

void look_scene_event(look *l, const spfx_event *event) {
  switch (event->kind) {
  case SPFX_EVENT_BUTTON_DOWN: press(l, event); break;
  case SPFX_EVENT_BUTTON_UP: release(l, event); break;
  case SPFX_EVENT_POINTER_MOVE: {
    if (!l->scene_held && (!look_inside_scene(l, event->position) || ses_play_state(l->ses) == SES_PLAYING))
      break;
    ses_pointer p = pointer_at(l, event->position, 0);
    l->grab = ses_view_move(l->ses, &p);
    // What was carried may lie under the sheet now, and comes out of it like something that was just chosen.
    if (l->scene_held && l->grab >= SES_GRAB_ITEM_MOVE && l->grab <= SES_GRAB_AXIS_Z) l->sheet_for = 0;
    l->over_scene = true;
    break;
  }
  case SPFX_EVENT_WHEEL: {
    spfx_vec2 at = spfx_pointer(l->app);
    if (!look_inside_scene(l, at)) break;
    ses_pointer p = pointer_at(l, at, 0);
    bool fingers = event->delta.x != roundf(event->delta.x) || event->delta.y != roundf(event->delta.y);
    float k = fingers ? FINGER_PT : NOTCH_PT;
    ses_view_scroll(l->ses, &p, (spfx_vec2){-event->delta.x * k, event->delta.y * k}, 0);
    break;
  }
  case SPFX_EVENT_FOCUS_LOST:
    if (l->scene_held) ses_view_cancel(l->ses);
    l->scene_held = false;
    break;
  default: break;
  }
}
