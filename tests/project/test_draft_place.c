// To which folder kept edits belong: one that is renamed or goes away while the project is open, disks that
// aren't connected, and copies of one project.
#include "project/draft_fixture.h"

// ---- The folder goes while the project is open ----

TEST(edits_outlive_a_folder_that_is_renamed_while_it_is_open) {
  for (int heard = 0; heard < 2; heard++) {
    fixture f;
    fixture_new(&f, "place-renamed");
    open_keeping(&f);
    set(&f, "speed", 7);
    rename_in(&f, "game", "renamed");
    if (heard) { // As the editor does, which watches the folder.
      prj_sync(f.project, (const char *const[]){ONE, "project.toml"}, 2);
      look_again(&f);
      CHECK(!spfx_project_save(f.project));
    }
    fixture_close(&f);
    CHECK_INT(drafts(&f), 1);
    CHECK(!is_in(&f, "game"));
    go_to(&f, "renamed");
    open_keeping(&f);
    CHECK_INT(value_of(&f, "speed"), 7);
    CHECK(dirty(&f));
    CHECK(!said(&f, "project.kept-changes-aside"));
    CHECK(spfx_project_save(f.project));
    CHECK_STR(text_of(&f, ONE), HEAD "speed = 7\n");
    fixture_close(&f);
    CHECK_INT(drafts(&f), 0);
    fixture_end(&f);
  }
}

TEST(edits_outlive_a_disk_that_is_unplugged_while_the_project_is_open) {
  fixture f;
  fixture_new(&f, "place-unplugged");
  char game[sizeof(f.root)];
  snprintf(game, sizeof(game), "%s", f.root);
  go_to(&f, "disk/game");
  copy_folder(game, f.root);
  open_keeping(&f);
  set(&f, "speed", 7);
  rename_in(&f, "disk", "unplugged");
  f.said[0] = 0;
  fixture_close(&f);
  CHECK_STR(f.said, "");
  CHECK_INT(drafts(&f), 1);
  CHECK(!is_in(&f, "disk"));
  rename_in(&f, "unplugged", "disk");
  open_keeping(&f);
  CHECK_STR(f.said, "");
  CHECK_INT(value_of(&f, "speed"), 7);
  CHECK(dirty(&f));
  fixture_end(&f);
}

TEST(a_close_writes_nothing_into_a_folder_that_took_the_place_of_the_opened_one) {
  for (int taken = 0; taken < 2; taken++) {
    fixture f;
    fixture_new(&f, "place-taken");
    put_bytes(f.user, "drafts", "not a folder", 12); // So copies and a mark would be all that is left.
    open_keeping(&f);
    set(&f, "speed", 7);
    rename_in(&f, "game", "renamed");
    char other[sizeof(f.root)];
    snprintf(other, sizeof(other), "%s/renamed", f.base);
    if (taken) copy_folder(other, f.root);
    fixture_close(&f);
    CHECK(said(&f, "project.kept-changes-aside"));
    CHECK(!is_in(&f, taken ? "game/.spfx" : "game"));
    fixture_end(&f);
  }
}

TEST(a_save_makes_no_folder_where_the_project_was) {
  for (int taken = 0; taken < 2; taken++) {
    fixture f;
    fixture_new(&f, "place-save");
    open_keeping(&f);
    new_scene(&f, "scenes/new.scene.toml", 42);
    rename_in(&f, "game", "renamed");
    char other[sizeof(f.root)];
    snprintf(other, sizeof(other), "%s/renamed", f.base);
    if (taken) copy_folder(other, f.root);
    f.said[0] = 0;
    CHECK(!spfx_project_save(f.project));
    CHECK(said(&f, "save.no-folder"));
    CHECK(strstr(f.message, "game\"") != NULL); // As it was opened, so with either separator.
    fixture_close(&f);
    CHECK(!is_in(&f, taken ? "game/scenes/new.scene.toml" : "game"));
    go_to(&f, "renamed");
    open_keeping(&f);
    CHECK(spfx_project_save(f.project));
    CHECK(strstr(text_of(&f, "scenes/new.scene.toml"), "speed = 42") != NULL);
    fixture_end(&f);
  }
}

// ---- A folder that can't be seen, or doesn't look like itself ----

TEST(a_copy_does_not_take_the_edits_of_a_disk_that_is_away) {
  fixture f;
  fixture_new(&f, "place-away");
  char clone[sizeof(f.root)];
  snprintf(clone, sizeof(clone), "%s", f.root);
  go_to(&f, "volumes/disk/game");
  copy_folder(clone, f.root);
  open_keeping(&f);
  set(&f, "speed", 7);
  fixture_close(&f);
  rename_in(&f, "volumes/disk", "unplugged");
  go_to(&f, "game");
  for (int i = 0; i < 2; i++) {
    open_keeping(&f);
    CHECK_INT(value_of(&f, "speed"), 1);
    CHECK(said(&f, "project.kept-changes-elsewhere"));
    CHECK(heard_folder("/volumes/disk/game", "\"")); // Where they were made.
    set(&f, "size", 5 + i);
    fixture_close(&f);
    CHECK_INT(drafts(&f), 2);
    open_keeping(&f);
    CHECK(spfx_doc_undo(spfx_project_store(f.project), (spfx_id){0}) || spfx_project_save(f.project));
    fixture_close(&f);
    CHECK_INT(drafts(&f), 1);
  }
  rename_in(&f, "unplugged", "volumes/disk");
  go_to(&f, "volumes/disk/game");
  open_keeping(&f);
  CHECK_INT(value_of(&f, "speed"), 7);
  CHECK(dirty(&f));
  fixture_end(&f);
}

TEST(a_folder_without_its_project_file_is_still_the_same_folder) {
  static const char *const texts[] = {NULL, "not = \"ours\"\n",
                                      "spfx = \"project 1\"\nid = \"" TWO_ID "\"\nname = \"Test\"\n"};
  for (int i = 0; i < BAS_COUNT(texts); i++) {
    fixture f, clone;
    fixture_new(&f, "place-branch");
    clone = f;
    go_to(&clone, "clone");
    copy_folder(f.root, clone.root);
    open_keeping(&f);
    set(&f, "speed", 7);
    fixture_close(&f);
    char project[1024];
    snprintf(project, sizeof(project), "%s", text_of(&f, "project.toml"));
    if (texts[i])
      put(&f, "project.toml", texts[i]);
    else
      drop(&f, "project.toml");
    open_keeping(&clone);
    CHECK_INT(value_of(&clone, "speed"), 1);
    CHECK_STR(clone.said, "");
    set(&clone, "speed", 3);
    fixture_close(&clone);
    CHECK_INT(drafts(&f), 2);
    put(&f, "project.toml", project);
    open_keeping(&f);
    CHECK_INT(value_of(&f, "speed"), 7);
    CHECK(dirty(&f));
    fixture_end(&f);
  }
}

// ---- Two disks ----

// One project at the top of two disks, where both folders have the same number.
static void two_disks(fixture *a, fixture *b, odd_os *os) {
  fixture_new(a, "place-disks");
  *os = (odd_os){.disks = {"/one", "/two"}};
  a->os = odd_os_table(os);
  *b = *a;
  go_to(a, "one");
  go_to(b, "two");
  char game[sizeof(a->root)];
  snprintf(game, sizeof(game), "%s/game", a->base);
  copy_folder(game, a->root);
  copy_folder(game, b->root);
}

TEST(copies_on_two_disks_do_not_share_their_edits) {
  for (int order = 0; order < 2; order++) {
    fixture a, b;
    odd_os os;
    two_disks(&a, &b, &os);
    open_keeping(&a);
    set(&a, "speed", 7);
    fixture_close(&a);
    open_keeping(&b);
    CHECK_INT(value_of(&b, "speed"), 1);
    CHECK_STR(b.said, "");
    set(&b, "speed", 8);
    fixture_close(&b);
    CHECK_STR(b.said, "");
    CHECK_INT(drafts(&a), 2);
    for (int i = 0; i < 4; i++) { // Each finds its own, whichever comes first.
      fixture *f = (i + order) % 2 ? &a : &b;
      open_keeping(f);
      CHECK_INT(value_of(f, "speed"), f == &a ? 7 : 8);
      CHECK_STR(f->said, "");
      fixture_close(f);
      CHECK_INT(drafts(&a), 2);
    }
    fixture *first = order ? &a : &b, *second = order ? &b : &a;
    open_keeping(first);
    CHECK(spfx_project_save(first->project));
    fixture_close(first);
    CHECK_INT(drafts(&a), 1);
    open_and_close(first); // The other one's list is not its own now either.
    CHECK_STR(first->said, "");
    CHECK_INT(drafts(&a), 1);
    open_keeping(second);
    CHECK_INT(value_of(second, "speed"), order ? 8 : 7);
    fixture_close(second);
    fixture_end(&a);
  }
}

TEST(a_copy_with_the_same_number_leaves_the_edits_of_a_disk_that_is_away) {
  fixture a, b;
  odd_os os;
  two_disks(&a, &b, &os);
  open_keeping(&a);
  set(&a, "speed", 7);
  fixture_close(&a);
  rename_in(&a, "one", "unplugged");
  for (int i = 0; i < 2; i++) {
    open_keeping(&b);
    CHECK_INT(value_of(&b, "speed"), i ? 8 : 1);
    if (!i) CHECK(said(&b, "project.kept-changes-elsewhere"));
    set(&b, "speed", 8);
    fixture_close(&b);
    CHECK_INT(drafts(&a), 2);
  }
  rename_in(&a, "unplugged", "one");
  open_keeping(&a);
  CHECK_INT(value_of(&a, "speed"), 7);
  fixture_end(&a);
}

// Gives the only list the name that older versions gave it, without the hash of the folder's path.
static void name_as_before(const fixture *f) {
  char name[PRJ_USER_NAME], old[PRJ_USER_NAME];
  find_list(f, name);
  snprintf(old, sizeof(old), "%s", name);
  char *hash = strrchr(old, '-');
  CHECK(hash && hash - old > 24);
  if (hash) snprintf(hash, 8, ".draft");
  tls_os os = tls_os_system();
  CHECK_INT(os.rename_file(os.user, f->user, name, old), TLS_OS_OK);
}

TEST(a_list_with_a_name_of_before_belongs_to_the_folder_that_stands_in_it) {
  fixture a, b;
  odd_os os;
  two_disks(&a, &b, &os);
  open_keeping(&a);
  set(&a, "speed", 7);
  fixture_close(&a);
  name_as_before(&a);
  open_keeping(&b);
  CHECK_INT(value_of(&b, "speed"), 1);
  set(&b, "speed", 8);
  fixture_close(&b);
  CHECK_INT(drafts(&a), 2);
  for (int i = 0; i < 2; i++) {
    open_keeping(&a);
    CHECK_INT(value_of(&a, "speed"), 7);
    CHECK_STR(a.said, "");
    fixture_close(&a);
    CHECK_INT(drafts(&a), 2); // Now under its new name.
  }
  fixture_end(&a);
}

TEST(the_name_of_a_list_follows_letter_case_only_where_folders_do) {
  fixture f;
  fixture_new(&f, "place-spelling");
  open_keeping(&f);
  char names[4][PRJ_USER_NAME];
  static const char *const roots[] = {"C:\\Games\\Fox", "c:\\games\\fox", "/games/Fox", "/games/fox"};
  for (int i = 0; i < 4; i++) CHECK(prj_draft_name(f.project, roots[i], false, names[i]));
  CHECK_STR(names[0], names[1]);
  CHECK(strcmp(names[2], names[3]) != 0);
  CHECK(strcmp(names[1], names[3]) != 0);
  fixture_end(&f);
}

TEST(edits_follow_a_folder_that_was_renamed_while_it_was_closed) {
  static const char *const names[] = {"work/other", "elsewhere/game"}; // Itself, or one that it lies in.
  for (int i = 0; i < 2; i++) {
    fixture f;
    fixture_new(&f, "place-moved");
    char game[sizeof(f.root)];
    snprintf(game, sizeof(game), "%s", f.root);
    go_to(&f, "work/game");
    copy_folder(game, f.root);
    open_keeping(&f);
    set(&f, "speed", 7);
    fixture_close(&f);
    rename_in(&f, i ? "work" : "work/game", i ? "elsewhere" : names[0]);
    go_to(&f, names[i]);
    open_keeping(&f);
    CHECK_INT(value_of(&f, "speed"), 7);
    CHECK_STR(f.said, "");
    fixture_close(&f);
    CHECK_INT(drafts(&f), 1);
    fixture_end(&f);
  }
}

// ---- Projects without a written ID ----

#define NAMELESS "spfx = \"project 1\"\nname = \"Test\"\n"

TEST(a_project_without_an_id_is_not_told_of_another_one_that_is_still_there) {
  for (int replaced = 0; replaced < 2; replaced++) {
    fixture f, other;
    fixture_new(&f, "place-nameless");
    put(&f, "project.toml", NAMELESS);
    other = f;
    go_to(&other, "other");
    copy_folder(f.root, other.root);
    open_keeping(&f);
    set(&f, "speed", 7);
    fixture_close(&f);
    if (replaced) { // By a copy, so that only what its project.toml says is left to go by.
      rename_in(&f, "game", "old");
      go_to(&other, "old");
      copy_folder(other.root, f.root);
      go_to(&other, "other");
    }
    open_keeping(&other);
    CHECK_STR(other.said, "");
    CHECK_INT(value_of(&other, "speed"), 1);
    fixture_close(&other);
    open_keeping(&f);
    CHECK_INT(value_of(&f, "speed"), 7);
    fixture_end(&f);
  }
}
