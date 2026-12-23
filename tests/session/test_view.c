// The viewport: its camera, what is under the pointer, and dragging.
#include "support.h"

#include <SDL3/SDL.h>
#include <stdlib.h>

static spfx_vec2 pixel_of(rig *r, spfx_vec3 place) {
  spfx_vec2 out = {NAN, NAN};
  ses_view_to_pixel(r->ses, place, &out);
  return out;
}

#define CHECK_PIXEL(actual, x_, y_, tolerance)                                                               \
  do {                                                                                                       \
    spfx_vec2 v_ = (actual);                                                                                 \
    if (!(fabsf(v_.x - (float)(x_)) <= (float)(tolerance) &&                                                 \
          fabsf(v_.y - (float)(y_)) <= (float)(tolerance)))                                                  \
      test_fail(__FILE__, __LINE__, "%s is (%g, %g), expected (%g, %g)", #actual, (double)v_.x,              \
                (double)v_.y, (double)(x_), (double)(y_));                                                   \
  } while (0)

// The place of the world under a pixel, on the ground in 3D.
static spfx_vec3 under(rig *r, spfx_vec2 pixel) {
  ses_lens lens = ses_lens_now(r->ses);
  spfx_vec3 out = {NAN, NAN, NAN};
  ses_lens_on_plane(&lens, pixel, SPFX_VEC3(0, 0, 0), lens.flat ? SPFX_VEC3(0, 0, 1) : SPFX_VEC3(0, 1, 0),
                    &out);
  return out;
}

// ---- The camera ----

TEST(places_and_pixels_belong_together) {
  rig r;
  rig_start(&r, "pixels");
  CHECK_PIXEL(pixel_of(&r, SPFX_VEC3(0, 0, 0)), 400, 300, 1e-3);
  CHECK_PIXEL(pixel_of(&r, SPFX_VEC3(2, 1, 0)), 464, 268, 1e-3);
  r.ses->view.scale = 2; // A sharper display shows the same points with more pixels.
  CHECK_PIXEL(pixel_of(&r, SPFX_VEC3(2, 1, 0)), 528, 236, 1e-3);
  CHECK_NEAR(ses_view_zoom(r.ses), 1, 1e-6);
  rig_end(&r);
}

TEST(zooming_keeps_what_is_under_the_pointer) {
  rig r;
  rig_start(&r, "zoom");
  for (int mode = 0; mode < 2; mode++) {
    ses_view_set_mode(r.ses, (ses_view_mode)mode);
    ses_pointer p = at_pixel(200, 450);
    p.command = mode == 0;
    spfx_vec3 before = under(&r, p.position);
    float zoom = ses_view_zoom(r.ses);
    // Pinching acts at once.
    ses_view_scroll(r.ses, &p, SPFX_VEC2(0, 0), 0.25f);
    CHECK_NEAR(ses_view_zoom(r.ses) / zoom, 1.25, 1e-3);
    if (mode == 0) CHECK_VEC3(under(&r, p.position), before.x, before.y, before.z, 1e-3);
    // A wheel glides, and stays on its place all the way.
    ses_view_scroll(r.ses, &p, SPFX_VEC2(0, 200), 0); // One doubling.
    CHECK(ses_busy(r.ses));
    for (int i = 0; i < 100; i++) {
      ses_update(r.ses, 1.0f / 60);
      if (mode == 0) CHECK_VEC3(under(&r, p.position), before.x, before.y, before.z, 1e-3);
    }
    CHECK(!ses_busy(r.ses));
    CHECK_NEAR(ses_view_zoom(r.ses) / zoom, 2.5, 1e-2);
    ses_view_set_zoom(r.ses, 1);
    CHECK_NEAR(ses_view_zoom(r.ses), 1, 1e-4);
  }
  ses_view_set_mode(r.ses, SES_VIEW_2D);
  ses_view_set_zoom(r.ses, 1e9f);
  CHECK_NEAR(ses_view_zoom(r.ses), ses_view_feel(r.ses)->zoom_max, 1e-3);
  ses_view_set_zoom(r.ses, 1e-9f);
  CHECK_NEAR(ses_view_zoom(r.ses), ses_view_feel(r.ses)->zoom_min, 1e-6);
  ses_view_set_zoom(r.ses, NAN);
  ses_view_set_zoom(r.ses, -1);
  CHECK_NEAR(ses_view_zoom(r.ses), ses_view_feel(r.ses)->zoom_min, 1e-6);
  rig_end(&r);
}

TEST(camera_moves_are_the_same_at_any_frame_rate) {
  static const int rates[] = {30, 60, 144, 500};
  ses_pose halfway[4], end[4];
  for (int i = 0; i < 4; i++) {
    rig r;
    rig_start(&r, "rate");
    ses_pointer p = at_pixel(600, 100);
    p.command = true;
    ses_view_scroll(r.ses, &p, SPFX_VEC2(0, 300), 0);
    for (int k = 0; k < rates[i] / 10; k++) ses_update(r.ses, 1.0f / (float)rates[i]); // A tenth of a second.
    halfway[i] = r.ses->view.pose;
    for (int k = 0; k < rates[i]; k++) ses_update(r.ses, 1.0f / (float)rates[i]);
    ses_view_frame(r.ses, (spfx_rect){0}, true, 0.5f);
    CHECK(ses_busy(r.ses));
    for (int k = 0; k < rates[i]; k++) ses_update(r.ses, 1.0f / (float)rates[i]);
    CHECK(!ses_busy(r.ses));
    end[i] = r.ses->view.pose;
    rig_end(&r);
  }
  for (int i = 1; i < 4; i++) {
    // 144 frames don't divide into tenths, so a few thousandths of a second lie between them.
    CHECK_NEAR(halfway[i].zoom / halfway[0].zoom, 1, 0.02);
    CHECK_NEAR(end[i].zoom, end[0].zoom, 1e-4);
    CHECK_NEAR(end[i].center.x, end[0].center.x, 1e-4);
  }
}

TEST(scrolling_pans) {
  rig r;
  rig_start(&r, "scroll");
  ses_pointer p = at_pixel(400, 300);
  ses_view_scroll(r.ses, &p, SPFX_VEC2(10, 20), 0);
  CHECK_PIXEL(pixel_of(&r, SPFX_VEC3(0, 0, 0)), 410, 320, 1e-2);
  p.shift = true; // A wheel that turns one way pans sideways.
  ses_view_scroll(r.ses, &p, SPFX_VEC2(0, 20), 0);
  CHECK_PIXEL(pixel_of(&r, SPFX_VEC3(0, 0, 0)), 430, 320, 1e-2);
  ses_view_scroll(r.ses, &p, SPFX_VEC2(NAN, 0), 0);
  ses_view_scroll(r.ses, &p, SPFX_VEC2(0, 0), INFINITY);
  CHECK_PIXEL(pixel_of(&r, SPFX_VEC3(0, 0, 0)), 430, 320, 1e-2);
  rig_end(&r);
}

TEST(the_middle_button_pans_and_the_right_one_orbits) {
  rig r;
  rig_start(&r, "look");
  ses_pointer p = at_pixel(400, 300);
  p.button = SPFX_BUTTON_MIDDLE;
  ses_view_press(r.ses, &p);
  p.position = SPFX_VEC2(450, 280);
  CHECK_INT(ses_view_move(r.ses, &p), SES_GRAB_PAN);
  CHECK_PIXEL(pixel_of(&r, SPFX_VEC3(0, 0, 0)), 450, 280, 1e-2); // What was grabbed follows exactly.
  p.position = SPFX_VEC2(300, 200);
  ses_view_release(r.ses, &p);
  CHECK_PIXEL(pixel_of(&r, SPFX_VEC3(0, 0, 0)), 300, 200, 1e-2);
  CHECK_INT(ses_view_move(r.ses, &p) == SES_GRAB_PAN, 0);

  ses_view_set_mode(r.ses, SES_VIEW_3D);
  r.ses->view.pose = (ses_pose){.zoom = 1, .distance = 10, .pitch = -30};
  p = at_pixel(400, 300);
  p.button = SPFX_BUTTON_RIGHT;
  ses_view_press(r.ses, &p);
  p.position = SPFX_VEC2(500, 300);
  CHECK_INT(ses_view_move(r.ses, &p), SES_GRAB_ORBIT);
  CHECK_NEAR(r.ses->view.pose.yaw, -30, 1e-3); // 100 points at 0.3 degrees each.
  p.position = SPFX_VEC2(500, 5000);
  ses_view_move(r.ses, &p);
  CHECK(r.ses->view.pose.pitch >= -90 && r.ses->view.pose.pitch <= 90); // Never over the top.
  ses_view_release(r.ses, &p);
  // The selected thing is what it turns around, wherever it is on the screen.
  select_only(&r, TREES);
  r.ses->view.pose = (ses_pose){.zoom = 1, .distance = 20, .pitch = -30};
  ses_camera_orbit_begin(r.ses);
  spfx_vec3 pivot = r.ses->view.pivot;
  spfx_vec2 seen = pixel_of(&r, pivot);
  for (int i = 0; i < 20; i++) ses_camera_orbit(r.ses, SPFX_VEC2(13, i < 10 ? 5 : -7));
  CHECK_PIXEL(pixel_of(&r, pivot), seen.x, seen.y, 0.1);
  rig_end(&r);
}

TEST(framing_shows_the_selection_beside_the_panels) {
  rig r;
  rig_start(&r, "frame");
  const spfx_rect room = {200, 100, 300, 200};
  for (int mode = 0; mode < 2; mode++) {
    ses_view_set_mode(r.ses, (ses_view_mode)mode);
    select_only(&r, OAK);
    ses_view_frame(r.ses, room, true, 0);
    ses_outline_shape shape = {0};
    CHECK_INT(ses_view_shapes(r.ses, &shape, 1), 1);
    CHECK_NEAR(shape.bounds.x + shape.bounds.w / 2, 350,
               0.5); // Where it is seen: 2D layers have their own view.
    CHECK_NEAR(shape.bounds.y + shape.bounds.h / 2, 200, 0.5);
    CHECK(shape.bounds.x >= room.x && shape.bounds.x + shape.bounds.w <= room.x + room.w);
    CHECK(shape.bounds.y >= room.y && shape.bounds.y + shape.bounds.h <= room.y + room.h);
    float zoom = ses_view_zoom(r.ses);
    // Without zoom, what is inside already doesn't move, and what isn't comes just far enough.
    ses_pose pose = r.ses->view.pose;
    ses_view_frame(r.ses, room, false, 0);
    CHECK(memcmp(&pose, &r.ses->view.pose, sizeof(pose)) == 0);
    select_only(&r, SUN);
    ses_view_frame(r.ses, room, false, 0);
    CHECK_NEAR(ses_view_zoom(r.ses), zoom, 1e-4);
    spfx_vec2 sun = pixel_of(&r, SPFX_VEC3(0, 6, 0));
    CHECK(sun.x >= room.x && sun.x <= room.x + room.w && sun.y >= room.y && sun.y <= room.y + room.h);
  }
  // A model stands in the 3D world itself.
  CHECK(ses_create(r.ses, "@" KNIGHT, (ses_item){0}, NULL));
  ses_view_frame(r.ses, room, true, 0);
  ses_outline_shape knight = {0};
  CHECK_INT(ses_view_shapes(r.ses, &knight, 1), 1);
  CHECK(knight.bounds.x >= room.x && knight.bounds.x + knight.bounds.w <= room.x + room.w);
  CHECK(knight.bounds.y >= room.y && knight.bounds.y + knight.bounds.h <= room.y + room.h);
  // Nothing selected: everything.
  ses_view_set_mode(r.ses, SES_VIEW_2D);
  ses_select_none(r.ses);
  ses_view_frame(r.ses, (spfx_rect){0}, true, 0);
  spfx_vec2 fox = pixel_of(&r, SPFX_VEC3(0, 0, 0)), oak = pixel_of(&r, SPFX_VEC3(5, 2, 0));
  CHECK(fox.x > 0 && fox.x < 800 && oak.x > 0 && oak.x < 800);
  rig_end(&r);
}

TEST(changing_between_2d_and_3d_keeps_the_middle) {
  rig r;
  rig_start(&r, "mode");
  r.ses->view.pose.center = SPFX_VEC2(3, 1);
  r.ses->view.pose.pitch = 0;
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  CHECK_INT(ses_view_get_mode(r.ses), SES_VIEW_3D);
  CHECK_PIXEL(pixel_of(&r, SPFX_VEC3(3, 1, 0)), 400, 300, 0.01);
  CHECK_PIXEL(pixel_of(&r, SPFX_VEC3(4, 1, 0)), 432, 300, 0.01); // As large as before.
  ses_view_set_mode(r.ses, SES_VIEW_2D);
  CHECK_PIXEL(pixel_of(&r, SPFX_VEC3(4, 1, 0)), 432, 300, 0.01);
  rig_end(&r);
}

TEST(feel_values_stay_in_their_range) {
  rig r;
  rig_start(&r, "feel");
  ses_feel *feel = ses_view_feel(r.ses);
  feel->drag_start = 1000;
  feel->zoom_max = NAN;
  feel->field_of_view = -5;
  feel->zoom_settle = -1;
  ses_update(r.ses, 0.01f);
  CHECK_NEAR(feel->drag_start, 32, 0);
  CHECK(feel->zoom_max >= 1);
  CHECK_NEAR(feel->field_of_view, 10, 0);
  CHECK_NEAR(feel->zoom_settle, 0, 0);
  ses_pointer p = at_pixel(400, 300);
  p.command = true;
  ses_view_scroll(r.ses, &p, SPFX_VEC2(0, 200), 0); // Without settling, at once.
  CHECK_NEAR(ses_view_zoom(r.ses), 2, 1e-3);
  CHECK(!ses_busy(r.ses));
  feel->drag_start = 10; // Takes effect with the next press.
  press(&r, 400, 300);
  move(&r, 408, 300);
  CHECK_INT(r.ses->held.hold, SES_HOLD_PRESS);
  move(&r, 412, 300);
  CHECK_INT(r.ses->held.hold, SES_HOLD_MOVE);
  CHECK(ses_view_cancel(r.ses));
  rig_end(&r);
}

// ---- Picking ----

static const char *seen_at(rig *r, float x, float y) {
  move(r, x, y);
  ses_item item = ses_hovered(r->ses);
  return item.entity.id ? name_of(r, item) : "";
}

TEST(finds_what_is_under_the_pointer) {
  rig r;
  rig_start(&r, "pick");
  for (int scale = 1; scale <= 3; scale++) { // On any display, the same place in the world.
    r.ses->view.scale = (float)scale;
    r.ses->view.pose.zoom = 1.0f / (float)scale;
    CHECK_STR(seen_at(&r, 400, 300), "Fox");
    CHECK_STR(seen_at(&r, 385, 315), "Fox");
    CHECK_STR(seen_at(&r, 340, 300), "");
    CHECK_STR(seen_at(&r, 530, 210), "Oak"); // Turned and twice as large through its parent.
    CHECK_STR(seen_at(&r, 590, 330), "Elm");
    CHECK_STR(seen_at(&r, 400, 108), "Sun"); // Only a mark, but it can be hit.
    CHECK_STR(seen_at(&r, 400, 492), "Camera");
  }
  CHECK_STR(seen_at(&r, -10, 300), "");
  CHECK_STR(seen_at(&r, 900, 300), "");
  r.ses->view.scale = 1;
  r.ses->view.pose.zoom = 1;
  CHECK_STR(seen_at(&r, 418, 300), "Fox"); // A little beside it still counts.
  CHECK_STR(seen_at(&r, 424, 300), "");
  rig_end(&r);
}

TEST(pivot_size_turn_and_layers_count_for_picking) {
  rig r;
  rig_start_with(&r, "pick-more",
                 "\n[entity." FOX "]\nname = \"Behind\"\nsprite.size = [4.0, 4.0]\nsprite.layer = 1\n"
                 "\n[entity." OAK "]\nname = \"Front\"\nsprite.size = [1.0, 1.0]\nsprite.layer = 2\n"
                 "\n[entity." ELM "]\nname = \"Last\"\nsprite.size = [2.0, 2.0]\nsprite.layer = 1\n"
                 "\n[entity." TREES "]\nname = \"Thin\"\ntransform.position = [-6.0, 0.0, 0.0]\n"
                 "transform.rotation = [0.0, 0.0, 45.0]\nsprite.size = [4.0, 0.5]\n"
                 "\n[entity." SUN "]\nname = \"Off\"\ntransform.position = [0.0, -5.0, 0.0]\n"
                 "sprite.size = [1.0, 1.0]\nsprite.offset = [3.0, 0.0]\n");
  r.ses->view.pose = (ses_pose){.zoom = 1, .distance = 10};
  CHECK_STR(seen_at(&r, 400, 300), "Front"); // The higher layer.
  CHECK_STR(seen_at(&r, 425, 300), "Last");  // In the same layer, the later one.
  CHECK_STR(seen_at(&r, 455, 300), "Behind");
  CHECK_STR(seen_at(&r, 208 + 40, 300 - 40), "Thin");
  CHECK_STR(seen_at(&r, 208 + 40, 300 + 40), "");
  CHECK_STR(seen_at(&r, 496, 460), "Off");
  CHECK_STR(seen_at(&r, 400, 460), "");
  rig_end(&r);
}

TEST(models_are_found_in_3d) {
  rig r;
  rig_start(&r, "pick-3d");
  CHECK(ses_open_scene(r.ses, id_of(SECOND)));
  rig_ready(&r);
  ses_view_frame(r.ses, (spfx_rect){0}, true, 0);
  CHECK_STR(seen_at(&r, 400, 300), "Knight");
  CHECK_STR(seen_at(&r, 5, 5), "");
  ses_outline_shape shape = {0};
  select_only(&r, FOX);
  CHECK_INT(ses_view_shapes(r.ses, &shape, 1), 1);
  CHECK(shape.selected);
  CHECK(shape.bounds.w > 50 && shape.bounds.h > 50 && shape.bounds.w <= 800 && shape.bounds.h <= 600);
  // Dragged, it keeps to the ground and follows the pointer there.
  spfx_vec3 grabbed;
  CHECK(ses_pick(r.ses, SPFX_VEC2(400, 330), &grabbed).id != 0);
  char *before = scene_text(&r);
  drag(&r, 400, 330, 460, 350);
  spfx_vec3 now = local_of(&r, FOX);
  CHECK_NEAR(now.y, 0, 1e-6);
  CHECK(now.x != 0 && now.z != 0);
  CHECK_PIXEL(pixel_of(&r, spfx_vec3_add(grabbed, now)), 460, 350, 0.5);
  CHECK_UNDO(&r, before, "Move Knight");
  free(before);
  rig_end(&r);
}

// ---- Clicking and rectangles ----

TEST(clicks_select) {
  rig r;
  rig_start(&r, "click");
  click(&r, 400, 300);
  CHECK_STR(only_selected(&r), "Fox");
  click(&r, 560, 236);
  CHECK_STR(only_selected(&r), "Oak");
  ses_pointer p = at_pixel(400, 300);
  p.shift = true;
  ses_view_press(r.ses, &p);
  ses_view_release(r.ses, &p);
  CHECK_INT(ses_selection(r.ses, NULL, 0), 2);
  click(&r, 400, 300); // On one of several, a click leaves only that one.
  CHECK_STR(only_selected(&r), "Fox");
  p.shift = false;
  p.command = true;
  ses_view_press(r.ses, &p);
  ses_view_release(r.ses, &p);
  CHECK_STR(only_selected(&r), "(none)");
  ses_view_press(r.ses, &p);
  ses_view_release(r.ses, &p);
  CHECK_STR(only_selected(&r), "Fox");
  press(&r, 400, 300);
  move(&r, 403, 300); // Too little for a drag.
  release(&r, 403, 300);
  CHECK(ses_undo_label(r.ses) == NULL);
  click(&r, 200, 300);
  CHECK_STR(only_selected(&r), "(none)");
  rig_end(&r);
}

TEST(a_rectangle_selects_what_it_touches) {
  rig r;
  rig_start(&r, "box");
  spfx_rect box;
  press(&r, 540, 200);
  CHECK(!ses_view_box(r.ses, &box));
  CHECK_INT(move(&r, 535, 340), SES_GRAB_ITEM_MOVE); // That was Oak itself.
  CHECK(ses_view_cancel(r.ses));
  press(&r, 610, 200);
  CHECK_INT(move(&r, 580, 340), SES_GRAB_BOX);
  CHECK(ses_view_box(r.ses, &box));
  CHECK_NEAR(box.x, 580, 0);
  CHECK_NEAR(box.w, 30, 0);
  CHECK_INT(ses_selection(r.ses, NULL, 0), 2); // Oak and Elm, while it is drawn.
  move(&r, 600, 340);
  CHECK_INT(ses_selection(r.ses, NULL, 0), 0);
  move(&r, 350, 340);
  release(&r, 350, 340);
  CHECK_INT(ses_selection(r.ses, NULL, 0), 3);
  CHECK(!ses_view_box(r.ses, &box));
  // Given up, the old selection is back.
  select_only(&r, SUN);
  press(&r, 610, 200);
  move(&r, 500, 340);
  CHECK(ses_view_cancel(r.ses));
  CHECK_STR(only_selected(&r), "Sun");
  CHECK(!ses_view_cancel(r.ses));
  // With shift it adds to it.
  ses_pointer p = at_pixel(360, 260);
  p.shift = true;
  ses_view_press(r.ses, &p);
  p.position = SPFX_VEC2(440, 340);
  ses_view_move(r.ses, &p);
  ses_view_release(r.ses, &p);
  CHECK_INT(ses_selection(r.ses, NULL, 0), 2);
  CHECK(ses_undo_label(r.ses) == NULL); // Selecting is no step.
  rig_end(&r);
}

TEST(a_backdrop_counts_as_empty_space) {
  rig r;
  rig_start_with(&r, "backdrop",
                 "\n[entity." OAK "]\nname = \"Sky\"\nsprite.size = [100.0, 100.0]\nsprite.layer = -5\n"
                 "\n[entity." FOX "]\nname = \"Fox\"\nsprite.size = [1.0, 1.0]\n");
  r.ses->view.pose = (ses_pose){.zoom = 1, .distance = 10};
  drag(&r, 300, 200, 500, 400);
  CHECK_VEC3(local_of(&r, OAK), 0, 0, 0, 0);
  CHECK_STR(only_selected(&r), "Fox");
  click(&r, 200, 200);
  CHECK_STR(only_selected(&r), "Sky");
  drag(&r, 200, 200, 232, 200); // Selected, it can be moved like anything else.
  CHECK_VEC3(local_of(&r, OAK), 1, 0, 0, 1e-4);
  rig_end(&r);
}

// ---- Dragging ----

TEST(a_child_follows_the_pointer_exactly) {
  rig r;
  rig_start(&r, "drag-child");
  char *before = scene_text(&r);
  for (int scale = 1; scale <= 2; scale++) {
    r.ses->view.scale = (float)scale;
    r.ses->view.pose.zoom = 1.0f / (float)scale;
    press(&r, 570, 226);
    static const float path[][2] = {{590, 220}, {300, 100}, {-50, 700}, {613, 177}};
    for (int i = 0; i < 4; i++) {
      move(&r, path[i][0], path[i][1]);
      ses_update(r.ses, 0.016f);
      // Its middle was grabbed 10 pixels to the lower left.
      CHECK_PIXEL(pixel_of(&r, world_of(&r, OAK)), path[i][0] - 10, path[i][1] + 10, 0.1);
      CHECK_FRESH(&r, "a drag in progress");
    }
    release(&r, 613, 177);
    CHECK_VEC3(world_of(&r, ELM), 5, 0, 0, 1e-4); // Its neighbour stays.
    CHECK_UNDO(&r, before, "Move Oak");
    CHECK(ses_undo(r.ses));
  }
  free(before);
  rig_end(&r);
}

TEST(a_drag_moves_all_that_is_selected) {
  rig r;
  rig_start(&r, "drag-all");
  char *before = scene_text(&r);
  select_only(&r, FOX);
  select_also(&r, TREES);
  select_also(&r, OAK); // Moves with its parent and not a second time by itself.
  drag(&r, 400, 300, 464, 268);
  CHECK_VEC3(world_of(&r, FOX), 2, 1, 0, 1e-3);
  CHECK_VEC3(world_of(&r, TREES), 7, 1, 0, 1e-3);
  CHECK_VEC3(world_of(&r, OAK), 7, 3, 0, 1e-3);
  CHECK_INT(ses_selection(r.ses, NULL, 0), 3);
  CHECK_UNDO(&r, before, "Move 2 things");
  CHECK(ses_undo(r.ses));
  // Pressed without shift, something that isn't selected is dragged alone.
  select_only(&r, OAK);
  drag(&r, 400, 300, 464, 300);
  CHECK_VEC3(world_of(&r, OAK), 5, 2, 0, 1e-4);
  CHECK_VEC3(world_of(&r, FOX), 2, 0, 0, 1e-3);
  free(before);
  rig_end(&r);
}

TEST(a_cancelled_drag_leaves_nothing) {
  rig r;
  rig_start(&r, "drag-cancel");
  char *before = scene_text(&r);
  press(&r, 560, 236);
  move(&r, 100, 100);
  move(&r, 200, 100);
  CHECK(ses_view_cancel(r.ses));
  char *after = scene_text(&r);
  CHECK_STR(after, before);
  free(after);
  CHECK(!ses_unsaved(r.ses));
  CHECK(ses_undo_label(r.ses) == NULL);
  CHECK(!spfx_doc_step_open(r.ses->store));
  release(&r, 200, 100); // The button comes up later.
  CHECK(ses_undo_label(r.ses) == NULL);
  // Undo during a drag gives it up as well.
  press(&r, 400, 300);
  move(&r, 500, 300);
  CHECK(ses_undo(r.ses));
  move(&r, 600, 300);
  release(&r, 600, 300);
  after = scene_text(&r);
  CHECK_STR(after, before);
  free(after);
  // Back where it began is no step either.
  press(&r, 400, 300);
  move(&r, 500, 300);
  move(&r, 400, 300);
  release(&r, 400, 300);
  CHECK(ses_undo_label(r.ses) == NULL);
  free(before);
  rig_end(&r);
}

TEST(snapping_goes_to_the_grid) {
  rig r;
  rig_start(&r, "snap");
  ses_view_set_snap(r.ses, 0.5f);
  CHECK_NEAR(ses_view_snap(r.ses), 0.5, 0);
  drag(&r, 400, 300, 425, 283); // 0.78 to the right and 0.53 up.
  CHECK_VEC3(local_of(&r, FOX), 1, 0.5, 0, 0);
  ses_pointer p = at_pixel(432, 284);
  ses_view_press(r.ses, &p);
  p.command = true; // Turns it off while held.
  p.position = SPFX_VEC2(441, 284);
  ses_view_move(r.ses, &p);
  ses_view_release(r.ses, &p);
  CHECK_VEC3(local_of(&r, FOX), 1.281, 0.5, 0, 4e-3);
  // The child of a turned parent lands on the grid of the world.
  drag(&r, 560, 236, 571, 236);
  CHECK_VEC3(world_of(&r, OAK), 5.5, 2, 0, 1e-3);
  ses_view_set_snap(r.ses, -3);
  CHECK_NEAR(ses_view_snap(r.ses), 0, 0);
  rig_end(&r);
}

TEST(shift_keeps_to_one_direction) {
  rig r;
  rig_start(&r, "shift");
  ses_pointer p = at_pixel(400, 300);
  ses_view_press(r.ses, &p);
  p.shift = true;
  p.position = SPFX_VEC2(464, 280);
  ses_view_move(r.ses, &p);
  CHECK_VEC3(local_of(&r, FOX), 2, 0, 0, 1e-3);
  p.position = SPFX_VEC2(420, 204);
  ses_view_move(r.ses, &p);
  CHECK_VEC3(local_of(&r, FOX), 0, 3, 0, 1e-3);
  ses_view_release(r.ses, &p);
  rig_end(&r);
}

TEST(handles_move_along_one_axis) {
  rig r;
  rig_start(&r, "axes");
  spfx_vec2 origin, ends[3];
  select_only(&r, FOX);
  CHECK(!ses_view_axes(r.ses, &origin, ends)); // Off until asked for.
  ses_view_show_axes(r.ses, true);
  CHECK(ses_view_axes(r.ses, &origin, ends));
  CHECK_PIXEL(origin, 400, 300, 1e-3);
  CHECK_PIXEL(ends[0], 472, 300, 1e-2);
  CHECK_PIXEL(ends[1], 400, 228, 1e-2);
  CHECK_INT(move(&r, 460, 300), SES_GRAB_AXIS_X);
  drag(&r, 460, 300, 524, 200);
  CHECK_VEC3(local_of(&r, FOX), 2, 0, 0, 1e-3);
  CHECK_STR(ses_undo_label(r.ses), "Move Fox");
  // In 3D the upright one leaves the ground.
  ses_view_set_mode(r.ses, SES_VIEW_3D);
  CHECK(ses_view_axes(r.ses, &origin, ends));
  spfx_vec2 grab = spfx_vec2_add(origin, spfx_vec2_scale(spfx_vec2_sub(ends[1], origin), 0.8f));
  drag(&r, grab.x, grab.y, grab.x, grab.y - 50);
  spfx_vec3 now = local_of(&r, FOX);
  CHECK(now.y > 0.1f);
  CHECK_NEAR(now.x, 2, 1e-3);
  CHECK_NEAR(now.z, 0, 1e-6);
  ses_select_none(r.ses);
  CHECK(!ses_view_axes(r.ses, &origin, ends));
  rig_end(&r);
}

TEST(arrow_keys_nudge) {
  rig r;
  rig_start(&r, "nudge");
  char *before = scene_text(&r);
  ses_view_nudge(r.ses, 1, 0, false); // Nothing is selected.
  CHECK(ses_undo_label(r.ses) == NULL);
  select_only(&r, FOX);
  ses_view_nudge(r.ses, 1, 0, false);
  CHECK_VEC3(local_of(&r, FOX), 1 / UNIT, 0, 0, 1e-5); // One pixel of the picture.
  ses_view_nudge(r.ses, 0, 1, true);
  CHECK_VEC3(local_of(&r, FOX), 1 / UNIT, 10 / UNIT, 0, 1e-5);
  CHECK_UNDO(&r, before, "Move Fox"); // Pressed quickly, they are one step.
  CHECK(ses_undo(r.ses));
  ses_view_set_snap(r.ses, 1);
  select_only(&r, OAK);
  ses_view_nudge(r.ses, -1, 0, false);
  CHECK_VEC3(world_of(&r, OAK), 4, 2, 0, 1e-3); // Left on the screen, whatever way its parent is turned.
  free(before);
  rig_end(&r);
}

TEST(outlines_lie_around_things) {
  rig r;
  rig_start(&r, "shapes");
  CHECK_INT(ses_view_shapes(r.ses, NULL, 0), 0);
  ses_outline_shape shapes[3];
  select_only(&r, TREES);
  ses_set_hovered(r.ses, item_of(FOX));
  CHECK_INT(ses_view_shapes(r.ses, shapes, 3), 2);
  CHECK(shapes[0].selected && !shapes[0].hovered);
  CHECK_NEAR(shapes[0].bounds.x, 528, 0.1); // Around both of its children.
  CHECK_NEAR(shapes[0].bounds.y, 204, 0.1);
  CHECK_NEAR(shapes[0].bounds.w, 64, 0.1);
  CHECK_NEAR(shapes[0].bounds.h, 128, 0.1);
  CHECK(!shapes[1].selected && shapes[1].hovered);
  CHECK_PIXEL(shapes[1].corner[0], 384, 284, 0.1);
  CHECK_PIXEL(shapes[1].corner[2], 416, 316, 0.1);
  ses_set_hovered(r.ses, item_of(TREES)); // Selected and hovered is one outline.
  CHECK_INT(ses_view_shapes(r.ses, shapes, 3), 1);
  CHECK(shapes[0].hovered);
  rig_end(&r);
}

// ---- The scene's own camera, marks and the player ----

TEST(a_scene_opens_at_what_its_camera_sees) {
  rig r;
  rig_start_with(&r, "first-look",
                 "\n[entity." FOX "]\nname = \"Fox\"\nsprite.image = \"@" STONE " art/stone.png\"\n"
                 "\n[entity." OAK "]\nname = \"Far away\"\ntransform.position = [500.0, 0.0, 0.0]\n"
                 "\n[entity." SUN "]\nname = \"Other camera\"\ncamera.priority = -1\ncamera.fov = 20.0\n"
                 "\n[entity." CAMERA "]\nname = \"Camera\"\ntransform.position = [3.0, 2.0, 10.0]\n"
                 "camera.projection = \"orthographic\"\ncamera.height = 9.0\n");
  rig_close(&r);
  rig_open(&r);
  rig_ready(&r);
  CHECK_INT(ses_view_get_mode(r.ses), SES_VIEW_2D);
  // A window of 1280 by 720 shows 16 by 9 units, which is as wide as the view.
  CHECK_PIXEL(pixel_of(&r, SPFX_VEC3(3, 2, 0)), 400, 300, 0.1);
  CHECK_PIXEL(pixel_of(&r, SPFX_VEC3(11, 6.5f, 0)), 800, 75, 0.1);
  // Beside the panels, all of it stays visible.
  const spfx_rect room = {200, 100, 320, 400};
  ses_view_frame_camera(r.ses, room, 0);
  CHECK_PIXEL(pixel_of(&r, SPFX_VEC3(3, 2, 0)), 360, 300, 0.1);
  CHECK_PIXEL(pixel_of(&r, SPFX_VEC3(-5, 2, 0)), 200, 300, 0.1);
  // It glides there if asked to.
  ses_view_frame(r.ses, (spfx_rect){0}, true, 0);
  ses_view_frame_camera(r.ses, room, 0.2f);
  CHECK(ses_busy(r.ses));
  for (int i = 0; i < 20; i++) ses_update(r.ses, 0.02f);
  CHECK_PIXEL(pixel_of(&r, SPFX_VEC3(3, 2, 0)), 360, 300, 0.1);
  // Switched off, the other one is what a game would be seen through.
  CHECK(ses_view_get_mode(r.ses) == SES_VIEW_2D);
  rig_end(&r);
}

typedef enum work { A_PRESS_IN_THE_VIEW, A_DRAG, AN_ARROW_KEY, A_TYPED_VALUE } work;

static void begin_to_work(rig *r, work how) {
  if (how == A_PRESS_IN_THE_VIEW) {
    click(r, 20, 20);
  } else if (how == A_DRAG) {
    spfx_vec2 fox = pixel_of(r, SPFX_VEC3(0, 0, 0));
    press(r, fox.x, fox.y);
    move(r, fox.x - 80, fox.y);
  } else {
    select_only(r, FOX);
    if (how == AN_ARROW_KEY) {
      ses_view_nudge(r->ses, -1, 0, true);
    } else {
      spfx_property p;
      CHECK(property_of(r, "transform.position", &p));
      CHECK(ses_property_set(r->ses, &p, &SPFX_VEC3(-20, 0, 0), SES_EDIT_DONE));
    }
  }
}

// A scene without a camera is framed around everything, again until all of it has been read. Not once the
// person has begun to work: what they move would make the frame move.
TEST(the_first_look_ends_when_work_begins) {
  for (int how = A_PRESS_IN_THE_VIEW; how <= A_TYPED_VALUE; how++) {
    rig r;
    rig_start_with(&r, "first-look-work",
                   "\n[entity." FOX "]\nname = \"Fox\"\nsprite.image = \"@" STONE " art/stone.png\"\n"
                   "\n[entity." ELM "]\nname = \"Elm\"\ntransform.position = [4.0, 0.0, 0.0]\n"
                   "sprite.image = \"@" STONE " art/stone.png\"\n"
                   "\n[entity." OAK "]\nname = \"Later\"\ntransform.position = [2.0, 1.0, 0.0]\n"
                   "sprite.image = \"@01hygcpwpq5e art/later.png\"\n");
    rig_close(&r);
    char from[1024], to[1024];
    snprintf(from, sizeof(from), "%s/art/stone.png", r.root);
    snprintf(to, sizeof(to), "%s/art/later.png", r.root);
    CHECK(SDL_CopyFile(from, to));
    rig_write(&r, "art/later.png.meta.toml", "spfx = \"asset 1\"\nid = \"01hygcpwpq5e\"\n");
    rig_open(&r);
    CHECK(r.ses->waiting); // The new picture is still being read.
    begin_to_work(&r, (work)how);
    ses_pose pose = r.ses->view.pose;
    ses_view_set_rect(r.ses, r.ses->view.rect); // The next frame.
    CHECK(memcmp(&pose, &r.ses->view.pose, sizeof(pose)) == 0);
    rig_ready(&r);
    CHECK(memcmp(&pose, &r.ses->view.pose, sizeof(pose)) == 0);
    rig_end(&r);
  }
}

TEST(a_scene_with_depth_opens_from_its_cameras_side) {
  rig r;
  rig_start_with(&r, "first-look-3d",
                 "\n[entity." FOX "]\nname = \"Knight\"\nmesh.mesh = \"@" KNIGHT " models/knight.glb\"\n"
                 "\n[entity." CAMERA "]\nname = \"Camera\"\ntransform.position = [8.0, 6.0, 8.0]\n"
                 "transform.rotation = [-28.0, 45.0, 0.0]\ncamera.fov = 60.0\n");
  rig_close(&r);
  rig_open(&r);
  rig_ready(&r);
  CHECK_INT(ses_view_get_mode(r.ses), SES_VIEW_3D);
  ses_lens lens = ses_lens_edit(r.ses), game;
  CHECK(ses_lens_of_camera(r.ses->edit, ses_game_camera(r.ses->edit, (spfx_entity){0}), r.ses->view.rect,
                           &game));
  CHECK_VEC3(lens.forward, game.forward.x, game.forward.y, game.forward.z, 1e-3);
  // Its picture is 16:9 and the view 4:3, so what it shows of the knight's place fills the width.
  float depth = spfx_vec3_length(game.position) * 1.0f;
  spfx_vec3 middle = spfx_vec3_add(game.position, spfx_vec3_scale(game.forward, depth));
  spfx_vec2 seen = pixel_of(&r, middle);
  CHECK_NEAR(seen.x, 400, 1);
  CHECK_NEAR(seen.y, 300, 1);
  CHECK(spfx_vec3_length(spfx_vec3_cross(spfx_vec3_sub(lens.position, game.position), game.forward)) < 1e-2f);
  // Looking straight down keeps its turn.
  select_only(&r, CAMERA);
  spfx_property p;
  CHECK(property_of(&r, "transform.rotation", &p));
  CHECK(ses_property_set(r.ses, &p, &SPFX_VEC3(-90, 45, 0), SES_EDIT_DONE));
  ses_view_frame_camera(r.ses, (spfx_rect){0}, 0);
  CHECK_NEAR(r.ses->view.pose.yaw, 45, 0.1);
  CHECK_NEAR(r.ses->view.pose.pitch, -89, 0.1);
  rig_end(&r);
}

TEST(without_a_camera_everything_is_shown) {
  rig r;
  rig_start(&r, "no-camera");
  select_only(&r, CAMERA);
  CHECK(ses_delete_selection(r.ses));
  select_only(&r, FOX); // What is selected doesn't matter.
  ses_view_frame_camera(r.ses, (spfx_rect){0}, 0);
  spfx_vec2 fox = pixel_of(&r, SPFX_VEC3(0, 0, 0)), oak = pixel_of(&r, SPFX_VEC3(5, 2, 0));
  CHECK(fox.x > 0 && fox.x < 400 && oak.x > 400 && oak.x < 800);
  rig_end(&r);
}

TEST(what_shows_nothing_has_a_marker) {
  rig r;
  rig_start(&r, "markers");
  CHECK(ses_create(r.ses, "empty", (ses_item){0}, NULL));
  ses_item empty;
  CHECK_INT(ses_selection(r.ses, &empty, 1), 1);
  spfx_vec2 place = pixel_of(&r, spfx_transform_get(r.ses->edit, empty.entity)->position);
  ses_marker m[8] = {0};
  size_t count = ses_view_markers(r.ses, m, 8);
  CHECK_INT(count, 3); // Not the fox, nor the group of trees.
  CHECK_INT(m[0].item.id.value, id_of(SUN).value);
  CHECK_INT(m[0].kind, SES_KIND_LIGHT);
  CHECK_PIXEL(m[0].pixel, 400, 300 - 6 * 32, 0.01);
  CHECK_INT(m[1].kind, SES_KIND_CAMERA);
  CHECK_INT(m[2].item.id.value, empty.id.value);
  CHECK_INT(m[2].kind, SES_KIND_EMPTY);
  CHECK_PIXEL(m[2].pixel, place.x, place.y, 0.01);
  CHECK(m[0].active);
  CHECK_INT(ses_view_markers(r.ses, NULL, 0), 3);
  // Out of sight, there's nothing to draw.
  spfx_vec2 center = r.ses->view.pose.center;
  r.ses->view.pose.center = SPFX_VEC2(1000, 0);
  CHECK_INT(ses_view_markers(r.ses, m, 8), 0);
  r.ses->view.pose.center = center;
  // A click on one selects it.
  ses_select_none(r.ses);
  click(&r, 400, 300 - 6 * 32);
  CHECK_STR(only_selected(&r), "Sun");
  rig_play(&r);
  CHECK(ses_play_start(r.ses));
  rig_playing(&r);
  CHECK_INT(ses_view_markers(r.ses, m, 8), 0);
  rig_end(&r);
}

TEST(finds_the_player) {
  rig r;
  rig_start(&r, "no-player");
  CHECK_INT(ses_player(r.ses).id.value, 0);
  rig_end(&r);
  rig_start_with(&r, "player",
                 "\n[entity." TREES "]\nname = \"Trees\"\n"
                 "\n[entity." OAK "]\nname = \"Hero\"\nparent = \"" TREES "\"\ntags = [\"player\"]\n"
                 "\n[entity." FOX "]\nname = \"Second\"\ntags = [\"player\"]\n");
  CHECK_INT(ses_player(r.ses).id.value, id_of(OAK).value);
  CHECK(ses_player(r.ses).entity.id != 0);
  rig_end(&r);
}
