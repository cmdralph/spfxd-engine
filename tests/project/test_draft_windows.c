// Lists of kept edits that are older than what became of them: another window wrote a newer one, or the old
// one could not be removed.
#include "project/draft_fixture.h"

// Leaves one list with speed = 7 and opens the project in two windows, which both have it back.
static void two_windows(fixture *f, fixture *other, const char *name) {
  fixture_new(f, name);
  put(f, TWO, TWO_HEAD "speed = 1\n");
  open_keeping(f);
  set(f, "speed", 7);
  fixture_close(f);
  open_keeping(f);
  *other = *f;
  open_keeping(other);
}

// ---- Two windows ----

TEST(an_untouched_window_does_not_replace_the_newer_edits_of_another) {
  fixture f, other;
  two_windows(&f, &other, "windows-untouched");
  set(&other, "speed", 8);
  set(&other, "size", 5);
  fixture_close(&other);
  fixture_close(&f);
  open_keeping(&f);
  CHECK_INT(value_of(&f, "speed"), 8);
  CHECK_INT(value_of(&f, "size"), 5);
  CHECK_STR(f.said, "");
  CHECK_INT(drafts(&f), 1);
  fixture_end(&f);
}

TEST(edits_beside_untouched_ones_do_not_cost_another_window_its_newer_ones) {
  fixture f, other;
  two_windows(&f, &other, "windows-beside");
  set(&other, "speed", 8);
  new_scene(&other, "scenes/new.scene.toml", 42);
  fixture_close(&other);
  set_in(&f, TWO_ID, "speed", 3);
  fixture_close(&f);
  CHECK(!said(&f, "project.kept-changes-aside"));
  open_keeping(&f);
  CHECK_INT(value_of(&f, "speed"), 8);
  CHECK_INT(value_in(&f, TWO_ID, "speed"), 3);
  CHECK(spfx_project_save(f.project));
  CHECK(strstr(text_of(&f, "scenes/new.scene.toml"), "speed = 42") != NULL);
  CHECK_STR(f.said, "");
  fixture_end(&f);
}

TEST(what_both_windows_changed_is_kept_and_copied) {
  fixture f, other;
  two_windows(&f, &other, "windows-both");
  set(&other, "speed", 8);
  fixture_close(&other);
  set(&f, "speed", 9);
  fixture_close(&f);
  CHECK(heard_words("another window"));
  CHECK(backed_up(&f, "speed = 8"));
  open_keeping(&f);
  CHECK_INT(value_of(&f, "speed"), 9);
  fixture_end(&f);
}

TEST(an_untouched_window_does_not_bring_back_what_another_took_back) {
  fixture f, other;
  two_windows(&f, &other, "windows-taken-back");
  fixture_close(&other); // It puts the same edits into a list of its own.
  set(&f, "speed", 1);
  fixture_close(&f);
  open_keeping(&f);
  CHECK_INT(value_of(&f, "speed"), 1);
  CHECK(!dirty(&f));
  CHECK_INT(drafts(&f), 0);
  fixture_end(&f);
}

TEST(edits_of_another_window_that_cannot_be_copied_stay_beside_the_touched_ones) {
  fixture f, other;
  two_windows(&f, &other, "windows-blocked");
  put_bytes(f.root, ".spfx/backup", "not a folder", 12);
  set(&other, "size", 5);
  fixture_close(&other);
  set(&f, "weight", 4);
  fixture_close(&f);
  CHECK(said(&f, "project.kept-changes-aside"));
  open_keeping(&f);
  CHECK_INT(value_of(&f, "speed"), 7);
  CHECK_INT(value_of(&f, "size"), 5);
  CHECK_INT(value_of(&f, "weight"), 4);
  fixture_end(&f);
}

// ---- A list that can't be removed ----

TEST(a_list_that_cannot_be_removed_does_not_undo_a_save) {
  fixture f;
  fixture_new(&f, "windows-held");
  open_keeping(&f);
  set(&f, "speed", 7);
  fixture_close(&f);
  odd_os os = {.held = ".draft"};
  f.os = odd_os_table(&os);
  for (int i = 0; i < 3; i++) {
    open_keeping(&f);
    CHECK_INT(value_of(&f, "speed"), i ? 9 : 7);
    set(&f, "speed", 9);
    CHECK(spfx_project_save(f.project));
    fixture_close(&f);
    CHECK_STR(f.said, "");
    CHECK_INT(drafts(&f), 1); // They don't pile up.
  }
  f.os = tls_os_system();
  open_keeping(&f);
  CHECK_INT(value_of(&f, "speed"), 9);
  CHECK(!dirty(&f));
  CHECK_STR(f.said, "");
  fixture_close(&f);
  CHECK_INT(drafts(&f), 0);
  fixture_end(&f);
}

TEST(a_save_that_can_do_nothing_about_an_old_list_says_so) {
  fixture f;
  fixture_new(&f, "windows-firm");
  open_keeping(&f);
  set(&f, "speed", 7);
  fixture_close(&f);
  char name[PRJ_USER_NAME];
  find_list(&f, name);
  odd_os os = {.held = ".draft", .held_firmly = true};
  f.os = odd_os_table(&os);
  open_keeping(&f);
  set(&f, "speed", 9);
  CHECK(spfx_project_save(f.project)); // The files are saved all the same.
  CHECK(said(&f, "project.kept-changes-stale"));
  CHECK(heard_words(name)); // Which file to delete.
  f.os = tls_os_system();
  spfx_project_close(f.project);
  CHECK(!there(&f, ".spfx")); // Nothing was lost, so there is no mark that says so.
  f.project = NULL;
  fixture_end(&f);
}

TEST(a_list_in_use_does_not_undo_a_change_that_was_taken_back) {
  for (int all = 0; all < 2; all++) {
    fixture f;
    fixture_new(&f, "windows-locked");
    open_keeping(&f);
    set(&f, "speed", 7);
    fixture_close(&f);
    open_keeping(&f);
    set(&f, "speed", 1);
    if (!all) set(&f, "size", 5);
    char name[PRJ_USER_NAME + 8], own[PRJ_USER_NAME];
    CHECK(prj_user_file(f.project, "saves", ".save", own));
    snprintf(name, sizeof(name), "%s.lock", own);
    tls_os_lock *lock;
    CHECK_INT(f.os.lock(f.os.user, f.user, name, &lock), TLS_OS_OK);
    fixture_close(&f);
    f.os.unlock(f.os.user, lock);
    CHECK_STR(f.said, "");
    open_keeping(&f);
    CHECK_INT(value_of(&f, "speed"), 1);
    CHECK_INT(value_of(&f, "size"), all ? -1 : 5);
    CHECK_INT(dirty(&f), !all);
    CHECK_STR(f.said, "");
    fixture_close(&f);
    CHECK_INT(drafts(&f), !all);
    fixture_end(&f);
  }
}

TEST(a_list_beside_that_cannot_be_removed_does_not_undo_newer_edits) {
  fixture f, other;
  fixture_new(&f, "windows-beside-held");
  open_keeping(&f);
  other = f;
  open_keeping(&other);
  set(&f, "speed", 7);
  fixture_close(&f);
  put_bytes(f.root, ".spfx/backup", "not a folder", 12); // So the second one goes beside the first.
  set(&other, "speed", 8);
  fixture_close(&other);
  CHECK_INT(drafts(&f), 2);
  drop(&f, ".spfx/backup");
  odd_os os = {.held = ".draft"};
  f.os = odd_os_table(&os);
  open_keeping(&f);
  CHECK_INT(value_of(&f, "speed"), 8);
  set(&f, "speed", 9);
  fixture_close(&f);
  for (int i = 0; i < 2; i++) {
    open_keeping(&f);
    CHECK_INT(value_of(&f, "speed"), 9);
    CHECK_STR(f.said, "");
    fixture_close(&f);
  }
  f.os = tls_os_system();
  open_and_close(&f);
  CHECK_INT(drafts(&f), 1);
  fixture_end(&f);
}
