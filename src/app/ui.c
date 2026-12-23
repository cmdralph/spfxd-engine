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

static app_ui_wish *wish_of(spfx_app *app, spfx_ui_surface surface) {
  app_ui *u = &app->ui;
  return u->tool.surface.id && surface.id == u->tool.surface.id ? &u->tool_wish : &u->game_wish;
}

bool app_ui_typing(const spfx_app *app) {
  return app->ui.tool_wish.typist.id || app->ui.game_wish.typist.id;
}

// The tool's field comes first, as its keys do. When it's done, the game's gets the keyboard back.
static void follow_typist(spfx_app *app) {
  const app_ui *u = &app->ui;
  SDL_Window *window = app->window.handle;
  if (!window) return;
  if (!app_ui_typing(app)) {
    SDL_StopTextInput(window);
    SDL_FlushEvent(SDL_EVENT_TEXT_INPUT);
    SDL_FlushEvent(SDL_EVENT_TEXT_EDITING);
    return;
  }
  // The input method's window goes by window coordinates, the UI by pixels.
  spfx_rect caret = u->tool_wish.typist.id ? u->tool_wish.caret : u->game_wish.caret;
  float k = SDL_GetWindowPixelDensity(window);
  if (!(k > 0)) k = 1;
  SDL_Rect area = {(int)(caret.x / k), (int)(caret.y / k), (int)(caret.w / k) + 1, (int)(caret.h / k) + 1};
  SDL_SetTextInputArea(window, &area, 0);
  if (!SDL_TextInputActive(window)) SDL_StartTextInput(window);
}

static void text_input(void *user, spfx_ui_surface surface, const spfx_rect *caret) {
  spfx_app *app = user;
  app_ui_wish *wish = wish_of(app, surface);
  if (caret) {
    wish->typist = surface;
    wish->caret = *caret;
  } else if (wish->typist.id == surface.id) {
    wish->typist.id = 0;
  } else {
    return; // Someone else types by now.
  }
  follow_typist(app);
}

spfx_ui_cursor app_ui_cursor(const spfx_app *app) {
  return app->ui.over_tool ? app->ui.tool_wish.cursor : app->ui.game_wish.cursor;
}

static void follow_cursor(spfx_app *app) {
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
  if (!app->window.handle) return;
  spfx_ui_cursor cursor = app_ui_cursor(app);
  SDL_Cursor **made = &app->window.cursors[cursor];
  if (!*made) *made = SDL_CreateSystemCursor(system[cursor]);
  if (*made) SDL_SetCursor(*made);
}

static void show_cursor(void *user, spfx_ui_surface surface, spfx_ui_cursor cursor) {
  if ((unsigned)cursor > SPFX_UI_CURSOR_NO) return;
  wish_of(user, surface)->cursor = cursor;
  follow_cursor(user);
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
  spfx_ui_host host = {.user = app, .text_input = text_input, .cursor = show_cursor};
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

// ---- The surfaces ----

static void fill_size(const spfx_app *app, spfx_ui_surface_desc *desc) {
  const spfx_window_info *info = &app->window.info;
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

static void fit(const spfx_app *app, app_layer *layer) {
  if (!layer->surface.id) return;
  fill_size(app, &layer->desc);
  spfx_ui_surface_set(app->ui.ui, layer->surface, &layer->desc);
}

// The look is copied, because every change of the size gives the whole description again.
static void set_layer(spfx_app *app, app_layer *layer, const spfx_ui_surface_desc *desc) {
  spfx_ui_surface_desc fresh = *desc;
  if (!fresh.build) {
    fresh.build = layer->desc.build;
    fresh.user = layer->desc.user;
  }
  if (fresh.prefs) {
    layer->prefs = *fresh.prefs;
    fresh.prefs = &layer->prefs;
  }
  if (fresh.theme) {
    app->ui.theme = *fresh.theme;
    fresh.theme = &app->ui.theme;
  }
  layer->desc = fresh;
  app->stale = true;
  if (layer->surface.id) {
    fit(app, layer);
    return;
  }
  fill_size(app, &layer->desc);
  layer->surface = spfx_ui_surface_create(app->ui.ui, &layer->desc);
}

spfx_ui_surface spfx_app_ui_screen(spfx_app *app, const spfx_ui_surface_desc *desc) {
  spfx_ui *ui = spfx_app_ui(app);
  if (!ui) return (spfx_ui_surface){0};
  if (!desc->build && !app->ui.game.surface.id) return spfx_ui_surface_create(ui, desc); // Says what's wrong.
  set_layer(app, &app->ui.game, desc);
  return app->ui.game.surface;
}

static void set_over_tool(spfx_app *app, bool over) {
  app_ui *u = &app->ui;
  if (u->over_tool == over) return;
  u->over_tool = over;
  // The tool's surface sees for itself that the pointer left. The game's hears of no more moves.
  if (over && u->game.surface.id)
    spfx_ui_feed(u->ui, u->game.surface, &(spfx_ui_event){.type = SPFX_UI_EVENT_POINTER_LEAVE});
  follow_cursor(app);
}

void app_ui_overlay(spfx_app *app, spfx_ui_build_fn build, void *user, const spfx_ui_prefs *prefs) {
  app_ui *u = &app->ui;
  if (!build && !u->tool.surface.id) return;
  if (!spfx_app_ui(app)) return;
  if (build) {
    set_layer(app, &u->tool, &(spfx_ui_surface_desc){.build = build, .user = user, .prefs = prefs});
    return;
  }
  spfx_ui_surface_destroy(u->ui, u->tool.surface);
  u->tool = (app_layer){0};
  bool typed = u->tool_wish.typist.id;
  u->tool_wish = (app_ui_wish){0};
  if (typed) follow_typist(app);
  set_over_tool(app, false);
  app->stale = true;
}

void app_ui_resize(spfx_app *app) {
  fit(app, &app->ui.game);
  fit(app, &app->ui.tool);
}

// ---- Each frame ----

static bool feed(const spfx_app *app, const app_layer *layer, const spfx_ui_event *event) {
  return layer->surface.id && spfx_ui_feed(app->ui.ui, layer->surface, event);
}

bool app_ui_feed(spfx_app *app, const spfx_ui_event *event) {
  app_ui *u = &app->ui;
  if (!u->tool.surface.id) return feed(app, &u->game, event);
  bool taken = feed(app, &u->tool, event);
  switch (event->type) {
  case SPFX_UI_EVENT_POINTER_MOVE:
  case SPFX_UI_EVENT_POINTER_DOWN: set_over_tool(app, taken); break;
  default: break;
  }
  return taken || feed(app, &u->game, event);
}

void app_ui_draw(spfx_app *app, gfx_texture target) {
  const app_ui *u = &app->ui;
  if (u->game.surface.id) ui_render(u->ui, u->game.surface, target, false);
  if (u->tool.surface.id) ui_render(u->ui, u->tool.surface, target, false);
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
