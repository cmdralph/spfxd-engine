// A save of several files of which one can't be replaced, because another program has it open. A program that
// keeps unsaved edits keeps those in it as such; no version waits beside the file, which could overtake what
// the person does next.
#include "faulty_os.h"
#include "project/draft_fixture.h"

#define NO_ID "spfx = \"scene 1\"\nspeed = 1\n"

// Saves speed = 9 in the first scene, which is refused, and 3 in the second, which isn't.
static void save_refused_after(fixture *f, odd_os *os, const char *name, bool kept) {
  fixture_new(f, name);
  put(f, TWO, TWO_HEAD "speed = 1\n");
  *os = (odd_os){.refused = "/one.scene.toml"};
  f->os = odd_os_table(os);
  if (kept) keep(f, SCENE_ID, 7);
  open_keeping(f);
  set(f, "speed", 9);
  set_in(f, TWO_ID, "speed", 3);
  CHECK(!spfx_project_save(f->project));
  CHECK(said(f, "save.unfinished"));
  CHECK(heard_words("still unsaved"));
  CHECK(dirty(f) && !dirty_in(f, TWO_ID));
  CHECK_STR(text_of(f, TWO), TWO_HEAD "speed = 3\n");
  CHECK(!prj_save_pending(f->project));
  CHECK(!there(f, ONE TLS_TEMP_SUFFIX));
  os->refused = NULL;
}

static void save_refused(fixture *f, odd_os *os, const char *name) {
  save_refused_after(f, os, name, false);
}

TEST(an_edit_taken_back_after_a_refused_save_does_not_return) {
  for (int way = 0; way < 4; way++) {
    fixture f, other;
    odd_os os;
    save_refused(&f, &os, "refused-back");
    if (way == 1)
      CHECK(spfx_project_revert(f.project, id_of(SCENE_ID), "Go back"));
    else
      set(&f, "speed", 1);
    if (way == 2) fixture_close(&f);
    if (way == 3) { // Another window or command, which finishes what was cut off.
      other = f;
      fixture_open(&other);
      fixture_close(&other);
    }
    if (f.project) CHECK(spfx_project_save(f.project));
    CHECK_STR(text_of(&f, ONE), HEAD "speed = 1\n");
    fixture_close(&f);
    open_keeping(&f);
    CHECK_INT(value_of(&f, "speed"), 1);
    CHECK(!dirty(&f));
    fixture_end(&f);
  }
}

TEST(an_edit_stays_after_a_refused_save) {
  for (int closed = 0; closed < 2; closed++) {
    fixture f;
    odd_os os;
    save_refused(&f, &os, "refused-stays");
    if (closed) {
      fixture_close(&f);
      open_keeping(&f);
      CHECK_STR(f.said, "");
    }
    CHECK_INT(value_of(&f, "speed"), 9);
    CHECK(dirty(&f));
    CHECK(spfx_project_save(f.project));
    CHECK_STR(text_of(&f, ONE), HEAD "speed = 9\n");
    fixture_end(&f);
  }
}

TEST(an_edit_outlives_a_crash_after_a_refused_save) {
  for (int kept = 0; kept < 2; kept++) { // Whether there was a list of unsaved edits before.
    fixture f;
    odd_os os;
    save_refused_after(&f, &os, "refused-crash", kept);
    faulty_os faulty = {.inner = tls_os_system(), .fail_at = 1, .stop = true};
    f.project->os = faulty_os_table(&faulty);
    fixture_close(&f);
    open_keeping(&f);
    CHECK_INT(value_of(&f, "speed"), 9);
    CHECK(dirty(&f) && !dirty_in(&f, TWO_ID));
    CHECK_INT(value_in(&f, TWO_ID, "speed"), 3);
    CHECK_STR(f.said, "");
    fixture_end(&f);
  }
}

// What the program does to files stops at the given call of the save. False if there are fewer.
static bool crash_in_a_refused_save(int stop_at, bool kept, bool no_id) {
  fixture f;
  fixture_new(&f, "refused-sweep");
  if (no_id) put(&f, ONE, NO_ID);
  put(&f, TWO, TWO_HEAD "speed = 1\n");
  odd_os os = {.refused = "/one.scene.toml"};
  f.os = odd_os_table(&os);
  if (kept) {
    open_keeping(&f);
    set(&f, "speed", 7);
    fixture_close(&f);
  }
  open_keeping(&f);
  set(&f, "speed", 9);
  set_in(&f, TWO_ID, "speed", 3);
  if (no_id) { // The save then writes the ID, so the file won't say the same as the edit.
    spfx_ref to = {.asset = spfx_project_find(f.project, ONE)};
    CHECK(spfx_doc_set_ref(spfx_project_store(f.project), (spfx_at){.doc = id_of(TWO_ID)}, "next", &to, ONE));
  }
  faulty_os faulty = {.inner = tls_os_system(), .fail_at = stop_at, .stop = true};
  os.inner = faulty_os_table(&faulty); // Below the other one, which refuses the file.
  spfx_project_save(f.project);
  bool stopped = faulty.calls >= stop_at;
  if (!stopped) faulty.fail_at = 1;
  fixture_close(&f);
  faulty.fail_at = 0;
  os.refused = NULL;
  open_keeping(&f);
  bool placed = strstr(text_of(&f, TWO), "speed = 3") != NULL;
  bool in_file = strstr(text_of(&f, ONE), "speed = 9") != NULL;
  int64_t speed = value_of(&f, "speed");
  if (placed && speed != 9) test_fail(__FILE__, __LINE__, "The edit is gone after a crash at %d", stop_at);
  if (speed == 9 && dirty(&f) == in_file)
    test_fail(__FILE__, __LINE__, "After a crash at %d the edit counts wrongly as %s", stop_at,
              in_file ? "unsaved" : "saved");
  if (*f.said) test_fail(__FILE__, __LINE__, "After a crash at %d it says %s", stop_at, draft_heard);
  fixture_end(&f);
  return stopped;
}

TEST(an_edit_outlives_a_crash_at_any_moment_of_a_refused_save) {
  for (int way = 0; way < 4; way++) {
    int stop_at = 1;
    while (stop_at < 100 && crash_in_a_refused_save(stop_at, way & 1, way & 2)) stop_at++;
    CHECK(stop_at > 6 && stop_at < 100);
  }
}

// An older version that waits is copied with a message, but not in the middle of a save.
TEST(a_refused_save_says_only_that) {
  fixture f;
  fixture_new(&f, "refused-quiet");
  put(&f, TWO, TWO_HEAD "speed = 1\n");
  keep(&f, SCENE_ID, 7);
  odd_os os = {.unreadable = ONE};
  f.os = odd_os_table(&os);
  open_keeping(&f);
  CHECK(heard_words("can't be read right now"));
  os.unreadable = NULL;
  prj_sync(f.project, (const char *const[]){ONE}, 1);
  set(&f, "speed", 9); // The 7 waited for the file, and this is newer.
  set_in(&f, TWO_ID, "speed", 3);
  os.refused = "/one.scene.toml";
  f.said[0] = 0;
  CHECK(!spfx_project_save(f.project));
  CHECK_STR(f.said, " save.unfinished ");
  CHECK(!there(&f, ".spfx/backup"));
  os.refused = NULL;
  fixture_close(&f);
  CHECK(backed_up(&f, "speed = 7"));
  CHECK(open_shows(&f, 9));
  CHECK(dirty(&f));
  fixture_end(&f);
}

// Nobody would have the edits otherwise.
TEST(a_program_that_keeps_nothing_leaves_a_refused_version_beside_its_file) {
  fixture f;
  fixture_new(&f, "refused-tool");
  put(&f, TWO, TWO_HEAD "speed = 1\n");
  odd_os os = {.refused = "/one.scene.toml"};
  f.os = odd_os_table(&os);
  fixture_open(&f);
  set(&f, "speed", 9);
  set_in(&f, TWO_ID, "speed", 3);
  CHECK(!spfx_project_save(f.project));
  CHECK(prj_save_pending(f.project));
  CHECK_STR(text_of(&f, ONE TLS_TEMP_SUFFIX), HEAD "speed = 9\n");
  fixture_close(&f);
  os.refused = NULL;
  fixture_open(&f);
  CHECK_STR(text_of(&f, ONE), HEAD "speed = 9\n");
  CHECK(!prj_save_pending(f.project));
  fixture_end(&f);
}

// The settings of a picture get their ID written into them, which isn't an unsaved edit. That version waits.
TEST(only_refused_edits_are_given_up) {
  fixture f;
  fixture_new(&f, "refused-both");
  put(&f, "art/hero.png", "a picture");
  odd_os os = {.refused = "/one.scene.toml"};
  f.os = odd_os_table(&os);
  open_keeping(&f);
  spfx_store *store = spfx_project_store(f.project);
  spfx_id hero = spfx_project_find(f.project, "art/hero.png");
  spfx_ref to = {.asset = hero};
  CHECK(spfx_doc_set_ref(store, (spfx_at){.doc = spfx_project_find(f.project, ONE)}, "texture", &to,
                         "art/hero.png"));
  os.refused = ".toml"; // Now neither can be replaced.
  CHECK(!spfx_project_save(f.project));
  CHECK(!there(&f, ONE TLS_TEMP_SUFFIX));
  CHECK(there(&f, "art/hero.png.meta.toml" TLS_TEMP_SUFFIX));
  CHECK(prj_save_pending(f.project));
  os.refused = NULL;
  f.said[0] = 0;
  CHECK(spfx_project_save(f.project));
  CHECK_STR(f.said, "");
  CHECK(there(&f, "art/hero.png.meta.toml"));
  CHECK(!there(&f, "art/hero.png.meta.toml" TLS_TEMP_SUFFIX));
  CHECK(!prj_save_pending(f.project));
  fixture_end(&f);
}
