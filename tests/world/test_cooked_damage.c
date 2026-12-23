// Hostile scene files: one crafted file for every check and limit of docs/modules/world.md section 15, files
// cut short at every length, and thousands with random damage.
#include "test.h"
#include "world/cooked_fixture.h"

#include <stdlib.h>
#include <time.h>

typedef struct heard {
  int count, errors;
  char first_code[32], first[1024], last_code[32];
} heard;

static void hear(void *user, const spfx_diag *diag) {
  heard *h = user;
  if (!h->count++) {
    snprintf(h->first_code, sizeof(h->first_code), "%s", diag->code);
    snprintf(h->first, sizeof(h->first), "%s", diag->message);
  }
  h->errors += diag->severity == SPFX_ERROR;
  snprintf(h->last_code, sizeof(h->last_code), "%s", diag->code);
}

// ---- Taking a file apart ----

// The sections of a cooked file, to be changed one at a time and put together again with a correct table.
typedef struct parts {
  unsigned char *data[CKD_SECTIONS];
  uint32_t size[CKD_SECTIONS], count[CKD_SECTIONS];
} parts;

// Where things are in the fixture's file. Types are sorted by name, and `cache` is not written.
enum { TYPE_COIN, TYPE_KITCHEN, TYPE_PATROL };
enum { FIELD_TARGET = 0, FIELD_LIVES = 9, FIELD_MODE = 13, FIELD_LABEL = 14, FIELD_ON = 16 };
enum { ENTITY_HERO, ENTITY_HAND, ENTITY_RING, ENTITY_LAMP };
enum { COIN_COLUMN = 0, KITCHEN_COLUMN = 16, KITCHEN_ROWS = KITCHEN_COLUMN + 16 };

static uint32_t get(const unsigned char *p) {
  uint32_t v;
  memcpy(&v, p, 4);
  return v;
}

static void put(parts *p, int section, uint32_t at, uint32_t value) {
  memcpy(p->data[section] + at, &value, 4);
}

static void resize(parts *p, int section, uint32_t size) {
  unsigned char *grown = realloc(p->data[section], size ? size : 1);
  if (!grown) abort();
  if (size > p->size[section]) memset(grown + p->size[section], 0, size - p->size[section]);
  p->data[section] = grown;
  p->size[section] = size;
}

// Adds a text to the file and returns its offset.
static uint32_t add_text(parts *p, const char *text, uint32_t len) {
  uint32_t at = p->size[CKD_STRS];
  resize(p, CKD_STRS, at + len + 1);
  memcpy(p->data[CKD_STRS] + at, text, len);
  p->count[CKD_STRS]++;
  return at;
}

static parts take_apart(spfx_bytes blob) {
  parts p = {0};
  for (int s = 0; s < CKD_SECTIONS; s++) {
    const unsigned char *entry = (const unsigned char *)blob.ptr + CKD_HEADER_SIZE + s * CKD_SECTION_SIZE;
    resize(&p, s, get(entry + 8));
    memcpy(p.data[s], (const unsigned char *)blob.ptr + get(entry + 4), p.size[s]);
    p.count[s] = get(entry + 12);
  }
  return p;
}

static void free_parts(parts *p) {
  for (int s = 0; s < CKD_SECTIONS; s++) free(p->data[s]);
}

// An exact-size heap block, so that the address sanitizer sees reads past the end.
static unsigned char *assemble(const parts *p, size_t *size) {
  uint32_t total = CKD_HEADER_SIZE + CKD_SECTIONS * CKD_SECTION_SIZE, at = total;
  for (int s = 0; s < CKD_SECTIONS; s++) total += (p->size[s] + 3) & ~3u;
  unsigned char *blob = calloc(1, total);
  if (!blob) abort();
  const uint32_t header[8] = {CKD_MAGIC, CKD_FORMAT | CKD_KIND_SCENE << 16, total, CKD_SECTIONS, 42};
  memcpy(blob, header, sizeof(header));
  for (int s = 0; s < CKD_SECTIONS; s++) {
    const uint32_t entry[4] = {ckd_tags[s], at, p->size[s], p->count[s]};
    memcpy(blob + CKD_HEADER_SIZE + s * CKD_SECTION_SIZE, entry, sizeof(entry));
    memcpy(blob + at, p->data[s], p->size[s]);
    at += (p->size[s] + 3) & ~3u;
  }
  *size = total;
  return blob;
}

static spfx_registry *make_registry(void) {
  spfx_registry *registry = spfx_registry_create((spfx_allocator){0}, (spfx_diag_sink){0});
  fixture_declare(registry);
  return registry;
}

static spfx_bytes fixture_blob(void) {
  spfx_world *w = spfx_world_create(NULL);
  fixture_declare(spfx_world_registry(w));
  fixture_fill(w);
  spfx_bytes blob = spfx_cook(w, (spfx_entity){0}, (spfx_id){42}, (spfx_allocator){0});
  spfx_world_destroy(w);
  return blob;
}

static heard try_load(const spfx_registry *registry, const void *data, size_t size, spfx_prefab **out) {
  heard log = {0};
  spfx_prefab *prefab = spfx_prefab_load(registry, (spfx_bytes){data, size}, (spfx_diag_sink){hear, &log});
  if (out)
    *out = prefab;
  else
    spfx_prefab_destroy(prefab);
  // Refused with exactly one error, or accepted with none.
  if (prefab ? log.errors != 0 : log.errors != 1) test_fail(__FILE__, __LINE__, "%d errors", log.errors);
  return log;
}

// ---- Files that must be refused ----

typedef struct damage {
  const char *name;
  void (*edit)(parts *p);                          // Changes a section, or
  void (*patch)(unsigned char *blob, size_t size); // the finished file.
  const char *code, *text;                         // What the error must say.
} damage;

static void patch_u32(unsigned char *blob, uint32_t at, uint32_t value) {
  memcpy(blob + at, &value, 4);
}
static uint32_t table(int section, int field) {
  return CKD_HEADER_SIZE + (uint32_t)section * CKD_SECTION_SIZE + (uint32_t)field * 4;
}

#define PATCH(name, ...)                                                                                     \
  static void name(unsigned char *blob, size_t size) {                                                       \
    (void)size;                                                                                              \
    __VA_ARGS__;                                                                                             \
  }
#define EDIT(name, ...)                                                                                      \
  static void name(parts *p) {                                                                               \
    __VA_ARGS__;                                                                                             \
  }

PATCH(bad_magic, blob[0] = 'X')
PATCH(newer_format, blob[4] = 2)
PATCH(format_zero, blob[4] = 0)
PATCH(save_kind, blob[6] = CKD_KIND_SAVE)
PATCH(unknown_kind, blob[6] = 9)
PATCH(total_too_large, patch_u32(blob, 8, (uint32_t)size + 1))
PATCH(total_too_small, patch_u32(blob, 8, (uint32_t)size - 1))
PATCH(header_not_empty, blob[24] = 1)
PATCH(nine_sections, patch_u32(blob, 12, 9))
PATCH(unknown_section, patch_u32(blob, table(CKD_VALS, 0), CKD_TAG('N', 'E', 'W', '!')))
PATCH(tomb_section, patch_u32(blob, table(CKD_VALS, 0), CKD_TAG('T', 'O', 'M', 'B')))
PATCH(section_twice, patch_u32(blob, table(CKD_VALS, 0), ckd_tags[CKD_TYPE]))
PATCH(section_missing, patch_u32(blob, 12, CKD_SECTIONS - 1))
PATCH(section_past_end, patch_u32(blob, table(CKD_COMP, 2), (uint32_t)size))
PATCH(section_wraps, patch_u32(blob, table(CKD_COMP, 2), 0xffffffffu))
PATCH(section_in_table, patch_u32(blob, table(CKD_STRS, 1), CKD_HEADER_SIZE))
PATCH(sections_overlap, patch_u32(blob, table(CKD_TYPE, 1), get(blob + table(CKD_FLDS, 1)) - 4))
PATCH(count_wraps, patch_u32(blob, table(CKD_FLDS, 3), 0xffffffffu))

EDIT(count_too_small, p->count[CKD_ENTS]--)
EDIT(no_text, resize(p, CKD_STRS, 0))
EDIT(text_not_empty_first, p->data[CKD_STRS][0] = 'x')
EDIT(text_not_terminated, p->data[CKD_STRS][p->size[CKD_STRS] - 1] = 'x')
EDIT(text_not_utf8, p->data[CKD_STRS][1] = 0xff)
EDIT(text_count, p->count[CKD_STRS]++)
EDIT(name_past_text, put(p, CKD_TYPE, 0, p->size[CKD_STRS]))
EDIT(name_inside_text, put(p, CKD_TYPE, 0, 2))
EDIT(name_empty, put(p, CKD_TYPE, 0, 0))
static void name_too_long(parts *p) {
  char name[256];
  memset(name, 'n', sizeof(name));
  put(p, CKD_FLDS, 0, add_text(p, name, sizeof(name)));
}
EDIT(name_with_control, put(p, CKD_TYPE, 0, add_text(p, "co\nin", 5)))
EDIT(name_with_delete, put(p, CKD_VALS, 0, add_text(p, "slow\x7f", 5)))
EDIT(type_reserved, put(p, CKD_TYPE, 20, 1))
EDIT(type_twice, put(p, CKD_TYPE, TYPE_KITCHEN * 24, get(p->data[CKD_TYPE])))
EDIT(row_too_large, put(p, CKD_TYPE, TYPE_KITCHEN * 24 + 8, SPFX_MAX_COMPONENT_SIZE + 1))
EDIT(too_many_fields, put(p, CKD_TYPE, TYPE_KITCHEN * 24 + 16, CKD_MAX_FIELDS + 1))
EDIT(fields_past_end, put(p, CKD_TYPE, TYPE_PATROL * 24 + 16, 2))
EDIT(fields_shared, put(p, CKD_TYPE, TYPE_PATROL * 24 + 12, 0))
EDIT(fields_left_over, resize(p, CKD_FLDS, p->size[CKD_FLDS] + 24); p->count[CKD_FLDS]++)
EDIT(values_left_over, resize(p, CKD_VALS, p->size[CKD_VALS] + 8); p->count[CKD_VALS]++)
EDIT(field_twice, put(p, CKD_FLDS, 24, get(p->data[CKD_FLDS])))
EDIT(kind_zero, p->data[CKD_FLDS][4] = 0)
EDIT(kind_unknown, p->data[CKD_FLDS][4] = SPFX_KIND_ASSET + 1)
EDIT(kind_size, put(p, CKD_FLDS, FIELD_LIVES * 24 + 12, 8))
EDIT(text_size_zero, put(p, CKD_FLDS, FIELD_LABEL * 24 + 12, 0))
EDIT(field_reserved, p->data[CKD_FLDS][5] = 1)
EDIT(field_count_zero, p->data[CKD_FLDS][6] = 0)
EDIT(field_outside, put(p, CKD_FLDS, FIELD_LIVES * 24 + 8, sizeof(kitchen) - 3))
EDIT(field_offset_wraps, put(p, CKD_FLDS, FIELD_LIVES * 24 + 8, 0xfffffffeu))
EDIT(array_outside, p->data[CKD_FLDS][FIELD_LIVES * 24 + 7] = 0xff)
EDIT(text_size_huge, put(p, CKD_FLDS, FIELD_LABEL * 24 + 12, 0xffffffffu))
EDIT(too_many_values, put(p, CKD_FLDS, FIELD_MODE * 24 + 20, CKD_MAX_VALUES + 1))
EDIT(values_past_end, put(p, CKD_FLDS, FIELD_MODE * 24 + 20, 200))
EDIT(values_elsewhere, put(p, CKD_FLDS, FIELD_MODE * 24 + 16, 1))
EDIT(values_on_a_number, put(p, CKD_FLDS, FIELD_LIVES * 24 + 20, 1))
EDIT(value_name, put(p, CKD_VALS, 0, 0xffffffffu))
static void too_many_types(parts *p) {
  p->count[CKD_TYPE] = SPFX_MAX_TYPES + 1;
  resize(p, CKD_TYPE, p->count[CKD_TYPE] * CKD_TYPE_SIZE);
}

EDIT(own_parent, put(p, CKD_ENTS, ENTITY_HAND * 56, ENTITY_HAND + 1))
EDIT(later_parent, put(p, CKD_ENTS, 0, 0xffffffffu))
EDIT(entity_name, put(p, CKD_ENTS, 4, 0xffffffffu))
EDIT(id_twice, put(p, CKD_ENTS, ENTITY_HAND * 56 + 8, 100))
static void too_many_entities(parts *p) {
  p->count[CKD_ENTS] = CKD_MAX_ENTITIES + 1;
  resize(p, CKD_ENTS, p->count[CKD_ENTS] * CKD_ENTITY_SIZE);
}
static void too_deep(parts *p) {
  p->count[CKD_ENTS] = SPFX_MAX_DEPTH + 1;
  resize(p, CKD_ENTS, p->count[CKD_ENTS] * CKD_ENTITY_SIZE);
  for (uint32_t i = 0; i < p->count[CKD_ENTS]; i++) put(p, CKD_ENTS, i * 56, i);
}
static void too_much_name_text(parts *p) {
  // A megabyte of name shared by 257 entities: small to store, large to use.
  uint32_t len = 1 << 20;
  char *name = malloc(len);
  if (!name) abort();
  memset(name, 'n', len);
  uint32_t at = add_text(p, name, len);
  free(name);
  p->count[CKD_ENTS] = 257;
  resize(p, CKD_ENTS, 257 * CKD_ENTITY_SIZE);
  for (uint32_t i = 0; i < 257; i++) put(p, CKD_ENTS, i * 56, 0), put(p, CKD_ENTS, i * 56 + 4, at);
}

EDIT(column_type, put(p, CKD_COMP, COIN_COLUMN, 3))
EDIT(columns_out_of_order, put(p, CKD_COMP, KITCHEN_COLUMN, TYPE_COIN))
EDIT(column_too_long, put(p, CKD_COMP, KITCHEN_COLUMN + 4, 3))
EDIT(column_rows_wrap, put(p, CKD_COMP, KITCHEN_COLUMN + 4, 0x40000000u))
EDIT(column_cut, p->count[CKD_COMP]++)
EDIT(column_left_over, p->count[CKD_COMP]--)
EDIT(column_entity_unknown, put(p, CKD_COMP, KITCHEN_COLUMN + 12, 4))
EDIT(column_entity_twice, put(p, CKD_COMP, KITCHEN_COLUMN + 12, ENTITY_HERO))
EDIT(column_entities_descend, put(p, CKD_COMP, KITCHEN_COLUMN + 8, ENTITY_LAMP);
     put(p, CKD_COMP, KITCHEN_COLUMN + 12, ENTITY_HERO))
EDIT(transform_column, put(p, CKD_TYPE, 0, add_text(p, "transform", 9)))

static const damage damages[] = {
    {"magic", NULL, bad_magic, "cooked.damaged", "does not start"},
    {"newer format", NULL, newer_format, "cooked.newer", "newer version"},
    {"format 0", NULL, format_zero, "cooked.damaged", "format number"},
    {"save", NULL, save_kind, "cooked.kind", "saved game"},
    {"unknown kind", NULL, unknown_kind, "cooked.damaged", "unknown kind"},
    {"total too large", NULL, total_too_large, "cooked.damaged", "should have"},
    {"total too small", NULL, total_too_small, "cooked.damaged", "should have"},
    {"header not empty", NULL, header_not_empty, "cooked.damaged", "header is not empty"},
    {"nine sections", NULL, nine_sections, "cooked.damaged", "lists 9 sections"},
    {"unknown section", NULL, unknown_section, "cooked.newer", "newer version"},
    {"tomb section", NULL, tomb_section, "cooked.damaged", "only saved games"},
    {"section twice", NULL, section_twice, "cooked.damaged", "two type sections"},
    {"section missing", NULL, section_missing, "cooked.damaged", "component section is missing"},
    {"section past the end", NULL, section_past_end, "cooked.damaged", "outside the file"},
    {"section size wraps", NULL, section_wraps, "cooked.damaged", "outside the file"},
    {"section in the table", NULL, section_in_table, "cooked.damaged", "outside the file"},
    {"sections overlap", NULL, sections_overlap, "cooked.damaged", "overlap"},
    {"count wraps", NULL, count_wraps, "cooked.damaged", "does not fit its count"},
    {"count too small", count_too_small, NULL, "cooked.damaged", "does not fit its count"},
    {"no text", no_text, NULL, "cooked.damaged", "not terminated"},
    {"offset 0 not empty", text_not_empty_first, NULL, "cooked.damaged", "not terminated"},
    {"text not terminated", text_not_terminated, NULL, "cooked.damaged", "not terminated"},
    {"text not UTF-8", text_not_utf8, NULL, "cooked.damaged", "UTF-8"},
    {"text count", text_count, NULL, "cooked.damaged", "promises"},
    {"name past the text", name_past_text, NULL, "cooked.damaged", "no text starts"},
    {"name inside a text", name_inside_text, NULL, "cooked.damaged", "no text starts"},
    {"empty name", name_empty, NULL, "cooked.damaged", "empty, too long"},
    {"long name", name_too_long, NULL, "cooked.damaged", "empty, too long"},
    {"line break in a name", name_with_control, NULL, "cooked.damaged", "not plain text"},
    {"delete in a name", name_with_delete, NULL, "cooked.damaged", "not plain text"},
    {"type reserved", type_reserved, NULL, "cooked.damaged", "is broken"},
    {"type twice", type_twice, NULL, "cooked.damaged", "is there twice"},
    {"row too large", row_too_large, NULL, "cooked.too-big", "4097 bytes"},
    {"too many fields", too_many_fields, NULL, "cooked.too-big", "257 fields"},
    {"too many types", too_many_types, NULL, "cooked.too-big", "4097 types"},
    {"fields past the end", fields_past_end, NULL, "cooked.damaged", "not where they should be"},
    {"fields shared", fields_shared, NULL, "cooked.damaged", "not where they should be"},
    {"fields left over", fields_left_over, NULL, "cooked.damaged", "belong to no type"},
    {"values left over", values_left_over, NULL, "cooked.damaged", "belong to no type"},
    {"field twice", field_twice, NULL, "cooked.damaged", "two fields called"},
    {"kind 0", kind_zero, NULL, "cooked.damaged", "unknown kind"},
    {"field kind", kind_unknown, NULL, "cooked.damaged", "unknown kind"},
    {"size of a kind", kind_size, NULL, "cooked.damaged", "wrong size"},
    {"text of size 0", text_size_zero, NULL, "cooked.damaged", "wrong size"},
    {"field reserved", field_reserved, NULL, "cooked.damaged", "is broken"},
    {"field count 0", field_count_zero, NULL, "cooked.damaged", "is broken"},
    {"field outside", field_outside, NULL, "cooked.damaged", "lies outside"},
    {"field offset wraps", field_offset_wraps, NULL, "cooked.damaged", "lies outside"},
    {"array outside", array_outside, NULL, "cooked.damaged", "lies outside"},
    {"huge text field", text_size_huge, NULL, "cooked.damaged", "lies outside"},
    {"too many values", too_many_values, NULL, "cooked.too-big", "257 choices"},
    {"values past the end", values_past_end, NULL, "cooked.damaged", "not where they should be"},
    {"values elsewhere", values_elsewhere, NULL, "cooked.damaged", "not where they should be"},
    {"values on a number", values_on_a_number, NULL, "cooked.damaged", "is not one"},
    {"value name", value_name, NULL, "cooked.damaged", "no text starts"},
    {"own parent", own_parent, NULL, "cooked.damaged", "before its parent"},
    {"later parent", later_parent, NULL, "cooked.damaged", "before its parent"},
    {"entity name", entity_name, NULL, "cooked.damaged", "no text starts"},
    {"id twice", id_twice, NULL, "cooked.damaged", "two entities have the id"},
    {"too many entities", too_many_entities, NULL, "cooked.too-big", "1048577 entities"},
    {"too deep", too_deep, NULL, "cooked.too-big", "levels deep"},
    {"names add up", too_much_name_text, NULL, "cooked.too-big", "names"},
    {"column type", column_type, NULL, "cooked.damaged", "unknown type"},
    {"columns out of order", columns_out_of_order, NULL, "cooked.damaged", "lists are out of order"},
    {"column too long", column_too_long, NULL, "cooked.damaged", "longer than the file"},
    {"column rows wrap", column_rows_wrap, NULL, "cooked.damaged", "longer than the file"},
    {"column cut", column_cut, NULL, "cooked.damaged", "ends inside a component list"},
    {"column left over", column_left_over, NULL, "cooked.damaged", "after its last component list"},
    {"column entity unknown", column_entity_unknown, NULL, "cooked.damaged", "which is not there"},
    {"column entity twice", column_entity_twice, NULL, "cooked.damaged", "are out of order"},
    {"column entities descend", column_entities_descend, NULL, "cooked.damaged", "are out of order"},
    {"transform column", transform_column, NULL, "cooked.damaged", "transforms as components"},
};

TEST(cooked_damage_is_refused) {
  spfx_registry *registry = make_registry();
  spfx_bytes good = fixture_blob();
  size_t size;
  parts p = take_apart(good);
  unsigned char *blob = assemble(&p, &size);
  CHECK(size == good.len && !memcmp(blob, good.ptr, size)); // The builder itself is right.
  free(blob);
  free_parts(&p);
  for (int i = 0; i < BAS_COUNT(damages); i++) {
    const damage *d = &damages[i];
    p = take_apart(good);
    if (d->edit) d->edit(&p);
    blob = assemble(&p, &size);
    if (d->patch) d->patch(blob, size);
    spfx_prefab *prefab;
    heard log = try_load(registry, blob, size, &prefab);
    if (prefab || strcmp(log.first_code, d->code) != 0 || !strstr(log.first, d->text))
      test_fail(__FILE__, __LINE__, "%s: %s, %s: %s", d->name, prefab ? "loaded" : "refused", log.first_code,
                log.first);
    spfx_prefab_destroy(prefab);
    free(blob);
    free_parts(&p);
  }
  spfx_cooked_free((spfx_allocator){0}, good);
  spfx_registry_destroy(registry);
}

TEST(cooked_size_limits) {
  spfx_registry *registry = make_registry();
  // Only the header may be read of a file that is too large, so there needs to be no more of it.
  uint32_t header[8] = {CKD_MAGIC, CKD_FORMAT | CKD_KIND_SCENE << 16, (uint32_t)CKD_MAX_BYTES + 4, 6};
  heard log = try_load(registry, header, (size_t)CKD_MAX_BYTES + 4, NULL);
  CHECK_STR(log.first_code, "cooked.too-big");
  try_load(registry, NULL, 0, NULL);

  // Few bytes in the file, far too many after conversion: the type was a tag and is large now.
  static unsigned char defaults[SPFX_MAX_COMPONENT_SIZE];
  spfx_registry_declare(registry, &(spfx_type_info){.name = "coin", .size = sizeof(defaults), .align = 1});
  spfx_bytes good = fixture_blob();
  parts p = take_apart(good);
  const uint32_t rows = (uint32_t)(CKD_MAX_DATA / SPFX_MAX_COMPONENT_SIZE) + 1;
  p.count[CKD_ENTS] = rows;
  resize(&p, CKD_ENTS, rows * CKD_ENTITY_SIZE);
  p.count[CKD_COMP] = 1;
  resize(&p, CKD_COMP, 8 + rows * 4);
  put(&p, CKD_COMP, 0, TYPE_COIN);
  put(&p, CKD_COMP, 4, rows);
  for (uint32_t i = 0; i < rows; i++) put(&p, CKD_COMP, 8 + i * 4, i);
  size_t size;
  unsigned char *blob = assemble(&p, &size);
  log = try_load(registry, blob, size, NULL);
  CHECK_STR(log.first_code, "cooked.too-big");
  CHECK(strstr(log.first, "512 MiB"));
  free(blob);
  free_parts(&p);
  spfx_cooked_free((spfx_allocator){0}, good);
  spfx_registry_destroy(registry);
}

// Loading is not the only place the limit is met: a type may grow while a prefab is kept.
TEST(a_prefab_that_no_longer_fits_places_nothing) {
  spfx_registry *registry = make_registry();
  heard log = {0};
  spfx_world *w = spfx_world_create(&(spfx_world_desc){.registry = registry, .diag = {hear, &log}});
  spfx_type coin = spfx_type_named(w, "coin");
  const uint32_t rows = (uint32_t)(CKD_MAX_DATA / SPFX_MAX_COMPONENT_SIZE) + 1;
  for (uint32_t i = 0; i < rows; i++) spfx_spawn(w, &(spfx_spawn_desc){.tags = {coin}});
  spfx_bytes blob = spfx_cook(w, (spfx_entity){0}, (spfx_id){42}, (spfx_allocator){0});
  spfx_prefab *prefab = spfx_prefab_load(registry, blob, (spfx_diag_sink){hear, &log});
  CHECK(prefab != NULL);
  spfx_world_clear(w);
  spfx_entity kept = spfx_spawn(w, NULL);
  static unsigned char defaults[SPFX_MAX_COMPONENT_SIZE];
  spfx_registry_declare(registry, &(spfx_type_info){.name = "coin", .size = sizeof(defaults), .align = 1});
  CHECK(!spfx_instantiate(w, prefab, NULL).id);
  CHECK_INT(log.errors, 1);
  CHECK_STR(log.first_code, "cooked.too-big");
  CHECK_INT(spfx_count(w, SPFX_TYPE_TRANSFORM), 1);
  CHECK_INT(spfx_count(w, coin), 0);
  CHECK(spfx_first_child(w, (spfx_entity){0}).id == kept.id && !spfx_next_sibling(w, kept).id);
  spfx_prefab_destroy(prefab);
  spfx_cooked_free((spfx_allocator){0}, blob);
  spfx_world_destroy(w);
  spfx_registry_destroy(registry);
}

static double seconds_to_load(spfx_registry *registry, const void *data, size_t size) {
  clock_t start = clock();
  try_load(registry, data, size, NULL);
  return (double)(clock() - start) / CLOCKS_PER_SEC;
}

// Every bad value is counted, and only the first few are put into words.
TEST(a_long_name_is_not_read_through_for_every_bad_value) {
  spfx_registry *registry = make_registry();
  enum { LINKS = 500, NAME = 8 << 20 };
  const spfx_field_info links = {.name = "links", .kind = SPFX_KIND_ENTITY, .count = LINKS};
  spfx_type type =
      spfx_registry_declare(registry, &(spfx_type_info){.name = "links", .fields = &links, .field_count = 1});
  spfx_world *w = spfx_world_create(&(spfx_world_desc){.registry = registry});
  char *name = malloc(NAME + 1);
  if (!name) abort();
  memset(name, 'n', NAME);
  name[NAME] = 0;
  spfx_add(w, spfx_spawn(w, &(spfx_spawn_desc){.name = name}), type, NULL);
  spfx_bytes good = spfx_cook(w, (spfx_entity){0}, (spfx_id){42}, (spfx_allocator){0});
  parts p = take_apart(good);
  CHECK_INT(p.size[CKD_COMP], 8 + 4 + LINKS * 8);
  memset(p.data[CKD_COMP] + 8 + 4, 0xff, LINKS * 8); // None of them is an entity of the file.
  size_t size;
  unsigned char *blob = assemble(&p, &size);
  double plain = seconds_to_load(registry, good.ptr, good.len);
  double bad = seconds_to_load(registry, blob, size);
  CHECK(bad < plain * 4 + 0.2);
  free(blob);
  free(name);
  free_parts(&p);
  spfx_cooked_free((spfx_allocator){0}, good);
  spfx_world_destroy(w);
  spfx_registry_destroy(registry);
}

// Ids picked to fall together in a map that uses the public hash: the low 21 bits of bas_hash_u64 below 2048.
static uint64_t crowded_id(uint64_t *from) {
  while ((bas_hash_u64(++*from) & 0x1fffff) >= 2048) {
  }
  return *from;
}

// The seconds a scene of `count` entities takes to load and to place.
static double seconds_with_ids(spfx_registry *registry, uint32_t count, bool crowded) {
  spfx_world *w = spfx_world_create(&(spfx_world_desc){.registry = registry});
  uint64_t from = 0;
  for (uint32_t i = 0; i < count; i++)
    spfx_spawn(w, &(spfx_spawn_desc){.stable_id = {crowded ? crowded_id(&from) : i + 1u}});
  spfx_bytes blob = spfx_cook(w, (spfx_entity){0}, (spfx_id){42}, (spfx_allocator){0});
  spfx_world_clear(w);
  clock_t start = clock();
  spfx_prefab *prefab = spfx_prefab_load(registry, blob, (spfx_diag_sink){0});
  CHECK(spfx_instantiate(w, prefab, NULL).id != 0);
  double seconds = (double)(clock() - start) / CLOCKS_PER_SEC;
  spfx_prefab_destroy(prefab);
  spfx_cooked_free((spfx_allocator){0}, blob);
  spfx_world_destroy(w);
  return seconds;
}

// A stranger's file may choose its ids. Without a secret in each map these took 0.3 s, and 50,000 took 5 s.
TEST(ids_chosen_to_collide_load_about_as_fast_as_any) {
  spfx_registry *registry = make_registry();
  double plain = seconds_with_ids(registry, 12500, false);
  double crowded = seconds_with_ids(registry, 12500, true);
  CHECK(crowded < plain * 8 + 0.25);
  spfx_registry_destroy(registry);
}

// ---- Bad values in a good structure ----

TEST(cooked_bad_values_take_the_default) {
  spfx_registry *registry = make_registry();
  spfx_bytes good = fixture_blob();
  parts p = take_apart(good);
  unsigned char *hero = p.data[CKD_COMP] + KITCHEN_ROWS;
  const float nan_value = NAN, infinite = INFINITY;
  memcpy(p.data[CKD_ENTS] + ENTITY_LAMP * 56 + 16, &nan_value, 4);
  memcpy(p.data[CKD_ENTS] + ENTITY_LAMP * 56 + 40, &infinite, 4);
  put(&p, CKD_ENTS, ENTITY_LAMP * 56 + 52,
      0xfffffffeu); // Unknown flags are dropped; "off" is not among them.
  put(&p, CKD_ENTS, ENTITY_HAND * 56 + 4, add_text(&p, "a/b", 3));
  hero[offsetof(kitchen, on)] = 7;
  hero[offsetof(kitchen, state)] = 1;
  memcpy(hero + offsetof(kitchen, heat), &nan_value, 4);
  memset(hero + offsetof(kitchen, label), 'x', 12);
  hero[offsetof(kitchen, target)] = 5; // One past the last entity.
  memset(hero + offsetof(kitchen, on) + 1, 0xaa, sizeof(kitchen) - offsetof(kitchen, on) - 1);
  size_t size;
  unsigned char *blob = assemble(&p, &size);
  spfx_prefab *prefab;
  heard log = try_load(registry, blob, size, &prefab);
  CHECK(prefab != NULL);
  CHECK_INT(log.count, 5); // Position, name, scale, one for the type, and the reference.

  spfx_world *w = spfx_world_create(&(spfx_world_desc){.registry = registry, .diag = {hear, &log}});
  spfx_entity e = spfx_instantiate(w, prefab, NULL), lamp = spfx_find(w, (spfx_entity){0}, "Lamp");
  const kitchen *k = spfx_get(w, e, spfx_type_named(w, "kitchen"));
  CHECK(k != NULL);
  if (k) {
    CHECK(!k->on && k->state == 5 && k->heat == 0 && !k->target.id);
    CHECK_STR(k->label, "xxxxxxxxxxx");
    CHECK_NEAR(k->number, 0.1, 0); // The good values around them stay.
    const unsigned char *bytes = (const unsigned char *)k;
    for (size_t i = offsetof(kitchen, on) + 1; i < sizeof(kitchen); i++) CHECK_INT(bytes[i], 0);
  }
  CHECK_STR(spfx_entity_name(w, spfx_first_child(w, e)), "");
  const spfx_transform *t = spfx_transform_get(w, lamp);
  CHECK(t && t->position.x == 0 && t->scale.x == 1 && t->scale.y == 0);
  CHECK(spfx_active(w, lamp));
  spfx_world_destroy(w);
  spfx_prefab_destroy(prefab);
  free(blob);
  free_parts(&p);
  spfx_cooked_free((spfx_allocator){0}, good);
  spfx_registry_destroy(registry);
}

TEST(cooked_warnings_have_an_end) {
  spfx_registry *registry = make_registry();
  spfx_bytes good = fixture_blob();
  parts p = take_apart(good);
  const float nan_value = NAN;
  p.count[CKD_ENTS] = 5000;
  resize(&p, CKD_ENTS, 5000 * CKD_ENTITY_SIZE);
  for (uint32_t i = 0; i < 5000; i++) memcpy(p.data[CKD_ENTS] + i * 56 + 16, &nan_value, 4);
  size_t size;
  unsigned char *blob = assemble(&p, &size);
  heard log = try_load(registry, blob, size, NULL);
  CHECK_INT(log.errors, 0);
  CHECK(log.count > 1 && log.count < 50);
  CHECK_STR(log.last_code, "cooked.more");
  free(blob);
  free_parts(&p);
  spfx_cooked_free((spfx_allocator){0}, good);
  spfx_registry_destroy(registry);
}

// ---- Systematic damage ----

TEST(cooked_cut_short_at_every_length) {
  spfx_registry *registry = make_registry();
  spfx_bytes good = fixture_blob();
  for (size_t size = 0; size < good.len; size++) {
    unsigned char *cut = malloc(size ? size : 1);
    if (!cut) abort();
    memcpy(cut, good.ptr, size);
    spfx_prefab *prefab;
    try_load(registry, cut, size, &prefab);
    CHECK(!prefab);
    // With a matching total the later checks have to find it.
    if (size >= 12) patch_u32(cut, 8, (uint32_t)size);
    try_load(registry, cut, size, &prefab);
    CHECK(!prefab);
    free(cut);
  }
  spfx_cooked_free((spfx_allocator){0}, good);
  spfx_registry_destroy(registry);
}

// Loads a file. If it loads, placing it in an empty world, cooking that and loading the result must be clean
// and give the same bytes. A refused load makes no prefab, so there is no world it could have touched.
static bool survives(spfx_registry *registry, const unsigned char *data, size_t size) {
  heard log = {0};
  spfx_prefab *prefab;
  try_load(registry, data, size, &prefab);
  if (!prefab) return false;
  spfx_bytes cooked[2] = {0};
  for (int i = 0; i < 2; i++) {
    spfx_world *w = spfx_world_create(&(spfx_world_desc){.registry = registry, .diag = {hear, &log}});
    spfx_instantiate(w, prefab, NULL);
    cooked[i] = spfx_cook(w, (spfx_entity){0}, (spfx_id){42}, (spfx_allocator){0});
    spfx_world_destroy(w);
    spfx_prefab_destroy(prefab);
    prefab = spfx_prefab_load(registry, cooked[i], (spfx_diag_sink){hear, &log});
  }
  spfx_prefab_destroy(prefab);
  CHECK_INT(log.count, 0);
  CHECK(cooked[0].len == cooked[1].len && !memcmp(cooked[0].ptr, cooked[1].ptr, cooked[0].len));
  spfx_cooked_free((spfx_allocator){0}, cooked[0]);
  spfx_cooked_free((spfx_allocator){0}, cooked[1]);
  return true;
}

TEST(cooked_random_damage) {
  spfx_registry *registry = make_registry();
  spfx_bytes good = fixture_blob();
  unsigned char *copy = malloc(good.len);
  if (!copy) abort();
  uint64_t r = 1;
  int loaded = 0, refused = 0;
  for (int n = 0; n < 6000; n++) {
    memcpy(copy, good.ptr, good.len);
    for (int flips = 1 + n % 3; flips > 0; flips--) {
      r = bas_hash_u64(r + 1);
      copy[r % good.len] =
          (r >> 60) & 1 ? (unsigned char)(r >> 32) : copy[r % good.len] ^ (1u << (r >> 32 & 7));
    }
    if (survives(registry, copy, good.len))
      loaded++;
    else
      refused++;
  }
  // Both paths were really taken.
  CHECK(loaded > 500);
  CHECK(refused > 500);
  free(copy);
  spfx_cooked_free((spfx_allocator){0}, good);
  spfx_registry_destroy(registry);
}
