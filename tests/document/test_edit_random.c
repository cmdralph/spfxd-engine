#include "random_file.h"

// Thousands of random edits on two documents, then every one undone and redone. After each step the files
// must be, byte for byte, what they were at that point the first time.

enum { STEPS = 4000, MOST_OBJECTS = 40 };

typedef struct editor {
  fixture f;
  random_source random;
  spfx_id docs[2];
} editor;

static uint64_t text_hash(editor *e) {
  uint64_t hash = 14695981039346656037u;
  for (int d = 0; d < 2; d++) {
    char *text = spfx_store_write(e->f.store, e->docs[d], NULL);
    for (const char *c = text; c && *c; c++) hash = (hash ^ (unsigned char)*c) * 1099511628211u;
    spfx_store_free(e->f.store, text);
    hash = (hash ^ 0xff) * 1099511628211u;
  }
  return hash;
}

// Every object of a document, parents first.
static int list_objects(const spfx_store *store, spfx_id doc, spfx_id *out, int capacity) {
  int count = 0;
  out[count++] = (spfx_id){0};
  for (int i = 0; i < count; i++) {
    spfx_id below[256];
    size_t found = spfx_doc_children(store, (spfx_at){doc, out[i]}, below, 256);
    for (size_t c = 0; c < found && c < 256 && count < capacity; c++) out[count++] = below[c];
  }
  return count;
}

static void random_edit(editor *e) {
  static const char *const values[][3] = {
      {"name", "\"Lamp\"", "\"Door\""},
      {"transform.position", "[1.0, 2.0, 3.0]", "[0.0, 0.0, 0.0]"},
      {"transform.scale", "[2.0, 2.0, 2.0]", "[1.0, 1.0, 1.0]"},
      {"light.range", "6.5", "5.0"},
      {"light.color", "\"#ff8800\"", "\"#ffffff\""},
      {"light.reach", "2.5", "5.0"},
      {"body.mass", "3.0", "1.0"},
      {"body.fixed", "true", "false"},
      {"script.player.speed", "1", "2"},
      {"tags", "[\"a\", \"b\"]", "[]"},
      {"later", "{ a = 1 }", "5"},
  };
  static const char *const components[] = {"light", "body", "transform", "script.player"};
  spfx_store *store = e->f.store;
  random_source *random = &e->random;
  spfx_id doc = e->docs[random_below(random, 2)], objects[256];
  uint32_t count = (uint32_t)list_objects(store, doc, objects, 256);
  spfx_at at = {doc, objects[random_below(random, count)]};
  spfx_id other = objects[random_below(random, count)], after = objects[random_below(random, count)];
  if (!random_below(random, 4)) after = SPFX_DOC_FIRST;
  uint32_t row = random_below(random, sizeof(values) / sizeof(values[0]));
  const char *component = components[random_below(random, 4)];
  switch (random_below(random, 12)) {
  case 0:
  case 1:
    if (count < MOST_OBJECTS) spfx_doc_add(store, at, "entity", after);
    break;
  case 2:
    if (at.object.value && (count > MOST_OBJECTS / 3 || !random_below(random, 8))) spfx_doc_remove(store, at);
    break;
  case 3:
  case 4:
    if (at.object.value) spfx_doc_move(store, at, other, after); // Refused where it would make a cycle.
    break;
  case 5: spfx_doc_add_component(store, at, component); break;
  case 6: spfx_doc_remove_component(store, at, component); break;
  case 7: spfx_doc_set(store, at, values[row][0], NULL); break;
  case 8:
    if (!random_below(random, 20)) spfx_doc_set(store, at, "light.range", "\"no\""); // Always refused.
    break;
  default: spfx_doc_set(store, at, values[row][0], values[row][1 + random_below(random, 2)]); break;
  }
}

// What is in memory reads back as the same tree.
static bool reads_back(editor *e) {
  bool good = true;
  for (int d = 0; d < 2; d++) {
    char *text = spfx_store_write(e->f.store, e->docs[d], NULL);
    fixture other;
    fixture_start(&other);
    spfx_id doc = fixture_load(&other, "again.scene.toml", text), mine[256], theirs[256];
    good = good && spfx_store_state(other.store, doc) == SPFX_DOC_OK && !spfx_store_dirty(other.store, doc);
    int count = list_objects(e->f.store, e->docs[d], mine, 256);
    good = good && list_objects(other.store, doc, theirs, 256) == count &&
           memcmp(mine, theirs, sizeof(spfx_id) * (size_t)count) == 0;
    if (!good) printf("--- does not read back (%s)\n%s\n", other.codes, text);
    fixture_stop(&other);
    spfx_store_free(e->f.store, text);
  }
  return good;
}

TEST(edit_random_steps_undo_and_redo_to_the_same_bytes) {
  static const char *const files[2] = {
      "# Kept.\nspfx = \"scene 1\"\nid = \"2f5kznwj47ta\"\n\n\n# About the lamp.\n[entity.25b9ee0zbgj0]  # "
      "Lamp\n"
      "  light.reach = 6.0   # old name\nname = 'Lamp'\n# Odd order.\ntransform.position=[ 1,2,3 ]\n\n"
      "[entity.1hy43kwjrp1x]\nparent = \"25b9ee0zbgj0\" # inside\nlight = { }\n\n# The end.",
      "spfx = \"scene 1\"\r\nid = \"59s346q3d25v\"\r\n\r\n[entity.64f5v37e3s3e] # Door\r\nname = \"Door\"\r\n"
      "body.mass = 2.0\r\n",
  };
  editor e = {.random = {42}};
  fixture_start(&e.f);
  e.docs[0] = fixture_load(&e.f, "a.scene.toml", files[0]);
  e.docs[1] = fixture_load(&e.f, "b.scene.toml", files[1]);
  uint64_t *hashes = malloc(sizeof(uint64_t) * (STEPS + 1));
  int steps = 0;
  bool good = true;
  hashes[0] = text_hash(&e);
  for (int i = 0; i < STEPS && good; i++) {
    char label[32];
    snprintf(label, sizeof(label), "Step %d", i);
    spfx_doc_begin(e.f.store, label);
    int edits = 1 + (int)random_below(&e.random, 6);
    for (int n = 0; n < edits; n++) random_edit(&e);
    bool cancelled = !random_below(&e.random, 10);
    if (cancelled) spfx_doc_cancel(e.f.store);
    bool committed = !cancelled && spfx_doc_commit(e.f.store);
    const char *newest = spfx_doc_undo_label(e.f.store, (spfx_id){0});
    uint64_t hash = text_hash(&e);
    if (committed && newest && strcmp(newest, label) == 0) {
      hashes[++steps] = hash;
    } else {
      good = hash == hashes[steps]; // Failed, cancelled or without effect: nothing may be left of it.
      if (!good) printf("Step %d left something behind.\n", i);
    }
    if (good && i % 50 == 0) good = reads_back(&e);
    fixture_clear(&e.f);
  }
  CHECK(good);
  CHECK(steps > STEPS / 2);
  for (int round = 0; round < 2 && good; round++) {
    for (int i = steps - 1; i >= 0 && good; i--) {
      good = spfx_doc_undo(e.f.store, (spfx_id){0}) && text_hash(&e) == hashes[i];
      if (!good) printf("Undoing step %d of %d: %s\n", i, steps, e.f.message);
    }
    CHECK(good);
    if (good) CHECK_TEXT(&e.f, e.docs[0], files[0]);
    if (good) CHECK_TEXT(&e.f, e.docs[1], files[1]);
    for (int i = 1; i <= steps && good; i++) {
      good = spfx_doc_redo(e.f.store, (spfx_id){0}) && text_hash(&e) == hashes[i];
      if (!good) printf("Redoing step %d of %d: %s\n", i, steps, e.f.message);
    }
    CHECK(good);
  }
  CHECK(!spfx_doc_redo(e.f.store, (spfx_id){0}));
  free(hashes);
  fixture_stop(&e.f);
}
