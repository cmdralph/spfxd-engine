// A box can tell that the keyboard is somewhere in it, without knowing what is in it.
#include "helpers.h"

typedef struct app {
  bool within[2], itself[2], gone;
} app;

static void part(spfx_ui *ui, app *a, int i) {
  static const char *const names[] = {"First part", "Second part"};
  static const char *const buttons[] = {"One", "Two"};
  spfx_ui_begin(ui, UI_BOX(.id = names[i], .label = names[i]));
  spfx_ui_button(ui, buttons[i], NULL);
  if (i == 0 && spfx_ui_button(ui, "More", NULL)) spfx_ui_popup_open(ui, "more");
  if (i == 0 && spfx_ui_popup_begin(ui, "more", NULL)) {
    spfx_ui_button(ui, "Inside", NULL);
    spfx_ui_popup_end(ui);
  }
  spfx_ui_end(ui);
  spfx_ui_signal signal = spfx_ui_get_signal(ui, spfx_ui_last_id(ui));
  a->within[i] = signal.focus_within;
  a->itself[i] = signal.focused;
}

static void build(spfx_ui *ui, void *user) {
  app *a = user;
  a->within[0] = a->within[1] = false;
  spfx_ui_begin(ui, UI_BOX(.width = SPFX_UI_GROW, .height = SPFX_UI_GROW));
  part(ui, a, 0);
  if (!a->gone) part(ui, a, 1);
  spfx_ui_button(ui, "Outside", NULL);
  spfx_ui_end(ui);
}

static void focus_on(ui_fixture *f, const char *path) {
  CHECK(act(f, path, SPFX_UI_ACT_FOCUS, NULL));
  settle(f);
}

TEST(a_box_knows_that_the_focus_is_in_it) {
  app a = {0};
  ui_fixture f;
  ui_fixture_open(&f, 400, 300, build, &a);
  settle(&f);
  CHECK(!a.within[0] && !a.within[1]); // Nothing has it.
  focus_on(&f, "First part/One");
  CHECK(a.within[0] && !a.within[1]);
  CHECK(!a.itself[0]);
  focus_on(&f, "Second part/Two");
  CHECK(!a.within[0] && a.within[1]);
  focus_on(&f, "Outside");
  CHECK(!a.within[0] && !a.within[1]);
  ui_fixture_close(&f);
}

TEST(what_opened_from_a_box_is_still_in_it) {
  app a = {0};
  ui_fixture f;
  ui_fixture_open(&f, 400, 300, build, &a);
  settle(&f);
  focus_on(&f, "First part/More");
  press(&f, SPFX_UI_KEY_ENTER, 0);
  settle(&f);
  SEES(&f, "button \"Inside\"");
  CHECK(a.within[0]);
  press(&f, SPFX_UI_KEY_ESCAPE, 0);
  settle(&f);
  LACKS(&f, "button \"Inside\"");
  CHECK(a.within[0]); // The focus went back to the button.
  ui_fixture_close(&f);
}

TEST(a_box_that_goes_takes_nothing_with_it) {
  app a = {0};
  ui_fixture f;
  ui_fixture_open(&f, 400, 300, build, &a);
  settle(&f);
  focus_on(&f, "Second part/Two");
  a.gone = true;
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  CHECK(!a.within[1]);
  a.gone = false;
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  CHECK(!a.within[1]); // It is a new one, and the focus went elsewhere.
  ui_fixture_close(&f);
}
