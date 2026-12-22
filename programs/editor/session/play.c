// Playing a copy of the scene in the app's own world, and the trails that things leave there.
//
// The documents are cooked and loaded like any scene. From then on the game has nothing that leads back to them, so
// whatever it does is gone with it.
#include "internal.h"

#include <spfx/app.h>

ses_play ses_play_state(const ses_session *ses) {
  return ses->game.state;
}

bool ses_playing(const ses_session *ses) {
  return ses->game.state != SES_EDITING;
}

bool ses_running(const ses_session *ses) {
  // While the game is still loading, its world is empty or holds the last one.
  return ses->app && (ses->game.state == SES_PLAYING || ses->game.state == SES_PAUSED);
}

spfx_world *ses_world(const ses_session *ses) {
  return ses_running(ses) ? spfx_app_world(ses->app) : ses->edit;
}

bool ses_can_edit(ses_session *ses) {
  if (ses_playing(ses)) return false;
  ses_settle(ses);
  return true;
}

// ---- Trails ----

void ses_trails_free(ses_session *ses, ses_trails *trails) {
  for (size_t i = 0; i < trails->count; i++)
    ses_release(ses->allocator, trails->items[i].points,
                SES_TRAIL_POINTS * sizeof(*trails->items[i].points));
  SES_FREE(ses->allocator, trails);
}

static ses_trail *trail_of(ses_trails *trails, ses_item item, size_t hint) {
  if (hint < trails->count && ses_same(trails->items[hint].item, item)) return &trails->items[hint];
  for (size_t i = 0; i < trails->count; i++)
    if (ses_same(trails->items[i].item, item)) return &trails->items[i];
  return NULL;
}

static void add_point(ses_session *ses, ses_trail *trail, spfx_vec3 at) {
  double now = ses->game.sampled;
  if (!trail->points) {
    if (memcmp(&at, &trail->still, sizeof(at)) == 0) return; // Most things never move and need no memory.
    trail->points = ses_make(ses->allocator, SES_TRAIL_POINTS * sizeof(*trail->points));
  }
  if (trail->count == SES_TRAIL_POINTS) {
    trail->first = (trail->first + 1) % SES_TRAIL_POINTS;
    trail->count--;
  }
  trail->points[(trail->first + trail->count++) % SES_TRAIL_POINTS] = (struct ses_trail_point){now, at};
}

// `at_index` counts along the walk: things mostly come in the same order as the last time.
static void follow(ses_session *ses, spfx_entity entity, size_t *at_index) {
  const spfx_world *world = spfx_app_world(ses->app);
  ses_trails *run = &ses->game.runs[0];
  for (; entity.id; entity = spfx_next_sibling(world, entity)) {
    ses_item item = ses_item_of(ses, entity);
    ses_trail *trail = trail_of(run, item, (*at_index)++);
    spfx_vec3 at = spfx_world_position(world, entity);
    if (!trail && run->count < SES_TRAIL_THINGS) {
      SES_PUSH(ses->allocator, run, (ses_trail){.item = item, .seen = entity, .still = at});
      trail = &run->items[run->count - 1];
    }
    if (trail) {
      if (trail->seen.id != entity.id) { // The scene began again: a line from the old place would be a lie.
        trail->seen = entity;
        trail->first = trail->count = 0;
        trail->still = at;
      }
      add_point(ses, trail, at);
    }
    follow(ses, spfx_first_child(world, entity), at_index);
  }
}

size_t ses_view_trail(ses_session *ses, int run, spfx_vec2 *out, size_t max) {
  size_t chosen, count = 0;
  if (run < 0 || run > 1) return 0;
  ses_item *items = ses_chosen(ses, &chosen);
  if (!chosen) return 0;
  const ses_trail *trail = trail_of(&ses->game.runs[run], items[chosen - 1], 0);
  if (!trail || !trail->count) return 0;
  ses_lens lens = ses_lens_now(ses);
  double last = trail->points[(trail->first + trail->count - 1) % SES_TRAIL_POINTS].time;
  for (uint32_t i = 0; i < trail->count; i++) {
    const struct ses_trail_point *p = &trail->points[(trail->first + i) % SES_TRAIL_POINTS];
    spfx_vec2 pixel;
    if (p->time < last - SES_TRAIL_SECONDS || !ses_lens_to_pixel(&lens, p->at, &pixel)) continue;
    if (count < max) out[count] = pixel;
    count++;
  }
  return count;
}

// ---- Starting and stopping ----

static bool load(ses_session *ses) {
  char id[SPFX_ID_TEXT_SIZE];
  spfx_id_format(ses->scene, id);
  ses->game.wanted = false;
  if (spfx_load_scene(ses->app, ses_text(ses->frame, "@%s", id))) return true;
  ses->game.state = SES_EDITING;
  ses_say(ses, SPFX_ERROR, "editor.play", "Look at the other problems first.", "The scene could not be started.");
  return false;
}

bool ses_play_start(ses_session *ses) {
  if (ses_playing(ses)) return true;
  ses_settle(ses);
  if (!ses->app || !ses->edit) {
    ses_say(ses, SPFX_ERROR, "editor.play", "Open a scene first.", "There is nothing to play.");
    return false;
  }
  spfx_project_update(ses->project); // So that the newest edits are what is cooked.
  ses_problems_clear(ses, SES_FROM_GAME);
  ses_trails_free(ses, &ses->game.runs[1]);
  ses->game.runs[1] = ses->game.runs[0];
  ses->game.runs[0] = (ses_trails){0};
  ses->game.state = SES_STARTING;
  spfx_set_paused(ses->app, false);
  // If the last game is still there, its scene has the same name as the new one, so it has to go first.
  ses->game.wanted = spfx_current_scene(ses->app).value != 0;
  return ses->game.wanted ? spfx_load_scene(ses->app, "") : load(ses);
}

void ses_play_stop(ses_session *ses) {
  if (!ses_playing(ses)) return;
  ses_settle(ses);
  ses->game.state = SES_EDITING;
  ses->game.wanted = false;
  for (size_t i = ses->selection.count; i-- > 0;) { // Only what the scene has can stay selected.
    if (ses->selection.items[i].id.value) continue;
    memmove(&ses->selection.items[i], &ses->selection.items[i + 1],
            (ses->selection.count - i - 1) * sizeof(ses_item));
    ses->selection.count--;
  }
  spfx_set_paused(ses->app, false);
  spfx_load_scene(ses->app, "");
  ses_selection_update(ses);
  ses->outline++;
}

void ses_play_pause(ses_session *ses, bool paused) {
  if (ses->game.state != SES_PLAYING && ses->game.state != SES_PAUSED) return;
  spfx_set_paused(ses->app, paused);
  ses->game.state = paused ? SES_PAUSED : SES_PLAYING;
}

void ses_play_step(ses_session *ses) {
  if (ses->game.state == SES_PLAYING) ses_play_pause(ses, true);
  if (ses->game.state == SES_PAUSED) spfx_step(ses->app);
}

// A number that changes when what the outline shows of the running game does.
static uint64_t look_of(const spfx_world *world, spfx_entity entity, uint64_t sum) {
  for (; entity.id; entity = spfx_next_sibling(world, entity)) {
    const uint64_t prime = 0x100000001b3u;
    sum = (sum ^ entity.id) * prime;
    sum = (sum ^ spfx_active(world, entity)) * prime;
    for (const char *c = spfx_entity_name(world, entity); *c; c++) sum = (sum ^ (unsigned char)*c) * prime;
    sum = look_of(world, spfx_first_child(world, entity), sum);
    sum = (sum ^ 1) * prime;
  }
  return sum;
}

void ses_play_update(ses_session *ses) {
  ses_game *game = &ses->game;
  if (game->state == SES_STARTING) {
    spfx_id now = spfx_current_scene(ses->app);
    if (game->wanted) {
      if (!now.value) load(ses);
    } else if (now.value == ses->scene.value) {
      game->state = SES_PLAYING;
      game->started = game->sampled = spfx_time(ses->app);
      ses->outline++;
      size_t index = 0;
      follow(ses, spfx_first_child(spfx_app_world(ses->app), (spfx_entity){0}), &index);
    } else {
      const void *blob;
      size_t size;
      if (ses->source->get(ses->source->user, ses->scene, &blob, &size) == SPFX_LOAD_FAILED) {
        ses_play_stop(ses);
        ses_say(ses, SPFX_ERROR, "editor.play", "Look at the other problems first.",
                "The scene could not be started.");
      }
    }
  }
  if (!ses_running(ses)) return;
  spfx_world *world = spfx_app_world(ses->app);
  spfx_tune_update(ses->inspector, world);
  spfx_entity first = spfx_first_child(world, (spfx_entity){0});
  double now = spfx_time(ses->app);
  if (now != game->sampled) {
    game->sampled = now;
    size_t index = 0;
    follow(ses, first, &index);
  }
  uint64_t look = look_of(world, first, 0xcbf29ce484222325u);
  if (look != game->look) ses->outline++;
  game->look = look;
}
