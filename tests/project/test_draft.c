// Unsaved edits that stay across a close.
#include "project/draft_fixture.h"

TEST(unsaved_edits_are_there_after_closing_and_opening) {
  fixture f;
  fixture_new(&f, "draft");
  open_keeping(&f);
  set(&f, "speed", 7);
  fixture_close(&f);
  CHECK_STR(text_of(&f, ONE), HEAD "speed = 1\n"); // The file is as it was.
  for (int i = 0; i < 2; i++) {                    // And again without touching anything.
    open_keeping(&f);
    CHECK_INT(value_of(&f, "speed"), 7);
    CHECK(dirty(&f));
    CHECK(!said(&f, "project.kept-changes"));
    CHECK_INT(drafts(&f), 1);
    fixture_close(&f);
  }
  open_keeping(&f);
  CHECK(spfx_project_save(f.project));
  CHECK_STR(text_of(&f, ONE), HEAD "speed = 7\n");
  CHECK_INT(drafts(&f), 0); // Saved, so there is nothing to keep.
  fixture_close(&f);
  open_keeping(&f);
  CHECK(!dirty(&f));
  set(&f, "speed", 9);
  CHECK(spfx_doc_undo(spfx_project_store(f.project), (spfx_id){0}));
  fixture_close(&f);
  CHECK_INT(drafts(&f), 0);
  fixture_end(&f);
}

TEST(a_tool_that_does_not_ask_sees_what_is_saved) {
  fixture f;
  fixture_new(&f, "draft-off");
  open_keeping(&f);
  set(&f, "speed", 7);
  fixture_close(&f);
  fixture_open(&f);
  CHECK_INT(value_of(&f, "speed"), 1);
  CHECK(!dirty(&f));
  set(&f, "speed", 3);
  CHECK(spfx_project_save(f.project));
  set(&f, "speed", 4);
  fixture_close(&f); // It keeps nothing of its own, and leaves what was kept.
  open_keeping(&f);
  CHECK_INT(value_of(&f, "speed"), 7);
  CHECK(said(&f, "project.kept-changes")); // Both changed it, and the edit that was kept stays.
  CHECK(spfx_project_save(f.project));
  CHECK(backed_up(&f, "speed = 3"));
  fixture_end(&f);
}

TEST(a_file_changed_meanwhile_is_put_together_with_the_edits) {
  fixture f;
  fixture_new(&f, "draft-outside");
  open_keeping(&f);
  set(&f, "speed", 7);
  fixture_close(&f);
  put(&f, ONE, HEAD "speed = 1\nsize = 5\n");
  open_keeping(&f);
  CHECK(said(&f, "project.kept-changes"));
  CHECK_INT(value_of(&f, "speed"), 7);
  CHECK_INT(value_of(&f, "size"), 5);
  CHECK(dirty(&f));
  fixture_close(&f); // Kept again, now against the newer file.
  open_keeping(&f);
  CHECK(!said(&f, "project.kept-changes"));
  CHECK_INT(value_of(&f, "speed"), 7);
  CHECK_INT(value_of(&f, "size"), 5);
  CHECK(spfx_project_save(f.project));
  CHECK_STR(text_of(&f, ONE), HEAD "speed = 7\nsize = 5\n");
  fixture_end(&f);
}

TEST(a_conflict_stays_one_until_it_is_saved) {
  fixture f;
  fixture_new(&f, "draft-conflict");
  open_keeping(&f);
  set(&f, "speed", 7);
  fixture_close(&f);
  put(&f, ONE, HEAD "speed = 2\n");
  open_keeping(&f);
  CHECK(said(&f, "project.kept-changes"));
  CHECK_INT(value_of(&f, "speed"), 7);
  fixture_close(&f);
  open_keeping(&f); // The other version is still only in the file.
  CHECK(spfx_project_save(f.project));
  CHECK_STR(text_of(&f, ONE), HEAD "speed = 7\n");
  CHECK(backed_up(&f, "speed = 2"));
  fixture_end(&f);
}

TEST(a_new_document_and_one_whose_file_went_come_back) {
  fixture f;
  fixture_new(&f, "draft-new");
  open_keeping(&f);
  spfx_id level = spfx_store_new(spfx_project_store(f.project), "scene", "scenes/new.scene.toml");
  CHECK(level.value != 0);
  set(&f, "speed", 7);
  fixture_close(&f);
  CHECK(!there(&f, "scenes/new.scene.toml"));
  drop(&f, ONE);
  open_keeping(&f);
  CHECK(said(&f, "project.kept-changes")); // The file that went.
  CHECK(spfx_store_dirty(spfx_project_store(f.project), level));
  int64_t speed = 0; // By its ID: a file that is gone is not found by its path.
  CHECK(spfx_doc_get_int(spfx_project_store(f.project), (spfx_at){.doc = id_of(SCENE_ID)}, "speed", &speed));
  CHECK_INT(speed, 7);
  CHECK(spfx_store_dirty(spfx_project_store(f.project), id_of(SCENE_ID)));
  fixture_close(&f);
  open_keeping(&f);
  CHECK(spfx_project_save(f.project));
  CHECK(strstr(text_of(&f, "scenes/new.scene.toml"), "spfx = \"scene 1\"") != NULL);
  CHECK_STR(text_of(&f, ONE), HEAD "speed = 7\n");
  CHECK_INT(drafts(&f), 0);
  fixture_end(&f);
}

// An empty script says as little as none, but its file is still to be made.
TEST(a_new_script_without_text_stays_unsaved) {
  fixture f;
  fixture_new(&f, "draft-new-script");
  open_keeping(&f);
  spfx_id script = spfx_store_new(spfx_project_store(f.project), "script", "scripts/new.luau");
  CHECK(script.value != 0);
  for (int i = 0; i < 3; i++) {
    fixture_close(&f);
    CHECK_INT(drafts(&f), 1);
    open_keeping(&f);
    CHECK_STR(f.said, "");
    CHECK(spfx_store_dirty(spfx_project_store(f.project), script));
  }
  CHECK(!there(&f, "scripts/new.luau"));
  CHECK(spfx_project_save(f.project));
  CHECK(there(&f, "scripts/new.luau"));
  CHECK(!spfx_store_dirty(spfx_project_store(f.project), script));
  fixture_close(&f);
  CHECK_INT(drafts(&f), 0);
  fixture_end(&f);
}

TEST(what_cannot_be_put_back_is_copied_and_said) {
  fixture f;
  fixture_new(&f, "draft-aside");
  open_keeping(&f);
  set(&f, "speed", 7);
  fixture_close(&f);
  put(&f, ONE, "spfx = \"scene 1\"\nid = [broken\n");
  open_keeping(&f);
  CHECK(said(&f, "project.kept-changes-aside"));
  CHECK(backed_up(&f, "speed = 7"));
  fixture_close(&f);
  // Something else took the place of a new document.
  put(&f, ONE, HEAD "speed = 1\n");
  open_keeping(&f);
  CHECK(spfx_store_new(spfx_project_store(f.project), "scene", "scenes/new.scene.toml").value != 0);
  fixture_close(&f);
  put(&f, "scenes/new.scene.toml", "spfx = \"scene 1\"\nid = \"3f5kznwj47ta\"\nspeed = 4\n");
  open_keeping(&f);
  CHECK(said(&f, "project.kept-changes-aside"));
  CHECK_STR(text_of(&f, "scenes/new.scene.toml"), "spfx = \"scene 1\"\nid = \"3f5kznwj47ta\"\nspeed = 4\n");
  fixture_end(&f);
}

TEST(edits_that_cannot_be_kept_are_copied) {
  fixture f;
  fixture_new(&f, "draft-unwritable");
  put_bytes(f.user, "drafts", "not a folder", 12);
  open_keeping(&f);
  set(&f, "speed", 7);
  fixture_close(&f);
  CHECK(said(&f, "project.kept-changes-aside"));
  CHECK(backed_up(&f, "speed = 7"));
  fixture_end(&f);
}

TEST(two_windows_lose_neither_their_edits) {
  fixture f, other;
  fixture_new(&f, "draft-two");
  open_keeping(&f);
  other = f;
  open_keeping(&other);
  set(&other, "speed", 7);
  fixture_close(&other);
  CHECK(backed_up(&f, "speed = 7")); // The first window has the claim.
  CHECK(spfx_project_save(f.project));
  set(&f, "size", 5);
  fixture_close(&f);
  open_keeping(&f);
  CHECK(heard_words("another window"));
  CHECK_INT(value_of(&f, "size"), 5);
  fixture_end(&f);
}

TEST(the_document_worked_on_is_remembered_with_the_edits) {
  fixture f;
  fixture_new(&f, "draft-focus");
  open_keeping(&f);
  CHECK_INT(spfx_project_focus(f.project).value, 0);
  spfx_project_set_focus(f.project, id_of(SCENE_ID));
  set(&f, "speed", 7);
  fixture_close(&f);
  open_keeping(&f);
  CHECK_INT(spfx_project_focus(f.project).value, id_of(SCENE_ID).value);
  fixture_end(&f);
}

static void refused(const uint8_t *data, size_t size) {
  prj_draft draft;
  CHECK(!prj_draft_decode((spfx_allocator){0}, data, size, &draft));
  CHECK_INT(draft.items.count, 0);
}

TEST(a_damaged_list_is_refused_and_copied) {
  fixture f;
  fixture_new(&f, "draft-damaged");
  open_keeping(&f);
  set(&f, "speed", 7);
  fixture_close(&f);
  char name[TLS_PATH_BUFFER] = {0};
  tls_os os = tls_os_system();
  tls_os_list list;
  CHECK_INT(os.list(os.user, f.user, "drafts", NULL, (spfx_allocator){0}, &list), TLS_OS_OK);
  for (int i = 0; i < list.count; i++)
    if (!strstr(list.items[i].path, ".lock")) snprintf(name, sizeof(name), "%s", list.items[i].path);
  tls_os_list_free(&list);
  tls_os_data data;
  CHECK_INT(os.read_file(os.user, f.user, name, 65536, (spfx_allocator){0}, &data), TLS_OS_OK);
  for (size_t size = 0; size < data.size; size++) refused(data.bytes, size);
  for (size_t i = 0; i < data.size; i++) {
    data.bytes[i] ^= 0x40;
    refused(data.bytes, data.size);
    data.bytes[i] ^= 0x40;
  }
  put_bytes(f.user, name, data.bytes, data.size - 3);
  tls_os_data_free((spfx_allocator){0}, &data);
  open_keeping(&f);
  CHECK(said(&f, "project.kept-changes"));
  CHECK_INT(value_of(&f, "speed"), 1);
  CHECK_INT(files_in(f.root, ".spfx/backup", NULL, NULL), 1);
  fixture_end(&f);
}

TEST(settings_of_another_file_come_back_too) {
  fixture f;
  fixture_new(&f, "draft-settings");
  put(&f, "art/note.txt", "Drawn by hand.\n");
  open_keeping(&f);
  spfx_id note = spfx_project_find(f.project, "art/note.txt");
  CHECK(prj_load(f.project, note));
  CHECK(spfx_doc_set_int(spfx_project_store(f.project), (spfx_at){.doc = note}, "speed", 3));
  fixture_close(&f);
  open_keeping(&f);
  int64_t speed = 0;
  CHECK(spfx_doc_get_int(spfx_project_store(f.project), (spfx_at){.doc = note}, "speed", &speed));
  CHECK_INT(speed, 3);
  CHECK(spfx_store_dirty(spfx_project_store(f.project), note));
  CHECK(spfx_project_save(f.project));
  CHECK(strstr(text_of(&f, "art/note.txt.meta.toml"), "speed = 3") != NULL);
  fixture_end(&f);
}

TEST(a_changed_document_that_cannot_be_listed_is_said_and_copied) {
  fixture f;
  fixture_new(&f, "draft-unlisted");
  open_keeping(&f);
  new_scene(&f, "../out.scene.toml", 42);
  new_scene(&f, NULL, 43);
  set(&f, "speed", 7);
  fixture_close(&f);
  CHECK(said(&f, "project.kept-changes-aside"));
  CHECK(backed_up(&f, "speed = 42"));
  CHECK(backed_up(&f, "speed = 43"));
  open_keeping(&f);
  CHECK_INT(value_of(&f, "speed"), 7); // The others are kept.
  CHECK(!there(&f, "../out.scene.toml"));
  fixture_end(&f);
}

TEST(a_document_too_large_to_list_is_set_aside_by_itself) {
  fixture f;
  fixture_new(&f, "draft-large");
  open_keeping(&f);
  set(&f, "speed", 7);
  new_scene(&f, "scenes/new.scene.toml", 5);
  spfx_store *store = spfx_project_store(f.project);
  size_t size = PRJ_MAX_TEXT + 1;
  char *large = calloc(size + 1, 1);
  CHECK(large != NULL);
  memset(large, '#', size);
  spfx_store_saved(store, spfx_project_find(f.project, ONE), large, size); // As it was last saved.
  free(large);
  fixture_close(&f);
  CHECK(said(&f, "project.kept-changes-aside"));
  CHECK(backed_up(&f, "speed = 7"));
  open_keeping(&f);
  CHECK_INT(value_of(&f, "speed"), 1);
  CHECK(spfx_project_save(f.project));
  CHECK(strstr(text_of(&f, "scenes/new.scene.toml"), "speed = 5") != NULL);
  fixture_end(&f);
}

typedef struct left_out {
  int count;
  const char *why;
} left_out;

static void note_left(void *user, const prj_draft_item *item, const char *why) {
  (void)item;
  left_out *left = user;
  left->count++;
  left->why = why;
}

// How many of these the list holds, after checking that it reads back.
static int listed(prj_draft_item *items, int count) {
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  prj_draft draft = {.project = {1}, .items = {.items = items, .count = count}};
  left_out left = {0};
  tls_os_data data;
  prj_draft_encode(heap, &draft, &data, note_left, &left);
  prj_draft read;
  CHECK(prj_draft_decode(heap, data.bytes, data.size, &read));
  int held = read.items.count;
  CHECK_INT(held + left.count, count);
  CHECK(!left.count || left.why);
  prj_draft_free(heap, &read);
  tls_os_data_free(heap, &data);
  return held;
}

TEST(the_list_holds_nothing_that_it_would_not_read) {
  char type[64], path[TLS_PATH_MAX + 2];
  uint8_t text[] = "abc";
  prj_draft_item item = {.doc = {2}, .type = type, .path = path, .mine = {text, 3}};
  memset(type, 't', sizeof(type));
  type[31] = 0;
  memset(path, 'p', sizeof(path));
  for (int i = 100; i < TLS_PATH_MAX; i += 100) path[i] = '/';
  path[TLS_PATH_MAX] = 0;
  CHECK_INT(listed(&item, 1), 1); // At the longest.
  path[TLS_PATH_MAX] = 'p';
  path[TLS_PATH_MAX + 1] = 0;
  CHECK_INT(listed(&item, 1), 0);
  path[TLS_PATH_MAX] = 0;
  type[31] = 't';
  type[32] = 0;
  CHECK_INT(listed(&item, 1), 0);
  type[0] = 0;
  CHECK_INT(listed(&item, 1), 0);
  snprintf(type, sizeof(type), "scene");
  snprintf(path, sizeof(path), "a/../b");
  CHECK_INT(listed(&item, 1), 0);
  snprintf(path, sizeof(path), "b");
  item.doc.value = 0;
  CHECK_INT(listed(&item, 1), 0);
}

TEST(the_list_holds_texts_only_up_to_the_longest) {
  size_t most = PRJ_MAX_TEXT;
  uint8_t *text = calloc(most + 1, 1);
  CHECK(text != NULL);
  char type[] = "scene", path[] = "b";
  const prj_draft_item good = {.doc = {2}, .type = type, .path = path, .mine = {text, 3}};
  prj_draft_item item = good;
  item.base = (tls_os_data){text, most + 1};
  CHECK_INT(listed(&item, 1), 1); // Never saved, so there is no base to write.
  item.based = true;
  CHECK_INT(listed(&item, 1), 0);
  item.base.size = 0;
  item.mine.size = most + 1;
  CHECK_INT(listed(&item, 1), 0);
  // Both texts at their longest are taken. All together there is room for so much: the second of these is
  // left out, and what still fits beside the first is taken.
  item.mine.size = item.base.size = most;
  prj_draft_item three[3] = {item, item, good};
  three[1].doc.value = 3;
  three[2].doc.value = 4;
  CHECK_INT(listed(three, 3), 2);
  free(text);
}

static bool reads_back(const prj_draft *draft, prj_draft *out) {
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  left_out left = {0};
  tls_os_data data;
  prj_draft_encode(heap, draft, &data, note_left, &left);
  bool good = prj_draft_decode(heap, data.bytes, data.size, out);
  tls_os_data_free(heap, &data);
  return good && !left.count;
}

TEST(a_list_holds_one_item_of_a_document_beside_older_ones) {
  char type[] = "scene", path[] = "a";
  uint8_t text[] = "abc";
  prj_draft_item items[4];
  for (int i = 0; i < 4; i++)
    items[i] = (prj_draft_item){.doc = {2}, .type = type, .path = path, .mine = {text, 3}, .older = i % 2};
  CHECK_INT(listed(items, 2), 2);
  CHECK_INT(listed(items, 4), 3); // The second that isn't older is left out.
  items[2].doc.value = 3;
  CHECK_INT(listed(items, 4), 4);
}

TEST(the_lists_to_fuzz_from_are_real_ones) {
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  tls_os os = tls_os_system();
  static const struct {
    const char *name;
    bool good;
  } files[] = {{"two_documents.bin", true}, {"names_only.bin", true},
               {"notes_only.bin", true},    {"same_document_twice.bin", false},
               {"outside.bin", false},      {"steers_a_terminal.bin", false}};
  for (int i = 0; i < BAS_COUNT(files); i++) {
    tls_os_data data;
    prj_draft draft;
    CHECK_INT(os.read_file(os.user, "fuzz/corpus/draft", files[i].name, 65536, heap, &data), TLS_OS_OK);
    CHECK_INT(prj_draft_decode(heap, data.bytes, data.size, &draft), files[i].good);
    if (!i) {
      CHECK_INT(draft.items.count, 3);
      CHECK_INT(draft.notes.count, 2);
      CHECK_INT(draft.taken.count, 1);
    }
    prj_draft_free(heap, &draft);
    tls_os_data_free(heap, &data);
  }
}

TEST(notes_and_the_folder_are_read_back_as_plain_text) {
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  prj_draft draft = {.project = {1}, .root = "/home/someone/game"}, read;
  char large[4000];
  memset(large, 'x', sizeof(large));
  memcpy(large + 1999, "\xc3\xa9", 2); // Cut in two if it were cut by bytes.
  large[sizeof(large) - 1] = 0;
  const spfx_diag diags[] = {
      {.severity = SPFX_ERROR, .message = "Two\nlines\x1b[2J", .hint = "Do", .path = ONE, .asset = {5}},
      {.severity = SPFX_WARNING, .message = large, .path = "../../out"},
      {.severity = SPFX_WARNING, .message = "\xff\xfe", .hint = large},
      {.severity = SPFX_WARNING,
       .message = "A\xc2\x9b"
                  "2J\xc2\xa0\xc3\x9b",
       .hint = "\xc2"},
  };
  for (int i = 0; i < BAS_COUNT(diags); i++) prj_draft_note_add(heap, &draft, &diags[i]);
  CHECK(reads_back(&draft, &read));
  CHECK_STR(read.root, "/home/someone/game");
  CHECK_INT(read.notes.count, 4);
  CHECK_STR(read.notes.items[0].what, "Two lines [2J");
  CHECK_STR(read.notes.items[0].hint, "Do");
  CHECK_STR(read.notes.items[0].path, ONE);
  CHECK_INT(read.notes.items[0].doc.value, 5);
  CHECK_INT(strlen(read.notes.items[1].what), 1999);
  CHECK_STR(read.notes.items[1].path, "");
  CHECK_STR(read.notes.items[2].what, "??");
  CHECK_STR(read.notes.items[3].what, "A  2J\xc2\xa0\xc3\x9b"); // Letters that only look like one stay.
  CHECK_STR(read.notes.items[3].hint, "?");
  prj_draft_free(heap, &read);
  for (int i = 0; i < 500; i++) prj_draft_note_add(heap, &draft, &diags[0]);
  CHECK(reads_back(&draft, &read));
  CHECK_INT(read.notes.count, 200);
  CHECK(strstr(read.notes.items[199].what, "More") != NULL);
  prj_draft_free(heap, &read);
  // A folder that no system would call absolute, or that could steer a terminal, is left out.
  const char *const roots[] = {"game", "", "../game", "/ga\x1b[2Jme", "/ga\xc2\x9bme", "/\xff", "C:"};
  for (int i = 0; i < BAS_COUNT(roots); i++) {
    draft.root = (char *)(uintptr_t)roots[i];
    CHECK(reads_back(&draft, &read));
    CHECK(!read.root);
    prj_draft_free(heap, &read);
  }
  draft.root = NULL;
  prj_draft_free(heap, &draft);
}

TEST(a_list_names_those_that_it_has_taken_in) {
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  prj_draft draft = {.project = {1}, .older = "why"}, read;
  for (uint64_t i = 1; i <= 2000; i++) BAS_PUSH(heap, &draft.taken, i << 40);
  CHECK(reads_back(&draft, &read));
  CHECK(!read.older); // It is not in the bytes.
  CHECK_INT(read.taken.count, 1024);
  CHECK(read.taken.items[1023] == (uint64_t)1024 << 40);
  prj_draft_free(heap, &read);
  prj_draft_free(heap, &draft);
}

TEST(edits_of_another_window_that_cannot_be_copied_wait_for_the_next_start) {
  fixture f, other;
  fixture_new(&f, "draft-in-the-way");
  put(&f, TWO, TWO_HEAD "speed = 1\n");
  open_keeping(&f);
  other = f;
  open_keeping(&other);
  put_bytes(f.root, ".spfx/backup", "not a folder", 12);
  set(&other, "speed", 7);
  set_in(&other, TWO_ID, "speed", 8);
  other.said[0] = 0;
  fixture_close(&other);
  CHECK(said(&other, "project.kept-changes-aside"));
  set(&f, "size", 5);
  fixture_close(&f);
  for (int i = 0; i < 2; i++) {
    open_keeping(&f);
    CHECK_INT(value_of(&f, "size"), 5);
    CHECK_INT(value_of(&f, "speed"), 1); // The first window's version counts,
    CHECK_INT(value_in(&f, TWO_ID, "speed"), 8);
    CHECK_INT(heard_words("were replaced by newer ones"), !i);
    fixture_close(&f);
  }
  drop(&f, ".spfx/backup");
  open_keeping(&f);
  CHECK(backed_up(&f, "speed = 7")); // and the other one is copied as soon as that can be.
  CHECK(heard_words("A copy of them is in"));
  fixture_end(&f);
}
