// Moving several things in the outline at once.
#include "support.h"

#include <stdlib.h>

// The names below an item, with spaces between them.
static const char *under(rig *r, const char *parent) {
  static char out[512];
  ses_row rows[32];
  size_t count = ses_children(r->ses, parent ? item_of(parent) : (ses_item){0}, rows, 32);
  out[0] = 0;
  for (size_t i = 0; i < count && i < 32; i++)
    snprintf(out + strlen(out), sizeof(out) - strlen(out), "%s%s", i ? " " : "", rows[i].name);
  return out;
}

// `parent` and `after` may be NULL for none.
static bool move_two(rig *r, const char *a, const char *b, const char *parent, const char *after) {
  const ses_item items[2] = {item_of(a), item_of(b)};
  return ses_move_items(r->ses, items, b ? 2 : 1, parent ? item_of(parent) : (ses_item){0},
                        after ? item_of(after) : (ses_item){0});
}

TEST(several_things_move_in_one_step_and_keep_their_order_and_places) {
  rig r;
  rig_start(&r, "move-several");
  char *before = scene_text(&r);
  spfx_vec3 fox = world_of(&r, FOX), elm = world_of(&r, ELM);
  CHECK(move_two(&r, ELM, FOX, SUN, NULL)); // Named the other way round.
  CHECK_STR(under(&r, SUN), "Fox Elm");
  CHECK_STR(under(&r, NULL), "Trees Sun Camera");
  CHECK_VEC3(world_of(&r, FOX), fox.x, fox.y, fox.z, 1e-3);
  CHECK_VEC3(world_of(&r, ELM), elm.x, elm.y, elm.z, 1e-3);
  CHECK_UNDO(&r, before, "Move 2 things into Sun");
  free(before);
  rig_end(&r);
}

TEST(what_is_below_another_chosen_thing_goes_with_it) {
  rig r;
  rig_start(&r, "move-nested");
  CHECK(move_two(&r, OAK, TREES, SUN, NULL));
  CHECK_STR(under(&r, SUN), "Trees");
  CHECK_STR(under(&r, TREES), "Oak Elm");
  CHECK_STR(ses_undo_label(r.ses), "Move Trees into Sun");
  rig_end(&r);
}

TEST(several_things_can_be_reordered) {
  rig r;
  rig_start(&r, "move-order");
  char *before = scene_text(&r);
  CHECK(move_two(&r, CAMERA, SUN, NULL, NULL)); // At the end already.
  CHECK(ses_undo_label(r.ses) == NULL);
  CHECK(move_two(&r, TREES, SUN, NULL, TREES)); // After one of them, which is where they are.
  CHECK(ses_undo_label(r.ses) == NULL);
  const ses_item items[2] = {item_of(CAMERA), item_of(SUN)};
  CHECK(ses_move_items(r.ses, items, 2, (ses_item){0}, (ses_item){.id = SPFX_DOC_FIRST}));
  CHECK_STR(under(&r, NULL), "Sun Camera Fox Trees");
  CHECK_UNDO(&r, before, "Reorder 2 things");
  CHECK(ses_undo(r.ses));
  CHECK(move_two(&r, CAMERA, FOX, NULL, FOX)); // Nothing that stays is before it, so they lead.
  CHECK_STR(under(&r, NULL), "Fox Camera Trees Sun");
  CHECK_UNDO(&r, before, "Reorder 2 things");
  CHECK(ses_undo(r.ses));
  CHECK(move_two(&r, FOX, NULL, NULL, SUN));
  CHECK_STR(under(&r, NULL), "Trees Sun Fox Camera");
  CHECK_UNDO(&r, before, "Reorder Fox");
  free(before);
  rig_end(&r);
}

TEST(several_things_move_out_of_their_parents) {
  rig r;
  rig_start(&r, "move-out");
  char *before = scene_text(&r);
  CHECK(move_two(&r, OAK, ELM, NULL, NULL));
  CHECK_STR(under(&r, NULL), "Fox Trees Sun Camera Oak Elm");
  CHECK_VEC3(world_of(&r, OAK), 5, 2, 0, 1e-3);
  CHECK_UNDO(&r, before, "Move 2 things out of Trees");
  CHECK(ses_undo(r.ses));
  CHECK(move_two(&r, SUN, NULL, FOX, NULL));
  CHECK(move_two(&r, OAK, SUN, NULL, NULL));
  CHECK_STR(ses_undo_label(r.ses), "Move 2 things to the top");
  free(before);
  rig_end(&r);
}

// Refused for this reason, and nothing is done.
static void refused(rig *r, const ses_item *items, size_t count, ses_item parent, ses_item after,
                    const char *words) {
  char *before = scene_text(r);
  const char *label = ses_undo_label(r->ses), *why = NULL;
  CHECK(!ses_can_move_items(r->ses, items, count, parent, after, &why));
  CHECK(why && strstr(why, words));
  CHECK(!ses_move_items(r->ses, items, count, parent, after));
  char *now = scene_text(r);
  CHECK_STR(now, before);
  CHECK(ses_undo_label(r->ses) == label);
  free(now);
  free(before);
}

TEST(a_move_that_cannot_be_done_says_why_and_does_nothing) {
  rig r;
  rig_start(&r, "move-refused");
  const ses_item none = {0};
  const ses_item two[2] = {item_of(FOX), item_of(TREES)}, sun[1] = {item_of(SUN)};
  refused(&r, two, 2, item_of(TREES), none, "Trees can't be put into itself.");
  refused(&r, two, 2, item_of(OAK), none, "Trees can't be put into Oak, which is inside it.");
  refused(&r, sun, 1, none, item_of(OAK), "no longer there");
  refused(&r, sun, 1, item_of(STONE), none, "no longer there");
  const ses_item gone[1] = {item_of(STONE)};
  refused(&r, gone, 1, none, none, "no longer there");
  refused(&r, sun, 0, none, none, "Nothing is chosen");
  CHECK(spfx_doc_begin(r.ses->store, "Flatten"));
  CHECK(spfx_doc_set(r.ses->store, ses_at(r.ses, id_of(FOX)), "transform.scale", "[0.0, 0.0, 0.0]"));
  CHECK(ses_finish(r.ses));
  refused(&r, sun, 1, item_of(FOX), none, "Sun can't be put into Fox, because that is scaled to nothing.");
  const char *why = "old";
  CHECK(ses_can_move_items(r.ses, sun, 1, item_of(ELM), none, &why));
  CHECK(why == NULL);
  CHECK_STR(under(&r, ELM), ""); // Asking moves nothing.
  rig_play(&r);
  CHECK(ses_play_start(r.ses));
  CHECK(!ses_can_move_items(r.ses, sun, 1, none, none, &why));
  CHECK(why && strstr(why, "while the game runs"));
  CHECK(!ses_move_items(r.ses, sun, 1, none, none));
  ses_play_stop(r.ses);
  rig_end(&r);
}
