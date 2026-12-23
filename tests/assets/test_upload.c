// What reaches the graphics card, on a backend that only writes it down.
#include "gfx/recording.c"

#include "support.h"

#define LIMIT (4u << 20)
#define ROW   (16384u * 4) // The most one update may go over: a row can't be split.

typedef struct fixture {
  recording card;
  gfx_device *gfx;
  reports said;
  fake *source;
  spfx_assets *assets;
} fixture;

static void end(fixture *t) {
  ast_destroy(t->assets);
  recording_close(&t->card); // Fails if anything is still alive.
  fake_destroy(t->source);
  free(t);
}

// One update inside a frame. Returns the bytes that went up.
static uint64_t frame(fixture *t, bool all) {
  recording_clear(&t->card);
  gfx_frame_begin(t->gfx);
  ast_update(t->assets, all);
  gfx_frame_end(t->gfx);
  return gfx_get_stats(t->gfx).uploaded_bytes;
}

static fixture *begin(void) {
  fixture *t = calloc(1, sizeof(*t));
  t->source = fake_create();
  t->gfx = recording_open(&t->card);
  t->assets =
      ast_create(&(ast_desc){.gfx = t->gfx, .source = &t->source->source, .diag = report_sink(&t->said)});
  frame(t, false); // The placeholders count towards the first one.
  return t;
}

TEST(placeholders_are_drawable_from_the_start) {
  fixture *t = begin();
  const ast_image *white = ast_get_image(t->assets, ID(0));
  const ast_image *loading = ast_get_image(t->assets, ID(1));
  CHECK(white->texture.id && loading->texture.id && white->texture.id != loading->texture.id);
  frame(t, false);
  CHECK(loading->state == AST_FAILED && loading->texture.id);
  gfx_texture_desc info;
  CHECK(gfx_texture_info(t->gfx, loading->texture, &info));
  CHECK(info.width == loading->width && info.layers == 1);
  end(t);
}

TEST(a_big_picture_goes_up_over_several_frames) {
  fixture *t = begin();
  fake_put(t->source, 1, SPFX_LOAD_READY, image_blob(1, 2048, 2048, 0)); // 16 MB.
  fake_put(t->source, 2, SPFX_LOAD_READY, image_blob(2, 64, 64, 0));
  fake_put(t->source, 3, SPFX_LOAD_READY, mesh_blob(3, 100));
  const ast_image *big = ast_get_image(t->assets, ID(1)), *small = ast_get_image(t->assets, ID(2));
  const ast_mesh *mesh = ast_get_mesh(t->assets, ID(3));
  gfx_texture before = big->texture;
  uint64_t bytes = frame(t, false);
  CHECK(bytes > LIMIT / 2 && bytes <= LIMIT + ROW);
  CHECK(small->state == AST_READY && mesh->state == AST_READY); // Not held up by the one before them.
  CHECK(big->state == AST_LOADING && big->texture.id == before.id);
  int frames = 1;
  for (; big->state == AST_LOADING && frames < 20; frames++) {
    bytes = frame(t, false);
    CHECK(bytes <= LIMIT + ROW);
  }
  CHECK(big->state == AST_READY && big->texture.id != before.id);
  CHECK(frames == 4 || frames == 5);
  CHECK_INT(frame(t, false), 0);
  end(t);
}

TEST(all_uploads_a_big_picture_in_one_go) {
  fixture *t = begin();
  fake_put(t->source, 1, SPFX_LOAD_READY, image_blob(1, 2048, 1500, 0));
  const ast_image *big = ast_get_image(t->assets, ID(1));
  CHECK_INT(frame(t, true), 2048 * 1500 * 4);
  CHECK(big->state == AST_READY);
  CHECK_INT(recording_count(&t->card, "0,0 2048x1500 layer 0"), 1);
  end(t);
}

TEST(a_change_swaps_only_when_complete_and_restarts_what_was_on_its_way) {
  fixture *t = begin();
  fake_put(t->source, 1, SPFX_LOAD_READY, image_blob(1, 8, 8, 0));
  const ast_image *image = ast_get_image(t->assets, ID(1));
  frame(t, false);
  gfx_texture old = image->texture;

  fake_put(t->source, 1, SPFX_LOAD_READY, image_blob(1, 2048, 1024, 0)); // 8 MB.
  fake_announce(t->source, 1);
  frame(t, false);
  CHECK(image->texture.id == old.id && image->width == 8 && image->state == AST_READY);
  // The next version comes before that one is done.
  fake_put(t->source, 1, SPFX_LOAD_READY, image_blob(1, 2048, 1024, 9));
  fake_announce(t->source, 1);
  frame(t, false);
  CHECK_INT(recording_count(&t->card, "texture_destroy"), 1); // The unfinished one, not what is drawn.
  CHECK_INT(recording_count(&t->card, " 0,0 2048x"), 1);      // From the top again.
  CHECK(image->texture.id == old.id);
  for (int i = 0; i < 5 && image->width == 8; i++) frame(t, false);
  CHECK(image->width == 2048 && image->texture.id != old.id);
  CHECK_INT(recording_count(&t->card, "texture_destroy"), 1);
  gfx_texture_desc info;
  CHECK(gfx_texture_info(t->gfx, image->texture, &info) && info.height == 1024);
  end(t);
}

TEST(a_new_size_without_warning_starts_over) {
  fixture *t = begin();
  fake_put(t->source, 1, SPFX_LOAD_READY, image_blob(1, 2048, 1024, 0));
  const ast_image *image = ast_get_image(t->assets, ID(1));
  frame(t, false);
  CHECK(image->state == AST_LOADING);
  fake_put(t->source, 1, SPFX_LOAD_READY, image_blob(1, 16, 16, 0)); // Served before it's announced.
  frame(t, false);
  CHECK(image->state == AST_READY && image->width == 16);
  end(t);
}

TEST(a_mesh_is_checked_piece_by_piece_and_uploaded_once) {
  fixture *t = begin();
  fake_put(t->source, 1, SPFX_LOAD_READY, mesh_blob(1, 100000)); // 2.4 MB of points, 1.2 MB of indices.
  const ast_mesh *m = ast_get_mesh(t->assets, ID(1));
  CHECK_INT(frame(t, false), 100000 * 24 + 99998 * 12);
  CHECK(m->state == AST_READY && m->wide && m->vertices.buffer.id && m->indices.buffer.id);
  uint32_t version = m->version;

  // The very last index is wrong: everything made for it goes away again.
  blob damaged = mesh_blob(1, 100000);
  memset(damaged.bytes + damaged.size - 4, 0xff, 4);
  fake_put(t->source, 1, SPFX_LOAD_READY, damaged);
  fake_announce(t->source, 1);
  frame(t, true);
  CHECK_INT(t->said.count, 1);
  CHECK_INT(recording_count(&t->card, "buffer_destroy"), 2);
  CHECK(m->state == AST_READY && m->version == version);
  end(t);
}

TEST(odd_index_counts_keep_to_the_cards_steps) {
  fixture *t = begin();
  fake_put(t->source, 1, SPFX_LOAD_READY, mesh_blob(1, 3)); // 6 bytes of indices.
  fake_put(t->source, 2, SPFX_LOAD_READY, mesh_blob(2, 60001));
  ast_get_mesh(t->assets, ID(1));
  ast_get_mesh(t->assets, ID(2));
  frame(t, false);
  CHECK(ast_get_mesh(t->assets, ID(1))->state == AST_READY);
  CHECK(ast_get_mesh(t->assets, ID(2))->state == AST_READY);
  CHECK_INT(t->said.count + t->card.diag_count, 0);
  end(t);
}

TEST(a_picture_too_big_for_the_card_is_reported) {
  recording *card = calloc(1, sizeof(*card));
  recording_init(card);
  card->caps.max_texture_size = 2048;
  gfx_device *gfx = recording_start(card);
  reports said = {0};
  fake *source = fake_create();
  fake_put(source, 1, SPFX_LOAD_READY, image_blob(1, 2049, 1, 0));
  spfx_assets *assets =
      ast_create(&(ast_desc){.gfx = gfx, .source = &source->source, .diag = report_sink(&said)});
  const ast_image *image = ast_get_image(assets, ID(1));
  ast_update(assets, false); // Allowed outside a frame too, while loading.
  CHECK(image->state == AST_FAILED);
  CHECK_INT(said.count, 1);
  CHECK_STR(said.code, "asset.image-size");
  CHECK_INT(card->diag_count, 0);
  ast_destroy(assets);
  recording_close(card);
  fake_destroy(source);
  free(card);
}

TEST(a_card_that_refuses_fails_the_asset_and_leaks_nothing) {
  const char *steps[] = {"texture_create", "texture_write", "buffer_create", "buffer_write"};
  for (int i = 0; i < 4; i++) {
    fixture *t = begin();
    fake_put(t->source, 1, SPFX_LOAD_READY, i < 2 ? image_blob(1, 4, 4, 0) : mesh_blob(1, 4));
    const ast_state *state =
        i < 2 ? &ast_get_image(t->assets, ID(1))->state : &ast_get_mesh(t->assets, ID(1))->state;
    t->card.fail = steps[i];
    frame(t, false);
    CHECK_INT(*state, AST_FAILED);
    CHECK_STR(t->said.code, "asset.upload");
    CHECK_INT(t->said.asset.value, 1);
    t->card.fail = NULL;
    fake_announce(t->source, 1);
    frame(t, false);
    CHECK_INT(*state, AST_READY);
    end(t);
  }
}

TEST(assets_still_arrive_after_the_card_is_lost) {
  fixture *t = begin();
  fake_put(t->source, 1, SPFX_LOAD_READY, image_blob(1, 2048, 2048, 0));
  fake_put(t->source, 2, SPFX_LOAD_READY, material_blob(2, 1));
  spfx_id id = ID(2);
  CHECK(!ast_preload(t->assets, &id, 1));
  frame(t, false);
  CHECK(!ast_preload(t->assets, &id, 1));
  t->card.fail = "frame_begin";
  gfx_frame_begin(t->gfx);
  CHECK(gfx_lost(t->gfx));
  ast_update(t->assets, false);
  CHECK(ast_preload(t->assets, &id, 1));
  CHECK_INT(t->said.count, 0);
  end(t);
}

TEST(no_placeholders_means_no_assets) {
  recording *card = calloc(1, sizeof(*card));
  reports said = {0};
  recording_open(card);
  card->fail = "texture_write";
  CHECK(!ast_create(&(ast_desc){.gfx = card->gfx, .diag = report_sink(&said)}));
  CHECK_STR(said.code, "asset.no-placeholders");
  recording_close(card);
  free(card);
}

TEST(a_steady_frame_uploads_and_allocates_nothing) {
  fixture *t = begin();
  fake_put(t->source, 1, SPFX_LOAD_READY, image_blob(1, 64, 64, 0));
  fake_put(t->source, 2, SPFX_LOAD_PENDING, (blob){0});
  for (int i = 0; i < 6; i++) {
    ast_get_image(t->assets, ID(1));
    ast_get_image(t->assets, ID(2));
    uint64_t bytes = frame(t, false);
    if (i >= 3) CHECK_INT(bytes + (uint64_t)t->card.allocations, 0);
  }
  end(t);
}
