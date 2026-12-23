// The settings payload, whole and damaged.
#include "app/app.h"
#include "support.h"

static bool read(blob b, app_settings *out, reports *r) {
  return app_settings_read((spfx_bytes){b.bytes, b.size}, (spfx_allocator){0}, report_sink(r), out);
}

TEST(settings_are_read) {
  blob b = settings_payload(50, 7);
  reports r = {0};
  app_settings s;
  CHECK(read(b, &s, &r));
  CHECK_INT(r.count, 0);
  CHECK_STR(s.name, "Test");
  CHECK_INT(s.width, 320);
  CHECK_INT(s.height, 200);
  CHECK_NEAR(s.tick_rate, 50, 0);
  CHECK_INT(s.start_scene.value, 7);
  CHECK_INT(s.action_count, 6);
  CHECK_STR(s.strings + s.actions[2].name, "right");
  app_settings_free(&s);
  CHECK_NEAR(s.tick_rate, 60, 0); // Back to the defaults.
  free(b.bytes);
}

static void refuse(int line, size_t offset, const void *value, size_t size) {
  blob b = settings_payload(60, 0);
  memcpy(b.bytes + offset, value, size);
  reports r = {0};
  app_settings s;
  if (read(b, &s, &r) || s.bytes || r.count != 1 || strcmp(r.code, "app.settings-damaged") != 0)
    test_fail(__FILE__, line, "accepted, or reported %d times as %s", r.count, r.code);
  app_settings_free(&s);
  free(b.bytes);
}

#define REFUSE(type, base, member, value)                                                                    \
  do {                                                                                                       \
    type t_ = {0};                                                                                           \
    t_.member = (value);                                                                                     \
    refuse(__LINE__, (base) + offsetof(type, member), &t_.member, sizeof(t_.member));                        \
  } while (0)

TEST(settings_that_make_no_sense_are_refused) {
  REFUSE(spfx_settings_payload, 0, name, 9999);
  REFUSE(spfx_settings_payload, 0, window_width, 0);
  REFUSE(spfx_settings_payload, 0, window_height, 1u << 31);
  REFUSE(spfx_settings_payload, 0, tick_rate, 0);
  REFUSE(spfx_settings_payload, 0, tick_rate, 100000);
  REFUSE(spfx_settings_payload, 0, pixels_per_unit, 0);
  REFUSE(spfx_settings_payload, 0, pixels_per_unit, NAN);
  REFUSE(spfx_settings_payload, 0, pixels_per_unit, INFINITY);
  REFUSE(spfx_settings_payload, 0, action_count, 1u << 30);
  REFUSE(spfx_settings_payload, 0, action_count, 1000);
  REFUSE(spfx_settings_payload, 0, actions_offset, 57);
  REFUSE(spfx_settings_payload, 0, actions_offset, UINT32_MAX - 3);
  REFUSE(spfx_settings_payload, 0, binding_count, 8000);
  REFUSE(spfx_settings_payload, 0, binding_count, 8); // One fewer than the actions name.
  REFUSE(spfx_settings_payload, 0, strings_size, 0);
  REFUSE(spfx_settings_payload, 0, strings_size, 10); // In the middle of a name.
  REFUSE(spfx_settings_payload, 0, strings_offset, UINT32_MAX);
  size_t action = sizeof(spfx_settings_payload);
  REFUSE(spfx_settings_action, action, name, 0);
  REFUSE(spfx_settings_action, action, name, UINT32_MAX);
  REFUSE(spfx_settings_action, action, first_binding, UINT32_MAX);
  REFUSE(spfx_settings_action, action, binding_count, UINT32_MAX);
  size_t binding = action + 6 * sizeof(spfx_settings_action);
  REFUSE(spfx_settings_binding, binding, kind, 0);
  REFUSE(spfx_settings_binding, binding, kind, 200);
  REFUSE(spfx_settings_binding, binding, code, 256);
  REFUSE(spfx_settings_binding, binding, sign, 1);
  REFUSE(spfx_settings_binding, binding + 4 * sizeof(spfx_settings_binding), sign, 0);
}

TEST(settings_cut_off_anywhere_are_refused) {
  blob b = settings_payload(60, 0);
  for (size_t size = 0; size < b.size - 16; size++) { // The last bytes are padding.
    reports r = {0};
    app_settings s;
    uint8_t *exact = malloc(size + 1); // So that asan sees a read past the end.
    memcpy(exact, b.bytes, size);
    CHECK(!read((blob){exact, size}, &s, &r));
    CHECK_INT(r.count, 1);
    free(exact);
  }
  free(b.bytes);
}

TEST(damaged_settings_leave_the_app_running) {
  play p;
  play_open(&p);
  fake_put(p.source, SETTINGS, SPFX_LOAD_READY, make_blob(SPFX_BLOB_SETTINGS, SETTINGS, NULL, 0, "short", 5));
  fake_announce(p.source, SETTINGS);
  spfx_app_update(p.app, 1.0 / 60);
  play_expect(&p, "app.settings-damaged");
  send_key(&p, SPFX_KEY_SPACE, true);
  spfx_app_update(p.app, 1.0 / 60);
  CHECK(spfx_action_held(p.app, "jump"));
  play_close(&p);
}

// The program is there before its settings, which come in only later.
static void open_before_settings(play *p) {
  spfx_app_desc desc = play_prepare(p);
  play_item(p, SETTINGS)->path = NULL;
  play_start(p, &desc);
  play_item(p, SETTINGS)->path = "project.toml";
  play_item(p, SETTINGS)->state = SPFX_LOAD_PENDING;
  app_settings_find(p->app, 0);
  play_expect(p, "app.settings-late");
  spfx_app_update(p->app, 0.1);
  CHECK_INT(p->ticks, 6);
}

TEST(late_settings_apply_when_they_arrive) {
  play p;
  open_before_settings(&p);
  CHECK_INT(spfx_current_scene(p.app).value, 0);
  play_put_settings(&p, 100, FIRST_SCENE);
  for (int i = 0; i < 3; i++) spfx_app_update(p.app, 0);
  CHECK_INT(spfx_current_scene(p.app).value, FIRST_SCENE);
  int ticks = p.ticks;
  spfx_app_update(p.app, 0.1);
  CHECK_INT(p.ticks, ticks + 10);
  send_key(&p, SPFX_KEY_SPACE, true);
  spfx_app_update(p.app, 0.1);
  CHECK(spfx_action_held(p.app, "jump"));
  play_close(&p);
}

TEST(late_settings_leave_the_scene_the_game_chose) {
  play p;
  open_before_settings(&p);
  CHECK(spfx_load_scene(p.app, "scenes/second.scene"));
  spfx_app_update(p.app, 0);
  play_put_settings(&p, 100, FIRST_SCENE);
  for (int i = 0; i < 3; i++) spfx_app_update(p.app, 0);
  CHECK_INT(spfx_current_scene(p.app).value, SECOND_SCENE);
  play_close(&p);
}

TEST(changed_settings_apply_at_once) {
  play p;
  play_open(&p);
  send_key(&p, SPFX_KEY_SPACE, true);
  spfx_app_update(p.app, 0.1);
  CHECK_INT(p.ticks, 6);
  double before = spfx_time(p.app);
  play_put_settings(&p, 100, 0);
  fake_announce(p.source, SETTINGS);
  spfx_app_update(p.app, 0.1);
  CHECK_INT(p.ticks, 16);
  CHECK_NEAR(spfx_time(p.app), before + 0.1, 1e-9); // Time already played isn't counted anew.
  CHECK(spfx_action_held(p.app, "jump"));           // What is held stays held.
  play_close(&p);
}
