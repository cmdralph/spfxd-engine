// Edits that come from another folder of the project: when they are put back here, when they are only copied,
// and what is said of them.
#include "project/draft_fixture.h"

#define OTHER_PROJECT "spfx = \"project 1\"\nid = \"" OTHER_ID "\"\nname = \"Other\"\n"
#define PUT_BACK      "\" were put back here."
#define OTHERS        "There are other unsaved changes to this project too"

static void to_a_disk(fixture *f, odd_os *os, const char *from, const char *to, uint64_t number) {
  char game[32];
  rename_in(f, from, to);
  snprintf(game, sizeof(game), "%s/game", to);
  go_to(f, game);
  os->number = number;
}

// A copy of the project on a stick beside the one at home.
static void home_and_stick(fixture *home, fixture *stick, const char *name) {
  fixture_new(home, name);
  put(home, TWO, TWO_HEAD "speed = 1\n");
  *stick = *home;
  go_to(stick, "stick/game");
  copy_folder(home->root, stick->root);
}

// ---- This folder's own edits, with which another one had dealt ----

// The disk had another name for a while, or the project was on a stick and its folder has its number again.
TEST(own_edits_that_another_folder_dealt_with_come_back_with_a_message) {
  for (int way = 0; way < 8; way++) {
    bool moved = way & 1, saved = way & 2, apart = way & 4;
    fixture f;
    odd_os os;
    two_places(&f, &os, "borrowed-dealt-with");
    open_keeping(&f);
    set(&f, "speed", 7);
    if (!apart) fixture_close(&f);
    rename_in(&f, "a", "off");
    if (apart) fixture_close(&f); // Into a list apart, because the folder is away.
    to_a_disk(&f, &os, "off", "b", moved);
    CHECK(open_shows(&f, 7));
    if (saved)
      set(&f, "speed", 9);
    else
      CHECK(spfx_project_revert(f.project, id_of(SCENE_ID), "Go back"));
    if (saved) CHECK(spfx_project_save(f.project));
    fixture_close(&f);
    to_a_disk(&f, &os, "b", "a", 0);
    CHECK(open_shows(&f, 7));
    CHECK(dirty(&f));
    CHECK(said(&f, "project.kept-changes"));
    CHECK(heard_words("although they had been dealt with in \""));
    CHECK(heard_folder("/b/game", "\"."));
    fixture_close(&f);
    CHECK(open_shows(&f, 7)); // Once is enough.
    CHECK(!heard_words("dealt with"));
    fixture_end(&f);
  }
}

TEST(own_edits_that_were_dealt_with_and_saved_are_no_news) {
  fixture f;
  odd_os os;
  two_places(&f, &os, "borrowed-dealt-saved");
  keep(&f, SCENE_ID, 7);
  to_a_disk(&f, &os, "a", "b", 0);
  CHECK(open_shows(&f, 7));
  CHECK(spfx_project_save(f.project));
  fixture_close(&f);
  to_a_disk(&f, &os, "b", "a", 0);
  CHECK(open_shows(&f, 7));
  CHECK(!dirty(&f));
  CHECK_STR(f.said, "");
  fixture_end(&f);
}

TEST(own_edits_that_come_in_at_the_close_are_said_at_the_next_open) {
  fixture f;
  odd_os os;
  two_places(&f, &os, "borrowed-dealt-late");
  keep(&f, SCENE_ID, 7);
  to_a_disk(&f, &os, "a", "b", 1);
  CHECK(open_shows(&f, 7));
  CHECK(spfx_project_revert(f.project, id_of(SCENE_ID), "Go back"));
  fixture_close(&f);
  to_a_disk(&f, &os, "b", "a", 0);
  os.no_locks = true;
  CHECK(open_shows(&f, 1));
  os.no_locks = false;
  fixture_close(&f);
  CHECK(open_shows(&f, 7));
  CHECK(heard_words("although they had been dealt with in \""));
  CHECK(heard_folder("/b/game", "\"."));
  fixture_end(&f);
}

// ---- A number that was free ----

// The project's folder was replaced by a copy, and a backup of it then got the number of the first.
TEST(a_copy_with_a_number_that_was_free_only_borrows) {
  for (int left = 0; left < 2; left++) { // Whether the edit is still unsaved in the backup.
    fixture f, backup;
    fixture_new(&f, "borrowed-free-number");
    odd_os os = {.disks = {"/game", "/backup"}, .one_disk = true};
    f.os = odd_os_table(&os);
    keep(&f, SCENE_ID, 7);
    os.numbers[0] = 1;
    backup = f;
    go_to(&backup, "backup");
    copy_folder(f.root, backup.root);
    CHECK(open_shows(&backup, 7));
    CHECK(said(&backup, "project.kept-changes"));
    CHECK(heard_folder("/game", PUT_BACK));
    CHECK(!heard_words("gone")); // It is there.
    if (!left) CHECK(spfx_project_revert(backup.project, id_of(SCENE_ID), "Go back"));
    fixture_close(&backup);
    CHECK(open_shows(&f, 7));
    CHECK(dirty(&f));
    CHECK(heard_folder("/game", PUT_BACK));
    fixture_close(&f);
    fixture_end(&backup);
  }
}

// Another project has the old path now, so the folder was renamed.
TEST(edits_follow_a_renamed_folder_whose_place_another_project_took) {
  for (int now = 0; now < 3; now++) { // It has another ID, none that can be read, or no project file.
    fixture f;
    fixture_new(&f, "borrowed-place-taken");
    keep(&f, SCENE_ID, 7);
    rename_in(&f, "game", "renamed");
    CHECK_INT(f.os.make_folders(f.os.user, f.root, ""), TLS_OS_OK);
    if (now == 0) put(&f, "project.toml", OTHER_PROJECT);
    if (now == 1) put(&f, "project.toml", "not = \"ours\"\n");
    go_to(&f, "renamed");
    CHECK(open_shows(&f, 7));
    CHECK(dirty(&f));
    CHECK_STR(f.said, "");
    fixture_end(&f);
  }
}

TEST(a_folder_that_is_there_is_not_said_to_be_gone) {
  for (int none = 0; none < 2; none++) { // Whether its project file has another ID or isn't there.
    fixture f, clone;
    home_and_stick(&f, &clone, "borrowed-not-gone");
    keep(&f, SCENE_ID, 7);
    if (none)
      drop(&f, "project.toml");
    else
      put(&f, "project.toml", OTHER_PROJECT);
    CHECK(open_shows(&clone, 7));
    CHECK(heard_folder("/game", PUT_BACK));
    CHECK(!heard_words("because that folder"));
    fixture_close(&clone);
    fixture_end(&f);
  }
}

// ---- What comes first ----

static void damage_the_list(const fixture *f) {
  char name[PRJ_USER_NAME];
  find_list(f, name);
  put_bytes(f->user, name, "damaged", 7);
}

// A list of this folder that says nothing doesn't keep the edits of another one away.
TEST(edits_from_a_stick_are_put_back_each_time) {
  fixture home, stick;
  home_and_stick(&home, &stick, "borrowed-second-round");
  for (int speed = 7; speed < 10; speed++) {
    keep(&stick, SCENE_ID, speed);
    rename_in(&home, "stick", "off");
    CHECK(open_shows(&home, speed));
    CHECK(dirty(&home));
    CHECK_STR(home.said, " project.kept-changes ");
    CHECK(heard_folder("/stick/game", PUT_BACK));
    CHECK(spfx_project_save(home.project));
    fixture_close(&home);
    rename_in(&home, "off", "stick");
    put(&stick, ONE, text_of(&home, ONE)); // It gets the saved project each time.
  }
  CHECK(!there(&home, ".spfx/backup"));
  fixture_end(&home);
}

TEST(a_damaged_list_does_not_keep_borrowed_edits_away) {
  fixture home, stick;
  home_and_stick(&home, &stick, "borrowed-damaged");
  keep(&home, SCENE_ID, 7);
  damage_the_list(&home);
  keep(&stick, SCENE_ID, 9);
  rename_in(&home, "stick", "off");
  CHECK(open_shows(&home, 9));
  CHECK(dirty(&home));
  CHECK(heard_words("is damaged"));
  CHECK(!heard_words("others come first"));
  fixture_end(&home);
}

// It was dealt with, but can't be removed.
TEST(an_old_list_that_stays_does_not_keep_borrowed_edits_away) {
  fixture home, stick;
  home_and_stick(&home, &stick, "borrowed-old-stays");
  odd_os os = {.held = ".draft"};
  home.os = odd_os_table(&os);
  keep(&home, SCENE_ID, 7);
  CHECK(open_shows(&home, 7));
  CHECK(spfx_project_revert(home.project, id_of(SCENE_ID), "Go back"));
  fixture_close(&home);
  keep(&stick, SCENE_ID, 9);
  rename_in(&home, "stick", "off");
  CHECK(open_shows(&home, 9));
  CHECK_STR(home.said, " project.kept-changes ");
  fixture_end(&home);
}

static void keep_apart(fixture *f, int speed) {
  open_keeping(f);
  set(f, "speed", speed);
  set_in(f, TWO_ID, "speed", 5);
  rename_in(f, "one", "away");
  fixture_close(f);
  rename_in(f, "away", "one");
  CHECK_INT(lists_named(f, ".apart"), 1);
}

// This folder has only a list apart, and an empty one if it had borrowed something before.
TEST(the_newer_of_a_list_apart_and_borrowed_edits_comes_first) {
  for (int way = 0; way < 4; way++) {
    bool apart_newer = way & 1, empty = way & 2;
    fixture f, one, stick;
    home_and_stick(&f, &stick, "borrowed-apart");
    one = f;
    go_to(&one, "one/game");
    copy_folder(f.root, one.root);
    if (empty) {
      keep(&stick, SCENE_ID, 3);
      rename_in(&f, "stick", "off");
      CHECK(open_shows(&one, 3));
      CHECK(spfx_project_revert(one.project, id_of(SCENE_ID), "Go back"));
      fixture_close(&one);
      rename_in(&f, "off", "stick");
    }
    if (!apart_newer) keep_apart(&one, 7);
    SDL_Delay(15); // The time of the files tells which is newer.
    keep(&stick, SCENE_ID, 9);
    SDL_Delay(15);
    if (apart_newer) keep_apart(&one, 7);
    rename_in(&f, "stick", "off");
    CHECK(open_shows(&one, apart_newer ? 7 : 9));
    CHECK_INT(value_in(&one, TWO_ID, "speed"), 5); // Of which nothing newer is known.
    CHECK(dirty(&one) && dirty_in(&one, TWO_ID));
    CHECK(backed_up(&one, apart_newer ? "speed = 9" : "speed = 7"));
    CHECK_INT(heard_folder("/stick/game", PUT_BACK), !apart_newer);
    CHECK(!heard_folder("/one/game", PUT_BACK)); // Those are its own.
    CHECK_INT(heard_words(OTHERS), apart_newer);
    CHECK_INT(heard_words("replaced by newer ones"), !apart_newer);
    CHECK_INT(heard_words("others come first"), apart_newer);
    fixture_close(&one);
    fixture_end(&f);
  }
}

// ---- What is said only if it is so ----

TEST(borrowed_edits_that_were_saved_are_no_news) {
  fixture f;
  fixture_new(&f, "borrowed-saved");
  keep(&f, SCENE_ID, 7);
  replace_folder(&f);
  put(&f, ONE, HEAD "speed = 7\n");
  CHECK(open_shows(&f, 7));
  CHECK(!dirty(&f));
  CHECK_STR(f.said, "");
  fixture_end(&f);
}

TEST(borrowed_edits_that_are_all_replaced_are_not_said_to_be_back) {
  for (int blocked = 0; blocked < 2; blocked++) { // Then there is no copy either, and that is said.
    fixture f;
    odd_os os;
    two_places(&f, &os, "borrowed-replaced");
    keep(&f, SCENE_ID, 7);
    os.number = 1;
    os.no_locks = true;
    if (blocked) put_bytes(f.root, ".spfx/backup", "not a folder", 12);
    CHECK(open_shows(&f, 1));
    set(&f, "speed", 9); // Before the borrowed one comes in.
    os.no_locks = false;
    os.clock_ns = 2000000000;
    spfx_project_update(f.project);
    CHECK_INT(value_of(&f, "speed"), 9);
    CHECK_INT(backed_up(&f, "speed = 7"), !blocked);
    CHECK(!heard_words("put back here"));
    CHECK_INT(heard_words(OTHERS), !blocked);
    CHECK_INT(heard_folder("/a/game", "\"."), !blocked);
    CHECK_INT(heard_words("No copy could be made"), blocked);
    fixture_end(&f);
  }
}

TEST(borrowed_edits_that_wait_are_not_said_to_be_back) {
  fixture f;
  odd_os os;
  two_places(&f, &os, "borrowed-waits");
  keep(&f, SCENE_ID, 7);
  os.number = 1;
  os.unreadable = ONE;
  open_keeping(&f);
  CHECK(heard_words("can't be read right now"));
  CHECK(!heard_words("put back here") && !heard_words(OTHERS));
  os.unreadable = NULL;
  os.clock_ns = 2000000000;
  look_again(&f);
  CHECK_INT(value_of(&f, "speed"), 7);
  CHECK(said(&f, "project.kept-changes-back"));
  fixture_end(&f);
}

TEST(borrowed_edits_that_fit_nowhere_are_said_to_be_copied) {
  fixture f;
  odd_os os;
  two_places(&f, &os, "borrowed-no-fit");
  keep(&f, SCENE_ID, 7);
  os.number = 1;
  put(&f, ONE, HEAD "speed = = 1\n");
  open_keeping(&f);
  CHECK(backed_up(&f, "speed = 7"));
  CHECK(!heard_words("put back here"));
  CHECK(heard_words(OTHERS));
  CHECK(heard_folder("/a/game", "\"."));
  fixture_end(&f);
}

// Its main list, and one apart of a second window that closed while the folder was away.
TEST(a_borrowed_folder_is_named_once) {
  fixture f, second;
  odd_os os;
  two_places(&f, &os, "borrowed-once");
  open_keeping(&f);
  second = f;
  open_keeping(&second);
  set(&second, "speed", 7);
  set_in(&f, TWO_ID, "speed", 5);
  rename_in(&f, "a", "off");
  fixture_close(&second);
  rename_in(&f, "off", "a");
  fixture_close(&f);
  CHECK_INT(drafts(&f), 2);
  os.number = 1;
  CHECK(open_shows(&f, 7));
  CHECK_INT(value_in(&f, TWO_ID, "speed"), 5);
  CHECK_STR(f.said, " project.kept-changes ");
  CHECK(heard_folder("/a/game", PUT_BACK));
  fixture_end(&f);
}

// While the window closes they only go into the next list. The next open puts them back and says so.
TEST(borrowed_edits_that_come_in_at_the_close_are_said_at_the_next_open) {
  fixture f;
  odd_os os;
  two_places(&f, &os, "borrowed-late");
  keep(&f, SCENE_ID, 7);
  os.number = 1;
  os.no_locks = true;
  CHECK(open_shows(&f, 1));
  os.no_locks = false;
  fixture_close(&f);
  CHECK(open_shows(&f, 7));
  CHECK(dirty(&f));
  CHECK(heard_folder("/a/game", PUT_BACK));
  fixture_end(&f);
}
