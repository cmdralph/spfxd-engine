// One window at a time looks after a project's unsaved edits. What the others do, and what happens when that
// window closes, when a list can't be read, and when a save is cut off.
#include "faulty_os.h"
#include "project/draft_fixture.h"

#define SECOND ((uint64_t)1000000000)

// A project with two scenes, open in a window that has the claim and in another one.
static void both_open(fixture *f, fixture *other, odd_os *os, const char *name) {
  fixture_new(f, name);
  put(f, TWO, TWO_HEAD "speed = 1\n");
  *os = (odd_os){0};
  f->os = odd_os_table(os);
  open_keeping(f);
  *other = *f;
  open_keeping(other);
}

// The same with speed = 7 kept for the first scene.
static void seven_kept(fixture *f, fixture *other, odd_os *os, const char *name) {
  both_open(f, other, os, name);
  set(f, "speed", 7);
  fixture_close(other);
  fixture_close(f);
  open_keeping(f);
  open_keeping(other);
}

static void check_next(fixture *f, int speed, bool unsaved) {
  open_keeping(f);
  CHECK_INT(value_of(f, "speed"), speed);
  CHECK_INT(dirty(f), unsaved);
}

// ---- Having the claim and getting it ----

TEST(a_window_without_the_claim_says_so_once) {
  fixture f, other;
  odd_os os;
  seven_kept(&f, &other, &os, "claim-said");
  CHECK_STR(f.said, "");
  CHECK_STR(other.said, " project.kept-changes-other-window ");
  CHECK_INT(value_of(&other, "speed"), 1);
  for (int i = 0; i < 3; i++) {
    os.clock_ns += 2 * SECOND;
    spfx_project_update(other.project);
  }
  CHECK_STR(other.said, " project.kept-changes-other-window ");
  fixture_close(&other);
  fixture_end(&f);
}

TEST(the_claim_passes_on_while_the_project_is_open) {
  fixture f, other;
  odd_os os;
  seven_kept(&f, &other, &os, "claim-passes");
  fixture_close(&f);
  spfx_project_update(other.project); // Not at every frame.
  CHECK_INT(value_of(&other, "speed"), 1);
  os.clock_ns += 2 * SECOND;
  spfx_doc_begin(spfx_project_store(other.project), "Drag");
  spfx_project_update(other.project);
  CHECK_INT(value_of(&other, "speed"), 1);
  spfx_doc_commit(spfx_project_store(other.project));
  spfx_project_update(other.project);
  CHECK_INT(value_of(&other, "speed"), 7);
  CHECK(dirty(&other));
  CHECK(heard(&other, SPFX_PROJECT_RELOADED, id_of(SCENE_ID)));
  CHECK(heard_words("are back"));
  set(&other, "speed", 8);
  fixture_close(&other);
  check_next(&f, 8, true);
  CHECK_STR(f.said, "");
  fixture_end(&f);
}

TEST(edits_made_before_the_claim_comes_are_the_newer_ones) {
  for (int saved = 0; saved < 2; saved++) {
    fixture f, other;
    odd_os os;
    seven_kept(&f, &other, &os, "claim-newer");
    set(&other, "speed", 9);
    if (saved) CHECK(spfx_project_save(other.project));
    // Without a look at the file, as when nobody watches it.
    fixture_close(&f);
    os.clock_ns += 2 * SECOND;
    spfx_project_update(other.project);
    CHECK_INT(value_of(&other, "speed"), 9);
    CHECK_INT(dirty(&other), !saved);
    CHECK(backed_up(&f, "speed = 7"));
    CHECK(said(&other, "project.kept-changes-aside"));
    fixture_close(&other);
    check_next(&f, 9, !saved);
    fixture_end(&f);
  }
}

TEST(edits_made_from_what_was_saved_here_are_newer_than_that) {
  fixture f, other;
  odd_os os;
  both_open(&f, &other, &os, "claim-on-top");
  set(&other, "speed", 9);
  CHECK(spfx_project_save(other.project));
  look_again(&f);
  CHECK_INT(value_of(&f, "speed"), 9);
  set(&f, "speed", 8);
  fixture_close(&f);
  os.clock_ns += 2 * SECOND;
  spfx_project_update(other.project);
  CHECK_INT(value_of(&other, "speed"), 8);
  CHECK(dirty(&other));
  fixture_close(&other);
  check_next(&f, 8, true);
  fixture_end(&f);
}

TEST(a_value_that_was_saved_again_is_newer_than_edits_to_the_first_time) {
  fixture f, other;
  odd_os os;
  both_open(&f, &other, &os, "claim-again");
  set(&f, "speed", 3); // Made from the first 1.
  set(&other, "speed", 2);
  CHECK(spfx_project_save(other.project));
  set(&other, "speed", 1);
  CHECK(spfx_project_save(other.project));
  fixture_close(&f);
  os.clock_ns += 2 * SECOND;
  spfx_project_update(other.project);
  CHECK_INT(value_of(&other, "speed"), 1);
  CHECK(!dirty(&other));
  CHECK(backed_up(&f, "speed = 3"));
  CHECK(said(&other, "project.kept-changes-aside"));
  fixture_close(&other);
  check_next(&f, 1, false);
  fixture_end(&f);
}

TEST(a_claim_at_the_close_is_enough) {
  fixture f, other;
  odd_os os;
  seven_kept(&f, &other, &os, "claim-close");
  set_in(&other, TWO_ID, "speed", 5);
  spfx_doc_begin(spfx_project_store(other.project), "Drag"); // Whatever is going on.
  fixture_close(&f);
  other.said[0] = 0;
  fixture_close(&other);
  CHECK_STR(other.said, "");
  CHECK_INT(drafts(&f), 1);
  check_next(&f, 7, true);
  CHECK_INT(value_in(&f, TWO_ID, "speed"), 5);
  CHECK_STR(f.said, "");
  fixture_end(&f);
}

TEST(the_claim_follows_a_folder_that_is_renamed_while_it_is_open) {
  for (int first = 0; first < 2; first++) { // Which of the two is closed first.
    fixture f, other;
    fixture_new(&f, "claim-renamed");
    open_keeping(&f);
    other = f;
    set(&f, "speed", 7);
    rename_in(&f, "game", "renamed");
    go_to(&other, "renamed");
    open_keeping(&other);
    CHECK(said(&other, "project.kept-changes-other-window"));
    set(&other, "speed", 8);
    fixture_close(first ? &other : &f);
    fixture_close(first ? &f : &other);
    check_next(&other, first ? 7 : 8, true); // The one that was closed last.
    CHECK(backed_up(&other, first ? "speed = 8" : "speed = 7"));
    CHECK(said(&other, "project.kept-changes-closing"));
    f.project = other.project;
    fixture_end(&f);
  }
}

// ---- Lists that can't be read ----

TEST(a_list_that_cannot_be_read_comes_back_once_it_can) {
  fixture f, other;
  odd_os os;
  seven_kept(&f, &other, &os, "claim-unreadable");
  fixture_close(&other);
  fixture_close(&f);
  os.unreadable = ".draft";
  open_keeping(&f);
  CHECK(heard_words("can't be read"));
  CHECK_INT(value_of(&f, "speed"), 1);
  f.said[0] = 0;
  os.clock_ns += 2 * SECOND;
  spfx_project_update(f.project);
  CHECK_STR(f.said, ""); // Once is enough.
  os.unreadable = NULL;
  spfx_project_update(f.project);
  CHECK_INT(value_of(&f, "speed"), 1); // It was tried just now.
  os.clock_ns += 2 * SECOND;
  spfx_project_update(f.project);
  CHECK_INT(value_of(&f, "speed"), 7);
  CHECK(dirty(&f));
  fixture_end(&f);
}

TEST(edits_beside_a_list_that_stays_unreadable_are_copied) {
  fixture f, other;
  odd_os os;
  seven_kept(&f, &other, &os, "claim-never");
  fixture_close(&other);
  fixture_close(&f);
  os.unreadable = ".draft";
  open_keeping(&f);
  set(&f, "speed", 9);
  f.said[0] = 0;
  fixture_close(&f);
  CHECK(said(&f, "project.kept-changes-aside"));
  CHECK(backed_up(&f, "speed = 9"));
  os.unreadable = NULL;
  check_next(&f, 7, true);
  CHECK(said(&f, "project.kept-changes-closing"));
  fixture_end(&f);
}

TEST(a_kept_edit_that_could_not_be_read_does_not_cover_what_was_saved) {
  fixture f, other;
  odd_os os;
  seven_kept(&f, &other, &os, "claim-saved");
  fixture_close(&other);
  fixture_close(&f);
  os.unreadable = ".draft";
  open_keeping(&f);
  set(&f, "speed", 9);
  CHECK(spfx_project_save(f.project));
  os.unreadable = NULL;
  fixture_close(&f);
  check_next(&f, 9, false);
  CHECK(backed_up(&f, "speed = 7"));
  CHECK(said(&f, "project.kept-changes-closing"));
  fixture_end(&f);
}

TEST(a_list_apart_that_cannot_be_read_does_not_cost_the_newer_edits) {
  fixture f, other;
  odd_os os;
  both_open(&f, &other, &os, "claim-apart");
  put_bytes(f.root, ".spfx/backup", "not a folder", 12);
  set(&f, "size", 5);
  set(&other, "speed", 8);
  fixture_close(&other);
  fixture_close(&f);
  CHECK_INT(drafts(&f), 2);
  drop(&f, ".spfx/backup");
  os.unreadable = ".apart";
  open_keeping(&f);
  set(&f, "speed", 9);
  os.unreadable = NULL;
  fixture_close(&f);
  check_next(&f, 9, true);
  CHECK(backed_up(&f, "speed = 8"));
  CHECK(backed_up(&f, "size = 5"));
  fixture_end(&f);
}

// ---- Values that were saved or replaced since ----

TEST(a_window_that_only_took_in_a_change_does_not_replace_newer_edits) {
  fixture f, other;
  odd_os os;
  seven_kept(&f, &other, &os, "claim-took-in");
  set(&f, "speed", 8);
  set(&f, "size", 5);
  CHECK(spfx_project_save(f.project));
  look_again(&other);
  CHECK_INT(value_of(&other, "size"), 5);
  set(&f, "speed", 9);
  fixture_close(&f);
  fixture_close(&other);
  check_next(&f, 9, true);
  CHECK_INT(value_of(&f, "size"), 5);
  CHECK_STR(f.said, "");
  fixture_end(&f);
}

TEST(a_saved_value_is_not_covered_by_what_an_idle_window_was_given) {
  for (int order = 0; order < 2; order++) {
    fixture f, other;
    odd_os os;
    seven_kept(&f, &other, &os, "claim-idle");
    set(&f, "speed", 9);
    CHECK(spfx_project_save(f.project));
    fixture_close(order ? &f : &other);
    fixture_close(order ? &other : &f);
    check_next(&f, 9, false);
    CHECK_STR(f.said, "");
    CHECK_INT(drafts(&f), 0);
    fixture_end(&f);
  }
}

TEST(a_kept_edit_beside_a_newer_saved_value_is_said_at_every_start) {
  fixture f, other;
  odd_os os;
  seven_kept(&f, &other, &os, "claim-beside-saved");
  set(&other, "speed", 9); // Which only the window without the claim knows.
  CHECK(spfx_project_save(other.project));
  look_again(&f);
  CHECK_INT(value_of(&f, "speed"), 7);
  CHECK(said(&f, "document.conflict"));
  fixture_close(&other);
  fixture_close(&f);
  for (int i = 0; i < 2; i++) {
    check_next(&f, 7, true);
    CHECK(heard_words("Another program changed " ONE));
    if (!i) fixture_close(&f);
  }
  CHECK(spfx_project_save(f.project));
  CHECK(backed_up(&f, "speed = 9"));
  fixture_end(&f);
}

TEST(what_another_window_left_unsaved_does_not_cover_a_later_save) {
  fixture f, other;
  odd_os os;
  both_open(&f, &other, &os, "claim-later-save");
  set(&other, "speed", 8);
  fixture_close(&other);
  set(&f, "speed", 9);
  CHECK(spfx_project_save(f.project));
  fixture_close(&f);
  check_next(&f, 9, false);
  CHECK(backed_up(&f, "speed = 8"));
  CHECK(heard_words(".spfx/backup/scenes/"));
  fixture_end(&f);
}

TEST(an_edit_of_another_window_never_vanishes) {
  fixture f, other;
  odd_os os;
  both_open(&f, &other, &os, "claim-vanishes");
  set(&f, "speed", 7);
  set_in(&f, TWO_ID, "speed", 3);
  fixture_close(&other);
  fixture_close(&f);
  open_keeping(&f);
  open_keeping(&other);
  set(&other, "speed", 8);
  fixture_close(&other);
  CHECK(spfx_project_save(f.project));
  open_keeping(&other);
  fixture_close(&other);
  set(&f, "speed", 9);
  fixture_close(&f);
  check_next(&f, 9, true);
  CHECK(backed_up(&f, "speed = 8"));
  CHECK(said(&f, "project.kept-changes-closing"));
  fixture_end(&f);
}

TEST(edits_taken_over_from_another_window_are_let_go) {
  for (int way = 0; way < 3; way++) { // Saved newer, saved as it came, taken back.
    fixture f, other;
    odd_os os;
    both_open(&f, &other, &os, "claim-let-go");
    set(&f, "speed", 7);
    set_in(&f, TWO_ID, "speed", 5);
    fixture_close(&f);
    os.clock_ns += 2 * SECOND;
    spfx_project_update(other.project);
    CHECK_INT(value_in(&other, TWO_ID, "speed"), 5);
    if (way != 1) set_in(&other, TWO_ID, "speed", way ? 1 : 11);
    CHECK(spfx_project_save(other.project));
    fixture_close(&other);
    check_next(&f, 7, false);
    CHECK_INT(value_in(&f, TWO_ID, "speed"), way == 0 ? 11 : way == 1 ? 5 : 1);
    CHECK(!dirty_in(&f, TWO_ID));
    CHECK_STR(f.said, "");
    CHECK_INT(drafts(&f), 0);
    fixture_end(&f);
  }
}

TEST(the_newer_of_two_edits_comes_back_with_the_file) {
  for (int blocked = 0; blocked < 2; blocked++) {
    fixture f, other;
    odd_os os;
    both_open(&f, &other, &os, "claim-two-waiting");
    if (blocked) put_bytes(f.root, ".spfx/backup", "not a folder", 12);
    set(&f, "speed", 7);
    set(&other, "speed", 8);
    fixture_close(&f);
    fixture_close(&other);
    drop(&f, TWO);
    put(&f, ONE, TWO_HEAD "speed = 4\n");
    open_keeping(&f);
    CHECK(!dirty_in(&f, SCENE_ID));
    put(&f, ONE, HEAD "speed = 1\n");
    look_again(&f);
    CHECK_INT(value_of(&f, "speed"), 8);
    CHECK(blocked || backed_up(&f, "speed = 7"));
    fixture_close(&f);
    check_next(&f, 8, true);
    fixture_end(&f);
  }
}

TEST(an_older_edit_is_copied_though_an_idle_window_shows_the_same) {
  fixture f, other;
  odd_os os;
  both_open(&f, &other, &os, "claim-stale");
  CHECK_INT(value_of(&other, "speed"), 1); // Which it goes on showing, since it doesn't look again.
  set(&f, "speed", 5);
  CHECK(spfx_project_save(f.project));
  put_bytes(f.root, ".spfx/backup", "not a folder", 12);
  fixture third = f;
  open_keeping(&third);
  set(&third, "speed", 1);
  fixture_close(&third);
  set(&f, "speed", 6);
  fixture_close(&f);
  drop(&f, ".spfx/backup");
  fixture_close(&other);
  CHECK(backed_up(&f, "speed = 1"));
  check_next(&f, 6, true);
  fixture_end(&f);
}

TEST(a_claim_looks_at_the_files_before_it_puts_edits_back) {
  fixture f, other;
  odd_os os;
  both_open(&f, &other, &os, "claim-looks");
  CHECK_INT(value_of(&other, "speed"), 1);
  set(&f, "speed", 5);
  CHECK(spfx_project_save(f.project));
  set(&f, "speed", 1); // Which the other window still shows, but the file doesn't say.
  fixture_close(&f);
  os.clock_ns += 2 * SECOND;
  spfx_project_update(other.project);
  CHECK_INT(value_of(&other, "speed"), 1);
  CHECK(dirty(&other));
  fixture_close(&other);
  check_next(&f, 1, true);
  fixture_end(&f);
}

TEST(a_list_like_an_earlier_one_is_kept) {
  fixture f, other;
  odd_os os;
  both_open(&f, &other, &os, "claim-same");
  set(&f, "speed", 7);
  fixture_close(&f);
  open_keeping(&f); // Before the other window looks again.
  CHECK_INT(value_of(&f, "speed"), 7);
  set(&f, "speed", 1);
  CHECK(spfx_project_save(f.project));
  CHECK_INT(drafts(&f), 0);
  set(&f, "speed", 7);
  fixture_close(&f);
  fixture_close(&other);
  check_next(&f, 7, true);
  fixture_end(&f);
}

TEST(what_an_older_list_said_stays_forgotten) {
  fixture f, other;
  odd_os os;
  seven_kept(&f, &other, &os, "claim-forgotten");
  os.held = ".draft"; // No list can be removed.
  set(&f, "speed", 9);
  fixture_close(&f);
  set_in(&other, TWO_ID, "speed", 3); // This window never knew of the first list.
  fixture_close(&other);
  check_next(&f, 9, true);
  CHECK_INT(value_in(&f, TWO_ID, "speed"), 3);
  CHECK_STR(f.said, "");
  CHECK(spfx_project_save(f.project));
  fixture_close(&f);
  os.held = NULL;
  check_next(&f, 9, false);
  CHECK(!dirty_in(&f, TWO_ID));
  CHECK_STR(f.said, "");
  fixture_close(&f);
  CHECK_INT(drafts(&f), 0);
  fixture_end(&f);
}

// ---- Failing and stopping in the middle ----

TEST(edits_taken_over_outlive_a_list_that_cannot_be_written) {
  fixture f, other;
  odd_os os;
  seven_kept(&f, &other, &os, "claim-full");
  set_in(&f, TWO_ID, "speed", 5);
  fixture_close(&f);
  os.held = ".draft";
  os.held_firmly = true; // Neither removed nor written.
  os.clock_ns += 2 * SECOND;
  spfx_project_update(other.project);
  CHECK_INT(value_in(&other, TWO_ID, "speed"), 5);
  set(&other, "size", 6);
  CHECK(spfx_project_save(other.project));
  set_in(&other, TWO_ID, "speed", 6);
  os.held = NULL;
  fixture_close(&other);
  check_next(&f, 7, false);
  CHECK_INT(value_in(&f, TWO_ID, "speed"), 6);
  CHECK(dirty_in(&f, TWO_ID));
  fixture_end(&f);
}

// Saves two scenes over a kept list on a system that stops at the k-th change of a file. False once the save
// makes fewer changes than that.
static bool save_badly(int k) {
  fixture f;
  fixture_new(&f, "claim-crash");
  put(&f, TWO, TWO_HEAD "speed = 1\n");
  open_keeping(&f);
  set(&f, "speed", 7);
  fixture_close(&f);
  faulty_os faulty = {.inner = tls_os_system(), .stop = true};
  f.os = faulty_os_table(&faulty);
  open_keeping(&f);
  set(&f, "speed", 9);
  set_in(&f, TWO_ID, "speed", 3);
  faulty.calls = 0;
  faulty.fail_at = k;
  spfx_project_save(f.project);
  bool reached = faulty.calls >= k;
  fixture_close(&f); // Changes nothing any more.
  f.os = tls_os_system();
  open_keeping(&f);
  bool on_disk = strstr(text_of(&f, ONE), "speed = 9") != NULL;
  int64_t speed = value_of(&f, "speed");
  if (on_disk ? speed != 9 || dirty(&f) || *f.said : speed != 9 && speed != 7)
    test_fail(__FILE__, __LINE__, "after change %d the speed is %d, said %s", k, (int)speed, f.said);
  if (strstr(text_of(&f, TWO), "speed = 3") && dirty_in(&f, TWO_ID))
    test_fail(__FILE__, __LINE__, "after change %d the other scene is unsaved", k);
  fixture_end(&f);
  return reached;
}

TEST(a_save_that_is_cut_off_does_not_bring_back_older_edits) {
  int k = 1;
  while (save_badly(k)) k++;
  CHECK(k > 8);
}
