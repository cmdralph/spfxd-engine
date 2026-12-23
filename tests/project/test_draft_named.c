// Which list says of which other one that it was dealt with, and what is said of the lists of other folders.
#include "project/draft_fixture.h"

#define THREE      "scenes/three.scene.toml"
#define THREE_ID   "3f5kznwj47ta"
#define THREE_HEAD "spfx = \"scene 1\"\nid = \"" THREE_ID "\"\n"

static void set_project(const fixture *f, const char *id) {
  char text[256];
  snprintf(text, sizeof(text), "spfx = \"project 1\"\nid = \"%s\"\nname = \"Test\"\n", id);
  put(f, "project.toml", text);
}

// Opens what must show this without anything to say of it.
static void check_quiet(fixture *f, int speed, bool unsaved) {
  CHECK(open_shows(f, speed));
  CHECK_INT(dirty(f), unsaved);
  CHECK_STR(f->said, "");
  fixture_close(f);
}

// ---- Other projects with this folder's number ----

// Two disks with one name, on which different projects lie at the top.
TEST(an_empty_list_of_another_project_does_not_count_here) {
  fixture f, other;
  odd_os os;
  two_places(&f, &os, "named-other-project");
  other = f;
  go_to(&other, "other/game");
  put(&other, THREE, THREE_HEAD "speed = 1\n");
  set_project(&other, OTHER_ID);
  rename_in(&f, "a", "first");
  rename_in(&f, "other", "a");
  go_to(&other, "a/game");
  keep(&other, THREE_ID, 4);
  os.number = 1; // It was mounted anew, so it borrows from itself and keeps an empty list.
  open_keeping(&other);
  CHECK_INT(value_in(&other, THREE_ID, "speed"), 4);
  CHECK(spfx_project_save(other.project));
  fixture_close(&other);
  int before = drafts(&f);
  rename_in(&f, "a", "other");
  rename_in(&f, "first", "a");
  keep(&f, SCENE_ID, 7);
  CHECK_INT(drafts(&f), before + 1);
  rename_in(&f, "a", "first");
  rename_in(&f, "other", "a");
  open_and_close(&other);
  CHECK_STR(other.said, " project.kept-changes-elsewhere "); // It can't tell whether anyone needs the 7.
  CHECK(heard_words("another project that was in this folder"));
  CHECK_INT(drafts(&f), before + 1);
  rename_in(&f, "a", "other");
  rename_in(&f, "first", "a");
  check_quiet(&f, 7, true);
  fixture_end(&f);
}

TEST(messages_of_another_project_stay_for_that_one) {
  fixture f, other;
  fixture_new(&f, "named-other-messages");
  open_keeping(&f);
  other = f;
  open_keeping(&other);
  set(&other, "speed", 8);
  fixture_close(&other); // Copied, and a list says so.
  fixture_close(&f);
  set_project(&f, OTHER_ID);
  rename_in(&f, "game/scenes", "scenes");
  open_and_close(&f);
  CHECK_STR(f.said, "");
  CHECK_INT(drafts(&f), 1);
  set_project(&f, PROJECT_ID);
  rename_in(&f, "scenes", "game/scenes");
  open_and_close(&f);
  CHECK(said(&f, "project.kept-changes-closing"));
  CHECK_INT(drafts(&f), 0);
  fixture_end(&f);
}

TEST(an_id_that_changes_and_comes_back_does_not_bring_old_edits) {
  fixture f;
  fixture_new(&f, "named-id-back");
  keep(&f, SCENE_ID, 7);
  replace_folder(&f);
  CHECK(open_shows(&f, 7));
  set(&f, "speed", 9);
  CHECK(spfx_project_save(f.project));
  fixture_close(&f);
  set_project(&f, OTHER_ID);
  check_quiet(&f, 9, false);
  set_project(&f, PROJECT_ID);
  check_quiet(&f, 9, false);
  fixture_end(&f);
}

// The list that is left has nothing in it that tells whose it is, but it names the other one.
TEST(names_in_a_list_of_another_project_count) {
  fixture f;
  char list[PRJ_USER_NAME];
  fixture_new(&f, "named-by-another-id");
  keep(&f, SCENE_ID, 7);
  find_list(&f, list);
  odd_os os = {.held = list};
  f.os = odd_os_table(&os);
  set_project(&f, OTHER_ID);
  CHECK(open_shows(&f, 7));
  set(&f, "speed", 9);
  CHECK(spfx_project_save(f.project));
  fixture_close(&f);
  os.held = NULL;
  CHECK_INT(drafts(&f), 2);
  set_project(&f, PROJECT_ID);
  check_quiet(&f, 9, false);
  fixture_end(&f);
}

// ---- Who names a list ----

// The first list can't be removed, so the second one names it. Both are borrowed later.
TEST(what_a_folder_had_settled_stays_so_when_it_is_gone) {
  for (int back = 0; back < 2; back++) { // Whether the edit was taken back, or saved as something else.
    fixture f;
    fixture_new(&f, "named-settled");
    put(&f, TWO, TWO_HEAD "speed = 1\n");
    keep(&f, SCENE_ID, 7);
    odd_os os = {.held = ".draft"};
    f.os = odd_os_table(&os);
    CHECK(open_shows(&f, 7));
    set(&f, "speed", back ? 1 : 9);
    CHECK(spfx_project_save(f.project));
    if (!back) set_in(&f, TWO_ID, "speed", 5);
    fixture_close(&f);
    os.held = NULL;
    CHECK(drafts(&f) > 1);
    replace_folder(&f);
    CHECK(open_shows(&f, back ? 1 : 9));
    CHECK(!dirty(&f));
    CHECK_INT(value_in(&f, TWO_ID, "speed"), back ? 1 : 5);
    CHECK_INT(*f.said != 0, !back);
    CHECK(!backed_up(&f, "speed = 7"));
    fixture_end(&f);
  }
}

// The same, but the folder is only away. So nothing here has dealt with its first list.
TEST(what_a_folder_had_settled_stays_so_when_it_is_away) {
  fixture f;
  odd_os os;
  two_places(&f, &os, "named-settled-away");
  keep(&f, SCENE_ID, 7);
  os.held = ".draft";
  CHECK(open_shows(&f, 7));
  set(&f, "speed", 9);
  CHECK(spfx_project_save(f.project));
  set_in(&f, TWO_ID, "speed", 5);
  fixture_close(&f);
  os.held = NULL;
  CHECK(drafts(&f) > 1);
  rename_in(&f, "a", "b");
  go_to(&f, "b/game");
  CHECK(open_shows(&f, 9));
  CHECK(!dirty(&f));
  CHECK_INT(value_in(&f, TWO_ID, "speed"), 5);
  CHECK(!heard_words("There are other unsaved changes"));
  CHECK(!backed_up(&f, "speed = 7"));
  fixture_end(&f);
}

TEST(what_a_copy_that_is_there_had_dealt_with_still_comes_to_another) {
  fixture f, first, second;
  fixture_new(&f, "named-there");
  first = second = f;
  go_to(&first, "first");
  go_to(&second, "second");
  copy_folder(f.root, first.root);
  copy_folder(f.root, second.root);
  keep(&f, SCENE_ID, 7);
  rename_in(&f, "game", "off");
  put_bytes(f.base, "game", "no folder", 9); // So that it can't be taken for renamed.
  for (int i = 0; i < 2; i++) {
    fixture *copy = i ? &second : &first;
    CHECK(open_shows(copy, 7));
    CHECK(said(copy, "project.kept-changes"));
    fixture_close(copy);
  }
  fixture_end(&f);
}

TEST(a_list_that_was_dealt_with_before_waits_until_it_can_be_read) {
  fixture f;
  odd_os os;
  char list[PRJ_USER_NAME];
  two_places(&f, &os, "named-unread");
  keep(&f, SCENE_ID, 7);
  find_list(&f, list);
  os.number = 1;
  CHECK(open_shows(&f, 7));
  set(&f, "speed", 9);
  CHECK(spfx_project_save(f.project));
  fixture_close(&f);
  os.number = 0; // So that it is this folder's own again.
  os.unreadable = list;
  os.reads = 0;
  CHECK(open_shows(&f, 9));
  CHECK_STR(f.said, " project.kept-changes-waiting ");
  fixture_close(&f);
  os.unreadable = NULL;
  CHECK(open_shows(&f, 9));
  CHECK(!dirty(&f));
  CHECK(backed_up(&f, "speed = 7"));
  fixture_end(&f);
}

TEST(edits_do_not_cover_what_was_saved_while_the_folder_was_on_another_disk) {
  fixture f;
  odd_os os;
  two_places(&f, &os, "named-stick");
  keep(&f, SCENE_ID, 7);
  rename_in(&f, "a", "b"); // Moved there, and so with another number.
  go_to(&f, "b/game");
  os.number = 1;
  CHECK(open_shows(&f, 7));
  set(&f, "speed", 9);
  CHECK(spfx_project_save(f.project));
  fixture_close(&f);
  rename_in(&f, "b", "a"); // And back.
  go_to(&f, "a/game");
  os.number = 2;
  CHECK(open_shows(&f, 9));
  CHECK(!dirty(&f));
  CHECK(backed_up(&f, "speed = 7"));
  CHECK(heard_words("There are other unsaved changes"));
  CHECK(heard_folder("/a/game", "\""));
  fixture_close(&f);
  check_quiet(&f, 9, false); // It is named now.
  fixture_end(&f);
}

TEST(a_copy_on_another_disk_does_not_hide_edits_without_a_word) {
  fixture a, b;
  odd_os os;
  two_places(&a, &os, "named-two-sticks");
  b = a;
  go_to(&b, "b/game");
  copy_folder(a.root, b.root);
  keep(&b, SCENE_ID, 7);
  rename_in(&b, "b", "off");
  CHECK(open_shows(&a, 7));
  set(&a, "speed", 1); // Taken back.
  fixture_close(&a);
  rename_in(&a, "a", "away");
  rename_in(&b, "off", "c");
  go_to(&b, "c/game");
  os.disks[1] = "/c/game";
  CHECK(open_shows(&b, 1)); // It can't be told from the first disk with another name.
  CHECK(!dirty(&b));
  CHECK(backed_up(&b, "speed = 7"));
  CHECK(said(&b, "project.kept-changes-elsewhere"));
  CHECK(heard_folder("/b/game", "\""));
  fixture_close(&b);
  check_quiet(&b, 1, false);
  fixture_end(&b);
}

// Which has the ID, but not the number.
TEST(a_copy_at_the_path_of_a_list_does_not_make_it_this_folders) {
  fixture f, copy;
  odd_os os;
  two_places(&f, &os, "named-copy-there");
  keep(&f, SCENE_ID, 7);
  copy = f;
  go_to(&copy, "b/game");
  copy_folder(f.root, copy.root);
  os.disks[0] = NULL; // So a folder with a number of its own is there now.
  CHECK(open_shows(&copy, 7));
  CHECK(said(&copy, "project.kept-changes"));
  CHECK(heard_folder("/a/game", "\""));
  CHECK(spfx_project_save(copy.project));
  fixture_close(&copy);
  CHECK_INT(drafts(&f), 2); // It isn't removed.
  fixture_end(&f);
}

// This folder's lists look like another disk's to the second window.
TEST(a_window_that_a_disk_was_mounted_anew_under_leaves_the_lists_alone) {
  fixture f, second;
  odd_os os;
  two_places(&f, &os, "named-mounted-anew");
  keep(&f, SCENE_ID, 7);
  rename_in(&f, "a", "b");
  go_to(&f, "b/game");
  os.number = 1;
  CHECK(open_shows(&f, 7));
  second = f;
  open_keeping(&second);
  set_in(&second, TWO_ID, "speed", 5);
  set(&f, "speed", 9);
  CHECK(spfx_project_save(f.project));
  fixture_close(&f);
  os.computer = 1; // Which gives all disks other numbers.
  second.said[0] = 0;
  fixture_close(&second);
  CHECK_STR(second.said, ""); // They are kept.
  CHECK(!there(&second, ".spfx/backup"));
  CHECK(open_shows(&f, 9));
  CHECK(!dirty(&f));
  CHECK_INT(value_in(&f, TWO_ID, "speed"), 5);
  CHECK(!said(&f, "project.kept-changes"));
  CHECK(!said(&f, "project.kept-changes-closing"));
  fixture_end(&f);
}

// The list that was left when the disk went is this folder's own. But the edits that come with the other
// folder's lists were made on top of it.
TEST(edits_of_another_folder_come_before_those_it_had_dealt_with) {
  fixture f;
  odd_os os;
  two_places(&f, &os, "named-on-top");
  open_keeping(&f);
  set(&f, "speed", 7);
  rename_in(&f, "a", "b");
  fixture_close(&f); // Apart, because the folder isn't in its place.
  go_to(&f, "b/game");
  os.number = 1;
  keep(&f, SCENE_ID, 9);
  rename_in(&f, "b", "a");
  go_to(&f, "a/game");
  os.number = 0;
  CHECK(open_shows(&f, 9));
  CHECK(said(&f, "project.kept-changes"));
  CHECK(backed_up(&f, "speed = 7"));
  CHECK(!backed_up(&f, "speed = 9"));
  fixture_close(&f);
  check_quiet(&f, 9, true);
  fixture_end(&f);
}

// Two computers have each written one, and neither names the other.
TEST(of_a_borrowed_folder_only_the_newest_list_is_put_back) {
  fixture f, other;
  odd_os os, second;
  two_places(&f, &os, "named-newest");
  other = f;
  second = os;
  second.computer = 1;
  other.os = odd_os_table(&second);
  open_keeping(&f);
  open_keeping(&other);
  set(&f, "speed", 7);
  set_in(&other, TWO_ID, "speed", 5);
  fixture_close(&f);
  SDL_Delay(15); // The time of the files tells which is newer.
  fixture_close(&other);
  CHECK_INT(drafts(&f), 2);
  os.number = 1;
  CHECK(open_shows(&f, 1));
  CHECK_INT(value_in(&f, TWO_ID, "speed"), 5);
  CHECK(backed_up(&f, "speed = 7"));
  CHECK(heard_words("There are other unsaved changes"));
  fixture_end(&f);
}

TEST(an_empty_list_that_is_the_newest_of_a_borrowed_folder_counts) {
  fixture f, other;
  odd_os os, second;
  two_places(&f, &os, "named-newest-empty");
  keep(&f, SCENE_ID, 6);
  os.number = 1;
  other = f;
  second = os;
  second.computer = 1;
  other.os = odd_os_table(&second);
  CHECK(open_shows(&f, 6));
  CHECK(open_shows(&other, 6));
  set(&f, "speed", 7);
  set(&other, "speed", 1); // Taken back, and its list only names the first one.
  fixture_close(&f);
  SDL_Delay(15); // The time of the files tells which is newer.
  fixture_close(&other);
  CHECK_INT(drafts(&f), 3);
  os.number = 2;
  CHECK(open_shows(&f, 1));
  CHECK(!dirty(&f));
  CHECK(backed_up(&f, "speed = 7"));
  fixture_end(&f);
}

// ---- Names of lists that aren't looked at ----

static void without_id(const fixture *f) {
  put(f, "project.toml", "spfx = \"project 1\"\nname = \"Test\"\n");
}

// The list of the first folder has neither the number nor the ID that the project has in between.
TEST(what_was_dealt_with_stays_so_after_a_session_with_another_id) {
  for (int way = 0; way < 4; way++) {
    fixture f;
    fixture_new(&f, "named-id-between");
    put(&f, TWO, TWO_HEAD "speed = 1\n");
    keep(&f, SCENE_ID, 7);
    replace_folder(&f);
    CHECK(open_shows(&f, 7));
    int speed = way & 1 ? 9 : 1;
    set(&f, "speed", speed);
    CHECK(spfx_project_save(f.project));
    set_in(&f, TWO_ID, "speed", 5); // So that this list is known by a document under the other ID.
    fixture_close(&f);
    if (way & 2)
      set_project(&f, OTHER_ID);
    else
      without_id(&f);
    open_keeping(&f);
    CHECK_INT(value_in(&f, TWO_ID, "speed"), 5);
    CHECK(spfx_project_save(f.project));
    fixture_close(&f);
    set_project(&f, PROJECT_ID);
    for (int i = 0; i < 2; i++) check_quiet(&f, speed, false);
    fixture_end(&f);
  }
}

// The same on a disk that had another name for a while. Back under the first one the edit is the folder's
// own.
TEST(what_was_dealt_with_elsewhere_is_said_after_a_session_with_another_id) {
  fixture f;
  odd_os os;
  two_places(&f, &os, "named-id-elsewhere");
  keep(&f, SCENE_ID, 7);
  rename_in(&f, "a", "b");
  go_to(&f, "b/game");
  os.number = 1;
  CHECK(open_shows(&f, 7));
  CHECK(spfx_project_revert(f.project, id_of(SCENE_ID), "Go back"));
  set_in(&f, TWO_ID, "speed", 5);
  fixture_close(&f);
  without_id(&f);
  open_keeping(&f);
  CHECK(spfx_project_save(f.project));
  fixture_close(&f);
  set_project(&f, PROJECT_ID);
  check_quiet(&f, 1, false);
  rename_in(&f, "b", "a");
  go_to(&f, "a/game");
  os.number = 0;
  CHECK(open_shows(&f, 7));
  CHECK(heard_words("although they had been dealt with in \""));
  CHECK(heard_folder("/b/game", "\"."));
  fixture_end(&f);
}

// ---- What is said ----

TEST(messages_of_another_folder_say_which_one) {
  for (int late = 0; late < 2; late++) { // Whether they come in only when the window closes.
    fixture home, stick, other;
    fixture_new(&home, "named-messages");
    stick = home;
    go_to(&stick, "stick/game");
    copy_folder(home.root, stick.root);
    open_keeping(&stick);
    other = stick;
    open_keeping(&other);
    set(&other, "speed", 8);
    fixture_close(&other); // Copied to the stick, and only a list says so.
    fixture_close(&stick);
    rename_in(&home, "stick", "off");
    odd_os os = {.no_locks = late};
    home.os = odd_os_table(&os);
    open_keeping(&home);
    os.no_locks = false;
    if (late) fixture_close(&home);
    if (late) open_keeping(&home);
    CHECK(said(&home, "project.kept-changes-closing"));
    CHECK(heard_words(late ? "In \"" : "When this project was last closed in \""));
    CHECK(heard_folder("/stick/game", "\": Your unsaved changes to " ONE));
    fixture_close(&home);
    open_and_close(&home);
    CHECK_STR(home.said, "");
    fixture_end(&home);
  }
}

// The project was moved into a folder below, so the old one is there but holds no project.
TEST(edits_come_along_into_a_folder_below) {
  // The old folder holds nothing, another project, this one, damage, or something that is no file.
  for (int now = 0; now < 5; now++) {
    fixture f, below;
    fixture_new(&f, "named-below");
    keep(&f, SCENE_ID, 7);
    below = f;
    go_to(&below, "game/client");
    copy_folder(f.root, below.root);
    drop(&f, ONE);
    if (now == 0 || now == 4) drop(&f, "project.toml");
    if (now == 4) put(&f, "project.toml/other.txt", "A folder.\n");
    if (now == 1) set_project(&f, OTHER_ID);
    if (now == 3) put(&f, "project.toml", "not = \"ours\"\n");
    CHECK(open_shows(&below, now < 2 ? 7 : 1));
    CHECK_STR(below.said, now < 2 ? " project.kept-changes " : "");
    fixture_close(&below);
    fixture_end(&f);
  }
}
