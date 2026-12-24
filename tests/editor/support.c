#include "support.h"

#include "session/internal.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>

#define SAMPLE "examples/lantern"

// ---- Files ----

// SDL's own copying and saving wait until the disk has everything, which takes longer than the tests.
static bool put_file(const char *path, const void *data, size_t size) {
  FILE *file = data ? fopen(path, "wb") : NULL;
  if (!file) return false;
  bool good = fwrite(data, 1, size, file) == size;
  return !fclose(file) && good;
}

static bool copy_file(const char *from, const char *to) {
  size_t size = 0;
  void *data = SDL_LoadFile(from, &size);
  bool good = put_file(to, data, size);
  SDL_free(data);
  return good;
}

static SDL_EnumerationResult copy_entry(void *user, const char *folder, const char *name) {
  if (!strcmp(name, ".spfx") || !strcmp(name, "export")) return SDL_ENUM_CONTINUE; // Not part of the sample.
  const char *to = user;
  char source[1400], target[1400];
  snprintf(source, sizeof(source), "%s%s", folder, name);
  snprintf(target, sizeof(target), "%s/%s", to, name);
  SDL_PathInfo info;
  if (!SDL_GetPathInfo(source, &info)) return SDL_ENUM_FAILURE;
  if (info.type != SDL_PATHTYPE_DIRECTORY)
    return copy_file(source, target) ? SDL_ENUM_CONTINUE : SDL_ENUM_FAILURE;
  bool good = SDL_CreateDirectory(target) && SDL_EnumerateDirectory(source, copy_entry, target);
  return good ? SDL_ENUM_CONTINUE : SDL_ENUM_FAILURE;
}

static SDL_EnumerationResult remove_entry(void *user, const char *folder, const char *name);

static void remove_folder(const char *path) {
  char inside[1400];
  snprintf(inside, sizeof(inside), "%s/", path);
  SDL_EnumerateDirectory(inside, remove_entry, NULL);
  SDL_RemovePath(path);
}

static SDL_EnumerationResult remove_entry(void *user, const char *folder, const char *name) {
  (void)user;
  char path[1400];
  snprintf(path, sizeof(path), "%s%s", folder, name);
  if (!SDL_RemovePath(path)) remove_folder(path); // Only an empty folder goes by itself.
  return SDL_ENUM_CONTINUE;
}

static const char *output(void) {
  const char *out = SDL_getenv("SPFX_TEST_OUTPUT");
  return out ? out : "build/test-output";
}

// ---- The program ----

static void start(spfx_app *app, void *user) {
  desk *d = user;
  CHECK(ses_attach(d->ses, app));
  CHECK(look_start(d->look, app));
}

static void event(spfx_app *app, void *user, const spfx_event *e) {
  (void)app;
  look_event(((desk *)user)->look, e);
}

static void frame(spfx_app *app, void *user, float dt) {
  (void)app;
  look_frame(((desk *)user)->look, dt);
}

// Whether there is a graphics card makes no difference to these tests. The note that says so has its own.
static void diag(void *user, const spfx_diag *said) {
  spfx_diag_sink sink = ses_diag(((desk *)user)->ses);
  if (!said->code || strcmp(said->code, "gfx.software-driver") != 0) sink.fn(sink.user, said);
}

static void shut(desk *d) {
  spfx_app_destroy(d->app);
  look_destroy(d->look);
  ses_close(d->ses);
}

static bool open_there(desk *d, look_way way, look_shade shade) {
  d->ses = ses_open(&(ses_desc){.project = d->root, .user_dir = d->user});
  if (!d->ses) {
    test_fail(__FILE__, __LINE__, "the project in %s does not open", d->root);
    return false;
  }
  d->look = look_create(&(look_desc){.session = d->ses, .way = way, .shade = shade, .kept = &d->kept});
  d->app = spfx_app_create(&(spfx_app_desc){.title = "Editor",
                                            .width = d->width,
                                            .height = d->height,
                                            .assets = ses_assets(d->ses),
                                            .scene = "",
                                            .user = d,
                                            .start = start,
                                            .event = event,
                                            .frame = frame,
                                            .manual_views = true,
                                            .hidden = true,
                                            .scale = d->scale,
                                            .graphics = d->graphics,
                                            .diag = {diag, d}});
  if (!d->app) {
    test_fail(__FILE__, __LINE__, "the app does not start");
    shut(d);
    return false;
  }
  if (!d->early) desk_settle(d);
  return true;
}

static char cooked[sizeof(((desk *)0)->user)]; // What was made of pictures and models serves every test.

static void remove_cooked(void) {
  remove_folder(cooked);
}

static bool copy_and_open(desk *d, const char *name, look_way way, look_shade shade) {
  static int runs; // A test that is run twice at the same time gets two folders.
  snprintf(d->base, sizeof(d->base), "%s/editor/%s-%llu-%d", output(), name,
           (unsigned long long)SDL_GetPerformanceCounter(), runs++);
  snprintf(d->root, sizeof(d->root), "%s/lantern", d->base);
  if (!cooked[0]) {
    snprintf(cooked, sizeof(cooked), "%s-cooked", d->base);
    atexit(remove_cooked);
  }
  if (d->uncooked)
    snprintf(d->user, sizeof(d->user), "%s/user", d->base);
  else
    snprintf(d->user, sizeof(d->user), "%s", cooked);
  if (!SDL_CreateDirectory(d->root) || !SDL_CreateDirectory(d->user) ||
      !SDL_EnumerateDirectory(SAMPLE, copy_entry, d->root)) {
    test_fail(__FILE__, __LINE__, "the sample can't be copied to %s: %s", d->root, SDL_GetError());
    return false;
  }
  return open_there(d, way, shade);
}

bool desk_open(desk *d, const char *name, look_way way, look_shade shade, int scale) {
  return desk_open_on(d, name, way, shade, scale, SPFX_GRAPHICS_AUTO);
}

bool desk_open_on(desk *d, const char *name, look_way way, look_shade shade, int scale,
                  spfx_graphics graphics) {
  *d = (desk){.width = 1440, .height = 900, .scale = (float)scale, .graphics = graphics};
  return copy_and_open(d, name, way, shade);
}

bool desk_open_uncooked(desk *d, const char *name, look_way way) {
  *d = (desk){.width = 1440, .height = 900, .scale = 1, .uncooked = true};
  return copy_and_open(d, name, way, LOOK_DARK);
}

bool desk_open_early(desk *d, const char *name, look_way way) {
  *d = (desk){.width = 1440, .height = 900, .scale = 1, .early = true};
  return copy_and_open(d, name, way, LOOK_DARK);
}

bool desk_open_sized(desk *d, const char *name, look_way way, int width, int height) {
  return desk_open_scaled(d, name, way, width, height, 1);
}

bool desk_open_scaled(desk *d, const char *name, look_way way, int width, int height, float scale) {
  *d = (desk){.width = width, .height = height, .scale = scale};
  return copy_and_open(d, name, way, LOOK_LIGHT);
}

bool desk_open_beside(desk *d, ses_session **other) {
  look_way way = look_get_way(d->look);
  look_shade shade = d->look->shade;
  look_get_kept(d->look, &d->kept);
  shut(d);
  d->app = NULL;
  d->look = NULL;
  d->ses = NULL;
  d->pointer = (spfx_vec2){0};
  if (other) *other = ses_open(&(ses_desc){.project = d->root, .user_dir = d->user});
  return open_there(d, way, shade);
}

bool desk_open_again(desk *d) {
  return desk_open_beside(d, NULL);
}

static SDL_EnumerationResult forget_project(void *user, const char *folder, const char *name) {
  if (!strcmp(name, "cache") || !strcmp(name, "index")) return SDL_ENUM_CONTINUE; // The next test's as well.
  return remove_entry(user, folder, name);
}

void desk_close(desk *d) {
  shut(d);
  remove_folder(d->base); // Of 20 MB each. The pictures lie beside it and stay.
  // Otherwise the next test would hear of unsaved changes in a folder that is gone.
  char user[720];
  snprintf(user, sizeof(user), "%s/", d->user);
  SDL_EnumerateDirectory(user, forget_project, NULL);
}

// Computers without a graphics card take 30 ms to draw the window once, and a test needs hundreds of updates.
// So once the first pictures have been asked for, the window is drawn only once a second.
static void update(desk *d, double seconds) {
  d->app->unwatched = d->updates % (d->updates < 40 ? 10 : 60) != 0;
  d->updates++;
  spfx_app_update(d->app, seconds);
}

void desk_frames(desk *d, int count) {
  for (int i = 0; i < count; i++) update(d, 1.0 / 60);
}

// By the clock: how many updates it takes until the scripts are ready depends on the machine.
void desk_until(desk *d, ses_play state) {
  uint64_t end = SDL_GetTicks() + 20000;
  while (ses_play_state(d->ses) != state && SDL_GetTicks() < end) {
    desk_frames(d, 1);
    SDL_Delay(1);
  }
  CHECK_INT(ses_play_state(d->ses), state);
  desk_frames(d, 10);
}

void desk_settle(desk *d) {
  uint64_t begun = SDL_GetTicks();
  // The first pictures are asked for when they're first drawn, so being idle counts only after a while.
  for (int idle = 0; idle < 20 && SDL_GetTicks() - begun < 30000;) {
    desk_frames(d, 1);
    idle = ses_busy(d->ses) && ses_play_state(d->ses) == SES_EDITING ? 0 : idle + 1;
    SDL_Delay(2);
  }
}

// A hidden window has no handle that the system could resize, so the app is told its new size the way it is
// told at the start.
void desk_resize(desk *d, int width, int height) {
  CHECK_INT(d->scale, 1); // Points are pixels.
  spfx_window_info *info = &d->app->window.info;
  info->width = info->pixel_width = d->width = width;
  info->height = info->pixel_height = d->height = height;
  app_ui_resize(d->app);
  d->app->stale = true;
  desk_frames(d, 12);
}

// ---- Hands ----

static void send(desk *d, app_event e) {
  e.mods = d->mods;
  app_input_take(d->app, &e);
  desk_frames(d, 1);
}

void desk_move(desk *d, float x, float y) {
  float k = spfx_get_window(d->app).scale;
  spfx_vec2 before = d->pointer;
  d->pointer = (spfx_vec2){x * k, y * k};
  send(d, (app_event){.event = {.kind = SPFX_EVENT_POINTER_MOVE,
                                .position = d->pointer,
                                .delta = {d->pointer.x - before.x, d->pointer.y - before.y}}});
}

static void button(desk *d, spfx_button which, bool down) {
  send(d, (app_event){.event = {.kind = down ? SPFX_EVENT_BUTTON_DOWN : SPFX_EVENT_BUTTON_UP,
                                .button = which,
                                .position = d->pointer},
                      .clicks = 1});
}

void desk_down(desk *d) {
  button(d, SPFX_BUTTON_LEFT, true);
}

void desk_up(desk *d) {
  button(d, SPFX_BUTTON_LEFT, false);
}

void desk_right_click(desk *d, float x, float y) {
  desk_move(d, x, y);
  desk_right_click_here(d);
}

void desk_right_click_here(desk *d) {
  button(d, SPFX_BUTTON_RIGHT, true);
  button(d, SPFX_BUTTON_RIGHT, false);
  desk_frames(d, 3);
}

void desk_right_drag(desk *d, float x0, float y0, float x1, float y1) {
  desk_move(d, x0, y0);
  button(d, SPFX_BUTTON_RIGHT, true);
  for (int i = 1; i <= 4; i++) desk_move(d, x0 + (x1 - x0) * (float)i / 4, y0 + (y1 - y0) * (float)i / 4);
  button(d, SPFX_BUTTON_RIGHT, false);
  desk_frames(d, 3);
}

void desk_click(desk *d, float x, float y) {
  desk_move(d, x, y);
  desk_down(d);
  desk_up(d);
  desk_frames(d, 2);
}

void desk_click_again(desk *d, float x, float y, int clicks) {
  desk_move(d, x, y);
  for (int down = 1; down >= 0; down--)
    send(d, (app_event){.event = {.kind = down ? SPFX_EVENT_BUTTON_DOWN : SPFX_EVENT_BUTTON_UP,
                                  .button = SPFX_BUTTON_LEFT,
                                  .position = d->pointer},
                        .clicks = (uint8_t)clicks});
  desk_frames(d, 2);
}

void desk_double_click(desk *d, float x, float y) {
  desk_double_click_slowly(d, x, y, 0, 0);
}

void desk_double_click_slowly(desk *d, float x, float y, int between, int held) {
  desk_move(d, x, y);
  for (int i = 1; i <= 2; i++) {
    for (int down = 1; down >= 0; down--) {
      send(d, (app_event){.event = {.kind = down ? SPFX_EVENT_BUTTON_DOWN : SPFX_EVENT_BUTTON_UP,
                                    .button = SPFX_BUTTON_LEFT,
                                    .position = d->pointer},
                          .clicks = (uint8_t)i});
      if (i == 2 && down) desk_frames(d, held);
    }
    if (i == 1) desk_frames(d, between);
  }
  desk_frames(d, 2);
}

void desk_drag(desk *d, float x0, float y0, float x1, float y1) {
  desk_move(d, x0, y0);
  desk_down(d);
  for (int i = 1; i <= 8; i++) desk_move(d, x0 + (x1 - x0) * (float)i / 8, y0 + (y1 - y0) * (float)i / 8);
  desk_up(d);
  desk_frames(d, 2);
}

void desk_wheel(desk *d, float x, float y) {
  send(d, (app_event){.event = {.kind = SPFX_EVENT_WHEEL, .position = d->pointer, .delta = {x, y}}});
}

static spfx_key key_of(uint32_t key) {
  for (int k = 1; k < SPFX_KEY_COUNT; k++)
    if (app_ui_key((spfx_key)k) == key) return (spfx_key)k;
  return (spfx_key)0;
}

void desk_key(desk *d, uint8_t mods, uint32_t key) {
#ifdef __APPLE__
  if (mods & SPFX_UI_MOD_PRIMARY) mods |= SPFX_UI_MOD_SUPER;
#else
  if (mods & SPFX_UI_MOD_PRIMARY) mods |= SPFX_UI_MOD_CTRL;
#endif
  spfx_key k = key_of(key);
  if (!k) {
    test_fail(__FILE__, __LINE__, "there is no key %u", key);
    return;
  }
  d->mods = mods;
  send(d, (app_event){.event = {.kind = SPFX_EVENT_KEY_DOWN, .key = k}, .ui_key = key});
  send(d, (app_event){.event = {.kind = SPFX_EVENT_KEY_UP, .key = k}, .ui_key = key});
  d->mods = 0;
  desk_frames(d, 2);
}

void desk_hold(desk *d, spfx_key key, bool down) {
  send(d, (app_event){.event = {.kind = down ? SPFX_EVENT_KEY_DOWN : SPFX_EVENT_KEY_UP, .key = key},
                      .ui_key = app_ui_key(key)});
}

void desk_type(desk *d, const char *text) {
  send(d, (app_event){.event = {.kind = SPFX_EVENT_TEXT, .text = text}});
}

// ---- Eyes ----

static bool rect_of(desk *d, const char *path, spfx_rect *out) {
  spfx_ui_id id = spfx_ui_find(d->look->ui, d->look->screen, path);
  *out = spfx_ui_rect_of(d->look->ui, id);
  return id.id != 0 && out->w > 0 && out->h > 0;
}

bool desk_has(desk *d, const char *path) {
  spfx_rect r;
  return rect_of(d, path, &r);
}

bool desk_find(desk *d, const char *path, spfx_rect *out) {
  if (rect_of(d, path, out)) return true;
  test_fail(__FILE__, __LINE__, "\"%s\" is not on the screen", path);
  return false;
}

bool desk_press(desk *d, const char *path) {
  spfx_rect r;
  if (!desk_find(d, path, &r)) return false;
  desk_click(d, r.x + r.w / 2, r.y + r.h / 2);
  return true;
}

spfx_vec2 desk_place(desk *d, float x, float y) {
  spfx_vec2 p = {0};
  CHECK(ses_view_to_pixel(d->ses, (spfx_vec3){x, y, 0}, &p));
  float k = spfx_get_window(d->app).scale;
  return (spfx_vec2){p.x / k, p.y / k};
}

double desk_number(desk *d, const char *key) {
  size_t count = ses_properties(d->ses, NULL, 0);
  spfx_property *all = SDL_calloc(count + 1, sizeof(*all));
  count = SDL_min(ses_properties(d->ses, all, count), count);
  double out = (double)NAN;
  for (size_t i = 0; i < count; i++) {
    if (strcmp(all[i].key, key)) continue;
    const void *value = ses_property_get(d->ses, &all[i], NULL);
    if (value && all[i].info->kind == SPFX_KIND_F64)
      out = *(const double *)value;
    else if (value)
      out = (double)*(const float *)value;
  }
  SDL_free(all);
  if (isnan(out)) test_fail(__FILE__, __LINE__, "there is no number \"%s\"", key);
  return out;
}

typedef struct shot {
  const char *file;
  int colors;
  bool done;
} shot;

// How many different colours, with one bit for each there can be.
static int count_colors(const uint8_t *rgba, size_t count) {
  uint8_t *seen = SDL_calloc(1, 1 << 21);
  int colors = 0;
  for (size_t i = 0; seen && i < count; i++) {
    const uint8_t *p = rgba + i * 4;
    uint32_t color = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16;
    colors += !(seen[color >> 3] >> (color & 7) & 1);
    seen[color >> 3] |= (uint8_t)(1u << (color & 7));
  }
  SDL_free(seen);
  return colors;
}

static void take(void *user, const uint8_t *rgba, int width, int height) {
  shot *s = user;
  s->done = true;
  if (!rgba) return;
  // SDL writes from it only, though it asks for memory it could change.
  SDL_Surface *surface =
      SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_RGBA32, (void *)(uintptr_t)rgba, width * 4);
  size_t room = (size_t)width * (size_t)height * 4 + 1024; // The pixels and what stands before them.
  void *bytes = SDL_malloc(room);
  SDL_IOStream *memory = SDL_IOFromMem(bytes, room);
  CHECK(surface && memory && SDL_SaveBMP_IO(surface, memory, false));
  CHECK(put_file(s->file, bytes, (size_t)SDL_max(SDL_TellIO(memory), 0)));
  SDL_CloseIO(memory);
  SDL_free(bytes);
  SDL_DestroySurface(surface);
  s->colors = count_colors(rgba, (size_t)width * (size_t)height);
}

int desk_picture(desk *d, const char *name) {
  char file[1000];
  snprintf(file, sizeof(file), "%s/editor/%s.bmp", output(), name);
  shot s = {.file = file};
  spfx_app_capture(d->app, take, &s);
  for (int i = 0; i < 1000 && !s.done; i++) update(d, 0);
  CHECK(s.done);
  return s.colors;
}

typedef struct copy {
  uint8_t *rgba;
  int width, height;
  bool done;
} copy;

static void take_copy(void *user, const uint8_t *rgba, int width, int height) {
  copy *c = user;
  *c = (copy){.width = width, .height = height, .done = true};
  if (!rgba) return;
  c->rgba = SDL_malloc((size_t)width * (size_t)height * 4);
  memcpy(c->rgba, rgba, (size_t)width * (size_t)height * 4);
}

static copy look_at(desk *d) {
  copy c = {0};
  spfx_app_capture(d->app, take_copy, &c);
  for (int i = 0; i < 1000 && !c.done; i++) update(d, 0);
  CHECK(c.rgba != NULL);
  return c;
}

float desk_changed_by(desk *d, spfx_rect piece, void (*change)(desk *d)) {
  copy before = look_at(d);
  change(d);
  copy after = look_at(d);
  float k = spfx_get_window(d->app).scale;
  int seen = 0, changed = 0;
  if (before.rgba && after.rgba && before.width == after.width && before.height == after.height)
    for (int y = (int)(piece.y * k); y < (int)((piece.y + piece.h) * k); y++)
      for (int x = (int)(piece.x * k); x < (int)((piece.x + piece.w) * k); x++) {
        if (x < 0 || y < 0 || x >= before.width || y >= before.height) continue;
        const uint8_t *a = before.rgba + ((size_t)y * (size_t)before.width + (size_t)x) * 4;
        const uint8_t *b = after.rgba + ((size_t)y * (size_t)before.width + (size_t)x) * 4;
        seen++;
        changed += abs(a[0] - b[0]) + abs(a[1] - b[1]) + abs(a[2] - b[2]) > 24;
      }
  SDL_free(before.rgba);
  SDL_free(after.rgba);
  return seen ? (float)changed / (float)seen : 0;
}

ses_item desk_item(desk *d, const char *name) {
  for (size_t i = 1; i < d->look->node_count; i++)
    if (!strcmp(d->look->nodes[i].row.name, name)) return d->look->nodes[i].row.item;
  test_fail(__FILE__, __LINE__, "there is no \"%s\" in the outline", name);
  return (ses_item){0};
}

static spfx_entity subject; // What `hide` hides, in the world that is on the screen.

static void hide(desk *d) {
  spfx_set_active(ses_world(d->ses), subject, false);
  spfx_app_redraw(d->app);
  desk_frames(d, 2);
}

static void leave(desk *d) {
  desk_frames(d, 2);
}

void desk_check_drawn(desk *d, const char *when, const char *name, spfx_vec2 low, spfx_vec2 high) {
  subject = ses_entity(d->ses, desk_item(d, name));
  CHECK(subject.id != 0);
  spfx_vec2 a = desk_place(d, low.x, high.y), b = desk_place(d, high.x, low.y);
  spfx_rect piece = {a.x, a.y, b.x - a.x, b.y - a.y};
  float restless = desk_changed_by(d, piece, leave), gone = desk_changed_by(d, piece, hide);
  if (restless > 0.2f || gone < 0.5f)
    test_fail(__FILE__, __LINE__, "way %d, %s: %s fills %.2f of its place, and %.2f of it changes alone",
              look_get_way(d->look), when, name, (double)gone, (double)restless);
  spfx_set_active(ses_world(d->ses), subject, true);
  desk_frames(d, 2);
}

static void write_out(void *user, const char *bytes, size_t length) {
  fwrite(bytes, 1, length, user);
}

void desk_select(desk *d, const char *name) {
  ses_select_item(d->ses, desk_item(d, name), SES_SELECT_ONLY);
  spfx_ui_invalidate(d->look->ui, d->look->screen);
  desk_frames(d, 20);
}

typedef struct search {
  char *text;
  size_t length;
} search;

static void collect(void *user, const char *text, size_t length) {
  search *s = user;
  s->text = look_grow(s->text, s->length + length + 1, 1);
  memcpy(s->text + s->length, text, length);
  s->length += length;
  s->text[s->length] = 0;
}

bool desk_shows(desk *d, const char *text) {
  search s = {0};
  spfx_ui_dump(d->look->ui, d->look->screen, collect, &s);
  // As the dump writes it, with a backslash before a quotation mark and for a new line.
  char quoted[600];
  size_t length = 0;
  quoted[length++] = '"';
  for (const char *c = text; *c && length + 4 < sizeof(quoted); c++) {
    if (*c == '"' || *c == '\\' || *c == '\n') quoted[length++] = '\\';
    quoted[length++] = *c == '\n' ? 'n' : *c;
  }
  snprintf(quoted + length, sizeof(quoted) - length, "\"");
  bool found = false;
  for (char *line = s.text, *next; line && *line && !found; line = next) {
    next = line + strcspn(line, "\n");
    if (*next) *next++ = 0;
    // What is only for show, or only there to be measured, isn't said to anybody.
    found = strncmp(line + strspn(line, " "), "hidden", 6) != 0 && strstr(line, quoted);
  }
  free(s.text);
  return found;
}

void desk_dump(desk *d) {
  spfx_ui_dump(d->look->ui, d->look->screen, write_out, stderr);
}

// ---- What the stories have in common ----

const char *const desk_way_names[LOOK_WAYS] = {"canvas", "bench", "pages"};

const char *desk_jump(look_way way) {
  static const char *const paths[LOOK_WAYS] = {JUMP "/value/Jump height", JUMP "/now/Jump height",
                                               JUMP "/Jump height"};
  return paths[way];
}

void desk_do(desk *d, look_do what) {
  const look_key *keys = look_action_of(what)->keys;
  look_key key = key_of(keys[0].key) ? keys[0] : keys[1]; // Not every keyboard has a key for +.
  CHECK(key.key); // Else nothing would happen, and the test would test nothing.
  desk_key(d, key.mods, key.key);
  desk_frames(d, 4);
}

size_t desk_things(desk *d) {
  return d->look->node_count - 1;
}

static const look_node *node_named(desk *d, const char *name) {
  return look_node_of(d->look, look_node_id(desk_item(d, name)));
}

const char *desk_parent(desk *d, const char *name) {
  const look_node *n = node_named(d, name);
  return n && n->parent ? d->look->nodes[n->parent].row.name : "";
}

int desk_place_in_order(desk *d, const char *name) {
  const look_node *n = node_named(d, name);
  return n ? (int)(n - d->look->nodes) - (int)d->look->nodes[n->parent].first : -1;
}

ses_row desk_row(desk *d, const char *name) {
  const look_node *n = node_named(d, name);
  return n ? n->row : (ses_row){0};
}

void desk_check_says(desk *d, const char *text) {
  CHECK(desk_has(d, "scene/notice"));
  CHECK_STR(d->look->notice.text, text);
  desk_frames(d, 260); // It stays for four seconds.
  CHECK(!desk_has(d, "scene/notice"));
}

const char *desk_chosen(desk *d) {
  static char name[600];
  ses_item item;
  ses_row row;
  if (ses_selection(d->ses, &item, 1) != 1 || !ses_row_of(d->ses, item, &row)) return "";
  snprintf(name, sizeof(name), "%s", row.name);
  return name;
}

void desk_choose_fox(desk *d) {
  spfx_vec2 fox = desk_place(d, -6, 0.8f);
  desk_click(d, fox.x, fox.y);
  CHECK_STR(desk_chosen(d), "Fox");
  desk_frames(d, 20);
}

void desk_type_number(desk *d, const char *path, const char *text) {
  if (!desk_press(d, path)) return;
  desk_key(d, SPFX_UI_MOD_PRIMARY, 'a');
  desk_type(d, text);
  desk_key(d, 0, SPFX_UI_KEY_ENTER);
  desk_frames(d, 4);
}

void desk_play(desk *d) {
  desk_key(d, SPFX_UI_MOD_PRIMARY, 'r');
  desk_until(d, SES_PLAYING);
  desk_frames(d, 10);
}

void desk_stop(desk *d) {
  desk_key(d, SPFX_UI_MOD_PRIMARY, 'r');
  desk_frames(d, 10);
  CHECK_INT(ses_play_state(d->ses), SES_EDITING);
}

static void hold(desk *d, spfx_key key, int frames) {
  desk_hold(d, key, true);
  desk_frames(d, frames);
  desk_hold(d, key, false);
}

// Runs to the right and jumps, long enough to land again.
void desk_run_and_jump(desk *d) {
  desk_hold(d, SPFX_KEY_RIGHT, true);
  desk_frames(d, 12);
  hold(d, SPFX_KEY_SPACE, 40);
  desk_frames(d, 40);
  desk_hold(d, SPFX_KEY_RIGHT, false);
  desk_frames(d, 20);
}

void desk_check_picture(desk *d, const char *what) {
  char name[64];
  snprintf(name, sizeof(name), "%s-%s", desk_way_names[look_get_way(d->look)], what);
  CHECK(desk_picture(d, name) > 500);
}

void try_jump(desk *d, float height) {
  desk_key(d, SPFX_UI_MOD_PRIMARY, 'r');
  desk_until(d, SES_PLAYING);
  spfx_property p = {0};
  size_t count = ses_properties(d->ses, NULL, 0);
  spfx_property *all = look_grow(NULL, count, sizeof(*all));
  ses_properties(d->ses, all, count);
  for (size_t i = 0; i < count; i++)
    if (!strcmp(all[i].key, JUMP)) p = all[i];
  double value = (double)height;
  float small = height;
  ses_property_set(d->ses, &p, p.info->kind == SPFX_KIND_F64 ? (void *)&value : (void *)&small,
                   SES_EDIT_DONE);
  free(all);
  desk_key(d, SPFX_UI_MOD_PRIMARY, 'r');
  desk_until(d, SES_EDITING);
}
