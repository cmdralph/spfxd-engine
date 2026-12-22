#include "ui_fixture.h"

#define BOX(...) (&(spfx_ui_box){__VA_ARGS__})

static void plain_boxes(spfx_ui *ui, void *user) {
  (void)user;
  spfx_ui_begin(ui,
                BOX(.id = "screen", .width = SPFX_UI_GROW, .height = SPFX_UI_GROW, .layout = SPFX_UI_ROW));
  spfx_ui_begin(ui, BOX(.id = "side", .width = SPFX_UI_PT(300), .height = SPFX_UI_GROW));
  spfx_ui_leaf(ui, BOX(.id = "top", .width = SPFX_UI_GROW, .height = SPFX_UI_PT(40)));
  spfx_ui_leaf(ui, BOX(.id = "rest", .width = SPFX_UI_GROW, .height = SPFX_UI_GROW));
  spfx_ui_end(ui);
  spfx_ui_leaf(ui, BOX(.id = "view", .width = SPFX_UI_GROW, .height = SPFX_UI_GROW,
                       .role = SPFX_UI_ROLE_IMAGE, .label = "Scene view"));
  spfx_ui_end(ui);
}

TEST(a_tree_of_plain_boxes_dumps) {
  ui_fixture f;
  ui_fixture_open_with(
      &f, &(spfx_ui_desc){0},
      &(spfx_ui_surface_desc){.width = 2560, .height = 1440, .scale = 2, .build = plain_boxes});
  ui_step(&f);
  CHECK_STR(ui_dump_of(&f), "surface 1280x720 scale=2\n"
                            "  group \"screen\" [0 0 1280 720]\n"
                            "    group \"side\" [0 0 300 720]\n"
                            "      group \"top\" [0 0 300 40]\n"
                            "      group \"rest\" [0 40 300 680]\n"
                            "    image \"Scene view\" [300 0 980 720]\n");
  ui_fixture_close(&f);
}
