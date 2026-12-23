// The sizes of images and models. They are read from the cooked data the app draws, so what is picked is what
// is seen, with or without a window.
#include "internal.h"

#include <spfx/asset_format.h>

#define DEFAULT_PIXELS_PER_UNIT 100.0f // What a project without the setting gets.
#define DEFAULT_WINDOW_SHAPE    (1280.0f / 720.0f)

// ---- The source handed to the app ----

static void changed_asset(ses_session *ses, spfx_id asset) {
  for (size_t i = 0; i < ses->sizes.count; i++)
    if (ses->sizes.items[i].id.value == asset.value) {
      ses->sizes.items[i].pending = true;
      ses->sizes.items[i].asked = 0;
    }
}

static spfx_load_state watched_get(void *user, spfx_id asset, const void **blob, size_t *size) {
  const spfx_asset_source *source = ((ses_session *)user)->source;
  return source->get(source->user, asset, blob, size);
}

static spfx_id watched_find(void *user, const char *path) {
  const spfx_asset_source *source = ((ses_session *)user)->source;
  return source->find(source->user, path);
}

static bool watched_changed(void *user, spfx_id *asset) {
  ses_session *ses = user;
  if (!ses->source->changed(ses->source->user, asset)) return false;
  changed_asset(ses, *asset);
  return true;
}

void ses_assets_init(ses_session *ses) {
  ses->source = spfx_project_source(ses->project);
  ses->watched = (spfx_asset_source){ses, watched_get, watched_find, watched_changed};
  ses->pixels_per_unit = DEFAULT_PIXELS_PER_UNIT;
  ses->window_shape = DEFAULT_WINDOW_SHAPE;
}

const spfx_asset_source *ses_assets(ses_session *ses) {
  return &ses->watched;
}

// ---- Reading cooked data ----

// The payload of a blob of a type, or NULL if it is anything else.
static const char *payload_of(const void *blob, size_t size, spfx_blob_type type, uint64_t layout,
                              size_t least) {
  spfx_blob_header h;
  if (!blob || size < sizeof(h)) return NULL;
  memcpy(&h, blob, sizeof(h));
  if (h.magic != SPFX_BLOB_MAGIC || h.version != SPFX_BLOB_VERSION || h.type != type || h.layout != layout)
    return NULL;
  uint64_t at = (sizeof(h) + (uint64_t)h.dep_count * sizeof(spfx_id) + 15) & ~(uint64_t)15;
  if (h.payload_size < least || at > size || size - at < h.payload_size) return NULL;
  return (const char *)blob + at;
}

static void read_size(ses_size *out, const void *blob, size_t size) {
  spfx_texture_payload image;
  spfx_mesh_payload mesh;
  const char *at = payload_of(blob, size, SPFX_BLOB_TEXTURE, SPFX_TEXTURE_LAYOUT, sizeof(image));
  if (at) {
    memcpy(&image, at, sizeof(image));
    if (!image.width || !image.height || image.width > SPFX_TEXTURE_MAX_SIDE ||
        image.height > SPFX_TEXTURE_MAX_SIDE)
      return;
    out->kind = SES_SIZE_IMAGE;
    out->width = image.width;
    out->height = image.height;
    return;
  }
  at = payload_of(blob, size, SPFX_BLOB_MESH, SPFX_MESH_LAYOUT, sizeof(mesh));
  if (!at) return;
  memcpy(&mesh, at, sizeof(mesh));
  for (int i = 0; i < 3; i++)
    if (!isfinite(mesh.min[i]) || !isfinite(mesh.max[i]) || mesh.min[i] > mesh.max[i]) return;
  out->kind = SES_SIZE_MESH;
  out->min = SPFX_VEC3(mesh.min[0], mesh.min[1], mesh.min[2]);
  out->max = SPFX_VEC3(mesh.max[0], mesh.max[1], mesh.max[2]);
}

const ses_size *ses_size_of(ses_session *ses, spfx_id asset) {
  static const ses_size none = {0};
  if (!asset.value) return &none;
  size_t low = 0, high = ses->sizes.count;
  while (low < high) {
    size_t mid = (low + high) / 2;
    if (ses->sizes.items[mid].id.value < asset.value)
      low = mid + 1;
    else
      high = mid;
  }
  if (low == ses->sizes.count || ses->sizes.items[low].id.value != asset.value) {
    SES_PUSH(ses->allocator, &ses->sizes, (ses_size){0});
    memmove(&ses->sizes.items[low + 1], &ses->sizes.items[low],
            (ses->sizes.count - 1 - low) * sizeof(ses->sizes.items[0]));
    ses->sizes.items[low] = (ses_size){.id = asset, .pending = true};
  }
  ses_size *entry = &ses->sizes.items[low];
  // Once per update is enough for what isn't there yet.
  if (!entry->pending || entry->asked == ses->updates) return entry;
  entry->asked = ses->updates;
  const void *blob = NULL;
  size_t size = 0;
  spfx_load_state state = ses->source->get(ses->source->user, asset, &blob, &size);
  if (state == SPFX_LOAD_PENDING) { // What was known goes on being used.
    ses->waiting = true;
    return entry;
  }
  *entry = (ses_size){.id = asset, .asked = ses->updates, .answered = state != SPFX_LOAD_UNKNOWN};
  if (state == SPFX_LOAD_READY) read_size(entry, blob, size);
  return entry;
}

void ses_assets_update(ses_session *ses) {
  spfx_id asset;
  // With an app, it is the app that asks for changes, and hears of each only once.
  while (!ses->app && watched_changed(ses, &asset)) {
  }
  ses->waiting = false;
  for (size_t i = 0; i < ses->sizes.count; i++)
    if (ses->sizes.items[i].pending) ses_size_of(ses, ses->sizes.items[i].id);

  float number;
  spfx_id settings = spfx_project_find(ses->project, "project.toml");
  bool set = settings.value &&
             spfx_doc_get_float(ses->store, (spfx_at){settings, {0}}, "world.pixels_per_unit", &number);
  ses->pixels_per_unit = set && number > 0 && isfinite(number) ? number : DEFAULT_PIXELS_PER_UNIT;
  float size[2];
  set = settings.value && spfx_doc_get_floats(ses->store, (spfx_at){settings, {0}}, "window.size", size, 2);
  ses->window_shape = set && size[0] >= 1 && size[1] >= 1 && isfinite(size[0] / size[1])
                          ? size[0] / size[1]
                          : DEFAULT_WINDOW_SHAPE;
}

spfx_texture ses_picture(ses_session *ses, spfx_id file) {
  spfx_asset_info info;
  if (!ses->app || !spfx_project_asset(ses->project, file, &info) || info.missing ||
      strcmp(info.type, "image"))
    return (spfx_texture){0};
  return spfx_image_texture(ses->app, (spfx_image_ref){file});
}
