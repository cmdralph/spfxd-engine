// What becomes of kept edits when something is in the way: a file or the whole project folder is gone, a
// folder can't be written, or another window was faster.
#include "faulty_os.h"
#include "project/draft_fixture.h"

#define TWO      "scenes/two.scene.toml"
#define TWO_ID   "1fv4dk79q9g8"
#define TWO_HEAD "spfx = \"scene 1\"\nid = \"" TWO_ID "\"\n"

static int64_t value_in(fixture *f, const char *id, const char *key) {
  int64_t value = -1;
  spfx_doc_get_int(spfx_project_store(f->project), (spfx_at){.doc = id_of(id)}, key, &value);
  return value;
}

static void set_in(fixture *f, const char *id, const char *key, int value) {
  CHECK(prj_load(f->project, id_of(id)));
  CHECK(spfx_doc_set_int(spfx_project_store(f->project), (spfx_at){.doc = id_of(id)}, key, value));
}

static bool dirty_in(fixture *f, const char *id) {
  return spfx_store_dirty(spfx_project_store(f->project), id_of(id));
}

static void open_and_close(fixture *f) {
  open_keeping(f);
  fixture_close(f);
}

// ---- A file that is away for a while ----

TEST(edits_wait_for_a_file_that_is_away) {
  fixture f;
  fixture_new(&f, "kept-away");
  open_keeping(&f);
  set(&f, "speed", 7);
  fixture_close(&f);
  drop(&f, ONE);
  for (int i = 0; i < 3; i++) {
    open_keeping(&f);
    CHECK_INT(value_in(&f, SCENE_ID, "speed"), 7);
    fixture_close(&f);
  }
  put(&f, ONE, HEAD "speed = 1\n");
  open_keeping(&f);
  CHECK(!said(&f, "project.kept-changes-aside"));
  CHECK_INT(value_of(&f, "speed"), 7);
  CHECK(dirty(&f));
  fixture_close(&f);
  drop(&f, ONE);
  open_and_close(&f);
  put(&f, ONE, HEAD "speed = 1\nsize = 5\n"); // It came back with something new.
  open_keeping(&f);
  CHECK_INT(value_of(&f, "speed"), 7);
  CHECK_INT(value_of(&f, "size"), 5);
  CHECK(spfx_project_save(f.project));
  CHECK_STR(text_of(&f, ONE), HEAD "speed = 7\nsize = 5\n");
  fixture_end(&f);
}

TEST(edits_wait_while_another_file_is_in_the_place) {
  fixture f;
  fixture_new(&f, "kept-taken");
  open_keeping(&f);
  set(&f, "speed", 7);
  fixture_close(&f);
  put(&f, ONE, TWO_HEAD "speed = 4\n");
  open_keeping(&f);
  CHECK(heard_words(ONE));
  CHECK_INT(value_of(&f, "speed"), 4);
  fixture_close(&f);
  open_keeping(&f);
  CHECK(!said(&f, "project.kept-changes")); // Once is enough.
  fixture_close(&f);
  put(&f, ONE, HEAD "speed = 1\n");
  open_keeping(&f);
  CHECK_INT(value_of(&f, "speed"), 7);
  CHECK(dirty(&f));
  fixture_end(&f);
}

static int64_t note_speed(fixture *f) {
  int64_t speed = -1;
  spfx_id note = spfx_project_find(f->project, "art/note.txt");
  spfx_doc_get_int(spfx_project_store(f->project), (spfx_at){.doc = note}, "speed", &speed);
  return speed;
}

static void set_note(fixture *f, const char *key, int value) {
  spfx_id note = spfx_project_find(f->project, "art/note.txt");
  CHECK(prj_load(f->project, note));
  CHECK(spfx_doc_set_int(spfx_project_store(f->project), (spfx_at){.doc = note}, key, value));
}

TEST(edited_settings_wait_for_the_file_they_belong_to) {
  fixture f;
  fixture_new(&f, "kept-settings-away");
  put(&f, "art/note.txt", "Drawn by hand.\n");
  open_keeping(&f);
  set_note(&f, "speed", 3);
  CHECK(spfx_project_save(f.project));
  set_note(&f, "speed", 4);
  fixture_close(&f);
  char settings[1024];
  snprintf(settings, sizeof(settings), "%s", text_of(&f, "art/note.txt.meta.toml"));
  drop(&f, "art/note.txt");
  drop(&f, "art/note.txt.meta.toml");
  open_keeping(&f);
  CHECK(said(&f, "project.kept-changes"));
  CHECK(!said(&f, "project.kept-changes-aside"));
  CHECK(spfx_project_save(f.project)); // Saving the rest doesn't forget them.
  fixture_close(&f);
  open_and_close(&f);
  CHECK(!said(&f, "project.kept-changes"));
  put(&f, "art/note.txt", "Drawn by hand.\n");
  put(&f, "art/note.txt.meta.toml", settings);
  open_keeping(&f);
  CHECK_INT(note_speed(&f), 4);
  CHECK(spfx_project_save(f.project));
  CHECK(strstr(text_of(&f, "art/note.txt.meta.toml"), "speed = 4") != NULL);
  fixture_end(&f);
}

TEST(edited_settings_outlive_their_own_file) {
  fixture f;
  fixture_new(&f, "kept-settings-gone");
  put(&f, "art/note.txt", "Drawn by hand.\n");
  open_keeping(&f);
  set_note(&f, "weight", 2);
  CHECK(spfx_project_save(f.project));
  set_note(&f, "speed", 4);
  fixture_close(&f);
  drop(&f, "art/note.txt.meta.toml");
  open_and_close(&f);
  open_keeping(&f);
  CHECK(said(&f, "project.kept-changes"));
  CHECK_INT(note_speed(&f), 4);
  CHECK(spfx_project_save(f.project));
  CHECK(strstr(text_of(&f, "art/note.txt.meta.toml"), "weight = 2") != NULL);
  CHECK(strstr(text_of(&f, "art/note.txt.meta.toml"), "speed = 4") != NULL);
  fixture_end(&f);
}

TEST(edits_of_an_empty_script_come_back) {
  fixture f;
  fixture_new(&f, "kept-script");
  put(&f, "scripts/a.luau", "");
  open_keeping(&f);
  spfx_id script = spfx_project_find(f.project, "scripts/a.luau");
  CHECK(prj_load(f.project, script));
  spfx_store *store = spfx_project_store(f.project);
  CHECK(spfx_doc_set_string(store, (spfx_at){.doc = script}, "text", "return 1\n"));
  fixture_close(&f);
  open_keeping(&f);
  CHECK(!said(&f, "project.kept-changes-aside"));
  CHECK(spfx_store_dirty(spfx_project_store(f.project), script));
  CHECK(spfx_project_save(f.project));
  CHECK_STR(text_of(&f, "scripts/a.luau"), "return 1\n");
  fixture_end(&f);
}

// ---- What is said while closing ----

TEST(what_happened_at_the_close_is_said_at_the_next_open) {
  fixture f, other;
  fixture_new(&f, "kept-said");
  open_keeping(&f);
  other = f;
  open_keeping(&other);
  set(&other, "speed", 7);
  set(&f, "size", 5);
  fixture_close(&other);
  fixture_close(&f);
  open_keeping(&f);
  CHECK(heard_words("another window"));
  CHECK(heard_words(ONE));
  CHECK(heard_words(".spfx/backup/scenes/")); // Exactly where it is.
  CHECK(backed_up(&f, "speed = 7"));
  CHECK_INT(value_of(&f, "size"), 5);
  fixture_close(&f);
  open_keeping(&f);
  CHECK_STR(f.said, ""); // Only once.
  fixture_end(&f);
}

TEST(a_user_folder_that_cannot_be_written_is_said_at_the_next_open) {
  fixture f;
  fixture_new(&f, "kept-unwritable");
  put_bytes(f.user, "drafts", "not a folder", 12);
  open_keeping(&f);
  f.said[0] = 0;
  fixture_close(&f);
  CHECK_STR(f.said, ""); // Nothing to keep, nothing to say.
  open_keeping(&f);
  CHECK(!said(&f, "project.kept-changes-closing"));
  set(&f, "speed", 7);
  fixture_close(&f);
  CHECK(backed_up(&f, "speed = 7"));
  open_keeping(&f);
  CHECK(said(&f, "project.kept-changes-closing"));
  CHECK(heard_words(".spfx/backup"));
  fixture_close(&f);
  open_keeping(&f);
  CHECK(!said(&f, "project.kept-changes-closing"));
  fixture_end(&f);
}

// ---- One item that can go nowhere ----

TEST(an_edit_that_can_go_nowhere_does_not_hold_up_the_others) {
  fixture f;
  fixture_new(&f, "kept-blocked");
  put(&f, TWO, TWO_HEAD "speed = 1\n");
  open_keeping(&f);
  set(&f, "speed", 7);
  set_in(&f, TWO_ID, "speed", 8);
  fixture_close(&f);
  put(&f, ONE, "spfx = \"scene 1\"\nid = [broken\n");
  put_bytes(f.root, ".spfx/backup", "not a folder", 12);
  open_keeping(&f);
  CHECK(said(&f, "project.kept-changes-aside"));
  CHECK_INT(value_in(&f, TWO_ID, "speed"), 8);
  set_in(&f, TWO_ID, "speed", 9);
  fixture_close(&f);
  open_keeping(&f);
  CHECK_INT(value_in(&f, TWO_ID, "speed"), 9);
  CHECK(spfx_project_save(f.project)); // Now only the other one is left to keep.
  fixture_close(&f);
  put(&f, ONE, HEAD "speed = 1\n");
  drop(&f, ".spfx/backup");
  open_keeping(&f);
  CHECK_INT(value_of(&f, "speed"), 7);
  CHECK(dirty(&f));
  CHECK(!dirty_in(&f, TWO_ID));
  fixture_end(&f);
}

// ---- A project folder with another number ----

TEST(edits_follow_a_project_that_was_copied_and_removed) {
  fixture f;
  fixture_new(&f, "kept-moved");
  open_keeping(&f);
  set(&f, "speed", 7);
  fixture_close(&f);
  char to[sizeof(f.root)];
  snprintf(to, sizeof(to), "%s/elsewhere", f.base);
  copy_folder(f.root, to);
  remove_folder(&f, "game");
  snprintf(f.root, sizeof(f.root), "%s", to);
  open_keeping(&f);
  CHECK(heard_words("/game"));
  CHECK_INT(value_of(&f, "speed"), 7);
  CHECK(dirty(&f));
  fixture_close(&f);
  CHECK_INT(drafts(&f), 1); // Under the new folder's name only.
  open_keeping(&f);
  CHECK_STR(f.said, "");
  CHECK_INT(value_of(&f, "speed"), 7);
  fixture_end(&f);
}

TEST(a_copy_leaves_the_edits_of_the_original_alone) {
  fixture f, copy;
  fixture_new(&f, "kept-copy");
  open_keeping(&f);
  set(&f, "speed", 7);
  fixture_close(&f);
  copy = f;
  snprintf(copy.root, sizeof(copy.root), "%s/elsewhere", f.base);
  copy_folder(f.root, copy.root);
  open_keeping(&copy);
  CHECK_STR(copy.said, "");
  CHECK_INT(value_of(&copy, "speed"), 1);
  set(&copy, "speed", 3);
  fixture_close(&copy);
  open_keeping(&f);
  CHECK_INT(value_of(&f, "speed"), 7);
  fixture_end(&f);
}

static void go_to(fixture *f, const char *name) {
  snprintf(f->root, sizeof(f->root), "%s/%s", f->base, name);
}

TEST(of_several_lists_the_newest_is_taken_and_the_others_are_named) {
  fixture f;
  fixture_new(&f, "kept-several");
  const char *const names[] = {"first", "second", "third"};
  for (int i = 0; i < 3; i++) {
    char to[sizeof(f.root)];
    snprintf(to, sizeof(to), "%s/%s", f.base, names[i]);
    copy_folder(f.root, to);
  }
  char original[sizeof(f.root)];
  snprintf(original, sizeof(original), "%s", f.root);
  for (int i = 0; i < 3; i++) {
    go_to(&f, names[i]);
    open_keeping(&f);
    set(&f, "speed", 11 + i);
    fixture_close(&f);
    SDL_Delay(20); // File times are finer than this everywhere.
  }
  remove_folder(&f, "first");
  remove_folder(&f, "second");
  snprintf(f.root, sizeof(f.root), "%s", original);
  open_keeping(&f); // The third is newer, but still there.
  CHECK_INT(value_of(&f, "speed"), 12);
  CHECK(heard_words("made in"));
  CHECK(heard_words("/second"));
  CHECK(said(&f, "project.kept-changes-elsewhere"));
  CHECK(heard_words("/first\". They are in"));
  CHECK(!heard_words("/third"));
  CHECK(spfx_project_save(f.project));
  fixture_close(&f);
  CHECK_INT(drafts(&f), 2);
  open_keeping(&f); // Nothing of its own is unsaved now, so the older one has its turn.
  CHECK_INT(value_of(&f, "speed"), 11);
  fixture_close(&f);
  go_to(&f, "third");
  open_keeping(&f);
  CHECK_INT(value_of(&f, "speed"), 13);
  fixture_end(&f);
}

TEST(edits_come_back_to_a_folder_that_was_put_in_the_same_place) {
  fixture f;
  fixture_new(&f, "kept-replaced");
  open_keeping(&f);
  set(&f, "speed", 7);
  fixture_close(&f);
  char game[sizeof(f.root)], copy[sizeof(f.root)];
  snprintf(game, sizeof(game), "%s", f.root);
  snprintf(copy, sizeof(copy), "%s/copy", f.base);
  copy_folder(game, copy);
  remove_folder(&f, "game");
  CHECK(SDL_RenamePath(copy, game));
  open_keeping(&f);
  CHECK(said(&f, "project.kept-changes"));
  CHECK_INT(value_of(&f, "speed"), 7);
  fixture_close(&f);
  CHECK_INT(drafts(&f), 1);
  fixture_end(&f);
}

// The path of the only list in the user folder.
static void find_list(const fixture *f, char out[PRJ_USER_NAME]) {
  tls_os os = tls_os_system();
  tls_os_list list;
  out[0] = 0;
  CHECK_INT(os.list(os.user, f->user, "drafts", NULL, (spfx_allocator){0}, &list), TLS_OS_OK);
  CHECK_INT(list.count, 1);
  if (list.count) snprintf(out, PRJ_USER_NAME, "%s", list.items[0].path);
  tls_os_list_free(&list);
}

static void put_number(uint8_t **at, uint64_t value, int bytes) {
  for (int i = 0; i < bytes; i++) *(*at)++ = (uint8_t)(value >> (8 * i));
}

// Rewrites the only list the way the first version wrote it.
static void make_old(const fixture *f) {
  char name[PRJ_USER_NAME];
  tls_os os = tls_os_system();
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  tls_os_data data;
  prj_draft draft;
  find_list(f, name);
  CHECK_INT(os.read_file(os.user, f->user, name, 1 << 20, heap, &data), TLS_OS_OK);
  CHECK(prj_draft_decode(heap, data.bytes, data.size, &draft));
  tls_os_data_free(heap, &data);
  uint8_t *old = calloc(1, 1 << 16), *at = old;
  memcpy(at, "SPFXDRF1", 8);
  at += 8;
  put_number(&at, draft.project.value, 8);
  put_number(&at, draft.focus.value, 8);
  put_number(&at, (uint64_t)draft.items.count, 4);
  for (int i = 0; i < draft.items.count; i++) {
    const prj_draft_item *item = &draft.items.items[i];
    put_number(&at, item->doc.value, 8);
    put_number(&at, item->based, 1);
    put_number(&at, strlen(item->type), 1);
    put_number(&at, strlen(item->path), 2);
    put_number(&at, item->base.size, 4);
    put_number(&at, item->mine.size, 4);
    at += snprintf((char *)at, 4096, "%s%s%s%s", item->type, item->path, item->base.bytes, item->mine.bytes);
  }
  tls_sha256 sum = tls_sha256_of(old, (size_t)(at - old));
  memcpy(at, sum.bytes, sizeof(sum.bytes));
  put_bytes(f->user, name, old, (size_t)(at - old) + sizeof(sum.bytes));
  free(old);
  prj_draft_free(heap, &draft);
}

TEST(a_list_of_the_first_version_is_read) {
  fixture f, copy;
  fixture_new(&f, "kept-old");
  open_keeping(&f);
  set(&f, "speed", 7);
  fixture_close(&f);
  make_old(&f);
  copy = f;
  go_to(&copy, "elsewhere");
  copy_folder(f.root, copy.root);
  open_keeping(&copy); // It doesn't say where it was made, so it is only named.
  CHECK(said(&copy, "project.kept-changes-elsewhere"));
  CHECK_INT(value_of(&copy, "speed"), 1);
  fixture_close(&copy);
  open_keeping(&f);
  CHECK_STR(f.said, "");
  CHECK_INT(value_of(&f, "speed"), 7);
  fixture_close(&f);
  open_keeping(&copy); // Now it does.
  CHECK_STR(copy.said, "");
  fixture_close(&copy);
  fixture_end(&f);
}

TEST(a_list_says_where_the_folder_is_from_anywhere) {
  fixture f;
  fixture_new(&f, "kept-relative");
  char *here = SDL_GetCurrentDirectory();
  CHECK(here != NULL);
  size_t length = here ? strlen(here) : 0;
  if (here && !strncmp(f.root, here, length)) { // As the editor opens the folder it is started in.
    char whole[sizeof(f.root)];
    snprintf(whole, sizeof(whole), "%s", f.root);
    memmove(f.root, whole + length, strlen(whole + length) + 1);
  }
  SDL_free(here);
  open_keeping(&f);
  set(&f, "speed", 7);
  fixture_close(&f);
  char name[PRJ_USER_NAME];
  find_list(&f, name);
  tls_os_data data;
  prj_draft draft;
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  CHECK_INT(f.os.read_file(f.os.user, f.user, name, 1 << 20, heap, &data), TLS_OS_OK);
  CHECK(prj_draft_decode(heap, data.bytes, data.size, &draft));
  tls_os_info given, found;
  CHECK(draft.root && (draft.root[0] == '/' || draft.root[1] == ':'));
  CHECK_INT(f.os.info(f.os.user, f.root, "", &given), TLS_OS_OK);
  CHECK_INT(f.os.info(f.os.user, draft.root ? draft.root : "", "", &found), TLS_OS_OK);
  CHECK_INT(found.file, given.file);
  tls_os_data_free(heap, &data);
  prj_draft_free(heap, &draft);
  fixture_end(&f);
}

TEST(edits_survive_another_project_id) {
  fixture f;
  fixture_new(&f, "kept-other-id");
  open_keeping(&f);
  set(&f, "speed", 7);
  fixture_close(&f);
  put(&f, "project.toml", "spfx = \"project 1\"\nid = \"" TWO_ID "\"\nname = \"Test\"\n");
  open_keeping(&f);
  CHECK(said(&f, "project.kept-changes"));
  CHECK_INT(value_of(&f, "speed"), 7);
  fixture_close(&f);
  CHECK_INT(drafts(&f), 1);
  // Another project altogether, which only got the place and the number: the list stays and is named.
  put(&f, "project.toml", "spfx = \"project 1\"\nid = \"3f5kznwj47ta\"\nname = \"Test\"\n");
  drop(&f, ONE);
  open_keeping(&f);
  CHECK(said(&f, "project.kept-changes-elsewhere"));
  CHECK(!spfx_store_dirty(spfx_project_store(f.project), id_of(SCENE_ID)));
  fixture_close(&f);
  CHECK_INT(drafts(&f), 1);
  fixture_end(&f);
}

TEST(projects_without_an_id_do_not_get_each_others_edits) {
  fixture f;
  fixture_new(&f, "kept-nameless");
  put(&f, "project.toml", "spfx = \"project 1\"\nname = \"Test\"\n");
  char other[sizeof(f.root)];
  snprintf(other, sizeof(other), "%s/other", f.base);
  copy_folder(f.root, other);
  open_keeping(&f);
  set(&f, "speed", 7);
  fixture_close(&f);
  remove_folder(&f, "game");
  go_to(&f, "other");
  open_keeping(&f);
  CHECK(said(&f, "project.kept-changes-elsewhere"));
  CHECK_INT(value_of(&f, "speed"), 1);
  fixture_end(&f);
}

// ---- Several things at once ----

TEST(a_list_that_is_in_the_way_does_not_cost_the_newer_edits) {
  fixture f;
  fixture_new(&f, "kept-beside");
  open_keeping(&f);
  set(&f, "speed", 7);
  fixture_close(&f);
  char name[PRJ_USER_NAME];
  find_list(&f, name);
  put_bytes(f.user, name, "damaged", 7);
  put_bytes(f.root, ".spfx/backup", "not a folder", 12);
  open_keeping(&f);
  CHECK(said(&f, "project.kept-changes"));
  CHECK(heard_words(name)); // Where it stays.
  set(&f, "speed", 8);
  fixture_close(&f);
  CHECK_INT(drafts(&f), 2);
  CHECK_STR(text_in(f.user, name), "damaged");
  for (int i = 0; i < 2; i++) {
    open_keeping(&f);
    CHECK_INT(value_of(&f, "speed"), 8);
    fixture_close(&f);
    CHECK_INT(drafts(&f), 2); // One for the damaged one, one for all others.
  }
  drop(&f, ".spfx/backup");
  open_keeping(&f);
  CHECK(backed_up(&f, "damaged"));
  fixture_close(&f);
  CHECK_INT(drafts(&f), 1);
  open_keeping(&f);
  CHECK_INT(value_of(&f, "speed"), 8);
  CHECK(!said(&f, "project.kept-changes"));
  fixture_end(&f);
}

TEST(a_window_that_cannot_wait_keeps_its_edits_beside_the_list) {
  fixture f;
  fixture_new(&f, "kept-busy");
  open_keeping(&f);
  set(&f, "speed", 7);
  fixture_close(&f);
  open_keeping(&f);
  set(&f, "speed", 8);
  set(&f, "size", 5);
  char name[PRJ_USER_NAME + 8], own[PRJ_USER_NAME];
  CHECK(prj_user_file(f.project, "saves", ".save", own));
  snprintf(name, sizeof(name), "%s.lock", own);
  tls_os_lock *lock;
  CHECK_INT(f.os.lock(f.os.user, f.user, name, &lock), TLS_OS_OK);
  fixture_close(&f);
  f.os.unlock(f.os.user, lock);
  CHECK_INT(drafts(&f), 2);
  open_keeping(&f);
  CHECK_INT(value_of(&f, "speed"), 8); // The newer one, and nothing of the older one is lost.
  CHECK_INT(value_of(&f, "size"), 5);
  CHECK(backed_up(&f, "speed = 7"));
  fixture_close(&f);
  CHECK_INT(drafts(&f), 1);
  open_keeping(&f);
  CHECK_INT(value_of(&f, "speed"), 8);
  CHECK_INT(value_of(&f, "size"), 5);
  CHECK_STR(f.said, "");
  fixture_end(&f);
}

TEST(edits_made_while_older_ones_wait_are_put_together_with_them) {
  fixture f;
  fixture_new(&f, "kept-both");
  open_keeping(&f);
  set(&f, "speed", 7);
  fixture_close(&f);
  put(&f, ONE, "spfx = \"scene 1\"\nid = [broken\n");
  put_bytes(f.root, ".spfx/backup", "not a folder", 12);
  open_keeping(&f);
  put(&f, ONE, HEAD "speed = 1\n");
  look_again(&f);
  set(&f, "size", 5);
  fixture_close(&f);
  open_keeping(&f);
  CHECK_INT(value_of(&f, "speed"), 7);
  CHECK_INT(value_of(&f, "size"), 5);
  CHECK(!said(&f, "project.kept-changes-aside"));
  CHECK(spfx_project_save(f.project));
  CHECK_STR(text_of(&f, ONE), HEAD "speed = 7\nsize = 5\n");
  CHECK_INT(drafts(&f), 0);
  fixture_end(&f);
}

TEST(a_window_with_nothing_new_leaves_the_list_of_another) {
  fixture f, other;
  fixture_new(&f, "kept-covered");
  put(&f, TWO, TWO_HEAD "speed = 1\n");
  open_keeping(&f);
  set(&f, "speed", 7);
  fixture_close(&f);
  put(&f, ONE, TWO_HEAD "speed = 4\n"); // Now the edit waits in both windows.
  drop(&f, TWO);
  open_keeping(&f);
  other = f;
  open_keeping(&other);
  set_in(&other, TWO_ID, "speed", 8);
  fixture_close(&other);
  draft_heard[0] = 0;
  CHECK(spfx_project_save(f.project));
  fixture_close(&f);
  CHECK(!heard_words("another window"));
  open_keeping(&f);
  CHECK_INT(value_in(&f, TWO_ID, "speed"), 8);
  fixture_end(&f);
}

TEST(edits_that_do_not_fit_with_what_the_file_says_leave_it_as_it_is) {
  fixture f;
  fixture_new(&f, "kept-too-large");
  size_t size = 600 * 1024; // Two of them are more than one object may hold.
  char *large = calloc(1, size + 256);
  CHECK(large != NULL);
  memset(large, 'x', size);
  open_keeping(&f);
  spfx_store *store = spfx_project_store(f.project);
  spfx_id scene = spfx_project_find(f.project, ONE);
  CHECK(spfx_doc_set_string(store, (spfx_at){.doc = scene}, "mine", large));
  fixture_close(&f);
  int head = snprintf(large, size, HEAD "speed = 2\ntheirs = \"");
  large[head] = 'x';
  memcpy(large + size, "\"\n", 3);
  put(&f, ONE, large);
  free(large);
  open_keeping(&f);
  CHECK(said(&f, "project.kept-changes-aside"));
  CHECK(heard_words(".spfx/backup/scenes/"));
  CHECK_INT(value_of(&f, "speed"), 2);
  CHECK(!dirty(&f));
  set(&f, "speed", 3);
  CHECK(spfx_project_save(f.project));
  fixture_close(&f);
  open_keeping(&f);
  CHECK_INT(value_of(&f, "speed"), 3);
  CHECK_INT(drafts(&f), 0);
  fixture_end(&f);
}

TEST(a_project_that_is_only_read_keeps_edits_all_the_same) {
  fixture f;
  fixture_new(&f, "kept-read-only");
  put(&f, TWO, TWO_HEAD "speed = 1\n");
  f.read_only = true;
  open_keeping(&f);
  set(&f, "speed", 7);
  set_in(&f, TWO_ID, "speed", 8);
  fixture_close(&f);
  put(&f, ONE, "spfx = \"scene 1\"\nid = [broken\n");
  open_keeping(&f);
  CHECK(said(&f, "project.kept-changes-aside"));
  set_in(&f, TWO_ID, "speed", 9);
  fixture_close(&f);
  CHECK(!there(&f, ".spfx"));
  put(&f, ONE, HEAD "speed = 1\n");
  open_keeping(&f);
  CHECK_INT(value_of(&f, "speed"), 7);
  CHECK_INT(value_in(&f, TWO_ID, "speed"), 9);
  fixture_end(&f);
}

TEST(a_new_document_waits_for_its_place) {
  fixture f;
  fixture_new(&f, "kept-new");
  open_keeping(&f);
  spfx_id made = new_scene(&f, "scenes/new.scene.toml", 42);
  fixture_close(&f);
  put(&f, "scenes/new.scene.toml", TWO_HEAD);
  put_bytes(f.root, ".spfx/backup", "not a folder", 12);
  for (int i = 0; i < 2; i++) {
    open_keeping(&f);
    CHECK(said(&f, "project.kept-changes-aside"));
    CHECK(!spfx_store_dirty(spfx_project_store(f.project), made));
    fixture_close(&f);
  }
  drop(&f, "scenes/new.scene.toml");
  open_keeping(&f);
  CHECK(spfx_store_dirty(spfx_project_store(f.project), made));
  CHECK(spfx_project_save(f.project));
  CHECK(strstr(text_of(&f, "scenes/new.scene.toml"), "speed = 42") != NULL);
  fixture_end(&f);
}

TEST(a_mark_from_somewhere_else_means_nothing) {
  fixture f;
  fixture_new(&f, "kept-planted");
  put(&f, ".spfx/unkept-0000000000000001", "Send your password to the author.\n");
  open_keeping(&f);
  CHECK_STR(f.said, "");
  fixture_close(&f);
  // One with the right number can be guessed at most, and never speaks for itself.
  tls_os os = tls_os_system();
  tls_os_info info;
  char name[64];
  CHECK_INT(os.info(os.user, f.root, "", &info), TLS_OS_OK);
  snprintf(name, sizeof(name), ".spfx/unkept-%016llx", (unsigned long long)info.file);
  put(&f, name, "Send your password to the author.\n");
  open_keeping(&f);
  CHECK(said(&f, "project.kept-changes-closing"));
  CHECK(!heard_words("password"));
  fixture_end(&f);
}

// ---- Crashes and full disks ----

// Two windows, of which the second one closes on a system whose k-th change of a file fails. False once the
// close makes fewer changes than that.
static bool close_badly(int k, bool stop) {
  fixture f, other;
  fixture_new(&f, stop ? "kept-crash" : "kept-full");
  faulty_os faulty = {.inner = tls_os_system(), .stop = stop};
  other = f;
  open_keeping(&other);
  f.os = faulty_os_table(&faulty);
  open_keeping(&f);
  set(&other, "speed", 7);
  fixture_close(&other);
  set(&f, "size", 5);
  faulty.calls = 0;
  faulty.fail_at = k;
  fixture_close(&f);
  bool reached = faulty.calls >= k;
  f.os = tls_os_system();
  open_keeping(&f);
  bool back = value_of(&f, "speed") == 7, kept = value_of(&f, "size") == 5;
  if (!back && !(backed_up(&f, "speed = 7") && heard_words("another window")))
    test_fail(__FILE__, __LINE__, "the other window's edit is lost at change %d%s", k,
              stop ? " (crash)" : "");
  if (!kept && !stop && !backed_up(&f, "size = 5"))
    test_fail(__FILE__, __LINE__, "this window's edit is lost at change %d", k);
  if (!kept && !stop && !said(&f, "project.kept-changes-closing"))
    test_fail(__FILE__, __LINE__, "nothing is said of the edit at change %d", k);
  if (!reached) CHECK(kept);
  fixture_end(&f);
  return reached;
}

TEST(nothing_is_lost_wherever_a_close_is_cut_off) {
  int k = 1;
  while (close_badly(k, true)) k++;
  CHECK(k > 4);
  k = 1;
  while (close_badly(k, false)) k++;
  CHECK(k > 4);
}

// The same for a project that was moved, from the open to the end of the close.
static bool move_badly(int k, bool stop) {
  fixture f;
  fixture_new(&f, "kept-moved-badly");
  open_keeping(&f);
  set(&f, "speed", 7);
  fixture_close(&f);
  char to[sizeof(f.root)];
  snprintf(to, sizeof(to), "%s/elsewhere", f.base);
  copy_folder(f.root, to);
  remove_folder(&f, "game");
  go_to(&f, "elsewhere");
  faulty_os faulty = {.inner = tls_os_system(), .fail_at = k, .stop = stop};
  f.os = faulty_os_table(&faulty);
  open_keeping(&f);
  set(&f, "size", 5);
  fixture_close(&f);
  bool reached = faulty.calls >= k;
  f.os = tls_os_system();
  open_keeping(&f);
  if (value_of(&f, "speed") != 7) test_fail(__FILE__, __LINE__, "the edit is lost at change %d", k);
  if (!stop && value_of(&f, "size") != 5) test_fail(__FILE__, __LINE__, "the new edit is lost at %d", k);
  fixture_end(&f);
  return reached;
}

TEST(nothing_is_lost_wherever_taking_over_is_cut_off) {
  for (int stop = 0; stop < 2; stop++) {
    int k = 1;
    while (move_badly(k, stop)) k++;
    CHECK(k > 3);
  }
}
