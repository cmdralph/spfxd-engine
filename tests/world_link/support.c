#include "support.h"

#include <SDL3/SDL.h>
#include <stdlib.h>

static void collect(void *user, const spfx_diag *diag) {
  reports *r = user;
  r->count++;
  r->errors += diag->severity == SPFX_ERROR;
  r->line = diag->line;
  size_t used = strlen(r->codes);
  snprintf(r->codes + used, sizeof(r->codes) - used, "%s ", diag->code);
  snprintf(r->message, sizeof(r->message), "%s", diag->message);
  snprintf(r->hint, sizeof(r->hint), "%s", diag->hint ? diag->hint : "");
  used = strlen(r->all);
  snprintf(r->all + used, sizeof(r->all) - used, "%s\n", diag->message);
}

bool reported(const reports *r, const char *code) {
  return strstr(r->codes, code) != NULL;
}

void reports_clear(reports *r) {
  *r = (reports){0};
}

// ---- The script module ----

spfx_type fixture_declare(void *user, spfx_id script, spfx_registry *registry) {
  scripts *s = user;
  if (s->broken ||
      (script.value != spfx_id_parse(SCRIPT_ID).value && script.value != spfx_id_parse(OTHER_ID).value))
    return 0;
  s->declared++;
  char name[32] = "script:";
  spfx_id_format(script, name + 7);
  const spfx_field_info fields[] = {
      {.name = "source", .kind = SPFX_KIND_ASSET, .offset = 0, .size = 8, .asset = "script"},
      {.name = "disabled", .kind = SPFX_KIND_BOOL, .offset = 8, .size = 1},
      {.name = "started", .kind = SPFX_KIND_BOOL, .offset = 9, .size = 1, .flags = SPFX_FIELD_TRANSIENT},
      {.name = "speed", .kind = SPFX_KIND_F32, .offset = 12, .size = 4},
      {.name = "target", .kind = SPFX_KIND_ENTITY, .offset = 16, .size = sizeof(spfx_entity)},
      {.name = "note", .kind = SPFX_KIND_STRING, .offset = 24, .size = 16},
      {.name = "bonus", .kind = SPFX_KIND_I32, .offset = 40, .size = 4},
  };
  spfx_type_info info = {
      .name = name, .size = 48, .align = 8, .field_count = s->extra ? 7 : 6, .fields = fields};
  return spfx_registry_declare(registry, &info);
}

// ---- The project ----

void scene_text(char *out, size_t size, const char *objects) {
  snprintf(out, size, "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\n%s", objects);
}

void fixture_write(const fixture *f, const char *path, const void *data, size_t size) {
  char full[700];
  snprintf(full, sizeof(full), "%s/%s", f->root, path);
  CHECK(SDL_SaveFile(full, data, size));
}

// A script carries its ID in its first comment.
static void write_script(const fixture *f, const char *path, const char *id) {
  char text[128];
  snprintf(text, sizeof(text), "-- spfx:id %s\n", id);
  fixture_write(f, path, text, strlen(text));
}

bool fixture_reopen(fixture *f) {
  char user[600];
  snprintf(user, sizeof(user), "%s-user", f->root);
  f->project = spfx_project_open(
      &(spfx_project_desc){.root = f->root, .diag = {collect, &f->reports}, .user_dir = user, .workers = 0});
  if (!f->project) return false;
  imp_set_script_declarer(f->project, fixture_declare, &f->scripts);
  f->store = spfx_project_store(f->project);
  f->scene = spfx_project_find(f->project, "scenes/main.scene.toml");
  return f->scene.value == spfx_id_parse(SCENE_ID).value;
}

bool fixture_start(fixture *f, const char *name, const char *objects) {
  *f = (fixture){0};
  const char *out = SDL_getenv("SPFX_TEST_OUTPUT");
  // A run before this one may have left its project behind.
  static int runs;
  snprintf(f->root, sizeof(f->root), "%s/world_link-%s-%llu-%d", out ? out : ".", name,
           (unsigned long long)SDL_GetPerformanceCounter(), runs++);
  if (!spfx_project_create(f->root, "Link", (spfx_diag_sink){collect, &f->reports})) return false;
  char text[8192];
  scene_text(text, sizeof(text), objects);
  char folder[600];
  snprintf(folder, sizeof(folder), "%s/scenes", f->root);
  SDL_CreateDirectory(folder);
  snprintf(folder, sizeof(folder), "%s/scripts", f->root);
  SDL_CreateDirectory(folder);
  fixture_write(f, "scenes/main.scene.toml", text, strlen(text));
  write_script(f, "scripts/player.luau", SCRIPT_ID);
  write_script(f, "scripts/coin.luau", OTHER_ID);
  return fixture_reopen(f);
}

bool fixture_cook(fixture *f, spfx_id asset, blob *out) {
  *out = (blob){0};
  const spfx_asset_source *source = spfx_project_source(f->project);
  const void *data = NULL;
  size_t size = 0;
  spfx_load_state state = SPFX_LOAD_PENDING;
  for (int i = 0; i < 1000 && state == SPFX_LOAD_PENDING; i++) {
    spfx_project_update(f->project);
    state = source->get(source->user, asset, &data, &size);
  }
  if (state != SPFX_LOAD_READY || size < sizeof(spfx_blob_header)) return false;
  spfx_blob_header head;
  memcpy(&head, data, sizeof(head));
  size_t start = (sizeof(head) + (size_t)head.dep_count * sizeof(spfx_id) + 15) / 16 * 16;
  if (head.magic != SPFX_BLOB_MAGIC || head.dep_count > 32 || start + head.payload_size > size) return false;
  memcpy(out->needs, (const uint8_t *)data + sizeof(head), head.dep_count * sizeof(spfx_id));
  out->need_count = head.dep_count;
  out->payload = (spfx_bytes){(const uint8_t *)data + start, head.payload_size};
  return true;
}

bool blob_needs(const blob *b, spfx_id asset) {
  for (uint32_t i = 0; i < b->need_count; i++)
    if (b->needs[i].value == asset.value) return true;
  return false;
}

void fixture_stop(fixture *f) {
  spfx_project_close(f->project);
}

view *view_new(fixture *f) {
  view *v = calloc(1, sizeof(*v));
  v->world = spfx_world_create(&(spfx_world_desc){.diag = {collect, &v->reports}});
  if (!spfx_project_link(f->project, f->scene, v->world)) {
    spfx_world_destroy(v->world);
    v->world = NULL;
  }
  return v;
}

void view_free(fixture *f, view *v) {
  if (v->world) spfx_project_unlink(f->project, v->world);
  spfx_world_destroy(v->world);
  free(v);
}

void check_fresh(fixture *f, const view *v, const char *after, const char *file, int line) {
  view *fresh = view_new(f);
  if (!fresh->world) {
    test_fail(file, line, "after %s: a fresh world could not be filled", after);
    view_free(f, fresh);
    return;
  }
  spfx_allocator heap = {0};
  spfx_bytes a = spfx_cook(v->world, (spfx_entity){0}, f->scene, heap);
  spfx_bytes b = spfx_cook(fresh->world, (spfx_entity){0}, f->scene, heap);
  if (!a.ptr || !b.ptr || a.len != b.len || memcmp(a.ptr, b.ptr, a.len)) {
    char *text = spfx_store_write(f->store, f->scene, NULL);
    test_fail(file, line, "after %s: the linked world cooks to %zu bytes, a fresh one to %zu\n%s", after,
              a.len, b.len, text ? text : "");
    spfx_store_free(f->store, text);
  }
  spfx_cooked_free(heap, a);
  spfx_cooked_free(heap, b);
  view_free(f, fresh);
}
