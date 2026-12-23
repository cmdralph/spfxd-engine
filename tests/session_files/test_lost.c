// What is said of files that are there and still not what a scene wants, and of those that come back.
#include "session/support.h"

#include <SDL3/SDL.h>
#ifndef _WIN32
#include <unistd.h>
#endif

#define WELL     "7f9g1h3j5k6m"
#define WELL_GLB "4w8s6d9e4h2r"
#define LOST     "2vgs9zm5h3bv"
#define NEWER    "3pm5q1nxw1rn"

static size_t all(rig *r, ses_problem *out, size_t max) {
  ses_update(r->ses, 0);
  return ses_problems(r->ses, out, max);
}

static void copy_well(const rig *r) {
  static const char *const files[] = {"models/well.glb", "models/well.glb.meta.toml"};
  for (int i = 0; i < 2; i++) {
    char from[256], to[1024];
    snprintf(from, sizeof(from), "examples/lantern/%s", files[i]);
    snprintf(to, sizeof(to), "%s/%s", r->root, files[i]);
    CHECK(SDL_CopyFile(from, to));
  }
}

static void miss(rig *r, spfx_id asset) { // As the engine says it when it wants to draw something.
  spfx_diag_sink sink = ses_diag(r->ses);
  sink.fn(sink.user, &(spfx_diag){.severity = SPFX_ERROR,
                                  .code = "asset.missing",
                                  .message = "A file is missing.",
                                  .asset = asset});
}

TEST(a_part_that_is_gone_from_its_file_is_named) {
  rig r;
  rig_start_with(&r, "lost-part",
                 "\n[entity." WELL "]\nname = \"Well\"\nmesh.mesh = \"@" WELL_GLB
                 ":mesh/Bucket models/well.glb\"\n");
  rig_close(&r);
  copy_well(&r);
  rig_open(&r);
  wait_for(&r, "Well has no model.", 1); // Known once the file has been read, without a game.
  miss(&r, spfx_id_derive_name(id_of(WELL_GLB), "mesh/Bucket")); // Nothing new.
  ses_problem p[4] = {0};
  CHECK_INT(all(&r, p, 4), 1);
  CHECK_STR(p[0].what, "Well has no model. models/well.glb no longer contains \"Bucket\".");
  CHECK_STR(p[0].hint, "Choose another model, or bring \"Bucket\" back in that file.");
  CHECK_STR(p[0].where, "one, Well");
  // The right one solves it, and undo brings it back.
  spfx_at at = {id_of(SCENE), id_of(WELL)};
  CHECK(spfx_doc_begin(r.ses->store, "Change Shape"));
  CHECK(spfx_doc_set(r.ses->store, at, "mesh.mesh", "\"@" WELL_GLB ":mesh/well models/well.glb\""));
  CHECK(spfx_doc_commit(r.ses->store));
  CHECK_INT(all(&r, p, 4), 0);
  ses_undo(r.ses);
  CHECK_INT(all(&r, p, 4), 1);
  // Without the file it is the file that is missed, and nothing else.
  rig_remove(&r, "models/well.glb");
  wait_for(&r, "models/well.glb was moved or deleted.", 1);
  CHECK_INT(all(&r, p, 4), 1);
  rig_end(&r);
}

TEST(a_part_that_only_a_game_wants_is_not_called_a_lost_file) {
  rig r;
  rig_start_with(&r, "lost-spawned",
                 "\n[entity." WELL "]\nname = \"Well\"\nmesh.mesh = \"@" WELL_GLB
                 ":mesh/Bucket models/well.glb\"\n");
  rig_close(&r);
  copy_well(&r);
  rig_open(&r);
  wait_for(&r, "Well has no model.", 1);
  CHECK(spfx_doc_set(r.ses->store, (spfx_at){id_of(SCENE), id_of(WELL)}, "mesh.mesh", NULL));
  miss(&r, spfx_id_derive_name(id_of(WELL_GLB), "mesh/Bucket"));
  ses_problem p[4] = {0};
  CHECK_INT(all(&r, p, 4), 1);
  CHECK_STR(p[0].what, "Something that is used is no longer in models/well.glb.");
  rig_end(&r);
}

TEST(another_file_in_the_place_of_the_lost_one_is_not_called_lost) {
  rig r;
  rig_start_with(&r, "lost-id",
                 "\n[entity." FOX "]\nname = \"Gate\"\nsprite.image = \"@" LOST " art/stone.png\"\n");
  rig_close(&r);
  rig_write(&r, "art/stone.png", "x");
  rig_write(&r, "art/stone.png.meta.toml", "spfx = \"asset 1\"\nid = \"" NEWER "\"\n");
  rig_open(&r);
  ses_problem p[4] = {0};
  size_t count = all(&r, p, 4);
  CHECK(count >= 1);
  CHECK_INT(problems_with(&r, "Gate has no picture.", &p[0]), 1);
  CHECK_STR(p[0].what,
            "Gate has no picture. art/stone.png isn't the file that was chosen, although it has its name.");
  CHECK_STR(p[0].hint, "Choose it again if it is the right one, or choose another picture.");
  CHECK_STR(p[0].fix, "Use stone.png");
  rig_end(&r);
}

#ifndef _WIN32
TEST(a_file_that_is_only_a_link_is_there_and_no_use) {
  rig r;
  rig_start_with(&r, "lost-link",
                 "\n[entity." FOX "]\nname = \"Gate\"\nsprite.image = \"@" LOST " art/gate.png\"\n");
  rig_close(&r);
  rig_write(&r, "elsewhere.bin", "x");
  rig_write(&r, "art/other.txt", "x"); // Makes the folder.
  char link[1024];
  snprintf(link, sizeof(link), "%s/art/gate.png", r.root);
  CHECK_INT(symlink("../elsewhere.bin", link), 0);
  rig_open(&r);
  ses_problem p = {0};
  ses_update(r.ses, 0);
  CHECK_INT(problems_with(&r, "Gate has no picture.", &p), 1);
  CHECK_STR(p.what, "Gate has no picture. art/gate.png is there but can't be used.");
  CHECK_STR(p.hint, "See what else is said about that file, or choose another picture.");
  CHECK_INT(problems_with(&r, "links are not followed", NULL), 1);
  rig_end(&r);
}
#endif

TEST(what_only_the_engine_missed_is_forgotten_when_it_is_back) {
  rig r;
  rig_start_with(&r, "lost-back",
                 "\n[entity." WELL "]\nname = \"Well\"\nmesh.mesh = \"@" WELL_GLB
                 ":mesh/well models/well.glb\"\n");
  rig_close(&r);
  copy_well(&r);
  rig_open(&r);
  rig_ready(&r);
  // Nothing in the open scene names the file any more, but a script may.
  CHECK(spfx_doc_set(r.ses->store, (spfx_at){id_of(SCENE), id_of(WELL)}, "mesh.mesh", NULL));
  rig_remove(&r, "models/well.glb");
  wait_for(&r, "The file this belongs to is gone.", 1);
  miss(&r, id_of(WELL_GLB));
  ses_problem p[4] = {0};
  CHECK_INT(problems_with(&r, "models/well.glb was moved or deleted.", &p[0]), 1);
  ses_update(r.ses, 0);
  CHECK_INT(problems_with(&r, "models/well.glb was moved or deleted.", &p[0]), 1); // For as long as it is.
  copy_well(&r);
  wait_for(&r, "was moved or deleted.", 0);
  CHECK_INT(all(&r, p, 4), 0);
  rig_end(&r);
}

#define PAINTER                                                                                              \
  "-- spfx:id " WALKER "\nlocal fields = spfx.fields({ art = spfx.image('') })\nreturn { fields = fields "   \
  "}\n"

TEST(a_field_of_a_script_says_what_it_takes) {
  rig r;
  rig_start_with(&r, "lost-field",
                 "\n[entity." FOX "]\nname = \"Fox\"\nscript.brush.source = \"@" WALKER
                 " scripts/walker.luau\"\nscript.brush.art = \"@" LOST " art/gate.png\"\n");
  rig_close(&r);
  rig_write(&r, "scripts/walker.luau", PAINTER);
  rig_open(&r);
  rig_ready(&r);
  ses_problem p[4] = {0};
  CHECK_INT(all(&r, p, 4), 1);
  CHECK_STR(p[0].what, "Fox has no picture. art/gate.png was moved or deleted.");
  rig_end(&r);
}

TEST(a_problem_keeps_its_words_when_the_game_removes_its_thing) {
  rig r;
  rig_start_with(&r, "lost-thing",
                 "\n[entity." FOX "]\nname = \"Fox\"\nsprite.image = \"@" LOST " art/gate.png\"\n");
  rig_play(&r);
  CHECK(ses_play_start(r.ses));
  rig_playing(&r);
  CHECK_INT(problems_with(&r, "Fox has no picture. art/gate.png was moved or deleted.", NULL), 1);
  spfx_despawn(ses_world(r.ses), ses_entity(r.ses, item_of(FOX)));
  rig_frames(&r, 2);
  CHECK(!ses_entity(r.ses, item_of(FOX)).id);
  CHECK_INT(problems_with(&r, "Fox has no picture. art/gate.png was moved or deleted.", NULL), 1);
  ses_play_stop(r.ses);
  rig_end(&r);
}

TEST(a_script_is_waited_for_from_the_update_that_asks_for_it) {
  rig r;
  rig_start_with(&r, "lost-early", "\n[entity." FOX "]\nname = \"Fox\"\n");
  rig_ready(&r);
  CHECK(!ses_busy(r.ses));
  rig_write(&r, "scripts/walker.luau", "-- spfx:id " WALKER "\nlocal x = = 1\nreturn {}\n");
  CHECK(spfx_doc_set(r.ses->store, (spfx_at){id_of(SCENE), id_of(FOX)}, "script.walker.source",
                     "\"@" WALKER " scripts/walker.luau\""));
  ses_update(r.ses, 0);
  CHECK(ses_busy(r.ses));
  wait_for(&r, "Expected identifier", 1);
  // A new name asks for nothing.
  CHECK(spfx_doc_set(r.ses->store, (spfx_at){id_of(SCENE), id_of(FOX)}, "name", "\"Wolf\""));
  CHECK(!r.ses->scripts_unasked);
  rig_end(&r);
}
