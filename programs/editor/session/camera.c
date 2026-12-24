// The editor's own camera: where it stands, panning, zooming, orbiting and drawing (frame.c brings things
// into view).
#include "internal.h"

#include <spfx/app.h>
#include <spfx/camera.h>
#include <spfx/mesh.h>
#include <spfx/sprite.h>

#define FLAT_DISTANCE 500.0f // How far in front of everything the 2D camera stands.
#define START_YAW     30.0f
#define START_PITCH   (-25.0f)

// ---- Feel ----

static const ses_feel first_feel = {.drag_start = 4,
                                    .pick_slop = 4,
                                    .marker_size = 24,
                                    .axis_length = 72,
                                    .axis_reach = 8,
                                    .zoom_min = 0.05f,
                                    .zoom_max = 64,
                                    .distance_min = 0.05f,
                                    .distance_max = 5000,
                                    .wheel_zoom = 0.005f,
                                    .pinch_zoom = 1,
                                    .zoom_settle = 0.03f,
                                    .orbit_speed = 0.3f,
                                    .ground_pitch = 20,
                                    .field_of_view = 50,
                                    .frame_margin = 48,
                                    .frame_zoom = 4,
                                    .frame_least = 40,
                                    .box_live = true};

static void within(float *v, float lo, float hi, float usual) {
  *v = isfinite(*v) ? spfx_clamp(*v, lo, hi) : usual;
}

void ses_feel_check(ses_feel *f) {
  const ses_feel *u = &first_feel;
  within(&f->drag_start, 0, 32, u->drag_start);
  within(&f->pick_slop, 0, 32, u->pick_slop);
  within(&f->marker_size, 0, 128, u->marker_size);
  within(&f->axis_length, 0, 512, u->axis_length);
  within(&f->axis_reach, 0, 64, u->axis_reach);
  within(&f->zoom_min, 0.001f, 1, u->zoom_min);
  within(&f->zoom_max, 1, 1024, u->zoom_max);
  within(&f->distance_min, 0.001f, 1, u->distance_min);
  within(&f->distance_max, 1, 100000, u->distance_max);
  within(&f->wheel_zoom, 0, 0.1f, u->wheel_zoom);
  within(&f->pinch_zoom, 0, 8, u->pinch_zoom);
  within(&f->zoom_settle, 0, 1, u->zoom_settle);
  within(&f->orbit_speed, 0, 4, u->orbit_speed);
  within(&f->ground_pitch, 0, 90, u->ground_pitch);
  within(&f->field_of_view, 10, 120, u->field_of_view);
  within(&f->frame_margin, 0, 512, u->frame_margin);
  within(&f->frame_zoom, 0.01f, 64, u->frame_zoom);
  within(&f->frame_least, 0, 512, u->frame_least);
}

ses_feel *ses_view_feel(ses_session *ses) {
  return &ses->view.feel;
}

// ---- The lens ----

float ses_pixels_per_unit(const ses_session *ses, float zoom) {
  return ses->pixels_per_unit * zoom * ses->view.scale;
}

float ses_tan_half(const ses_session *ses) {
  return tanf(ses->view.feel.field_of_view * SPFX_DEG_TO_RAD * 0.5f);
}

spfx_rect ses_usable(spfx_rect r) {
  return r.w >= 1 && r.h >= 1 ? r : (spfx_rect){r.x, r.y, 1, 1};
}

ses_lens ses_lens_in(const ses_session *ses, const ses_pose *pose, spfx_rect rect) {
  const ses_view *v = &ses->view;
  ses_lens lens = {.right = {1, 0, 0},
                   .up = {0, 1, 0},
                   .forward = {0, 0, -1},
                   .field_of_view = v->feel.field_of_view,
                   .rect = ses_usable(rect)};
  if (v->mode == SES_VIEW_2D) {
    lens.flat = true;
    lens.height = lens.rect.h / ses_pixels_per_unit(ses, pose->zoom);
    lens.position = SPFX_VEC3(pose->center.x, pose->center.y, FLAT_DISTANCE);
    return lens;
  }
  spfx_quat turn = spfx_quat_from_euler(SPFX_VEC3(pose->pitch, pose->yaw, 0));
  lens.right = spfx_quat_rotate(turn, lens.right);
  lens.up = spfx_quat_rotate(turn, lens.up);
  lens.forward = spfx_quat_rotate(turn, lens.forward);
  lens.position = spfx_vec3_sub(pose->focus, spfx_vec3_scale(lens.forward, pose->distance));
  lens.height = 2 * pose->distance * ses_tan_half(ses); // 2D layers are as large as what lies at the focus.
  return lens;
}

ses_lens ses_lens_at(const ses_session *ses, const ses_pose *pose) {
  return ses_lens_in(ses, pose, ses->view.rect);
}

ses_lens ses_lens_edit(ses_session *ses) {
  ses_feel_check(&ses->view.feel);
  return ses_lens_at(ses, &ses->view.pose);
}

ses_lens ses_lens_now(ses_session *ses) {
  ses_lens lens;
  spfx_world *world = ses_world(ses);
  if (ses_running(ses) &&
      ses_lens_of_camera(world, ses_game_camera(world, (spfx_entity){0}), ses_usable(ses->view.rect), &lens))
    return lens;
  return ses_lens_edit(ses);
}

bool ses_view_compass(const ses_session *ses, spfx_vec3 out[3]) {
  if (!out || !ses->edit || ses_playing(ses) || ses->view.mode != SES_VIEW_3D) return false;
  ses_lens lens = ses_lens_at(ses, &ses->view.pose);
  const spfx_vec3 axes[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
  for (int i = 0; i < 3; i++)
    out[i] = SPFX_VEC3(spfx_vec3_dot(axes[i], lens.right), spfx_vec3_dot(axes[i], lens.up),
                       -spfx_vec3_dot(axes[i], lens.forward));
  return true;
}

// ---- Moving it ----

void ses_camera_stop(ses_session *ses) {
  ses->view.zoom_left = 0;
  ses->view.moving = false;
  ses->view.shown = true;
}

void ses_camera_pan(ses_session *ses, spfx_vec2 pixels) {
  ses->view.moving = false;
  ses->view.shown = true;
  ses_lens lens = ses_lens_edit(ses);
  ses_pose *pose = &ses->view.pose;
  bool flat = ses->view.mode == SES_VIEW_2D;
  float unit = 1.0f / ses_lens_scale(&lens, flat ? lens.position : pose->focus);
  spfx_vec3 by =
      spfx_vec3_add(spfx_vec3_scale(lens.right, -pixels.x * unit), spfx_vec3_scale(lens.up, pixels.y * unit));
  if (flat)
    pose->center = spfx_vec2_add(pose->center, SPFX_VEC2(by.x, by.y));
  else
    pose->focus = spfx_vec3_add(pose->focus, by);
}

void ses_camera_orbit(ses_session *ses, spfx_vec2 pixels) {
  ses->view.moving = false;
  ses->view.shown = true;
  float turn = ses->view.feel.orbit_speed / ses->view.scale;
  ses_pose *pose = &ses->view.pose;
  ses_lens before = ses_lens_edit(ses);
  spfx_vec3 off = spfx_vec3_sub(pose->focus, ses->view.pivot);
  float x = spfx_vec3_dot(off, before.right), y = spfx_vec3_dot(off, before.up);
  float z = spfx_vec3_dot(off, before.forward);
  pose->yaw = fmodf(pose->yaw - pixels.x * turn, 360.0f);
  pose->pitch = spfx_clamp(pose->pitch - pixels.y * turn, -SES_STEEPEST, SES_STEEPEST);
  // What it turns around stays at the same pixel, also when that isn't the middle of the view.
  ses_lens after = ses_lens_edit(ses);
  off = spfx_vec3_add(spfx_vec3_scale(after.right, x),
                      spfx_vec3_add(spfx_vec3_scale(after.up, y), spfx_vec3_scale(after.forward, z)));
  pose->focus = spfx_vec3_add(ses->view.pivot, off);
}

// How far a zoom by `factor` may go.
static float allowed(const ses_session *ses, float factor) {
  const ses_view *v = &ses->view;
  if (v->mode == SES_VIEW_2D)
    return spfx_clamp(v->pose.zoom * factor, v->feel.zoom_min, v->feel.zoom_max) / v->pose.zoom;
  return v->pose.distance / spfx_clamp(v->pose.distance / factor, v->feel.distance_min, v->feel.distance_max);
}

// Where a zoom ends that keeps what is under the pixel there.
static ses_pose zoomed(const ses_session *ses, float factor, spfx_vec2 pixel) {
  factor = allowed(ses, factor);
  ses_pose pose = ses->view.pose;
  ses_lens lens = ses_lens_at(ses, &pose);
  if (ses->view.mode == SES_VIEW_2D) {
    float unit = 1.0f / ses_pixels_per_unit(ses, pose.zoom);
    spfx_vec2 off = {(pixel.x - lens.rect.x - lens.rect.w * 0.5f) * unit,
                     -(pixel.y - lens.rect.y - lens.rect.h * 0.5f) * unit};
    pose.center = spfx_vec2_add(pose.center, spfx_vec2_scale(off, 1 - 1 / factor));
    pose.zoom *= factor;
    return pose;
  }
  spfx_vec3 under;
  if (!ses_lens_on_plane(&lens, pixel, pose.focus, lens.forward, &under)) under = pose.focus;
  pose.focus = spfx_vec3_lerp(under, pose.focus, 1 / factor);
  pose.distance /= factor;
  return pose;
}

// Asks for a zoom that glides there.
static void zoom_towards(ses_session *ses, float doublings, spfx_vec2 pixel) {
  ses_view *v = &ses->view;
  v->moving = false;
  v->shown = true;
  v->zoom_left = logf(allowed(ses, expf(v->zoom_left + doublings * logf(2))));
  v->zoom_at = pixel;
  if (v->feel.zoom_settle > 0) return;
  v->pose = zoomed(ses, expf(v->zoom_left), pixel);
  v->zoom_left = 0;
}

static ses_pose between(const ses_pose *a, const ses_pose *b, float t) {
  return (ses_pose){
      .center = {spfx_lerp(a->center.x, b->center.x, t), spfx_lerp(a->center.y, b->center.y, t)},
      .zoom = a->zoom * powf(b->zoom / a->zoom, t),
      .focus = spfx_vec3_lerp(a->focus, b->focus, t),
      .yaw = spfx_lerp(a->yaw, b->yaw, t),
      .pitch = spfx_lerp(a->pitch, b->pitch, t),
      .distance = a->distance * powf(b->distance / a->distance, t)};
}

void ses_camera_update(ses_session *ses, float dt) {
  ses_view *v = &ses->view;
  if (ses->app) {
    float scale = spfx_get_window(ses->app).scale;
    v->scale = scale > 0 ? scale : 1;
  }
  ses_feel_check(&v->feel);
  if (!(dt > 0)) return;
  // Both go by the time that has passed, so they end in the same place however often this is called.
  if (v->zoom_left != 0) {
    float step =
        v->feel.zoom_settle > 0 ? v->zoom_left * (1 - exp2f(-dt / v->feel.zoom_settle)) : v->zoom_left;
    if (fabsf(v->zoom_left - step) < 1e-4f) step = v->zoom_left;
    v->pose = zoomed(ses, expf(step), v->zoom_at);
    v->zoom_left -= step;
  }
  if (v->moving) {
    v->move_time += dt;
    float t = spfx_min(v->move_time / v->move_seconds, 1);
    float left = 1 - t;
    v->pose = t < 1 ? between(&v->from, &v->to, 1 - left * left * left) : v->to;
    v->moving = t < 1;
  }
}

// ---- Where it stands ----

void ses_view_go(ses_session *ses, ses_pose to, float seconds) {
  if (ses_playing(ses)) return;
  ses_view *v = &ses->view;
  to.zoom = spfx_clamp(to.zoom, v->feel.zoom_min, v->feel.zoom_max);
  to.distance = spfx_clamp(to.distance, v->feel.distance_min, v->feel.distance_max);
  ses_camera_stop(ses);
  if (!(seconds > 0)) {
    v->pose = to;
    return;
  }
  v->from = v->pose;
  v->to = to;
  v->move_time = 0;
  v->move_seconds = seconds;
  v->moving = memcmp(&v->from, &v->to, sizeof(ses_pose)) != 0;
}

ses_pose ses_view_pose(const ses_session *ses) {
  const ses_view *v = &ses->view;
  return v->moving ? v->to : v->zoom_left != 0 ? zoomed(ses, expf(v->zoom_left), v->zoom_at) : v->pose;
}

ses_pose ses_view_pose_now(const ses_session *ses) {
  return ses->view.pose;
}

void ses_view_set_pose(ses_session *ses, ses_pose pose) {
  ses_view_go(ses, pose, 0);
}

// ---- Modes, zoom and grid ----

// A scene opens in 3D if its camera has depth, or if it has models and no sprites.
static ses_view_mode mode_of(ses_session *ses) {
  spfx_entity camera = ses_game_camera(ses->edit, ses->view.camera);
  if (camera.id)
    return spfx_camera_get(ses->edit, camera)->projection == SPFX_PROJECTION_PERSPECTIVE ? SES_VIEW_3D
                                                                                         : SES_VIEW_2D;
  return spfx_count(ses->edit, SPFX_TYPE_MESH) && !spfx_count(ses->edit, SPFX_TYPE_SPRITE) ? SES_VIEW_3D
                                                                                           : SES_VIEW_2D;
}

void ses_camera_reset(ses_session *ses) {
  ses_view *v = &ses->view;
  if (!(v->scale > 0)) v->scale = 1;
  if (!(v->feel.zoom_max > 0)) v->feel = first_feel;
  v->pose = (ses_pose){.zoom = 1, .distance = 10, .yaw = START_YAW, .pitch = START_PITCH};
  v->camera = (spfx_entity){0};
  v->mode = mode_of(ses);
  v->moving = false;
  v->zoom_left = 0;
  if (!(v->last_snap > 0)) v->last_snap = 1;
  v->shown = false;
  v->looked = false;
  v->seeking = false;
}

// The first look at a scene is that of its camera. What it shows may still be loading, so this is tried again
// until all sizes are known or the person begins to work: moves the camera, presses into the view or changes
// something.
static void first_look(ses_session *ses) {
  ses_view *v = &ses->view;
  if (v->shown || ses_playing(ses)) return;
  ses_view_frame_camera(ses, v->rect, 0);
  if (v->seeking) ses_view_frame(ses, v->rect, false, 0);
  v->looked = v->rect.w >= 1 && v->rect.h >= 1;
  v->shown = !ses->waiting && v->looked;
}

void ses_view_set_rect(ses_session *ses, spfx_rect r) {
  // To whole pixels, as the renderer does it, so that outlines sit exactly on what is drawn.
  float x = floorf(r.x + 0.5f), y = floorf(r.y + 0.5f);
  spfx_rect rect = {x, y, floorf(r.x + r.w + 0.5f) - x, floorf(r.y + r.h + 0.5f) - y};
  if (!isfinite(rect.x) || !isfinite(rect.y) || !isfinite(rect.w) || !isfinite(rect.h)) return;
  ses->view.rect = rect;
  first_look(ses);
}

ses_view_mode ses_view_get_mode(const ses_session *ses) {
  return ses->view.mode;
}

float ses_view_zoom(const ses_session *ses) {
  const ses_view *v = &ses->view;
  if (v->mode == SES_VIEW_2D) return v->pose.zoom;
  return ses_usable(v->rect).h / (2 * ses_tan_half(ses) * v->pose.distance) / ses_pixels_per_unit(ses, 1);
}

void ses_view_set_zoom(ses_session *ses, float zoom) {
  if (!isfinite(zoom) || !(zoom > 0) || ses_playing(ses)) return;
  ses_camera_stop(ses);
  spfx_rect r = ses->view.rect;
  ses->view.pose = zoomed(ses, zoom / ses_view_zoom(ses), SPFX_VEC2(r.x + r.w * 0.5f, r.y + r.h * 0.5f));
}

void ses_view_set_grid(ses_session *ses, bool on, spfx_color color) {
  ses->view.grid = on;
  ses->view.grid_color = color;
}

float ses_view_snap(const ses_session *ses) {
  return ses->view.snap;
}

void ses_view_set_snap(ses_session *ses, float snap) {
  ses->view.snap = isfinite(snap) && snap > 0 ? snap : 0;
  if (ses->view.snap > 0) ses->view.last_snap = snap;
}

void ses_view_scroll(ses_session *ses, const ses_pointer *pointer, spfx_vec2 delta, float pinch) {
  if (ses_playing(ses) || !isfinite(delta.x) || !isfinite(delta.y) || !isfinite(pinch)) return;
  const ses_feel *feel = &ses->view.feel;
  if (pinch > -0.9f && pinch != 0) { // The fingers are already smooth, so nothing glides.
    ses->view.moving = false;
    ses->view.shown = true;
    ses->view.pose = zoomed(ses, powf(1 + pinch, feel->pinch_zoom), pointer->position);
  }
  if (delta.x == 0 && delta.y == 0) return;
  if (ses->view.mode == SES_VIEW_2D && pointer->shift && delta.x == 0) delta = SPFX_VEC2(delta.y, 0);
  bool zoom = ses->view.mode == SES_VIEW_2D ? pointer->command : !pointer->shift;
  if (zoom)
    zoom_towards(ses, delta.y * feel->wheel_zoom, pointer->position);
  else
    ses_camera_pan(ses, spfx_vec2_scale(delta, ses->view.scale));
}

// ---- Drawing ----

void ses_view_draw(ses_session *ses) {
  if (!ses->app) return;
  // Until the game is there, the scene stays as it was seen, so nothing flashes.
  if (ses_running(ses)) {
    spfx_render_view(ses->app, &(spfx_view_desc){.rect = ses->view.rect});
    return;
  }
  if (!ses->edit || ses->view.rect.w < 1 || ses->view.rect.h < 1) return;
  ses_view *v = &ses->view;
  if (!spfx_alive(ses->edit, v->camera)) {
    v->camera = spfx_spawn(ses->edit, NULL);
    spfx_camera_add(ses->edit, v->camera, NULL);
  }
  ses_lens lens = ses_lens_edit(ses);
  spfx_transform place = {.position = lens.position,
                          .rotation =
                              lens.flat ? SPFX_VEC3(0, 0, 0) : SPFX_VEC3(v->pose.pitch, v->pose.yaw, 0),
                          .scale = {1, 1, 1}};
  float near_plane = lens.flat ? 0.1f : spfx_clamp(v->pose.distance * 0.01f, 0.001f, 0.1f);
  spfx_camera camera = {.projection = lens.flat ? SPFX_PROJECTION_ORTHOGRAPHIC : SPFX_PROJECTION_PERSPECTIVE,
                        .fov = lens.field_of_view,
                        .height = lens.height,
                        .near_plane = near_plane,
                        .far_plane = lens.flat ? 2 * FLAT_DISTANCE : spfx_max(1000, v->pose.distance * 20),
                        .priority = INT32_MIN,
                        .background = spfx_camera_get(ses->edit, v->camera)->background};
  // The scene is shown on the background its own camera gives it.
  spfx_entity own = ses_game_camera(ses->edit, v->camera);
  if (own.id) camera.background = spfx_camera_get(ses->edit, own)->background;
  if (memcmp(&place, spfx_transform_get(ses->edit, v->camera), sizeof(place)) != 0)
    *spfx_transform_edit(ses->edit, v->camera) = place;
  if (memcmp(&camera, spfx_camera_get(ses->edit, v->camera), sizeof(camera)) != 0)
    *spfx_camera_edit(ses->edit, v->camera) = camera;
  spfx_render_view(ses->app, &(spfx_view_desc){.world = ses->edit,
                                               .camera = v->camera,
                                               .rect = v->rect,
                                               .grid = v->grid ? v->grid_color : (spfx_color){0}});
}

bool ses_view_to_pixel(ses_session *ses, spfx_vec3 point, spfx_vec2 *out) {
  ses_lens lens = ses_lens_now(ses);
  return ses_lens_to_pixel(&lens, point, out);
}
