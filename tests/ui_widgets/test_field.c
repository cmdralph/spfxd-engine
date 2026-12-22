// The text field: the phases of an edit however it ends, composition, undo, pasting, and who gets a key.
#include "helpers.h"

typedef struct form {
  char name[8], note[64];
  story name_story;
  bool hidden, disabled, mixed;
  int undos;
  spfx_rect caret;
  int inputs, stops;
} form;

static void build(spfx_ui *ui, void *user) {
  form *a = user;
  uint32_t flags = (a->disabled ? SPFX_UI_DISABLED : 0u) | (a->mixed ? SPFX_UI_MIXED : 0u);
  spfx_ui_begin(ui, NULL); // The root stacks its children; this lays them out below each other.
  if (!a->hidden)
    note(&a->name_story,
         spfx_ui_field(ui, "Name", a->name, sizeof(a->name),
                       &(spfx_ui_field_desc){.box = {.width = SPFX_UI_PT(200), .flags = flags},
                                             .placeholder = "Unnamed"}));
  spfx_ui_field(ui, "Note", a->note, sizeof(a->note), NULL);
  spfx_ui_button(ui, "Other", NULL);
  spfx_ui_end(ui);
  if (spfx_ui_shortcut(ui, SPFX_UI_MOD_PRIMARY, 'z')) a->undos++;
}

static void text_input(void *user, spfx_ui_surface surface, const spfx_rect *caret) {
  form *a = *(form **)user;
  (void)surface;
  if (caret) {
    a->caret = *caret;
    a->inputs++;
  } else {
    a->stops++;
  }
}

static form *host_form;

static void open_form(ui_fixture *f, form *a) {
  host_form = a;
  spfx_ui_host host = {.user = &host_form, .text_input = text_input};
  ui_fixture_open_with(f, &(spfx_ui_desc){.host = &host},
                       &(spfx_ui_surface_desc){.width = 400, .height = 300, .build = build, .user = a});
  settle(f);
}

TEST(a_field_reports_began_changed_and_committed) {
  form a = {0};
  ui_fixture f;
  open_form(&f, &a);
  SEES(&f, "textfield \"Name\"");
  click(&f, "Name");
  CHECK_STR(a.name_story.text, "");
  CHECK(a.inputs > 0);
  write_text(&f, "ab");
  write_text(&f, "c");
  CHECK_STR(a.name, "abc");
  CHECK(spfx_ui_is_editing(f.ui));
  press(&f, SPFX_UI_KEY_ENTER, 0);
  settle(&f);
  CHECK_STR(a.name_story.text, "BC C K");
  CHECK(!spfx_ui_is_editing(f.ui));
  LACKS(&f, "focused"); // It was clicked into, so Enter gives the keys back.
  CHECK(a.stops > 0);
  ui_fixture_close(&f);
}

TEST(a_click_elsewhere_commits_once) {
  form a = {0};
  ui_fixture f;
  open_form(&f, &a);
  click(&f, "Name");
  write_text(&f, "x");
  click(&f, "Other");
  settle(&f);
  CHECK_STR(a.name_story.text, "BC K");
  CHECK_STR(a.name, "x");
  ui_fixture_close(&f);
}

TEST(tab_to_a_field_selects_all_and_keeps_the_focus_after_enter) {
  form a = {.name = "old"};
  ui_fixture f;
  open_form(&f, &a);
  click(&f, "Name");
  press(&f, SPFX_UI_KEY_TAB, 0); // To the note, by key.
  press(&f, SPFX_UI_KEY_TAB, SPFX_UI_MOD_SHIFT);
  write_text(&f, "new");
  press(&f, SPFX_UI_KEY_ENTER, 0);
  settle(&f);
  CHECK_STR(a.name, "new");
  CHECK_STR(a.name_story.text, "BC K");
  SEES(&f, "textfield \"Name\" value=\"new\" focused");
  ui_fixture_close(&f);
}

TEST(escape_brings_the_old_text_back) {
  form a = {.name = "old"};
  ui_fixture f;
  open_form(&f, &a);
  click(&f, "Name");
  press(&f, SPFX_UI_KEY_END, 0);
  write_text(&f, "!");
  CHECK_STR(a.name, "old!");
  press(&f, SPFX_UI_KEY_ESCAPE, 0);
  settle(&f);
  CHECK_STR(a.name, "old");
  CHECK_STR(a.name_story.text, "BC CX");
  ui_fixture_close(&f);
}

TEST(a_field_that_vanishes_reports_no_end) {
  form a = {0};
  ui_fixture f;
  open_form(&f, &a);
  click(&f, "Name");
  write_text(&f, "x");
  CHECK(spfx_ui_is_editing(f.ui));
  a.hidden = true;
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  CHECK_STR(a.name_story.text, "BC");
  CHECK(!spfx_ui_is_editing(f.ui));
  ui_fixture_close(&f);
}

TEST(a_composition_reaches_the_buffer_only_when_committed) {
  form a = {0};
  ui_fixture f;
  open_form(&f, &a);
  click(&f, "Name");
  spfx_ui_feed(f.ui, f.surface,
               &(spfx_ui_event){.type = SPFX_UI_EVENT_COMPOSITION, .text = "ni", .sel_start = 2});
  settle(&f);
  CHECK_STR(a.name, "");
  CHECK_STR(a.name_story.text, "");
  SEES(&f, "textfield \"Name\" value=\"ni\"");
  spfx_rect box = ui_rect_at(&f, "Name");
  CHECK(a.caret.h > 0 && a.caret.x > box.x && a.caret.x < box.x + box.w && a.caret.y >= box.y);
  press(&f, SPFX_UI_KEY_ENTER, 0); // The input method's key, not ours.
  CHECK_STR(a.name_story.text, "");
  write_text(&f, "\xE3\x81\xAB");
  CHECK_STR(a.name, "\xE3\x81\xAB");
  CHECK_STR(a.name_story.text, "BC");
  ui_fixture_close(&f);
}

TEST(leaving_commits_a_running_composition) {
  form a = {0};
  ui_fixture f;
  open_form(&f, &a);
  click(&f, "Name");
  spfx_ui_feed(f.ui, f.surface,
               &(spfx_ui_event){.type = SPFX_UI_EVENT_COMPOSITION, .text = "ka", .sel_start = -1});
  settle(&f);
  click(&f, "Other");
  settle(&f);
  CHECK_STR(a.name, "ka");
  CHECK_STR(a.name_story.text, "BCK");
  ui_fixture_close(&f);
}

TEST(undo_steps_through_bursts_of_typing) {
  form a = {0};
  ui_fixture f;
  open_form(&f, &a);
  click(&f, "Name");
  write_text(&f, "a");
  write_text(&f, "b");
  wait_ms(&f, 2000);
  write_text(&f, "c");
  press(&f, 'z', SPFX_UI_MOD_PRIMARY);
  CHECK_STR(a.name, "ab");
  press(&f, 'z', SPFX_UI_MOD_PRIMARY);
  CHECK_STR(a.name, "");
  press(&f, 'y', SPFX_UI_MOD_PRIMARY);
  CHECK_STR(a.name, "ab");
  CHECK_INT(a.undos, 0); // The program's undo stayed out of it.
  ui_fixture_close(&f);
}

TEST(a_field_that_is_not_edited_leaves_undo_to_the_program) {
  form a = {.name = "keep"};
  ui_fixture f;
  open_form(&f, &a);
  click(&f, "Name");
  press(&f, 'z', SPFX_UI_MOD_PRIMARY);
  settle(&f);
  CHECK_INT(a.undos, 1);
  CHECK_STR(a.name, "keep");
  ui_fixture_close(&f);
}

TEST(a_paste_is_cut_between_graphemes) {
  form a = {0};
  ui_fixture f;
  open_form(&f, &a);
  click(&f, "Name");
  // Five letters and then an e with its accent apart: six bytes fit, the cluster doesn't in two of them.
  paste(&f, "abcde\xC3\xA9"
            "f");
  CHECK_STR(a.name, "abcde\xC3\xA9");
  press(&f, 'a', SPFX_UI_MOD_PRIMARY);
  paste(&f, "abcde"
            "e\xCC\x81");
  CHECK_STR(a.name, "abcde");
  ui_fixture_close(&f);
}

TEST(a_field_follows_its_buffer_until_the_user_types) {
  form a = {.name = "one"};
  ui_fixture f;
  open_form(&f, &a);
  memcpy(a.name, "two", 4);
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  SEES(&f, "value=\"two\"");
  click(&f, "Name");
  press(&f, SPFX_UI_KEY_END, 0);
  write_text(&f, "x");
  memcpy(a.name, "out", 4);
  spfx_ui_invalidate(f.ui, f.surface);
  settle(&f);
  CHECK_STR(a.name, "twox");
  ui_fixture_close(&f);
}

TEST(a_performed_value_is_a_whole_edit) {
  form a = {.name = "old"};
  ui_fixture f;
  open_form(&f, &a);
  CHECK(act(&f, "Name", SPFX_UI_ACT_SET_VALUE, "set by a test"));
  CHECK_STR(a.name, "set by "); // Cut to fit.
  CHECK_STR(a.name_story.text, "BCK");
  ui_fixture_close(&f);
}

TEST(a_disabled_field_takes_nothing) {
  form a = {.name = "old", .disabled = true};
  ui_fixture f;
  open_form(&f, &a);
  SEES(&f, "disabled");
  CHECK(!act(&f, "Name", SPFX_UI_ACT_SET_VALUE, "x"));
  click(&f, "Name");
  write_text(&f, "x");
  CHECK_STR(a.name, "old");
  CHECK_STR(a.name_story.text, "");
  ui_fixture_close(&f);
}

TEST(a_mixed_field_starts_empty) {
  form a = {.name = "first", .mixed = true};
  ui_fixture f;
  open_form(&f, &a);
  SEES(&f, "textfield \"Name\" value=\"\" mixed");
  CHECK_STR(a.name, "first");
  click(&f, "Name");
  write_text(&f, "z");
  CHECK_STR(a.name, "z");
  ui_fixture_close(&f);
}
