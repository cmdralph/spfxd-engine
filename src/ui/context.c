// The context, its surfaces, and one update: route, build, lay out, repeat, record.
#include "ui/internal.h"

// From assets/fonts, made by cmake/SpfxEmbed.cmake.
extern const unsigned char txt_builtin_font[];
extern const size_t txt_builtin_font_size;

#define POLL_NS 16000000ull // How soon a surface that builds every update asks for the next one.

// ---- Context ----

spfx_ui *spfx_ui_create(const spfx_ui_desc *desc) {
  spfx_ui_desc zero = {0};
  if (!desc) desc = &zero;
  spfx_allocator a = bas_allocator_or_default(desc->allocator);
  txt_desc text = {
      .allocator = a,
      .diag = desc->diag,
      .builtin_ui = {txt_builtin_font, txt_builtin_font_size},
      .language = desc->language,
  };
  if (!desc->bundled_fonts_only) text.os = txt_os_fonts_create(a);
  txt_system *system = txt_create(&text);
  if (!system) return NULL; // Already reported.

  spfx_ui *ui = BAS_NEW(a, spfx_ui);
  ui->allocator = a;
  ui->diag = desc->diag;
  ui->text = system;
  ui->audit = desc->audit_redraw;
  ui->system_fonts = !desc->bundled_fonts_only;
  if (desc->host) ui->host = *desc->host;
  if (desc->theme)
    ui->usual.theme = *desc->theme;
  else
    spfx_ui_theme_default(&ui->usual.theme);
  bas_slots_init(&ui->surface_slots, a);
  ui_styles_init(ui);
  return ui;
}

static void surface_free(spfx_ui *ui, uint32_t index) {
  ui_surface *s = ui->surfaces[index];
  if (s->pointer_locked) ui_pointer_lock(ui, s, false);
  ui_text_input(ui, s, NULL);
  bas_slots_remove(&ui->surface_slots, s->handle.id);
  ui->surfaces[index] = NULL;
  ui_nodes_free(ui, s);
  bas_map_free(&s->by_id);
  for (int i = 0; i < 2; i++) bas_arena_free(&s->build_arenas[i]);
  bas_arena_free(&s->event_text);
  BAS_ARRAY_FREE(ui->allocator, &s->free_nodes);
  BAS_ARRAY_FREE(ui->allocator, &s->order);
  BAS_ARRAY_FREE(ui->allocator, &s->painted);
  BAS_ARRAY_FREE(ui->allocator, &s->waiting);
  BAS_ARRAY_FREE(ui->allocator, &s->events);
  BAS_ARRAY_FREE(ui->allocator, &s->shortcuts);
  BAS_ARRAY_FREE(ui->allocator, &s->quads);
  BAS_ARRAY_FREE(ui->allocator, &s->cmds);
  if (s->scheme) BAS_DELETE(ui->allocator, s->scheme);
  BAS_DELETE(ui->allocator, s);
}

void spfx_ui_destroy(spfx_ui *ui) {
  if (!ui) return;
  BAS_ASSERT(!ui->updating, "A UI can't be destroyed while it updates.");
  if (ui->updating) return;
  for (uint32_t i = 0; i < UI_MAX_SURFACES; i++)
    if (ui->surfaces[i]) surface_free(ui, i);
  if (ui->painter.destroy) ui->painter.destroy(ui->painter.user);
  bas_slots_free(&ui->surface_slots);
  BAS_ARRAY_FREE(ui->allocator, &ui->styles);
  bas_free(ui->allocator, ui->clipboard, ui->clipboard_size);
  txt_destroy(ui->text);
  BAS_DELETE(ui->allocator, ui);
}

uint16_t spfx_ui_font_add(spfx_ui *ui, const void *data, size_t size) {
  uint16_t id = txt_font_add(ui->text, (spfx_bytes){data, size}).id;
  if (id) ui_changed(ui);
  return id;
}

void ui_set_painter(spfx_ui *ui, ui_painter painter) {
  if (ui->painter.destroy) ui->painter.destroy(ui->painter.user);
  ui->painter = painter;
}

void ui_render(spfx_ui *ui, spfx_ui_surface surface, gfx_texture target, bool clear) {
  ui_surface *s = ui_surface_of(ui, surface);
  if (!s || !ui->painter.draw) return;
  txt_atlas atlas;
  txt_atlas_get(ui->text, &atlas);
  if (atlas.dirty_w > 0 && atlas.dirty_h > 0) {
    ui->painter.atlas(ui->painter.user, &atlas);
    txt_atlas_uploaded(ui->text);
  }
  ui->painter.draw(ui->painter.user, &s->list, target, clear);
}

const ui_draw_list *ui_surface_list(const spfx_ui *ui, spfx_ui_surface surface) {
  uint32_t index;
  return bas_slots_find(&ui->surface_slots, surface.id, &index) ? &ui->surfaces[index]->list : NULL;
}

// ---- Surfaces ----

ui_surface *ui_surface_of(spfx_ui *ui, spfx_ui_surface surface) {
  uint32_t index;
  if (bas_slots_find(&ui->surface_slots, surface.id, &index)) return ui->surfaces[index];
  if (!ui->said_dead) {
    ui->said_dead = true;
    bas_report(
        ui->diag,
        (spfx_diag){.severity = SPFX_WARNING,
                    .code = "ui.dead-surface",
                    .hint = "Forget the handle when you destroy a surface. This is reported only once."},
        "The program used a UI surface that doesn't exist or was destroyed.");
  }
  return NULL;
}

ui_node *ui_find_node(const spfx_ui *ui, uint64_t id, ui_surface **surface) {
  ui_surface *s = ui->building;
  ui_node *node = s ? ui_node_by_id(s, id) : NULL;
  for (uint32_t i = 0; !node && i < UI_MAX_SURFACES; i++) {
    s = ui->surfaces[i];
    if (s && s != ui->building) node = ui_node_by_id(s, id);
  }
  if (surface) *surface = node ? s : NULL;
  return node;
}

static float positive(float v) {
  return v > 0 && v <= 1e7f ? v : 0; // False for NaN.
}

static void surface_measure(const spfx_ui *ui, ui_surface *s) {
  spfx_ui_surface_desc *d = &s->desc;
  d->width = positive(d->width);
  d->height = positive(d->height);
  float scale = positive(d->scale), zoom = positive(ui_scheme_of(ui, s)->prefs.zoom);
  s->scale = BAS_MIN(BAS_MAX((scale > 0 ? scale : 1) * (zoom > 0 ? zoom : 1), 0.1f), 32.0f);
  s->size = (spfx_vec2){d->width / s->scale, d->height / s->scale};
}

// Takes over everything but the pointers to the look, which are the caller's.
static void surface_describe(spfx_ui *ui, ui_surface *s, const spfx_ui_surface_desc *desc) {
  s->desc = *desc;
  s->desc.theme = NULL;
  s->desc.prefs = NULL;
  ui_scheme_set(ui, s, desc->theme, desc->prefs);
  surface_measure(ui, s);
}

spfx_ui_surface spfx_ui_surface_create(spfx_ui *ui, const spfx_ui_surface_desc *desc) {
  const char *problem = !desc || !desc->build                       ? "has no build function"
                        : ui->surface_slots.live >= UI_MAX_SURFACES ? "is one more than the limit of 64"
                                                                    : NULL;
  if (problem) {
    bas_report(ui->diag,
               (spfx_diag){.severity = SPFX_ERROR,
                           .code = "ui.surface-refused",
                           .hint = "Set `build` to the function that describes the surface, and destroy "
                                   "surfaces you no longer show."},
               "A UI surface wasn't made, because it %s.", problem);
    return (spfx_ui_surface){0};
  }
  uint32_t index;
  uint64_t handle = bas_slots_add(&ui->surface_slots, &index);
  ui_surface *s = BAS_NEW(ui->allocator, ui_surface);
  ui->surfaces[index] = s;
  s->handle.id = handle;
  s->dirty = s->force_present = true;
  s->wake_ns = UINT64_MAX;
  s->cursor = SPFX_UI_CURSOR_ARROW;
  bas_map_init(&s->by_id, ui->allocator);
  for (int i = 0; i < 2; i++) bas_arena_init(&s->build_arenas[i], ui->allocator, 0);
  bas_arena_init(&s->event_text, ui->allocator, 4096);
  surface_describe(ui, s, desc);
  return s->handle;
}

void spfx_ui_surface_destroy(spfx_ui *ui, spfx_ui_surface surface) {
  ui_surface *s = ui_surface_of(ui, surface);
  if (!s) return;
  if (ui->updating) {
    s->doomed = true;
    return;
  }
  uint32_t index;
  if (bas_slots_find(&ui->surface_slots, surface.id, &index)) surface_free(ui, index);
}

void spfx_ui_surface_set(spfx_ui *ui, spfx_ui_surface surface, const spfx_ui_surface_desc *desc) {
  ui_surface *s = ui_surface_of(ui, surface);
  if (!s || !desc) return;
  spfx_ui_build_fn build = s->desc.build;
  void *user = s->desc.user;
  surface_describe(ui, s, desc);
  if (!desc->build) {
    s->desc.build = build;
    s->desc.user = user;
  }
  s->dirty = s->force_present = true;
}

void spfx_ui_invalidate(spfx_ui *ui, spfx_ui_surface surface) {
  if (surface.id) {
    ui_surface *s = ui_surface_of(ui, surface);
    if (s) s->dirty = s->force_present = true;
    return;
  }
  for (uint32_t i = 0; i < UI_MAX_SURFACES; i++)
    if (ui->surfaces[i]) ui->surfaces[i]->dirty = ui->surfaces[i]->force_present = true;
}

void ui_changed(spfx_ui *ui) {
  for (uint32_t i = 0; i < UI_MAX_SURFACES; i++)
    if (ui->surfaces[i]) surface_measure(ui, ui->surfaces[i]);
  spfx_ui_invalidate(ui, (spfx_ui_surface){0});
}

// ---- Update ----

static uint64_t hash_text(const char *text, uint64_t seed) {
  return text ? bas_hash(text, strlen(text), seed) : seed;
}

// What audit mode compares to name the box that changed. Custom drawing shows only in the draw list.
static void hash_looks(ui_surface *s) {
  for (int i = 0; i < s->order.count; i++) {
    ui_node *n = ui_at(s, s->order.items[i]);
    const ui_decl *d = &n->decl;
    uint64_t parts[] = {n->id,       d->box.image.id, d->box.flags, d->box.style,
                        d->box.icon, d->state,        n->disabled,  0};
    parts[7] = hash_text(d->value, hash_text(d->box.text, 1));
    n->looks = bas_hash(&n->rect, sizeof(n->rect), bas_hash(parts, sizeof(parts), 0));
  }
}

static void build_once(spfx_ui *ui, ui_surface *s) {
  s->dirty = false;
  s->wake_ns = UINT64_MAX;
  ui_build_begin(ui, s);
  s->desc.build(ui, s->desc.user);
  ui_tooltip(ui);
  ui_build_end(ui, s);
  ui_layout(ui, s);
  uint64_t hot = s->hot;
  ui_hover(ui, s);
  // Something else came under the pointer, and the program may show that.
  if (s->hot != hot) s->dirty = true;
}

// Runs passes until nothing new happened. What is left over waits for the next update.
static void build_passes(spfx_ui *ui, ui_surface *s) {
  bool again = true;
  for (int pass = 0; pass < UI_MAX_PASSES; pass++) {
    bool consumed = false, signalled = ui_route(ui, s, &consumed);
    if (pass && !signalled && !consumed && !again) return;
    build_once(ui, s);
    if (s->doomed) return;
    // The pass after a signal shows what the program made of it.
    again = signalled || s->dirty;
  }
  if (again || s->event_head < s->events.count) {
    s->dirty = true;
    s->wake_ns = 0;
  }
}

// Builds a surface that nothing asked to build, to see whether the program changed what it shows without
// saying so.
static void audit_surface(spfx_ui *ui, ui_surface *s) {
  uint64_t drawn = s->list.hash;
  BAS_ARRAY(uint64_t) before = {0};
  BAS_RESERVE(ui->allocator, &before, s->order.count + 1);
  for (int i = 0; i < s->order.count; i++) before.items[i] = ui_at(s, s->order.items[i])->looks;
  before.count = s->order.count;
  build_passes(ui, s);
  if (!s->doomed) {
    hash_looks(s);
    ui_record(ui, s);
    const ui_node *differs = NULL;
    for (int i = 0; i < s->order.count && !differs; i++) {
      const ui_node *n = ui_at(s, s->order.items[i]);
      if (i >= before.count || before.items[i] != n->looks) differs = n;
    }
    if (!differs && (before.count != s->order.count || drawn != s->list.hash)) differs = ui_at(s, s->root);
    if (differs && s->audit_reported != differs->id) {
      s->audit_reported = differs->id;
      const char *name = ui_name_of(differs);
      if (!name[0] && differs->decl.box.id) name = differs->decl.box.id;
      bas_report(ui->diag,
                 (spfx_diag){.severity = SPFX_WARNING,
                             .code = "ui.missed-invalidate",
                             .hint = "Call spfx_ui_invalidate after changing data that an on_demand surface "
                                     "shows."},
                 "The box \"%s\" changed, but its surface wasn't told, so the change would have stayed "
                 "invisible.",
                 differs->index == s->root ? "(whole surface)" : name);
    }
  }
  BAS_ARRAY_FREE(ui->allocator, &before);
}

// True if the surface was built, so its draw list is new.
static bool update_surface(spfx_ui *ui, ui_surface *s) {
  if (s->desc.width < 1 || s->desc.height < 1) {
    ui_release_pointer(ui, s);
    s->event_head = s->events.count = 0;
    s->wake_ns = UINT64_MAX;
    return false;
  }
  bool due = s->wake_ns <= ui->now_ns, events = s->event_head < s->events.count;
  if (s->desc.on_demand && s->built && !s->dirty && !due && !events) {
    if (ui->audit) audit_surface(ui, s);
    return ui->audit;
  }
  ui_pan_step(ui, s);
  build_passes(ui, s);
  s->built = true;
  if (s->gliding) s->wake_ns = 0;
  if (ui->audit) hash_looks(s);
  return true;
}

static void sweep(spfx_ui *ui) {
  for (uint32_t i = 0; i < UI_MAX_SURFACES; i++)
    if (ui->surfaces[i] && ui->surfaces[i]->doomed) surface_free(ui, i);
}

static uint32_t atlas_epoch(const spfx_ui *ui) {
  txt_atlas atlas;
  txt_atlas_get(ui->text, &atlas);
  return atlas.epoch;
}

spfx_ui_update_result spfx_ui_update(spfx_ui *ui, uint64_t now_ns) {
  spfx_ui_update_result result = {.wake_after_ns = SPFX_UI_SLEEP};
  BAS_ASSERT(!ui->updating, "spfx_ui_update can't be called from a build function.");
  if (ui->updating) return result;
  ui->updating = true;
  ui->now_ns = now_ns;
  ui->frame++;
  bool waited = txt_pending(ui->text); // For a font, with boxes in place of letters.
  txt_frame(ui->text);

  uint64_t was[UI_MAX_SURFACES] = {0};
  uint32_t epoch = atlas_epoch(ui);
  for (uint32_t i = 0; i < UI_MAX_SURFACES; i++) {
    ui_surface *s = ui->surfaces[i];
    if (!s) continue;
    was[i] = s->list.hash;
    if (waited && s->built) s->dirty = true; // Letters can have other sizes than their boxes.
    ui_scheme_use(ui, s);
    if (s->doomed || !update_surface(ui, s) || s->doomed) continue;
    ui_fade(ui, s);
    ui_record(ui, s);
    ui_show_cursor(ui, s);
    const ui_node *focus = ui_node_by_id(s, s->focus);
    if (!focus || !(focus->decl.keys & UI_KEYS_TEXT)) ui_text_input(ui, s, NULL);
  }
  // Glyphs moved: every list that was written before is stale, also those of surfaces that didn't build. A
  // second round finds them all in the new atlas unless one screen needs more than it holds.
  for (int round = 0; round < 2 && atlas_epoch(ui) != epoch; round++) {
    epoch = atlas_epoch(ui);
    for (uint32_t i = 0; i < UI_MAX_SURFACES; i++) {
      ui_surface *s = ui->surfaces[i];
      if (!s || s->doomed || !s->built) continue;
      s->force_present = true;
      ui_scheme_use(ui, s);
      ui_record(ui, s);
    }
  }
  ui_scheme_use(ui, NULL);

  for (uint32_t i = 0; i < UI_MAX_SURFACES; i++) {
    ui_surface *s = ui->surfaces[i];
    if (!s || s->doomed || s->desc.width < 1 || s->desc.height < 1) continue;
    ui_signals_clear(s);
    if (s->force_present || s->list.hash != was[i]) result.redraw = true;
    s->force_present = false;
    // A surface built after this one may have changed what it shows, or sent it something.
    if (s->dirty || s->event_head < s->events.count) s->wake_ns = 0;
    uint64_t wait = s->wake_ns == UINT64_MAX ? SPFX_UI_SLEEP : s->wake_ns > now_ns ? s->wake_ns - now_ns : 0;
    if (!s->desc.on_demand) wait = BAS_MIN(wait, POLL_NS);
    result.wake_after_ns = BAS_MIN(result.wake_after_ns, wait);
  }
  if (txt_pending(ui->text)) result.wake_after_ns = 0;
  ui->updating = false;
  sweep(ui);
  return result;
}
