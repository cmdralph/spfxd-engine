// What a property that points at a file can be set to, and what choosing one writes.
#include "session/support.h"

#include <SDL3/SDL.h>
#include <spfx/mesh.h>
#include <spfx/sprite.h>
#include <stdlib.h>

#define WELL     "7f9g1h3j5k6m"
#define ARCH     "6z8a0b2c4d5e"
#define WELL_GLB "4w8s6d9e4h2r"
#define ARCH_GLB "3a0h5c8d3g1q"
#define YARD     "7e6szaeavsnt"

#define WELL_NOW "mesh.mesh = \"@" WELL_GLB ":mesh/well models/well.glb\"\n"
#define ARCH_NOW "mesh.mesh = \"@" ARCH_GLB ":mesh/arch models/arch.glb\"\n"

// As they stand in the sample.
static const char SAMPLE[] =
    "\n[entity." ARCH "]\nname = \"Arch\"\ntransform.position = [12.0, 0.0, 0.0]\n" ARCH_NOW "\n[entity." WELL
    "]\nname = \"Well\"\ntransform.position = [-8.0, 0.0, -0.6]\n" WELL_NOW;

// Two triangles that are things of their own, each of another material.
static const char YARD_GLTF[] =
    "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0,1]}],"
    "\"nodes\":[{\"mesh\":0},{\"mesh\":1}],"
    "\"meshes\":[{\"name\":\"rope\",\"primitives\":[{\"attributes\":{\"POSITION\":0},\"material\":0}]},"
    "{\"name\":\"bucket\",\"primitives\":[{\"attributes\":{\"POSITION\":0},\"material\":1}]}],"
    "\"materials\":[{\"name\":\"wood\"},{\"name\":\"iron\"}],"
    "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\","
    "\"min\":[0,0,0],\"max\":[1,1,0]}],"
    "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
    "\"buffers\":[{\"byteLength\":36,\"uri\":\"data:application/octet-stream;base64,"
    "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\"}]}";

static void copy_sample(const rig *r, const char *path) {
  char from[256], to[1024];
  snprintf(from, sizeof(from), "examples/lantern/%s", path);
  snprintf(to, sizeof(to), "%s/%s", r->root, path);
  CHECK(SDL_CopyFile(from, to));
}

static void put_yard(const rig *r) {
  rig_write(r, "models/yard.gltf", YARD_GLTF);
  rig_write(r, "models/yard.gltf.meta.toml", "spfx = \"asset 1\"\nid = \"" YARD "\"\n");
}

// Closes the project, so that files can be put into it, and opens it again.
static void start_sample(rig *r, const char *name) {
  rig_start_with(r, name, SAMPLE);
  rig_close(r);
  copy_sample(r, "models/well.glb");
  copy_sample(r, "models/well.glb.meta.toml");
  copy_sample(r, "models/arch.glb");
  copy_sample(r, "models/arch.glb.meta.toml");
  rig_open(r);
  rig_ready(r);
}

static ses_choice choices[64];
static size_t choice_count;

// The names that are listed now, each before a bar, and with "!" if it is missing.
static const char *listed(rig *r, const spfx_property *p) {
  static char out[2048];
  size_t used = 0;
  choice_count = ses_choices(r->ses, p, choices, 64);
  CHECK(choice_count <= 64);
  out[0] = 0;
  for (size_t i = 0; i < choice_count && i < 64; i++)
    used += (size_t)snprintf(out + used, sizeof(out) - used, "%s%s|", choices[i].name,
                             choices[i].missing ? "!" : "");
  return out;
}

// The same once every file has been read.
static const char *all_listed(rig *r, const spfx_property *p) {
  Uint64 end = SDL_GetTicks() + 20000;
  const char *out = listed(r, p);
  while (ses_busy(r->ses) && SDL_GetTicks() < end) {
    SDL_Delay(1);
    rig_frames(r, 1);
    out = listed(r, p);
  }
  CHECK(!ses_busy(r->ses));
  return out;
}

// While playing the session is always busy, so this waits for the list itself.
static void wait_for_list(rig *r, const spfx_property *p, const char *wanted) {
  Uint64 end = SDL_GetTicks() + 20000;
  while (strcmp(listed(r, p), wanted) != 0 && SDL_GetTicks() < end) {
    SDL_Delay(1);
    rig_frames(r, 1);
  }
  CHECK_STR(listed(r, p), wanted);
}

static spfx_id named(const char *name) { // In the last list.
  for (size_t i = 0; i < choice_count && i < 64; i++)
    if (!strcmp(choices[i].name, name)) return choices[i].id;
  test_fail(__FILE__, __LINE__, "\"%s\" is not in the list", name);
  return (spfx_id){0};
}

static spfx_id value_of(rig *r, const spfx_property *p) {
  spfx_id id = {0};
  const void *value = ses_property_get(r->ses, p, NULL);
  if (value) memcpy(&id, value, sizeof(id));
  return id;
}

static void choose(rig *r, const spfx_property *p, const char *name) {
  spfx_id id = named(name);
  CHECK(ses_property_set(r->ses, p, &id, SES_EDIT_DONE));
}

static bool scene_has(const rig *r, const char *words) {
  char *text = scene_text(r);
  bool found = strstr(text, words) != NULL;
  if (!found) printf("%s", text);
  free(text);
  return found;
}

TEST(the_models_of_the_sample_are_among_the_choices_of_their_field) {
  rig r;
  start_sample(&r, "choice-sample");
  spfx_property p;
  select_only(&r, ARCH);
  CHECK(property_of(&r, "mesh.mesh", &p));
  // Nobody has needed the knight so far, so it is being read only now.
  CHECK_STR(listed(&r, &p), "arch.glb|well.glb|");
  CHECK(ses_busy(r.ses));
  CHECK_STR(all_listed(&r, &p), "arch.glb|knight.glb|well.glb|");
  CHECK(named("arch.glb").value == value_of(&r, &p).value);
  select_only(&r, WELL);
  CHECK_STR(all_listed(&r, &p), "arch.glb|knight.glb|well.glb|");
  CHECK(named("well.glb").value == value_of(&r, &p).value);

  char *before = scene_text(&r);
  choose(&r, &p, "arch.glb");
  char *after = scene_text(&r);
  char *first = strstr(after, ARCH_NOW);
  CHECK(first && strstr(first + 1, ARCH_NOW)); // The very text that the arch has.
  CHECK(!strstr(after, WELL_GLB));
  free(after);
  CHECK_UNDO(&r, before, "Change Shape");
  choose(&r, &p, "well.glb");
  CHECK_STR(before, (after = scene_text(&r)));
  free(after);
  free(before);

  // Only as many as there is room for.
  ses_choice two[2] = {{.name = "a"}, {.name = "untouched"}};
  CHECK_INT(ses_choices(r.ses, &p, two, 1), 3);
  CHECK_STR(two[0].name, "arch.glb");
  CHECK_STR(two[1].name, "untouched");
  rig_end(&r);
}

TEST(a_file_of_several_parts_lists_each_and_the_whole) {
  rig r;
  start_sample(&r, "choice-parts");
  rig_close(&r);
  put_yard(&r);
  rig_open(&r);
  rig_ready(&r);
  spfx_property p;
  select_only(&r, WELL);
  CHECK(property_of(&r, "mesh.mesh", &p));
  CHECK_STR(all_listed(&r, &p), "arch.glb|knight.glb|well.glb|yard.gltf|yard.gltf, bucket|yard.gltf, rope|");
  choose(&r, &p, "yard.gltf, bucket");
  CHECK(scene_has(&r, "mesh.mesh = \"@" YARD ":mesh/bucket models/yard.gltf\"\n"));
  choose(&r, &p, "yard.gltf");
  CHECK(scene_has(&r, "mesh.mesh = \"@" YARD " models/yard.gltf\"\n"));

  // The whole of a file with one part looks the same, so there is one of both in the list: the one in use.
  spfx_id whole = id_of(KNIGHT);
  CHECK(ses_property_set(r.ses, &p, &whole, SES_EDIT_DONE));
  CHECK(scene_has(&r, "mesh.mesh = \"@" KNIGHT " models/knight.glb\"\n"));
  CHECK_STR(all_listed(&r, &p), "arch.glb|knight.glb|well.glb|yard.gltf|yard.gltf, bucket|yard.gltf, rope|");
  CHECK(named("knight.glb").value == whole.value);
  rig_end(&r);
}

TEST(a_list_of_files_keeps_the_others_when_one_changes) {
  rig r;
  rig_start_with(&r, "choice-list",
                 "\n[entity." WELL "]\nname = \"Well\"\n" WELL_NOW "mesh.materials = [\"@" YARD
                 ":material/gone models/yard.gltf\"]\n");
  rig_close(&r);
  put_yard(&r);
  rig_open(&r);
  rig_ready(&r);
  spfx_property p;
  select_only(&r, WELL);
  CHECK(property_of(&r, "mesh.materials", &p));
  CHECK_STR(all_listed(&r, &p), "knight.glb, Steel|yard.gltf, gone!|yard.gltf, iron|yard.gltf, wood|");
  char *before = scene_text(&r);
  spfx_id slots[8];
  memcpy(slots, ses_property_get(r.ses, &p, NULL), sizeof(slots));
  slots[2] = named("yard.gltf, iron");
  CHECK(ses_property_set(r.ses, &p, slots, SES_EDIT_DONE));
  CHECK(scene_has(&r, "mesh.materials = [\n  \"@" YARD ":material/gone models/yard.gltf\",\n  \"\",\n"
                      "  \"@" YARD ":material/iron models/yard.gltf\",\n]\n"));
  CHECK_UNDO(&r, before, "Change Materials");
  // Emptied again, from the end on.
  slots[2] = (spfx_id){0};
  CHECK(ses_property_set(r.ses, &p, slots, SES_EDIT_DONE));
  char *emptied = scene_text(&r);
  CHECK_STR(emptied, before);
  free(emptied);
  slots[0] = (spfx_id){0};
  CHECK(ses_property_set(r.ses, &p, slots, SES_EDIT_DONE));
  CHECK(scene_has(&r, "mesh.materials = []\n"));
  CHECK_FRESH(&r, "emptying the list");
  free(before);
  rig_end(&r);
}

TEST(what_is_gone_stays_in_the_list_and_says_so) {
  rig r;
  rig_start_with(&r, "choice-gone",
                 "\n[entity." WELL "]\nname = \"Well\"\n" WELL_NOW              // No such file.
                 "\n[entity." ARCH "]\nname = \"Cape\"\nmesh.mesh = \"@" KNIGHT // No such part.
                 ":mesh/Cape models/knight.glb\"\n"
                 "\n[entity." OAK "]\nname = \"Oak\"\nmesh.mesh = \"@" ARCH_GLB "\"\n" // Nor a path.
                 "\n[entity." FOX "]\nname = \"Fox\"\nsprite.image = \"@" STONE " art/stone.png\"\n");
  spfx_property p, image;
  select_only(&r, WELL);
  CHECK(property_of(&r, "mesh.mesh", &p));
  CHECK_STR(all_listed(&r, &p), "knight.glb|well.glb!|");
  CHECK(named("well.glb").value == value_of(&r, &p).value);
  select_only(&r, OAK);
  CHECK_STR(all_listed(&r, &p), "@" ARCH_GLB "!|knight.glb|");
  select_only(&r, ARCH);
  CHECK_STR(all_listed(&r, &p), "knight.glb|knight.glb, Cape!|");
  CHECK(named("knight.glb, Cape").value == value_of(&r, &p).value);

  // Something else can be chosen, and nothing that nobody could follow.
  char *before = scene_text(&r);
  spfx_id nonsense = {0x1234};
  CHECK(!ses_property_set(r.ses, &p, &nonsense, SES_EDIT_DONE));
  char *same = scene_text(&r);
  CHECK_STR(same, before);
  CHECK(ses_undo_label(r.ses) == NULL);
  choose(&r, &p, "knight.glb");
  CHECK(scene_has(&r, "mesh.mesh = \"@" KNIGHT ":mesh/Body models/knight.glb\"\n"));
  CHECK_UNDO(&r, before, "Change Shape");
  free(same);
  free(before);

  // A file that goes while the project is open.
  rig_close(&r);
  rig_remove(&r, "art/stone.png");
  rig_open(&r);
  rig_ready(&r);
  select_only(&r, FOX);
  CHECK(property_of(&r, "sprite.image", &image));
  CHECK_STR(all_listed(&r, &image), "stone.png!|");
  rig_end(&r);
}

TEST(files_of_the_same_name_are_told_apart_by_their_folders) {
  rig r;
  rig_start(&r, "choice-names");
  rig_close(&r);
  static const char *const places[] = {"old", "art/old", "."};
  for (size_t i = 0; i < 3; i++) { // As another person's copy would be, with an ID of its own.
    char from[1024], to[1024], path[128];
    snprintf(path, sizeof(path), "%s/note.txt", places[i]);
    rig_write(&r, path, "A copy.\n");
    snprintf(from, sizeof(from), "%s/art/stone.png", r.root);
    snprintf(to, sizeof(to), "%s/%s/%s", r.root, places[i], i == 2 ? "keystone.png" : "stone.png");
    CHECK(SDL_CopyFile(from, to));
  }
  rig_open(&r);
  rig_ready(&r);
  spfx_property p;
  select_only(&r, FOX);
  CHECK(property_of(&r, "sprite.image", &p));
  CHECK_STR(all_listed(&r, &p), "art/old/stone.png|art/stone.png|keystone.png|old/stone.png|");
  CHECK(named("art/stone.png").value == id_of(STONE).value);
  choose(&r, &p, "old/stone.png");
  CHECK(scene_has(&r, " old/stone.png\"\n"));
  spfx_asset_info info;
  CHECK(ses_file(r.ses, value_of(&r, &p), &info));
  CHECK_STR(info.path, "old/stone.png");
  rig_end(&r);
}

TEST(every_kind_of_file_has_its_choices) {
  rig r;
  rig_start(&r, "choice-kinds");
  rig_close(&r);
  rig_write(&r, "sheets/rules.sheet.toml", "spfx = \"sheet 1\"\nid = \"01hygcpwpq5e\"\n");
  rig_write(&r, "materials/moss.material.toml", "spfx = \"material 1\"\nid = \"1fv4dk79q9g8\"\n");
  rig_write(&r, "sounds/pop.wav", "Not really a sound.\n");
  rig_write(&r, "fonts/round.ttf", "Not really a font.\n");
  rig_open(&r);
  rig_ready(&r);
  spfx_property p;
  select_only(&r, FOX);
  CHECK(property_of(&r, "sprite.layer", &p));
  CHECK_STR(listed(&r, &p), ""); // It points at nothing.
  CHECK_INT(ses_choices(r.ses, NULL, NULL, 0), 0);
  CHECK(property_of(&r, "sprite.image", &p));
  ses_select_none(r.ses);
  static const char *const wanted[][2] = {{"image", "stone.png|"},
                                          {"mesh", "knight.glb|"},
                                          {"material", "moss.material.toml|knight.glb, Steel|"},
                                          {"script", "rules.sheet.toml|walker.luau|"},
                                          {"scene", "one.scene.toml|two.scene.toml|"},
                                          {"audio", "pop.wav|"},
                                          {"font", "round.ttf|"},
                                          {"unheard-of", ""}};
  spfx_field_info info = *p.info;
  p.info = &info;
  for (size_t i = 0; i < sizeof(wanted) / sizeof(wanted[0]); i++) {
    info.asset = wanted[i][0];
    CHECK_STR(all_listed(&r, &p), wanted[i][1]);
  }
  rig_end(&r);
}

// A model is no picture, so what is listed of one says which of its parts, and stands after the files.
TEST(pictures_inside_models_are_named_and_come_after_the_files) {
  rig r;
  rig_start_with(
      &r, "choice-pictures",
      "\n[entity." FOX "]\nname = \"Fox\"\nsprite.image = \"@" WELL_GLB ":image/stone models/well.glb\"\n"
      "\n[entity." OAK "]\nname = \"Oak\"\nsprite.image = \"@" YARD ":image/moss models/broken.glb\"\n");
  rig_close(&r);
  copy_sample(&r, "models/well.glb");
  copy_sample(&r, "models/well.glb.meta.toml");
  copy_sample(&r, "models/arch.glb");
  copy_sample(&r, "models/arch.glb.meta.toml");
  rig_write(&r, "models/broken.glb", "Not really a model.\n");
  rig_write(&r, "models/broken.glb.meta.toml", "spfx = \"asset 1\"\nid = \"" YARD "\"\n");
  rig_open(&r);
  rig_ready(&r);
  spfx_property p;
  select_only(&r, FOX);
  CHECK(property_of(&r, "sprite.image", &p));
  CHECK_STR(all_listed(&r, &p), "stone.png|arch.glb, stone|well.glb, stone|");
  CHECK(named("well.glb, stone").value == value_of(&r, &p).value);
  // Of a model that can't be read only the scene says which part was meant.
  select_only(&r, OAK);
  CHECK_STR(all_listed(&r, &p), "stone.png|arch.glb, stone|broken.glb, moss|well.glb, stone|");
  rig_end(&r);
}

TEST(a_list_is_made_again_only_when_something_in_it_changes) {
  rig r;
  start_sample(&r, "choice-kept");
  spfx_property mesh, image;
  select_only(&r, WELL);
  CHECK(property_of(&r, "mesh.mesh", &mesh));
  CHECK_STR(all_listed(&r, &mesh), "arch.glb|knight.glb|well.glb|");
  size_t made = r.ses->choices.made;
  rig_frames(&r, 2);
  CHECK_STR(listed(&r, &mesh), "arch.glb|knight.glb|well.glb|");
  CHECK_INT(r.ses->choices.made, made);
  // Names last until the next frame, whatever else is asked for until then.
  ses_choice first[3];
  CHECK_INT(ses_choices(r.ses, &mesh, first, 3), 3);
  spfx_field_info info = *mesh.info;
  image = mesh;
  image.info = &info;
  static const char *const kinds[] = {"image", "material", "script", "scene", "audio"};
  for (size_t i = 0; i < 5; i++) {
    info.asset = kinds[i];
    listed(&r, &image);
  }
  CHECK_STR(first[0].name, "arch.glb");
  CHECK_STR(first[2].name, "well.glb");
  rig_end(&r);
}

// Updates until the list says this. True if it was made for it just once.
static bool becomes(rig *r, const spfx_property *p, const char *wanted) {
  size_t made = r->ses->choices.made;
  Uint64 end = SDL_GetTicks() + 20000;
  while (strcmp(listed(r, p), wanted) != 0 && SDL_GetTicks() < end) {
    ses_update(r->ses, 0.01f);
    SDL_Delay(5);
  }
  CHECK_STR(listed(r, p), wanted);
  return r->ses->choices.made == made + 1;
}

static void move_file(const rig *r, const char *from, const char *to) {
  char a[1024], b[1024];
  snprintf(a, sizeof(a), "%s/%s", r->root, from);
  snprintf(b, sizeof(b), "%s/%s", r->root, to);
  CHECK(SDL_RenamePath(a, b));
}

TEST(a_kept_list_follows_the_files_of_an_open_project) {
  rig r;
  rig_start_with(&r, "choice-follows",
                 "\n[entity." FOX "]\nname = \"Fox\"\nsprite.image = \"@" STONE " art/stone.png\"\n");
  rig_ready(&r);
  spfx_property p;
  select_only(&r, FOX);
  CHECK(property_of(&r, "sprite.image", &p));
  CHECK_STR(all_listed(&r, &p), "stone.png|");
  // The same file under another name: the same ID, and as many as before. Its ID moves with it.
  move_file(&r, "art/stone.png.meta.toml", "art/moss.png.meta.toml");
  move_file(&r, "art/stone.png", "art/moss.png");
  becomes(&r, &p, "moss.png|");
  CHECK_INT(value_of(&r, &p).value, id_of(STONE).value);
  // A new one.
  char from[1024], to[1024];
  snprintf(from, sizeof(from), "%s/art/moss.png", r.root);
  snprintf(to, sizeof(to), "%s/art/fern.png", r.root);
  CHECK(SDL_CopyFile(from, to));
  CHECK(becomes(&r, &p, "fern.png|moss.png|"));
  // The one in use goes. It stays in the list, as something that is missing.
  rig_remove(&r, "art/moss.png");
  rig_remove(&r, "art/moss.png.meta.toml");
  CHECK(becomes(&r, &p, "fern.png|moss.png!|"));
  rig_end(&r);
}

TEST(any_number_of_lists_is_kept_while_they_are_shown) {
  rig r;
  start_sample(&r, "choice-many");
  spfx_property mesh;
  select_only(&r, WELL);
  CHECK(property_of(&r, "mesh.mesh", &mesh));
  static const char *const kinds[] = {"mesh", "image", "material", "script", "scene", "audio"};
  spfx_field_info info[6];
  spfx_property all[6];
  for (int i = 0; i < 6; i++) {
    info[i] = *mesh.info;
    info[i].asset = kinds[i];
    all[i] = mesh;
    all[i].info = &info[i];
    all_listed(&r, &all[i]);
  }
  for (int i = 0; i < 6; i++) listed(&r, &all[i]);
  size_t made = r.ses->choices.made, kept = r.ses->choices.lists.count;
  for (int frame = 0; frame < 5; frame++) {
    rig_frames(&r, 1);
    for (int i = 0; i < 6; i++) listed(&r, &all[i]);
  }
  CHECK_INT(r.ses->choices.made, made);
  // Those that nobody shows any more make room for others.
  rig_frames(&r, 3);
  info[0].asset = "font";
  CHECK_INT(ses_choices(r.ses, &all[0], NULL, 0), 1); // The value itself. Counting makes no list.
  CHECK_INT(r.ses->choices.made, made);
  listed(&r, &all[0]);
  CHECK(r.ses->choices.made >= made);
  CHECK_INT(r.ses->choices.lists.count, kept);
  rig_end(&r);
}

TEST(a_model_chosen_while_playing_can_be_kept) {
  rig r;
  start_sample(&r, "choice-play");
  rig_play(&r);
  CHECK(ses_play_start(r.ses));
  rig_playing(&r);
  char *before = scene_text(&r);
  spfx_property p;
  select_only(&r, WELL);
  CHECK(property_of(&r, "mesh.mesh", &p));
  wait_for_list(&r, &p, "arch.glb|knight.glb|well.glb|");
  choose(&r, &p, "arch.glb");
  char *still = scene_text(&r);
  CHECK_STR(still, before);
  CHECK_STR(listed(&r, &p), "arch.glb|knight.glb|well.glb|");
  CHECK(named("arch.glb").value == value_of(&r, &p).value);
  CHECK(ses_tune_keep(r.ses, SPFX_TUNED_ALL));
  ses_play_stop(r.ses);
  rig_frames(&r, 2);
  char *kept = scene_text(&r);
  CHECK(!strstr(kept, WELL_GLB) && strstr(kept, ARCH_NOW));
  free(kept);
  CHECK_UNDO(&r, before, "Keep Shape");
  CHECK(ses_save(r.ses));
  free(still);
  free(before);
  spfx_id arch = value_of(&r, &p);
  rig_close(&r);
  rig_open(&r);
  rig_ready(&r);
  select_only(&r, WELL);
  CHECK(property_of(&r, "mesh.mesh", &p));
  CHECK(arch.value && value_of(&r, &p).value == arch.value);
  rig_end(&r);
}

// ---- An editor that draws only when something is new ----

typedef struct viewer {
  rig *r;
  char shown[256]; // What its last picture lists.
} viewer;

static void show_choices(spfx_app *app, void *state, float dt) {
  (void)app;
  viewer *v = *(viewer **)state;
  if (!v->r) return;
  ses_update(v->r->ses, dt);
  spfx_property p;
  CHECK(property_of(v->r, "mesh.mesh", &p));
  snprintf(v->shown, sizeof(v->shown), "%s", listed(v->r, &p));
}

TEST(a_list_on_the_screen_fills_up_without_input) {
  rig r;
  start_sample(&r, "choice-wake");
  select_only(&r, WELL);
  viewer v = {.r = &r}, *state = &v;
  r.app = spfx_app_create(&(spfx_app_desc){.assets = ses_assets(r.ses),
                                           .scene = "",
                                           .diag = ses_diag(r.ses),
                                           .user = &state,
                                           .frame = show_choices,
                                           .manual_views = true,
                                           .on_demand = true,
                                           .headless = true,
                                           .workers = -1});
  CHECK(r.app != NULL && ses_attach(r.ses, r.app));
  Uint64 end = SDL_GetTicks() + 20000;
  while (strcmp(v.shown, "arch.glb|knight.glb|well.glb|") != 0 && SDL_GetTicks() < end) {
    spfx_app_update(r.app, 1.0 / 60);
    SDL_Delay(1);
  }
  CHECK_STR(v.shown, "arch.glb|knight.glb|well.glb|");
  for (int i = 0; i < 5; i++) spfx_app_update(r.app, 1.0 / 60);
  CHECK(!ses_busy(r.ses));
  v.r = NULL;
  rig_end(&r);
}
