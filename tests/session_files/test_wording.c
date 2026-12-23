// What problems say, that one cause is said once, and what is known before anybody presses Play.
#include "session/support.h"

#include <SDL3/SDL.h>

#define WELL     "7f9g1h3j5k6m"
#define WELL_GLB "4w8s6d9e4h2r"
#define LOST     "2vgs9zm5h3bv"

static size_t all(rig *r, ses_problem *out, size_t max) {
  ses_update(r->ses, 0);
  return ses_problems(r->ses, out, max);
}

TEST(a_problem_names_the_thing_the_field_and_the_file) {
  static const struct {
    const char *line, *what, *hint; // hint: NULL is not looked at.
  } said[] = {
      {"sprite.image = \"@" LOST " art/gate.png\"", "Gate has no picture. art/gate.png was moved or deleted.",
       "Put the file back, or choose another picture."},
      {"mesh.mesh = \"@" LOST ":mesh/gate models/gate.glb\"",
       "Gate has no model. models/gate.glb was moved or deleted.",
       "Put the file back, or choose another model."},
      {"mesh.materials = [\"\", \"@" LOST " art/oak.material.toml\"]",
       "One material of Gate is gone. art/oak.material.toml was moved or deleted.",
       "Put the file back, or choose another material."},
      {"script.door.source = \"@" LOST " scripts/door.luau\"",
       "Gate has no script. scripts/door.luau was moved or deleted.",
       "Put the file back, or choose another script."},
      {"sprite.image = \"@" LOST "\"", "Gate has no picture. Its file was moved or deleted.",
       "Put the file back, or choose another picture."},
      {"light.energy = \"bright\"", "The Energy of Gate must be a number.", NULL},
      {"light.energy = -4.0", "The Energy of Gate must be between 0.001 and 100.", NULL},
      {"mesh.draw_distance = \"far\"", "The Draw distance of Gate must be a number.", NULL},
      {"sprite.colour = \"#ff0000\"", "Gate has a value the engine doesn't know: \"sprite.colour\".", NULL},
  };
  for (size_t i = 0; i < sizeof(said) / sizeof(said[0]); i++) {
    char scene[512];
    snprintf(scene, sizeof(scene), "\n[entity." FOX "]\nname = \"Gate\"\n%s\n", said[i].line);
    rig r;
    rig_start_with(&r, "wording", scene);
    ses_problem p[4] = {0};
    CHECK_INT(all(&r, p, 4), 1);
    CHECK_STR(p[0].what, said[i].what);
    if (said[i].hint) CHECK_STR(p[0].hint, said[i].hint);
    CHECK_STR(p[0].where, "one, Gate");
    rig_end(&r);
  }
}

static void copy_well(const rig *r, bool model) {
  char to[1024];
  snprintf(to, sizeof(to), "%s/models/well.glb", r->root);
  if (model) CHECK(SDL_CopyFile("examples/lantern/models/well.glb", to));
  snprintf(to, sizeof(to), "%s/models/well.glb.meta.toml", r->root);
  CHECK(SDL_CopyFile("examples/lantern/models/well.glb.meta.toml", to));
}

static void miss(rig *r, spfx_id asset) { // As the engine says it when it wants to draw something.
  spfx_diag_sink sink = ses_diag(r->ses);
  sink.fn(sink.user, &(spfx_diag){.severity = SPFX_ERROR,
                                  .code = "asset.missing",
                                  .message = "A file is missing.",
                                  .hint = "Put it back.",
                                  .asset = asset});
}

TEST(one_file_that_is_gone_is_one_problem) {
  rig r;
  rig_start_with(&r, "one-cause",
                 "\n[entity." WELL "]\nname = \"Well\"\nmesh.mesh = \"@" WELL_GLB
                 ":mesh/well models/well.glb\"\n");
  rig_close(&r);
  copy_well(&r, false); // What was left beside it stays, which is a warning of its own.
  rig_open(&r);
  spfx_id shape = spfx_id_derive_name(id_of(WELL_GLB), "mesh/well");
  miss(&r, shape);
  ses_problem p[4] = {0};
  CHECK_INT(all(&r, p, 4), 1);
  CHECK_STR(p[0].what, "Well has no model. models/well.glb was moved or deleted.");
  ses_row row = {0};
  CHECK(ses_row_of(r.ses, item_of(WELL), &row));
  CHECK_INT(row.problems, 1);
  // Nothing in a scene names this one, so only the engine can tell.
  miss(&r, (spfx_id){0x1234});
  CHECK_INT(all(&r, p, 4), 2);
  CHECK_STR(p[1].what, "A file is missing.");
  rig_end(&r);
}

TEST(a_file_that_goes_while_the_game_draws_it_is_one_problem) {
  rig r;
  rig_start_with(&r, "goes",
                 "\n[entity." WELL "]\nname = \"Well\"\nmesh.mesh = \"@" WELL_GLB
                 ":mesh/well models/well.glb\"\n");
  rig_close(&r);
  copy_well(&r, true);
  rig_open(&r);
  rig_ready(&r);
  ses_problem p[4] = {0};
  CHECK_INT(all(&r, p, 4), 0);
  miss(&r, spfx_id_derive_name(id_of(WELL_GLB), "mesh/well")); // The engine is first to notice.
  CHECK_INT(all(&r, p, 4), 1);
  rig_remove(&r, "models/well.glb");
  wait_for(&r, "Well has no model.", 1);
  CHECK_INT(all(&r, p, 4), 1);
  rig_end(&r);
}

#define BROKEN                                                                                               \
  "-- spfx:id " WALKER                                                                                       \
  "\nlocal Walker = {}\nfunction Walker.tick(self)\n    local x = = 1\nend\nreturn Walker\n"
#define GOOD "-- spfx:id " WALKER "\nlocal Walker = {}\nfunction Walker.tick(self)\nend\nreturn Walker\n"

TEST(a_script_that_cannot_be_read_is_known_before_the_first_play) {
  rig r;
  rig_start_with(&r, "early",
                 "\n[entity." TREES "]\nname = \"Trees\"\n\n[entity." FOX
                 "]\nname = \"Fox\"\nparent = \"" TREES "\"\nscript.walker.source = \"@" WALKER
                 " scripts/walker.luau\"\n");
  rig_ready(&r);
  CHECK_INT(ses_problems(r.ses, NULL, 0), 0);
  rig_close(&r);
  rig_write(&r, "scripts/walker.luau", BROKEN);
  rig_open(&r);
  wait_for(&r, "Expected identifier", 1);
  ses_problem p = {0};
  CHECK_INT(problems_with(&r, "Expected identifier", &p), 1);
  CHECK_STR(p.where, "walker.luau, line 4");
  // It goes when the script is repaired, and comes back with the mistake, still without Play.
  rig_write(&r, "scripts/walker.luau", GOOD);
  wait_for(&r, "Expected identifier", 0);
  rig_write(&r, "scripts/walker.luau", BROKEN);
  wait_for(&r, "Expected identifier", 1);
  rig_end(&r);
}
