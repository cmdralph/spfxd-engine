// The importer inside a real project: sheets are cooked, mistakes are reported, and a fixed file cooks again.
#include "project/fixture.h"

#include <spfx/tools/script.h>

#define SHEET_ID "5s9vfeb62khg"
#define IMAGE_ID "7e6szaeavsnt"
#define HEAD     "spfx = \"sheet 1\"\nid = \"" SHEET_ID "\"\n\n"
#define PICTURE                                                                                              \
  "[variable.000000000v01]\nname = \"picture\"\ntype = \"image\"\nvalue = \"@" IMAGE_ID " art/"              \
  "coin.png\"\n\n"
#define ROW(target)                                                                                          \
  "[row.1111111111r1]\n\n[do.222222222a01]\nparent = \"1111111111r1\"\nop = \"set\"\ntarget = \"" target     \
  "\"\nvalue = \"self.y\"\n"

static void game_open(fixture *f, const char *name, const char *sheet) {
  fixture_new(f, name);
  put(f, "sheets/one.sheet.toml", sheet);
  put(f, "art/coin.png.meta.toml", "spfx = \"asset 1\"\nid = \"" IMAGE_ID "\"\n");
  put(f, "art/coin.png", "Nobody looks inside.");
  f->project = spfx_project_open(&(spfx_project_desc){
      .root = f->root, .user_dir = f->user, .diag = fixture_sink(f), .workers = 0, .watch = true});
  CHECK(f->project != NULL);
}

static spfx_load_state cook(fixture *f, const void **data, size_t *size) {
  const spfx_asset_source *source = spfx_project_source(f->project);
  spfx_load_state state = SPFX_LOAD_PENDING;
  for (int i = 0; i < 500 && state == SPFX_LOAD_PENDING; i++) {
    spfx_project_update(f->project);
    state = source->get(source->user, id_of(SHEET_ID), data, size);
  }
  return state;
}

TEST(a_project_cooks_sheets) {
  fixture f;
  game_open(&f, "sheet-good", HEAD PICTURE ROW("self.x"));
  const void *data = NULL;
  size_t size = 0;
  CHECK_INT(cook(&f, &data, &size), SPFX_LOAD_READY);
  if (size > sizeof(spfx_blob_header)) {
    spfx_blob_header head;
    memcpy(&head, data, sizeof(head));
    CHECK_INT(head.type, SPFX_BLOB_SCRIPT);
    CHECK_INT(head.dep_count, 1); // The picture comes along.
    spfx_id needed;
    memcpy(&needed, (const uint8_t *)data + sizeof(head), sizeof(needed));
    CHECK_INT(needed.value, id_of(IMAGE_ID).value);
  }
  CHECK(spfx_script_declared(spfx_project_script_env(f.project), id_of(SHEET_ID)) != NULL);
  fixture_end(&f);
}

TEST(a_project_says_what_is_wrong_with_a_sheet) {
  fixture f;
  game_open(&f, "sheet-bad", HEAD ROW("self.x +"));
  const void *data = NULL;
  size_t size = 0;
  CHECK_INT(cook(&f, &data, &size), SPFX_LOAD_FAILED);
  CHECK(said(&f, "sheet.value"));
  fixture_end(&f);
}

// Another script may still declare the name, so the sheet is cooked, and a likely mistake is pointed out.
TEST(a_project_warns_of_a_likely_mistake) {
  fixture f;
  game_open(&f, "sheet-near",
            HEAD "[variable.000000000v01]\nname = \"score\"\nvalue = 0\n\n" ROW("self.scor"));
  const void *data = NULL;
  size_t size = 0;
  CHECK_INT(cook(&f, &data, &size), SPFX_LOAD_READY);
  CHECK(said(&f, "sheet.value"));
  fixture_end(&f);
}
