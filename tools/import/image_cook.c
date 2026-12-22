// Pictures from the project become texture payloads.
#include "import/image.h"
#include "import/import.h"

// A transparent pixel still has a colour, and smooth sampling and mipmaps mix it into its neighbours. Each
// one takes the colour of the nearest pixel that shows, however far away that is: two sweeps over the picture
// find it, with diagonal steps counting as one.
void imp_bleed(uint8_t *rgba, uint32_t width, uint32_t height, spfx_allocator a) {
  size_t count = (size_t)width * height;
  uint16_t *distance = bas_alloc(a, count * sizeof(*distance));
  size_t shown = 0;
  for (size_t i = 0; i < count; i++) {
    distance[i] = rgba[i * 4 + 3] ? 0 : UINT16_MAX;
    shown += rgba[i * 4 + 3] != 0;
  }
  // The neighbours already visited when going forwards; going backwards they are mirrored.
  static const int STEP_X[4] = {-1, -1, 0, 1}, STEP_Y[4] = {0, -1, -1, -1};
  for (int pass = 0; shown && shown < count && pass < 2; pass++) {
    int sign = pass ? -1 : 1;
    for (size_t n = 0; n < count; n++) {
      size_t i = pass ? count - 1 - n : n;
      if (!distance[i]) continue;
      int x = (int)(i % width), y = (int)(i / width);
      for (int k = 0; k < 4; k++) {
        int nx = x + sign * STEP_X[k], ny = y + sign * STEP_Y[k];
        if (nx < 0 || ny < 0 || nx >= (int)width || ny >= (int)height) continue;
        size_t from = (size_t)ny * width + (size_t)nx;
        if (distance[from] + 1 >= distance[i]) continue;
        distance[i] = (uint16_t)(distance[from] + 1);
        memcpy(rgba + i * 4, rgba + from * 4, 3);
      }
    }
  }
  bas_free(a, distance, count * sizeof(*distance));
}

bool imp_texture_cook(spfx_bytes file, const char *path, uint32_t flags, spfx_allocator a,
                      spfx_diag_sink diag, spfx_bytes *out) {
  a = bas_allocator_or_default(a);
  *out = (spfx_bytes){0};
  imp_image image;
  if (!imp_image_decode(file, path, a, diag, &image)) return false;
  spfx_texture_payload head = {
      .width = (uint32_t)image.width, .height = (uint32_t)image.height, .flags = flags};
  size_t pixels = (size_t)image.width * (size_t)image.height * 4;
  // Numbers must stay as they were painted, even where nothing shows.
  if (!(flags & SPFX_TEXTURE_LINEAR)) imp_bleed(image.pixels, head.width, head.height, a);
  uint8_t *payload = bas_alloc(a, sizeof(head) + pixels);
  memcpy(payload, &head, sizeof(head));
  memcpy(payload + sizeof(head), image.pixels, pixels);
  imp_image_free(a, &image);
  *out = (spfx_bytes){payload, sizeof(head) + pixels};
  return true;
}

// `filter = "nearest"` in the sidecar marks pixel art, which is then sampled without blur.
static uint32_t sidecar_flags(spfx_import *io) {
  const char *text = spfx_import_setting(io, "filter");
  if (!text) return 0;
  uint32_t flags = 0;
  bool known = false;
  toml_result_t parsed;
  toml_datum_t value;
  if (imp_value_parse(text, &parsed, &value)) {
    if (value.type == TOML_STRING) {
      known = !strcmp(value.u.s, "nearest") || !strcmp(value.u.s, "linear");
      if (!strcmp(value.u.s, "nearest")) flags = SPFX_TEXTURE_SHARP;
    }
    toml_free(parsed);
  }
  if (!known)
    spfx_import_report(io, &(spfx_diag){.severity = SPFX_WARNING,
                                        .code = "import.image-filter",
                                        .message = "\"filter\" must be \"nearest\" or \"linear\", so the "
                                                   "picture is smoothed.",
                                        .hint = "Use \"nearest\" for pixel art.",
                                        .path = spfx_import_path(io)});
  return flags;
}

static bool cook_image(spfx_import *io, void *user) {
  (void)user;
  size_t size = 0;
  const void *source = spfx_import_source(io, &size);
  uint32_t flags = sidecar_flags(io);
  spfx_bytes payload;
  if (!imp_texture_cook((spfx_bytes){source, size}, spfx_import_path(io), flags, (spfx_allocator){0},
                        imp_import_sink(io), &payload))
    return false;
  bool sent = spfx_import_emit(io, NULL, SPFX_BLOB_TEXTURE, SPFX_TEXTURE_LAYOUT, payload.ptr, payload.len);
  bas_free(bas_allocator_or_default((spfx_allocator){0}), (void *)(uintptr_t)payload.ptr, payload.len);
  return sent;
}

const spfx_importer imp_image_importer = {
    .name = "image", .version = 1, .extensions = "png,jpg,jpeg", .cook = cook_image};
