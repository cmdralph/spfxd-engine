// Kept edits of a folder that is renamed or goes away while the project is open.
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
    CHECK(strstr(f.message, "/game") != NULL);
    fixture_close(&f);
    CHECK(!is_in(&f, taken ? "game/scenes/new.scene.toml" : "game"));
    go_to(&f, "renamed");
    open_keeping(&f);
    CHECK(spfx_project_save(f.project));
    CHECK(strstr(text_of(&f, "scenes/new.scene.toml"), "speed = 42") != NULL);
    fixture_end(&f);
  }
}
