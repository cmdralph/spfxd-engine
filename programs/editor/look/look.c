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

look *look_create(const look_desc *desc) {
  look *l = look_grow(NULL, 1, sizeof(*l));
  *l = (look){.ses = desc->session,
              .way = desc->way,
              .shade = desc->shade,
              .zoom = desc->zoom > 0 ? desc->zoom : 1,
              .grid = true,
              .strip = 180,
              .side = {[LOOK_BENCH] = {232, 344}, [LOOK_PAGES] = {0, 0}}};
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
  free(l);
}

void look_set_way(look *l, look_way way) {
  if ((unsigned)way >= LOOK_WAYS || way == l->way) return;
  l->way = way;
  if (l->fit_from <= 0) l->fit_from = l->scene.w;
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

static void build(spfx_ui *ui, void *user) {
  look *l = user;
  (void)ui;
  look_read(l);
  look_keys(l);
  switch (l->way) {
  case LOOK_CANVAS: look_canvas(l); break;
  case LOOK_BENCH: look_bench(l); break;
  default: look_pages(l); break;
  }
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

// Another arrangement leaves the scene more or less room. The same stretch of it stays in view.
static void fit_view(look *l) {
  if (l->fit_from <= 0 || l->built_way != l->way || l->scene.w <= 0 || ses_play_state(l->ses) != SES_EDITING)
    return;
  if (ses_view_get_mode(l->ses) == SES_VIEW_2D)
    ses_view_set_zoom(l->ses, ses_view_zoom(l->ses) * l->scene.w / l->fit_from);
  l->fit_from = 0;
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
  uint64_t now = ses_outline_version(l->ses) * 31 + ses_problems(l->ses, NULL, 0);
  bool news = now != l->news;
  l->news = now;
  return news;
}

void look_frame(look *l, float dt) {
  if (!l->ui) return;
  l->clock += (double)dt;
  ses_play before = ses_play_state(l->ses);
  ses_update(l->ses, dt);
  look_text_reset(l);
  follow_system(l);
  if (l->stale_theme) {
    look_theme(l);
    l->stale_theme = false;
  }
  // The hole for the scene is where the last build left it. When that moves, one more frame puts it right.
  spfx_rect scene = spfx_ui_rect_of(l->ui, l->scene_box);
  bool moved = !same_rect(scene, l->scene);
  l->scene = scene;
  if (scene.w > 0 && scene.h > 0) {
    ses_view_set_rect(l->ses, look_scene_pixels(l));
    fit_view(l);
    spfx_color grid = {1, 1, 1, l->grid ? 0.10f : 0};
    ses_view_set_grid(l->ses, l->grid, grid);
    ses_view_draw(l->ses);
  }
  name_window(l);
  bool busy = ses_busy(l->ses), news = heard_news(l);
  if (busy || moved || news || before != ses_play_state(l->ses)) {
    spfx_ui_invalidate(l->ui, l->screen);
    spfx_app_redraw(l->app);
  }
}
