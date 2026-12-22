// What the toolkit asks of the program around it: clipboard, text input, pointer lock and cursor. Each call
// is made only when something changed, so widgets may repeat theirs every build.
#include "ui/internal.h"

void ui_clipboard_write(spfx_ui *ui, const char *text) {
  if (ui->host.clipboard_write) {
    ui->host.clipboard_write(ui->host.user, text);
    return;
  }
  size_t size = strlen(text) + 1;
  if (size != ui->clipboard_size) {
    bas_free(ui->allocator, ui->clipboard, ui->clipboard_size);
    ui->clipboard = bas_alloc(ui->allocator, size);
    ui->clipboard_size = size;
  }
  memcpy(ui->clipboard, text, size);
}

void ui_clipboard_read(spfx_ui *ui, ui_surface *surface) {
  if (ui->host.clipboard_read)
    ui->host.clipboard_read(ui->host.user, surface->handle);
  else if (!ui->host.clipboard_write && ui->clipboard)
    spfx_ui_feed(ui, surface->handle, &(spfx_ui_event){.type = SPFX_UI_EVENT_PASTE, .text = ui->clipboard});
}

void ui_text_input(spfx_ui *ui, ui_surface *surface, const spfx_rect *caret) {
  if (!caret && !surface->text_input_on) return;
  spfx_rect pixels = {0};
  if (caret) {
    float k = surface->scale;
    pixels = (spfx_rect){caret->x * k, caret->y * k, caret->w * k, caret->h * k};
    const spfx_rect *at = &surface->text_input_at;
    if (surface->text_input_on && at->x == pixels.x && at->y == pixels.y && at->w == pixels.w &&
        at->h == pixels.h)
      return;
  }
  surface->text_input_on = caret != NULL;
  surface->text_input_at = pixels;
  if (ui->host.text_input) ui->host.text_input(ui->host.user, surface->handle, caret ? &pixels : NULL);
}

void ui_pointer_lock(spfx_ui *ui, ui_surface *surface, bool locked) {
  if (surface->pointer_locked == locked) return;
  surface->pointer_locked = locked;
  if (ui->host.pointer_lock) ui->host.pointer_lock(ui->host.user, surface->handle, locked);
}

void ui_show_cursor(spfx_ui *ui, ui_surface *surface) {
  const ui_node *node = ui_node_by_id(surface, surface->active ? surface->active : surface->hot);
  spfx_ui_cursor cursor = node ? (spfx_ui_cursor)node->decl.cursor : SPFX_UI_CURSOR_ARROW;
  if (surface->cursor == cursor) return;
  surface->cursor = cursor;
  if (ui->host.cursor) ui->host.cursor(ui->host.user, surface->handle, cursor);
}
