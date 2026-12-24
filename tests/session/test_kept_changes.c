// Closing never loses a change: it is there, still unsaved, after opening again.
#include "support.h"

#include "project/project.h"

#include <SDL3/SDL.h>
#include <stdlib.h>

#ifdef _WIN32
#include <io.h>
#define dup    _dup
#define dup2   _dup2
#define fileno _fileno
#define close  _close
#else
#include <unistd.h>
#endif

#define NOT_KEPT "scenes/one.scene.toml were not kept for the next start, because another window"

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
  CHECK_INT(ses_came_back(r.ses), SES_BACK_NOT); // They were there from the start.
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

// Closes one of the windows and returns what that printed. Freed with free().
static char *printed_by_close(rig *r) {
  char path[1024];
  snprintf(path, sizeof(path), "%s/printed.txt", r->base);
  fflush(stderr);
  int kept = dup(fileno(stderr));
  FILE *file = fopen(path, "wb");
  CHECK(file && dup2(fileno(file), fileno(stderr)) >= 0);
  rig_close(r);
  fflush(stderr);
  dup2(kept, fileno(stderr));
  close(kept);
  if (file) fclose(file);
  return rig_read(r, "../printed.txt");
}

// The first window looks after what is unsaved. The second one can only leave a copy, and says so.
TEST(what_a_close_has_to_say_is_printed_and_said_at_the_next_open) {
  rig r, other;
  rig_start(&r, "kept-said");
  CHECK(ses_rename(r.ses, item_of(FOX), "Mine"));
  char *text = printed_by_close(&r);
  CHECK_STR(text, ""); // Nothing went wrong.
  free(text);
  rig_open(&r);
  CHECK(ses_save(r.ses));
  other = r;
  other.blocks = 0; // Its own memory.
  rig_open(&other);
  CHECK(ses_rename(other.ses, item_of(FOX), "Theirs"));
  CHECK(ses_rename(r.ses, item_of(ELM), "Ours"));
  text = printed_by_close(&other);
  CHECK(text && strstr(text, NOT_KEPT));
  CHECK(text && strstr(text, ".spfx/backup/scenes/"));
  free(text);
  text = printed_by_close(&r);
  CHECK_STR(text, "");
  free(text);
  rig_open(&r);
  ses_problem problem;
  CHECK_INT(problems_with(&r, NOT_KEPT, &problem), 1);
  CHECK(problem.hint && strstr(problem.hint, ".spfx/backup/scenes/"));
  CHECK_STR(name_of(&r, item_of(ELM)), "Ours");
  open_again(&r);
  CHECK_INT(problems_with(&r, "another window", NULL), 0);
  rig_end(&r);
}

TEST(a_second_window_is_told_until_the_first_one_closes) {
  rig r, other;
  rig_start(&r, "kept-second");
  other = r;
  other.blocks = 0;
  rig_open(&other);
  ses_problem problem;
  CHECK_INT(problems_with(&r, "open in another window", NULL), 0);
  CHECK_INT(problems_with(&other, "open in another window", &problem), 1);
  CHECK(problem.severity != SPFX_NOTE); // Which only the Workbench lists.
  CHECK(problem.hint && strstr(problem.hint, "save here before you close this one"));
  ses_close(r.ses);
  wait_for(&other, "open in another window", 0);
  CHECK(ses_rename(other.ses, item_of(FOX), "Mine")); // It looks after that now.
  open_again(&other);
  CHECK(ses_unsaved(other.ses));
  CHECK_STR(name_of(&other, item_of(FOX)), "Mine");
  rig_end(&other);
}

TEST(what_comes_from_another_window_is_told_once) {
  rig r, other;
  rig_start(&r, "kept-came");
  other = r;
  other.blocks = 0;
  rig_open(&other);
  CHECK(ses_rename(r.ses, item_of(FOX), "Theirs"));
  CHECK_INT(ses_came_back(other.ses), SES_BACK_NOT);
  ses_close(r.ses);
  wait_for(&other, "open in another window", 0);
  CHECK_STR(name_of(&other, item_of(FOX)), "Theirs");
  CHECK_INT(ses_came_back(other.ses), SES_BACK_FROM_WINDOW);
  CHECK_INT(ses_came_back(other.ses), SES_BACK_NOT);
  CHECK_INT(problems_with(&other, "are back", NULL), 1);
  CHECK(ses_save(other.ses));
  CHECK_INT(problems_with(&other, "are back", NULL), 0); // It asks to save.
  rig_end(&other);
}

// Nobody else had them, so the person must not be told of another window.
TEST(what_could_not_be_read_at_first_comes_from_last_time) {
  rig r;
  rig_start(&r, "kept-late");
  CHECK(ses_rename(r.ses, item_of(FOX), "Mine"));
  rig_close(&r);
  char lists[1024], away[1024];
  snprintf(lists, sizeof(lists), "%s/drafts", r.user);
  snprintf(away, sizeof(away), "%s/away", r.user);
  CHECK(SDL_RenamePath(lists, away));
  CHECK(SDL_SaveFile(lists, "", 0)); // Where the folder has to be.
  rig_open(&r);
  CHECK_STR(name_of(&r, item_of(FOX)), "Fox");
  CHECK_INT(problems_with(&r, "can't be kept or brought back right now", NULL), 1);
  CHECK(SDL_RemovePath(lists));
  CHECK(SDL_RenamePath(away, lists));
  wait_for(&r, "can't be kept or brought back right now", 0);
  CHECK_STR(name_of(&r, item_of(FOX)), "Mine");
  CHECK_INT(ses_came_back(r.ses), SES_BACK_LATE);
  rig_end(&r);
}

// A project whose second scene has changes from last time, and another scene in its place. Returns its text.
static char *open_without_its_file(rig *r, const char *name) {
  static const char other[] = "spfx = \"scene 1\"\nid = \"3w7t9c2mr5xa\"\n";
  rig_start(r, name);
  char *text = rig_read(r, "scenes/two.scene.toml");
  CHECK(ses_open_scene(r->ses, id_of(SECOND)));
  CHECK(ses_rename(r->ses, item_of(FOX), "Mine"));
  rig_close(r);
  rig_write(r, "scenes/two.scene.toml", other);
  rig_open(r);
  CHECK_INT(problems_with(r, "another file took its place", NULL), 1);
  CHECK_INT(ses_came_back(r->ses), SES_BACK_NOT);
  return text;
}

TEST(what_comes_back_with_its_file_is_told_as_well) {
  rig r;
  char *text = open_without_its_file(&r, "kept-with-file");
  CHECK(ses_save(r.ses));
  CHECK_INT(problems_with(&r, "another file took its place", NULL), 1); // They still wait.
  rig_write(&r, "scenes/two.scene.toml", text);
  wait_for(&r, "are back", 1);
  CHECK_INT(ses_came_back(r.ses), SES_BACK_WITH_FILE);
  CHECK(ses_open_scene(r.ses, id_of(SECOND)));
  CHECK_STR(name_of(&r, item_of(FOX)), "Mine");
  free(text);
  rig_end(&r);
}

// On a busy computer the file may be there again before the editor has drawn its first picture.
TEST(a_file_that_is_back_by_the_first_update_is_told_as_one) {
  rig r;
  char *text = open_without_its_file(&r, "kept-at-once");
  rig_write(&r, "scenes/two.scene.toml", text);
  const Uint64 end = SDL_GetTicks() + 20000;
  while (!problems_with(&r, "are back", NULL) && SDL_GetTicks() < end) {
    spfx_project_update(r.ses->project); // The first part of ses_update.
    SDL_Delay(5);
  }
  ses_update(r.ses, 0.01f);
  CHECK_INT(ses_came_back(r.ses), SES_BACK_WITH_FILE);
  free(text);
  rig_end(&r);
}

// What a save answers is no problem any more. What still waits for its file is one.
TEST(a_save_ends_the_warnings_that_asked_for_it) {
  rig r;
  rig_start(&r, "kept-saved");
  CHECK(ses_rename(r.ses, item_of(FOX), "Mine"));
  rig_close(&r);
  char *text = rig_read(&r, "scenes/one.scene.toml");
  size_t size = strlen(text) + 40;
  char *longer = malloc(size);
  snprintf(longer, size, "%s\n# From another program\n", text);
  rig_write(&r, "scenes/one.scene.toml", longer);
  rig_open(&r);
  CHECK_INT(problems_with(&r, "Another program changed", NULL), 1);
  CHECK(ses_save(r.ses));
  CHECK_INT(problems_with(&r, "Another program changed", NULL), 0);
  free(longer);
  free(text);
  rig_end(&r);

  rig_start(&r, "kept-saved-gone");
  CHECK(ses_rename(r.ses, item_of(FOX), "Mine"));
  rig_close(&r);
  rig_remove(&r, "scenes/one.scene.toml");
  rig_open(&r);
  CHECK_INT(problems_with(&r, "Another program removed", NULL), 1);
  CHECK(ses_save(r.ses));
  CHECK_INT(problems_with(&r, "Another program removed", NULL), 0);
  rig_end(&r);
}

typedef struct held_file {
  tls_os inner;
  const char *path; // Another program has it open, as on Windows.
} held_file;

static tls_os_status rename_unless_held(void *user, const char *root, const char *from, const char *to) {
  held_file *held = user;
  if (held->path && !strcmp(to, held->path)) return TLS_OS_BUSY;
  return held->inner.rename_file(held->inner.user, root, from, to);
}

TEST(a_later_save_ends_what_an_earlier_one_said) {
  rig r;
  rig_start(&r, "kept-refused");
  CHECK(ses_open_scene(r.ses, id_of(SECOND)));
  CHECK(ses_rename(r.ses, item_of(FOX), "Theirs"));
  rig_close(&r);
  char *text = rig_read(&r, "scenes/two.scene.toml");
  size_t size = strlen(text) + 40;
  char *longer = malloc(size);
  snprintf(longer, size, "%s\n# From another program\n", text);
  rig_write(&r, "scenes/two.scene.toml", longer);
  rig_open(&r);
  CHECK_INT(problems_with(&r, "Another program changed scenes/two.scene.toml", NULL), 1);
  CHECK(ses_open_scene(r.ses, id_of(SCENE)));
  CHECK(ses_rename(r.ses, item_of(FOX), "Mine"));
  tls_os *os = &r.ses->project->os;
  held_file held = {*os, "scenes/one.scene.toml"};
  os->rename_file = rename_unless_held;
  os->user = &held; // Which the system's own calls ignore.
  CHECK(!ses_save(r.ses));
  CHECK(ses_file_unsaved(r.ses, id_of(SCENE)));
  CHECK(!ses_file_unsaved(r.ses, id_of(SECOND)));
  CHECK_INT(problems_with(&r, "can't be replaced yet", NULL), 1);
  CHECK_INT(problems_with(&r, "Another program changed scenes/two.scene.toml", NULL),
            0); // That one is saved.
  CHECK(!ses_save(r.ses));
  CHECK_INT(problems_with(&r, "can't be replaced", NULL), 1); // Only what is wrong now.
  held.path = NULL;
  CHECK(ses_save(r.ses));
  CHECK(!ses_unsaved(r.ses));
  CHECK_INT(problems_with(&r, "can't be replaced", NULL), 0);
  free(longer);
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

TEST(going_back_to_the_saved_version_is_one_step_that_can_be_undone) {
  rig r;
  rig_start(&r, "revert");
  CHECK(!ses_can_revert(r.ses)); // Nothing is unsaved.
  CHECK(!ses_revert(r.ses));
  CHECK(ses_undo_label(r.ses) == NULL);
  char *saved = scene_text(&r);
  CHECK(ses_rename(r.ses, item_of(FOX), "Mine"));
  select_only(&r, SUN);
  CHECK(ses_duplicate_selection(r.ses));
  char *changed = scene_text(&r);
  select_also(&r, FOX); // The copy goes with the revert, the fox stays.
  CHECK(ses_can_revert(r.ses));
  CHECK(ses_revert(r.ses));
  char *now = scene_text(&r);
  CHECK_STR(now, saved);
  free(now);
  CHECK(!ses_unsaved(r.ses));
  CHECK(!ses_can_revert(r.ses));
  CHECK_STR(only_selected(&r), "Fox");
  CHECK_STR(ses_undo_label(r.ses), "Go back to the saved version");
  CHECK_FRESH(&r, "going back");
  CHECK(ses_undo(r.ses));
  now = scene_text(&r);
  CHECK_STR(now, changed);
  free(now);
  CHECK(ses_unsaved(r.ses));
  CHECK(ses_redo(r.ses));
  CHECK(!ses_unsaved(r.ses));
  open_again(&r);
  CHECK(!ses_unsaved(r.ses)); // Nothing was kept.
  CHECK_STR(name_of(&r, item_of(FOX)), "Fox");
  free(saved);
  free(changed);
  rig_end(&r);
}

TEST(changes_that_came_back_can_be_thrown_away) {
  rig r;
  rig_start(&r, "revert-kept");
  CHECK(ses_rename(r.ses, item_of(FOX), "Mine"));
  // The project's own settings are not the scene's business.
  spfx_store *store = r.ses->store;
  spfx_id settings = spfx_project_find(r.ses->project, "project.toml");
  CHECK(spfx_doc_set_string(store, (spfx_at){settings, {0}}, "name", "Grove"));
  open_again(&r);
  CHECK(ses_can_revert(r.ses));
  CHECK(ses_revert(r.ses));
  CHECK_STR(name_of(&r, item_of(FOX)), "Fox");
  CHECK(ses_unsaved(r.ses)); // The settings still are.
  CHECK(!ses_can_revert(r.ses));
  open_again(&r);
  CHECK_STR(name_of(&r, item_of(FOX)), "Fox");
  CHECK(ses_unsaved(r.ses));
  rig_end(&r);
}

TEST(going_back_goes_to_what_is_on_disk_now) {
  rig r;
  rig_start(&r, "revert-outside");
  CHECK(ses_rename(r.ses, item_of(FOX), "Mine"));
  char *text = rig_read(&r, "scenes/one.scene.toml");
  char *fox = strstr(text, "name = \"Fox\""), *elm = strstr(text, "name = \"Elm\"");
  CHECK(fox && elm);
  memcpy(fox + 8, "Cub", 3); // The same thing as the unsaved change, and another one.
  memcpy(elm + 8, "Ash", 3);
  rig_write(&r, "scenes/one.scene.toml", text);
  CHECK(ses_revert(r.ses));
  CHECK_STR(name_of(&r, item_of(FOX)), "Cub");
  CHECK_STR(name_of(&r, item_of(ELM)), "Ash");
  CHECK(!ses_unsaved(r.ses));
  rig_frames(&r, 2);
  CHECK(!problems_with(&r, "another program", NULL));
  CHECK(!problems_with(&r, "Both", NULL));
  char *now = scene_text(&r);
  CHECK_STR(now, text);
  CHECK(ses_undo(r.ses)); // The change comes back, on top of nothing but what was there.
  CHECK_STR(name_of(&r, item_of(FOX)), "Mine");
  free(now);
  free(text);
  rig_end(&r);
}

TEST(there_is_nothing_to_go_back_to_without_a_file_or_while_playing) {
  rig r;
  rig_start(&r, "revert-refused");
  CHECK(ses_rename(r.ses, item_of(FOX), "Mine"));
  rig_play(&r);
  CHECK(ses_play_start(r.ses));
  CHECK(!ses_can_revert(r.ses));
  CHECK(!ses_revert(r.ses));
  ses_play_stop(r.ses);
  char *text = rig_read(&r, "scenes/one.scene.toml");
  rig_write(&r, "scenes/one.scene.toml", "spfx = \"scene 1\"\nid = [broken\n");
  CHECK(!ses_revert(r.ses)); // What is there can't be read, so the changes stay.
  CHECK_STR(name_of(&r, item_of(FOX)), "Mine");
  CHECK(ses_unsaved(r.ses));
  rig_remove(&r, "scenes/one.scene.toml");
  CHECK(!ses_revert(r.ses));
  CHECK_STR(name_of(&r, item_of(FOX)), "Mine");
  wait_for(&r, "removed", 1);
  CHECK(!ses_can_revert(r.ses));
  CHECK(!ses_revert(r.ses));
  free(text);
  rig_end(&r);
}
