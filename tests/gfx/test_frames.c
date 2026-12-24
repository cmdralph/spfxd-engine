// Over several passes and frames: what is streamed, windows, reading back, and a device that is lost.
#include "gfx/kit.h"

TEST(viewport_and_scissor) {
  kit k;
  kit_open(&k);
  gfx_frame_begin(k.gfx);
  begin_pass(&k);
  bind_all(&k);
  recording_clear(&k.r);
  gfx_viewport(k.gfx, 10, 12, 54, 20);
  gfx_scissor(k.gfx, -10, 8, 30, 1000);
  gfx_scissor(k.gfx, INT32_MAX, 0, UINT32_MAX, 1); // Empty: nothing is drawn, nothing fails.
  gfx_draw(k.gfx, 0, 6, 1);
  gfx_scissor(k.gfx, 0, 8, 20, 24); // What the backend already has.
  gfx_draw(k.gfx, 0, 6, 1);
  gfx_viewport(k.gfx, 0, 0, 0, 10);
  gfx_draw(k.gfx, 0, 6, 1);
  CHECK_INT(k.r.diag_count, 0);
  CHECK_STR(k.r.log, "viewport 10,12 54x20\nscissor 0,8 20x24\n"
                     "draw 0+6 x1 pipeline #9 vertices #1+0 #2+16 indices #3+0 f0=#6 linear f1=#7 repeat\n");
  recording_clear(&k.r);
  static const struct {
    int32_t x, y;
    uint32_t width, height;
  } outside[] = {{11, 0, 54, 10}, {0, 1, 1, 32}, {-1, 0, 5, 5}, {0, -1, 5, 5}, {INT32_MAX, 0, UINT32_MAX, 1}};
  for (int i = 0; i < BAS_COUNT(outside); i++) {
    gfx_viewport(k.gfx, 0, 0, 64, 32);
    gfx_viewport(k.gfx, outside[i].x, outside[i].y, outside[i].width, outside[i].height);
    gfx_draw(k.gfx, 0, 6, 1);
  }
  EXPECT_DIAG(&k.r, "gfx.viewport", "54 x 10");
  CHECK_INT(recording_count(&k.r, "draw"), 0);
  gfx_pass_end(k.gfx);
  gfx_frame_end(k.gfx);
  recording_close(&k.r);
}

TEST(stream_slices_are_aligned_and_flushed_before_passes) {
  kit k;
  kit_open(&k);
  gfx_slice a, b, c, none;
  CHECK(!gfx_stream(k.gfx, false, 16, &none));
  EXPECT_DIAG(&k.r, "gfx.stream-time", "outside a frame");
  gfx_frame_begin(k.gfx);
  CHECK(!gfx_stream(k.gfx, false, 0, &none) && !none.buffer.id);
  uint8_t *first = gfx_stream(k.gfx, false, 5, &a);
  uint8_t *second = gfx_stream(k.gfx, false, 32, &b);
  CHECK(gfx_stream(k.gfx, true, 12, &c) != NULL);
  CHECK(first && second == first + 16 && (uintptr_t)first % 16 == 0);
  CHECK_INT(a.offset, 0);
  CHECK_INT(b.offset, 16);
  CHECK(a.buffer.id == b.buffer.id && a.buffer.id != c.buffer.id);
  CHECK(!gfx_buffer_write(k.gfx, a.buffer, 0, "abcd", 4));
  EXPECT_DIAG(&k.r, "gfx.stream-write", "gfx_buffer_write");
  gfx_buffer_destroy(k.gfx, a.buffer);
  EXPECT_DIAG(&k.r, "gfx.not-yours", "Streamed geometry");
  recording_clear(&k.r);
  begin_pass(&k);
  CHECK(strstr(k.r.log, "stream_flush #10 0..48\nstream_flush #11 0..12\npass_begin") == k.r.log);
  CHECK(!gfx_stream(k.gfx, false, 16, &none));
  EXPECT_DIAG(&k.r, "gfx.stream-time", "inside a pass");
  bind_all(&k);
  gfx_set_vertices(k.gfx, 1, b);
  gfx_draw(k.gfx, 0, 6, 2);
  CHECK(strstr(k.r.log, "#10+16") != NULL);
  gfx_pass_end(k.gfx);

  // More after a pass: only the new bytes are flushed, and also when no pass follows.
  recording_clear(&k.r);
  CHECK(gfx_stream(k.gfx, false, 16, &a) == first + 48);
  gfx_frame_end(k.gfx);
  CHECK_STR(k.r.log, "stream_map #10\nstream_flush #10 48..64\nframe_end\n");

  // A slice lives as long as its frame.
  gfx_frame_begin(k.gfx);
  begin_pass(&k);
  gfx_set_vertices(k.gfx, 0, b);
  EXPECT_DIAG(&k.r, "gfx.old-frame", "Streamed geometry");
  gfx_pass_end(k.gfx);
  gfx_frame_end(k.gfx);
  recording_close(&k.r);
}

TEST(stream_gaps_hold_zeros) {
  kit k;
  kit_open(&k);
  gfx_slice slice;
  gfx_frame_begin(k.gfx);
  uint8_t *memory = gfx_stream(k.gfx, false, 64, &slice);
  CHECK(memory != NULL);
  memset(memory, 255, 64);
  gfx_frame_end(k.gfx);
  // What earlier frames left between the pieces must not make equal frames look different.
  gfx_frame_begin(k.gfx);
  uint8_t *first = gfx_stream(k.gfx, false, 5, &slice);
  uint8_t *second = gfx_stream(k.gfx, false, 5, &slice);
  CHECK(first == memory && second == memory + 16);
  for (int i = 5; i < 16; i++) CHECK_INT(memory[i], 0);
  CHECK_INT(memory[4], 255);
  CHECK_INT(memory[16], 255);
  gfx_frame_end(k.gfx);
  recording_close(&k.r);
}

TEST(stream_grows_while_a_frame_is_open) {
  kit k;
  kit_open(&k);
  gfx_slice old, big;
  for (int frame = 0; frame < 2; frame++) {
    recording_clear(&k.r);
    gfx_frame_begin(k.gfx);
    uint8_t *before = gfx_stream(k.gfx, false, 1000, &old);
    memset(before, 7, 1000);
    uint8_t *after = gfx_stream(k.gfx, false, 3u << 20, &big);
    CHECK(after != NULL);
    memset(after, 8, 3u << 20);
    CHECK_INT(before[999], 7);
    CHECK((old.buffer.id != big.buffer.id) == (frame == 0));
    begin_pass(&k);
    bind_all(&k);
    gfx_set_vertices(k.gfx, 0, old); // Slices from before the growth still draw.
    gfx_set_vertices(k.gfx, 1, big);
    gfx_draw(k.gfx, 0, 6, 1);
    CHECK_INT(recording_count(&k.r, "draw 0+6"), 1);
    gfx_pass_end(k.gfx);
    CHECK_INT(recording_count(&k.r, "stream_destroy"), 0);
    gfx_frame_end(k.gfx);
    CHECK_INT(recording_count(&k.r, "stream_create"), frame == 0 ? 2 : 0);
    CHECK_INT(recording_count(&k.r, "frame_end\nstream_destroy"), frame == 0 ? 1 : 0);
    CHECK_INT(k.r.diag_count, 0);
  }
  gfx_frame_begin(k.gfx);
  CHECK(!gfx_stream(k.gfx, false, UINT32_MAX, &big));
  EXPECT_DIAG(&k.r, "gfx.stream-size", "at most 512 MB");
  gfx_frame_end(k.gfx);
  recording_close(&k.r);
}

TEST(stream_is_settled_after_one_frame_whatever_the_pieces) {
  // The first piece makes a stream that the others fill and outgrow, so no single stream held the whole
  // frame.
  static const uint32_t pieces[] = {1000000, 900000, 1100000, 1000000, 200000};
  recording r;
  gfx_device *gfx = recording_open(&r);
  for (int frame = 0; frame < 3; frame++) {
    recording_clear(&r);
    gfx_frame_begin(gfx);
    gfx_slice slice;
    for (int i = 0; i < BAS_COUNT(pieces); i++) CHECK(gfx_stream(gfx, false, pieces[i], &slice) != NULL);
    gfx_frame_end(gfx);
    CHECK((recording_count(&r, "stream_create") > 0) == (frame == 0));
    CHECK((r.allocations > 0) == (frame == 0));
    CHECK_INT(gfx_get_stats(gfx).uploaded_bytes, 4200000);
  }
  recording_close(&r);
}

static void busy_frame(kit *k, SDL_Window *window) {
  gfx_frame_begin(k->gfx);
  uint32_t w, h;
  gfx_texture screen = gfx_window_acquire(k->gfx, window, &w, &h);
  CHECK(screen.id && w == 640 && h == 480);
  uint8_t pixels[64] = {0};
  gfx_texture_write(k->gfx, k->image, NULL, pixels, sizeof pixels);
  gfx_slice slice;
  for (int i = 0; i < 100; i++) CHECK(gfx_stream(k->gfx, i % 2, 20000, &slice) != NULL);
  gfx_stream(k->gfx, false, 160, &slice);
  begin_pass(k);
  bind_all(k);
  gfx_set_vertices(k->gfx, 1, slice);
  gfx_draw(k->gfx, 0, 6, 10);
  gfx_draw(k->gfx, 0, 3, 2);
  gfx_pass_end(k->gfx);
  gfx_pass_begin(k->gfx, &(gfx_pass_desc){.color = screen, .name = "screen"});
  gfx_set_vertices(k->gfx, 0, (gfx_slice){{0}, 0}); // A mistake in every frame costs nothing either.
  gfx_pass_end(k->gfx);
  gfx_readback readback = gfx_readback_request(k->gfx, k->target);
  gfx_frame_end(k->gfx);
  CHECK(gfx_readback_poll(k->gfx, readback, &w, &h) && w == 64 && h == 32);
  gfx_readback_release(k->gfx, readback);
}

TEST(a_second_identical_frame_allocates_nothing) {
  kit k;
  kit_open(&k);
  int storage;
  SDL_Window *window = (SDL_Window *)(void *)&storage; // Only its address matters.
  CHECK(gfx_window_attach(k.gfx, window, true));
  busy_frame(&k, window);
  CHECK(k.r.allocations > 0);
  gfx_stats first = gfx_get_stats(k.gfx);
  recording_clear(&k.r);
  busy_frame(&k, window);
  CHECK_INT(k.r.allocations, 0);
  CHECK_INT(k.r.diag_count, 0);
  gfx_stats second = gfx_get_stats(k.gfx);
  CHECK_INT(first.pipelines_created, 1); // Made while loading, before the first frame.
  CHECK_INT(second.pipelines_created, 0);
  CHECK_INT(second.passes, 2);
  CHECK_INT(second.draws, 2);
  CHECK_INT(second.instances, 12);
  CHECK_INT(second.uploaded_bytes, 64 + 100 * 20000 + 160);
  CHECK(second.gpu_wait_ms >= 0);
  recording_close(&k.r);
}

TEST(windows) {
  recording r;
  gfx_device *gfx = recording_open(&r);
  int storage[3];
  SDL_Window *w[3];
  for (int i = 0; i < 3; i++) w[i] = (SDL_Window *)(void *)&storage[i]; // Only their addresses matter.
  CHECK(gfx_window_flags(gfx) == 42);
  CHECK(!gfx_window_attach(gfx, NULL, false));
  EXPECT_DIAG(&r, "gfx.no-window", "none");
  CHECK(gfx_window_attach(gfx, w[0], false) && gfx_window_attach(gfx, w[1], true) &&
        gfx_window_attach(gfx, w[2], true));
  CHECK(!gfx_window_attach(gfx, w[1], true));
  EXPECT_DIAG(&r, "gfx.window-attached", "already");
  uint32_t width = 1, height = 1;
  CHECK(!gfx_window_acquire(gfx, w[0], &width, &height).id && !width && !height);
  EXPECT_DIAG(&r, "gfx.no-frame", "window");

  gfx_frame_begin(gfx);
  recording_clear(&r);
  gfx_texture image[3];
  for (int i = 0; i < 3; i++) image[i] = gfx_window_acquire(gfx, w[i], &width, &height);
  CHECK_STR(r.log, "window_acquire #1\nwindow_acquire #2 may wait\nwindow_acquire #3\n");
  CHECK(!gfx_window_acquire(gfx, w[1], &width, &height).id);
  EXPECT_DIAG(&r, "gfx.window-twice", "twice");
  gfx_texture_desc info;
  CHECK(gfx_texture_info(gfx, image[1], &info));
  CHECK(info.width == 640 && info.height == 480 && info.format == GFX_BGRA8 && info.target);
  gfx_texture_destroy(gfx, image[1]);
  EXPECT_DIAG(&r, "gfx.not-yours", "window's image");
  uint8_t pixel[4] = {0};
  CHECK(!gfx_texture_write(gfx, image[1], &(gfx_region){.width = 1, .height = 1}, pixel, 4));
  EXPECT_DIAG(&r, "gfx.write-target", "window's image");
  CHECK(!gfx_readback_request(gfx, image[1]).id);
  EXPECT_DIAG(&r, "gfx.readback-window", "window's image");
  gfx_pass_begin(gfx, &(gfx_pass_desc){.color = image[1], .name = "screen"});
  gfx_set_texture(gfx, GFX_FRAGMENT, 0, image[2], (gfx_sampler){0});
  EXPECT_DIAG(&r, "gfx.texture-unreadable", "window's image");
  gfx_window_detach(gfx, w[2]);
  EXPECT_DIAG(&r, "gfx.window-in-pass", "detached");
  gfx_pass_end(gfx);
  gfx_window_detach(gfx, w[1]); // Its image dies with it, and the next window sets the pace.
  gfx_pass_begin(gfx, &(gfx_pass_desc){.color = image[1], .name = "gone"});
  EXPECT_DIAG(&r, "gfx.old-frame", "window's image");
  gfx_pass_end(gfx);
  gfx_frame_end(gfx);

  gfx_frame_begin(gfx);
  recording_clear(&r);
  gfx_window_acquire(gfx, w[2], &width, &height);
  CHECK_STR(r.log, "window_acquire #3 may wait\n");
  r.minimised = true;
  CHECK(!gfx_window_acquire(gfx, w[0], &width, &height).id && !width);
  CHECK_INT(r.diag_count, 0); // Being minimised is no mistake.
  gfx_frame_end(gfx);
  r.fail = "window_acquire";
  for (int i = 0; i < 2; i++) {
    gfx_frame_begin(gfx);
    CHECK(!gfx_window_acquire(gfx, w[0], &width, &height).id);
    gfx_frame_end(gfx);
  }
  EXPECT_DIAG(&r, "gfx.window-image", "made to fail");
  gfx_window_detach(gfx, w[0]);
  gfx_window_detach(gfx, w[0]); // Harmless.
  gfx_frame_begin(gfx);
  gfx_window_acquire(gfx, w[0], &width, &height);
  EXPECT_DIAG(&r, "gfx.window-detached", "not attached");
  gfx_frame_end(gfx);
  r.fail = "window_attach";
  CHECK(!gfx_window_attach(gfx, w[1], false));
  EXPECT_DIAG(&r, "gfx.window-failed", "made to fail");
  // A failure to attach must not hide a later failure of the same window's image.
  r.fail = NULL;
  r.minimised = false;
  CHECK(gfx_window_attach(gfx, w[1], false));
  r.fail = "window_acquire";
  gfx_frame_begin(gfx);
  CHECK(!gfx_window_acquire(gfx, w[1], &width, &height).id);
  EXPECT_DIAG(&r, "gfx.window-image", "made to fail");
  gfx_frame_end(gfx);
  recording_close(&r);
}

TEST(readback) {
  kit k;
  kit_open(&k);
  uint32_t w = 1, h = 1;
  CHECK(!gfx_readback_request(k.gfx, k.target).id);
  EXPECT_DIAG(&k.r, "gfx.readback-time", "outside a frame");
  gfx_frame_begin(k.gfx);
  CHECK(!gfx_readback_request(k.gfx, k.image).id);
  EXPECT_DIAG(&k.r, "gfx.readback-format", "\"hero\"");
  CHECK(!gfx_readback_request(k.gfx, k.layers).id);
  EXPECT_DIAG(&k.r, "gfx.readback-format", "\"pages\"");
  gfx_readback readback = gfx_readback_request(k.gfx, k.target);
  gfx_texture_destroy(k.gfx, k.target); // The copy does not need it any more.
  CHECK(readback.id && !gfx_readback_poll(k.gfx, readback, &w, &h) && !w && !h);
  gfx_frame_end(k.gfx);
  CHECK(gfx_readback_poll(k.gfx, readback, &w, &h) != NULL);
  CHECK(w == 64 && h == 32);
  gfx_readback_release(k.gfx, readback);
  CHECK(!gfx_readback_poll(k.gfx, readback, &w, &h));
  EXPECT_DIAG(&k.r, "gfx.dead-handle", "readback");
  recording_close(&k.r);
}

static void call_everything(kit *k, SDL_Window *window) {
  gfx_device *gfx = k->gfx;
  uint32_t w, h;
  gfx_slice slice;
  gfx_texture_desc info, texture = {.width = 1, .height = 1, .format = GFX_R8};
  uint8_t pixels[64] = {0};
  CHECK(!gfx_frame_begin(gfx) && !gfx_window_attach(gfx, window, true));
  CHECK(!gfx_window_acquire(gfx, window, &w, &h).id);
  CHECK(!gfx_buffer_create(gfx, &(gfx_buffer_desc){.bytes = 4}).id && !gfx_texture_create(gfx, &texture).id);
  gfx_shader_desc shader = shader_desc();
  gfx_pipeline_desc pipeline = pipeline_desc(k->shader);
  CHECK(!gfx_shader_create(gfx, &shader).id && !gfx_pipeline_create(gfx, &pipeline).id);
  CHECK(!gfx_buffer_write(gfx, k->vertices, 0, pixels, 4));
  CHECK(!gfx_texture_write(gfx, k->image, NULL, pixels, 64) && !gfx_texture_info(gfx, k->image, &info));
  CHECK(!gfx_stream(gfx, false, 16, &slice) && !slice.buffer.id);
  begin_pass(k);
  bind_all(k);
  gfx_viewport(gfx, 0, 0, 1, 1);
  gfx_scissor(gfx, 0, 0, 1, 1);
  gfx_set_uniforms(gfx, 0, pixels, 16);
  gfx_draw(gfx, 0, 6, 1);
  gfx_pass_end(gfx);
  gfx_readback readback = gfx_readback_request(gfx, k->target);
  CHECK(!readback.id && !gfx_readback_poll(gfx, readback, &w, &h));
  gfx_readback_release(gfx, readback);
  gfx_texture_destroy(gfx, k->image);
  gfx_buffer_destroy(gfx, k->vertices);
  gfx_shader_destroy(gfx, k->shader);
  gfx_pipeline_destroy(gfx, k->pipeline);
  gfx_wait_idle(gfx);
  CHECK(!gfx_frame_end(gfx));
}

TEST(a_lost_device_does_nothing) {
  static const char *const moments[] = {"frame_begin", "frame_end"};
  for (int i = 0; i < 2; i++) {
    kit k;
    kit_open(&k);
    int storage;
    SDL_Window *window = (SDL_Window *)(void *)&storage; // Only its address matters.
    gfx_window_attach(k.gfx, window, true);
    CHECK(!gfx_lost(k.gfx));
    k.r.fail = moments[i];
    CHECK(gfx_frame_begin(k.gfx) == (i == 1));
    if (i == 1) {
      gfx_slice slice;
      uint32_t w, h;
      gfx_window_acquire(k.gfx, window, &w, &h);
      gfx_stream(k.gfx, false, 2u << 20, &slice);
      begin_pass(&k);
      gfx_texture_destroy(k.gfx, k.layers);
      gfx_pass_end(k.gfx);
      CHECK(!gfx_frame_end(k.gfx));
    }
    CHECK(gfx_lost(k.gfx));
    EXPECT_DIAG(&k.r, "gfx.device-lost", "made to fail");
    recording_clear(&k.r);
    call_everything(&k, window);
    CHECK_STR(k.r.log, "");
    CHECK_INT(k.r.diag_count, 0);
    gfx_window_detach(k.gfx, window); // The app still destroys its windows.
    CHECK_INT(recording_count(&k.r, "window_destroy"), 1);
    recording_close(&k.r);
  }
}

TEST(destroy_frees_everything_in_any_state) {
  kit k;
  kit_open(&k);
  gfx_slice slice;
  gfx_frame_begin(k.gfx);
  gfx_stream(k.gfx, false, 16, &slice);
  gfx_readback_request(k.gfx, k.target);
  begin_pass(&k);
  gfx_buffer_destroy(k.gfx, k.vertices);
  recording_close(&k.r); // In the middle of a pass.
  gfx_destroy(NULL);
}

TEST(long_names_are_cut_between_characters) {
  recording r;
  gfx_device *gfx = recording_open(&r);
  char name[200] = "x";
  for (int i = 0; i < 60; i++) strcat(name, "\xC3\xA4"); // Two bytes each, starting at an odd place.
  CHECK(!gfx_buffer_create(gfx, &(gfx_buffer_desc){.name = name}).id);
  CHECK_INT(r.diag_count, 1);
  CHECK(bas_utf8_valid(bas_str(r.diag_message)));
  CHECK(strstr(r.diag_message, "\xC3\xA4\"") != NULL);
  recording_close(&r);
}
