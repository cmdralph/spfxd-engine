// Feeds arbitrary bytes to the reader of project files. Our scanner decides where keys and values are and
// tomlc17 what they mean, so for every file both accept they must agree on each of them. Writing what was
// read must give the same bytes, and reading that again the same tree.
#include "document/model.h"

#include <stdio.h>
#include <stdlib.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

#define REQUIRE(condition)                                                                                   \
  ((condition) ? (void)0 : (fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition), abort()))

static void count_report(void *user, const spfx_diag *diag) {
  REQUIRE(diag->code && diag->message && diag->message[0]);
  ++*(int *)user;
}

static bool is_open_table(toml_datum_t v) {
  return v.type == TOML_TABLE && !(v.flag & TOML_FLAG_INLINED);
}

// Checks every value tomlc17 found below a table against the entry of that key, and counts them.
static int compare_table(const doc_object *object, toml_datum_t table, const char *prefix) {
  int count = 0;
  for (int i = 0; i < table.u.tab.size; i++) {
    toml_datum_t v = table.u.tab.value[i];
    doc_text quoted = {0}, key = {0};
    doc_value_add_string(&quoted, (spfx_str){table.u.tab.key[i], (size_t)table.u.tab.len[i]});
    doc_text_add(&key, bas_str(prefix));
    REQUIRE(doc_key_normalize((spfx_str){quoted.ptr, quoted.len}, &key));
    if (is_open_table(v)) {
      doc_text_add(&key, SPFX_STR("."));
      count += compare_table(object, v, key.ptr);
    } else {
      int entry = doc_entry_find(object, key.ptr);
      REQUIRE(entry >= 0);
      // The same bytes read alone must be the same value.
      toml_result_t alone, wrapped = {.ok = true, .toptab = v};
      REQUIRE(doc_value_parse(object->entries.items[entry].value, &alone, NULL));
      toml_result_t value = {.ok = true, .toptab = doc_value_of(&alone)};
      REQUIRE(toml_equiv(&wrapped, &value));
      toml_free(alone);
      count++;
    }
    doc_text_free(&quoted);
    doc_text_free(&key);
  }
  return count;
}

static void compare_with_tomlc17(const doc_object *object) {
  doc_text lines = {0};
  int values = 0;
  for (int i = 0; i < object->entries.count; i++) {
    doc_entry_write(&object->entries.items[i], &lines);
    values += object->entries.items[i].value.ptr != NULL;
  }
  toml_result_t parsed = toml_parse(lines.ptr ? lines.ptr : "", (int)lines.len);
  REQUIRE(parsed.ok);
  REQUIRE(compare_table(object, parsed.toptab, "") == values);
  toml_free(parsed);
  doc_text_free(&lines);
}

static void check_same_tree(const doc_tree *a, const doc_tree *b) {
  const doc_object *x = &a->root, *y = &b->root;
  for (; x && y; x = doc_next(x), y = doc_next(y)) {
    REQUIRE(x->id.value == y->id.value && x->entries.count == y->entries.count);
    REQUIRE(x->parent == &a->root ? y->parent == &b->root
                                  : !x->parent || x->parent->id.value == y->parent->id.value);
    for (int i = 0; i < x->entries.count; i++) {
      REQUIRE(bas_str_eq(x->entries.items[i].key, y->entries.items[i].key));
      REQUIRE(bas_str_eq(x->entries.items[i].value, y->entries.items[i].value));
    }
  }
  REQUIRE(!x && !y);
}

static void check_pieces(const doc_context *context, const doc_tree *tree) {
  char why[DOC_WHY_SIZE];
  int left = 8; // Enough for any mistake, and it keeps long files quick.
  for (const doc_object *o = doc_next(&tree->root); o && left--; o = doc_next(o)) {
    doc_text lines = {0};
    doc_object_write(o, &lines);
    doc_object *again = doc_object_parse(context, tree, (spfx_str){lines.ptr, lines.len}, why);
    REQUIRE(again && again->id.value == o->id.value && again->entries.count == o->entries.count);
    doc_object_free(tree, again);
    for (int i = 0; i < o->entries.count && i < 8; i++) {
      doc_entry entry;
      lines.len = 0;
      doc_entry_write(&o->entries.items[i], &lines);
      REQUIRE(doc_entry_parse(context, tree, o, i, o->entries.items[i].key.ptr,
                              (spfx_str){lines.ptr, lines.len}, &entry, why));
      REQUIRE(bas_str_eq(entry.value, o->entries.items[i].value));
      doc_entry_free(tree, &entry);
    }
    doc_text_free(&lines);
  }
}

static void read_file(const char *path, const uint8_t *data, size_t size) {
  int reports = 0;
  doc_context context = {.diag = {count_report, &reports}};
  doc_tree *tree = doc_parse(&context, path, (spfx_id){1}, data, size);
  if (!tree) {
    REQUIRE(reports > 0);
    return;
  }
  REQUIRE(tree->type && tree->id.value);
  if (tree->state == SPFX_DOC_OK) {
    doc_text out = {0};
    doc_tree_write(tree, &out);
    if (!tree->altered) REQUIRE(out.len == size && (!size || !memcmp(out.ptr, data, size)));
    int again_reports = 0;
    doc_context quiet = {.diag = {count_report, &again_reports}, .quiet = true};
    doc_tree *again = doc_parse(&quiet, path, (spfx_id){1}, out.ptr, out.len);
    REQUIRE(again && again->state == SPFX_DOC_OK && !again->altered && !again_reports);
    check_same_tree(tree, again);
    doc_tree_free(again);
    doc_text_free(&out);
    if (!tree->script) {
      for (const doc_object *o = &tree->root; o; o = doc_next(o)) compare_with_tomlc17(o);
      check_pieces(&quiet, tree);
    }
  } else {
    REQUIRE(reports > 0);
  }
  doc_tree_free(tree);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  read_file("fuzz.scene.toml", data, size);
  read_file("fuzz.luau", data, size);

  char text[256];
  spfx_ref ref;
  size_t len = BAS_MIN(size, sizeof(text) - 1);
  if (len) memcpy(text, data, len);
  text[len] = 0;
  if (spfx_ref_parse(text, &ref)) {
    char again[256];
    const char *hint = strchr(text, ' ');
    size_t needed = spfx_ref_format(&ref, hint ? hint + 1 : NULL, again, sizeof(again));
    REQUIRE(needed <= strlen(text) && !strncmp(again, text, needed));
  }
  return 0;
}
