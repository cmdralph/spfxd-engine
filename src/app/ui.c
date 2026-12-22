// The UI on the game's screen: what it needs from the system, its size and its input.
#include "app/app.h"
#include "app/overlay.h"

#include <SDL3/SDL.h>
#include <spfx/math.h>

// ---- What the toolkit asks for ----
// A hidden program leaves the clipboard, the pointer and the keyboard alone, so that tests disturb nobody.

static void clipboard_write(void *user, const char *text) {
  (void)user;
  SDL_SetClipboardText(text);
}

static void clipboard_read(void *user, spfx_ui_surface surface) {
  spfx_app *app = user;
  char *text = SDL_GetClipboardText();
  if (text) spfx_ui_feed(app->ui.ui, surface, &(spfx_ui_event){.type = SPFX_UI_EVENT_PASTE, .text = text});
  SDL_free(text);
}

static void text_input(void *user, spfx_ui_surface surface, const spfx_rect *caret) {
  (void)surface;
  spfx_app *app = user;
  app->ui.typing = caret != NULL;
  SDL_Window *window = app->window.handle;
  if (!window) return;
  if (!caret) {
    SDL_StopTextInput(window);
    SDL_FlushEvent(SDL_EVENT_TEXT_INPUT);
    SDL_FlushEvent(SDL_EVENT_TEXT_EDITING);
    return;
  }
  // The input method's window goes by window coordinates, the UI by pixels.
  float k = SDL_GetWindowPixelDensity(window);
  if (!(k > 0)) k = 1;
  SDL_Rect area = {(int)(caret->x / k), (int)(caret->y / k), (int)(caret->w / k) + 1,
                   (int)(caret->h / k) + 1};
  SDL_SetTextInputArea(window, &area, 0);
  if (!SDL_TextInputActive(window)) SDL_StartTextInput(window);
}

static void show_cursor(void *user, spfx_ui_surface surface, spfx_ui_cursor cursor) {
  (void)surface;
  static const SDL_SystemCursor system[SPFX_UI_CURSOR_NO + 1] = {
      [SPFX_UI_CURSOR_DEFAULT] = SDL_SYSTEM_CURSOR_DEFAULT,
      [SPFX_UI_CURSOR_ARROW] = SDL_SYSTEM_CURSOR_DEFAULT,
      [SPFX_UI_CURSOR_HAND] = SDL_SYSTEM_CURSOR_POINTER,
      [SPFX_UI_CURSOR_TEXT] = SDL_SYSTEM_CURSOR_TEXT,
      [SPFX_UI_CURSOR_RESIZE_X] = SDL_SYSTEM_CURSOR_EW_RESIZE,
      [SPFX_UI_CURSOR_RESIZE_Y] = SDL_SYSTEM_CURSOR_NS_RESIZE,
      [SPFX_UI_CURSOR_MOVE] = SDL_SYSTEM_CURSOR_MOVE,
      [SPFX_UI_CURSOR_CROSSHAIR] = SDL_SYSTEM_CURSOR_CROSSHAIR,
      [SPFX_UI_CURSOR_NO] = SDL_SYSTEM_CURSOR_NOT_ALLOWED,
  };
  spfx_app *app = user;
  if ((unsigned)cursor > SPFX_UI_CURSOR_NO) return;
  SDL_Cursor **made = &app->window.cursors[cursor];
  if (!*made) *made = SDL_CreateSystemCursor(system[cursor]);
  if (*made) SDL_SetCursor(*made);
}

static void pointer_lock(void *user, spfx_ui_surface surface, bool locked) {
  (void)surface;
  spfx_app *app = user;
  app->window.pointer_locked = SDL_SetWindowRelativeMouseMode(app->window.handle, locked) && locked;
}

// ---- The context ----

spfx_ui *spfx_app_ui(spfx_app *app) {
  if (app->ui.ui) return app->ui.ui;
  if (!app->gfx) {
    bas_report(app->diag,
               (spfx_diag){.severity = SPFX_ERROR,
                           .code = "app.no-ui",
                           .hint = "Run the program without \"headless\"; use \"hidden\" for tests."},
               "A program without graphics can't show UI.");
    return NULL;
  }
  spfx_ui_host host = {.user = app, .text_input = text_input};
  if (app->window.handle)
    host = (spfx_ui_host){app, clipboard_write, clipboard_read, text_input, show_cursor, pointer_lock};
  ui_painter painter = ui_painter_gfx(app->gfx, app->allocator, app_ui_image, app);
  if (!painter.draw) return NULL;
  app->ui.ui = spfx_ui_create(&(spfx_ui_desc){
      .allocator = app->allocator, .diag = app->diag, .host = &host, .bundled_fonts_only = app->desc.hidden});
  if (app->ui.ui)
    ui_set_painter(app->ui.ui, painter);
  else
    painter.destroy(painter.user);
  return app->ui.ui;
}

static void fill_size(spfx_app *app) {
  const spfx_window_info *info = &app->window.info;
  spfx_ui_surface_desc *desc = &app->ui.desc;
  desc->width = (float)info->pixel_width;
  desc->height = (float)info->pixel_height;
  desc->scale = info->scale;
  desc->safe_area = (spfx_rect){0};
  SDL_Rect safe;
  if (app->window.handle && SDL_GetWindowSafeArea(app->window.handle, &safe)) {
    float k = SDL_GetWindowPixelDensity(app->window.handle);
    desc->safe_area = (spfx_rect){(float)safe.x * k, (float)safe.y * k, (float)safe.w * k, (float)safe.h * k};
  }
}

static void build_screen(spfx_ui *ui, void *user) {
  // Copied, because either may be replaced while it runs.
  app_ui parts = ((spfx_app *)user)->ui;
  if (parts.build) parts.build(ui, parts.build_user);
  if (parts.overlay) parts.overlay(ui, parts.overlay_user);
}

static void set_screen(spfx_app *app) {
  app->ui.desc = (spfx_ui_surface_desc){
      .on_demand = app->ui.on_demand && !app->ui.overlay, .build = build_screen, .user = app};
  fill_size(app);
  app->stale = true;
  if (app->ui.screen.id)
    spfx_ui_surface_set(app->ui.ui, app->ui.screen, &app->ui.desc);
  else
    app->ui.screen = spfx_ui_surface_create(app->ui.ui, &app->ui.desc);
}

spfx_ui_surface spfx_app_ui_screen(spfx_app *app, const spfx_ui_surface_desc *desc) {
  spfx_ui *ui = spfx_app_ui(app);
  if (!ui) return (spfx_ui_surface){0};
  if (!desc->build && !app->ui.build) return spfx_ui_surface_create(ui, desc); // Which says what's wrong.
  if (desc->build) {
    app->ui.build = desc->build;
    app->ui.build_user = desc->user;
  }
  app->ui.on_demand = desc->on_demand;
  set_screen(app);
  return app->ui.screen;
}

void app_ui_overlay(spfx_app *app, spfx_ui_build_fn build, void *user) {
  if (!build && !app->ui.overlay) return;
  if (!spfx_app_ui(app)) return;
  app->ui.overlay = build;
  app->ui.overlay_user = user;
  if (build || app->ui.build) {
    set_screen(app);
    return;
  }
  // Nothing is left to show.
  spfx_ui_surface_destroy(app->ui.ui, app->ui.screen);
  app->ui.screen = (spfx_ui_surface){0};
  app->stale = true;
}

void app_ui_resize(spfx_app *app) {
  if (!app->ui.screen.id) return;
  fill_size(app);
  spfx_ui_surface_set(app->ui.ui, app->ui.screen, &app->ui.desc);
}

void app_ui_update(spfx_app *app) {
  app->ui.redraw = false;
  app->ui.wake_at = (double)INFINITY;
  if (!app->ui.ui) return;
  app_pads_nav(app);
  spfx_ui_update_result result = spfx_ui_update(app->ui.ui, (uint64_t)(app->clock * 1e9));
  app->ui.redraw = result.redraw;
  if (result.wake_after_ns != SPFX_UI_SLEEP)
    app->ui.wake_at = app->clock + (double)result.wake_after_ns * 1e-9;
}
