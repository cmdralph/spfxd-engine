// No list of unsaved edits is passed over or removed unless a list of this folder names it, it belongs to
// another folder that is there, or it was dealt with: put back, or copied with a message. Each test here is a
// way in which that once went wrong.
#include "faulty_os.h"
#include "project/draft_fixture.h"

#define SECOND   ((uint64_t)1000000000)
#define OTHER_ID "1fv4dk79q9g9"

// Two scenes in a folder that has the paths a/game and b/game: on two disks, or as `os` says otherwise.
// Only a/game is there.
static void two_places(fixture *f, odd_os *os, const char *name) {
  fixture_new(f, name);
  put(f, TWO, TWO_HEAD "speed = 1\n");
  *os = (odd_os){.disks = {"/a/game", "/b/game"}};
  f->os = odd_os_table(os);
  char game[sizeof(f->root)];
  snprintf(game, sizeof(game), "%s", f->root);
  go_to(f, "a/game");
  copy_folder(game, f->root);
}

static void keep(fixture *f, const char *id, int speed) {
  open_keeping(f);
  set_in(f, id, "speed", speed);
  fixture_close(f);
}

// Puts a copy of the project's folder in its place, which so gets another number.
static void replace_folder(const fixture *f, int time) {
  char old[32];
  snprintf(old, sizeof(old), "old%d", time);
  rename_in(f, "game", old);
  char from[sizeof(f->root)];
  snprintf(from, sizeof(from), "%s/%s", f->base, old);
  copy_folder(from, f->root);
  remove_folder(f, old);
}

static bool open_shows(fixture *f, int speed) {
  open_keeping(f);
  return value_of(f, "speed") == speed;
}

// ---- One folder by two paths, one path to two folders ----

TEST(an_edit_made_under_another_path_is_the_newer_one) {
  fixture f;
  odd_os os;
  two_places(&f, &os, "rule-two-paths");
  os.one_disk = true;
  copy_folder(f.root, f.base); // So that the other path has a disk of its own above it.
  keep(&f, SCENE_ID, 6);
  keep(&f, SCENE_ID, 7); // The second evening, so the list has a higher turn.
  char game[sizeof(f.root)];
  snprintf(game, sizeof(game), "%s", f.root);
  fixture share = f;
  go_to(&share, "b/game");
  copy_folder(game, share.root);
  rename_in(&f, "a", "off");
  open_keeping(&share);
  CHECK_INT(value_of(&share, "speed"), 7);
  set(&share, "speed", 9);
  fixture_close(&share);
  rename_in(&f, "off", "a");
  for (int i = 0; i < 2; i++) {
    CHECK(open_shows(i ? &share : &f, 9));
    CHECK_STR(f.said, "");
    fixture_close(i ? &share : &f);
  }
  CHECK_INT(drafts(&f), 1);
  fixture_end(&f);
}

TEST(edits_on_a_disk_that_had_another_name_for_a_while_are_copied) {
  fixture f;
  odd_os os;
  two_places(&f, &os, "rule-disk-back");
  keep(&f, SCENE_ID, 7);
  rename_in(&f, "a", "b");
  go_to(&f, "b/game");
  CHECK(open_shows(&f, 7));
  CHECK(heard_folder("/a/game", "\""));
  set(&f, "speed", 9);
  set_in(&f, TWO_ID, "speed", 5);
  fixture_close(&f);
  rename_in(&f, "b", "a");
  go_to(&f, "a/game");
  CHECK(open_shows(&f, 7)); // From here that list may be of a copy on another disk.
  CHECK(said(&f, "project.kept-changes-elsewhere"));
  CHECK(heard_folder("/b/game", "\""));
  CHECK(backed_up(&f, "speed = 9") && backed_up(&f, "speed = 5"));
  CHECK(spfx_project_save(f.project));
  fixture_close(&f);
  CHECK(open_shows(&f, 7)); // It was dealt with, so it doesn't cover what was saved.
  CHECK(!dirty(&f) && !dirty_in(&f, TWO_ID));
  CHECK_STR(f.said, "");
  fixture_end(&f);
}

TEST(older_edits_that_were_saved_are_no_news) {
  fixture f;
  odd_os os;
  two_places(&f, &os, "rule-no-news");
  keep(&f, SCENE_ID, 7);
  rename_in(&f, "a", "b");
  go_to(&f, "b/game");
  keep(&f, SCENE_ID, 9);
  put(&f, ONE, HEAD "speed = 9\n");
  rename_in(&f, "b", "a");
  go_to(&f, "a/game");
  CHECK(open_shows(&f, 7));
  CHECK(!backed_up(&f, "speed = 9"));
  CHECK(!said(&f, "project.kept-changes-aside"));
  fixture_end(&f);
}

TEST(another_disk_with_the_name_of_this_one_does_not_hide_its_edits) {
  for (int project = 0; project < 2; project++) { // Whether there is another project on that disk.
    fixture f;
    odd_os os;
    two_places(&f, &os, "rule-disk-name");
    keep(&f, SCENE_ID, 7);
    rename_in(&f, "a", "b");
    go_to(&f, "a/game");
    CHECK_INT(f.os.make_folders(f.os.user, f.root, ""), TLS_OS_OK);
    if (project) put(&f, "project.toml", "spfx = \"project 1\"\nid = \"" OTHER_ID "\"\nname = \"Other\"\n");
    go_to(&f, "b/game");
    CHECK(open_shows(&f, 7));
    CHECK(said(&f, "project.kept-changes"));
    CHECK(heard_folder("/a/game", "\""));
    fixture_end(&f);
  }
}

TEST(two_computers_with_one_user_folder_have_one_claim) {
  fixture f, other;
  odd_os os, second;
  two_places(&f, &os, "rule-computers");
  other = f;
  second = os;
  second.computer = 1;
  other.os = odd_os_table(&second);
  open_keeping(&f);
  open_keeping(&other);
  CHECK(said(&other, "project.kept-changes-other-window"));
  set(&f, "speed", 7);
  set_in(&other, TWO_ID, "speed", 8);
  fixture_close(&f);
  fixture_close(&other);
  CHECK(open_shows(&f, 7));
  CHECK_INT(value_in(&f, TWO_ID, "speed"), 8);
  fixture_end(&f);
}

// ---- Folders that get other numbers or IDs ----

TEST(a_disk_that_numbers_folders_anew_does_not_bring_old_edits_again) {
  fixture f;
  odd_os os;
  two_places(&f, &os, "rule-numbers");
  keep(&f, SCENE_ID, 7);
  for (int i = 1; i < 5; i++) { // One mount each.
    os.number = (uint64_t)i;
    CHECK(open_shows(&f, i == 1 ? 7 : 20 + i - 1));
    CHECK_INT(dirty(&f), i == 1);
    CHECK_INT(*f.said != 0, i == 1);
    set(&f, "speed", 20 + i);
    CHECK(spfx_project_save(f.project));
    fixture_close(&f);
    CHECK(drafts(&f) <= i + 1); // A known limit: one small list stays for each.
  }
  fixture_end(&f);
}

TEST(edits_that_a_first_copy_dealt_with_do_not_come_to_a_second_one) {
  for (int saved = 0; saved < 2; saved++) { // As something else, or taken back first.
    fixture f;
    fixture_new(&f, "rule-copies");
    keep(&f, SCENE_ID, 7);
    replace_folder(&f, 1);
    CHECK(open_shows(&f, 7));
    set(&f, "speed", saved ? 9 : 1);
    CHECK(spfx_project_save(f.project));
    fixture_close(&f);
    replace_folder(&f, 2);
    CHECK(open_shows(&f, saved ? 9 : 1));
    CHECK(!dirty(&f));
    CHECK_STR(f.said, "");
    fixture_end(&f);
  }
}

TEST(a_folder_replaced_while_it_is_open_does_not_hide_its_edits) {
  for (int kept = 0; kept < 2; kept++) { // Whether there was something before.
    fixture f, other;
    fixture_new(&f, "rule-replaced");
    put(&f, TWO, TWO_HEAD "speed = 1\n");
    if (kept) keep(&f, SCENE_ID, 7);
    open_keeping(&f);
    set(&f, "speed", 8);
    other = f;
    replace_folder(&f, 1);
    CHECK(open_shows(&other, kept ? 7 : 1));
    set_in(&other, TWO_ID, "speed", 3);
    fixture_close(&other);
    fixture_close(&f);
    open_keeping(&f);
    CHECK_INT(value_of(&f, "speed"), kept ? 7 : 1);
    CHECK_INT(value_in(&f, TWO_ID, "speed"), 3);
    CHECK(backed_up(&f, "speed = 8"));
    CHECK(said(&f, "project.kept-changes-aside"));
    CHECK(spfx_project_save(f.project));
    fixture_close(&f);
    open_keeping(&f);
    CHECK_STR(f.said, "");
    CHECK(!dirty(&f));
    fixture_end(&f);
  }
}

TEST(what_a_folder_had_to_say_is_said_in_the_one_that_replaced_it) {
  fixture f, other;
  fixture_new(&f, "rule-said");
  open_keeping(&f);
  other = f;
  open_keeping(&other);
  set(&other, "speed", 8);
  fixture_close(&other); // It is copied, and only a list apart says so.
  replace_folder(&f, 1);
  fixture_close(&f);
  open_keeping(&f);
  CHECK(said(&f, "project.kept-changes-closing"));
  CHECK(heard_words(".spfx/backup/scenes/"));
  CHECK(!said(&f, "project.kept-changes")); // No edits came along.
  fixture_close(&f);
  open_keeping(&f);
  CHECK_STR(f.said, "");
  fixture_end(&f);
}

TEST(a_project_whose_id_changes_while_it_is_open_keeps_all_edits) {
  for (int both = 0; both < 2; both++) { // Whether both windows have edited the same scene.
    fixture f, other;
    fixture_new(&f, "rule-id");
    put(&f, TWO, TWO_HEAD "speed = 1\n");
    open_keeping(&f);
    set(&f, "speed", 7);
    put(&f, "project.toml", "spfx = \"project 1\"\nid = \"" OTHER_ID "\"\nname = \"Test\"\n");
    other = f;
    open_keeping(&other);
    CHECK(
        !said(&other, "project.kept-changes-other-window")); // Its lists have another name, as its lock has.
    set_in(&other, both ? SCENE_ID : TWO_ID, "speed", 5);
    fixture_close(&other);
    fixture_close(&f);
    open_keeping(&f);
    CHECK_INT(value_of(&f, "speed"), 7);
    CHECK(backed_up(&f, "speed = 5")); // Both had the first list, so one of them can only be copied.
    CHECK(said(&f, "project.kept-changes-aside"));
    CHECK(spfx_project_save(f.project));
    fixture_close(&f);
    CHECK_INT(drafts(&f), 0);
    fixture_end(&f);
  }
}

TEST(messages_do_not_hide_edits_kept_under_another_id) {
  fixture f, second, third;
  fixture_new(&f, "rule-id-said");
  put(&f, TWO, TWO_HEAD "speed = 1\n");
  open_keeping(&f);
  set(&f, "speed", 7);
  put(&f, "project.toml", "spfx = \"project 1\"\nid = \"" OTHER_ID "\"\nname = \"Test\"\n");
  second = third = f;
  open_keeping(&second);
  open_keeping(&third);
  set_in(&third, TWO_ID, "speed", 5);
  fixture_close(&third); // Without the claim, so there is a list with only a message.
  fixture_close(&second);
  fixture_close(&f);
  CHECK_INT(lists_named(&f, ".apart"), 1);
  CHECK(open_shows(&f, 7));
  CHECK(said(&f, "project.kept-changes-closing"));
  CHECK(backed_up(&f, "speed = 5"));
  fixture_end(&f);
}

// Whose turn is higher than that of any list which was read as this folder's own.
TEST(a_list_that_was_left_alone_does_not_come_before_newer_ones) {
  fixture f;
  fixture_new(&f, "rule-left-alone");
  put(&f, TWO, TWO_HEAD "speed = 1\n");
  for (int i = 0; i < 3; i++) keep(&f, SCENE_ID, 5 + i);
  // Another branch, in which the project has another ID and not that scene.
  put(&f, "project.toml", "spfx = \"project 1\"\nid = \"" OTHER_ID "\"\nname = \"Test\"\n");
  rename_in(&f, "game/" ONE, "away.toml");
  open_keeping(&f);
  CHECK(said(&f, "project.kept-changes-elsewhere"));
  set_in(&f, TWO_ID, "speed", 3);
  fixture_close(&f);
  CHECK_INT(drafts(&f), 2);
  rename_in(&f, "away.toml", "game/" ONE);
  open_keeping(&f);
  CHECK_INT(value_in(&f, TWO_ID, "speed"), 3);
  CHECK_INT(value_of(&f, "speed"), 1);
  CHECK(backed_up(&f, "speed = 7"));
  CHECK(heard_words("because others come first"));
  fixture_end(&f);
}

// ---- What can't be looked at or written ----

TEST(a_folder_that_cannot_be_looked_at_does_not_cost_an_edit) {
  for (int kept = 1; kept < 4; kept += 2) { // How many lists there were before, so how high the turn is.
    fixture f;
    fixture_new(&f, "rule-blind");
    for (int i = 0; i < kept; i++) keep(&f, SCENE_ID, 7);
    // It was moved, and nobody may look at where it was.
    rename_in(&f, "game", "mine");
    CHECK_INT(f.os.make_folders(f.os.user, f.base, "game"), TLS_OS_OK);
    go_to(&f, "mine");
    odd_os os = {.blind = "/game", .blinks = -1};
    f.os = odd_os_table(&os);
    open_keeping(&f);
    CHECK_INT(value_of(&f, "speed"), 1);
    CHECK(heard_folder("/game", "\"")); // Where to look.
    set(&f, "speed", 8);
    fixture_close(&f);
    CHECK(backed_up(&f, "speed = 8"));
    os.blinks = 0;
    CHECK(open_shows(&f, 7));
    CHECK(said(&f, "project.kept-changes-closing"));
    fixture_end(&f);
  }
}

TEST(a_folder_that_cannot_be_looked_at_for_a_moment_costs_nothing) {
  fixture f;
  fixture_new(&f, "rule-blink");
  keep(&f, SCENE_ID, 7);
  rename_in(&f, "game", "mine");
  CHECK_INT(f.os.make_folders(f.os.user, f.base, "game"), TLS_OS_OK);
  go_to(&f, "mine");
  odd_os os = {.blind = "/game", .blinks = 1};
  f.os = odd_os_table(&os);
  open_keeping(&f);
  CHECK_INT(value_of(&f, "speed"), 1);
  os.clock_ns += 2 * SECOND;
  spfx_project_update(f.project);
  CHECK_INT(value_of(&f, "speed"), 7);
  CHECK(said(&f, "project.kept-changes-back"));
  fixture_end(&f);
}

TEST(copies_are_said_at_the_next_open_wherever_the_claim_fails) {
  for (int unreadable = 0; unreadable < 2; unreadable++) {
    fixture f;
    fixture_new(&f, "rule-no-claim");
    keep(&f, SCENE_ID, 7);
    odd_os os = {0};
    os.no_locks = !unreadable;
    os.unreadable = unreadable ? ".draft" : NULL;
    f.os = odd_os_table(&os);
    open_keeping(&f);
    CHECK(!said(&f, "project.kept-changes-closing"));
    set(&f, "speed", 8);
    fixture_close(&f);
    CHECK(backed_up(&f, "speed = 8"));
    open_keeping(&f);
    CHECK(said(&f, "project.kept-changes-closing"));
    CHECK(heard_words(".spfx/backup"));
    fixture_close(&f);
    open_keeping(&f);
    CHECK(!said(&f, "project.kept-changes-closing")); // Nothing was copied this time.
    fixture_end(&f);
  }
}

TEST(borrowed_edits_that_will_come_again_are_said) {
  fixture f;
  fixture_new(&f, "rule-borrowed-firm");
  keep(&f, SCENE_ID, 7);
  char name[PRJ_USER_NAME];
  find_list(&f, name);
  replace_folder(&f, 1);
  CHECK(open_shows(&f, 7));
  odd_os os = {.held = ".draft", .held_firmly = true};
  f.project->os = odd_os_table(&os);
  set(&f, "speed", 9);
  CHECK(spfx_project_save(f.project));
  CHECK(said(&f, "project.kept-changes-stale"));
  CHECK(heard_words(name));
  CHECK(heard_words("no longer needed")); // It may be the only copy that folder has.
  fixture_end(&f);
}

TEST(an_empty_list_does_not_hide_that_another_one_is_not_named) {
  fixture f, other;
  fixture_new(&f, "rule-not-named");
  keep(&f, SCENE_ID, 7);
  replace_folder(&f, 1);
  CHECK(open_shows(&f, 7));
  CHECK(spfx_project_save(f.project));
  fixture_close(&f); // Leaves an empty list, which names the borrowed one.
  open_keeping(&f);
  other = f;
  open_keeping(&other);
  put_bytes(f.root, ".spfx/backup", "not a folder", 12); // So that the edit goes into a list apart.
  set(&other, "speed", 5);
  fixture_close(&other);
  fixture_close(&f);
  drop(&f, ".spfx/backup");
  odd_os os = {.held = ".apart"};
  f.os = odd_os_table(&os);
  CHECK(open_shows(&f, 5));
  set(&f, "speed", 7); // Taken back.
  fixture_close(&f);
  CHECK(open_shows(&f, 7));
  CHECK(!dirty(&f));
  CHECK_STR(f.said, "");
  fixture_end(&f);
}

TEST(what_a_crash_left_of_a_list_goes_after_a_day) {
  for (int old = 0; old < 2; old++) {
    fixture f;
    fixture_new(&f, "rule-strays");
    keep(&f, SCENE_ID, 7);
    char name[PRJ_USER_NAME], stray[PRJ_USER_NAME + 32];
    find_list(&f, name);
    snprintf(stray, sizeof(stray), "%s.0123abcd" TLS_TEMP_SUFFIX, name);
    put_bytes(f.user, stray, "half", 4);
    snprintf(stray, sizeof(stray), "saves/%.29s.save.0123abcd" TLS_TEMP_SUFFIX, name + sizeof("drafts"));
    put_bytes(f.user, stray, "half", 4);
    put_bytes(f.user, "drafts/another.draft.0123abcd" TLS_TEMP_SUFFIX, "half", 4);
    odd_os os = {.aged = old ? TLS_TEMP_SUFFIX : NULL};
    f.os = odd_os_table(&os);
    open_and_close(&f);
    CHECK_INT(lists_named(&f, TLS_TEMP_SUFFIX), old ? 1 : 2); // A younger one may still be written.
    tls_os_info info;
    CHECK_INT(f.os.info(f.os.user, f.user, stray, &info), old ? TLS_OS_NOT_FOUND : TLS_OS_OK);
    fixture_end(&f);
  }
}

TEST(a_turn_that_cannot_be_exceeded_does_not_hide_newer_edits) {
  fixture f;
  fixture_new(&f, "rule-last-turn");
  keep(&f, SCENE_ID, 7);
  char name[PRJ_USER_NAME], last[PRJ_USER_NAME];
  find_list(&f, name);
  snprintf(last, sizeof(last), "%s", name);
  char *turn = strstr(last, "-00000001-");
  CHECK(turn != NULL);
  if (turn) memcpy(turn, "-ffffffff-", 10);
  CHECK_INT(f.os.rename_file(f.os.user, f.user, name, last), TLS_OS_OK);
  for (int i = 7; i < 10; i++) {
    CHECK(open_shows(&f, i));
    CHECK_STR(f.said, "");
    set(&f, "speed", i + 1);
    fixture_close(&f);
    CHECK_INT(drafts(&f), 1);
  }
  fixture_end(&f);
}

// ---- Rules that no test noticed when they were broken ----

TEST(an_edit_closed_while_an_older_one_waits_is_the_newer_one) {
  fixture f;
  fixture_new(&f, "rule-settle");
  keep(&f, SCENE_ID, 7);
  put(&f, ONE, TWO_HEAD "speed = 4\n"); // So the 7 waits.
  open_keeping(&f);
  put(&f, ONE, HEAD "speed = 1\n");
  prj_sync(f.project, (const char *const[]){""}, 1);
  set(&f, "speed", 9);
  fixture_close(&f); // Without an update in between.
  CHECK(open_shows(&f, 9));
  CHECK(backed_up(&f, "speed = 7"));
  CHECK(said(&f, "project.kept-changes-closing"));
  fixture_end(&f);
}

TEST(an_edit_saved_while_an_older_one_waits_outlives_a_crash) {
  fixture f;
  fixture_new(&f, "rule-quiet");
  keep(&f, SCENE_ID, 7);
  put(&f, ONE, TWO_HEAD "speed = 4\n");
  open_keeping(&f);
  put(&f, ONE, HEAD "speed = 1\n");
  prj_sync(f.project, (const char *const[]){""}, 1);
  set(&f, "speed", 9);
  faulty_os faulty = {.inner = tls_os_system()};
  prj_draft_keep(f.project, PRJ_KEEP_BEFORE_SAVE);
  faulty.stop = true; // Right after that.
  faulty.fail_at = 1;
  f.project->os = faulty_os_table(&faulty);
  fixture_close(&f);
  f.os = tls_os_system();
  CHECK(open_shows(&f, 9));
  CHECK(backed_up(&f, "speed = 7"));
  fixture_end(&f);
}

TEST(a_window_that_takes_the_claim_at_its_close_passes_messages_on) {
  fixture f, second, third;
  fixture_new(&f, "rule-pass-on");
  open_keeping(&f);
  second = third = f;
  open_keeping(&second);
  open_keeping(&third);
  set(&second, "speed", 8);
  fixture_close(&second); // It is copied, and that is to be said.
  fixture_close(&f);
  fixture_close(&third);
  open_keeping(&f);
  CHECK(said(&f, "project.kept-changes-closing"));
  CHECK(heard_words("another window has this project open"));
  CHECK(backed_up(&f, "speed = 8"));
  fixture_end(&f);
}

TEST(a_window_whose_folder_was_moved_writes_apart) {
  for (int held = 0; held < 2; held++) { // Whether its last list can be removed.
    fixture f;
    fixture_new(&f, "rule-moved");
    keep(&f, SCENE_ID, 7);
    open_keeping(&f);
    set(&f, "speed", 8);
    rename_in(&f, "game", "mine");
    odd_os os = {.held = held ? ".draft" : NULL};
    f.project->os = odd_os_table(&os);
    fixture_close(&f);
    CHECK_INT(lists_named(&f, ".apart"), 1);
    CHECK_INT(lists_named(&f, ".draft"), held ? 2 : 0); // With a list that says it is over.
    go_to(&f, "mine");
    CHECK(open_shows(&f, 8));
    CHECK_STR(f.said, "");
    fixture_end(&f);
  }
}

TEST(of_several_lists_apart_the_newest_is_put_back) {
  fixture f, windows[3];
  fixture_new(&f, "rule-aparts");
  open_keeping(&f);
  put_bytes(f.root, ".spfx/backup", "not a folder", 12); // So that nothing can be copied.
  for (int i = 0; i < 3; i++) {
    windows[i] = f;
    open_keeping(&windows[i]);
    set(&windows[i], "speed", 5 + i);
    fixture_close(&windows[i]);
    SDL_Delay(15); // The time of the files tells which is newer.
  }
  fixture_close(&f);
  CHECK_INT(drafts(&f), 3);
  drop(&f, ".spfx/backup");
  CHECK(open_shows(&f, 7));
  CHECK(backed_up(&f, "speed = 5") && backed_up(&f, "speed = 6"));
  fixture_end(&f);
}

TEST(edits_of_two_other_folders_are_not_mixed) {
  fixture f, first, second;
  fixture_new(&f, "rule-not-mixed");
  put(&f, TWO, TWO_HEAD "speed = 1\n");
  first = second = f;
  go_to(&first, "first");
  go_to(&second, "second");
  copy_folder(f.root, first.root);
  copy_folder(f.root, second.root);
  keep(&first, TWO_ID, 5);
  SDL_Delay(15);
  keep(&second, SCENE_ID, 7);
  remove_folder(&f, "first");
  remove_folder(&f, "second");
  CHECK(open_shows(&f, 7));
  CHECK_INT(value_in(&f, TWO_ID, "speed"), 1); // Of the older one, so only copied.
  CHECK(backed_up(&f, "speed = 5"));
  fixture_end(&f);
}

TEST(a_file_that_refused_kept_edits_is_still_followed) {
  fixture f;
  fixture_new(&f, "rule-refused");
  keep(&f, SCENE_ID, 7);
  put(&f, ONE, "spfx = \"prefab 1\"\nid = \"" SCENE_ID "\"\nspeed = 4\n"); // Now of another kind.
  CHECK(open_shows(&f, 4));
  CHECK(backed_up(&f, "speed = 7"));
  put(&f, ONE, HEAD "speed = 1\n");
  prj_sync(f.project, (const char *const[]){""}, 1);
  spfx_project_update(f.project);
  CHECK_INT(value_of(&f, "speed"), 1);
  fixture_end(&f);
}

TEST(a_new_document_that_is_put_back_has_its_place) {
  fixture f;
  fixture_new(&f, "rule-adopt");
  open_keeping(&f);
  spfx_id doc = new_scene(&f, "scenes/new.scene.toml", 4);
  fixture_close(&f);
  open_keeping(&f);
  const prj_file *file = prj_file_at(f.project, "scenes/new.scene.toml");
  CHECK(file && file->id.value == doc.value); // Before anything else could look for a free one.
  fixture_end(&f);
}
