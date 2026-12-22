#include "ui_fixture.h"

static void plain_boxes(spfx_ui *ui, void *user) {
  (void)user;
  spfx_ui_begin(ui,
                UI_BOX(.id = "screen", .width = SPFX_UI_GROW, .height = SPFX_UI_GROW, .layout = SPFX_UI_ROW));
  spfx_ui_begin(ui, UI_BOX(.id = "side", .width = SPFX_UI_PT(300), .height = SPFX_UI_GROW));
  spfx_ui_leaf(ui, UI_BOX(.id = "top", .width = SPFX_UI_GROW, .height = SPFX_UI_PT(40)));
  spfx_ui_leaf(ui, UI_BOX(.id = "rest", .width = SPFX_UI_GROW, .height = SPFX_UI_GROW));
  spfx_ui_end(ui);
  spfx_ui_leaf(ui, UI_BOX(.id = "view", .width = SPFX_UI_GROW, .height = SPFX_UI_GROW,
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

#define SIZE(w, h) .width = SPFX_UI_PT(w), .height = SPFX_UI_PT(h)

typedef struct extra {
  const char *value;
  int level, position, set_size;
  uint8_t state;
} extra;

static void leaf(spfx_ui *ui, ui_widget widget, const spfx_ui_box *box, extra e) {
  ui_node *n = ui_open(ui, box, widget, NULL);
  n->decl.value = e.value;
  n->decl.level = e.level;
  n->decl.position = e.position;
  n->decl.set_size = e.set_size;
  n->decl.state = e.state;
  ui_close(ui);
}

static void every_part(spfx_ui *ui, void *user) {
  (void)user;
  spfx_ui_begin(ui, UI_BOX(.id = "screen", .width = SPFX_UI_GROW));
  ui_open(ui, UI_BOX(.id = "things", SIZE(200, 100)), UI_W_TREE, NULL);
  leaf(ui, UI_W_TREE_ROW,
       UI_BOX(.id = "row", .text = "Player", SIZE(200, 20), .flags = SPFX_UI_FOCUSABLE | SPFX_UI_AUTOFOCUS),
       (extra){.level = 1, .position = 1, .set_size = 2, .state = UI_IS_SELECTED | UI_IS_EXPANDED});
  leaf(ui, UI_W_TREE_ROW, UI_BOX(.id = "row2", .text = "Gun", SIZE(200, 20), .flags = SPFX_UI_DISABLED),
       (extra){.level = 2, .position = 2, .set_size = 2, .state = UI_IS_COLLAPSED});
  ui_close(ui);
  leaf(ui, UI_W_NUMBER, UI_BOX(.label = "Speed", SIZE(60.4f, 20), .flags = SPFX_UI_MIXED),
       (extra){.value = "3.5 m/s"});
  leaf(ui, UI_W_CHECKBOX, UI_BOX(.label = "Say \"hi\"\\\n\x01\xff \xc3\xa9", SIZE(60, 20)),
       (extra){.state = UI_IS_CHECKED});
  spfx_ui_begin(ui, UI_BOX(.id = "hidden", SIZE(60, 20), .role = SPFX_UI_ROLE_HIDDEN));
  spfx_ui_leaf(ui, UI_BOX(.id = "secret", SIZE(10, 10)));
  spfx_ui_end(ui);
  spfx_ui_leaf(ui, UI_BOX(.text = "Title", SIZE(60, 20), .style = SPFX_UI_STYLE_HEADING));
  spfx_ui_leaf(ui, UI_BOX(.id = "go", .text = "Go", SIZE(60, 20), .flags = SPFX_UI_CLICKABLE));
  spfx_ui_end(ui);
}

TEST(a_dump_says_everything_about_a_box) {
  ui_fixture f;
  ui_fixture_open(&f, 300, 300, every_part, NULL);
  ui_step(&f);
  CHECK_STR(ui_dump_of(&f),
            "surface 300x300 scale=1\n"
            "  group \"screen\" [0 0 300 200]\n"
            "    tree \"things\" [0 0 200 100]\n"
            "      treeitem \"Player\" level=1 pos=1/2 focused selected expanded [0 0 200 20]\n"
            "      treeitem \"Gun\" level=2 pos=2/2 disabled collapsed [0 20 200 20]\n"
            "    number \"Speed\" value=\"3.5 m/s\" mixed [0 100 60 20]\n"
            "    checkbox \"Say \\\"hi\\\"\\\\\\n\\x01\\xFF \xc3\xa9\" checked [0 120 60 20]\n"
            "    heading \"Title\" [0 160 60 20]\n"
            "    button \"Go\" [0 180 60 20]\n");
  f.dump_length = 0;
  f.dump[0] = 0;
  spfx_ui_dump(f.ui, (spfx_ui_surface){77}, NULL, NULL); // No such surface: nothing is written.
  ui_fixture_close(&f);
}

static void named_boxes(spfx_ui *ui, void *user) {
  (void)user;
  for (int i = 0; i < 3; i++) {
    spfx_ui_begin(ui, UI_BOX(.key = (uint64_t)i + 1, .label = "Row", .offset = {0, (float)i * 10}));
    spfx_ui_leaf(ui, UI_BOX(.text = i == 1 ? "Only" : "Name", SIZE(10, 10)));
    spfx_ui_end(ui);
  }
  spfx_ui_leaf(ui, UI_BOX(.id = "a/b", SIZE(11, 10)));
  spfx_ui_leaf(ui, UI_BOX(.id = "c#1", SIZE(12, 10)));
  spfx_ui_leaf(ui, UI_BOX(.text = "Same", SIZE(13, 10)));
  spfx_ui_leaf(ui, UI_BOX(.label = "Same", SIZE(14, 10)));
}

TEST(boxes_are_found_by_path) {
  ui_fixture f;
  ui_fixture_open(&f, 300, 300, named_boxes, NULL);
  CHECK(spfx_ui_find(f.ui, f.surface, "Row").id == 0); // Nothing is built yet.
  ui_step(&f);
  CHECK_NEAR(ui_rect_at(&f, "Row").y, 0, 0);
  CHECK_NEAR(ui_rect_at(&f, "Row#2/Name").y, 20, 0);
  CHECK_NEAR(ui_rect_at(&f, "Only").y, 10, 0);
  CHECK_NEAR(ui_rect_at(&f, "a\\/b").w, 11, 0);
  CHECK_NEAR(ui_rect_at(&f, "c\\#1").w, 12, 0);
  CHECK_NEAR(ui_rect_at(&f, "Same").w, 14, 0); // A label counts before a text.
  const char *absent[] = {
      "",    "/",    "Row#3", "Row#99999999999999999999", "Row/Only/Name", "Nam", "Row#1/Name",
      "a/b", "Row/", "\\"};
  for (int i = 0; i < BAS_COUNT(absent); i++) CHECK(spfx_ui_find(f.ui, f.surface, absent[i]).id == 0);
  CHECK(spfx_ui_find(f.ui, f.surface, NULL).id == 0);
  CHECK(spfx_ui_find(f.ui, (spfx_ui_surface){77}, "Row").id == 0);
  ui_fixture_close(&f);
}
