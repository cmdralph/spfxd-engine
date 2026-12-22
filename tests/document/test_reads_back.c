// Whatever an edit, a diff, a merge or an undo reports as done reads back from its own text as the same
// tree, under the same keys. Checked over random files with groups, dotted keys, comments, fields nobody
// knows, head lines in any order, empty components with comments and parents that come and go.
#include "random_file.h"

#include <stdlib.h>

#define TREE_OBJECTS 6
#define SEEDS        400 // SPFX_TEST_SEEDS runs more.

typedef struct page {
  random_source *random;
  char text[8192];
  size_t length;
} page;

static void put(page *p, const char *text) {
  size_t length = strlen(text);
  if (p->length + length >= sizeof(p->text)) return;
  memcpy(p->text + p->length, text, length + 1);
  p->length += length;
}

static bool one_in(page *p, uint32_t n) {
  return !random_below(p->random, n);
}

static void comment(page *p) {
  if (one_in(p, 6)) put(p, one_in(p, 2) ? "# said\n" : "\n# more\n");
}

static void line(page *p, const char *key, const char *value) {
  comment(p);
  put(p, key);
  put(p, " = ");
  put(p, value);
  put(p, one_in(p, 8) ? " # aside\n" : "\n");
}

// Head fields in the three ways a file can spell a table: dotted, below a group, and both nested.
static void head(page *p) {
  static const char *const values[] = {"1", "2", "\"x\"", "[1.0, 2.0]"};
  static const char *const plain[] = {
      "note",         "zoom",         "environment.ambient", "window.width",
      "window.title", "audio.volume", "audio.music",         "window.icon.size"};
  static const struct {
    const char *header;
    const char *keys[3];
  } groups[] = {{"[window]", {"width", "title", "icon.size"}},
                {"[window.icon]", {"size", "file", NULL}},
                {"[audio]", {"volume", "music", NULL}},
                {"[a.b.c.d.e.f]", {"g.h.i.j.k", "l", NULL}}};
  bool grouped[4];
  for (int i = 0; i < 4; i++) grouped[i] = one_in(p, 3);
  bool type_last = one_in(p, 6);
  if (one_in(p, 10)) line(p, "first", "0");
  if (type_last) put(p, "id = \"2f5kznwj47ta\"\n");
  put(p, one_in(p, 5) ? "# A scene.\nspfx = \"scene 1\"\n" : "spfx = \"scene 1\"\n");
  if (!type_last) put(p, "id = \"2f5kznwj47ta\"\n");
  for (int i = 0; i < 8; i++) {
    // A dotted key can't reach into a table that has a group of its own.
    bool window = i == 3 || i == 4 || i == 7, audio = i == 5 || i == 6;
    if ((window && grouped[0]) || (i == 7 && grouped[1]) || (audio && grouped[2])) continue;
    if (one_in(p, 3)) line(p, plain[i], values[random_below(p->random, 4)]);
  }
  int order[4] = {0, 1, 2, 3};
  for (int i = 3; i > 0; i--) {
    int other = (int)random_below(p->random, (uint32_t)i + 1), kept = order[i];
    order[i] = order[other], order[other] = kept;
  }
  for (int n = 0; n < 4; n++) {
    int g = order[n];
    if (!grouped[g]) continue;
    comment(p);
    put(p, groups[g].header);
    put(p, "\n");
    for (int k = 0; k < 3 && groups[g].keys[k]; k++) {
      if (g == 0 && k == 2 && grouped[1]) continue;
      if (one_in(p, 2)) line(p, groups[g].keys[k], values[random_below(p->random, 4)]);
    }
  }
}

static void scene(random_source *random, page *p) {
  static const char *const fields[][3] = {{"name", "\"A\"", "\"B\""},
                                          {"transform.position", "[1.0, 2.0, 3.0]", "[4.0, 5.0, 6.0]"},
                                          {"body.mass", "2.0", "3.0"},
                                          {"later.unknown", "1", "{ a = 1 }"}};
  p->random = random, p->length = 0, p->text[0] = 0;
  head(p);
  for (int i = 0; i < TREE_OBJECTS; i++) {
    if (one_in(p, 3)) continue; // Objects that name it as their parent keep doing so.
    char id[SPFX_ID_TEXT_SIZE], other[SPFX_ID_TEXT_SIZE], text[64];
    random_id(i, id);
    put(p, "\n");
    comment(p);
    snprintf(text, sizeof(text), "[entity.%s]\n", id);
    put(p, text);
    if (i && one_in(p, 2)) {
      random_id((int)random_below(random, (uint32_t)i), other);
      comment(p);
      snprintf(text, sizeof(text), "parent = \"%s\"%s\n", other, one_in(p, 6) ? " # above" : "");
      put(p, text);
    }
    for (int f = 0; f < 4; f++)
      if (one_in(p, 3)) line(p, fields[f][0], fields[f][1 + random_below(random, 2)]);
    uint32_t form = random_below(random, 5);
    if (form == 0) line(p, "light", "{}");
    if (form == 1) line(p, "light.range", "6.0");
    if (form == 2) line(p, "light.color", "\"#ff0000\"");
  }
  if (one_in(p, 5)) put(p, "\n# The end.\n");
}

static bool same_object(const fixture *a, spfx_at x, const fixture *b, spfx_at y) {
  const char *mine[64], *theirs[64];
  size_t count = spfx_doc_keys(a->store, x, mine, 64);
  if (spfx_doc_keys(b->store, y, theirs, 64) != count) return false;
  for (size_t i = 0; i < count && i < 64; i++) {
    const char *here = spfx_doc_get(a->store, x, mine[i]), *there = spfx_doc_get(b->store, y, mine[i]);
    if (strcmp(mine[i], theirs[i]) != 0 || !here || !there || strcmp(here, there) != 0) return false;
  }
  spfx_id below[32], again[32];
  size_t children = spfx_doc_children(a->store, x, below, 32);
  if (spfx_doc_children(b->store, y, again, 32) != children) return false;
  for (size_t i = 0; i < children && i < 32; i++) {
    if (below[i].value != again[i].value) return false;
    if (!same_object(a, (spfx_at){x.doc, below[i]}, b, (spfx_at){y.doc, again[i]})) return false;
  }
  return true;
}

// Whether the document's text loads as the tree that is in memory.
static bool reads_back(fixture *f, spfx_id doc, const char *after) {
  char *text = spfx_store_write(f->store, doc, NULL);
  fixture other;
  fixture_start(&other);
  spfx_id again = fixture_load(&other, "a.scene.toml", text);
  bool good = spfx_store_state(other.store, again) == SPFX_DOC_OK &&
              same_object(f, (spfx_at){doc, {0}}, &other, (spfx_at){again, {0}});
  if (!good) printf("--- after %s this does not read back (%s)\n%s", after, other.codes, text);
  fixture_stop(&other);
  spfx_store_free(f->store, text);
  return good;
}

static void random_edit(fixture *f, spfx_id doc, random_source *random) {
  static const char *const keys[] = {"note",         "zoom",          "window",
                                     "window.width", "window.icon",   "window.icon.size",
                                     "audio.volume", "a.b.c.d.e.f.l", "environment.ambient",
                                     "name",         "light.range",   "light.color",
                                     "body.mass"};
  static const char *const values[] = {NULL, "3", "\"#000000\"", "5.0"};
  static const char *const components[] = {"light", "window", "audio", "environment"};
  spfx_at at = {doc, {0}};
  if (random_below(random, 2)) {
    spfx_id below[32];
    size_t count = spfx_doc_children(f->store, at, below, 32);
    if (count) at.object = below[random_below(random, (uint32_t)count)];
  }
  const char *key = keys[random_below(random, sizeof(keys) / sizeof(keys[0]))];
  switch (random_below(random, 10)) {
  case 0: spfx_doc_add_component(f->store, at, components[random_below(random, 4)]); break;
  case 1: spfx_doc_remove_component(f->store, at, components[random_below(random, 4)]); break;
  case 2:
    if (at.object.value) spfx_doc_remove(f->store, at);
    break;
  case 3: spfx_doc_add(f->store, at, "entity", SPFX_DOC_FIRST); break;
  default: spfx_doc_set(f->store, at, key, values[random_below(random, 4)]); break;
  }
}

typedef struct tally {
  int merges, refused_merges, applied, undone;
} tally;

// One seed: edits, a diff applied to the changed document, undo, redo, and a reload with unsaved work.
static bool round_of(uint64_t seed, tally *count) {
  static page base, target, disk;
  random_source random = {seed * 2654435761u + 1};
  scene(&random, &base);
  scene(&random, &target);
  scene(&random, &disk);
  if (random_below(&random, 3) == 0) disk = base;
  fixture f;
  fixture_start(&f);
  spfx_id doc = fixture_load(&f, "a.scene.toml", base.text);
  bool good = spfx_store_state(f.store, doc) == SPFX_DOC_OK;
  if (!good) printf("The generator made a bad file (%s):\n%s", f.message, base.text);
  if (!good) goto out;

  // What a diff reports as done is the target itself.
  spfx_doc_edits edits;
  good = spfx_doc_diff(f.store, doc, target.text, strlen(target.text), &edits);
  if (!good) printf("No diff: %s\n%s--- to\n%s", f.message, base.text, target.text);
  if (!good) goto out;
  bool changed_first = random_below(&random, 2) == 0;
  for (int i = 0; changed_first && i < 4; i++) random_edit(&f, doc, &random);
  good = reads_back(&f, doc, "edits");
  size_t refused = spfx_doc_apply(f.store, edits.items, edits.count, "Apply", NULL, 0);
  spfx_doc_edits_free(&edits);
  good = good && reads_back(&f, doc, "apply");
  count->applied += !refused;

  for (int i = 0; good && i < 6; i++) {
    random_edit(&f, doc, &random);
    good = reads_back(&f, doc, "an edit");
  }
  int undone = 0;
  while (good && undone < (int)random_below(&random, 12) && spfx_doc_undo(f.store, doc)) {
    undone++;
    good = reads_back(&f, doc, "undo");
  }
  while (good && spfx_doc_redo(f.store, doc)) good = reads_back(&f, doc, "redo");
  count->undone += undone;

  if (good) {
    char *before = spfx_store_write(f.store, doc, NULL);
    int conflicts = spfx_store_reload(f.store, doc, disk.text, strlen(disk.text));
    count->merges++;
    count->refused_merges += conflicts < 0;
    good = reads_back(&f, doc, "reload");
    if (conflicts < 0) {
      char *after = spfx_store_write(f.store, doc, NULL);
      good = good && strcmp(before, after) == 0 && f.reports > 0;
      spfx_store_free(f.store, after);
    }
    spfx_store_free(f.store, before);
    // Whether or not the steps still apply after that, they leave a file that reads back.
    for (int i = 0; good && i < 5 && spfx_doc_undo_label(f.store, doc); i++) {
      spfx_doc_undo(f.store, doc);
      good = reads_back(&f, doc, "undo after reload");
    }
    while (good && spfx_doc_redo_label(f.store, doc)) {
      spfx_doc_redo(f.store, doc);
      good = reads_back(&f, doc, "redo after reload");
    }
  }
out:
  if (!good)
    printf("--- seed %llu\n--- base\n%s--- disk\n%s", (unsigned long long)seed, base.text, disk.text);
  fixture_stop(&f);
  return good;
}

TEST(reads_back_after_whatever_is_reported_done) {
  const char *asked = getenv("SPFX_TEST_SEEDS");
  uint64_t seeds = asked ? strtoull(asked, NULL, 10) : SEEDS;
  tally count = {0};
  bool good = true;
  for (uint64_t seed = 1; seed <= seeds && good; seed++) good = round_of(seed, &count);
  CHECK(good);
  // The refusals are the exception, or the property would say nothing.
  CHECK(count.applied > count.merges / 4);
  CHECK(count.undone > count.merges);
  CHECK(count.refused_merges * 50 < count.merges);
  if (asked)
    printf("%d merges, %d refused; %d diffs whole\n", count.merges, count.refused_merges, count.applied);
}
