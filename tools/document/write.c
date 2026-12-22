// Writes trees back as text, and makes the new lines that edits need.
#include "document/scan.h"

void doc_entry_write(const doc_entry *entry, doc_text *out) {
  doc_text_add(out, entry->above);
  doc_text_add(out, entry->lead);
  if (entry->value.ptr) doc_text_add(out, entry->value);
  doc_text_add(out, entry->tail);
}

void doc_object_write(const doc_object *object, doc_text *out) {
  doc_text_add(out, object->above);
  doc_text_add(out, object->header);
  for (int i = 0; i < object->entries.count; i++) doc_entry_write(&object->entries.items[i], out);
}

void doc_tree_write(const doc_tree *tree, doc_text *out) {
  if (tree->script) {
    int entry = doc_entry_find(&tree->root, DOC_SCRIPT_KEY);
    if (entry < 0 || !doc_value_string(tree->root.entries.items[entry].value, out))
      doc_text_add(out, SPFX_STR(""));
    return;
  }
  if (tree->bom) doc_text_add(out, SPFX_STR("\xef\xbb\xbf"));
  for (const doc_object *object = &tree->root; object; object = doc_next(object))
    doc_object_write(object, out);
  doc_text_add(out, tree->footer);
  if (tree->unfinished && out->len && out->ptr[out->len - 1] == '\n') {
    // An edit can have brought in a line with the other kind of ending, so tree->eol doesn't say which it is.
    out->len -= out->len > 1 && out->ptr[out->len - 2] == '\r' ? 2 : 1;
    out->ptr[out->len] = 0;
  }
}

// ---- New lines ----

doc_object *doc_object_new(const doc_tree *tree, const char *kind, spfx_id id) {
  doc_object *object = BAS_NEW(tree->allocator, doc_object);
  object->id = id;
  object->kind = bas_str(kind);
  object->above = bas_str(tree->eol);
  object->header = SPFX_STR("");
  doc_object_set_name(tree, object, SPFX_STR(""));
  return object;
}

void doc_object_set_name(const doc_tree *tree, doc_object *object, spfx_str name) {
  char id[SPFX_ID_TEXT_SIZE];
  doc_text line = {.allocator = tree->allocator};
  spfx_id_format(object->id, id);
  doc_text_add(&line, SPFX_STR("["));
  doc_text_add(&line, object->kind);
  doc_text_add(&line, SPFX_STR("."));
  doc_text_add(&line, bas_str(id));
  doc_text_add(&line, SPFX_STR("]"));
  if (name.len) {
    doc_text_add(&line, SPFX_STR(" # "));
    size_t start = line.len;
    doc_text_add(&line, name);
    // A line break in a name must not end the comment.
    for (size_t i = start; i < line.len; i++) {
      if ((unsigned char)line.ptr[i] < 0x20 || line.ptr[i] == 0x7f) line.ptr[i] = ' ';
    }
  }
  doc_text_add(&line, bas_str(tree->eol));
  doc_object_make_header(tree, object, object->kind, object->above, (spfx_str){line.ptr, line.len});
  doc_text_free(&line);
}

static uint64_t order_of(const doc_context *context, const doc_tree *tree, const doc_object *object,
                         const char *key) {
  spfx_doc_field_rule rule;
  return doc_rule(context->schema, tree->type, object->kind.ptr, key, &rule) ? rule.order : UINT64_MAX;
}

int doc_entry_place(const doc_context *context, const doc_tree *tree, const doc_object *object,
                    const char *key) {
  // The lines the field may stand among: those of the closest group that holds it, or those before any group.
  int first = 0, last = object->entries.count;
  size_t closest = 0;
  spfx_str name = bas_str(key);
  for (int i = object->entries.count - 1, end = last; i >= 0; i--) {
    if (object->entries.items[i].value.ptr) continue;
    spfx_str group = doc_group_at(object, i + 1);
    if (doc_key_in_group(name, group) && group.len > closest) {
      closest = group.len;
      first = i + 1, last = end;
    } else if (!closest) {
      last = i;
    }
    end = i;
  }
  uint64_t order = order_of(context, tree, object, key);
  size_t component = doc_key_component(key);
  int with_component = -1;
  for (int i = first; component && i < last; i++) {
    const char *other = object->entries.items[i].key.ptr;
    if (doc_key_component(other) != component || memcmp(other, key, component) != 0) continue;
    if (order_of(context, tree, object, other) > order) return i;
    with_component = i + 1;
  }
  if (with_component >= 0) return with_component;
  for (int i = first; i < last; i++) {
    if (order_of(context, tree, object, object->entries.items[i].key.ptr) > order) return i;
  }
  return last;
}

doc_entry doc_entry_new(const doc_tree *tree, const doc_object *object, int index, const char *key,
                        spfx_str value) {
  doc_text lead = {.allocator = tree->allocator};
  spfx_str name = bas_str(key);
  if (!tree->script) doc_key_add_lead(&lead, name, doc_group_at(object, index));
  doc_entry entry = doc_entry_make(tree, name, (spfx_str){0}, (spfx_str){lead.ptr, lead.len}, value,
                                   tree->script ? (spfx_str){0} : bas_str(tree->eol));
  doc_text_free(&lead);
  return entry;
}

void doc_entry_set_value(const doc_tree *tree, const doc_object *object, int index, spfx_str value) {
  doc_entry *old = &object->entries.items[index];
  doc_text written = {.allocator = tree->allocator}, lead = {.allocator = tree->allocator};
  spfx_str kept = old->lead;
  if (!tree->script) {
    spfx_str group = doc_group_at(object, index);
    doc_scan scan;
    doc_scan_start(&scan, old->lead.ptr, old->lead.len);
    doc_scan_spaces(&scan);
    if (doc_key_in_group(old->key, group)) {
      doc_text_add(&written, group);
      doc_text_add(&written, SPFX_STR("."));
    }
    doc_scan_key(&scan, &written, NULL);
    if (!bas_str_eq(old->key, (spfx_str){written.ptr, written.len})) {
      doc_key_add_lead(&lead, old->key, group);
      kept = (spfx_str){lead.ptr, lead.len};
    }
  }
  doc_entry entry = doc_entry_make(tree, old->key, old->above, kept, value, old->tail);
  entry.line = old->line;
  doc_text_free(&written);
  doc_text_free(&lead);
  doc_entry_free(tree, old);
  *old = entry;
}

bool doc_object_fits(const doc_object *object) {
  size_t size = object->above.len + object->header.len;
  for (int i = 0; i < object->entries.count; i++) {
    const doc_entry *e = &object->entries.items[i];
    size += e->above.len + e->lead.len + e->value.len + e->tail.len;
  }
  return size <= DOC_MAX_BLOCK && object->entries.count <= DOC_MAX_FIELDS;
}
