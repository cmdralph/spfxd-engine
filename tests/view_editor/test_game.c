// A game takes away some of what is chosen. All of it is back once the game stops, and nobody has chosen
// anything meanwhile.
#include "view_editor/rules.h"
#include "view_editor/switch.h"
#include "view_editor/things.h"

static void take_away(desk *d, const char *name) {
  const spfx_entity there = ses_entity(d->ses, desk_item(d, name));
  CHECK(there.id != 0);
  spfx_despawn(ses_world(d->ses), there);
  desk_frames(d, 5);
}

// The value was kept from the game, so somebody has moved the Fox.
TEST(what_a_kept_value_moved_comes_into_view_also_if_the_game_took_something_else) {
  for (int i = 0; i < 4; i++) {
    const bool deep = i & 1, taken = i & 2;
    desk d;
    if (!open_with(&d, "kept-moved", deep, "Path coin")) return;
    choose_both(&d, (const char *const[]){"Path coin", "Fox"}, 2);
    go_far_away(&d);
    CHECK(free_share(&d, "Fox") < 0.01f);
    const spfx_id fox = desk_item(&d, "Fox").id;
    desk_play(&d);
    if (taken) take_away(&d, "Path coin");
    CHECK_INT(ses_selection(d.ses, NULL, 0), taken ? 1 : 2);
    CHECK(spfx_doc_set(d.ses->store, ses_at(d.ses, fox), "transform.position", "[-20.0, 0.0, 0.0]"));
    desk_frames(&d, 5);
    desk_stop(&d);
    desk_frames(&d, 40);
    CHECK_INT(ses_selection(d.ses, NULL, 0), 2);
    switch_to(&d, LOOK_BENCH);
    check_whole(&d, "Fox", taken ? "kept from a game that took the coin" : "kept from a game");
    desk_close(&d);
  }
}

// The sheet doesn't take what comes back for something that was just chosen.
TEST(a_game_that_takes_everything_chosen_moves_no_view_above_the_sheet) {
  static const char *const names[] = {"Path coin", "Ledge coin"};
  for (int count = 1; count <= 2; count++) {
    desk d;
    if (!desk_open_sized(&d, "sheet-game", LOOK_CANVAS, 800, 700)) return;
    choose_both(&d, names, count);
    desk_frames(&d, 40);
    go_far_away(&d);
    const float middle = middle_of(&d);
    desk_play(&d);
    for (int i = 0; i < count; i++) take_away(&d, names[i]);
    CHECK_INT(ses_selection(d.ses, NULL, 0), 0);
    desk_stop(&d);
    desk_frames(&d, 40);
    CHECK_INT(ses_selection(d.ses, NULL, 0), count);
    CHECK_NEAR(middle_of(&d), middle, 0.01f);
    desk_close(&d);
  }
}

// But somebody who chooses something else while it runs, or nothing, and then the same again, wants to see
// it.
TEST(what_is_chosen_again_after_a_game_stands_above_the_sheet) {
  for (int other = 0; other < 2; other++) {
    desk d;
    if (!desk_open_sized(&d, "sheet-again", LOOK_CANVAS, 800, 700)) return;
    desk_select(&d, "Path coin");
    desk_frames(&d, 40);
    go_far_away(&d);
    desk_play(&d);
    if (other)
      desk_select(&d, "Fox");
    else
      ses_select_none(d.ses);
    spfx_ui_invalidate(d.look->ui, d.look->screen);
    desk_frames(&d, 5);
    desk_select(&d, "Path coin");
    desk_frames(&d, 5);
    desk_stop(&d);
    desk_frames(&d, 40);
    check_whole(&d, "Path coin", other ? "chosen after the Fox" : "chosen after nothing");
    desk_close(&d);
  }
}

// A hand goes back to where the card was, whatever is left of what it is about.
TEST(the_card_stays_when_a_game_takes_one_of_several_things) {
  static const char *const names[] = {"Path coin", "High coin"};
  for (int i = 0; i < 4; i++) {
    desk d;
    if (!desk_open_sized(&d, "card-game", LOOK_CANVAS, 1440, 900)) return;
    choose_both(&d, (const char *const[]){names[i / 2], "Fox"}, 2);
    desk_frames(&d, 60);
    if (i & 1) desk_right_drag(&d, 700, 300, 1100, 300);
    desk_frames(&d, 40);
    const spfx_rect was = card_at(&d);
    CHECK(was.w > 0);
    desk_play(&d);
    take_away(&d, names[i / 2]);
    desk_frames(&d, 40);
    CHECK_NEAR(card_at(&d).x, was.x, 0.5f);
    desk_stop(&d);
    desk_frames(&d, 60);
    CHECK_NEAR(card_at(&d).x, was.x, 0.5f);
    CHECK_NEAR(card_at(&d).y, was.y, 0.5f);
    desk_close(&d);
  }
}
