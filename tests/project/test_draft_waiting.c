// Edits that wait for their file: one that can't be read for a moment, and one that comes back while the
// project is open.
#include "project/draft_fixture.h"

static void keep_seven(fixture *f, const char *name) {
  fixture_new(f, name);
  open_keeping(f);
  set(f, "speed", 7);
  fixture_close(f);
}

// ---- A file that can't be read ----

TEST(edits_wait_for_a_file_that_cannot_be_read_right_now) {
  // Never, or only once: then the project has found the file but can't open it.
  for (int reads = 0; reads < 2; reads++) {
    fixture f;
    keep_seven(&f, "waiting-unreadable");
    odd_os os = {.unreadable = ONE, .reads = reads};
    f.os = odd_os_table(&os);
    open_keeping(&f);
    CHECK(said(&f, "project.kept-changes"));
    CHECK(heard_words("can't be read right now"));
    CHECK(!said(&f, "project.kept-changes-aside"));
    fixture_close(&f);
    CHECK(!backed_up(&f, "speed = 7"));
    f.os = tls_os_system();
    open_keeping(&f);
    CHECK_INT(value_of(&f, "speed"), 7);
    CHECK(dirty(&f));
    CHECK_STR(f.said, "");
    fixture_end(&f);
  }
}

TEST(edits_come_back_as_soon_as_their_file_can_be_read) {
  for (int reads = 0; reads < 2; reads++) {
    fixture f;
    keep_seven(&f, "waiting-readable");
    odd_os os = {.unreadable = ONE, .reads = reads};
    f.os = odd_os_table(&os);
    open_keeping(&f);
    spfx_project_update(f.project);
    CHECK(!dirty_in(&f, SCENE_ID));
    os.unreadable = NULL;
    os.clock_ns = 2000000000; // Two seconds later.
    if (!reads) prj_sync(f.project, (const char *const[]){ONE}, 1);
    spfx_project_update(f.project);
    CHECK_INT(value_of(&f, "speed"), 7);
    CHECK(dirty(&f));
    CHECK(!said(&f, "project.kept-changes-aside"));
    CHECK(spfx_project_save(f.project));
    fixture_close(&f);
    CHECK_STR(text_of(&f, ONE), HEAD "speed = 7\n");
    CHECK_INT(drafts(&f), 0);
    fixture_end(&f);
  }
}

TEST(edits_that_were_saved_while_they_waited_are_no_news) {
  fixture f;
  keep_seven(&f, "waiting-saved");
  odd_os os = {.unreadable = ONE};
  f.os = odd_os_table(&os);
  open_keeping(&f);
  put(&f, ONE, HEAD "speed = 7\n");
  os.unreadable = NULL;
  os.clock_ns = 2000000000; // Two seconds later.
  look_again(&f);
  CHECK_INT(value_of(&f, "speed"), 7);
  CHECK(!dirty(&f));
  CHECK(!said(&f, "project.kept-changes-back"));
  CHECK(!said(&f, "project.kept-changes-aside"));
  fixture_close(&f);
  CHECK_INT(drafts(&f), 0);
  fixture_end(&f);
}

// ---- A file that comes back while the project is open ----

// With the edits waiting because another document has the place.
static void open_with_another_there(fixture *f, const char *name) {
  keep_seven(f, name);
  put(f, ONE, TWO_HEAD "speed = 4\n");
  open_keeping(f);
  CHECK_INT(value_of(f, "speed"), 4);
  CHECK(heard_words("come back"));
}

TEST(edits_come_back_with_their_file_while_the_project_is_open) {
  fixture f;
  open_with_another_there(&f, "waiting-back");
  put(&f, ONE, HEAD "speed = 1\n");
  look_again(&f);
  CHECK_INT(value_of(&f, "speed"), 7);
  CHECK(dirty(&f));
  CHECK(heard(&f, SPFX_PROJECT_RELOADED, id_of(SCENE_ID)));
  look_again(&f); // Only once.
  set(&f, "speed", 9);
  CHECK(spfx_project_save(f.project));
  CHECK_STR(text_of(&f, ONE), HEAD "speed = 9\n");
  fixture_close(&f);
  CHECK_INT(drafts(&f), 0);
  open_keeping(&f);
  CHECK_INT(value_of(&f, "speed"), 9);
  CHECK(!dirty(&f));
  CHECK_STR(f.said, "");
  fixture_end(&f);
}

TEST(edits_that_come_back_are_merged_with_what_the_file_says_now) {
  fixture f;
  open_with_another_there(&f, "waiting-merged");
  put(&f, ONE, HEAD "speed = 2\nsize = 5\n");
  look_again(&f);
  CHECK_INT(value_of(&f, "speed"), 7);
  CHECK_INT(value_of(&f, "size"), 5);
  CHECK(heard_words("Another program changed " ONE));
  CHECK(spfx_project_save(f.project));
  CHECK(backed_up(&f, "speed = 2"));
  CHECK_STR(text_of(&f, ONE), HEAD "speed = 7\nsize = 5\n");
  fixture_end(&f);
}

TEST(edits_come_back_only_once_a_step_is_over) {
  fixture f;
  open_with_another_there(&f, "waiting-step");
  put(&f, ONE, HEAD "speed = 1\n");
  spfx_store *store = spfx_project_store(f.project);
  prj_sync(f.project, (const char *const[]){""}, 1);
  spfx_doc_begin(store, "Drag");
  spfx_project_update(f.project);
  CHECK_INT(value_of(&f, "speed"), 1);
  spfx_doc_commit(store);
  spfx_project_update(f.project);
  CHECK_INT(value_of(&f, "speed"), 7);
  fixture_end(&f);
}

TEST(edits_made_before_older_ones_come_back_are_the_newer_ones) {
  fixture f;
  open_with_another_there(&f, "waiting-newer");
  put(&f, ONE, HEAD "speed = 1\nweight = 1\n");
  prj_sync(f.project, (const char *const[]){""}, 1);
  set(&f, "speed", 9); // Before the next update.
  set(&f, "size", 5);
  spfx_project_update(f.project);
  CHECK_INT(value_of(&f, "speed"), 9);
  CHECK_INT(value_of(&f, "size"), 5);
  CHECK_INT(value_of(&f, "weight"), 1);
  CHECK(dirty(&f));
  CHECK(backed_up(&f, "speed = 7"));
  fixture_close(&f);
  open_keeping(&f);
  CHECK_INT(value_of(&f, "speed"), 9);
  fixture_end(&f);
}

TEST(edits_whose_file_comes_back_damaged_are_copied_once) {
  fixture f;
  open_with_another_there(&f, "waiting-damaged");
  put(&f, ONE, "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\nspeed = [\n");
  look_again(&f);
  CHECK(said(&f, "project.kept-changes-aside"));
  CHECK(backed_up(&f, "speed = 7"));
  f.said[0] = 0;
  look_again(&f);
  CHECK(!said(&f, "project.kept-changes-aside"));
  fixture_close(&f);
  CHECK_INT(drafts(&f), 0);
  fixture_end(&f);
}
