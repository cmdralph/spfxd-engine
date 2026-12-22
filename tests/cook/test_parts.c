// What is inside a file, and which file a part belongs to.
#include "cook/fixture.h"

#define CAR    "7e6szaeavsnt"
#define ABSENT "3f5kznwj47ta"

static spfx_id part_of(const char *file, const char *part) {
  return spfx_id_derive_name(id_of(file), part);
}

// The names of what a file holds, each followed by a space, "(file)" for the file as a whole.
static const char *inside(fixture *f, spfx_id file) {
  static char out[512];
  spfx_asset_part parts[8];
  size_t count = spfx_project_parts(f->project, file, parts, 8), used = 0;
  CHECK(count <= 8);
  out[0] = 0;
  for (size_t i = 0; i < count && i < 8; i++) {
    bool whole = !parts[i].name[0];
    CHECK(parts[i].id.value == (whole ? file : spfx_id_derive_name(file, parts[i].name)).value);
    CHECK_INT(parts[i].type, whole ? SPFX_BLOB_TEXTURE : SPFX_BLOB_MESH);
    used += (size_t)snprintf(out + used, sizeof(out) - used, "%s ", whole ? "(file)" : parts[i].name);
  }
  return out;
}

static void put_car(fixture *f, const char *text) {
  put(f, "car.txt", text);
  put(f, "car.txt.meta.toml", "spfx = \"asset 1\"\nid = \"" CAR "\"\n");
}

TEST(parts_are_known_once_the_file_was_read) {
  for (int workers = 0; workers <= 4; workers += 4) {
    fixture f;
    fixture_new(&f, "parts_known");
    f.workers = workers;
    put_car(&f, "say w\npart mesh/Wheel\nsay d\npart mesh/Door\nsay car\n");
    cook_open(&f);
    spfx_id car = id_of(CAR), wheel = part_of(CAR, "mesh/Wheel");
    CHECK_STR(inside(&f, car), "");
    CHECK(spfx_project_file_of(f.project, car).value == car.value);
    CHECK(!spfx_project_file_of(f.project, wheel).value); // Nobody has named it yet.
    CHECK(wait_for(&f, SPFX_PROJECT_COOKED, car));
    CHECK_STR(inside(&f, car), "mesh/Wheel mesh/Door (file) ");
    CHECK(spfx_project_file_of(f.project, wheel).value == car.value);
    CHECK_STR(cooked_id(&f, wheel), "w");

    // Fewer than there are.
    spfx_asset_part parts[2] = {{.name = "a"}, {.name = "untouched"}};
    CHECK_INT(spfx_project_parts(f.project, car, parts, 1), 3);
    CHECK_STR(parts[0].name, "mesh/Wheel");
    CHECK_STR(parts[1].name, "untouched");
    CHECK_INT(spfx_project_parts(f.project, car, NULL, 0), 3);

    // The next time they come from the cache, with the same news.
    fixture_close(&f);
    int before = atomic_load(&cooks);
    cook_open(&f);
    CHECK_STR(inside(&f, car), "");
    CHECK(wait_for(&f, SPFX_PROJECT_COOKED, car));
    CHECK_STR(inside(&f, car), "mesh/Wheel mesh/Door (file) ");
    CHECK_INT(atomic_load(&cooks), before);
    CHECK_STR(f.said, "");
    fixture_end(&f);
  }
}

TEST(parts_follow_the_file) {
  fixture f;
  fixture_new(&f, "parts_follow");
  put_car(&f, "say w\npart mesh/Wheel\nsay d\npart mesh/Door\nsay car\n");
  cook_open(&f);
  spfx_id car = id_of(CAR), door = part_of(CAR, "mesh/Door");
  inside(&f, car);
  CHECK(wait_for(&f, SPFX_PROJECT_COOKED, car));
  put(&f, "car.txt", "say w\npart mesh/Wheel\nsay r\npart mesh/Roof\nsay car\n");
  look_again(&f);
  CHECK(wait_for(&f, SPFX_PROJECT_COOKED, car)); // Without being asked.
  CHECK_STR(inside(&f, car), "mesh/Wheel mesh/Roof (file) ");
  CHECK(spfx_project_file_of(f.project, door).value == car.value); // Gone, but still known by its file.
  // A file that fails takes nothing away.
  put(&f, "car.txt", "say w\npart mesh/Wheel\nfail\n");
  look_again(&f);
  CHECK(wait_for(&f, SPFX_PROJECT_COOK_FAILED, car));
  CHECK_STR(inside(&f, car), "mesh/Wheel mesh/Roof (file) ");
  fixture_end(&f);
}

TEST(what_cannot_be_read_has_no_parts) {
  fixture f;
  fixture_new(&f, "parts_none");
  put_car(&f, "say w\npart mesh/Wheel\nfail\n");
  put(&f, "bad.txt", "bad\nsay x\n"); // Its importer hands out a name that no reference could hold.
  put(&f, "music.ogg", "x");
  put(&f, "scenes/one.scene.toml",
      "spfx = \"scene 1\"\nid = \"" SCENE_ID "\"\nuses = [\"@" ABSENT ":mesh/Wheel old.txt\"]\n");
  cook_open(&f);
  spfx_id car = id_of(CAR), bad = spfx_project_find(f.project, "bad.txt");
  spfx_id music = spfx_project_find(f.project, "music.ogg");
  CHECK(bad.value && music.value);
  CHECK_STR(inside(&f, music), "");
  CHECK_STR(f.said, ""); // Only looking at it is no reason to complain.
  CHECK_STR(inside(&f, car), "");
  CHECK(wait_for(&f, SPFX_PROJECT_COOK_FAILED, car));
  CHECK_STR(inside(&f, car), "");
  CHECK_STR(inside(&f, bad), "");
  CHECK(wait_for(&f, SPFX_PROJECT_COOK_FAILED, bad));
  CHECK_STR(inside(&f, bad), "");

  CHECK_STR(inside(&f, (spfx_id){0}), "");
  CHECK_STR(inside(&f, (spfx_id){12345}), "");
  CHECK_STR(inside(&f, part_of(CAR, "mesh/Wheel")), ""); // A part has no parts.
  CHECK(!spfx_project_file_of(f.project, (spfx_id){0}).value);
  CHECK(!spfx_project_file_of(f.project, (spfx_id){12345}).value);
  // A scene names a part of a file that isn't there.
  spfx_id lost = part_of(ABSENT, "mesh/Wheel");
  CHECK(!spfx_project_file_of(f.project, lost).value);
  CHECK_STR(cooked(&f, "scenes/one.scene.toml"), "");
  CHECK(spfx_project_file_of(f.project, lost).value == id_of(ABSENT).value);
  CHECK_STR(inside(&f, id_of(ABSENT)), "");
  fixture_end(&f);
}
