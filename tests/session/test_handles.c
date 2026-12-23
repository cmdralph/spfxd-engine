// The handles of what is selected, and the marks of what can't be shown.
#include "support.h"

TEST(handles_stand_at_the_last_thing_that_has_a_place) {
  rig r;
  rig_start_with(&r, "handles-night",
                 "\n[entity." SUN "]\nname = \"Night\"\nenvironment.ambient_2d = \"#808080\"\n"
                 "\n[entity." FOX "]\nname = \"Fox\"\nsprite.size = [1.0, 1.0]\n");
  r.ses->view.pose = (ses_pose){.zoom = 1, .distance = 10};
  ses_view_show_axes(r.ses, true);
  select_only(&r, FOX);
  select_also(&r, SUN);
  spfx_vec2 origin, ends[3];
  CHECK(ses_view_axes(r.ses, &origin, ends));
  CHECK_NEAR(origin.x, 400, 0.01);
  drag(&r, origin.x + (ends[0].x - origin.x) * 0.8f, origin.y, origin.x + (ends[0].x - origin.x) * 0.8f + 32,
       origin.y);
  CHECK_VEC3(local_of(&r, FOX), 1, 0, 0, 1e-3);
  rig_end(&r);
}

// Surroundings are everywhere, so the place that they have in the file moves no view. With something in them
// they are a group like any other.
TEST(the_view_goes_to_what_has_a_place) {
  rig r;
  rig_start_with(&r, "view-night",
                 "\n[entity." SUN "]\nname = \"Night\"\nenvironment.ambient_2d = \"#808080\"\n"
                 "transform.position = [50.0, 0.0, 0.0]\n"
                 "\n[entity." ELM "]\nname = \"Evening\"\nenvironment.ambient_2d = \"#808080\"\n"
                 "transform.position = [90.0, 0.0, 0.0]\n"
                 "\n[entity." KNIGHT "]\nname = \"Star\"\nparent = \"" ELM "\"\nsprite.size = [1.0, 1.0]\n"
                 "\n[entity." FOX "]\nname = \"Fox\"\nsprite.size = [1.0, 1.0]\n");
  CHECK(ses_nowhere(r.ses, item_of(SUN)));
  CHECK(!ses_nowhere(r.ses, item_of(ELM)) && !ses_nowhere(r.ses, item_of(FOX)));
  CHECK(!ses_nowhere(r.ses, (ses_item){0}));
  select_only(&r, FOX);
  select_also(&r, SUN);
  ses_view_frame(r.ses, (spfx_rect){0}, true, 0);
  CHECK_NEAR(r.ses->view.pose.center.x, 0, 1e-3);
  select_also(&r, ELM);
  ses_view_frame(r.ses, (spfx_rect){0}, true, 0);
  CHECK_NEAR(r.ses->view.pose.center.x, 45, 1e-3);
  rig_end(&r);
}

// Whatever moves things leaves the surroundings alone, and what is written about a step is what it did.
TEST(surroundings_are_never_moved) {
  rig r;
  rig_start_with(&r, "night-stays",
                 "\n[entity." SUN "]\nname = \"Night\"\nenvironment.ambient_2d = \"#808080\"\n"
                 "\n[entity." FOX "]\nname = \"Fox\"\nsprite.size = [1.0, 1.0]\n");
  r.ses->view.pose = (ses_pose){.zoom = 1, .distance = 10};
  select_only(&r, SUN);
  ses_view_nudge(r.ses, 1, 0, true);
  CHECK_VEC3(local_of(&r, SUN), 0, 0, 0, 0);
  CHECK(!ses_unsaved(r.ses));
  CHECK(!ses_undo_label(r.ses));
  select_also(&r, FOX);
  ses_view_nudge(r.ses, 1, 0, true);
  CHECK(local_of(&r, FOX).x > 0);
  CHECK_VEC3(local_of(&r, SUN), 0, 0, 0, 0);
  CHECK_STR(ses_undo_label(r.ses), "Move Fox");
  CHECK(ses_undo(r.ses));
  drag(&r, 400, 300, 464, 300);
  CHECK(local_of(&r, FOX).x > 0.5f);
  CHECK_VEC3(local_of(&r, SUN), 0, 0, 0, 0);
  CHECK_STR(ses_undo_label(r.ses), "Move Fox");
  rig_end(&r);
}

TEST(a_damaged_model_has_a_mark_and_hides_none) {
  rig r;
  rig_start_with(&r, "handles-damaged",
                 "\n[entity." SUN "]\nname = \"Lantern\"\nlight.kind = \"point\"\n"
                 "\n[entity." ELM "]\nname = \"Knight\"\nparent = \"" SUN "\"\n"
                 "transform.position = [2.0, 0.0, 0.0]\nmesh.mesh = \"@" KNIGHT " models/knight.glb\"\n");
  r.ses->view.pose = (ses_pose){.zoom = 1, .distance = 10};
  rig_ready(&r);
  ses_marker m[4] = {0};
  CHECK_INT(ses_view_markers(r.ses, m, 4), 1);
  CHECK(m[0].seen_inside);
  rig_close(&r);
  rig_write(&r, "models/knight.glb", "This is no model.");
  rig_open(&r);
  r.ses->view.pose = (ses_pose){.zoom = 1, .distance = 10};
  rig_ready(&r);
  CHECK_INT(ses_view_markers(r.ses, m, 4), 2);
  CHECK_INT(m[0].kind, SES_KIND_LIGHT);
  CHECK(!m[0].seen_inside && !m[0].missing);
  CHECK(m[1].missing);
  CHECK(m[1].pixel.x > m[0].pixel.x + 30);
  rig_end(&r);
}
