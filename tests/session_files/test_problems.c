// Problems as one line each, repairs, commands and other programs.
#include "session/support.h"

#include <SDL3/SDL.h>
#include <stdlib.h>

#define CLUMSY_ID "3pm5q1nxw1rn"
#define BROKEN_ID "6hd2m9t4kqvw"
#define RUNNER    "4k7q2m9t4kqv"

static size_t list(rig *r, ses_problem *out, size_t max) {
  ses_update(r->ses, 0);
  return ses_problems(r->ses, out, max);
}

TEST(the_same_problem_is_one_line_with_a_count) {
  rig r;
  rig_start(&r, "count");
  spfx_diag_sink sink = ses_diag(r.ses);
  spfx_diag d = {.severity = SPFX_ERROR,
                 .code = "script.error",
                 .message = "You used `.x` on something that is nil.",
                 .path = "scripts/walker.luau",
                 .asset = id_of(WALKER),
                 .line = 12};
  for (int i = 0; i < 500; i++) {
    char message[64];
    snprintf(message, sizeof(message), "It broke at %d.", i); // Other words, same place.
    d.message = message;
    sink.fn(sink.user, &d);
  }
  ses_problem p[4];
  CHECK_INT(list(&r, p, 4), 1);
  CHECK_INT(p[0].count, 500);
  CHECK_STR(p[0].what, "It broke at 499.");
  CHECK_STR(p[0].where, "walker.luau, line 12");
  CHECK_INT(p[0].line, 12);
  CHECK(p[0].hint == NULL && p[0].fix == NULL);
  uint64_t key = p[0].key;
  d.line = 13;
  d.message = "Something else.";
  sink.fn(sink.user, &d);
  CHECK_INT(list(&r, p, 4), 2);
  CHECK_INT(p[0].key, key);
  CHECK(p[1].key != key);
  // What is printed differs by its words, wherever it comes from.
  d = (spfx_diag){.severity = SPFX_NOTE, .code = "script.print", .asset = id_of(WALKER), .line = 3};
  d.message = "one";
  sink.fn(sink.user, &d);
  sink.fn(sink.user, &d);
  d.message = "two";
  sink.fn(sink.user, &d);
  CHECK_INT(list(&r, p, 4), 4);
  CHECK_INT(p[2].count, 2);
  CHECK_INT(p[2].severity, SPFX_NOTE);
  CHECK_STR(p[3].what, "two");
  rig_end(&r);
}

TEST(a_flood_of_different_problems_ends_somewhere) {
  rig r;
  rig_start(&r, "flood");
  spfx_diag_sink sink = ses_diag(r.ses);
  spfx_diag d = {
      .severity = SPFX_ERROR, .code = "script.error", .message = "Broken.", .asset = id_of(WALKER)};
  sink.fn(sink.user, &d);
  for (int i = 0; i < 3000; i++) {
    char message[64];
    snprintf(message, sizeof(message), "line %d", i);
    sink.fn(sink.user, &(spfx_diag){.severity = SPFX_NOTE, .code = "script.print", .message = message});
  }
  CHECK(ses_problems(r.ses, NULL, 0) <= 1000);
  CHECK_INT(problems_with(&r, "Broken.", NULL), 1); // Errors outlive what was printed.
  rig_end(&r);
}

TEST(a_script_that_fails_in_every_tick_is_one_line) {
  rig r;
  rig_start_with(
      &r, "failing",
      "\n[entity." FOX "]\nname = \"Fox\"\nscript.clumsy.source = \"@" CLUMSY_ID " scripts/clumsy.luau\"\n"
      "\n[entity." OAK "]\nname = \"Oak\"\nscript.clumsy.source = \"@" CLUMSY_ID " scripts/clumsy.luau\"\n");
  rig_write(&r, "scripts/clumsy.luau",
            "-- spfx:id " CLUMSY_ID "\nlocal Clumsy = {}\n\nfunction Clumsy.start(self)\n"
            "    print(\"here\")\nend\n\nfunction Clumsy.tick(self, dt)\n    error(\"I fell.\")\nend\n\n"
            "return Clumsy\n");
  rig_close(&r);
  rig_open(&r);
  rig_ready(&r);
  rig_play(&r);
  char *before = scene_text(&r);
  CHECK(ses_play_start(r.ses));
  rig_playing(&r);
  Uint64 end = SDL_GetTicks() + 2500; // The runtime counts what repeats once a second.
  while (SDL_GetTicks() < end) {
    rig_frames(&r, 10);
    SDL_Delay(10);
  }
  ses_problem fell = {0}, here = {0};
  CHECK_INT(problems_with(&r, "I fell.", &fell), 1);
  CHECK(fell.count > 100);
  CHECK_STR(fell.where, "clumsy.luau, line 9");
  CHECK_INT(fell.severity, SPFX_ERROR);
  CHECK_INT(problems_with(&r, "here", &here), 1);
  CHECK_INT(here.count, 2);
  CHECK_INT(here.severity, SPFX_NOTE);
  CHECK_INT(problems_with(&r, "The same thing happened", NULL), 0);
  CHECK_INT(problems_with(&r, "Called from", NULL), 0);
  ses_row row = {0};
  CHECK(ses_row_of(r.ses, fell.item, &row));
  CHECK_INT(row.problems, 1);
  CHECK(fell.goes);
  ses_play_stop(r.ses);
  CHECK_INT(problems_with(&r, "I fell.", NULL), 1); // To be read after the game.
  char *after = scene_text(&r);
  CHECK_STR(after, before);
  free(after);
  free(before);
  CHECK(ses_play_start(r.ses)); // The next play starts with a clean list.
  CHECK_INT(problems_with(&r, "I fell.", NULL), 0);
  rig_end(&r);
}

// ---- Missing files ----

TEST(a_missing_file_can_be_replaced_by_a_similar_one) {
  rig r;
  rig_start_with(&r, "fix",
                 "\n[entity." FOX "]\nname = \"Fox\"\nsprite.image = \"@3pm5q1nxw1rn art/stones.png\"\n"
                 "\n[entity." OAK "]\nname = \"Oak\"\nsprite.image = \"@2vgs9zm5h3bv art/waterfall.png\"\n");
  char *before = scene_text(&r);
  ses_problem p[4] = {0};
  CHECK_INT(list(&r, p, 4), 2);
  size_t fox = p[0].item.id.value == id_of(FOX).value ? 0 : 1;
  CHECK_STR(p[fox].where, "one, Fox");
  CHECK_STR(p[fox].fix, "Use stone.png");
  CHECK(p[fox].hint != NULL);
  CHECK(p[1 - fox].fix == NULL); // Nothing is close enough to a waterfall.
  CHECK(!ses_fix_problem(r.ses, 1 - fox));
  CHECK(!ses_fix_problem(r.ses, 99));
  ses_row row = {0};
  CHECK(ses_row_of(r.ses, item_of(FOX), &row));
  CHECK_INT(row.problems, 1);
  CHECK(ses_go_to_problem(r.ses, fox));
  CHECK_STR(only_selected(&r), "Fox");
  CHECK(!ses_go_to_problem(r.ses, 99));
  CHECK(ses_fix_problem(r.ses, fox));
  CHECK_INT(list(&r, p, 4), 1);
  CHECK(ses_row_of(r.ses, item_of(FOX), &row));
  CHECK_INT(row.problems, 0);
  CHECK_UNDO(&r, before, "Use stone.png");
  CHECK(ses_undo(r.ses));
  CHECK_INT(list(&r, p, 4), 2); // Undone, it is missing again.
  free(before);
  rig_end(&r);
}

TEST(a_file_that_comes_back_solves_its_problem) {
  rig r;
  rig_start(&r, "back");
  char *stone = NULL;
  size_t size = 0;
  char path[1024];
  snprintf(path, sizeof(path), "%s/art/stone.png", r.root);
  stone = SDL_LoadFile(path, &size);
  char *meta = rig_read(&r, "art/stone.png.meta.toml");
  rig_remove(&r, "art/stone.png");
  rig_remove(&r, "art/stone.png.meta.toml");
  size_t count = 0;
  for (int i = 0; i < 1000 && count != 3; i++) {
    ses_update(r.ses, 0.01f);
    count = problems_with(&r, "was moved or deleted", NULL);
    SDL_Delay(5);
  }
  CHECK_INT(count, 3); // Fox, Oak and Elm.
  rig_write(&r, "art/stone.png.meta.toml", meta);
  CHECK(SDL_SaveFile(path, stone, size));
  for (int i = 0; i < 1000 && count != 0; i++) {
    ses_update(r.ses, 0.01f);
    count = problems_with(&r, "was moved or deleted", NULL);
    SDL_Delay(5);
  }
  CHECK_INT(count, 0);
  SDL_free(stone);
  free(meta);
  rig_end(&r);
}

TEST(a_warning_goes_when_its_line_is_repaired) {
  rig r;
  rig_start_with(&r, "repair",
                 "\n[entity." FOX "]\nname = \"Fox\"\nlight.energy = -4.0\ncamera.height = 5.0\n");
  ses_problem bad = {0};
  CHECK_INT(problems_with(&r, "The Energy of ", &bad), 1);
  CHECK_STR(bad.where, "one, Fox");
  CHECK(bad.line > 0);
  spfx_property p;
  select_only(&r, FOX);
  CHECK(property_of(&r, "camera.height", &p));
  CHECK(ses_property_set(r.ses, &p, &(float){6}, SES_EDIT_DONE));
  CHECK_INT(problems_with(&r, "The Energy of ", NULL), 1); // Another line of the same thing.
  CHECK(property_of(&r, "light.energy", &p));
  CHECK(ses_property_set(r.ses, &p, &(float){2}, SES_EDIT_DONE));
  CHECK_INT(problems_with(&r, "The Energy of ", NULL), 0);
  CHECK(ses_undo(r.ses));
  CHECK_INT(problems_with(&r, "The Energy of ", NULL), 1);
  rig_end(&r);
}

TEST(a_misspelt_field_gets_its_right_name) {
  rig r;
  rig_start_with(&r, "misspelt",
                 "\n[entity." FOX "]\nname = \"Fox\"\nsprite.colour = \"#ff8800\"\nsprite.wobble = 3\n"
                 "\n[entity." OAK
                 "]\nname = \"Oak\"\nsprite.color = \"#112233\"\nsprite.colour = \"#ff8800\"\n");
  char *before = scene_text(&r);
  ses_problem p[8] = {0};
  CHECK_INT(list(&r, p, 8), 3);
  size_t colour = 99;
  for (size_t i = 0; i < 3; i++) {
    bool mine = p[i].item.id.value == id_of(FOX).value && strstr(p[i].what, "sprite.colour");
    if (mine) colour = i;
    CHECK_STR(p[i].fix ? p[i].fix : "", mine ? "Rename to color" : ""); // Oak has a color already.
  }
  CHECK(ses_fix_problem(r.ses, colour));
  CHECK_STR(spfx_doc_get(r.ses->store, (spfx_at){id_of(SCENE), id_of(FOX)}, "sprite.color"), "\"#ff8800\"");
  CHECK(spfx_doc_get(r.ses->store, (spfx_at){id_of(SCENE), id_of(FOX)}, "sprite.colour") == NULL);
  CHECK_INT(list(&r, p, 8), 2); // The wobble and Oak's are still there.
  CHECK_UNDO(&r, before, "Rename to color");
  free(before);
  rig_end(&r);
}

TEST(a_warning_about_an_unknown_value_goes_with_its_line) {
  rig r;
  rig_start_with(&r, "unknown-value",
                 "\n[entity." FOX "]\nname = \"Fox\"\nsprite.colour = \"#ff8800\"\nsprite.wobble = 3\n");
  ses_problem colour = {0};
  CHECK_INT(problems_with(&r, "\"sprite.colour\"", &colour), 1);
  CHECK(colour.hint && strstr(colour.hint, "misspelled"));
  spfx_at fox = {id_of(SCENE), id_of(FOX)};
  CHECK(spfx_doc_begin(r.ses->store, "Repair"));
  CHECK(spfx_doc_set(r.ses->store, fox, "sprite.colour", NULL));
  CHECK(spfx_doc_commit(r.ses->store));
  CHECK_INT(problems_with(&r, "\"sprite.colour\"", NULL), 0);
  CHECK_INT(problems_with(&r, "\"sprite.wobble\"", NULL), 1);
  rig_end(&r);
}

TEST(a_warning_about_a_name_or_a_tag_goes_with_it) {
  rig r;
  rig_start_with(&r, "name-tag",
                 "\n[entity." FOX
                 "]\nname = \"Fox/Vixen\"\ntags = 5\nscript.none.speed = 3\nspirte.size = 2\n");
  ses_problem p[8] = {0};
  CHECK_INT(list(&r, p, 8), 4);
  CHECK(ses_rename(r.ses, item_of(FOX), "Fox"));
  CHECK_INT(list(&r, p, 8), 3);
  // Without its last field a component is still there, so that goes too.
  static const char *const keys[][2] = {
      {"tags", NULL}, {"script.none.speed", "script.none"}, {"spirte.size", "spirte"}};
  for (int i = 0; i < 3; i++) {
    CHECK(spfx_doc_begin(r.ses->store, "Repair"));
    for (int k = 0; k < 2 && keys[i][k]; k++)
      CHECK(spfx_doc_set(r.ses->store, (spfx_at){id_of(SCENE), id_of(FOX)}, keys[i][k], NULL));
    CHECK(spfx_doc_commit(r.ses->store));
    CHECK_INT(list(&r, p, 8), 2 - i);
  }
  rig_end(&r);
}

TEST(a_warning_stays_when_only_a_comment_changes) {
  rig r;
  rig_start_with(&r, "comment", "\n[entity." FOX "]\nname = \"Fox\"\nspirte.size = 2\nsprite.wobble = 3\n");
  CHECK_INT(problems_with(&r, "\"spirte\".", NULL), 1); // The sentence ends with the word it is about.
  CHECK_INT(problems_with(&r, "\"sprite.wobble\".", NULL), 1);
  char *before = scene_text(&r);
  const char *header = strstr(before, "[entity." FOX "]");
  CHECK(header != NULL);
  char after[1024];
  snprintf(after, sizeof(after), "%.*s# It waits by the gate.\n%s", header ? (int)(header - before) : 0,
           before, header ? header : "");
  spfx_doc_edits edits = {0};
  CHECK(spfx_doc_diff(r.ses->store, id_of(SCENE), after, strlen(after), &edits));
  CHECK_INT(edits.count, 1);
  CHECK_STR(edits.count ? edits.items[0].key : NULL, "");
  CHECK_INT(spfx_doc_apply(r.ses->store, edits.items, edits.count, "Comment", NULL, 0), 0);
  spfx_doc_edits_free(&edits);
  char *now = scene_text(&r);
  CHECK_STR(now, after);
  CHECK_INT(problems_with(&r, "\"spirte\".", NULL), 1);
  CHECK_INT(problems_with(&r, "\"sprite.wobble\".", NULL), 1);
  free(now);
  free(before);
  rig_end(&r);
}

// ---- A problem belongs to one document, thing and field ----

#define MISSING_IMAGE "sprite.image = \"@3pm5q1nxw1rn art/stones.png\"\n"

TEST(moving_or_renaming_a_thing_keeps_what_is_wrong_with_it) {
  rig r;
  rig_start_with(&r, "stays",
                 "\n[entity." FOX "]\nname = \"Fox\"\n" MISSING_IMAGE
                 "sprite.wobble = 3\nlight.energy = -4.0\n"
                 "\n[entity." OAK "]\nname = \"Oak\"\ntransform.position = [5.0, 0.0, 0.0]\n");
  ses_problem missing = {0}, now = {0};
  CHECK_INT(problems_with(&r, "was moved or deleted", &missing), 1);
  spfx_vec3 before = local_of(&r, FOX);
  drag(&r, 400, 300, 464, 300);
  CHECK(local_of(&r, FOX).x > before.x + 1);
  ses_update(r.ses, 0);
  CHECK_INT(problems_with(&r, "was moved or deleted", &now), 1);
  CHECK_INT(now.key, missing.key);
  CHECK_STR(now.where, "one, Fox");
  CHECK_STR(now.fix, "Use stone.png");
  CHECK(ses_rename(r.ses, item_of(FOX), "Vixen"));
  CHECK(ses_move_item(r.ses, item_of(FOX), item_of(OAK), (ses_item){0}));
  CHECK(ses_save(r.ses));
  ses_run(r.ses, "check", NULL, NULL);
  ses_update(r.ses, 0);
  CHECK_INT(problems_with(&r, "was moved or deleted", &now), 1);
  CHECK_INT(now.key, missing.key);
  CHECK_STR(now.where, "one, Vixen");
  CHECK_INT(problems_with(&r, "\"sprite.wobble\"", NULL), 1);
  CHECK_INT(problems_with(&r, "The Energy of ", NULL), 1);
  spfx_property p;
  select_only(&r, FOX);
  CHECK(property_of(&r, "sprite.image", &p));
  spfx_id stone = id_of(STONE);
  CHECK(ses_property_set(r.ses, &p, &stone, SES_EDIT_DONE));
  ses_update(r.ses, 0);
  CHECK_INT(problems_with(&r, "was moved or deleted", NULL), 0); // Only now is that place right.
  CHECK(ses_undo(r.ses));
  ses_update(r.ses, 0);
  CHECK_INT(problems_with(&r, "was moved or deleted", NULL), 1);
  rig_end(&r);
}

TEST(a_fix_repairs_the_field_its_problem_is_about) {
  rig r;
  rig_start_with(&r, "right-field",
                 "\n[entity." FOX "]\nname = \"Fox\"\n" MISSING_IMAGE
                 "mesh.mesh = \"@2vgs9zm5h3bv models/knights.glb\"\nlight.energy = -4.0\n");
  ses_problem p[8] = {0};
  CHECK_INT(list(&r, p, 8), 3);
  size_t light = 9, mesh = 9;
  for (size_t i = 0; i < 3; i++) {
    if (strstr(p[i].what, "The Energy of ")) {
      light = i;
      CHECK(p[i].fix == NULL);
    } else {
      bool model = p[i].fix && !strcmp(p[i].fix, "Use knight.glb");
      if (model) mesh = i;
      if (!model) CHECK_STR(p[i].fix, "Use stone.png");
    }
  }
  CHECK(light < 3 && mesh < 3);
  CHECK(!ses_fix_problem(r.ses, light));
  CHECK(ses_fix_problem(r.ses, mesh));
  spfx_at fox = {id_of(SCENE), id_of(FOX)};
  CHECK(strstr(spfx_doc_get(r.ses->store, fox, "mesh.mesh"), "models/knight.glb") != NULL);
  CHECK(strstr(spfx_doc_get(r.ses->store, fox, "sprite.image"), "art/stones.png") != NULL);
  CHECK_INT(list(&r, p, 8), 2);
  CHECK_INT(problems_with(&r, "The Energy of ", NULL), 1);
  CHECK_INT(problems_with(&r, "was moved or deleted", NULL), 1);
  rig_end(&r);
}

// Whether every problem of `before` is listed as it was, with its thing and fix.
static void still_listed(rig *r, const ses_problem *before, size_t count, const char *when) {
  ses_problem after[16] = {0};
  size_t total = list(r, after, 16);
  for (size_t i = 0; i < count; i++) {
    bool found = false;
    for (size_t k = 0; k < total && k < 16 && !found; k++)
      found = !strcmp(before[i].what, after[k].what) && !strcmp(before[i].where, after[k].where) &&
              before[i].item.id.value == after[k].item.id.value &&
              (ses_playing(r->ses) || !before[i].fix == !after[k].fix); // None is offered in a game.
    if (!found)
      test_fail(__FILE__, __LINE__, "%s: \"%s\" (%s) is gone", when, before[i].what, before[i].where);
  }
}

// The words and places are copied, because what the list points to lasts one update.
static size_t remember(rig *r, ses_problem *out) {
  static char what[16][256], where[16][128];
  size_t count = list(r, out, 16);
  for (size_t i = 0; i < count && i < 16; i++) {
    snprintf(what[i], sizeof(what[i]), "%s", out[i].what);
    snprintf(where[i], sizeof(where[i]), "%s", out[i].where);
    out[i].what = what[i];
    out[i].where = where[i];
  }
  return count;
}

TEST(another_script_in_a_slot_ends_what_was_said_about_the_one_before) {
  rig r;
  rig_start_with(&r, "swap",
                 "\n[entity." FOX "]\nname = \"Fox\"\nscript.walker.source = \"@" WALKER
                 " scripts/walker.luau\"\nscript.walker.speed = \"fast\"\n");
  rig_write(&r, "scripts/runner.luau",
            "-- spfx:id " RUNNER "\nlocal fields = spfx.fields({ speed = \"slow\" })\n"
            "return { fields = fields }\n");
  rig_close(&r);
  rig_open(&r);
  CHECK_INT(problems_with(&r, "The Speed of Fox ", NULL), 1);
  spfx_store *store = r.ses->store;
  spfx_at at = {id_of(SCENE), id_of(FOX)};
  CHECK(spfx_doc_set(store, at, "script.walker.source", "\"@" RUNNER " scripts/runner.luau\""));
  CHECK_INT(problems_with(&r, "The Speed of Fox ", NULL), 0); // Its speed is a word.
  CHECK(spfx_doc_set(store, at, "script.walker.source", "\"@" WALKER " scripts/walker.luau\""));
  CHECK_INT(problems_with(&r, "The Speed of Fox ", NULL), 1);
  // The same script under another path is the same script.
  CHECK(spfx_doc_set(store, at, "script.walker.source", "\"@" WALKER " moved/walker.luau\""));
  CHECK_INT(problems_with(&r, "The Speed of Fox ", NULL), 1);
  rig_end(&r);
}

TEST(a_conflict_stays_said_until_the_scene_is_saved) {
  rig r;
  rig_start(&r, "conflict");
  spfx_at fox = {id_of(SCENE), id_of(FOX)};
  CHECK(spfx_doc_set(r.ses->store, fox, "name", "\"Mine\""));
  char *disk = rig_read(&r, "scenes/one.scene.toml"), *word = strstr(disk, "\"Fox\"");
  CHECK(word != NULL);
  memcpy(word, "\"Owl\"", 5);
  rig_write(&r, "scenes/one.scene.toml", disk);
  free(disk);
  Uint64 end = SDL_GetTicks() + 20000;
  size_t found = 0;
  while (!found && SDL_GetTicks() < end) {
    ses_update(r.ses, 0.01f);
    ses_problem p[16];
    size_t count = ses_problems(r.ses, p, 16);
    for (size_t i = 0; i < count && i < 16; i++) found += p[i].hint && strstr(p[i].hint, "Saving writes");
    SDL_Delay(5);
  }
  CHECK_INT(found, 1);
  size_t before = ses_problems(r.ses, NULL, 0);
  CHECK(spfx_doc_set(r.ses->store, fox, "name", "\"Ours\""));
  CHECK(spfx_doc_set(r.ses->store, fox, "transform.position", "[1.0, 1.0, 0.0]"));
  ses_update(r.ses, 0);
  CHECK_INT(ses_problems(r.ses, NULL, 0), before); // Saving would still overwrite the other version.
  CHECK(ses_save(r.ses));
  ses_update(r.ses, 0);
  CHECK_INT(problems_with(&r, "was kept as", NULL), 1);
  ses_problem said[8];
  for (size_t i = 0, count = ses_problems(r.ses, said, 8); i < count && i < 8; i++)
    CHECK(!said[i].hint || !strstr(said[i].hint, "Saving writes"));
  rig_end(&r);
}

TEST(pressing_play_leaves_the_scenes_problems) {
  rig r;
  rig_start_with(
      &r, "play-keeps",
      "\n[entity." FOX "]\nname = \"Fox\"\n" MISSING_IMAGE "sprite.wobble = 3\nlight.energy = -4.0\n"
      "\n[entity." OAK "]\nname = \"Oak\"\nscript.broken.source = \"@" BROKEN_ID " scripts/broken.luau\"\n");
  rig_write(&r, "scripts/broken.luau", "-- spfx:id " BROKEN_ID "\nlocal Broken = {\n");
  rig_close(&r);
  rig_open(&r);
  rig_ready(&r);
  rig_play(&r);
  ses_problem before[16] = {0};
  size_t count = remember(&r, before);
  CHECK_INT(problems_with(&r, "cannot be read, so it is left out", NULL), 1);
  CHECK_INT(problems_with(&r, "was moved or deleted", NULL), 1);
  for (int round = 0; round < 2; round++) {
    CHECK(ses_play_start(r.ses));
    rig_playing(&r);
    rig_frames(&r, 5);
    still_listed(&r, before, count, "while playing");
    ses_play_stop(r.ses);
    rig_frames(&r, 5);
    still_listed(&r, before, count, "after Stop");
  }
  // Repaired, the script's line goes once the scene has been cooked with it.
  rig_write(&r, "scripts/broken.luau", "-- spfx:id " BROKEN_ID "\nreturn {}\n");
  wait_for(&r, "Expected identifier", 0);
  CHECK(ses_play_start(r.ses));
  rig_playing(&r);
  rig_frames(&r, 5);
  ses_play_stop(r.ses);
  rig_frames(&r, 5);
  CHECK_INT(problems_with(&r, "cannot be read, so it is left out", NULL), 0);
  rig_end(&r);
}

TEST(a_scene_damaged_outside_stays_said_after_play) {
  rig r;
  rig_start(&r, "play-damaged");
  char *good = scene_text(&r), damaged[4096];
  snprintf(damaged, sizeof(damaged), "%s\n[entity.000000000v01]\nname = [\n", good);
  rig_write(&r, "scenes/one.scene.toml", damaged);
  wait_for(&r, "can't be read", 1);
  rig_play(&r);
  CHECK(ses_play_start(r.ses));
  rig_playing(&r);
  rig_frames(&r, 5);
  ses_play_stop(r.ses);
  rig_frames(&r, 5);
  CHECK_INT(problems_with(&r, "can't be read", NULL), 1);
  rig_write(&r, "scenes/one.scene.toml", good); // The mistake is taken back, to the letter.
  wait_for(&r, "can't be read", 0);
  free(good);
  rig_end(&r);
}

TEST(a_change_made_outside_keeps_what_is_still_wrong) {
  rig r;
  rig_start_with(&r, "outside",
                 "\n[entity." FOX "]\nname = \"Fox\"\nsprite.wobble = 3\nlight.energy = -4.0\n");
  CHECK_INT(problems_with(&r, "\"sprite.wobble\"", NULL), 1);
  char *text = scene_text(&r), changed[4096];
  snprintf(changed, sizeof(changed), "%s\n[entity." OAK "]\nname = \"Oak\"\n", text);
  rig_write(&r, "scenes/one.scene.toml", changed);
  Uint64 end = SDL_GetTicks() + 20000;
  ses_row row;
  while (!ses_row_of(r.ses, item_of(OAK), &row) && SDL_GetTicks() < end) {
    ses_update(r.ses, 0.01f);
    SDL_Delay(5);
  }
  ses_update(r.ses, 0);
  CHECK(ses_row_of(r.ses, item_of(OAK), &row));
  CHECK_INT(problems_with(&r, "\"sprite.wobble\"", NULL), 1);
  CHECK_INT(problems_with(&r, "The Energy of ", NULL), 1);
  free(text);
  rig_end(&r);
}

TEST(a_problem_stays_with_its_own_scene) {
  rig r;
  rig_start_with(&r, "own-scene", "\n[entity." FOX "]\nname = \"Fox\"\nlight.energy = -4.0\n");
  ses_problem bad = {0};
  CHECK_INT(problems_with(&r, "The Energy of ", &bad), 1);
  CHECK_STR(bad.where, "one, Fox");
  CHECK(ses_open_scene(r.ses, id_of(SECOND))); // Its Knight has Fox's ID.
  ses_update(r.ses, 0);
  CHECK_INT(problems_with(&r, "\"light.energy\"", &bad),
            1); // Of a scene that isn't open only the key is known.
  CHECK_INT(bad.item.id.value, 0);
  CHECK(!strncmp(bad.where, "one.scene.toml, line ", 21));
  ses_row row = {0};
  CHECK(ses_row_of(r.ses, item_of(FOX), &row));
  CHECK_INT(row.problems, 0);
  CHECK(bad.goes); // To its own scene, and never to the Knight.
  CHECK(ses_go_to_problem(r.ses, 0));
  CHECK_STR(ses_scene_name(r.ses), "one");
  CHECK_STR(only_selected(&r), "Fox");
  CHECK(ses_row_of(r.ses, item_of(FOX), &row));
  CHECK_INT(row.problems, 1);
  rig_play(&r);
  CHECK(ses_open_scene(r.ses, id_of(SECOND)));
  CHECK(ses_play_start(r.ses)); // No other scene can be opened now.
  CHECK_INT(problems_with(&r, "\"light.energy\"", &bad), 1);
  CHECK(!bad.goes);
  CHECK(!ses_go_to_problem(r.ses, 0));
  ses_play_stop(r.ses);
  CHECK(ses_open_scene(r.ses, id_of(SCENE)));
  // What a game said belongs to the scene that was played.
  spfx_diag_sink sink = ses_diag(r.ses);
  sink.fn(sink.user, &(spfx_diag){.severity = SPFX_ERROR,
                                  .code = "script.error",
                                  .message = "Ouch.",
                                  .asset = id_of(SCENE),
                                  .object = id_of(FOX)});
  CHECK(ses_row_of(r.ses, item_of(FOX), &row));
  CHECK_INT(row.problems, 2);
  CHECK(ses_open_scene(r.ses, id_of(SECOND)));
  CHECK(ses_row_of(r.ses, item_of(FOX), &row));
  CHECK_INT(row.problems, 0);
  CHECK(ses_open_scene(r.ses, id_of(SCENE)));
  CHECK(ses_row_of(r.ses, item_of(FOX), &row));
  CHECK_INT(row.problems, 2);
  rig_end(&r);
}

// ---- Fixes of scenes not open yet ----

#define GONE "0000000000zz"

TEST(a_fix_is_offered_in_a_scene_that_was_listed_before_it_was_opened) {
  rig r;
  rig_start(&r, "late-fix");
  rig_close(&r);
  rig_write(&r, "scenes/two.scene.toml",
            "spfx = \"scene 1\"\nid = \"" SECOND "\"\n\n[entity." FOX "]\nname = \"Knight\"\n"
            "mesh.mesh = \"@" GONE " models/knights.glb\"\n");
  rig_open(&r);
  ses_problem p = {0};
  CHECK_INT(problems_with(&r, "isn't in the project", &p), 1);
  CHECK(p.fix == NULL); // Its scene isn't open.
  CHECK(ses_open_scene(r.ses, id_of(SECOND)));
  CHECK_INT(problems_with(&r, "was moved or deleted", &p), 1);
  CHECK_STR(p.fix, "Use knight.glb");
  // Undo is for the scene that is open, so a fix elsewhere could not be taken back.
  CHECK(ses_open_scene(r.ses, id_of(SCENE)));
  char *before = scene_text(&r);
  select_only(&r, FOX);
  CHECK(ses_rename(r.ses, item_of(FOX), "Vixen"));
  CHECK_INT(ses_problems(r.ses, &p, 1), 1);
  CHECK(p.fix == NULL);
  CHECK(p.goes);
  size_t index = 0;
  ses_problem all[8];
  size_t count = ses_problems(r.ses, all, 8);
  while (index < count && index < 8 && all[index].key != p.key) index++;
  CHECK(!ses_fix_problem(r.ses, index));
  CHECK(ses_undo(r.ses));
  char *after = scene_text(&r);
  CHECK_STR(after, before);
  free(after);
  free(before);
  CHECK(ses_go_to_problem(r.ses, index));
  CHECK_STR(ses_scene_name(r.ses), "two");
  CHECK(ses_fix_problem(r.ses, index));
  CHECK_STR(ses_undo_label(r.ses), "Use knight.glb");
  rig_end(&r);
}

TEST(a_problem_with_nowhere_to_go_says_so) {
  rig r;
  rig_start(&r, "no-way");
  spfx_diag_sink sink = ses_diag(r.ses);
  sink.fn(sink.user, &(spfx_diag){.severity = SPFX_ERROR,
                                  .code = "import.image",
                                  .message = "This picture can't be read.",
                                  .path = "art/stone.png",
                                  .asset = id_of(STONE)});
  ses_problem p = {0};
  CHECK_INT(problems_with(&r, "This picture can't be read.", &p), 1);
  CHECK_STR(p.where, "stone.png");
  CHECK(!p.goes);
  CHECK(!ses_go_to_problem(r.ses, 0));
  rig_end(&r);
}

// ---- Commands ----

TEST(typing_undo_without_an_open_scene_changes_nothing) {
  rig r;
  rig_start(&r, "undo-nowhere");
  CHECK(spfx_doc_set(r.ses->store, (spfx_at){id_of(SCENE), id_of(FOX)}, "name", "\"Vixen\""));
  CHECK(ses_open_scene(r.ses, id_of(SECOND)));
  CHECK(ses_save(r.ses));
  rig_remove(&r, "scenes/two.scene.toml");
  wait_for(&r, "is gone", 1);
  CHECK(!ses_run(r.ses, "undo", NULL, NULL));
  CHECK(!ses_run(r.ses, "redo", NULL, NULL));
  CHECK(!ses_unsaved(r.ses));
  CHECK(ses_open_scene(r.ses, id_of(SCENE)));
  CHECK(ses_run(r.ses, "undo", NULL, NULL));
  CHECK(ses_unsaved(r.ses));
  rig_end(&r);
}

typedef struct printed {
  char text[512];
} printed;

static void take_line(void *user, const char *line) {
  printed *p = user;
  size_t used = strlen(p->text);
  snprintf(p->text + used, sizeof(p->text) - used, "%s\n", line);
}

static bool fails(spfx_call *call) {
  return spfx_call_fail(call, "It can't be done.", NULL);
}

static bool tells(spfx_call *call) {
  spfx_at at = spfx_call_object(call, "thing");
  char id[SPFX_ID_TEXT_SIZE];
  spfx_id_format(at.object, id);
  spfx_call_print(call, id);
  return true;
}

TEST(commands_work_on_the_selection) {
  static const spfx_command tell = {.name = "test.tell",
                                    .title = "Tell",
                                    .summary = "Prints the selected thing.",
                                    .example = "",
                                    .params = {{"thing", SPFX_PARAM_OBJECT, false, "What to tell."}},
                                    .run = tells};
  static const spfx_command fail = {.name = "test.fail",
                                    .title = "Fail",
                                    .summary = "Fails.",
                                    .example = "",
                                    .flags = SPFX_COMMAND_EDITS,
                                    .run = fails};
  rig r;
  rig_start(&r, "commands");
  CHECK(spfx_commands_add(ses_commands(r.ses), &tell));
  CHECK(spfx_commands_add(ses_commands(r.ses), &fail));
  select_only(&r, OAK);
  printed p = {0};
  CHECK(ses_run(r.ses, "  test.tell", take_line, &p));
  CHECK_STR(p.text, OAK "\n");
  CHECK(!ses_run(r.ses, "test.fail", NULL, NULL));
  CHECK(ses_undo_label(r.ses) == NULL);
  CHECK(!ses_run(r.ses, "test.nothing", NULL, NULL));
  CHECK(!ses_run(r.ses, "", NULL, NULL));
  CHECK(!ses_run(r.ses, NULL, NULL, NULL));
  // A drag in progress ends before the command begins its own step.
  press(&r, 400, 300);
  move(&r, 432, 300);
  CHECK(ses_run(r.ses, "test.tell", NULL, NULL));
  CHECK_STR(ses_undo_label(r.ses), "Move Fox");
  rig_play(&r);
  CHECK(ses_play_start(r.ses));
  CHECK(!ses_run(r.ses, "test.fail", NULL, NULL));
  CHECK_INT(problems_with(&r, "isn't possible while playing", NULL), 1);
  rig_end(&r);
}

// ---- Other programs ----

#ifndef _WIN32
TEST(opens_scripts_in_the_named_editor) {
  rig r;
  rig_start(&r, "editor");
  char script[1100], told[1100], command[2400];
  snprintf(script, sizeof(script), "%s/editor.sh", r.base);
  snprintf(told, sizeof(told), "%s/told.txt", r.base);
  static const char body[] = "#!/bin/sh\nprintf '%s|' \"$@\" > \"$1.part\"\nmv \"$1.part\" \"$1\"\n";
  CHECK(SDL_SaveFile(script, body, sizeof(body) - 1));
  snprintf(command, sizeof(command), "/bin/sh \"%s\" \"%s\" -g {file}:{line} \"two words\"", script, told);
  CHECK(SDL_setenv_unsafe("SPFX_EDITOR", command, 1) == 0);
  CHECK(ses_open_outside(r.ses, id_of(WALKER), 7));
  char *text = NULL;
  for (int i = 0; i < 1000 && !text; i++) {
    text = SDL_LoadFile(told, NULL);
    if (!text) SDL_Delay(5);
  }
  char wanted[2400];
  snprintf(wanted, sizeof(wanted), "%s|-g|%s/scripts/walker.luau:7|two words|", told, r.root);
  CHECK_STR(text, wanted);
  SDL_free(text);
  // Nothing but text that a person writes, and nothing that isn't there.
  CHECK(!ses_open_outside(r.ses, id_of(STONE), 0));
  CHECK(!ses_open_outside(r.ses, id_of(SCENE), 0));
  CHECK(!ses_open_outside(r.ses, (spfx_id){0}, 0));
  CHECK(SDL_setenv_unsafe("SPFX_EDITOR", "/no/such/program {file}", 1) == 0);
  CHECK(!ses_open_outside(r.ses, id_of(WALKER), 0));
  CHECK_INT(problems_with(&r, "No program could be started", NULL), 1);
  SDL_unsetenv_unsafe("SPFX_EDITOR");
  rig_end(&r);
}
#endif

TEST(a_word_for_a_batch_file_holds_nothing_that_cmd_would_expand) {
  CHECK(ses_batch_can_take("C:\\games\\my game (2)\\scripts\\a&b^c.luau:7"));
  CHECK(ses_batch_can_take("-g"));
  CHECK(!ses_batch_can_take("C:\\%TEMP%\\walker.luau"));
  CHECK(!ses_batch_can_take("a\" & del b & \".luau"));
  CHECK(!ses_batch_can_take("!path!.luau"));
  CHECK(!ses_batch_can_take("two\nlines"));
}

// ---- Event sheets ----

#define RULES "5s9vfeb62khg"

TEST(a_sheet_reads_as_sentences) {
  rig r;
  rig_start(&r, "sheet");
  rig_write(&r, "sheets/rules.sheet.toml",
            "spfx = \"sheet 1\"\nid = \"" RULES "\"\n"
            "\n[variable.000000000v01]\nname = \"score\"\nvalue = 0\n"
            "\n[row.1111111111r1]\n"
            "\n[do.222222222a01]\nparent = \"1111111111r1\"\nop = \"add\"\ntarget = \"score\"\nvalue = 1\n"
            "\n[if.222222222c01]\nparent = \"1111111111r1\"\nop = \"compare\"\nleft = \"score\"\n"
            "is = \"<\"\nright = \"7\"\n"
            "\n[row.1111111111r2]\nparent = \"1111111111r1\"\n"
            "\n[row.1111111111r3]\n");
  rig_close(&r);
  rig_open(&r);
  ses_sheet_line line[8] = {0};
  static const struct {
    const char *object;
    ses_sheet_part part;
    int row;
  } wanted[] = {
      {"1111111111r1", SES_SHEET_ROW, 1},
      {"222222222c01", SES_SHEET_CONDITION, 1}, // Before what then happens, though later in the file.
      {"222222222a01", SES_SHEET_ACTION, 1},
      {"1111111111r2", SES_SHEET_ROW, 2},
      {"1111111111r3", SES_SHEET_ROW, 3}};
  CHECK_INT(ses_sheet(r.ses, id_of(RULES), line, 8), 5);
  for (int i = 0; i < 5; i++) {
    CHECK_INT(line[i].at.doc.value, id_of(RULES).value);
    CHECK_INT(line[i].at.object.value, id_of(wanted[i].object).value);
    CHECK_INT(line[i].part, wanted[i].part);
    CHECK_INT(line[i].row, wanted[i].row);
    CHECK_INT(line[i].problems, 0);
  }
  CHECK(strstr(line[1].sentence, "score") != NULL && strstr(line[1].sentence, "7") != NULL);
  CHECK_STR(line[4].sentence, "Always: do nothing yet.");
  // Problems count where they are: at a block, or at the row whose number is all that's known.
  spfx_diag d = {.severity = SPFX_ERROR, .code = "sheet.wrong", .message = "Wrong.", .asset = id_of(RULES)};
  spfx_diag_sink sink = ses_diag(r.ses);
  d.object = id_of("222222222a01");
  sink.fn(sink.user, &d);
  d.object = (spfx_id){0};
  d.line = 3;
  sink.fn(sink.user, &d);
  CHECK_INT(ses_sheet(r.ses, id_of(RULES), line, 8), 5);
  for (int i = 0; i < 5; i++) CHECK_INT(line[i].problems, i == 2 || i == 4);
  // Fewer lines than there are, and what isn't a sheet.
  CHECK_INT(ses_sheet(r.ses, id_of(RULES), line, 2), 5);
  CHECK_INT(ses_sheet(r.ses, id_of(RULES), NULL, 0), 5);
  CHECK_INT(ses_sheet(r.ses, id_of(SCENE), line, 8), 0);
  CHECK_INT(ses_sheet(r.ses, (spfx_id){0}, line, 8), 0);
  rig_end(&r);
}
