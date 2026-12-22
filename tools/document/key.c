// Field keys, and what the schema and the engine say about them.
#include "document/scan.h"

bool doc_key_normalize(spfx_str key, doc_text *out) {
  doc_scan scan;
  doc_scan_start(&scan, key.ptr, key.len);
  doc_text normal = {.allocator = out->allocator};
  bool ok = bas_utf8_valid(key) && doc_scan_key(&scan, &normal, NULL) && scan.at == scan.end;
  if (ok) doc_text_add(out, (spfx_str){normal.ptr, normal.len});
  doc_text_free(&normal);
  return ok;
}

size_t doc_key_part(const char *at) {
  size_t len = 0;
  if (*at != '"') return strcspn(at, ".");
  for (len = 1; at[len] && at[len] != '"'; len++) len += at[len] == '\\';
  return len + 1;
}

size_t doc_key_component(const char *key) {
  const char *at = key;
  if (!strncmp(at, "inside.", 7)) {
    at += 7;
    char id[SPFX_ID_TEXT_SIZE];
    while (doc_key_part(at) == SPFX_ID_TEXT_SIZE - 1 && at[SPFX_ID_TEXT_SIZE - 1] == '.') {
      memcpy(id, at, SPFX_ID_TEXT_SIZE - 1);
      id[SPFX_ID_TEXT_SIZE - 1] = 0;
      if (!spfx_id_parse(id).value) break;
      at += SPFX_ID_TEXT_SIZE;
    }
  }
  size_t len = doc_key_part(at);
  if (len == 6 && at[6] == '.' && !memcmp(at, "script", 6)) len += 1 + doc_key_part(at + 7);
  return at[len] ? (size_t)(at - key) + len : 0;
}

int doc_key_conflict(const doc_object *object, const char *key) {
  size_t len = strlen(key);
  for (int i = 0; i < object->entries.count; i++) {
    const doc_entry *e = &object->entries.items[i];
    spfx_str other = e->value.ptr ? e->key : (spfx_str){e->key.ptr + 1, e->key.len - 2};
    size_t shorter = BAS_MIN(len, other.len);
    if (memcmp(key, other.ptr, shorter) != 0) continue;
    // Fields may live below a group, but nothing can have the name of the group itself.
    if (len < other.len ? other.ptr[len] == '.' : !e->value.ptr ? len == other.len : key[shorter] == '.')
      return i;
  }
  return -1;
}

bool doc_type_known(const char *type) {
  static const char *const known[] = {"scene", "prefab", "project", "sheet", "material", "asset"};
  for (int i = 0; i < BAS_COUNT(known); i++) {
    if (!strcmp(type, known[i])) return true;
  }
  return false;
}

bool doc_rule(const spfx_doc_schema *schema, const char *type, const char *kind, const char *key,
              spfx_doc_field_rule *out) {
  static const struct {
    const char *key;
    spfx_doc_field_type type;
    bool head;
  } reserved[] = {
      {"spfx", SPFX_DOC_FIELD_STRING, true},   {"id", SPFX_DOC_FIELD_STRING, true},
      {"name", SPFX_DOC_FIELD_STRING, false},  {"parent", SPFX_DOC_FIELD_STRING, false},
      {"prefab", SPFX_DOC_FIELD_ASSET, false},
  };
  for (int i = 0; i < BAS_COUNT(reserved); i++) {
    if (reserved[i].head == !kind[0] && !strcmp(key, reserved[i].key)) {
      *out = (spfx_doc_field_rule){.type = reserved[i].type, .order = (uint32_t)i};
      return true;
    }
  }
  spfx_doc_field_rule rule = {0};
  // Changes to objects inside a prefab are never checked here: which kind they have is known to the prefab.
  if (!schema || !schema->field || !strncmp(key, "inside.", 7)) return false;
  if (!schema->field(schema->user, type, kind, key, &rule)) return false;
  *out = rule;
  // The reserved keys come first.
  out->order = rule.order > UINT32_MAX - BAS_COUNT(reserved) ? UINT32_MAX : rule.order + BAS_COUNT(reserved);
  return true;
}

spfx_str doc_group_at(const doc_object *object, int index) {
  while (--index >= 0) {
    spfx_str key = object->entries.items[index].key;
    if (!object->entries.items[index].value.ptr) return (spfx_str){key.ptr + 1, key.len - 2};
  }
  return SPFX_STR("");
}

bool doc_key_in_group(spfx_str key, spfx_str group) {
  return group.len && key.len > group.len && key.ptr[group.len] == '.' &&
         !memcmp(key.ptr, group.ptr, group.len);
}

void doc_key_add_lead(doc_text *out, spfx_str key, spfx_str group) {
  if (doc_key_in_group(key, group)) key.ptr += group.len + 1, key.len -= group.len + 1;
  doc_text_add(out, key);
  doc_text_add(out, SPFX_STR(" = "));
}
