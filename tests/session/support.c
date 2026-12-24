#include "support.h"

#include <SDL3/SDL.h>
#include <spfx/cooked.h>
#include <stdlib.h>

#define COIN_CAVE "tests/data/projects/coin-cave/"

// ---- Files ----

void rig_write(const rig *r, const char *path, const char *text) {
  char full[1024];
  snprintf(full, sizeof(full), "%s/%s", r->root, path);
  char *slash = strrchr(full, '/');
  *slash = 0;
  CHECK(SDL_CreateDirectory(full));
  *slash = '/';
  CHECK(SDL_SaveFile(full, text, strlen(text)));
}

void rig_remove(const rig *r, const char *path) {
  char full[1024];
  snprintf(full, sizeof(full), "%s/%s", r->root, path);
  CHECK(SDL_RemovePath(full));
}

char *rig_read(const rig *r, const char *path) {
  char full[1024];
  snprintf(full, sizeof(full), "%s/%s", r->root, path);
  size_t size;
  void *data = SDL_LoadFile(full, &size);
  if (!data) return NULL;
  char *out = calloc(1, size + 1);
  memcpy(out, data, size);
  SDL_free(data);
  return out;
}

static void copy_file(const rig *r, const char *path) {
  char from[256], to[1024];
  snprintf(from, sizeof(from), COIN_CAVE "%s", path);
  snprintf(to, sizeof(to), "%s/%s", r->root, path);
  CHECK(SDL_CopyFile(from, to));
}

static SDL_EnumerationResult remove_all(void *user, const char *folder, const char *name) {
  (void)user;
  char full[2048];
  snprintf(full, sizeof(full), "%s%s", folder, name);
  if (!SDL_RemovePath(full)) {
    SDL_EnumerateDirectory(full, remove_all, NULL);
    SDL_RemovePath(full);
  }
  return SDL_ENUM_CONTINUE;
}

// ---- The project ----

static const char OBJECTS[] =
    "\n[entity." FOX "]\nname = \"Fox\"\nsprite.image = \"@" STONE " art/stone.png\"\n"
    "\n[entity." TREES "]\nname = \"Trees\"\ntransform.position = [5.0, 0.0, 0.0]\n"
    "transform.rotation = [0.0, 0.0, 90.0]\ntransform.scale = [2.0, 2.0, 1.0]\n"
    "\n[entity." OAK "] # The big one\nname = \"Oak\"\nparent = \"" TREES "\"\n"
    "transform.position = [1.0, 0.0, 0.0]\nsprite.image = \"@" STONE " art/stone.png\"\n"
    "\n[entity." ELM "]\nname = \"Elm\"\nparent = \"" TREES "\"\n"
    "sprite.image = \"@" STONE " art/stone.png\"\n"
    "\n[entity." SUN "]\nname = \"Sun\"\ntransform.position = [0.0, 6.0, 0.0]\nlight.kind = \"sun\"\n"
    "\n[entity." CAMERA "]\nname = \"Camera\"\ntransform.position = [0.0, -6.0, 10.0]\n"
    "camera.projection = \"orthographic\"\ncamera.height = 18.75\n";

static const char SCRIPT[] = "-- spfx:id " WALKER "\n"
                             "local fields = spfx.fields({\n"
                             "    -- How fast it walks.\n"
                             "    speed = spfx.range(2, 0, 20, \"m/s\"),\n"
                             "})\n"
                             "local Walker = { fields = fields }\n"
                             "function Walker.tick(self, dt)\n"
                             "    self.entity.x += self.speed * dt\n"
                             "end\n"
                             "return Walker\n";

static void *counting(void *user, void *ptr, size_t old_size, size_t new_size) {
  rig *r = user;
  (void)old_size; // Counted atomically, because a project's workers allocate too.
  if (!new_size) {
    if (ptr) __atomic_fetch_sub(&r->blocks, 1, __ATOMIC_RELAXED);
    free(ptr);
    return NULL;
  }
  if (!ptr) __atomic_fetch_add(&r->blocks, 1, __ATOMIC_RELAXED);
  return realloc(ptr, new_size);
}

void rig_open(rig *r) {
  r->ses = ses_open(
      &(ses_desc){.project = r->root, .user_dir = r->user, .allocator = {.fn = counting, .user = r}});
  if (!r->ses) {
    test_fail(__FILE__, __LINE__, "the project in %s could not be opened", r->root);
    abort(); // No test can go on without it.
  }
  ses_view_set_rect(r->ses, (spfx_rect){0, 0, 800, 600});
}

void rig_start_with(rig *r, const char *name, const char *objects) {
  *r = (rig){0};
  static int runs;
  const char *out = SDL_getenv("SPFX_TEST_OUTPUT");
  snprintf(r->base, sizeof(r->base), "%s/session-%s-%llu-%d", out ? out : ".", name,
           (unsigned long long)SDL_GetPerformanceCounter(), runs++);
  snprintf(r->root, sizeof(r->root), "%s/game", r->base);
  snprintf(r->user, sizeof(r->user), "%s/user", r->base);
  CHECK(SDL_CreateDirectory(r->user));
  rig_write(r, "project.toml",
            "spfx = \"project 1\"\nid = \"59s346q3d25v\"\nname = \"Forest\"\n"
            "start_scene = \"@" SCENE " scenes/one.scene.toml\"\nworld.pixels_per_unit = 32.0\n");
  char *text = NULL;
  CHECK(SDL_asprintf(&text, "spfx = \"scene 1\"\nid = \"" SCENE "\"\n%s", objects) > 0);
  rig_write(r, "scenes/one.scene.toml", text);
  SDL_free(text);
  rig_write(r, "scenes/two.scene.toml",
            "spfx = \"scene 1\"\nid = \"" SECOND "\"\n\n[entity." FOX "]\nname = \"Knight\"\n"
            "mesh.mesh = \"@" KNIGHT " models/knight.glb\"\n");
  rig_write(r, "scripts/walker.luau", SCRIPT);
  rig_write(r, "art/note.txt", "Drawn by hand.\n");
  rig_write(r, "models/note.txt", "Made of stone.\n");
  copy_file(r, "art/stone.png");
  copy_file(r, "art/stone.png.meta.toml");
  copy_file(r, "models/knight.glb");
  copy_file(r, "models/knight.glb.meta.toml");
  rig_open(r);
  rig_ready(r);
  // A known place to look from, instead of the one that shows everything.
  r->ses->view.pose = (ses_pose){.zoom = 1, .distance = 10, .pitch = -30};
}

void rig_start(rig *r, const char *name) {
  rig_start_with(r, name, OBJECTS);
}

void rig_close(rig *r) {
  if (r->app) { // As a program does it: the app first, because it reads from the project.
    spfx_app_destroy(r->app);
    r->app = NULL;
  }
  ses_close(r->ses);
  r->ses = NULL;
  CHECK_INT(r->blocks, 0);
}

void rig_end(rig *r) {
  rig_close(r);
  char folder[720];
  snprintf(folder, sizeof(folder), "%s/", r->base);
  SDL_EnumerateDirectory(folder, remove_all, NULL);
  SDL_RemovePath(r->base);
}

void rig_ready(rig *r) {
  Uint64 end = SDL_GetTicks() + 20000;
  do {
    ses_update(r->ses, 0);
    ses_view_set_rect(r->ses, r->ses->view.rect);
    if (r->ses->waiting) SDL_Delay(1);
  } while (r->ses->waiting && SDL_GetTicks() < end);
  CHECK(!r->ses->waiting);
}

static void on_frame(spfx_app *app, void *user, float dt) {
  (void)app;
  ses_update(((rig *)user)->ses, dt);
}

void rig_play(rig *r) {
  r->app = spfx_app_create(&(spfx_app_desc){.user = r,
                                            .frame = on_frame,
                                            .assets = ses_assets(r->ses),
                                            .scene = "",
                                            .diag = ses_diag(r->ses),
                                            .manual_views = true,
                                            .headless = true,
                                            .workers = -1});
  CHECK(r->app != NULL);
  CHECK(ses_attach(r->ses, r->app));
}

void rig_frames(rig *r, int count) {
  for (int i = 0; i < count; i++) {
    if (r->app) // The session is updated in the frame, after the ticks, as in the editor.
      spfx_app_update(r->app, 1.0 / 60);
    else
      ses_update(r->ses, 1.0f / 60);
  }
}

void rig_playing(rig *r) {
  Uint64 end = SDL_GetTicks() + 20000;
  while (ses_play_state(r->ses) == SES_STARTING && SDL_GetTicks() < end) {
    rig_frames(r, 1);
    if (ses_play_state(r->ses) == SES_STARTING) SDL_Delay(1);
  }
  CHECK_INT(ses_play_state(r->ses), SES_PLAYING);
}

// ---- Asking ----

spfx_id id_of(const char *text) {
  return spfx_id_parse(text);
}

ses_item item_of(const char *object) {
  return (ses_item){.id = id_of(object)};
}

static spfx_entity edited(const rig *r, const char *object) {
  return spfx_find_stable(r->ses->edit, spfx_id_derive(r->ses->scene, id_of(object)));
}

spfx_vec3 local_of(const rig *r, const char *object) {
  const spfx_transform *t = spfx_transform_get(r->ses->edit, edited(r, object));
  return t ? t->position : SPFX_VEC3(NAN, NAN, NAN);
}

spfx_vec3 world_of(const rig *r, const char *object) {
  spfx_entity e = edited(r, object);
  return e.id ? spfx_world_position(r->ses->edit, e) : SPFX_VEC3(NAN, NAN, NAN);
}

const char *name_of(rig *r, ses_item item) {
  ses_row row;
  return ses_row_of(r->ses, item, &row) ? row.name : "(none)";
}

const char *only_selected(rig *r) {
  ses_item items[2];
  size_t count = ses_selection(r->ses, items, 2);
  return count == 0 ? "(none)" : count == 1 ? name_of(r, items[0]) : "(several)";
}

void select_only(rig *r, const char *object) {
  ses_select_item(r->ses, item_of(object), SES_SELECT_ONLY);
}

void select_also(rig *r, const char *object) {
  ses_select_item(r->ses, item_of(object), SES_SELECT_ADD);
}

bool property_of(rig *r, const char *key, spfx_property *out) {
  static spfx_property list[256];
  size_t count = ses_properties(r->ses, list, 256);
  for (size_t i = 0; i < count && i < 256; i++)
    if (!strcmp(list[i].key, key)) {
      *out = list[i];
      return true;
    }
  return false;
}

size_t problems_with(rig *r, const char *words, ses_problem *first) {
  static ses_problem list[256];
  size_t count = ses_problems(r->ses, list, 256), found = 0;
  for (size_t i = 0; i < count && i < 256; i++) {
    if (!strstr(list[i].what, words)) continue;
    if (!found++ && first) *first = list[i];
  }
  return found;
}

void wait_for(rig *r, const char *words, size_t count) {
  Uint64 end = SDL_GetTicks() + 20000;
  while (problems_with(r, words, NULL) != count && SDL_GetTicks() < end) {
    ses_update(r->ses, 0.01f);
    SDL_Delay(5);
  }
  CHECK_INT(problems_with(r, words, NULL), count);
}

// ---- Undo, and a fresh look ----

char *scene_text(const rig *r) {
  char *text = spfx_store_write(r->ses->store, r->ses->scene, NULL);
  char *out = calloc(1, strlen(text ? text : "") + 1);
  if (text) memcpy(out, text, strlen(text));
  spfx_store_free(r->ses->store, text);
  return out;
}

void check_undo(rig *r, const char *before, const char *label, const char *file, int line) {
  const char *known = ses_undo_label(r->ses);
  if (!known || strcmp(known, label) != 0)
    test_fail(file, line, "the step is called \"%s\", expected \"%s\"", known ? known : "(null)", label);
  char *after = scene_text(r);
  if (!strcmp(before, after)) test_fail(file, line, "\"%s\" changed nothing", label);
  check_fresh(r, label, file, line);
  if (!ses_undo(r->ses)) test_fail(file, line, "\"%s\" can't be undone", label);
  char *undone = scene_text(r);
  if (strcmp(undone, before) != 0)
    test_fail(file, line, "undoing \"%s\" left\n%s\ninstead of\n%s", label, undone, before);
  check_fresh(r, "undo", file, line);
  if (!ses_redo(r->ses)) test_fail(file, line, "\"%s\" can't be redone", label);
  char *redone = scene_text(r);
  if (strcmp(redone, after) != 0)
    test_fail(file, line, "redoing \"%s\" left\n%s\ninstead of\n%s", label, redone, after);
  check_fresh(r, "redo", file, line);
  free(after);
  free(undone);
  free(redone);
}

void check_fresh(rig *r, const char *after, const char *file, int line) {
  ses_session *ses = r->ses;
  if (ses->view.camera.id) return; // The editor's own camera would be the difference.
  spfx_world *fresh = spfx_world_create(&(spfx_world_desc){.registry = ses->registry});
  if (!spfx_project_link(ses->project, ses->scene, fresh)) {
    test_fail(file, line, "after %s: a fresh world could not be filled", after);
    spfx_world_destroy(fresh);
    return;
  }
  spfx_allocator heap = {0};
  spfx_bytes a = spfx_cook(ses->edit, (spfx_entity){0}, ses->scene, heap);
  spfx_bytes b = spfx_cook(fresh, (spfx_entity){0}, ses->scene, heap);
  if (!a.ptr || !b.ptr || a.len != b.len || memcmp(a.ptr, b.ptr, a.len) != 0) {
    char *text = scene_text(r);
    test_fail(file, line, "after %s: the edited world cooks to %zu bytes, a fresh one to %zu\n%s", after,
              a.len, b.len, text);
    free(text);
  }
  spfx_cooked_free(heap, a);
  spfx_cooked_free(heap, b);
  spfx_project_unlink(ses->project, fresh);
  spfx_world_destroy(fresh);
}

// ---- The pointer ----

ses_pointer at_pixel(float x, float y) {
  return (ses_pointer){.position = {x, y}, .button = SPFX_BUTTON_LEFT, .clicks = 1};
}

void press(rig *r, float x, float y) {
  ses_pointer p = at_pixel(x, y);
  ses_view_press(r->ses, &p);
}

ses_grab move(rig *r, float x, float y) {
  ses_pointer p = at_pixel(x, y);
  return ses_view_move(r->ses, &p);
}

void release(rig *r, float x, float y) {
  ses_pointer p = at_pixel(x, y);
  ses_view_release(r->ses, &p);
}

void drag(rig *r, float x0, float y0, float x1, float y1) {
  press(r, x0, y0);
  for (int i = 1; i <= 7; i++) move(r, x0 + (x1 - x0) * (float)i / 7, y0 + (y1 - y0) * (float)i / 7);
  release(r, x1, y1);
}

void click(rig *r, float x, float y) {
  press(r, x, y);
  release(r, x, y);
}

// ---- Looking ----

void look_from(rig *r, spfx_vec3 eye, float pitch, float yaw) {
  spfx_vec3 ahead = spfx_quat_rotate(spfx_quat_from_euler(SPFX_VEC3(pitch, yaw, 0)), SPFX_VEC3(0, 0, -1));
  r->ses->view.pose = (ses_pose){.zoom = 1, .distance = 10, .pitch = pitch, .yaw = yaw};
  r->ses->view.pose.focus = spfx_vec3_add(eye, spfx_vec3_scale(ahead, 10));
}

size_t outline(rig *r, ses_outline_shape *out) {
  *out = (ses_outline_shape){0};
  return ses_view_shapes(r->ses, out, 1);
}
