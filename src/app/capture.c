// Pictures of what is drawn. They're drawn into a texture, because window images can't be read back.
#include "app/app.h"

bool app_canvas_fit(spfx_app *app, uint32_t width, uint32_t height) {
  app_canvas *c = &app->canvas;
  if (c->texture.id && c->width == width && c->height == height) return true;
  if (c->texture.id) gfx_texture_destroy(app->gfx, c->texture);
  *c = (app_canvas){0};
  if (!width || !height) return false;
  c->texture = gfx_texture_create(
      app->gfx, &(gfx_texture_desc){
                    .width = width, .height = height, .format = GFX_RGBA8, .target = true, .name = "canvas"});
  if (!c->texture.id) return false;
  c->width = width;
  c->height = height;
  return true;
}

void spfx_app_capture(spfx_app *app, spfx_capture_fn done, void *user) {
  if (done) BAS_PUSH(app->allocator, &app->captures, (app_capture){.done = done, .user = user});
}

void app_captures_ask(spfx_app *app) {
  gfx_readback readback = {0};
  for (int i = 0; i < app->captures.count; i++) {
    app_capture *c = &app->captures.items[i];
    if (c->drawn) continue;
    readback = gfx_readback_request(app->gfx, app->canvas.texture);
    c->drawn = true;
    c->readback = readback;
  }
}

// Takes it off the list first: the callback may ask for another.
static void deliver(spfx_app *app, int index, const uint8_t *pixels, uint32_t width, uint32_t height) {
  app_capture c = app->captures.items[index];
  app->captures.count--;
  memmove(&app->captures.items[index], &app->captures.items[index + 1],
          sizeof(c) * (size_t)(app->captures.count - index));
  c.done(c.user, pixels, (int)width, (int)height);
  if (c.readback.id) gfx_readback_release(app->gfx, c.readback);
}

void app_captures_deliver(spfx_app *app) {
  bool none = !app->gfx || gfx_lost(app->gfx);
  int left = app->captures.count; // Not those that callbacks add.
  for (int i = 0; left > 0; left--) {
    const app_capture *c = &app->captures.items[i];
    uint32_t width = 0, height = 0;
    const uint8_t *pixels =
        !none && c->readback.id ? gfx_readback_poll(app->gfx, c->readback, &width, &height) : NULL;
    if (pixels || none || (c->drawn && !c->readback.id))
      deliver(app, i, pixels, width, height);
    else
      i++;
  }
}

void app_captures_drop(spfx_app *app) {
  for (int left = app->captures.count; left > 0; left--) deliver(app, 0, NULL, 0, 0);
}
