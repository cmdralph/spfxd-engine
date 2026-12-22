// The importers inside a project: sidecar settings reach them, a part of a model can be asked for, and a
// file that stops cooking keeps its last good blob.
#include "support.h"

#include <SDL3/SDL.h>

typedef struct project {
  spfx_project *project;
  reports reports;
  char root[512];
  uint8_t blob[4096]; // The last one fetched.
  size_t size;
} project;

static void put_file(const project *p, const char *path, const void *data, size_t size) {
  char full[700];
  snprintf(full, sizeof(full), "%s/%s", p->root, path);
  CHECK(SDL_SaveFile(full, data, size));
}

static void put_asset(const project *p, const char *path, const char *id, const void *data, size_t size,
                      const char *settings) {
  put_file(p, path, data, size);
  char meta_path[256], meta[256];
  snprintf(meta_path, sizeof(meta_path), "%s.meta.toml", path);
  snprintf(meta, sizeof(meta), "spfx = \"asset 1\"\nid = \"%s\"\n%s", id, settings);
  put_file(p, meta_path, meta, strlen(meta));
}

static bool project_start(project *p, const char *name) {
  *p = (project){0};
  const char *out = SDL_getenv("SPFX_TEST_OUTPUT");
  snprintf(p->root, sizeof(p->root), "%s/importers-%s-%llu", out ? out : ".", name,
           (unsigned long long)SDL_GetPerformanceCounter());
  if (!spfx_project_create(p->root, "Imports", report_sink(&p->reports))) return false;
  char folder[600];
  snprintf(folder, sizeof(folder), "%s/art", p->root);
  return SDL_CreateDirectory(folder);
}

static bool project_open(project *p) {
  char user[600];
  snprintf(user, sizeof(user), "%s-user", p->root);
  p->project = spfx_project_open(&(spfx_project_desc){
      .root = p->root, .diag = report_sink(&p->reports), .user_dir = user, .workers = 0, .watch = true});
  if (!p->project) return false;
  return true;
}

// Fetches a blob the way a game does, cooking if needed.
static bool fetch(project *p, spfx_id asset) {
  const spfx_asset_source *source = spfx_project_source(p->project);
  const void *data = NULL;
  size_t size = 0;
  spfx_load_state state = SPFX_LOAD_PENDING;
  for (int i = 0; i < 1000 && state == SPFX_LOAD_PENDING; i++) {
    spfx_project_update(p->project);
    state = source->get(source->user, asset, &data, &size);
  }
  if (state != SPFX_LOAD_READY || size > sizeof(p->blob)) return false;
  memcpy(p->blob, data, size);
  p->size = size;
  return true;
}

static spfx_texture_payload texture_of(const project *p) {
  spfx_blob_header head;
  memcpy(&head, p->blob, sizeof(head));
  size_t start = (sizeof(head) + (size_t)head.dep_count * sizeof(spfx_id) + 15) / 16 * 16;
  spfx_texture_payload texture;
  memcpy(&texture, p->blob + start, sizeof(texture));
  return texture;
}

// Runs the project until it says one of two things about the asset, for at most five seconds.
static spfx_project_event_type wait_for_cook(project *p, spfx_id asset) {
  for (int i = 0; i < 500; i++) {
    spfx_project_update(p->project);
    spfx_project_event event;
    while (spfx_project_next_event(p->project, &event)) {
      if (event.asset.value != asset.value) continue;
      if (event.type == SPFX_PROJECT_COOKED || event.type == SPFX_PROJECT_COOK_FAILED) return event.type;
    }
    (void)fetch(p, asset); // A project may cook only what is asked for.
    SDL_Delay(10);
  }
  return SPFX_PROJECT_NONE;
}

TEST(a_sidecar_setting_reaches_the_importer) {
  project p;
  CHECK(project_start(&p, "filter"));
  static const uint8_t PIXELS[4] = {1, 2, 3, 255};
  bytes png = png_make(1, 1, PIXELS);
  put_asset(&p, "art/sharp.png", "7e6szaeavsnt", png.ptr, png.size, "filter = \"nearest\"\n");
  put_asset(&p, "art/smooth.png", "8j47e65gh2bh", png.ptr, png.size, "");
  put_asset(&p, "art/odd.png", "1fv4dk79q9g8", png.ptr, png.size, "filter = \"cubic\"\n");
  free(png.ptr);
  CHECK(project_open(&p));
  if (!p.project) return;
  CHECK(fetch(&p, spfx_id_parse("7e6szaeavsnt")));
  CHECK_INT(texture_of(&p).flags, SPFX_TEXTURE_SHARP);
  CHECK(fetch(&p, spfx_id_parse("8j47e65gh2bh")));
  CHECK_INT(texture_of(&p).flags, 0);
  CHECK(!reported(&p.reports, "import.image-filter"));
  CHECK(fetch(&p, spfx_id_parse("1fv4dk79q9g8")));
  CHECK_INT(texture_of(&p).flags, 0);
  CHECK(reported(&p.reports, "import.image-filter"));
  spfx_project_close(p.project);
}

TEST(a_failed_cook_keeps_the_previous_blob) {
  project p;
  CHECK(project_start(&p, "failed"));
  static const uint8_t PIXELS[8] = {1, 2, 3, 255, 4, 5, 6, 255};
  bytes png = png_make(2, 1, PIXELS);
  put_asset(&p, "art/a.png", "7e6szaeavsnt", png.ptr, png.size, "");
  CHECK(project_open(&p));
  if (!p.project) return;
  spfx_id asset = spfx_id_parse("7e6szaeavsnt");
  CHECK(fetch(&p, asset));
  CHECK_INT(texture_of(&p).width, 2);
  uint8_t before[sizeof(p.blob)];
  size_t size = p.size;
  memcpy(before, p.blob, size);
  spfx_project_event event;
  while (spfx_project_next_event(p.project, &event)) {
  }

  p.reports = (reports){0};
  put_file(&p, "art/a.png", png.ptr, 20); // Saved half way.
  CHECK_INT(wait_for_cook(&p, asset), SPFX_PROJECT_COOK_FAILED);
  CHECK(p.reports.errors >= 1);
  CHECK(strstr(p.reports.message, "a.png") != NULL);
  CHECK(fetch(&p, asset));
  CHECK_INT(p.size, size);
  CHECK(!memcmp(p.blob, before, size));
  free(png.ptr);
  spfx_project_close(p.project);
}
