// The interface is meant to cost under 1 ms a frame at 2,000 boxes: docs/modules/ui.md. Everything up to the
// finished draw list is measured; drawing that is the graphics card's work.
#include "bench.h"
#include "ui/internal.h"

#include <spfx/ui_widgets.h>

#define ROWS   500 // Of four boxes each, all on screen.
#define WARMUP 40  // Updates before the first one that counts, so that fonts and memory are ready.
#define FRAME  16000000u

typedef struct page {
  int64_t shown; // What the values are made of.
} page;

static void build_page(spfx_ui *ui, void *user) {
  const page *p = user;
  spfx_ui_begin(
      ui, &(spfx_ui_box){
              .id = "page", .style = SPFX_UI_STYLE_PANEL, .width = SPFX_UI_GROW, .height = SPFX_UI_GROW});
  for (int i = 0; i < ROWS; i++) {
    char value[32];
    // Only the first one changes from frame to frame.
    snprintf(value, sizeof(value), "%lld m/s", (long long)(i ? i : p->shown % 1000));
    spfx_ui_begin(ui, &(spfx_ui_box){.key = (uint64_t)i + 1,
                                     .layout = SPFX_UI_ROW,
                                     .width = SPFX_UI_GROW,
                                     .gap = SPFX_UI_TOKEN(SPACE_S)});
    spfx_ui_leaf(ui, &(spfx_ui_box){.text = "Smoothing", .width = SPFX_UI_TOKEN(LABEL_W)});
    spfx_ui_leaf(ui, &(spfx_ui_box){
                         .id = "value", .text = value, .style = SPFX_UI_STYLE_FIELD, .width = SPFX_UI_GROW});
    spfx_ui_button(ui, "Keep", NULL);
    spfx_ui_end(ui);
  }
  spfx_ui_end(ui);
}

static void build_list(spfx_ui *ui, void *user) {
  (void)user;
  spfx_ui_list_begin(ui, "rows", &(spfx_ui_list_desc){.count = 100000});
  int64_t row;
  while (spfx_ui_list_next(ui, &row)) {
    char text[32];
    snprintf(text, sizeof(text), "Row %lld", (long long)row);
    spfx_ui_leaf(ui, &(spfx_ui_box){.text = text});
  }
  spfx_ui_list_end(ui);
}

typedef enum change { NOTHING, ONE_NUMBER, EVERYTHING, SCROLLING } change;

static bool measure(const char *what, change changes) {
  spfx_ui *ui = spfx_ui_create(&(spfx_ui_desc){.bundled_fonts_only = true});
  if (!ui) return false;
  page p = {0};
  bool list = changes == SCROLLING;
  spfx_ui_surface surface =
      spfx_ui_surface_create(ui, &(spfx_ui_surface_desc){.width = 800,
                                                         .height = list ? 1000 : ROWS * 30,
                                                         .build = list ? build_list : build_page,
                                                         .user = &p});
  bench_series times = {0};
  uint64_t now = FRAME;
  for (int i = 0; i < WARMUP + BENCH_ROUNDS; i++, now += FRAME) {
    if (changes == ONE_NUMBER) p.shown = i;
    if (changes == EVERYTHING) // Every text is measured and drawn at a size it didn't have the frame before.
      spfx_ui_set_prefs(ui, &(spfx_ui_prefs){.dark = i & 1, .density = (uint8_t)(i & 1)});
    if (list)
      spfx_ui_feed(ui, surface, &(spfx_ui_event){.type = SPFX_UI_EVENT_SCROLL, .x = 100, .y = 100, .dy = 9});
    double start = bench_ms();
    spfx_ui_update(ui, now);
    if (i >= WARMUP) bench_add(&times, bench_ms() - start);
  }
  const ui_surface *s = ui_surface_of(ui, surface);
  bool complete = s->order.count > (list ? 30 : 4 * ROWS); // Or something else was measured.
  if (!complete) printf("Only %d boxes were built.\n", s->order.count);
  spfx_ui_destroy(ui);
  return bench_report(what, &times, "ms", 1, 4) && complete;
}

int main(void) {
  bool ok = measure("2,000 boxes, built again though nothing changed", NOTHING);
  ok &= measure("2,000 boxes, one number changed", ONE_NUMBER);
  ok &= measure("2,000 boxes, another theme and size every time", EVERYTHING);
  ok &= measure("scrolling a list of 100,000 rows", SCROLLING);
  return ok ? 0 : 1;
}
