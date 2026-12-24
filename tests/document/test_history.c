#include "fixture.h"

#define SCENE                                                                                                \
  "spfx = \"scene 1\"\n"                                                                                     \
  "id = \"2f5kznwj47ta\"\n"                                                                                  \
  "\n"                                                                                                       \
  "[entity.25b9ee0zbgj0] # Player\n"                                                                         \
  "name = \"Player\"\n"                                                                                      \
  "# Where the level starts.\n"                                                                              \
  "transform.position = [ 1.0, 2.0, 3.0 ] # by hand\n"                                                       \
  "light.range = 6.0\n"                                                                                      \
  "\n"                                                                                                       \
  "[entity.1hy43kwjrp1x] # Lights\n"                                                                         \
  "name = \"Lights\"\n"
#define OTHER                                                                                                \
  "spfx = \"scene 1\"\n"                                                                                     \
  "id = \"59s346q3d25v\"\n"                                                                                  \
  "\n"                                                                                                       \
  "[entity.64f5v37e3s3e] # Door\n"                                                                           \
  "name = \"Door\"\n"                                                                                        \
  "light.range = 2.0\n"
#define PLAYER "25b9ee0zbgj0"
#define LIGHTS "1hy43kwjrp1x"
#define DOOR   "64f5v37e3s3e"

static char *write_text(fixture *f, spfx_id doc) {
  return spfx_store_write(f->store, doc, NULL);
}
static void save(fixture *f, spfx_id doc) {
  size_t size = 0;
  char *text = spfx_store_write(f->store, doc, &size);
  spfx_store_saved(f->store, doc, text, size);
  spfx_store_free(f->store, text);
}

TEST(history_a_drag_is_one_step) {
  fixture f;
  fixture_start(&f);
  spfx_id doc = fixture_load(&f, "a.scene.toml", SCENE);
  spfx_at player = AT(doc, PLAYER);
  CHECK(spfx_doc_begin(f.store, "Move Player"));
  for (int i = 0; i < 1000; i++) {
    float to[3] = {(float)i, 2, 3};
    CHECK(spfx_doc_set_floats(f.store, player, "transform.position", to, 3));
  }
  CHECK(spfx_doc_commit(f.store));
  char *edited = write_text(&f, doc);
  CHECK(strstr(edited, "transform.position = [999.0, 2.0, 3.0] # by hand\n") != NULL);
  CHECK_STR(spfx_doc_undo_label(f.store, doc), "Move Player");
  CHECK(spfx_doc_undo(f.store, doc));
  CHECK_TEXT(&f, doc, SCENE);
  CHECK(!spfx_store_dirty(f.store, doc));
  CHECK(!spfx_doc_undo_label(f.store, doc));
  CHECK_STR(spfx_doc_redo_label(f.store, doc), "Move Player");
  CHECK(spfx_doc_redo(f.store, doc));
  CHECK_TEXT(&f, doc, edited);
  spfx_store_free(f.store, edited);
  fixture_stop(&f);
}

TEST(history_a_drag_through_the_default_keeps_the_line) {
  fixture f;
  fixture_start(&f);
  spfx_id doc = fixture_load(&f, "a.scene.toml", SCENE);
  spfx_at player = AT(doc, PLAYER);
  spfx_doc_begin(f.store, "Drag");
  for (int i = 0; i < 100; i++) {
    CHECK(spfx_doc_set(f.store, player, "transform.position", "[0.0, 0.0, 0.0]"));
    CHECK(!spfx_doc_get(f.store, player, "transform.position"));
    CHECK(spfx_doc_has_component(f.store, player, "transform"));
    CHECK(spfx_doc_set(f.store, player, "transform.position", "[4.0, 0.0, 0.0]"));
  }
  CHECK(spfx_doc_commit(f.store));
  char *text = write_text(&f, doc);
  CHECK(strstr(text, "# Where the level starts.\ntransform.position = [4.0, 0.0, 0.0] # by hand\n") != NULL);
  CHECK(!strstr(text, "transform = {}"));
  spfx_store_free(f.store, text);
  CHECK(spfx_doc_undo(f.store, doc));
  CHECK_TEXT(&f, doc, SCENE);
  fixture_stop(&f);
}

TEST(history_cancel_restores_everything) {
  fixture f;
  fixture_start(&f);
  spfx_id doc = fixture_load(&f, "a.scene.toml", SCENE);
  spfx_doc_begin(f.store, "Outer");
  spfx_doc_begin(f.store, "Inner");
  CHECK(spfx_doc_set(f.store, AT(doc, PLAYER), "name", "\"Hero\""));
  spfx_at made = spfx_doc_add(f.store, AT(doc, LIGHTS), "entity", (spfx_id){0});
  CHECK(made.object.value != 0);
  CHECK(spfx_doc_move(f.store, AT(doc, PLAYER), made.object, (spfx_id){0}));
  CHECK(spfx_doc_commit(f.store));
  CHECK(!spfx_doc_undo(f.store, doc)); // Not while a step is open.
  CHECK(fixture_reported(&f, "document.step-open"));
  spfx_doc_cancel(f.store);
  CHECK_TEXT(&f, doc, SCENE);
  CHECK(!spfx_doc_commit(f.store));
  CHECK(!spfx_doc_undo_label(f.store, (spfx_id){0}));
  fixture_stop(&f);
}

TEST(history_an_inner_cancel_reverts_the_outer_step) {
  fixture f;
  fixture_start(&f);
  spfx_id doc = fixture_load(&f, "a.scene.toml", SCENE);
  spfx_doc_begin(f.store, "Outer");
  CHECK(spfx_doc_set(f.store, AT(doc, PLAYER), "light.range", "7.0"));
  spfx_doc_begin(f.store, "Inner");
  spfx_doc_cancel(f.store);
  CHECK_TEXT(&f, doc, SCENE);
  CHECK(!spfx_doc_commit(f.store));
  CHECK(spfx_doc_set(f.store, AT(doc, PLAYER), "light.range", "7.0")); // The next step is a fresh one.
  CHECK(spfx_doc_undo(f.store, doc));
  CHECK_TEXT(&f, doc, SCENE);
  fixture_stop(&f);
}

TEST(history_a_failed_edit_rolls_the_step_back) {
  fixture f;
  fixture_start(&f);
  spfx_id doc = fixture_load(&f, "a.scene.toml", SCENE);
  spfx_doc_begin(f.store, "Bad");
  CHECK(spfx_doc_set(f.store, AT(doc, PLAYER), "light.range", "7.0"));
  CHECK(!spfx_doc_set(f.store, AT(doc, PLAYER), "light.range", "\"far\""));
  CHECK(!spfx_doc_commit(f.store));
  CHECK_TEXT(&f, doc, SCENE);
  CHECK(!spfx_doc_undo_label(f.store, doc));
  fixture_stop(&f);
}

TEST(history_no_net_change_records_nothing) {
  fixture f;
  fixture_start(&f);
  spfx_id doc = fixture_load(&f, "a.scene.toml", SCENE);
  spfx_doc_begin(f.store, "Nothing");
  CHECK(spfx_doc_set(f.store, AT(doc, PLAYER), "light.range", "7.0"));
  CHECK(spfx_doc_set(f.store, AT(doc, PLAYER), "light.range", "6.0"));
  spfx_at made = spfx_doc_add(f.store, (spfx_at){doc, {0}}, "entity", (spfx_id){0});
  CHECK(spfx_doc_set(f.store, made, "name", "\"Gone\""));
  CHECK(spfx_doc_remove(f.store, made));
  CHECK(spfx_doc_commit(f.store));
  CHECK_TEXT(&f, doc, SCENE);
  CHECK(!spfx_doc_undo_label(f.store, doc));
  CHECK(spfx_doc_set(f.store, AT(doc, PLAYER), "light.range", "6.0"));
  CHECK(!spfx_doc_undo_label(f.store, doc));
  fixture_stop(&f);
}

static void nudge(fixture *f, spfx_at at, const char *key, const char *value) {
  spfx_doc_begin(f->store, "Nudge");
  spfx_doc_merge_key(f->store, key);
  CHECK(spfx_doc_set(f->store, at, "light.range", value));
  CHECK(spfx_doc_commit(f->store));
}

TEST(history_merge_keys_join_steps_close_in_time) {
  fixture f;
  fixture_start(&f);
  spfx_id doc = fixture_load(&f, "a.scene.toml", SCENE);
  spfx_at player = AT(doc, PLAYER);
  nudge(&f, player, "range", "7.0");
  f.now += 499;
  nudge(&f, player, "range", "8.0");
  f.now += 499; // Counted from the last nudge, not the first.
  nudge(&f, player, "range", "9.0");
  f.now += 500;
  nudge(&f, player, "range", "10.0");
  nudge(&f, player, "other", "11.0");
  CHECK(spfx_doc_undo(f.store, doc));
  CHECK_STR(spfx_doc_get(f.store, player, "light.range"), "10.0");
  nudge(&f, player, "range", "10.5"); // Nothing joins a step across an undo.
  CHECK(spfx_doc_undo(f.store, doc));
  CHECK_STR(spfx_doc_get(f.store, player, "light.range"), "10.0");
  CHECK(spfx_doc_undo(f.store, doc));
  CHECK_STR(spfx_doc_get(f.store, player, "light.range"), "9.0");
  CHECK(spfx_doc_undo(f.store, doc));
  CHECK_TEXT(&f, doc, SCENE);
  CHECK(!spfx_doc_undo(f.store, doc));
  fixture_stop(&f);
}

TEST(history_nudging_back_to_the_start_leaves_no_step) {
  fixture f;
  fixture_start(&f);
  spfx_id doc = fixture_load(&f, "a.scene.toml", SCENE);
  nudge(&f, AT(doc, PLAYER), "range", "7.0");
  nudge(&f, AT(doc, PLAYER), "range", "6.0");
  CHECK_TEXT(&f, doc, SCENE);
  CHECK(!spfx_doc_undo_label(f.store, doc));
  fixture_stop(&f);
}

TEST(history_without_a_clock_nothing_joins) {
  fixture f = {0};
  f.store = spfx_store_create(
      &(spfx_store_desc){.diag = {fixture_diag, &f}, .random = fixture_random, .random_user = &f});
  spfx_id doc = fixture_load(&f, "a.scene.toml", SCENE);
  nudge(&f, AT(doc, PLAYER), "range", "7.0");
  nudge(&f, AT(doc, PLAYER), "range", "8.0");
  CHECK(spfx_doc_undo(f.store, doc));
  CHECK_STR(spfx_doc_get(f.store, AT(doc, PLAYER), "light.range"), "7.0");
  fixture_stop(&f);
}

TEST(history_a_step_covers_every_document_it_touched) {
  fixture f;
  fixture_start(&f);
  spfx_id a = fixture_load(&f, "a.scene.toml", SCENE), b = fixture_load(&f, "b.scene.toml", OTHER);
  spfx_doc_begin(f.store, "Both");
  CHECK(spfx_doc_set(f.store, AT(a, PLAYER), "light.range", "7.0"));
  CHECK(spfx_doc_set(f.store, AT(b, DOOR), "light.range", "7.0"));
  CHECK(spfx_doc_commit(f.store));
  spfx_doc_begin(f.store, "Only a");
  CHECK(spfx_doc_set(f.store, AT(a, PLAYER), "name", "\"Hero\""));
  CHECK(spfx_doc_commit(f.store));
  CHECK_STR(spfx_doc_undo_label(f.store, b), "Both");
  CHECK_STR(spfx_doc_undo_label(f.store, (spfx_id){0}), "Only a");
  CHECK(spfx_doc_undo(f.store, b)); // The later step changed something else, so it stays.
  CHECK_TEXT(&f, b, OTHER);
  CHECK_STR(spfx_doc_get(f.store, AT(a, PLAYER), "light.range"), "6.0");
  CHECK_STR(spfx_doc_get(f.store, AT(a, PLAYER), "name"), "\"Hero\"");
  CHECK(spfx_doc_redo(f.store, a));
  CHECK_STR(spfx_doc_get(f.store, AT(b, DOOR), "light.range"), "7.0");
  CHECK(spfx_doc_undo(f.store, a));
  CHECK(spfx_doc_undo(f.store, a));
  CHECK_TEXT(&f, a, SCENE);
  CHECK_TEXT(&f, b, OTHER);
  fixture_stop(&f);
}

TEST(history_a_stale_step_is_dropped_whole) {
  fixture f;
  fixture_start(&f);
  spfx_id a = fixture_load(&f, "a.scene.toml", SCENE), b = fixture_load(&f, "b.scene.toml", OTHER);
  CHECK(spfx_doc_set(f.store, AT(a, PLAYER), "transform.scale", "[2.0, 2.0, 2.0]"));
  spfx_doc_begin(f.store, "Both");
  CHECK(spfx_doc_set(f.store, AT(b, DOOR), "light.range", "7.0"));
  CHECK(spfx_doc_set(f.store, AT(a, PLAYER), "light.range", "7.0"));
  CHECK(spfx_doc_commit(f.store));
  char *before = write_text(&f, a);
  save(&f, b);
  const char *disk = "spfx = \"scene 1\"\nid = \"59s346q3d25v\"\n\n[entity.64f5v37e3s3e] # Door\n"
                     "name = \"Door\"\nlight.range = 3.0\n";
  CHECK_INT(spfx_store_reload(f.store, b, disk, strlen(disk)), 0);
  fixture_clear(&f);
  CHECK(!spfx_doc_undo(f.store, a)); // Reverting only one of the two would leave them disagreeing.
  CHECK(fixture_reported(&f, "document.undo-stale"));
  CHECK(strstr(f.message, "Both") != NULL);
  CHECK(strstr(f.message, "Door") != NULL);
  CHECK_TEXT(&f, a, before);
  CHECK_TEXT(&f, b, disk);
  CHECK(!spfx_doc_redo_label(f.store, (spfx_id){0}));
  CHECK(spfx_doc_undo(f.store, a)); // The step before it still works.
  CHECK(!spfx_doc_get(f.store, AT(a, PLAYER), "transform.scale"));
  CHECK_STR(spfx_doc_get(f.store, AT(a, PLAYER), "light.range"), "7.0");
  spfx_store_free(f.store, before);
  fixture_stop(&f);
}

TEST(history_a_closed_document_makes_its_steps_stale) {
  fixture f;
  fixture_start(&f);
  spfx_id a = fixture_load(&f, "a.scene.toml", SCENE), b = fixture_load(&f, "b.scene.toml", OTHER);
  CHECK(spfx_doc_set(f.store, AT(a, PLAYER), "name", "\"Hero\""));
  spfx_doc_begin(f.store, "Both");
  CHECK(spfx_doc_set(f.store, AT(a, PLAYER), "light.range", "7.0"));
  CHECK(spfx_doc_set(f.store, AT(b, DOOR), "light.range", "7.0"));
  CHECK(spfx_doc_commit(f.store));
  save(&f, b);
  CHECK(spfx_store_removed(f.store, b));
  CHECK_INT(spfx_store_state(f.store, b), SPFX_DOC_NONE);
  CHECK(!spfx_doc_undo(f.store, a));
  CHECK(fixture_reported(&f, "document.undo-stale"));
  CHECK_STR(spfx_doc_get(f.store, AT(a, PLAYER), "light.range"), "7.0");
  CHECK(spfx_doc_undo(f.store, a));
  CHECK_STR(spfx_doc_get(f.store, AT(a, PLAYER), "name"), "\"Player\"");
  fixture_stop(&f);
}

TEST(history_a_new_step_discards_redo_only_where_they_meet) {
  fixture f;
  fixture_start(&f);
  spfx_id a = fixture_load(&f, "a.scene.toml", SCENE), b = fixture_load(&f, "b.scene.toml", OTHER);
  CHECK(spfx_doc_set(f.store, AT(a, PLAYER), "light.range", "7.0"));
  CHECK(spfx_doc_set(f.store, AT(b, DOOR), "light.range", "7.0"));
  CHECK(spfx_doc_undo(f.store, a));
  CHECK(spfx_doc_undo(f.store, b));
  CHECK(spfx_doc_set(f.store, AT(a, PLAYER), "light.range", "8.0"));
  CHECK(!spfx_doc_redo(f.store, a));
  CHECK(spfx_doc_redo(f.store, b));
  CHECK_STR(spfx_doc_get(f.store, AT(b, DOOR), "light.range"), "7.0");
  CHECK_STR(spfx_doc_get(f.store, AT(a, PLAYER), "light.range"), "8.0");
  fixture_stop(&f);
}

static int undo_all(fixture *f) {
  int steps = 0;
  while (spfx_doc_undo(f->store, (spfx_id){0})) steps++;
  return steps;
}

enum { LONG = 500 * 1000 };

static char *long_value(void) {
  char *value = malloc(LONG + 3);
  memset(value, 'a', LONG + 2);
  value[0] = value[LONG + 1] = '"', value[LONG + 2] = 0;
  return value;
}

TEST(history_keeps_only_the_changed_middle_of_long_values) {
  fixture f;
  fixture_start(&f);
  spfx_id doc = fixture_load(&f, "a.scene.toml", SCENE);
  spfx_at player = AT(doc, PLAYER);
  char *value = long_value();
  CHECK(spfx_doc_set(f.store, player, "note", value));
  // One letter at a time: 20 MB if every step kept the whole text twice.
  for (int i = 0; i < 20; i++) {
    value[1 + i * 997 % LONG] = 'b';
    CHECK(spfx_doc_set(f.store, player, "note", value));
  }
  char *last = write_text(&f, doc);
  CHECK_INT(undo_all(&f), 21);
  CHECK_TEXT(&f, doc, SCENE);
  int redone = 0;
  while (spfx_doc_redo(f.store, doc)) redone++;
  CHECK_INT(redone, 21);
  CHECK_TEXT(&f, doc, last);
  spfx_store_free(f.store, last);
  CHECK_INT(f.reports, 0);
  free(value);
  fixture_stop(&f);
}

// Values with nothing in common can't be shortened, so the oldest steps go.
TEST(history_is_capped) {
  fixture f;
  fixture_start(&f);
  spfx_id doc = fixture_load(&f, "a.scene.toml", SCENE);
  spfx_at player = AT(doc, PLAYER);
  char *value = long_value();
  for (int i = 0; i < 75; i++) {
    memset(value + 1, i % 2 ? 'x' : 'y', LONG);
    CHECK(spfx_doc_set(f.store, player, "note", value));
  }
  int kept = undo_all(&f);
  CHECK(kept >= 50 && kept <= 67); // 64 MiB of steps that hold 1 MB each.
  CHECK_INT(f.reports, 0);
  free(value);
  fixture_stop(&f);
}
