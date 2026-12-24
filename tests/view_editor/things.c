#include "view_editor/things.h"

#include "session/internal.h"

#include <stdio.h>

// How much of a thing lies in the part of the scene that nothing covers, from 0 to 1.
float free_share(desk *d, const char *name) {
  const ses_item item = desk_item(d, name);
  const ses_pose pose = ses_view_pose(d->ses);
  ses_measure m;
  bool any =
      ses_view_measure(d->ses, &item, &pose, look_scene_pixels(d->look), look_free_pixels(d->look), &m);
  return any && m.area > 0 ? m.inside / m.area : 0;
}

// One hundredth is left for the rounding of outlines.
bool check_whole(desk *d, const char *name, const char *when) {
  const float part = free_share(d, name);
  if (part > 0.99f) return true;
  test_fail(__FILE__, __LINE__, "%s, %s, %d x %d, %s: %.0f %% of %s is in view",
            ses_view_get_mode(d->ses) == SES_VIEW_3D ? "3D" : "2D", desk_way_names[d->look->way], d->width,
            d->height, when, (double)(100 * part), name);
  return false;
}

// Where a thing is on the screen, in pixels, which are points here.
spfx_rect on_screen(desk *d, const char *name) {
  const ses_item item = desk_item(d, name);
  const ses_pose pose = ses_view_pose(d->ses);
  const spfx_rect view = look_scene_pixels(d->look);
  ses_measure m = {0};
  CHECK(ses_view_measure(d->ses, &item, &pose, view, view, &m));
  return m.bounds;
}

void choose_both(desk *d, const char *const names[], int count) {
  desk_select(d, names[0]);
  for (int i = 1; i < count; i++) ses_select_item(d->ses, desk_item(d, names[i]), SES_SELECT_TOGGLE);
  spfx_ui_invalidate(d->look->ui, d->look->screen); // Or the card would still be about the first one.
  desk_frames(d, 4);
}

void click_under_the_fox(desk *d) {
  const spfx_rect fox = on_screen(d, "Fox");
  desk_click(d, fox.x + fox.w / 2, fox.y + fox.h + 25);
  desk_frames(d, 40);
}

void put_thing(desk *d, const char *name, float x, float y, float z) {
  char at[96];
  snprintf(at, sizeof(at), "[%f, %f, %f]", (double)x, (double)y, (double)z);
  CHECK(spfx_doc_set(d->ses->store, ses_at(d->ses, desk_item(d, name).id), "transform.position", at));
  desk_frames(d, 4);
}
