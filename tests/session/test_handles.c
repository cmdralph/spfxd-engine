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
