// Files that can't be read: said once, never taken for files that aren't there, and mended without a restart.
#include "fixture.h"

#include <spfx/world.h>

#define IMAGE_ID    "7e6szaeavsnt"
#define MATERIAL_ID "1fv4dk79q9g8"
#define OTHER_ID    "3f5kznwj47ta"
#define SCRIPT_ID   "5th82f7ag3bc"

typedef struct hearing {
  int count, line;
  char path[256], code[64], message[400], hint[256]; // Of the last one.
} hearing;

static void hear(void *user, const spfx_diag *diag) {
  hearing *h = user;
  h->count++;
  h->line = diag->line;
  snprintf(h->path, sizeof(h->path), "%s", diag->path ? diag->path : "");
  snprintf(h->code, sizeof(h->code), "%s", diag->code ? diag->code : "");
  snprintf(h->message, sizeof(h->message), "%s", diag->message ? diag->message : "");
  snprintf(h->hint, sizeof(h->hint), "%s", diag->hint ? diag->hint : "");
  if (getenv("SPFX_TEST_SAY"))
    printf("  %s:%d: %s: %s (%s)\n", h->path, h->line, h->code, h->message, h->hint);
}

// One way to damage one kind of file.
typedef struct damage {
  const char *id, *path, *good, *bad;
  int line;
} damage;

static const unsigned char PIXEL[] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52, 0x00,
    0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x06, 0x00, 0x00, 0x00, 0x1f, 0x15, 0xc4, 0x89, 0x00,
    0x00, 0x00, 0x0b, 0x49, 0x44, 0x41, 0x54, 0x78, 0xda, 0x63, 0x60, 0x00, 0x02, 0x00, 0x00, 0x05, 0x00,
    0x01, 0xe9, 0xfa, 0xdc, 0xd8, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82};

#define ONE       "scenes/one.scene.toml"
#define ONE_GOOD  "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\n"
#define TWO       "scenes/two.scene.toml"
#define TWO_GOOD  "spfx = \"scene 1\"\nid = \"" OTHER_ID "\"\n\n[entity.25b9ee0zbgj0]\nname = \"Fox\"\n"
#define RED       "materials/red.material.toml"
#define RED_GOOD  "spfx = \"material 1\"\nid = \"" MATERIAL_ID "\"\nroughness = 0.5\n"
#define META      "art/hero.png.meta.toml"
#define META_GOOD "spfx = \"asset 1\"\nid = \"" IMAGE_ID "\"\n"
#define LUA       "scripts/fox.luau"
#define LUA_GOOD  "-- spfx:id " SCRIPT_ID "\nreturn {}\n"

static const damage damages[] = {
    // The start scene, and what `sample` ran into.
    {SCENE_ID, ONE, ONE_GOOD, "spfx = \"scene\nid = \"" SCENE_ID "\"\n", 1},
    {SCENE_ID, ONE, ONE_GOOD, "spfx = \"scene 1\"\nid = \"" SCENE_ID "\n", 2},
    {SCENE_ID, ONE, ONE_GOOD, "spfx = \"scene 99\"\nid = \"" SCENE_ID "\"\n", 1},
    // The line that says what it is stands there, but can't be kept because of the one above it.
    {SCENE_ID, ONE, ONE_GOOD, "# \xff\nspfx = \"scene 1\"\nid = \"" SCENE_ID "\"\n", 1},
    // Another one, with several mistakes and with a merge that was never finished.
    {OTHER_ID, TWO, TWO_GOOD,
     "spfx = \"scene 1\nid = \"" OTHER_ID "\"\n[entity.25b9ee0zbgj0]\nname = \"Fox\n", 1},
    {OTHER_ID, TWO, TWO_GOOD, "spfx = \"scene 1\"\nid = \"" OTHER_ID "\"\nname = \"Two\n", 3},
    {OTHER_ID, TWO, TWO_GOOD,
     "<<<<<<< ours\nspfx = \"scene 1\"\n=======\nspfx = \"scene 1\"\n>>>>>>> theirs\nid = \"" OTHER_ID "\"\n",
     1},
    {MATERIAL_ID, RED, RED_GOOD, "spfx = \"material\nid = \"" MATERIAL_ID "\"\nroughness = 0.5\n", 1},
    {MATERIAL_ID, RED, RED_GOOD, "spfx = \"material 1\"\nid = \"" MATERIAL_ID "\"\nroughness = = 1\n", 3},
    {IMAGE_ID, META, META_GOOD, "spfx = \"asset\nid = \"" IMAGE_ID "\"\n", 1},
    {IMAGE_ID, META, META_GOOD, "spfx = \"asset 1\"\nid = \"" IMAGE_ID "\"\nfilter = \"near\n", 3},
    {SCRIPT_ID, LUA, LUA_GOOD, "-- spfx:id " SCRIPT_ID "\nreturn {} -- \xff\n", 2},
};

typedef struct game {
  fixture f;
  hearing heard;
} game;

static void game_files(game *g) {
  *g = (game){0};
  fixture_new(&g->f, "damage");
  put(&g->f, ONE, ONE_GOOD);
  put(&g->f, TWO, TWO_GOOD);
  put(&g->f, RED, RED_GOOD);
  put(&g->f, META, META_GOOD);
  put(&g->f, LUA, LUA_GOOD);
  put_bytes(g->f.root, "art/hero.png", PIXEL, sizeof(PIXEL));
}

static bool game_open(game *g) {
  g->f.project = spfx_project_open(
      &(spfx_project_desc){.root = g->f.root, .user_dir = g->f.user, .diag = {hear, &g->heard}});
  return g->f.project != NULL;
}

static spfx_load_state load(game *g, const char *id) {
  const spfx_asset_source *source = spfx_project_source(g->f.project);
  const void *blob;
  size_t size;
  spfx_load_state state = SPFX_LOAD_PENDING;
  Uint64 end = SDL_GetTicks() + 10000;
  while ((state = source->get(source->user, id_of(id), &blob, &size)) == SPFX_LOAD_PENDING &&
         SDL_GetTicks() < end)
    spfx_project_update(g->f.project);
  return state;
}

static bool told(game *g, const char *id) { // Whether the source names it as changed.
  const spfx_asset_source *source = spfx_project_source(g->f.project);
  spfx_id changed;
  bool found = false;
  for (int i = 0; i < 100 && !found; i++) {
    while (source->changed(source->user, &changed)) found |= changed.value == id_of(id).value;
    SDL_Delay(1);
  }
  return found;
}

// One message that says where and what, and nothing else since the last time.
static void check_said_once(game *g, const damage *d, int at) {
  if (g->heard.count != 1 || g->heard.line != d->line || strcmp(g->heard.path, d->path) != 0 ||
      !g->heard.message[0] || !g->heard.hint[0])
    test_fail(__FILE__, at, "%s, line %d: %d messages, the last for %s:%d: %s: %s", d->path, d->line,
              g->heard.count, g->heard.path, g->heard.line, g->heard.code, g->heard.message);
  g->heard = (hearing){0};
}

static void check_silent(game *g, const damage *d, int at) {
  if (g->heard.count)
    test_fail(__FILE__, at, "%s, line %d: %d messages, the last for %s:%d: %s: %s", d->path, d->line,
              g->heard.count, g->heard.path, g->heard.line, g->heard.code, g->heard.message);
  g->heard = (hearing){0};
}

static bool present(const game *g, const char *id) {
  spfx_asset_info info;
  return spfx_project_asset(g->f.project, id_of(id), &info) && !info.missing;
}

TEST(damage_at_the_start_is_said_once_and_can_be_mended) {
  for (int i = 0; i < BAS_COUNT(damages); i++) {
    const damage *d = &damages[i];
    game g;
    game_files(&g);
    put(&g.f, d->path, d->bad);
    CHECK(game_open(&g));
    if (!g.f.project) return;
    check_said_once(&g, d, __LINE__);
    CHECK(present(&g, d->id));
    CHECK_INT(load(&g, d->id), SPFX_LOAD_FAILED);
    CHECK_INT(load(&g, d->id), SPFX_LOAD_FAILED);
    look_again(&g.f);
    CHECK_INT(spfx_project_check(g.f.project), 1);
    CHECK_INT(spfx_project_check(g.f.project), 1);
    spfx_project_find(g.f.project, d->path);
    check_silent(&g, d, __LINE__);

    told(&g, d->id);
    put(&g.f, d->path, d->good);
    look_again(&g.f);
    CHECK(told(&g, d->id));
    CHECK_INT(load(&g, d->id), SPFX_LOAD_READY);
    CHECK_INT(spfx_project_check(g.f.project), 0);
    check_silent(&g, d, __LINE__);
    fixture_end(&g.f);
  }
}

TEST(damage_while_open_is_said_once_and_the_last_version_stays) {
  for (int i = 0; i < BAS_COUNT(damages); i++) {
    const damage *d = &damages[i];
    for (int loaded = 0; loaded < 2; loaded++) {
      game g;
      game_files(&g);
      CHECK(game_open(&g));
      if (!g.f.project) return;
      if (loaded) CHECK_INT(load(&g, d->id), SPFX_LOAD_READY);
      check_silent(&g, d, __LINE__);
      heard(&g.f, SPFX_PROJECT_NONE, (spfx_id){0});
      put(&g.f, d->path, d->bad);
      look_again(&g.f);
      CHECK(heard(&g.f, SPFX_PROJECT_DAMAGED, id_of(d->id)));
      check_said_once(&g, d, __LINE__);
      CHECK(present(&g, d->id));
      CHECK_INT(load(&g, d->id), loaded ? SPFX_LOAD_READY : SPFX_LOAD_FAILED);
      CHECK_INT(spfx_project_check(g.f.project), 1);
      look_again(&g.f);
      check_silent(&g, d, __LINE__);

      // Another change that doesn't help is said again.
      char worse[512];
      snprintf(worse, sizeof(worse), "%s\n", d->bad);
      put(&g.f, d->path, worse);
      look_again(&g.f);
      CHECK_INT(load(&g, d->id), loaded ? SPFX_LOAD_READY : SPFX_LOAD_FAILED);
      check_said_once(&g, d, __LINE__);

      put(&g.f, d->path, d->good);
      look_again(&g.f);
      CHECK_INT(load(&g, d->id), SPFX_LOAD_READY);
      CHECK_INT(spfx_project_check(g.f.project), 0);
      check_silent(&g, d, __LINE__);
      fixture_end(&g.f);
    }
  }
}

// Objects are read when the file is used, so opening a project stays quick.
TEST(damage_in_an_object_is_said_when_the_scene_is_used) {
  static const damage d = {OTHER_ID, TWO, TWO_GOOD,
                           "spfx = \"scene 1\"\nid = \"" OTHER_ID
                           "\"\n\n[entity.25b9ee0zbgj0]\nname = \"Fox\n\n[entity.096q14dr9gpq]\na = = 1\n",
                           5};
  for (int check_first = 0; check_first < 2; check_first++) {
    game g;
    game_files(&g);
    put(&g.f, d.path, d.bad);
    // Its objects can't all be read, which is no reason to miss one.
    put(&g.f, ONE,
        ONE_GOOD "other = \"@" OTHER_ID "#25b9ee0zbgj0\"\nthird = \"@" OTHER_ID "#35b9ee0zbgj0\"\n");
    CHECK(game_open(&g));
    if (check_first)
      CHECK_INT(spfx_project_check(g.f.project), 1);
    else
      CHECK_INT(load(&g, d.id), SPFX_LOAD_FAILED);
    check_said_once(&g, &d, __LINE__);
    CHECK_INT(load(&g, d.id), SPFX_LOAD_FAILED);
    CHECK_INT(spfx_project_check(g.f.project), 1);
    check_silent(&g, &d, __LINE__);
    put(&g.f, ONE, ONE_GOOD);
    put(&g.f, d.path, d.good);
    look_again(&g.f);
    CHECK_INT(load(&g, d.id), SPFX_LOAD_READY);
    CHECK_INT(spfx_project_check(g.f.project), 0);
    check_silent(&g, &d, __LINE__);
    fixture_end(&g.f);
  }
}

TEST(damage_moves_with_its_file) {
  static const damage d = {OTHER_ID, TWO, TWO_GOOD, "spfx = \"scene\nid = \"" OTHER_ID "\"\n", 1};
  game g;
  game_files(&g);
  put(&g.f, d.path, d.bad);
  CHECK(game_open(&g));
  check_said_once(&g, &d, __LINE__);
  move(&g.f, TWO, "levels/two.scene.toml");
  look_again(&g.f);
  CHECK_INT(load(&g, d.id), SPFX_LOAD_FAILED);
  check_silent(&g, &d, __LINE__);
  drop(&g.f, "levels/two.scene.toml");
  look_again(&g.f);
  CHECK_INT(load(&g, d.id), SPFX_LOAD_UNKNOWN); // Now it is missing.
  check_silent(&g, &d, __LINE__);
  fixture_end(&g.f);
}

// The ID stood in the damaged file or was known, so a save must not touch the file.
TEST(damage_is_never_saved_over) {
  static const char bad[] = "spfx = \"asset 1\"\nid = = 1\n";
  game g;
  game_files(&g);
  CHECK(game_open(&g));
  put(&g.f, META, bad);
  look_again(&g.f);
  CHECK(present(&g, IMAGE_ID));
  spfx_store *store = spfx_project_store(g.f.project);
  spfx_id scene = spfx_project_find(g.f.project, ONE);
  CHECK(spfx_doc_set(store, (spfx_at){.doc = scene}, "picture", "\"@" IMAGE_ID " art/hero.png\""));
  CHECK(spfx_project_save(g.f.project));
  CHECK_STR(text_of(&g.f, META), bad);
  fixture_end(&g.f);
}

TEST(damage_of_the_settings) {
  static const char bad[] = "spfx = \"project 1\"\nid = \"" PROJECT_ID "\"\nname = \"Test\n";
  static const damage d = {PROJECT_ID, PRJ_FILE, NULL, bad, 3};
  game g;
  game_files(&g);
  char good[1024];
  snprintf(good, sizeof(good), "%s", text_of(&g.f, PRJ_FILE));
  put(&g.f, PRJ_FILE, bad);
  CHECK(game_open(&g));
  check_said_once(&g, &d, __LINE__);
  CHECK_INT(load(&g, d.id), SPFX_LOAD_FAILED);
  put(&g.f, PRJ_FILE, good);
  look_again(&g.f);
  CHECK_INT(load(&g, d.id), SPFX_LOAD_READY);
  check_silent(&g, &d, __LINE__);
  put(&g.f, PRJ_FILE, "spfx = \"project\n");
  look_again(&g.f);
  CHECK_INT(g.heard.count, 1);
  CHECK_INT(g.heard.line, 1);
  CHECK_INT(load(&g, d.id), SPFX_LOAD_READY);
  fixture_close(&g.f);
  // Without that line nothing says what the folder is, so it doesn't open, but the reason is the real one.
  g.heard = (hearing){0};
  CHECK(!game_open(&g));
  CHECK_INT(g.heard.count, 1);
  CHECK_INT(g.heard.line, 1);
  CHECK_STR(g.heard.code, "document.syntax");
  fixture_end(&g.f);
}

// A TOML file without our first line is another program's, until something in the project means it.
TEST(damage_of_a_file_that_does_not_say_what_it_is) {
  static const damage d = {SCENE_ID, ONE, ONE_GOOD, "id = \"" SCENE_ID "\"\nspeed = 1\n", 1};
  for (int way = 0; way < 3; way++) {
    game g;
    game_files(&g);
    put(&g.f, d.path,
        way == 2 ? "speed = 1\n" : d.bad); // The last is only known by the path in the reference.
    CHECK(game_open(&g));
    check_silent(&g, &d, __LINE__);
    if (way == 1) CHECK_INT(load(&g, d.id), SPFX_LOAD_FAILED);
    if (way != 1) CHECK_INT(spfx_project_check(g.f.project), 1); // The project's start scene.
    check_said_once(&g, &d, __LINE__);
    if (way != 2) CHECK_INT(load(&g, d.id), SPFX_LOAD_FAILED);
    CHECK_INT(spfx_project_check(g.f.project), 1);
    check_silent(&g, &d, __LINE__);
    put(&g.f, d.path, d.good);
    look_again(&g.f);
    CHECK_INT(load(&g, d.id), SPFX_LOAD_READY);
    CHECK_INT(spfx_project_check(g.f.project), 0);
    check_silent(&g, &d, __LINE__);
    fixture_end(&g.f);
  }
  // A scene that was known stays one.
  game g;
  game_files(&g);
  CHECK(game_open(&g));
  put(&g.f, d.path, d.bad);
  look_again(&g.f);
  check_said_once(&g, &d, __LINE__);
  CHECK_INT(load(&g, d.id), SPFX_LOAD_FAILED);
  check_silent(&g, &d, __LINE__);
  fixture_end(&g.f);
}

TEST(damage_is_not_seen_in_files_of_others) {
  static const damage none = {.path = "tools.toml"};
  game g;
  game_files(&g);
  put(&g.f, "tools.toml", "[[lists]]\nname = \"x\n");
  put(&g.f, "scripts/selene.toml", "std = \"luau\"\n");
  CHECK(game_open(&g));
  CHECK_INT(spfx_project_check(g.f.project), 0);
  put(&g.f, "tools.toml", "[[lists]]\nname = \"y\n");
  look_again(&g.f);
  CHECK_INT(spfx_project_check(g.f.project), 0);
  check_silent(&g, &none, __LINE__);
  fixture_end(&g.f);
}

// A world that shows the scene follows the mended text, also when the line that says what the file is was
// broken.
TEST(damage_is_mended_in_a_linked_world) {
  static const damage linked[] = {
      {OTHER_ID, TWO, TWO_GOOD,
       "spfx = \"scene 1\"\nid = \"" OTHER_ID "\"\n\n[entity.25b9ee0zbgj0]\nname = \"Fox\n", 5},
      {OTHER_ID, TWO, TWO_GOOD,
       "# \xff\nspfx = \"scene 1\"\nid = \"" OTHER_ID "\"\n\n[entity.25b9ee0zbgj0]\nname = \"Wolf\"\n", 1},
      {OTHER_ID, TWO, TWO_GOOD,
       "spfx = \"scene 99\"\nid = \"" OTHER_ID "\"\n\n[entity.25b9ee0zbgj0]\nname = \"Wolf\"\n", 1},
  };
  for (int i = 0; i < BAS_COUNT(linked); i++) {
    const damage *d = &linked[i];
    game g;
    game_files(&g);
    put(&g.f, d->path, d->bad);
    CHECK(game_open(&g));
    spfx_world *world = spfx_world_create(NULL);
    CHECK(spfx_project_link(g.f.project, id_of(d->id), world));
    check_said_once(&g, d, __LINE__);
    CHECK(!spfx_find(world, (spfx_entity){0}, "Fox").id);
    put(&g.f, d->path, d->good);
    look_again(&g.f);
    CHECK(spfx_find(world, (spfx_entity){0}, "Fox").id != 0);
    CHECK(!spfx_find(world, (spfx_entity){0}, "Wolf").id);
    check_silent(&g, d, __LINE__);
    spfx_project_unlink(g.f.project, world);
    spfx_world_destroy(world);
    fixture_end(&g.f);
  }
}

// Without a type there is no scene to show yet. Asking again once it is mended is enough.
TEST(damage_that_hides_the_type_keeps_a_scene_from_being_linked) {
  static const damage d = {OTHER_ID, TWO, TWO_GOOD, "spfx = \"scene 1\nid = \"" OTHER_ID "\"\n", 1};
  game g;
  game_files(&g);
  put(&g.f, d.path, d.bad);
  CHECK(game_open(&g));
  spfx_world *world = spfx_world_create(NULL);
  CHECK(!spfx_project_link(g.f.project, id_of(d.id), world));
  check_said_once(&g, &d, __LINE__);
  put(&g.f, d.path, d.good);
  look_again(&g.f);
  CHECK(spfx_project_link(g.f.project, id_of(d.id), world));
  CHECK(spfx_find(world, (spfx_entity){0}, "Fox").id != 0);
  check_silent(&g, &d, __LINE__);
  spfx_project_unlink(g.f.project, world);
  spfx_world_destroy(world);
  fixture_end(&g.f);
}

// Nobody can tell which asset it is before it is mended, but then whoever asked for it gets it.
TEST(damage_that_hides_the_id) {
  static const damage d = {OTHER_ID, TWO, TWO_GOOD, "spfx = \"scene 1\"\nid = = 1\n", 2};
  game g;
  game_files(&g);
  put(&g.f, d.path, d.bad);
  CHECK(game_open(&g));
  check_said_once(&g, &d, __LINE__);
  CHECK_INT(load(&g, d.id), SPFX_LOAD_UNKNOWN);
  put(&g.f, d.path, d.good);
  look_again(&g.f);
  CHECK(told(&g, d.id));
  CHECK_INT(load(&g, d.id), SPFX_LOAD_READY);
  check_silent(&g, &d, __LINE__);
  fixture_end(&g.f);
}
