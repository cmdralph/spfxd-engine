// Long random sequences of everything a person can do. Whatever happens, the edited world is the one a fresh
// session shows, and undoing it all gives back the first text.
#include "support.h"

#include <spfx/camera.h>
#include <spfx/light.h>
#include <spfx/sprite.h>
#include <stdlib.h>

#define MOST_THINGS 64
#define STEPS       400

static uint32_t next(uint64_t *seed, uint32_t below) {
  *seed ^= *seed << 13;
  *seed ^= *seed >> 7;
  *seed ^= *seed << 17;
  return (uint32_t)(*seed >> 32) % below;
}

static size_t gather(ses_session *ses, ses_item parent, ses_item *out, size_t count) {
  ses_row rows[MOST_THINGS];
  size_t found = ses_children(ses, parent, rows, MOST_THINGS);
  if (found > MOST_THINGS) found = MOST_THINGS;
  for (size_t i = 0; i < found && count < MOST_THINGS; i++) {
    out[count++] = rows[i].item;
    if (rows[i].has_children) count = gather(ses, rows[i].item, out, count);
  }
  return count;
}

static ses_pointer some_pointer(uint64_t *seed) {
  ses_pointer p = at_pixel((float)next(seed, 900) - 50, (float)next(seed, 700) - 50);
  uint32_t button = next(seed, 8);
  p.button = button == 0 ? SPFX_BUTTON_MIDDLE : button == 1 ? SPFX_BUTTON_RIGHT : SPFX_BUTTON_LEFT;
  p.shift = next(seed, 4) == 0;
  p.command = next(seed, 4) == 0;
  p.alt = next(seed, 8) == 0;
  return p;
}

static void change_property(rig *r, uint64_t *seed) {
  static const char *const keys[] = {"transform.position", "transform.rotation", "transform.scale",
                                     "sprite.offset", "light.color"};
  spfx_property p;
  if (!property_of(r, keys[next(seed, 5)], &p)) return;
  float v[4];
  for (int i = 0; i < 4; i++) v[i] = (float)next(seed, 9) * 0.25f;
  uint32_t how = next(seed, 8);
  if (how == 0)
    ses_property_reset(r->ses, &p);
  else if (how == 1)
    ses_property_set(r->ses, &p, NULL, SES_EDIT_CANCEL);
  else
    ses_property_set_parts(r->ses, &p, v, next(seed, 2) ? SES_WHOLE : next(seed, 16),
                           how < 5 ? SES_EDIT_LIVE : SES_EDIT_DONE);
}

static void do_something(rig *r, uint64_t *seed, ses_pointer *held) {
  static const char *const kinds[] = {"empty", "sprite", "light", "sun", "camera", ("@" STONE), ("@" KNIGHT)};
  static const char *const names[] = {"Fox", "Oak 2", "A \"b\"", "x"};
  static const char *const components[] = {"light", "sprite", "camera", ("script:" WALKER)};
  static const spfx_type types[] = {SPFX_TYPE_LIGHT, SPFX_TYPE_SPRITE, SPFX_TYPE_CAMERA};
  ses_session *ses = r->ses;
  ses_item items[MOST_THINGS + 1] = {0};
  size_t count = gather(ses, (ses_item){0}, items, 0);
  ses_item one = items[next(seed, (uint32_t)count + 1)], two = items[next(seed, (uint32_t)count + 1)];
  spfx_vec2 pixel = {(float)next(seed, 800), (float)next(seed, 600)};
  switch (next(seed, 24)) {
  case 0:
    if (count < MOST_THINGS / 2) ses_create(ses, kinds[next(seed, 7)], one, &pixel);
    break;
  case 1: ses_rename(ses, one, names[next(seed, 4)]); break;
  case 2:
  case 3:
    ses_move_item(ses, one, two, next(seed, 2) ? (ses_item){0} : (ses_item){.id = SPFX_DOC_FIRST});
    break;
  case 4: ses_move_item(ses, one, (ses_item){0}, two); break;
  case 5:
    if (next(seed, 3) == 0) ses_delete_selection(ses);
    break;
  case 6:
    if (count < MOST_THINGS / 2) ses_duplicate_selection(ses);
    break;
  case 7:
  case 8: ses_select_item(ses, one, (ses_select)next(seed, 3)); break;
  case 9:
  case 10:
  case 11: change_property(r, seed); break;
  case 12: ses_add_component(ses, components[next(seed, 4)]); break;
  case 13: ses_remove_component(ses, types[next(seed, 3)]); break;
  case 14:
    *held = some_pointer(seed);
    ses_view_press(ses, held);
    break;
  case 15:
  case 16:
  case 17: {
    int button = held->button;
    *held = some_pointer(seed);
    held->button = button;
    ses_view_move(ses, held);
    break;
  }
  case 18: ses_view_release(ses, held); break;
  case 19:
    if (next(seed, 3) == 0) ses_view_cancel(ses);
    break;
  case 20: ses_undo(ses); break;
  case 21: ses_redo(ses); break;
  case 22: ses_view_nudge(ses, (int)next(seed, 3) - 1, (int)next(seed, 3) - 1, next(seed, 2)); break;
  case 23:
    ses_view_set_snap(ses, next(seed, 2) ? 0.5f : 0);
    ses_view_set_mode(ses, (ses_view_mode)next(seed, 2));
    ses_view_set_zoom(ses, 0.5f + (float)next(seed, 4) * 0.5f);
    ses_view_frame(ses, (spfx_rect){0}, true, next(seed, 2) ? 0.2f : 0);
    ses_update(ses, 0.016f);
    break;
  }
}

static void run(uint64_t seed) {
  rig r;
  rig_start(&r, "random");
  char *first = scene_text(&r);
  ses_pointer held = at_pixel(0, 0);
  uint64_t state = seed;
  for (int i = 0; i < STEPS; i++) {
    do_something(&r, &state, &held);
    if (i % 20 == 0 && !spfx_doc_step_open(r.ses->store)) {
      char after[64];
      snprintf(after, sizeof(after), "step %d of seed %llu", i, (unsigned long long)seed);
      CHECK_FRESH(&r, after);
    }
  }
  ses_view_cancel(r.ses);
  ses_settle(r.ses);
  // Saved and opened again, it is the same scene.
  char *last = scene_text(&r);
  CHECK(ses_save(r.ses));
  CHECK(!ses_unsaved(r.ses));
  rig other = {0};
  memcpy(other.root, r.root, sizeof(r.root));
  snprintf(other.user, sizeof(other.user), "%s-other", r.user);
  rig_open(&other);
  char *opened = scene_text(&other);
  CHECK_STR(opened, last);
  free(opened);
  rig_close(&other);
  int steps = 0; // What had been undone before stays undone below.
  for (; ses_undo_label(r.ses); steps++) CHECK(ses_undo(r.ses));
  char *back = scene_text(&r);
  CHECK_STR(back, first);
  CHECK_FRESH(&r, "undoing everything");
  for (; steps; steps--) CHECK(ses_redo(r.ses));
  free(back);
  back = scene_text(&r);
  CHECK_STR(back, last);
  CHECK_FRESH(&r, "redoing everything");
  free(back);
  free(last);
  free(first);
  rig_end(&r);
}

TEST(random_work_leaves_the_same_scene_as_a_fresh_session) {
  for (uint64_t seed = 1; seed <= 12; seed++) run(seed * 0x9e3779b97f4a7c15u);
}
