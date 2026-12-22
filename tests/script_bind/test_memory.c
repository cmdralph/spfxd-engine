// Every binding with memory running out at its first, second, third... allocation. Luau cuts small blocks
// from pages, so refusing pages is not enough: all free blocks are used up first, then a few of one size
// given back.
#include "script_bind/gadget.h"

#include <stdlib.h>

typedef struct counted {
  int64_t blocks, bytes;
} counted;

static void *count_alloc(void *user, void *ptr, size_t old_size, size_t new_size) {
  counted *c = user;
  c->blocks += (new_size != 0) - (ptr != NULL);
  c->bytes += (int64_t)new_size - (ptr ? (int64_t)old_size : 0);
  if (new_size) return realloc(ptr, new_size);
  free(ptr);
  return NULL;
}

// The sizes Luau rounds blocks to. Larger ones come from the allocator, which refuses them all.
static const int sizes[] = {16,  24,  32,  40,  48,  56,  64,  80,  96,  112, 128, 144,
                            160, 176, 192, 208, 224, 240, 256, 288, 320, 352, 384, 416,
                            448, 480, 512, 576, 640, 704, 768, 832, 896, 960, 1024};
#define KIND_COUNT (BAS_COUNT(sizes) * 2)
#define KEEP_MAX   200000

// Blocks of objects and other blocks come from different pages: a userdata takes the one kind, and the
// entries of a table the other.
typedef struct filler {
  int table_ref, all_ref, class_ref, count;
  int first[KIND_COUNT + 1]; // Where in the table each class starts.
  int class_index, until;
} filler;

static int fill_class(lua_State *L) {
  filler *f = lua_tolightuserdata(L, 1);
  int size = sizes[f->class_index / 2];
  if (f->class_index % 2 && size % 16) return 0; // Arrays never have this size.
  lua_getref(L, f->table_ref);
  while (f->count < f->until) {
    if (f->class_index % 2)
      lua_createtable(L, size / 16, 0);
    else if (size == 40 || size == 56)
      lua_pushfstring(L, "%0*d", size - 25, f->count); // A userdata never has this size. All must differ.
    else
      lua_newuserdata(L, (size_t)size - 16);
    lua_rawseti(L, -2, ++f->count);
  }
  return 0;
}

static int fill_all(lua_State *L) {
  filler *f = lua_tolightuserdata(L, 1);
  lua_getref(L, f->class_ref);
  for (int i = 0; i < KIND_COUNT; i++) {
    f->first[i] = f->count;
    f->class_index = i;
    // Some of every size while there is room, so that there are some to give back; then all that are free.
    scr_of(L)->heap.limit = SIZE_MAX / 2;
    f->until = f->count + 120;
    for (int pass = 0; pass < 2; pass++) {
      lua_pushvalue(L, 2);
      lua_pushvalue(L, 1);
      lua_pcall(L, 1, 0, 0);
      lua_settop(L, 2);
      scr_of(L)->heap.limit = scr_of(L)->heap.used;
      f->until = KEEP_MAX;
    }
  }
  f->first[KIND_COUNT] = f->count;
  CHECK(f->count < KEEP_MAX);
  return 0;
}

// All that filling itself needs, so that it leaves no garbage whose blocks would be free afterwards.
static int make_filler(lua_State *L) {
  filler *f = lua_tolightuserdata(L, 1);
  lua_pushcfunction(L, fill_all, "fill");
  f->all_ref = lua_ref(L, -1);
  lua_pushcfunction(L, fill_class, "fill");
  f->class_ref = lua_ref(L, -1);
  lua_createtable(L, KEEP_MAX, 0);
  f->table_ref = lua_ref(L, -1);
  return 0;
}

#define ROOM_MAX (12 << 10) // Less than a page.

// Collects everything, and lets no page be added after that, only `room` bytes of large blocks. The engine's
// own work finds no more than a script does.
static void close_heap(spfx_scripts *scripts, int room) {
  scripts->heap.limit = SIZE_MAX / 2;
  lua_gc(scripts->L, LUA_GCCOLLECT, 0);
  lua_gc(scripts->L, LUA_GCSTOP, 0);
  scripts->collector = (scr_collector){.next_at = SIZE_MAX};
  scripts->heap.limit = scripts->heap.used + (size_t)room;
  scripts->heap.reserve = scripts->heap.burst = 0;
}

// One in eight stays, because Luau returns a page when nothing in it is used.
static void give_back(spfx_scripts *scripts, filler *f, int kind, int count) {
  lua_getref(scripts->L, f->table_ref);
  for (int n = 0; n < count; n++) {
    int i = f->first[kind] + n + n / 7 + 1;
    if (i >= f->first[kind + 1]) break;
    lua_pushnil(scripts->L);
    lua_rawseti(scripts->L, -2, i + 1); // The entry exists, so this needs no memory.
  }
  lua_pop(scripts->L, 1);
}

// Tables given back for their entries were objects themselves. Takes the free blocks of one kind again, until
// a collection frees no more.
static void refill(spfx_scripts *scripts, filler *f, int kind) {
  for (int before = -1; before != f->count;) {
    before = f->count;
    close_heap(scripts, 0);
    f->class_index = kind;
    f->until = KEEP_MAX;
    lua_getref(scripts->L, f->class_ref);
    lua_pushlightuserdata(scripts->L, f);
    lua_pcall(scripts->L, 1, 0, 0);
    lua_settop(scripts->L, 0);
  }
  CHECK(f->count < KEEP_MAX);
}

static void check_clean(rig *r, const char *what) {
  spfx_scripts *s = r->scripts;
  spfx_author author = spfx_author_begin(r->world, (spfx_author){0});
  spfx_author_end(r->world, author);
  if (author.kind || s->depth || s->phase != SCR_IDLE || s->heap.reserve_open || s->running.path ||
      s->loading || s->resolving || lua_gettop(s->L))
    test_fail(__FILE__, __LINE__, "%s: something was left behind", what);
  for (int i = 0; i < BAS_MIN(r->count, BAS_COUNT(r->diags)); i++)
    if (strcmp(r->diags[i].code, "script.memory") != 0) {
      test_fail(__FILE__, __LINE__, "%s: reported as %s: %s", what, r->diags[i].code, r->diags[i].message);
      break;
    }
}

typedef struct operation {
  const char *name;
  bool (*run)(rig *r, void *user);
  void *user;
  void (*check)(rig *r, bool ok, void *user);
  bool catches; // It goes on after an error.
} operation;

static bool kinds_used[KIND_COUNT + 1]; // The last one is that of large blocks.

static void on_allocate(lua_State *L, void *block, size_t old_size, size_t size, uint8_t category, int type,
                        int tag) {
  (void)L, (void)block, (void)old_size, (void)category, (void)tag;
  int i = 0;
  while (i < BAS_COUNT(sizes) && size > (size_t)sizes[i]) i++;
  kinds_used[i < BAS_COUNT(sizes) ? i * 2 + (type == LUA_T_ALL) : KIND_COUNT] = true;
}

// A program whose free blocks are 80 of every kind but this one, of which there are none.
static void open_full(rig *r, filler *f, counted *memory, int kind, void (*open)(rig *r, spfx_scripts_desc)) {
  *memory = (counted){0};
  *f = (filler){0};
  open(r, (spfx_scripts_desc){.allocator = {count_alloc, memory}, .memory_limit = (size_t)256 << 20});
  CHECK(scr_protect(r->scripts, make_filler, f));
  close_heap(r->scripts, 0);
  lua_getref(r->scripts->L, f->all_ref);
  lua_pushlightuserdata(r->scripts->L, f);
  CHECK_INT(lua_pcall(r->scripts->L, 1, 0, 0), LUA_OK);
  for (int i = 0; i < KIND_COUNT; i++) give_back(r->scripts, f, i, i == kind ? 0 : 80);
  if (kind < KIND_COUNT) refill(r->scripts, f, kind);
  r->count = 0;
}

static void close_full(rig *r, const counted *memory, const char *name) {
  r->scripts->heap.limit = (size_t)256 << 20;
  rig_close(r);
  if (memory->blocks || memory->bytes)
    test_fail(__FILE__, __LINE__, "%s: %lld blocks and %lld bytes were lost", name, (long long)memory->blocks,
              (long long)memory->bytes);
}

// Runs it with plenty of free blocks of all sizes but one, and with 0, 1, 2... of that one until it succeeds.
// So every allocation is once the one that fails. A first run finds the sizes it uses at all.
static int fail_everywhere(const char *name, void (*open)(rig *r, spfx_scripts_desc desc), operation op) {
  rig r;
  counted memory;
  filler f;
  open_full(&r, &f, &memory, KIND_COUNT, open);
  close_heap(r.scripts, ROOM_MAX);
  memset(kinds_used, 0, sizeof(kinds_used));
  lua_callbacks(r.scripts->L)->onallocate = on_allocate;
  CHECK(op.run(&r, op.user));
  lua_callbacks(r.scripts->L)->onallocate = NULL;
  close_full(&r, &memory, name);

  int failures = 0;
  for (int kind = 0; kind <= KIND_COUNT; kind++) {
    if (!kinds_used[kind]) continue;
    open_full(&r, &f, &memory, kind, open);
    bool done = false;
    for (int given = 0; given < 60 && !done; given++) {
      if (kind < KIND_COUNT)
        give_back(r.scripts, &f, kind, given); // One more block of this size than before.
      close_heap(r.scripts, kind < KIND_COUNT ? ROOM_MAX : ROOM_MAX / 59 * given);
      bool ok = op.run(&r, op.user);
      check_clean(&r, name);
      if (op.check) op.check(&r, ok, op.user);
      done = ok && !r.count;
      // Of the blocks that are no objects, some have a size that nothing here can use up (fill_class), and
      // some Luau only tries to get and can do without.
      bool missable = kind < KIND_COUNT && kind % 2 == 0 && !op.catches;
      if (given == 0 && done && missable)
        test_fail(__FILE__, __LINE__, "%s used blocks of kind %d, but did not miss them", name, kind);
      failures += !done;
      r.count = 0;
      scr_repeats_flush(r.scripts, true);
      r.count = 0;
    }
    if (!done) test_fail(__FILE__, __LINE__, "%s never succeeded with blocks of kind %d", name, kind);
    close_full(&r, &memory, name);
  }
  return failures;
}

// ---- Bindings ----

static const char *const bodies[][2] = {
    {"nothing", "return 1"},
    {"transform", "e.position = vector.create(1, 2, 3) return e.x + e.position.y + e.rotation.z"},
    {"name", "e.name = 'Longer name ' .. e.x return e.name"},
    {"add", "e:add('gadget', {number = 1, label = 'abc', mode = 'walk'}) return e.gadget.mode"},
    {"add_tag", "e:add('some_new_tag') return e:has('some_new_tag') and count('some_new_tag')"},
    {"remove", "e:add('gadget') e:remove('gadget') return e.gadget"},
    {"children", "return #e:children()"},
    {"find", "return e:find('Child') and e:find('Child/Deep')"},
    {"parent", "return e:find('Child').parent == e"},
    {"each", "local n = 0 for o in each('thing') do n += o.x end return n"},
    {"nearest", "return nearest('thing', vector.zero)"},
    {"variable", "e:set('health', e:get('health') + 1) return e:get('health')"},
    {"fields", "self.health += 1 self.title = 'text ' .. self.health self.mood = 'walk' return self.title .. "
               "self.mood"},
    {"state", "self.list[#self.list + 1] = {1, 2, 3} return #self.list"},
    {"need", "self.gadget.number = 5 return self.gadget.label"},
    {"function", "e:hurt(1) return add_up(1, 2)"},
    {"function_value", "return e.hurt, e.find"},
    {"color", "return tostring(color.rgb(1, 0, 0)) .. tostring(color.hex('#112233'))"},
    {"icon", "local i = e.gadget self.icon = self.icon return tostring(self.icon)"},
    {"print", "print('a', e, 1.5, {}) return 1"},
    {"run",
     "self:run(function() wait(1) end) self:run_once('a', function() wait(1) end) self:stop('a') return 1"},
    {"wait", "wait() wait_until(function() return self.health > 1e9 end)"},
    {"strings", "local s = ('a b c'):rep(3) return #s:split(' ') + #s:gsub('a', 'bb') + (s:find('c') or 0)"},
    {"tables", "local t = {3, 1, 2} table.sort(t) return table.concat(table.move(t, 1, 3, 2))"},
    {"random", "return math.random() + math.random(5)"},
    {"coroutine", "local f = coroutine.wrap(function() coroutine.yield(1) return 2 end) return f() + f()"},
    {"catch", "local ok = pcall(function() e:add('gadget', {number = 'a'}) end) return ok"},
};

static void open_bodies(rig *r, spfx_scripts_desc desc) {
  static spfx_registry *registry; // One for all tests: making it takes longer than they do.
  if (!registry) registry = gadget_registry();
  rig_open_with(r, registry, desc);
  payload_desc script = {.id = 1,
                         .needs = {"gadget"},
                         .fields = {NUMBER_FIELD("health", 5),
                                    {.name = "title", .kind = SPFX_KIND_STRING, .capacity = 64},
                                    {.name = "mood", .kind = SPFX_KIND_ENUM, .choices = {"idle", "walk"}},
                                    {.name = "icon", .kind = SPFX_KIND_ASSET, .asset_kind = "image"}}};
  static char source[16384];
  int at =
      snprintf(source, sizeof(source),
               "local T = {fields = spfx.fields { gadget = spfx.need.gadget, list = spfx.state({}) }}\n");
  for (int i = 0; i < BAS_COUNT(bodies); i++)
    at += snprintf(source + at, sizeof(source) - (size_t)at,
                   "function T.do_%s(self) local e = self.entity %s end\n", bodies[i][0], bodies[i][1]);
  snprintf(source + at, sizeof(source) - (size_t)at, "return T");
  CHECK(rig_load(r, script, source, NULL));
  spfx_entity e = rig_spawn(r, "Root", 1);
  spfx_entity child = spfx_spawn(r->world, &(spfx_spawn_desc){.name = "Child", .parent = e});
  spfx_spawn(r->world, &(spfx_spawn_desc){.name = "Deep", .parent = child});
  spfx_add(r->world, child, spfx_tag(r->world, "thing"), NULL);
  rig_tick(r, 1);
  CHECK_QUIET(r);
}

static bool run_body(rig *r, void *user) {
  char name[64];
  snprintf(name, sizeof(name), "do_%s", (const char *)user);
  bool ok = spfx_script_call(r->scripts, spfx_find(r->world, (spfx_entity){0}, "Root"), (spfx_id){1}, name,
                             NULL, 0, NULL);
  if (!strcmp(user, "print") && ok) r->count = 0; // What it prints is no failure.
  // Undo what it did, so that the next try starts from the same place.
  spfx_entity root = spfx_find(r->world, (spfx_entity){0}, "Root");
  if (!root.id) root = spfx_first_child(r->world, (spfx_entity){0});
  if (!strncmp(user, "name", 4)) {
    spfx_type type = spfx_scripts_type(r->scripts, (spfx_id){1});
    for (spfx_row row = {0}; spfx_next(r->world, type, &row);) spfx_set_name(r->world, row.entity, "Root");
  }
  scr_module *module = r->scripts->modules.items[0];
  for (int i = 0; i < module->instances.count; i++) scr_tasks_cancel(r->scripts, module->instances.items[i]);
  scr_tasks_sweep(r->scripts);
  return ok;
}

// A failed `add` must not leave a component with half of its values.
static void check_added(rig *r, bool ok, void *user) {
  (void)user;
  spfx_type type = spfx_type_named(r->world, "gadget");
  spfx_entity e = spfx_find(r->world, (spfx_entity){0}, "Root");
  const gadget *g = spfx_get(r->world, e, type);
  CHECK(g != NULL);
  if (!g) return;
  bool all = g->number == 1 && g->mode == 3 && !strcmp(g->label, "abc");
  bool none = g->number == 10 && g->mode == 0 && !strcmp(g->label, "new");
  CHECK(ok ? all : all || none);
  *(gadget *)spfx_edit(r->world, e, type) = (gadget){.number = 10, .label = "new"};
}

TEST(memory_runs_out_in_every_binding) {
  for (int i = 0; i < BAS_COUNT(bodies); i++) {
    char *name = (char *)(uintptr_t)bodies[i][0];
    int failures = fail_everywhere(
        name, open_bodies,
        (operation){name, run_body, name, strcmp(name, "add") ? NULL : check_added, !strcmp(name, "catch")});
    if (failures < 3)
      test_fail(__FILE__, __LINE__, "%s failed only %d times: is anything tested?", name, failures);
  }
}

// ---- Loading ----

static bool run_load(rig *r, void *user) {
  bool ok = spfx_scripts_load(r->scripts, user, 1, NULL);
  if (ok) r->count = 0; // It says which fields are gone.
  return ok;
}

static void check_loaded(rig *r, bool ok, void *user) {
  (void)user;
  spfx_entity e = spfx_find(r->world, (spfx_entity){0}, "Root");
  CHECK_NEAR(rig_number(r, e, 1, "health"), 5, 0);
  CHECK_NEAR(rig_number(r, e, 1, "extra"), ok ? 2 : -12345, 0);
}

TEST(memory_runs_out_while_loading) {
  payload_desc desc = {.id = 1, .fields = {NUMBER_FIELD("health", 9), NUMBER_FIELD("extra", 2)}};
  // `health` was 5 by default and becomes 9 for whoever did not change it; so change it.
  desc.fields[0].number[0] = 5;
  spfx_bytes payload =
      rig_build(desc, "local best = 0 local T = {fields = spfx.fields { all = spfx.state({1, {2}}), more = "
                      "spfx.state('x') }} function T.tick(self) best += 1 end return T");
  int failures = fail_everywhere("load", open_bodies, (operation){"load", run_load, &payload, check_loaded});
  CHECK(failures > 10);
  free((void *)payload.ptr);
}

// ---- Instances and ticks ----

static bool run_tick(rig *r, void *user) {
  (void)user;
  spfx_entity e = rig_spawn(r, "New", 1);
  rig_tick(r, 1);
  bool ok = r->count == 0;
  spfx_despawn(r->world, e);
  scr_repeats_flush(r->scripts, true);
  return ok;
}

TEST(memory_runs_out_for_new_instances) {
  CHECK(fail_everywhere("tick", open_bodies, (operation){"tick", run_tick, NULL, NULL}) > 3);
}
