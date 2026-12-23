// Putting it together: the life of the screen, one frame of it, and what every arrangement does alike.
#include "look/parts.h"

#include <stdio.h>

static const char *const ways[LOOK_WAYS] = {"canvas", "bench", "pages"};

bool look_way_named(const char *name, look_way *out) {
  for (int i = 0; i < LOOK_WAYS; i++)
    if (!strcmp(name, ways[i])) {
      *out = (look_way)i;
      return true;
    }
  return false;
}

static bool sound(float length) {
  return length > 0 && length < 100000; // False for a NAN as well.
}

static void take_kept(look *l, const look_kept *kept) {
  for (int way = 0; way < LOOK_WAYS; way++)
    for (int i = 0; i < 2; i++)
      if (sound(kept->side[way][i])) l->side[way][i] = kept->side[way][i];
  if (sound(kept->strip)) l->strip = kept->strip;
  l->outline_pinned = kept->outline_pinned;
  l->card_pinned = kept->card_pinned;
  if (!kept->card_moved || !sound(kept->card_at.x + 1) || !sound(kept->card_at.y + 1)) return;
  l->card.moved = true;
  l->card.at = kept->card_at;
}

void look_get_kept(const look *l, look_kept *out) {
  *out = (look_kept){.way = l->way,
                     .shade = l->shade,
                     .strip = l->strip,
                     .card_moved = l->card.moved,
                     .outline_pinned = l->outline_pinned,
                     .card_pinned = l->card_pinned};
  memcpy(out->side, l->side, sizeof(out->side));
  if (l->card.moved) out->card_at = l->card.at;
}

look *look_create(const look_desc *desc) {
  look *l = look_grow(NULL, 1, sizeof(*l));
  *l = (look){.ses = desc->session,
              .way = desc->way,
              .shade = desc->shade,
              .zoom = desc->zoom > 0 ? desc->zoom : 1,
              .strip = 180,
              .snap_step = 1,
              .side = {[LOOK_PAGES] = {0, 0}}};
  if (desc->kept) take_kept(l, desc->kept);
  l->tree = spfx_ui_tree_create((spfx_allocator){0});
  return l;
}

void look_destroy(look *l) {
  if (!l) return;
  spfx_ui_tree_destroy(l->tree);
  look_text_free(l);
  free(l->problems);
  free(l->props);
  free(l->sections);
  free(l->seen);
  free(l->nodes);
  free(l->by_id);
  free(l->names);
  free(l->order);
  free(l->scripted);
  free(l->entries);
  free(l->looked);
  free(l);
}

void look_set_way(look *l, look_way way) {
  if ((unsigned)way >= LOOK_WAYS || way == l->way) return;
  l->way = way;
  look_rename_stop(l, false);
  l->placing = (look_placing){0};
  l->list = LOOK_NO_LIST;
  l->menu = LOOK_NO_MENU;
  look_index_give_up(l);
  l->index_go = false;
  // A filter is only seen in the outline of Canvas and the index of Pages, and a game runs without them.
  if (l->play != SES_EDITING && way != LOOK_BENCH) l->filter[0] = 0;
  if (way == LOOK_CANVAS && l->filter[0]) l->outline_open = true;
  l->low = 0;
  l->refit = true;
  l->card.came_back = way == LOOK_CANVAS;
  l->stale_theme = true;
  if (l->app) spfx_app_redraw(l->app);
}

look_way look_get_way(const look *l) {
  return l->way;
}

void look_set_shade(look *l, look_shade shade) {
  l->shade = shade;
  l->stale_theme = true;
  if (l->app) spfx_app_redraw(l->app);
}

// ---- One build ----

#define GREETING_S     8.0
#define FROM_LAST_TIME "Your changes from last time are here. They aren't saved yet."

static void say_long(look *l, const char *what) {
  look_say(l, "%s", what);
  l->notice.until = l->clock + GREETING_S;
  l->notice.stays = true;
}

// Whoever closed the editor without saving may have forgotten it. Once, and without a question.
static void greet(look *l) {
  if (l->greeted) return;
  l->greeted = true;
  if (ses_unsaved(l->ses)) say_long(l, FROM_LAST_TIME);
}

static void say_what_came_back(look *l) {
  ses_back back = ses_came_back(l->ses);
  if (back == SES_BACK_FROM_WINDOW)
    say_long(l, "The other window's unsaved changes are here. Look them over, then save.");
  else if (back == SES_BACK_WITH_FILE)
    say_long(l, "A file is back, and with it your unsaved changes to it. Look them over, then save.");
  else if (back == SES_BACK_LATE)
    say_long(l, FROM_LAST_TIME);
}

static void build(spfx_ui *ui, void *user) {
  look *l = user;
  (void)ui;
  l->builds++;
  l->index_again = false;
  look_read(l);
  if (l->way == LOOK_PAGES && l->filter[0]) l->finding = true; // A filtered index always shows why.
  look_place_check(l);
  if (l->held && l->held_with != look_chosen_key(l)) look_value_take(l); // Its field went with the others.
  // Something else was chosen while a name was typed: that name counts, as after a click anywhere else.
  if (l->renaming.node && (l->chosen_count != 1 || look_node_id(l->chosen) != l->renaming.node))
    l->renaming.done = true;
  l->listed = false;
  l->covering_count = 0;
  l->sign_count = 0;
  l->thing_menu.count = 0;
  greet(l);
  look_keys(l);
  switch (l->way) {
  case LOOK_CANVAS: look_canvas(l); break;
  case LOOK_BENCH: look_bench(l); break;
  default: look_pages(l); break;
  }
  memcpy(l->covers, l->covering, sizeof(l->covers));
  l->cover_count = l->covering_count;
  look_act(l);
  l->built_way = l->way;
}

bool look_start(look *l, spfx_app *app) {
  l->app = app;
  l->ui = spfx_app_ui(app);
  if (!l->ui) return false;
  spfx_app_ui_system_prefs(app, &l->prefs);
  look_theme(l);
  l->screen = spfx_app_ui_screen(app, &(spfx_ui_surface_desc){.on_demand = true, .build = build, .user = l});
  return l->screen.id != 0;
}

void look_event(look *l, const spfx_event *event) {
  if (!l->ui) return;
  look_scene_event(l, event);
  // What is under the pointer or held may have changed.
  spfx_ui_invalidate(l->ui, l->screen);
}

// ---- One frame ----

static bool same_rect(spfx_rect a, spfx_rect b) {
  return fabsf(a.x - b.x) + fabsf(a.y - b.y) + fabsf(a.w - b.w) + fabsf(a.h - b.h) < 0.01f;
}

// What the person chose in their system. It can change while the editor runs.
static void follow_system(look *l) {
  spfx_ui_prefs now = l->prefs;
  spfx_app_ui_system_prefs(l->app, &now);
  bool same = now.dark == l->prefs.dark && now.high_contrast == l->prefs.high_contrast &&
              now.reduced_motion == l->prefs.reduced_motion && now.accent.r == l->prefs.accent.r &&
              now.accent.g == l->prefs.accent.g && now.accent.b == l->prefs.accent.b &&
              now.accent.a == l->prefs.accent.a;
  l->prefs = now;
  l->stale_theme |= !same;
}

// What a flat view shows now.
static look_stretch stretch_in_view(look *l) {
  look_stretch s = {.width = l->scene.w, .height = l->scene.h, .zoom = ses_view_zoom(l->ses)};
  spfx_vec2 origin, one;
  if (ses_view_get_mode(l->ses) != SES_VIEW_2D || !ses_view_to_pixel(l->ses, (spfx_vec3){0, 0, 0}, &origin) ||
      !ses_view_to_pixel(l->ses, (spfx_vec3){1, 0, 0}, &one) || !(one.x > origin.x))
    return (look_stretch){0};
  spfx_rect r = look_scene_pixels(l);
  s.unit = one.x - origin.x;
  s.middle = (spfx_vec2){(r.x + r.w / 2 - origin.x) / s.unit, (origin.y - r.y - r.h / 2) / s.unit};
  return s;
}

static bool same_stretch(const look_stretch *a, const look_stretch *b) {
  return a->width == b->width && fabsf(a->zoom - b->zoom) < 1e-3f * b->zoom &&
         fabsf(a->middle.x - b->middle.x) + fabsf(a->middle.y - b->middle.y) < 2 / b->unit;
}

// How far something from `low` to `high` has to move so that it lies between 0 and `room`.
static float way_into(float low, float high, float room) {
  if (high - low > room) return 0; // It never fits.
  return low < 0 ? -low : high > room ? room - high : 0;
}

#define SUBJECT_ROOM 48.0f // Points around the thing in question: enough to see what it stands on.

// Moves the middle of the view that is to come so that what the work is about is in it, if it was before. If
// all of it was and it would no longer fit, `zoom` gets smaller.
static spfx_vec2 with_subject(look *l, const look_stretch *now, float *zoom) {
  const look_stretch *home = &l->home;
  spfx_vec2 middle = home->middle;
  spfx_rect thing, scene = l->scene;
  if (!look_subject_rect(l, &thing)) return middle;
  float pixels = look_scene_pixels(l).w / scene.w, metres = pixels / now->unit;
  float points = now->unit * *zoom / now->zoom / pixels;
  // In the scene, where up is positive.
  float left = now->middle.x + (thing.x - scene.x - scene.w / 2) * metres;
  float top = now->middle.y - (thing.y - scene.y - scene.h / 2) * metres;
  float w = thing.w * metres, h = thing.h * metres, before = home->width / scene.w;
  if (fabsf(left + w / 2 - middle.x) * points > scene.w / 2 ||
      fabsf(top - h / 2 - middle.y) * points * before > home->height / 2)
    return middle;
  const float room = SUBJECT_ROOM;
  float most = scene.h - 2 * room, high = (fabsf(top - h / 2 - middle.y) + h / 2) * points * before;
  bool lower = scene.h * home->width < home->height * scene.w;
  if (lower && high <= home->height / 2 && h * points > most && most > 0) {
    *zoom *= most / (h * points);
    points = most / h;
  }
  float x = (left - middle.x) * points + scene.w / 2, y = (middle.y - top) * points + scene.h / 2;
  middle.x -= way_into(x - room, x + w * points + room, scene.w) / points;
  middle.y += way_into(y - room, y + h * points + room, scene.h) / points;
  return middle;
}

// Another arrangement leaves the scene more or less room. The same stretch of it stays in view, and where it
// gets lower, what the work is about does. Going back shows again what was there before.
static void fit_view(look *l) {
  if (ses_play_state(l->ses) != SES_EDITING || l->scene.w <= 0) return;
  look_stretch now = stretch_in_view(l);
  if (!l->refit) {
    l->stretch = now;
    if (!l->makes_room) return;
    l->fitted = now; // Nobody's wish either, so going back still shows what was there before.
    l->makes_room = ses_busy(l->ses);
    return;
  }
  if (l->built_way != l->way) return;
  l->refit = false;
  if (l->stretch.width <= 0 || now.width <= 0) return;
  if (!same_stretch(&l->stretch, &l->fitted)) l->home = l->stretch;
  float zoom = l->home.zoom * l->scene.w / l->home.width;
  spfx_vec2 to = with_subject(l, &now, &zoom);
  ses_view_set_zoom(l->ses, zoom);
  now = stretch_in_view(l);
  if (now.width <= 0) return;
  // As a wheel moves it, whose points know nothing of the UI's own zoom.
  float scale = look_scene_pixels(l).w / l->scene.w / l->zoom, by = now.unit / scale;
  ses_view_scroll(l->ses, &(ses_pointer){0},
                  (spfx_vec2){(now.middle.x - to.x) * by, (to.y - now.middle.y) * by}, 0);
  l->fitted = l->stretch = stretch_in_view(l);
}

static void name_window(look *l) {
  char title[256];
  snprintf(title, sizeof(title), "%s%s — %s", ses_scene_name(l->ses), ses_unsaved(l->ses) ? " (unsaved)" : "",
           ses_project_name(l->ses));
  uint64_t now = look_hash(title);
  if (now == l->named) return;
  l->named = now;
  spfx_set_title(l->app, title);
}

// Problems and printed lines come from files and scripts, not only from what is done on the screen.
static bool heard_news(look *l) {
  uint64_t now = ses_version(l->ses) * 31 + ses_problems(l->ses, NULL, 0);
  bool news = now != l->news;
  l->news = now;
  return news;
}

// While the screen is built, the old scene is already on its way into the picture and must live on.
static void open_wanted(look *l) {
  if (!l->opening) return;
  l->opening = false;
  look_place_stop(l); // Its place would have been in the other one.
  if (!ses_open_scene(l->ses, l->wanted_scene)) look_say(l, "It couldn't be opened. The problems say why.");
  spfx_ui_invalidate(l->ui, l->screen);
}

void look_frame(look *l, float dt) {
  if (!l->ui) return;
  l->clock += (double)dt;
  open_wanted(l);
  look_go(l);
  ses_play before = ses_play_state(l->ses);
  bool was_busy = ses_busy(l->ses); // The last step of a movement is made in the frame in which it ends.
  ses_update(l->ses, dt);
  say_what_came_back(l);
  look_text_reset(l);
  follow_system(l);
  if (l->stale_theme) {
    look_theme(l);
    l->stale_theme = false;
  }
  // The hole for the scene is where the last build left it. When that moves, one more frame puts it right,
  // and so it does for a card that has other rows now and may have to move up.
  spfx_rect scene = spfx_ui_rect_of(l->ui, l->scene_box);
  bool moved = !same_rect(scene, l->scene) || look_card_grew(l) || look_bar_moved(l);
  l->scene = scene;
  if (scene.w > 0 && scene.h > 0) {
    ses_view_set_rect(l->ses, look_scene_pixels(l));
    fit_view(l);
    // A flat scene has its grid over the pictures, which would hide the one behind them (scene.c).
    bool deep = ses_view_get_mode(l->ses) == SES_VIEW_3D;
    ses_view_set_grid(l->ses, (l->grid || look_steps_show(l)) && deep, (spfx_color){1, 1, 1, 0.10f});
    ses_view_draw(l->ses);
  }
  name_window(l);
  bool said = l->notice.until > 0;
  if (said && l->clock >= l->notice.until) {
    l->notice.until = 0;
    spfx_ui_invalidate(l->ui, l->screen);
  }
  if (said) spfx_app_redraw(l->app); // Nothing else would wake the editor when its time is over.
  bool busy = ses_busy(l->ses) || was_busy, news = heard_news(l);
  // Asked for here and not in the build, where it would mean another build in this same frame.
  if (busy || moved || news || l->index_again || before != ses_play_state(l->ses)) {
    spfx_ui_invalidate(l->ui, l->screen);
    spfx_app_redraw(l->app);
  }
}
