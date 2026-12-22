// The tree itself: links, the index, entries and the memory behind them.
#include "document/model.h"

void doc_text_add(doc_text *text, spfx_str piece) {
  if (!text->ptr || piece.len >= text->capacity - text->len) {
    size_t needed = text->len + piece.len + 1;
    size_t capacity = BAS_MAX(needed, text->capacity + text->capacity / 2);
    capacity = BAS_MAX(capacity, 32);
    text->allocator = bas_allocator_or_default(text->allocator);
    text->ptr = bas_realloc(text->allocator, text->ptr, text->capacity, capacity);
    text->capacity = capacity;
  }
  if (piece.len) memcpy(text->ptr + text->len, piece.ptr, piece.len);
  text->len += piece.len;
  text->ptr[text->len] = 0;
}

void doc_text_free(doc_text *text) {
  bas_free(text->allocator, text->ptr, text->capacity);
  *text = (doc_text){.allocator = text->allocator};
}

// ---- Links ----

doc_object *doc_find(const doc_tree *tree, spfx_id id) {
  uint64_t found = 0;
  if (!id.value) return (doc_object *)&tree->root;
  return bas_map_get(&tree->index, id.value, &found) ? (doc_object *)(uintptr_t)found : NULL;
}

doc_object *doc_next(const doc_object *object) {
  if (object->first_child) return object->first_child;
  while (object && !object->next) object = object->parent;
  return object ? object->next : NULL;
}

static void link_object(doc_object *object, doc_object *parent, doc_object *after) {
  object->parent = parent;
  object->previous = after;
  object->next = after ? after->next : parent->first_child;
  *(object->previous ? &object->previous->next : &parent->first_child) = object;
  *(object->next ? &object->next->previous : &parent->last_child) = object;
}

static void unlink_object(doc_object *object) {
  *(object->previous ? &object->previous->next : &object->parent->first_child) = object->next;
  *(object->next ? &object->next->previous : &object->parent->last_child) = object->previous;
  object->parent = object->previous = object->next = NULL;
}

void doc_attach(doc_tree *tree, doc_object *object, doc_object *parent, doc_object *after) {
  BAS_ASSERT(object->id.value && !object->parent, "only a detached object with an ID can be attached");
  link_object(object, parent, after);
  bas_map_set(&tree->index, object->id.value, (uintptr_t)object);
}

void doc_detach(doc_tree *tree, doc_object *object) {
  BAS_ASSERT(object->parent && !object->first_child, "only an object without children can be detached");
  bas_map_remove(&tree->index, object->id.value);
  unlink_object(object);
}

void doc_move(doc_object *object, doc_object *parent, doc_object *after) {
  if (after == object) return;
  unlink_object(object);
  link_object(object, parent, after);
}

// ---- Entries ----

int doc_entry_find(const doc_object *object, const char *key) {
  size_t len = strlen(key);
  for (int i = 0; i < object->entries.count; i++) {
    const doc_entry *e = &object->entries.items[i];
    if (e->key.len == len && !memcmp(e->key.ptr, key, len)) return i;
  }
  return -1;
}

void doc_entry_insert(const doc_tree *tree, doc_object *object, int index, doc_entry entry) {
  BAS_ASSERT(index >= 0 && index <= object->entries.count, "the index is outside the object");
  BAS_PUSH(tree->allocator, &object->entries, entry);
  doc_entry *at = object->entries.items + index;
  memmove(at + 1, at, sizeof(*at) * (size_t)(object->entries.count - 1 - index));
  *at = entry;
}

doc_entry doc_entry_take(doc_object *object, int index) {
  BAS_ASSERT(index >= 0 && index < object->entries.count, "the index is outside the object");
  doc_entry *at = object->entries.items + index, taken = *at;
  object->entries.count--;
  memmove(at, at + 1, sizeof(*at) * (size_t)(object->entries.count - index));
  return taken;
}

// ---- Memory ----

spfx_str doc_store_str(char **at, spfx_str text) {
  char *start = *at;
  if (text.len) memcpy(start, text.ptr, text.len);
  start[text.len] = 0;
  *at += text.len + 1;
  return (spfx_str){start, text.len};
}

doc_entry doc_entry_make(const doc_tree *tree, spfx_str key, spfx_str above, spfx_str lead, spfx_str value,
                         spfx_str tail) {
  doc_entry e = {.memory_size = key.len + above.len + lead.len + value.len + tail.len + 5};
  char *at = e.memory = bas_alloc(tree->allocator, e.memory_size);
  e.key = doc_store_str(&at, key);
  e.above = doc_store_str(&at, above);
  e.lead = doc_store_str(&at, lead);
  if (value.ptr) e.value = doc_store_str(&at, value);
  e.tail = doc_store_str(&at, tail);
  return e;
}

void doc_object_make_header(const doc_tree *tree, doc_object *object, spfx_str kind, spfx_str above,
                            spfx_str header) {
  size_t size = kind.len + above.len + header.len + 3;
  char *memory = bas_alloc(tree->allocator, size), *at = memory;
  // The old strings may be among the new ones, so they go last.
  void *old = object->memory;
  size_t old_size = object->memory_size;
  object->kind = doc_store_str(&at, kind);
  object->above = doc_store_str(&at, above);
  object->header = doc_store_str(&at, header);
  object->memory = memory, object->memory_size = size;
  bas_free(tree->allocator, old, old_size);
}

void doc_entry_free(const doc_tree *tree, doc_entry *entry) {
  bas_free(tree->allocator, entry->memory, entry->memory_size);
  *entry = (doc_entry){0};
}

static void free_contents(const doc_tree *tree, doc_object *object) {
  for (int i = 0; i < object->entries.count; i++) doc_entry_free(tree, &object->entries.items[i]);
  BAS_ARRAY_FREE(tree->allocator, &object->entries);
  bas_free(tree->allocator, object->memory, object->memory_size);
}

void doc_object_free(const doc_tree *tree, doc_object *object) {
  if (!object) return;
  free_contents(tree, object);
  BAS_DELETE(tree->allocator, object);
}

void doc_tree_free(doc_tree *tree) {
  if (!tree) return;
  // Children go before their parents, without recursion: a hostile file nests as deep as it has objects.
  doc_object *object = &tree->root;
  while (object) {
    if (object->first_child) {
      object = object->first_child;
      continue;
    }
    doc_object *parent = object->parent;
    if (parent) {
      parent->first_child = object->next;
      doc_object_free(tree, object);
    } else {
      free_contents(tree, object);
    }
    object = parent;
  }
  bas_map_free(&tree->index);
  bas_free(tree->allocator, tree->footer_memory, tree->footer_size);
  bas_arena_free(&tree->arena);
  spfx_allocator a = tree->allocator;
  BAS_DELETE(a, tree);
}
