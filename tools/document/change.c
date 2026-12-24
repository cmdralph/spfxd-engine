#include "document/store.h"

#include <stdio.h>

// ---- One public call ----

static bool leave(spfx_store *store, bool done) {
  if (!done) store->failed = true;
  bool committed = spfx_doc_commit(store);
  return done && (committed || store->depth);
}

// Opens a step for one public edit, or joins the open one. NULL, with the step closed again, if the object
// can't be edited.
static doc_object *enter(spfx_store *store, spfx_at at, const char *verb, const char *what) {
  if (!doc_store_enter(store)) return NULL;
  char label[160];
  snprintf(label, sizeof(label), "%s %s", verb, what ? what : "");
  spfx_doc_begin(store, label);
  doc_file *file = doc_file_editable(store, at.doc);
  doc_object *object = file ? doc_find(file->tree, at.object) : NULL;
  if (file && !object) {
    char id[SPFX_ID_TEXT_SIZE];
    spfx_id_format(at.object, id);
    doc_store_report(store, SPFX_ERROR, "document.no-object", at, NULL, "There is no object %s to change.",
                     id);
  }
  if (!object) leave(store, false);
  return object;
}

// Makes an edit that is meant to work, and says so if it doesn't.
static bool make(spfx_store *store, const spfx_doc_edit *edit) {
  char why[DOC_WHY_SIZE];
  if (doc_store_edit(store, edit, DOC_THEIRS, SPFX_DOC_ORIGIN_EDIT, NULL, why) != DOC_REFUSED) return true;
  const doc_file *file = doc_file_find(store, edit->at.doc);
  const doc_object *object = file ? doc_find(file->tree, edit->at.object) : NULL;
  doc_text name = {store->allocator};
  doc_text_add(&name, SPFX_STR(""));
  if (object) doc_object_label(object, &name);
  bool field = edit->kind == SPFX_DOC_EDIT_SET && edit->key && *edit->key;
  doc_store_report(store, SPFX_ERROR, "document.edit-refused", edit->at, NULL, "Can't change %s%s%s: %s.",
                   object ? name.ptr : "the document", field ? ", " : "", field ? edit->key : "", why);
  doc_text_free(&name);
  return false;
}

static doc_tree *tree_at(const spfx_store *store, spfx_at at) {
  return doc_file_find(store, at.doc)->tree;
}

// ---- Names that follow a field ----

// The comment after a header repeats the object's name, which makes a diff readable.
static bool rename_header(spfx_store *store, spfx_at at, const doc_object *object) {
  const doc_tree *tree = tree_at(store, at);
  bool row = strcmp(object->kind.ptr, "row") == 0;
  const char *keys[] = {row ? "on" : "name", row ? "op" : "name"};
  doc_text name = {store->allocator};
  for (int i = 0; i < BAS_COUNT(keys) && !name.len; i++) {
    int index = doc_entry_find(object, keys[i]);
    if (index >= 0) doc_value_string(object->entries.items[index].value, &name);
  }
  doc_object *model = doc_object_new(tree, object->kind.ptr, object->id);
  doc_object_set_name(tree, model, (spfx_str){name.ptr, name.len});
  bas_arena scratch;
  bas_arena_init(&scratch, store->allocator, 512);
  const char *above = object->above.ptr ? bas_arena_strdup(&scratch, object->above) : "";
  spfx_doc_edit edit = {.kind = SPFX_DOC_EDIT_SET, .at = at, .key = "", .before = above, .after = above};
  edit.before_line = bas_arena_printf(&scratch, "%s%s", above, object->header.ptr);
  edit.after_line = bas_arena_printf(&scratch, "%s%s", above, model->header.ptr);
  bool done = make(store, &edit);
  bas_arena_free(&scratch);
  doc_object_free(tree, model);
  doc_text_free(&name);
  return done;
}

static const doc_tree *prefab_of(const spfx_store *store, const doc_object *object) {
  int index = doc_entry_find(object, "prefab");
  doc_text text = {store->allocator};
  spfx_ref ref;
  bool found = index >= 0 && doc_value_string(object->entries.items[index].value, &text) && text.len &&
               spfx_ref_parse(text.ptr, &ref);
  const doc_file *file = found ? doc_file_find(store, ref.asset) : NULL;
  doc_text_free(&text);
  return file ? file->tree : NULL;
}

// The object of a prefab that "inside.<id>.<id>.light.range" is about. NULL if its prefab is not open.
static const doc_object *inside_target(const spfx_store *store, const doc_object *object, const char *key) {
  const char *at = key + strlen("inside.");
  const doc_object *target = NULL;
  for (;;) {
    char id[SPFX_ID_TEXT_SIZE];
    const char *dot = strchr(at, '.');
    if (!dot || dot - at != SPFX_ID_TEXT_SIZE - 1) return target;
    memcpy(id, at, sizeof(id) - 1);
    id[sizeof(id) - 1] = 0;
    if (!spfx_id_parse(id).value) return target;
    const doc_tree *prefab = prefab_of(store, target ? target : object);
    target = prefab ? doc_find(prefab, spfx_id_parse(id)) : NULL;
    if (!target) return NULL;
    at = dot + 1;
  }
}

// The line for a new override, ending in the name of what it is about. NULL if there is no telling.
static const char *override_line(const spfx_store *store, bas_arena *scratch, const doc_tree *tree,
                                 const doc_object *object, const char *key, const char *value) {
  const doc_object *target = inside_target(store, object, key);
  if (!target) return NULL;
  doc_text name = {store->allocator};
  doc_object_label(target, &name);
  bool plain = true;
  for (const char *c = name.ptr; *c; c++) plain = plain && (unsigned char)*c >= ' ' && *c != 0x7f;
  const char *line =
      plain ? bas_arena_printf(scratch, "%s = %s # %s%s", key, value, name.ptr, tree->eol) : NULL;
  doc_text_free(&name);
  return line;
}

// ---- Fields ----

static bool set_marker(spfx_store *store, spfx_at at, const char *key, size_t length, bool present) {
  doc_text name = {store->allocator};
  doc_text_add(&name, (spfx_str){key, length});
  const doc_object *object = doc_find(tree_at(store, at), at.object);
  int index = doc_component_marker(object, key, length);
  bool done = true;
  if (present != (index >= 0)) {
    spfx_doc_edit edit = {.kind = SPFX_DOC_EDIT_SET, .at = at, .key = name.ptr};
    if (present) edit.after = "{}";
    bas_arena scratch;
    bas_arena_init(&scratch, store->allocator, 512);
    spfx_doc_edit carry;
    if (!present && doc_edit_carry(object, index, length, at, &scratch, &carry)) done = make(store, &carry);
    if (!present) {
      index = doc_component_marker(object, key, length);
      edit.before = doc_entry_text(&object->entries.items[index]);
    }
    done = done && make(store, &edit);
    bas_arena_free(&scratch);
  }
  doc_text_free(&name);
  return done;
}

static int fields_of(const doc_object *object, const char *component, size_t length) {
  int fields = 0;
  for (int i = 0; i < object->entries.count; i++) {
    const spfx_str key = object->entries.items[i].key;
    fields += key.len > length && key.ptr[length] == '.' && memcmp(key.ptr, component, length) == 0;
  }
  return fields;
}

// The line a field had before this step took it out, with another value: dragging a value through its default
// must not lose the comments or the place of its line.
static bool earlier_line(spfx_store *store, bas_arena *scratch, spfx_at at, const char *key,
                         const char *value, spfx_doc_edit *edit) {
  const doc_change *last = doc_step_last(store, at, key);
  if (!last || last->edit.after || !last->edit.before || !last->edit.before_line) return false;
  const char *line = last->edit.before_line, *tail = line + last->before_at + strlen(last->edit.before);
  edit->after_line = bas_arena_printf(scratch, "%.*s%s%s", (int)last->before_at, line, value, tail);
  edit->to_key = bas_arena_strdup(scratch, bas_str(last->edit.from_key));
  return true;
}

// Sets a field that is known to be allowed, value being canonical, and keeps its component in one form. The
// order of the edits never leaves a component without any line, or a running world would drop it.
static bool set_field(spfx_store *store, spfx_at at, const char *key, const char *value, bool is_default) {
  doc_tree *tree = tree_at(store, at);
  doc_object *object = doc_find(tree, at.object);
  int index = doc_entry_find(object, key);
  const char *now = index < 0 ? NULL : doc_entry_text(&object->entries.items[index]);
  size_t component = doc_component_length(key, value ? value : now);
  if (component == strlen(key)) {
    if (value && doc_component_present(object, key, component)) return true;
    return set_marker(store, at, key, component, value != NULL);
  }
  if (!value || is_default) {
    bool last = component && fields_of(object, key, component) == (now ? 1 : 0);
    // Setting a default still says that the component is wanted.
    if (last && (now || value) && !doc_group_holds(object, key, component) &&
        !set_marker(store, at, key, component, true))
      return false;
    if (!now) return true;
    // The marker may have moved the entry.
    now = doc_entry_text(&object->entries.items[doc_entry_find(object, key)]);
    return make(store, &(spfx_doc_edit){.kind = SPFX_DOC_EDIT_SET, .at = at, .key = key, .before = now});
  }
  spfx_doc_field_rule rule;
  bool known = doc_rule(store->context.schema, tree->type, object->kind.ptr, key, &rule);
  if (now && doc_same_value(known ? &rule : NULL, now, value)) return true;
  bas_arena scratch;
  bas_arena_init(&scratch, store->allocator, 512);
  spfx_doc_edit edit = {.kind = SPFX_DOC_EDIT_SET, .at = at, .key = key, .before = now, .after = value};
  if (!now && !tree->script && !earlier_line(store, &scratch, at, key, value, &edit) &&
      strncmp(key, "inside.", 7) == 0)
    edit.after_line = override_line(store, &scratch, tree, object, key, value);
  bool done = make(store, &edit) && (!component || set_marker(store, at, key, component, false));
  bas_arena_free(&scratch);
  return done;
}

static bool report_value(spfx_store *store, spfx_at at, const char *key, const char *why) {
  doc_store_report(store, SPFX_ERROR, "document.bad-value", at, NULL, "\"%s\" can't have this value: it %s.",
                   key, why);
  return false;
}

// `copied`: a value that breaks its field's rule is kept, as reading keeps it.
static bool set_checked(spfx_store *store, spfx_at at, doc_object *object, const char *asked,
                        const char *value, bool copied) {
  doc_tree *tree = tree_at(store, at);
  doc_text key = {store->allocator}, text = {store->allocator};
  char why[DOC_WHY_SIZE] = "";
  bool done = false;
  if (!asked || !doc_key_normalize(bas_str(asked), &key)) {
    doc_store_report(store, SPFX_ERROR, "document.bad-key", at, NULL, "\"%s\" is not the name of a field.",
                     asked ? asked : "");
    goto out;
  }
  spfx_doc_field_rule rule;
  bool known = doc_rule(store->context.schema, tree->type, object->kind.ptr, key.ptr, &rule);
  if (known && rule.current_key) {
    doc_text current = {store->allocator};
    doc_text_add(&current, bas_str(rule.current_key));
    doc_text_free(&key);
    key = current;
    known = doc_rule(store->context.schema, tree->type, object->kind.ptr, key.ptr, &rule);
  }
  bool root = !at.object.value;
  if (tree->script ? strcmp(key.ptr, DOC_SCRIPT_KEY) != 0 || !value
                   : (root && (strcmp(key.ptr, "spfx") == 0 || strcmp(key.ptr, "id") == 0)) ||
                         (!root && strcmp(key.ptr, "parent") == 0)) {
    doc_store_report(store, SPFX_ERROR, "document.reserved-key", at,
                     root ? NULL : "Move the object to change its parent.", "\"%s\" can't be set.", key.ptr);
    goto out;
  }
  size_t column = key.len + 3;
  bool broken =
      value && !doc_value_canonical(known ? &rule : NULL, bas_str(value), column, tree->eol, &text, why);
  char worse[DOC_WHY_SIZE];
  if (broken &&
      !(copied && known && doc_value_canonical(NULL, bas_str(value), column, tree->eol, &text, worse))) {
    report_value(store, at, key.ptr, why);
    goto out;
  }
  // Below a prefab the default of a field is whatever the prefab says, so here every value is written.
  bool overrides = doc_entry_find(object, "prefab") >= 0 || strncmp(key.ptr, "inside.", 7) == 0;
  bool is_default = value && known && !broken && rule.default_value && !overrides &&
                    doc_same_value(&rule, text.ptr, rule.default_value);
  done = set_field(store, at, key.ptr, value ? text.ptr : NULL, is_default);
  bool row = strcmp(object->kind.ptr, "row") == 0;
  bool names = row ? strcmp(key.ptr, "on") == 0 || strcmp(key.ptr, "op") == 0 : strcmp(key.ptr, "name") == 0;
  if (done && names && !root) done = rename_header(store, at, object);
  if (done && !tree->script && !doc_object_fits(object)) {
    doc_store_report(store, SPFX_ERROR, "document.too-big", at, "Split it into several objects.",
                     "\"%s\" would make the object larger than a file may hold.", key.ptr);
    done = false;
  }
out:
  doc_text_free(&key);
  doc_text_free(&text);
  return done;
}

bool spfx_doc_set(spfx_store *store, spfx_at at, const char *key, const char *value) {
  doc_object *object = enter(store, at, value ? "Set" : "Reset", key);
  return object && leave(store, set_checked(store, at, object, key, value, false));
}

bool spfx_doc_copy_value(spfx_store *store, spfx_at at, const char *key, const char *value) {
  doc_object *object = enter(store, at, value ? "Set" : "Reset", key);
  return object && leave(store, set_checked(store, at, object, key, value, true));
}

static bool set_text(spfx_store *store, spfx_at at, const char *key, doc_text *value) {
  bool done = spfx_doc_set(store, at, key, value->ptr);
  doc_text_free(value);
  return done;
}

bool spfx_doc_set_bool(spfx_store *store, spfx_at at, const char *key, bool value) {
  return spfx_doc_set(store, at, key, value ? "true" : "false");
}

bool spfx_doc_set_int(spfx_store *store, spfx_at at, const char *key, int64_t value) {
  doc_text text = {store->allocator};
  doc_value_add_int(&text, value);
  return set_text(store, at, key, &text);
}

// A value that has no text fails like any other bad value, the open step included.
static bool refuse_value(spfx_store *store, spfx_at at, const char *key, doc_text *text, const char *why) {
  doc_text_free(text);
  doc_object *object = enter(store, at, "Set", key);
  return object && leave(store, report_value(store, at, key ? key : "", why));
}

bool spfx_doc_set_float(spfx_store *store, spfx_at at, const char *key, float value) {
  doc_text text = {store->allocator};
  if (!doc_value_add_float(&text, value))
    return refuse_value(store, at, key, &text, "is not a finite number");
  return set_text(store, at, key, &text);
}

bool spfx_doc_set_floats(spfx_store *store, spfx_at at, const char *key, const float *values, size_t count) {
  doc_text text = {store->allocator};
  if (count > DOC_MAX_ITEMS) return refuse_value(store, at, key, &text, "has too many numbers");
  if (!doc_value_add_floats(&text, values, count))
    return refuse_value(store, at, key, &text, "holds something that is not a finite number");
  return set_text(store, at, key, &text);
}

bool spfx_doc_set_string(spfx_store *store, spfx_at at, const char *key, const char *value) {
  doc_text text = {store->allocator};
  if (!value) return spfx_doc_set(store, at, key, NULL);
  if (!bas_utf8_valid(bas_str(value))) return refuse_value(store, at, key, &text, "is not UTF-8 text");
  doc_value_add_string(&text, bas_str(value));
  return set_text(store, at, key, &text);
}

bool spfx_doc_set_ref(spfx_store *store, spfx_at at, const char *key, const spfx_ref *ref, const char *hint) {
  if (!ref) return spfx_doc_set(store, at, key, NULL);
  size_t size = spfx_ref_format(ref, hint, NULL, 0) + 1;
  char *text = bas_alloc(store->allocator, size);
  spfx_ref_format(ref, hint, text, size);
  bool done = spfx_doc_set_string(store, at, key, text);
  bas_free(store->allocator, text, size);
  return done;
}

// ---- Components ----

static bool check_component(spfx_store *store, spfx_at at, const char *component) {
  doc_text normal = {store->allocator};
  bool valid = component && doc_key_normalize(bas_str(component), &normal) &&
               strcmp(normal.ptr, component) == 0 &&
               doc_component_length(component, "{}") == strlen(component);
  doc_text_free(&normal);
  if (!valid)
    doc_store_report(store, SPFX_ERROR, "document.bad-component", at, NULL,
                     "\"%s\" is not the name of a component.", component ? component : "");
  return valid;
}

bool spfx_doc_add_component(spfx_store *store, spfx_at at, const char *component) {
  doc_object *object = enter(store, at, "Add", component);
  if (!object) return false;
  return leave(store, check_component(store, at, component) && set_field(store, at, component, "{}", false));
}

bool spfx_doc_remove_component(spfx_store *store, spfx_at at, const char *component) {
  doc_object *object = enter(store, at, "Remove", component);
  if (!object) return false;
  bool done = check_component(store, at, component);
  // It may be a key the document handed out, which goes with the first line removed.
  doc_text name = {store->allocator};
  if (done) doc_text_add(&name, bas_str(component));
  size_t length = name.len;
  for (int i = object->entries.count - 1; i >= 0 && done; i--) {
    const doc_entry *entry = &object->entries.items[i];
    if (entry->key.len < length || memcmp(entry->key.ptr, name.ptr, length) != 0 ||
        (entry->key.len > length && entry->key.ptr[length] != '.'))
      continue;
    done = make(store, &(spfx_doc_edit){.kind = SPFX_DOC_EDIT_SET,
                                        .at = at,
                                        .key = entry->key.ptr,
                                        .before = doc_entry_text(entry)});
  }
  doc_text_free(&name);
  return leave(store, done);
}

// ---- Objects ----

static bool kind_allowed(const spfx_store *store, const doc_tree *tree, const char *kind) {
  if (!kind || !*kind || strlen(kind) > 64 || tree->script) return false;
  for (const char *c = kind; *c; c++)
    if (!(*c >= 'a' && *c <= 'z') && !(*c >= '0' && *c <= '9') && *c != '_') return false;
  const spfx_doc_schema *schema = store->context.schema;
  return !schema || !schema->object_kind || schema->object_kind(schema->user, tree->type, kind);
}

spfx_at spfx_doc_add(spfx_store *store, spfx_at parent, const char *kind, spfx_id after) {
  doc_object *above = enter(store, parent, "Add", kind);
  if (!above) return (spfx_at){0};
  doc_tree *tree = tree_at(store, parent);
  spfx_at at = {0};
  bool done = kind_allowed(store, tree, kind);
  if (done) {
    at = (spfx_at){parent.doc, spfx_store_new_id(store)};
    if (!at.object.value) {
      leave(store, false);
      return (spfx_at){0};
    }
    doc_object *model = doc_object_new(tree, kind, at.object);
    doc_text block = {store->allocator};
    doc_object_write(model, &block);
    doc_object_free(tree, model);
    done = make(
        store, &(spfx_doc_edit){
                   .kind = SPFX_DOC_EDIT_INSERT, .at = at, .block = block.ptr, .to = {parent.object, after}});
    doc_text_free(&block);
  } else {
    doc_store_report(store, SPFX_ERROR, "document.bad-kind", parent, NULL,
                     "A %s can't hold an object of kind \"%s\".", tree->type ? tree->type : "script",
                     kind ? kind : "");
  }
  return leave(store, done) ? at : (spfx_at){0};
}

bool spfx_doc_remove(spfx_store *store, spfx_at at) {
  doc_object *object = enter(store, at, "Remove", "object");
  if (!object) return false;
  if (!at.object.value) {
    doc_store_report(store, SPFX_ERROR, "document.edit-refused", at, "Delete its file instead.",
                     "A document can't be removed from itself.");
    return leave(store, false);
  }
  BAS_ARRAY(const doc_object *) below = {0};
  const doc_object *end = object;
  while (end && !end->next) end = end->parent;
  end = end ? end->next : NULL;
  for (const doc_object *o = object; o && o != end; o = doc_next(o)) BAS_PUSH(store->allocator, &below, o);
  bool done = true;
  for (int i = below.count - 1; i >= 0 && done; i--) {
    doc_text block = {store->allocator};
    doc_object_write(below.items[i], &block);
    done = make(store, &(spfx_doc_edit){.kind = SPFX_DOC_EDIT_REMOVE,
                                        .at = {at.doc, below.items[i]->id},
                                        .block = block.ptr});
    doc_text_free(&block);
  }
  BAS_ARRAY_FREE(store->allocator, &below);
  return leave(store, done);
}

bool spfx_doc_move(spfx_store *store, spfx_at at, spfx_id new_parent, spfx_id after) {
  doc_object *object = enter(store, at, "Move", "object");
  if (!object) return false;
  spfx_doc_edit edit = {.kind = SPFX_DOC_EDIT_MOVE, .at = at, .to = {new_parent, after}};
  if (object->parent) edit.from.parent = object->parent->id;
  return leave(store, make(store, &edit));
}

// ---- Edits from outside ----

size_t spfx_doc_apply(spfx_store *store, const spfx_doc_edit *edits, size_t count, const char *label,
                      size_t *refused, size_t capacity) {
  size_t refusals = 0;
  bool entered = doc_store_enter(store), fits = true;
  if (entered) spfx_doc_begin(store, label ? label : "Apply changes");
  char why[DOC_WHY_SIZE];
  // The caller's strings may be the document's own, which the first edits free.
  doc_changes own = {0};
  for (size_t i = 0; i < count && entered; i++)
    BAS_PUSH(store->allocator, &own, doc_change_copy(store->allocator, &edits[i]));
  for (size_t i = 0; i < count && entered; i++) {
    if (doc_store_edit(store, &own.items[i].edit, DOC_THEIRS, SPFX_DOC_ORIGIN_EDIT, NULL, why) != DOC_REFUSED)
      continue;
    if (refused && refusals < capacity) refused[refusals] = i;
    refusals++;
  }
  for (int i = 0; i < own.count; i++) {
    spfx_id doc = own.items[i].edit.at.doc;
    if (i + 1 == own.count || own.items[i + 1].edit.at.doc.value != doc.value)
      doc_store_adopt(store, doc, SPFX_DOC_ORIGIN_EDIT, NULL);
  }
  // A field may stand beside its component's own line until every edit is in.
  bas_map seen;
  bas_map_init(&seen, store->allocator);
  for (size_t i = count; i > 0 && entered; i--)
    doc_store_settle(store, &seen, &own.items[i - 1].edit, SPFX_DOC_ORIGIN_EDIT, NULL);
  bas_map_free(&seen);
  for (size_t i = 0; i < count && fits && entered; i++) {
    spfx_at at = own.items[i].edit.at;
    const doc_file *file = doc_file_find(store, at.doc);
    const doc_object *object = file && !file->tree->script ? doc_find(file->tree, at.object) : NULL;
    if (!object || doc_object_fits(object)) continue;
    fits = false;
    doc_store_report(store, SPFX_ERROR, "document.too-big", at, "Split it into several objects.",
                     "These changes would make an object larger than a file may hold.");
  }
  doc_changes_free(store->allocator, &own);
  if (entered && leave(store, fits)) return refusals;
  for (size_t i = 0; refused && i < BAS_MIN(count, capacity); i++) refused[i] = i;
  return count;
}
