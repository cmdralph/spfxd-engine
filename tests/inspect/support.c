#include "support.h"

#include "project/project.h"

#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

#define SCENE_ID "2f5kznwj47ta"
#define FOX_OBJ  "25b9ee0zbgj0"
#define POND_OBJ "1hy43kwjrp1x"

static const char SCRIPT[] = "local fields = spfx.fields({\n"
                             "  -- Jumps {} high\n"
                             "  jump_height = spfx.range(2.5, 0, 10, \"m\"),\n"
                             "  direction = spfx.choice(\"left\", \"right\"),\n"
                             "})\n"
                             "local M = { fields = fields }\n"
                             "return M\n";

static const spfx_value_info moods[] = {
    {.name = "calm", .value = 0},
    {.name = "angry", .value = 1},
    {.name = "bored", .was = (const char *const[]){"sleepy", NULL}, .value = 2},
};

#define FIELD(member, of, ...) {.name = #member, .kind = of, .offset = offsetof(feel, member), __VA_ARGS__}

static const spfx_field_info feel_fields[] = {
    FIELD(speed, SPFX_KIND_F32, .size = 4),
    FIELD(lives, SPFX_KIND_U32, .size = 4),
    FIELD(balance, SPFX_KIND_I32, .size = 4),
    FIELD(gravity, SPFX_KIND_F64, .size = 8),
    FIELD(kick, SPFX_KIND_VEC2, .size = 8),
    FIELD(lean, SPFX_KIND_VEC3, .size = 12),
    FIELD(tint, SPFX_KIND_COLOR, .size = 16),
    FIELD(zone, SPFX_KIND_RECT, .size = 16),
    FIELD(mood, SPFX_KIND_ENUM, .size = 4, .values = moods, .value_count = 3),
    FIELD(title, SPFX_KIND_STRING, .size = 16),
    {.name = "slots", .kind = SPFX_KIND_I32, .offset = offsetof(feel, slots), .size = 4, .count = 3},
    FIELD(friend, SPFX_KIND_ENTITY, .size = 8),
    FIELD(sound, SPFX_KIND_ASSET, .size = 8, .asset = "audio"),
    FIELD(secret, SPFX_KIND_F32, .size = 4, .flags = SPFX_FIELD_HIDDEN),
    FIELD(heavy, SPFX_KIND_BOOL, .size = 1),
};

static const spfx_field_meta feel_about[] = {
    {.label = "Running speed", .unit = "m/s", .says = "Runs at {}", .min = 0, .max = 20, .step = 0.5},
    {.min = 0, .max = 9},
    {.min = -5, .max = 5},
    {.doc = "Pulls down.", .unit = "m/s", .min = -100, .max = 100},
    {.min = -1, .max = 1},
    {.min = -1, .max = 1},
    {0},
    {0},
    {0},
    {0},
    {.min = 0, .max = 100},
    {0},
    {0},
    {0},
    {0},
};
static const spfx_item_meta feel_item = {
    .name = "feel", .label = "Game feel", .field_count = BAS_COUNT(feel_fields), .fields = feel_about};
static const spfx_meta feel_meta = {.types = &feel_item, .type_count = 1};
static const spfx_meta *const metas[] = {&feel_meta};

static void take(void *user, const spfx_diag *diag) {
  fixture *f = user;
  if (diag->severity == SPFX_WARNING || diag->severity == SPFX_ERROR) f->warnings++;
  snprintf(f->last_diag, sizeof(f->last_diag), "%s", diag->message);
}

static spfx_type_info feel_type(const spfx_field_info *fields, uint32_t count, uint32_t size) {
  return (spfx_type_info){
      .name = "feel", .version = 1, .size = size, .align = 8, .field_count = count, .fields = fields};
}

static tls_os_status write_file(void *user, const char *root, const char *path, const void *data,
                                size_t size) {
  const fixture *f = user; // The system's own calls ignore it.
  return f->fail_writes ? TLS_OS_DENIED : tls_os_system().write_file(NULL, root, path, data, size);
}

void fixture_write(const char *root, const char *path, const char *text) {
  tls_os os = tls_os_system();
  char folder[256];
  snprintf(folder, sizeof(folder), "%s", path);
  char *slash = strrchr(folder, '/');
  if (slash) {
    *slash = 0;
    CHECK_INT(os.make_folders(os.user, root, folder), TLS_OS_OK);
  }
  CHECK_INT(os.write_file(os.user, root, path, text, strlen(text)), TLS_OS_OK);
}

void fixture_folders(char folder[900], char root[1024], char user[1024]) {
  tls_os os = tls_os_system();
  const char *base = getenv("SPFX_TEST_OUTPUT");
  uint64_t number = 0;
  CHECK_INT(os.random_u64(os.user, &number), TLS_OS_OK);
  snprintf(folder, 900, "%s/inspect-%016llx", base ? base : ".", (unsigned long long)number);
  snprintf(root, 1024, "%s/game", folder);
  snprintf(user, 1024, "%s/user", folder);
  CHECK_INT(os.make_folders(os.user, root, ""), TLS_OS_OK);
  CHECK_INT(os.make_folders(os.user, user, ""), TLS_OS_OK);
}

static void make_project(fixture *f, bool read_only) {
  tls_os os = tls_os_system();
  char user[1024];
  fixture_folders(f->folder, f->root, user);

  char id[SPFX_ID_TEXT_SIZE], script[1024];
  spfx_id_format(SCRIPT_ID, id);
  snprintf(script, sizeof(script), "-- spfx:id %s\n%s", id, SCRIPT);
  fixture_write(f->root, "scripts/walker.luau", script);
  fixture_write(f->root, "sounds/pop.wav", "not really a sound");
  fixture_write(f->root, "project.toml",
                "spfx = \"project 1\"\nid = \"59s346q3d25v\"\nname = \"Test\"\n"
                "start_scene = \"@" SCENE_ID " " SCENE_PATH "\"\n");
  snprintf(script, sizeof(script),
           "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\n\n"
           "[entity." FOX_OBJ "]\nname = \"Fox\"\nfeel.speed = 4.0\n"
           "script.walker.source = \"@%s scripts/walker.luau\"\n\n"
           "[entity." POND_OBJ "]\nname = \"Pond\"\n",
           id);
  fixture_write(f->root, SCENE_PATH, script);

  tls_os faulty = os;
  faulty.write_file = write_file;
  faulty.user = f;
  f->project = prj_open_on(
      &(spfx_project_desc){.root = f->root, .user_dir = user, .diag = {take, f}, .read_only = read_only},
      &faulty);
  CHECK(f->project != NULL);
}

static spfx_id stable_of(const char *object) {
  return spfx_id_derive(spfx_id_parse(SCENE_ID), spfx_id_parse(object));
}

spfx_at fixture_object(const fixture *f, spfx_entity entity) {
  return (spfx_at){spfx_id_parse(SCENE_ID), spfx_id_parse(entity.id == f->pond.id ? POND_OBJ : FOX_OBJ)};
}

const char *fixture_file(fixture *f, const char *path) {
  static char text[4096];
  tls_os os = tls_os_system();
  tls_os_data data;
  text[0] = 0;
  if (os.read_file(os.user, f->root, path, sizeof(text) - 1, (spfx_allocator){0}, &data) == TLS_OS_OK)
    memcpy(text, data.bytes, data.size + 1);
  tls_os_data_free((spfx_allocator){0}, &data);
  return text;
}

static fixture *open_game(bool project, bool read_only) {
  fixture *f = calloc(1, sizeof(*f));
  spfx_diag_sink sink = {take, f};
  if (project) make_project(f, read_only);
  f->world = spfx_world_create(&(spfx_world_desc){.diag = sink});
  spfx_registry *registry = spfx_world_registry(f->world);
  spfx_type_info info = feel_type(feel_fields, BAS_COUNT(feel_fields), sizeof(feel));
  f->feel = spfx_registry_declare(registry, &info);
  f->env = spfx_script_env_create(&(spfx_script_env_desc){.registry = registry, .diag = sink});
  spfx_script_env_set_file(f->env, SCRIPT_ID, "scripts/walker.luau", SCRIPT, strlen(SCRIPT));
  f->script = spfx_script_declare_type(f->env, SCRIPT_ID, registry);
  CHECK(f->feel && f->script);
  f->inspector = spfx_inspector_create(&(spfx_inspector_desc){.project = f->project,
                                                              .scripts = f->env,
                                                              .metas = metas,
                                                              .meta_count = BAS_COUNT(metas),
                                                              .diag = sink});
  f->fox = fixture_spawn(f, project ? stable_of(FOX_OBJ) : FOX_ID);
  if (project) {
    f->pond = spfx_spawn(f->world, &(spfx_spawn_desc){.name = "Pond", .stable_id = stable_of(POND_OBJ)});
  }
  return f;
}

fixture *fixture_open(void) {
  return open_game(false, false);
}

fixture *fixture_open_project(bool read_only) {
  return open_game(true, read_only);
}

void fixture_remove(const char *folder) {
  tls_os os = tls_os_system();
  tls_os_list list;
  if (os.list(os.user, folder, "", NULL, (spfx_allocator){0}, &list) == TLS_OS_OK) {
    // Sorted by path, so from the end each folder is empty when its turn comes.
    for (int i = list.count - 1; i >= 0; i--) os.remove_path(os.user, folder, list.items[i].path);
  }
  tls_os_list_free(&list);
#ifdef _WIN32
  RemoveDirectoryA(folder);
#else
  rmdir(folder);
#endif
}

void fixture_close(fixture *f) {
  spfx_inspector_destroy(f->inspector);
  if (f->project) {
    spfx_project_close(f->project);
    fixture_remove(f->folder);
  }
  spfx_script_env_destroy(f->env);
  spfx_world_destroy(f->world);
  free(f);
}

spfx_entity fixture_spawn(fixture *f, spfx_id stable) {
  spfx_entity fox = spfx_spawn(f->world, &(spfx_spawn_desc){.name = "Fox", .stable_id = stable});
  spfx_sprite_add(f->world, fox, NULL);
  feel start = {.speed = 4, .lives = 3, .gravity = 9.81, .tint = {1, 1, 1, 1}, .title = "hero"};
  spfx_add(f->world, fox, f->feel, &start);
  spfx_add(f->world, fox, f->script, NULL);
  return fox;
}

const spfx_property *fixture_property(fixture *f, spfx_entity entity, const char *key) {
  f->count = spfx_inspect(f->inspector, f->world, entity, f->properties, BAS_COUNT(f->properties));
  for (size_t i = 0; i < f->count && i < BAS_COUNT(f->properties); i++) {
    if (!strcmp(f->properties[i].key, key)) return &f->properties[i];
  }
  test_fail(__FILE__, __LINE__, "there's no property \"%s\"", key);
  return &f->properties[0];
}

void fixture_redefine_feel(fixture *f, bool keep_speed) {
  enum { COUNT = BAS_COUNT(feel_fields) };
  spfx_field_info fields[COUNT + 1];
  uint32_t count = 0;
  fields[count++] = (spfx_field_info){.name = "extra", .kind = SPFX_KIND_VEC3, .size = 12};
  for (int i = keep_speed ? 0 : 1; i < COUNT; i++) fields[count++] = feel_fields[i];
  uint32_t offset = 0;
  for (uint32_t i = 0; i < count; i++) {
    offset = (offset + 7) / 8 * 8;
    fields[i].offset = offset;
    offset += (uint32_t)ins_field_bytes(&fields[i]);
  }
  spfx_type_info info = feel_type(fields, count, (offset + 7) / 8 * 8);
  CHECK_INT(spfx_registry_declare(spfx_world_registry(f->world), &info), f->feel);
}

feel *fixture_feel(fixture *f, spfx_entity entity) {
  return spfx_edit(f->world, entity, f->feel);
}

const feel *fixture_read(fixture *f, spfx_entity entity) {
  return spfx_get(f->world, entity, f->feel);
}

bool fixture_tune_float(fixture *f, spfx_entity entity, const char *key, float value) {
  const spfx_property *property = fixture_property(f, entity, key);
  return spfx_tune(f->inspector, f->world, entity, property, &value);
}

size_t fixture_changes(fixture *f, spfx_tuned *out, size_t max) {
  return spfx_tune_list(f->inspector, out, max);
}
