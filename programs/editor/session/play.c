// Playing a copy of the scene in the app's own world, and the trails that things leave there.
//
// The documents are cooked and loaded like any scene. From then on the game has nothing that leads back to
// them, so whatever it does is gone with it.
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

const spfx_world *ses_game_world(const ses_session *ses) {
  bool placed = ses->game.state == SES_STARTING && !ses->game.wanted &&
                spfx_current_scene(ses->app).value == ses->scene.value;
  return placed || ses_running(ses) ? spfx_app_world(ses->app) : NULL;
}

bool ses_can_edit(ses_session *ses) {
  if (ses_playing(ses)) return false;
  ses_settle(ses);
  return true;
}

// ---- Trails ----

void ses_trails_free(ses_session *ses, ses_trails *trails) {
  for (size_t i = 0; i < trails->count; i++)
    ses_release(ses->allocator, trails->items[i].points, SES_TRAIL_POINTS * sizeof(*trails->items[i].points));
  SES_FREE(ses->allocator, trails);
}

// Where the trail of a thing is, or where it would go. A game may have any number of things, so this must not
// go through them one by one.
static size_t place_of(const ses_trails *trails, ses_item item) {
  uint64_t wanted = item.id.value ? item.id.value : item.entity.id;
  size_t low = 0, high = trails->count;
  while (low < high) {
    size_t middle = low + (high - low) / 2;
    ses_item other = trails->items[middle].item;
    bool before = !other.id.value != !item.id.value
                      ? !other.id.value // Things the game made come first.
                      : (other.id.value ? other.id.value : other.entity.id) < wanted;
    if (before)
      low = middle + 1;
    else
      high = middle;
  }
  return low;
}

static ses_trail *trail_of(const ses_trails *trails, ses_item item) {
  size_t at = place_of(trails, item);
  return at < trails->count && ses_same(trails->items[at].item, item) ? &trails->items[at] : NULL;
}

// Takes back the places of things the game made and removed again: nothing can show their trails any more.
static void forget_gone(ses_session *ses, ses_trails *trails) {
  const spfx_world *world = spfx_app_world(ses->app);
  size_t kept = 0;
  for (size_t i = 0; i < trails->count; i++) {
    ses_trail *trail = &trails->items[i];
    if (trail->item.id.value || spfx_alive(world, trail->item.entity))
      trails->items[kept++] = *trail;
    else
      ses_release(ses->allocator, trail->points, SES_TRAIL_POINTS * sizeof(*trail->points));
  }
  trails->count = kept;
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

// `looked` is set once a walk has looked for places to take back, which is enough for one.
static void follow(ses_session *ses, spfx_entity entity, bool *looked) {
  const spfx_world *world = spfx_app_world(ses->app);
  ses_trails *run = &ses->game.runs[0];
  for (; entity.id; entity = spfx_next_sibling(world, entity)) {
    ses_item item = ses_item_of(ses, entity);
    ses_trail *trail = trail_of(run, item);
    spfx_vec3 at = spfx_world_position(world, entity);
    if (!trail && run->count >= SES_TRAIL_THINGS && !*looked) {
      forget_gone(ses, run);
      *looked = true;
    }
    if (!trail && run->count < SES_TRAIL_THINGS) {
      size_t place = place_of(run, item);
      SES_ROOM(ses->allocator, run, run->count + 1);
      memmove(&run->items[place + 1], &run->items[place], (run->count - place) * sizeof(ses_trail));
      run->count++;
      trail = &run->items[place];
      *trail = (ses_trail){.item = item, .seen = entity, .still = at};
    }
    if (trail) {
      if (trail->seen.id != entity.id) { // The scene began again: a line from the old place would be a lie.
        trail->seen = entity;
        trail->first = trail->count = 0;
        trail->still = at;
      }
      add_point(ses, trail, at);
    }
    follow(ses, spfx_first_child(world, entity), looked);
  }
}

size_t ses_view_trail(ses_session *ses, int run, spfx_vec2 *out, size_t max) {
  size_t chosen, count = 0;
  if (run < 0 || run > 1) return 0;
  ses_item *items = ses_chosen(ses, &chosen);
  if (!chosen) return 0;
  const ses_trail *trail = trail_of(&ses->game.runs[run], items[chosen - 1]);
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
  ses_say(ses, SPFX_ERROR, "editor.play", "Look at the other problems first.",
          "The scene could not be started.");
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
  ses_problems_new_play(ses);
  ses->game.minute = ses_minute_now();
  ses_trails_free(ses, &ses->game.runs[1]);
  ses->game.runs[1] = ses->game.runs[0];
  ses->game.runs[0] = (ses_trails){0};
  ses->game.state = SES_STARTING;
  ses_changed(ses, true, true);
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
  ses_changed(ses, true, true);
}

void ses_play_pause(ses_session *ses, bool paused) {
  if (ses->game.state != SES_PLAYING && ses->game.state != SES_PAUSED) return;
  spfx_set_paused(ses->app, paused);
  ses->game.state = paused ? SES_PAUSED : SES_PLAYING;
  ses_changed(ses, false, false);
}

void ses_play_step(ses_session *ses) {
  if (ses->game.state == SES_PLAYING) ses_play_pause(ses, true);
  if (ses->game.state == SES_PAUSED) spfx_step(ses->app);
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
      ses_changed(ses, true, true);
      bool looked = false;
      follow(ses, spfx_first_child(spfx_app_world(ses->app), (spfx_entity){0}), &looked);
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
    bool looked = false;
    follow(ses, first, &looked);
    ses_changed(ses, false, false); // A tick may change any value.
  }
  // A script may rename or switch anything, also in a frame without a tick, so the rows are looked at.
  uint64_t rows = ses->outline;
  ses->tree_stale = true;
  if (ses_outline_version(ses) != rows) ses_changed(ses, false, false);
}

double ses_play_time(const ses_session *ses) {
  return ses_running(ses) ? spfx_time(ses->app) - ses->game.started : 0;
}

int ses_played_at(const ses_session *ses) {
  return ses->game.minute;
}
