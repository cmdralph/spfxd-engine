#include "view_editor/switch.h"

#include <math.h>
#include <stdio.h>

spfx_rect card_at(desk *d) {
  spfx_rect r = {0};
  CHECK(desk_find(d, "card", &r));
  return r;
}

seen seen_now(desk *d) {
  const look *l = d->look;
  seen s = {.lens = ses_lens_edit(d->ses), .zoom = ses_view_zoom(d->ses)};
  if (l->way == LOOK_CANVAS && l->chosen_count && !l->sides.sheet && !l->sides.right) s.card = card_at(d);
  return s;
}

void switch_to(desk *d, look_way way) {
  look_set_way(d->look, way);
  desk_frames(d, 40);
}

bool touches_it(desk *d) {
  spfx_rect card = card_at(d), thing = {0};
  CHECK(look_chosen_rect(d->look, &thing));
  return card.x < thing.x + thing.w + 8 && thing.x < card.x + card.w + 8 && card.y < thing.y + thing.h + 8 &&
         thing.y < card.y + card.h + 8;
}

float middle_of(desk *d) {
  return ses_lens_edit(d->ses).position.x;
}

bool check_same_view(desk *d, const seen *before, const char *what) {
  seen now = seen_now(d);
  const ses_lens *a = &before->lens, *b = &now.lens;
  float away = spfx_vec3_distance(a->position, b->position),
        turned = spfx_vec3_distance(a->forward, b->forward);
  if (away > a->height * 1e-4f || turned > 1e-5f || fabsf(b->height - a->height) > a->height * 1e-4f) {
    test_fail(__FILE__, __LINE__, "%s, %s: the view moved by %.3f m, and shows %.3f m instead of %.3f",
              desk_way_names[d->look->way], what, (double)away, (double)b->height, (double)a->height);
    return false;
  }
  if (fabsf(now.card.x - before->card.x) + fabsf(now.card.y - before->card.y) > 0.5f) {
    test_fail(__FILE__, __LINE__, "%s, %s: the card went from %.0f, %.0f to %.0f, %.0f",
              desk_way_names[d->look->way], what, (double)before->card.x, (double)before->card.y,
              (double)now.card.x, (double)now.card.y);
    return false;
  }
  return true;
}

bool check_round_trips(desk *d, const char *what) {
  seen before = seen_now(d);
  look_way way = d->look->way;
  for (int by = 1; by < LOOK_WAYS; by++) {
    char how[128];
    look_way other = (look_way)((way + by) % LOOK_WAYS);
    snprintf(how, sizeof(how), "%s, back from %s", what, desk_way_names[other]);
    switch_to(d, other);
    switch_to(d, way);
    if (!check_same_view(d, &before, how)) return false;
  }
  return true;
}
