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

// Builds. A sheet has its height after four: it cuts its rows once their room is known.
#define SETTLED_AFTER 5

void look_set_way(look *l, look_way way) {
  if ((unsigned)way >= LOOK_WAYS || way == l->way) return;
  if (l->play == SES_EDITING) ses_view_let_go(l->ses); // It would go on over another part of the scene.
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
  l->showed.until = 0;
  l->refit = true;
  l->settling = SETTLED_AFTER;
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
  // An action may have changed the arrangement in this same update, after the scene was shown for the old
  // one. Nobody should see that, so the scene is shown again once the new arrangement stands.
  if (l->stale_theme) look_theme(l);
  if (l->settling && !--l->settling) look_show_scene(l);
  const ses_play before = l->play;
  look_read(l);
  // The arrangement changed during the game that has just ended, and its panels come back only now.
  if (l->refit && before != SES_EDITING && l->play == SES_EDITING) l->settling = SETTLED_AFTER;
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
  l->built_way = l->way;
  look_act(l);
  if (l->settling) spfx_ui_invalidate(l->ui, l->screen);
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

// ---- Each frame ----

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
  if (l->stale_theme) look_theme(l);
  // When the hole for the scene has moved, one more frame puts it right, and so it does for a card that has
  // other rows now and may have to move up.
  bool moved = look_show_scene(l);
  moved |= look_card_grew(l) || look_bar_moved(l);
  name_window(l);
  bool said = l->notice.until > 0;
  if (said && l->clock >= l->notice.until) {
    l->notice.until = 0;
    spfx_ui_invalidate(l->ui, l->screen);
  }
  if (said) spfx_app_redraw(l->app); // Nothing else would wake the editor when its time is over.
  bool busy = ses_busy(l->ses) || was_busy, news = heard_news(l);
  // Asked for here and not in the build, where it would mean another build in this same frame.
  bool card = l->card.waits > l->clock - (double)dt; // It gets its place once the view has arrived.
  if (busy || moved || news || card || l->index_again || before != ses_play_state(l->ses)) {
    spfx_ui_invalidate(l->ui, l->screen);
    spfx_app_redraw(l->app);
  }
}
