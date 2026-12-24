// Lists of kept edits that are older than what became of them: another window wrote a newer one, or the old
// one could not be removed.
#include "project/draft_fixture.h"

// Leaves one list with speed = 7 and opens the project in two windows. The first has it back, the other can't
// have it.
static void two_windows(fixture *f, fixture *other, const char *name) {
  fixture_new(f, name);
  put(f, TWO, TWO_HEAD "speed = 1\n");
  open_keeping(f);
  set(f, "speed", 7);
  fixture_close(f);
  open_keeping(f);
  *other = *f;
  open_keeping(other);
  CHECK_INT(value_of(f, "speed"), 7);
  CHECK_INT(value_of(other, "speed"), 1);
}

// ---- Two windows ----

TEST(an_untouched_window_does_not_replace_the_newer_edits_of_another) {
  fixture f, other;
  two_windows(&f, &other, "windows-untouched");
  set(&f, "speed", 8);
  set(&f, "size", 5);
  fixture_close(&f);
  fixture_close(&other);
  open_keeping(&f);
  CHECK_INT(value_of(&f, "speed"), 8);
  CHECK_INT(value_of(&f, "size"), 5);
  CHECK_STR(f.said, "");
  CHECK_INT(drafts(&f), 1);
  fixture_end(&f);
}

TEST(edits_of_two_windows_to_different_documents_go_into_one_list) {
  fixture f, other;
  two_windows(&f, &other, "windows-beside");
  set(&f, "speed", 8);
  new_scene(&f, "scenes/new.scene.toml", 42);
  fixture_close(&f);
  set_in(&other, TWO_ID, "speed", 3);
  other.said[0] = 0;
  fixture_close(&other);
  CHECK_STR(other.said, "");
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
  set(&f, "speed", 8);
  fixture_close(&f);
  set(&other, "speed", 9);
  fixture_close(&other);
  CHECK(heard_words("replaced by newer ones"));
  CHECK(backed_up(&f, "speed = 8"));
  open_keeping(&f);
  CHECK(said(&f, "project.kept-changes-closing"));
  CHECK_INT(value_of(&f, "speed"), 9);
  fixture_end(&f);
}

TEST(an_untouched_window_does_not_bring_back_what_another_took_back) {
  for (int first = 0; first < 2; first++) {
    fixture f, other;
    two_windows(&f, &other, "windows-taken-back");
    if (first) fixture_close(&other);
    set(&f, "speed", 1);
    fixture_close(&f);
    if (!first) fixture_close(&other);
    open_keeping(&f);
    CHECK_INT(value_of(&f, "speed"), 1);
    CHECK(!dirty(&f));
    CHECK_INT(drafts(&f), 0);
    fixture_end(&f);
  }
}

TEST(older_edits_that_cannot_be_copied_stay_in_the_list) {
  fixture f, other;
  two_windows(&f, &other, "windows-blocked");
  put_bytes(f.root, ".spfx/backup", "not a folder", 12);
  fixture_close(&f);
  set(&other, "weight", 4);
  fixture_close(&other);
  CHECK(said(&other, "project.kept-changes-aside"));
  open_keeping(&f);
  CHECK_INT(value_of(&f, "weight"), 4);
  CHECK_INT(value_of(&f, "speed"), 1);
  CHECK(spfx_project_save(f.project));
  look_again(&f);
  CHECK_INT(value_of(&f, "speed"), 1); // It is never put over what was saved.
  CHECK(!dirty(&f));
  fixture_close(&f);
  open_keeping(&f);
  CHECK_INT(value_of(&f, "speed"), 1);
  CHECK(!dirty(&f));
  CHECK_STR(f.said, ""); // That it can't be copied was said.
  fixture_close(&f);
  drop(&f, ".spfx/backup");
  open_keeping(&f);
  CHECK(backed_up(&f, "speed = 7"));
  CHECK(heard_words("A copy of them is in"));
  fixture_close(&f);
  CHECK_INT(drafts(&f), 0);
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
    fixture_new(&f, "windows-in-use");
    open_keeping(&f);
    set(&f, "speed", 7);
    fixture_close(&f);
    odd_os os = {.held = ".draft"};
    f.os = odd_os_table(&os);
    open_keeping(&f);
    set(&f, "speed", 1);
    if (!all) set(&f, "size", 5);
    fixture_close(&f);
    CHECK_STR(f.said, "");
    for (int i = 0; i < 2; i++) { // While it is in use, and afterwards.
      open_keeping(&f);
      CHECK_INT(value_of(&f, "speed"), 1);
      CHECK_INT(value_of(&f, "size"), all ? -1 : 5);
      CHECK_INT(dirty(&f), !all);
      CHECK_STR(f.said, "");
      fixture_close(&f);
      os.held = NULL;
    }
    CHECK_INT(drafts(&f), !all);
    fixture_end(&f);
  }
}

TEST(a_list_apart_that_cannot_be_removed_does_not_undo_newer_edits) {
  fixture f, other;
  fixture_new(&f, "windows-apart-held");
  open_keeping(&f);
  other = f;
  open_keeping(&other);
  put_bytes(f.root, ".spfx/backup", "not a folder", 12);
  set(&other, "speed", 8);
  fixture_close(&other);
  fixture_close(&f);
  CHECK_INT(drafts(&f), 1);
  drop(&f, ".spfx/backup");
  odd_os os = {.held = ".apart"};
  f.os = odd_os_table(&os);
  open_keeping(&f);
  CHECK_INT(value_of(&f, "speed"), 8);
  set(&f, "speed", 9);
  fixture_close(&f);
  for (int i = 0; i < 4; i++) {
    open_keeping(&f);
    CHECK_INT(value_of(&f, "speed"), 9);
    CHECK_STR(f.said, "");
    if (i == 1) CHECK(spfx_project_save(f.project));
    CHECK_INT(dirty(&f), i < 1);
    fixture_close(&f);
    CHECK_INT(drafts(&f), 2);
  }
  f.os = tls_os_system();
  open_and_close(&f);
  CHECK_INT(drafts(&f), 0);
  fixture_end(&f);
}

// ---- A folder that is away for a moment ----

// The first window closes just then, so its edits are in a list apart. The second waits with the claim until
// it can put them back.
TEST(a_window_takes_over_only_while_its_folder_is_there) {
  for (int way = 0; way < 4; way++) {
    bool loaded = way & 1, one_disk = way & 2;
    fixture f, second;
    odd_os os;
    two_places(&f, &os, "windows-away");
    if (one_disk) os.disks[0] = NULL; // Then what is above the folder is on its disk.
    open_keeping(&f);
    second = f;
    open_keeping(&second);
    if (loaded) CHECK_INT(value_of(&second, "speed"), 1);
    set(&f, "speed", 7);
    second.said[0] = draft_heard[0] = 0;
    rename_in(&f, "a", "off");
    fixture_close(&f);
    for (int i = 0; i < 2; i++) {
      os.clock_ns += 2000000000;
      spfx_project_update(second.project);
      CHECK_STR(second.said, "");
      CHECK(!spfx_project_keeps_unsaved(second.project));
    }
    rename_in(&f, "off", "a");
    os.clock_ns += 2000000000;
    look_again(&second);
    CHECK(spfx_project_keeps_unsaved(second.project));
    CHECK_INT(value_of(&second, "speed"), 7);
    CHECK(dirty(&second));
    CHECK_STR(second.said, " project.kept-changes-back ");
    fixture_end(&second);
  }
}

// At its close it takes over all the same, because everything goes into its list anyway.
TEST(the_last_window_that_closes_while_the_folder_is_away_leaves_one_list) {
  fixture f, second;
  odd_os os;
  two_places(&f, &os, "windows-last-away");
  os.disks[0] = NULL; // Then what is above the folder is on its disk.
  open_keeping(&f);
  second = f;
  open_keeping(&second);
  set(&f, "speed", 7);
  set_in(&second, TWO_ID, "speed", 5);
  rename_in(&f, "a", "off");
  fixture_close(&f);
  fixture_close(&second);
  CHECK_INT(drafts(&f), 1);
  rename_in(&f, "off", "a");
  CHECK(open_shows(&f, 7));
  CHECK_INT(value_in(&f, TWO_ID, "speed"), 5);
  CHECK_STR(f.said, "");
  fixture_end(&f);
}

// It can't copy anything into the folder then, so all goes into a list, and nothing is lost that one would
// have to speak of.
TEST(a_second_window_that_closes_while_the_folder_is_away_keeps_its_edits) {
  fixture f, second;
  odd_os os;
  two_places(&f, &os, "windows-second-away");
  open_keeping(&f);
  second = f;
  open_keeping(&second);
  set_in(&second, TWO_ID, "speed", 5);
  second.said[0] = 0;
  rename_in(&f, "a", "off");
  fixture_close(&second);
  CHECK_STR(second.said, "");
  rename_in(&f, "off", "a");
  fixture_close(&f);
  open_keeping(&f);
  CHECK_INT(value_in(&f, TWO_ID, "speed"), 5);
  CHECK(dirty_in(&f, TWO_ID));
  CHECK_STR(f.said, "");
  fixture_end(&f);
}

// Then it is lost, which only the close says.
TEST(a_second_window_that_can_keep_nothing_says_so) {
  fixture f, second;
  odd_os os;
  two_places(&f, &os, "windows-second-nowhere");
  open_keeping(&f);
  second = f;
  open_keeping(&second);
  set_in(&second, TWO_ID, "speed", 5);
  second.said[0] = draft_heard[0] = 0;
  rename_in(&f, "a", "off");
  os.held = "drafts/";
  os.held_firmly = true;
  fixture_close(&second);
  CHECK(said(&second, "project.kept-changes-aside"));
  CHECK(heard_words("can't be written to your user folder"));
  os.held = NULL;
  rename_in(&f, "off", "a");
  fixture_close(&f);
  open_keeping(&f);
  CHECK_INT(value_in(&f, TWO_ID, "speed"), 1);
  CHECK_STR(f.said, "");
  fixture_end(&f);
}

// The second one takes over what the first one left while it closes itself. The copy has another number, but
// that list is still this window's own.
TEST(two_windows_whose_folder_was_replaced_say_once_what_came_back) {
  for (int both = 0; both < 2; both++) { // Whether the second one has something unsaved, too.
    fixture f, second;
    fixture_new(&f, "windows-replaced");
    put(&f, TWO, TWO_HEAD "speed = 1\n");
    open_keeping(&f);
    second = f;
    open_keeping(&second);
    set(&f, "speed", 7);
    if (both) set_in(&second, TWO_ID, "speed", 5);
    replace_folder(&f);
    fixture_close(&f);
    fixture_close(&second);
    CHECK_INT(drafts(&f), 1);
    open_keeping(&f);
    CHECK_INT(value_of(&f, "speed"), 7);
    CHECK_INT(value_in(&f, TWO_ID, "speed"), both ? 5 : 1);
    CHECK_STR(f.said, " project.kept-changes ");
    fixture_end(&f);
  }
}
