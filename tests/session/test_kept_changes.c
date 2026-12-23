// Closing never loses a change: it is there, still unsaved, after opening again.
#include "support.h"

#include <stdlib.h>

static void open_again(rig *r) {
  rig_close(r);
  rig_open(r);
}

TEST(changes_are_still_there_after_closing_without_saving) {
  rig r;
  rig_start(&r, "kept");
  char *before = rig_read(&r, "scenes/two.scene.toml");
  CHECK(ses_open_scene(r.ses, id_of(SECOND)));
  select_only(&r, FOX);
  CHECK(ses_rename(r.ses, item_of(FOX), "Sir Kept"));
  open_again(&r);
  CHECK_INT(ses_scene(r.ses).value, id_of(SECOND).value); // In the scene that was open.
  CHECK(ses_unsaved(r.ses));
  CHECK_STR(name_of(&r, item_of(FOX)), "Sir Kept");
  CHECK(!problems_with(&r, "Another program", NULL));
  char *file = rig_read(&r, "scenes/two.scene.toml");
  CHECK_STR(file, before); // Still not saved.
  open_again(&r);          // Twice over, and not applied twice.
  CHECK(ses_unsaved(r.ses));
  CHECK_STR(name_of(&r, item_of(FOX)), "Sir Kept");
  CHECK(ses_save(r.ses));
  CHECK(!ses_unsaved(r.ses));
  char *saved = rig_read(&r, "scenes/two.scene.toml");
  CHECK(strstr(saved, "Sir Kept") != NULL);
  open_again(&r);
  CHECK(!ses_unsaved(r.ses));
  CHECK_INT(ses_scene(r.ses).value, id_of(SCENE).value); // Nothing was left behind, so the start scene.
  free(before);
  free(file);
  free(saved);
  rig_end(&r);
}

TEST(a_scene_changed_outside_in_between_loses_nothing_and_says_so) {
  rig r;
  rig_start(&r, "kept-outside");
  CHECK(ses_rename(r.ses, item_of(FOX), "Mine"));
  select_only(&r, SUN);
  CHECK(ses_duplicate_selection(r.ses));
  size_t things = ses_children(r.ses, (ses_item){0}, NULL, 0);
  rig_close(&r);
  char *text = rig_read(&r, "scenes/one.scene.toml");
  char *elm = strstr(text, "name = \"Elm\"");
  CHECK(elm != NULL);
  memcpy(elm + 8, "Ash", 3);
  rig_write(&r, "scenes/one.scene.toml", text);
  free(text);
  rig_open(&r);
  CHECK(ses_unsaved(r.ses));
  CHECK_STR(name_of(&r, item_of(FOX)), "Mine");
  CHECK_STR(name_of(&r, item_of(ELM)), "Ash");
  CHECK_INT(ses_children(r.ses, (ses_item){0}, NULL, 0), things);
  CHECK(problems_with(&r, "Another program changed scenes/one.scene.toml", NULL));
  CHECK(ses_save(r.ses));
  text = rig_read(&r, "scenes/one.scene.toml");
  CHECK(strstr(text, "Mine") && strstr(text, "Ash"));
  free(text);
  rig_end(&r);
}

TEST(a_drag_still_going_on_at_the_close_is_kept) {
  rig r;
  rig_start(&r, "kept-drag");
  rig_ready(&r);
  float x = local_of(&r, FOX).x;
  press(&r, 400, 300);
  move(&r, 464, 300);
  open_again(&r);
  CHECK(ses_unsaved(r.ses));
  CHECK_NEAR(local_of(&r, FOX).x, x + 2, 0.01);
  rig_end(&r);
}

TEST(a_scene_whose_file_went_while_closed_opens_with_the_changes) {
  rig r;
  rig_start(&r, "kept-gone");
  CHECK(ses_rename(r.ses, item_of(FOX), "Mine"));
  rig_close(&r);
  rig_remove(&r, "scenes/one.scene.toml");
  rig_open(&r);
  CHECK_INT(ses_scene(r.ses).value, id_of(SCENE).value);
  CHECK_STR(name_of(&r, item_of(FOX)), "Mine");
  CHECK(problems_with(&r, "removed scenes/one.scene.toml", NULL));
  CHECK(ses_save(r.ses));
  char *text = rig_read(&r, "scenes/one.scene.toml");
  CHECK(strstr(text, "Mine") != NULL);
  free(text);
  rig_end(&r);
}

TEST(a_session_that_forgets_neither_keeps_nor_puts_back) {
  rig r;
  rig_start(&r, "kept-forget");
  CHECK(ses_rename(r.ses, item_of(FOX), "Mine"));
  rig_close(&r);
  ses_session *ses = ses_open(&(ses_desc){.project = r.root, .user_dir = r.user, .forget_unsaved = true});
  CHECK(ses != NULL);
  CHECK(!ses_unsaved(ses));
  CHECK(ses_rename(ses, item_of(ELM), "Gone"));
  ses_close(ses);
  rig_open(&r);
  CHECK_STR(name_of(&r, item_of(FOX)), "Mine");
  CHECK(strcmp(name_of(&r, item_of(ELM)), "Gone") != 0);
  rig_end(&r);
}
