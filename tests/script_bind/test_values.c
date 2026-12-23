// Every kind of field, in and out, of a component and of a script; and what is refused.
#include "script_bind/gadget.h"

typedef struct bench {
  spfx_registry *registry;
  rig r;
} bench;

static void open(bench *b) {
  b->registry = gadget_registry();
  rig_open_with(&b->r, b->registry, (spfx_scripts_desc){0});
}

static void shut(bench *b) {
  rig_close(&b->r);
  spfx_registry_destroy(b->registry);
}

// Runs a body that returns true if all is well.
static void check_true(rig *r, uint64_t id, const char *body, int line) {
  spfx_script_value value;
  bool ok = rig_run(r, id, body, &value);
  if (ok && value.kind == SPFX_KIND_BOOL && value.as.boolean && !r->count) return;
  test_fail(__FILE__, line, "not true, or not quiet: %s", body);
  rig_dump(r);
  r->count = 0;
}

TEST(value_component_fields) {
  bench b;
  open(&b);
  static const char *const bodies[] = {
      "e:add('gadget') return e.gadget.number == 10 and e.gadget.label == 'new' and e.gadget.mode == 'idle'",
      "g.number = 2.5 g.fine = 1e300 g.whole = -7 g.count = 4e9 "
      "return g.number == 2.5 and g.fine == 1e300 and g.whole == -7 and g.count == 4e9",
      "g.open = true return g.open == true",
      "g.place = vector.create(1, 2, 3) return g.place == vector.create(1, 2, 3) and g.place_y == 2",
      "g.place_z = 9 return g.place == vector.create(0, 0, 9)",
      "g.flat = vector.create(4, 5, 6) return g.flat == vector.create(4, 5, 0) and g.flat_x == 4",
      "g.flat_y = 8 return g.flat.y == 8",
      "g.area_x = 1 g.area_y = 2 g.area_w = 3 g.area_h = 4 return g.area_w == 3 and g.area_h == 4",
      "g.tint = color.rgb(1, 0, 0, 1) return g.tint == color.red and g.tint.r == 1 and g.tint.b == 0",
      "g.tint = color.hex('#ff800080') return math.abs(g.tint.g - 0.5) < 0.01 and math.abs(g.tint.a - 0.5) < "
      "0.01",
      "return color.hex('ffffff') == color.white and tostring(color.black) == '#000000ff'",
      "g.mode = 'walk' g.big_mode = 'walk' return g.mode == 'walk' and g.big_mode == 'walk'",
      "g.label = 'twelve char' return g.label == 'twelve char' and #g.label == 11",
      "g.label = 'gr\\u{fc}n' return g.label == 'gr\\u{fc}n'",
      "g.owner = e local same = g.owner == e g.owner = nil return same and not g.owner.alive",
      "local none = g.icon g.icon = nil g.icon = none return g.icon == none",
      "return typeof(e) == 'Entity' and typeof(g) == 'Component' and typeof(self) == 'Self' and "
      "typeof(color.red) == 'Color' and typeof(g.icon) == 'Asset'",
      "local field = 'num' .. 'ber' g[field] = 3 return g[field] == 3",
  };
  for (int i = 0; i < BAS_COUNT(bodies); i++) {
    char body[512];
    snprintf(body, sizeof(body), "local e = self.entity e:add('gadget') local g = e.gadget %s", bodies[i]);
    check_true(&b.r, (uint64_t)i + 1, body, __LINE__);
  }
  shut(&b);
}

static const payload_desc every_field = {
    .id = 100,
    .path = "scripts/player.luau",
    .fields = {{.name = "speed", .kind = SPFX_KIND_F64, .number = {6.5}},
               {.name = "lives", .kind = SPFX_KIND_I32, .number = {3}},
               {.name = "open", .kind = SPFX_KIND_BOOL, .number = {1}},
               {.name = "home", .kind = SPFX_KIND_VEC3, .number = {1, 2, 3}},
               {.name = "tint", .kind = SPFX_KIND_COLOR, .number = {1, 0, 0, 1}},
               {.name = "title", .kind = SPFX_KIND_STRING, .capacity = 8, .text = "hello"},
               {.name = "mood", .kind = SPFX_KIND_ENUM, .choices = {"idle", "walk"}, .number = {1}},
               {.name = "target", .kind = SPFX_KIND_ENTITY},
               {.name = "icon", .kind = SPFX_KIND_ASSET, .asset_kind = "image", .asset = {77}}}};

TEST(value_script_fields) {
  rig r;
  rig_open(&r);
  CHECK(rig_load(
      &r, every_field,
      "local T = {}\n"
      "function T.read(self)\n"
      "  return self.speed == 6.5 and self.lives == 3 and self.open and self.home_y == 2 and\n"
      "    self.home == vector.create(1, 2, 3) and self.tint == color.red and self.title == 'hello' and\n"
      "    self.mood == 'walk' and not self.target.alive\n"
      "end\n"
      "function T.write(self)\n"
      "  self.speed *= 2 self.lives -= 1 self.open = false self.home += vector.one self.home_x = 0\n"
      "  self.tint = color.blue self.title = 'bye' self.mood = 'idle' self.target = self.entity\n"
      "end\nreturn T\n",
      NULL));
  spfx_entity e = rig_spawn(&r, "Hero", 100);
  spfx_id id = {100};
  spfx_script_value v;
  CHECK(spfx_script_call(r.scripts, e, id, "read", NULL, 0, &v) && v.as.boolean);
  CHECK(spfx_script_call(r.scripts, e, id, "write", NULL, 0, NULL));
  CHECK(spfx_script_get(r.scripts, e, id, "speed", &v) && v.kind == SPFX_KIND_F64);
  CHECK_NEAR(v.as.number, 13, 0);
  CHECK_NEAR(rig_number(&r, e, 100, "lives"), 2, 0);
  CHECK_NEAR(rig_number(&r, e, 100, "open"), 0, 0);
  CHECK(spfx_script_get(r.scripts, e, id, "home", &v) && v.kind == SPFX_KIND_VEC3);
  CHECK_NEAR(v.as.vector.x, 0, 0);
  CHECK_NEAR(v.as.vector.z, 4, 0);
  CHECK(spfx_script_get(r.scripts, e, id, "tint", &v) && v.kind == SPFX_KIND_COLOR);
  CHECK_NEAR(v.as.color.b, 1, 0);
  CHECK(spfx_script_get(r.scripts, e, id, "title", &v) && v.kind == SPFX_KIND_STRING);
  CHECK_STR(v.as.string.ptr, "bye");
  CHECK(spfx_script_get(r.scripts, e, id, "mood", &v) && v.kind == SPFX_KIND_ENUM);
  CHECK_STR(v.as.string.ptr, "idle");
  CHECK(spfx_script_get(r.scripts, e, id, "target", &v) && v.kind == SPFX_KIND_ENTITY);
  CHECK_INT(v.as.entity.id, e.id);
  CHECK(spfx_script_get(r.scripts, e, id, "icon", &v) && v.kind == SPFX_KIND_ASSET);
  CHECK_INT(v.as.asset.value, 77);
  CHECK(!spfx_script_get(r.scripts, e, id, "nothing", &v));
  CHECK(!spfx_script_get(r.scripts, e, (spfx_id){5}, "speed", &v));
  CHECK(!spfx_script_get(r.scripts, (spfx_entity){0}, id, "speed", &v));
  CHECK_QUIET(&r);
  rig_close(&r);
}

TEST(value_set_from_c) {
  rig r;
  rig_open(&r);
  CHECK(rig_load(&r, every_field, "return {}", NULL));
  spfx_entity e = rig_spawn(&r, "Hero", 100);
  const struct {
    const char *field;
    spfx_script_value good, bad;
  } cases[] = {
      {"speed", {SPFX_KIND_F64, {.number = 1.5}}, {SPFX_KIND_F64, {.number = (double)NAN}}},
      {"lives", {SPFX_KIND_F64, {.number = 9}}, {SPFX_KIND_F64, {.number = 1.5}}},
      {"open", {SPFX_KIND_BOOL, {.boolean = true}}, {SPFX_KIND_F64, {.number = 1}}},
      {"home", {SPFX_KIND_VEC3, {.vector = {1, 1, 1}}}, {SPFX_KIND_VEC3, {.vector = {INFINITY, 1, 1}}}},
      {"tint", {SPFX_KIND_COLOR, {.color = {0, 0, 0, 1}}}, {.kind = SPFX_KIND_NONE}},
      {"title",
       {SPFX_KIND_STRING, {.string = {"1234567", 7}}},
       {SPFX_KIND_STRING, {.string = {"12345678", 8}}}},
      {"mood", {SPFX_KIND_STRING, {.string = {"idle", 4}}}, {SPFX_KIND_STRING, {.string = {"fly", 3}}}},
      {"target", {SPFX_KIND_ENTITY, {.entity = e}}, {SPFX_KIND_ASSET, {.asset = {1}}}},
      {"icon", {SPFX_KIND_ASSET, {.asset = {5}}}, {SPFX_KIND_ENTITY, {.entity = e}}}};
  for (int i = 0; i < BAS_COUNT(cases); i++) {
    uint8_t before[256], after[256];
    size_t size =
        spfx_registry_type(spfx_world_registry(r.world), spfx_scripts_type(r.scripts, (spfx_id){100}))->size;
    r.count = 0;
    CHECK(spfx_script_set(r.scripts, e, (spfx_id){100}, cases[i].field, &cases[i].good));
    CHECK_INT(r.count, 0);
    memcpy(before, spfx_get(r.world, e, spfx_scripts_type(r.scripts, (spfx_id){100})), size);
    CHECK(!spfx_script_set(r.scripts, e, (spfx_id){100}, cases[i].field, &cases[i].bad));
    CHECK_INT(rig_reports(&r, "script.set"), 1);
    memcpy(after, spfx_get(r.world, e, spfx_scripts_type(r.scripts, (spfx_id){100})), size);
    CHECK(!memcmp(before, after, size));
  }
  spfx_script_value one = {SPFX_KIND_F64, {.number = 1}};
  r.count = 0;
  CHECK(!spfx_script_set(r.scripts, e, (spfx_id){100}, "nothing", &one));
  CHECK(!spfx_script_set(r.scripts, e, (spfx_id){5}, "speed", &one));
  CHECK(!spfx_script_set(r.scripts, rig_spawn(&r, "Bare", 0), (spfx_id){100}, "speed", &one));
  CHECK_INT(rig_reports(&r, "script.set"), 3);
  rig_close(&r);
}

TEST(value_refused) {
  static const struct {
    const char *line, *code;
  } cases[] = {{"g.number = 'five'", "script.wrong-type"},
               {"g.number = nil", "script.wrong-type"},
               {"g.number = 0/0", "script.not-finite"},
               {"g.fine = math.huge", "script.not-finite"},
               {"g.whole = 1.5", "script.not-whole"},
               {"g.whole = 3e9", "script.out-of-range"},
               {"g.count = -1", "script.out-of-range"},
               {"g.open = 1", "script.wrong-type"},
               {"g.place = 5", "script.wrong-type"},
               {"g.place = vector.create(0/0, 0, 0)", "script.not-finite"},
               {"g.tint = vector.one", "script.wrong-type"},
               {"g.label = 'far too long for this'", "script.text-too-long"},
               {"g.label = 'a\\0b'", "script.bad-text"},
               {"g.label = '\\xff'", "script.bad-text"},
               {"g.label = 5", "script.wrong-type"},
               {"g.mode = 'fly'", "script.bad-choice"},
               {"g.mode = 0", "script.wrong-type"},
               {"g.owner = 'Coin'", "script.wrong-type"},
               {"g.owner = g", "script.wrong-type"},
               {"g.icon = color.red", "script.wrong-type"},
               {"g.nothing = 1", "script.unknown-field"},
               {"return g.nothing", "script.unknown-field"},
               {"return g.many", "script.unknown-field"},
               {"g:go()", "script.unknown-method"},
               {"return self.sped", "script.unknown-field"},
               {"self.sped = 1", "script.unknown-field"},
               {"self:jump()", "script.unknown-method"},
               {"self.entity = nil", "script.read-only"},
               {"return e.nothing", "script.unknown-field"},
               {"e.nothing = 1", "script.unknown-field"},
               {"e:nothing()", "script.unknown-method"},
               {"e.alive = false", "script.read-only"},
               {"e.parent = nil", "script.read-only"},
               {"e.gadget = nil", "script.read-only"},
               {"e.x = 'a'", "script.wrong-type"},
               {"e.name = 5", "script.wrong-type"},
               {"e.active = 1", "script.wrong-type"},
               {"e:add()", "script.argument"},
               {"e:add('')", "script.argument"},
               {"e:add('gadget', 5)", "script.argument"},
               {"e:add('gadget', {numbr = 5})", "script.unknown-field"},
               {"e:add('boss', {hp = 5})", "script.tag"},
               {"e:add('script:000000000001')", "script.argument"},
               {"e:remove('transform')", "script.argument"},
               {"e:get('speed')", "script.unknown-variable"},
               {"e:hurt('a')", "script.wrong-type"},
               {"add_up(1)", "script.wrong-type"},
               {"color.hex('12345')", "script.argument"},
               {"color.red.r = 1", "script.read-only"},
               {"return color.red.x", "script.unknown-field"},
               {"return time.later", "script.unknown-field"},
               {"each(5)", "script.argument"},
               {"wait_until(5)", "script.argument"},
               {"wait(-1)", "script.argument"},
               {"self:run()", "script.argument"},
               {"self:run_once(5, print)", "script.argument"},
               {"local i = 'x' .. 1 return e[{}]", "script.unknown-field"},
               {"e:add('boss') return e.boss", "script.tag"}};
  bench b;
  open(&b);
  for (int i = 0; i < BAS_COUNT(cases); i++) {
    char body[512];
    snprintf(body, sizeof(body), "local e = self.entity e:add('gadget') local g = e.gadget\n%s",
             cases[i].line);
    scr_repeats_flush(b.r.scripts, true);
    b.r.count = 0;
    CHECK(!rig_run(&b.r, (uint64_t)i + 1, body, NULL));
    if (b.r.count == 1 && !strcmp(b.r.diags[0].code, cases[i].code) && b.r.diags[0].line == 2) continue;
    test_fail(__FILE__, __LINE__, "%s: expected one %s at line 2", cases[i].line, cases[i].code);
    rig_dump(&b.r);
  }
  shut(&b);
}

// `x.y` in one line of code that meets values of several types: Luau gives up its fast path for that line.
TEST(value_one_line_many_types) {
  bench b;
  open(&b);
  check_true(
      &b.r, 1,
      "local e = self.entity e:add('gadget', {number = 4}) e.name = 'n'\n"
      "local function read(t, k) return t.x end\n"
      "for i = 1, 3 do\n"
      "  if read({x = 1}) ~= 1 or read(vector.create(2, 0, 0)) ~= 2 or read(e) ~= 0 then return false end\n"
      "end\n"
      "local function write(t) t.number = 7 end\n"
      "write({}) write(e.gadget) write({}) write(e.gadget)\n"
      "local function call(t) return t:has('gadget') end\n"
      "local fake = {has = function() return 5 end}\n"
      "return call(fake) == 5 and call(e) == true and call(fake) == 5 and e.gadget.number == 7",
      __LINE__);
  shut(&b);
}
