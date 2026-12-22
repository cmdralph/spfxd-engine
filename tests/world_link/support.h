// A project on disk with one scene, and a stand-in for the script module that declares a script's fields.
#ifndef TEST_WORLD_LINK_SUPPORT_H
#define TEST_WORLD_LINK_SUPPORT_H

#include "import/import.h"
#include "test.h"

#include <spfx/cooked.h>
#include <spfx/script_component.h>
#include <spfx/world.h>

#define SCENE_ID  "2f5kznwj47ta"
#define SCRIPT_ID "5th82f7ag3bc" // scripts/player.luau
#define OTHER_ID  "01hygcpwpq5e" // scripts/coin.luau
#define IMAGE_ID  "7e6szaeavsnt"

typedef struct reports {
  int count, errors;
  int line; // Of the last one.
  char codes[2048];
  char message[512];
  char all[4096]; // Every message.
  char hint[256]; // Of the last one, or empty.
} reports;
bool reported(const reports *r, const char *code);
void reports_clear(reports *r);

// The fake script module. `extra` adds a second declared field, as if the script had been edited.
typedef struct scripts {
  bool broken; // Declares nothing, as for a script with a syntax error.
  bool extra;
  int declared;
} scripts;

// What the fixture's project calls to declare a script; user is a scripts.
spfx_type fixture_declare(void *user, spfx_id script, spfx_registry *registry);

typedef struct fixture {
  spfx_project *project;
  spfx_store *store;
  spfx_id scene;
  char root[512];
  reports reports;
  scripts scripts;
} fixture;

// A new project whose scene holds this text below its head. False if it could not be set up.
bool fixture_start(fixture *f, const char *name, const char *objects);
void fixture_stop(fixture *f);
// Opens the project again after fixture_stop, with the cache and all else that was kept from before.
bool fixture_reopen(fixture *f);
void fixture_write(const fixture *f, const char *path, const void *data, size_t size);
// An asset's blob as a game gets it, cooking as needed: its payload, valid until the next call on the
// project's source, and what it needs. False if it cannot be cooked.
typedef struct blob {
  spfx_bytes payload;
  spfx_id needs[32];
  uint32_t need_count;
} blob;
bool fixture_cook(fixture *f, spfx_id asset, blob *out);
bool blob_needs(const blob *b, spfx_id asset);
// The whole text of a scene with these objects.
void scene_text(char *out, size_t size, const char *objects);

typedef struct view {
  spfx_world *world;
  reports reports;
} view;
// A new world linked to the scene. NULL world if linking was refused.
view *view_new(fixture *f);
void view_free(fixture *f, view *v);
// The linked world equals one filled from the document now, byte for byte once cooked.
void check_fresh(fixture *f, const view *v, const char *after, const char *file, int line);
#define CHECK_FRESH(f, v, after) check_fresh((f), (v), (after), __FILE__, __LINE__)

#endif
