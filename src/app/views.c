// Views of worlds: drawing them, and going between their pixels and places in the world.
#include "app/app.h"

#include <spfx/camera.h>
#include <spfx/math.h>

typedef struct place { // A view with every default filled in.
  spfx_world *world;
  spfx_entity camera;
  int32_t x, y;
  uint32_t width, height;
} place;

static bool whole_window(const spfx_app *app, const spfx_rect *r) {
  if (r->w == 0 && r->h == 0) return true;
  const spfx_window_info *info = &app->window.info;
  return r->x <= 0 && r->y <= 0 && r->x + r->w >= (float)info->pixel_width &&
         r->y + r->h >= (float)info->pixel_height;
}

static int32_t to_pixel(float v) {
  return isfinite(v) ? (int32_t)floorf(spfx_clamp(v, -1e6f, 1e6f) + 0.5f) : 0;
}

// `width` and `height` are the target's. False if the view has no camera or no size.
static bool resolve(spfx_app *app, const spfx_view_desc *view, uint32_t width, uint32_t height, place *out) {
  static const spfx_view_desc main_view = {0};
  if (!view) view = &main_view;
  out->world = view->world ? view->world : app->world;
  out->camera = view->camera.id ? view->camera : rnd_active_camera(out->world);
  out->x = out->y = 0;
  out->width = width;
  out->height = height;
  if (view->rect.w != 0 || view->rect.h != 0) {
    // Both edges are rounded, so neighbouring views neither overlap nor leave a gap.
    out->x = to_pixel(view->rect.x);
    out->y = to_pixel(view->rect.y);
    int32_t right = to_pixel(view->rect.x + view->rect.w), bottom = to_pixel(view->rect.y + view->rect.h);
    if (right <= out->x || bottom <= out->y) return false;
    out->width = (uint32_t)(right - out->x);
    out->height = (uint32_t)(bottom - out->y);
  }
  return out->camera.id && out->width && out->height;
}

// ---- Drawing ----

void spfx_render_view(spfx_app *app, const spfx_view_desc *view) {
  BAS_PUSH(app->allocator, &app->views, *view);
}

static void draw_view(spfx_app *app, const spfx_view_desc *view, rnd_target *target) {
  place p;
  uint32_t width = target->width, height = target->height;
  if (!resolve(app, view, width, height, &p)) return;
  rnd_list *list = rnd_view_list(app->renderer);
  // Nobody runs frames for a world that isn't the app's. It's shown as it stands.
  bool other = p.world != app->world;
  if (other) {
    spfx_world_frame_begin(p.world, 1);
    spfx_world_frame_sync(p.world);
  }
  if (!rnd_gather(app->gatherer, list,
                  &(rnd_view){.world = p.world,
                              .assets = app->assets,
                              .camera = p.camera,
                              .width = p.width,
                              .height = p.height,
                              .pixels_per_unit = app->settings.pixels_per_unit,
                              .grid = view->grid}))
    app->arriving = true;
  if (other) spfx_world_frame_end(p.world);
  rnd_target rect = {target->texture, p.x, p.y, p.width, p.height, target->clear, target->scale};
  rnd_draw(app->renderer, list, &rect);
  target->clear = false;
}

// The active camera fills the window unless one of the views shows it already or hides it.
static bool needs_main_view(spfx_app *app, spfx_entity camera) {
  if (app->desc.manual_views || !app->scenes.started) return false;
  for (int i = 0; i < app->views.count; i++) {
    const spfx_view_desc *v = &app->views.items[i];
    if (whole_window(app, &v->rect)) return false;
    bool same_world = !v->world || v->world == app->world;
    if (same_world && (!v->camera.id || v->camera.id == camera.id)) return false;
  }
  if (camera.id) return true;
  if (!app->scenes.said_camera && spfx_first_child(app->world, (spfx_entity){0}).id) {
    app->scenes.said_camera = true;
    uint32_t off = spfx_count(app->world, SPFX_TYPE_CAMERA); // None is on, or one would be the camera.
    bas_report(app->diag,
               (spfx_diag){.severity = SPFX_WARNING,
                           .code = "app.no-camera",
                           .hint = off ? "Switch one on, and everything it lies in."
                                       : "Add an entity with a camera.",
                           .asset = app->scenes.current},
               "Nothing can be seen, because %s.",
               off > 1 ? "all cameras of the scene are switched off"
               : off   ? "the scene's camera is switched off"
                       : "the scene has no camera");
  }
  return false;
}

void app_views_draw(spfx_app *app, gfx_texture texture, uint32_t width, uint32_t height) {
  rnd_target target = {
      .texture = texture, .width = width, .height = height, .clear = true, .scale = app->window.info.scale};
  spfx_entity camera = rnd_active_camera(app->world);
  if (needs_main_view(app, camera)) draw_view(app, &(spfx_view_desc){.camera = camera}, &target);
  for (int i = 0; i < app->views.count; i++) draw_view(app, &app->views.items[i], &target);
  if (target.clear) {
    rnd_list *list = rnd_view_list(app->renderer);
    rnd_list_reset(list, NULL, NULL);
    rnd_draw(app->renderer, list, &target);
  }
}

spfx_render_stats spfx_render_get_stats(const spfx_app *app) {
  return app->renderer ? rnd_stats(app->renderer) : (spfx_render_stats){0};
}

// ---- Between pixels and places ----

static bool look(spfx_app *app, const spfx_view_desc *view, place *p, rnd_camera *camera, rnd_matrices *m) {
  const app_window *w = &app->window;
  // A program without a window still has the size it asked for, so that its rules can be tested.
  int width = w->info.pixel_width ? w->info.pixel_width : w->nominal_width;
  int height = w->info.pixel_height ? w->info.pixel_height : w->nominal_height;
  if (!resolve(app, view, (uint32_t)width, (uint32_t)height, p)) return false;
  if (!rnd_camera_read(p->world, p->camera, camera)) return false;
  rnd_camera_build(camera, p->width, p->height, m);
  return true;
}

bool spfx_view_ray(spfx_app *app, const spfx_view_desc *view, spfx_vec2 pixel, spfx_vec3 *origin,
                   spfx_vec3 *direction) {
  place p;
  rnd_camera camera;
  rnd_matrices m;
  if (!look(app, view, &p, &camera, &m)) return false;
  rnd_camera_ray(&m, p.width, p.height, SPFX_VEC2(pixel.x - (float)p.x, pixel.y - (float)p.y), origin,
                 direction);
  return true;
}

bool spfx_view_to_world(spfx_app *app, const spfx_view_desc *view, spfx_vec2 pixel, float z, spfx_vec3 *out) {
  place p;
  rnd_camera camera;
  rnd_matrices m;
  if (!look(app, view, &p, &camera, &m)) return false;
  spfx_vec3 origin, direction;
  rnd_camera_ray(&m, p.width, p.height, SPFX_VEC2(pixel.x - (float)p.x, pixel.y - (float)p.y), &origin,
                 &direction);
  if (fabsf(direction.z) < 1e-6f) return false;
  float distance = (z - origin.z) / direction.z;
  // A flat camera shows its layers wherever they are, also those behind it.
  if (!isfinite(distance) || (distance < 0 && !camera.orthographic)) return false;
  *out = spfx_vec3_add(origin, spfx_vec3_scale(direction, distance));
  out->z = z;
  return true;
}

bool spfx_view_to_pixel(spfx_app *app, const spfx_view_desc *view, spfx_vec3 point, spfx_vec2 *out) {
  place p;
  rnd_camera camera;
  rnd_matrices m;
  if (!look(app, view, &p, &camera, &m)) return false;
  // For the same reason depth doesn't matter to a flat camera.
  if (camera.orthographic) {
    spfx_vec3 back = {m.view.m[2], m.view.m[6], m.view.m[10]};
    float depth = spfx_vec3_dot(back, point) + m.view.m[14];
    point = spfx_vec3_sub(point, spfx_vec3_scale(back, depth + 1));
  }
  spfx_vec2 pixel;
  if (!rnd_camera_project(&m, p.width, p.height, point, &pixel)) return false;
  *out = SPFX_VEC2(pixel.x + (float)p.x, pixel.y + (float)p.y);
  return true;
}

// ---- Pictures in the UI ----
// A handle is the asset's id, so it stays right when the picture is loaded or replaced.

spfx_texture spfx_image_texture(spfx_app *app, spfx_image_ref image) {
  if (image.id.value) ast_get_image(app->assets, image.id);
  return (spfx_texture){image.id.value};
}

static ui_image_info ui_image(void *user, spfx_texture texture) {
  spfx_app *app = user;
  const ast_image *image = ast_get_image(app->assets, (spfx_id){texture.id});
  if (texture.id && image->state == AST_LOADING) app->arriving = true;
  if (!texture.id || image->state == AST_LOADING) return (ui_image_info){0};
  return (ui_image_info){.texture = image->texture,
                         .width = (int)image->width,
                         .height = (int)image->height,
                         .srgb = !(image->flags & SPFX_TEXTURE_LINEAR)};
}
const ui_image_fn app_ui_image = ui_image;
