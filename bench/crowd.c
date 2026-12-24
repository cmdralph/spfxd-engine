// What the editor asks about the chosen things in every update, with 5,000 of them. The plan promises no
// number, but at 60 pictures a second there are 16 ms for everything, so this may take half of them.
//
// A project with 5,000 pictures is written and opened in a session without a window. Run from anywhere:
// ./dev bench crowd
#include "bench.h"

#include "session.h"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_stdinc.h>
#include <string.h>

#define CROWD  5000
#define ROUNDS 40
#define FIELDS 128
#define GOAL   8
#define LIMIT  16

static bool save(const char *root, const char *path, const char *text, size_t size) {
  char full[1200];
  snprintf(full, sizeof(full), "%s/%s", root, path);
  return SDL_SaveFile(full, text, size);
}

static bool write_project(const char *root) {
  static const char project[] = "spfx = \"project 1\"\nid = \"59s346q3d25v\"\nname = \"Crowd\"\n"
                                "start_scene = \"@2f5kznwj47ta crowd.scene.toml\"\n";
  size_t room = 128 + CROWD * 160;
  char *text = malloc(room);
  if (!text) return false;
  size_t at = (size_t)snprintf(text, room, "spfx = \"scene 1\"\nid = \"2f5kznwj47ta\"\n");
  for (int i = 1; i <= CROWD; i++)
    at += (size_t)snprintf(text + at, room - at,
                           "\n[entity.1000000%05d]\nname = \"Stone %d\"\ntransform.position = [%d, %d, 0]\n"
                           "sprite.layer = 1\n",
                           i, i, i % 100, i / 100);
  bool good = SDL_CreateDirectory(root) && save(root, "project.toml", project, sizeof(project) - 1) &&
              save(root, "crowd.scene.toml", text, at);
  free(text);
  return good;
}

// As the card, the page and the table do for each field they show.
static size_t read_fields(ses_session *ses) {
  spfx_property fields[FIELDS];
  size_t count = ses_properties(ses, fields, FIELDS), set = 0;
  for (size_t i = 0; i < count && i < FIELDS; i++) {
    bool mixed;
    ses_property_get(ses, &fields[i], &mixed);
    set += ses_property_is_set(ses, &fields[i]);
    ses_property_tuned(ses, &fields[i], NULL, 0);
  }
  return set;
}

int main(void) {
  char *here = SDL_GetCurrentDirectory();
  char root[1100], user[1100];
  snprintf(root, sizeof(root), "%sbuild/bench-crowd/game", here ? here : "");
  snprintf(user, sizeof(user), "%sbuild/bench-crowd/user", here ? here : "");
  SDL_free(here);
  ses_session *ses = write_project(root) && SDL_CreateDirectory(user)
                         ? ses_open(&(ses_desc){.project = root, .user_dir = user, .forget_unsaved = true})
                         : NULL;
  if (!ses) {
    fprintf(stderr, "The project in %s could not be made.\n", root);
    return 1;
  }
  bench_machine();
  ses_view_set_rect(ses, (spfx_rect){0, 0, 1440, 900});
  for (double start = bench_ms(); ses_busy(ses) && bench_ms() - start < 30000;) ses_update(ses, 1.0f / 60);
  ses_row *rows = malloc(CROWD * sizeof(*rows));
  size_t count = rows ? ses_children(ses, (ses_item){0}, rows, CROWD) : 0;
  for (size_t i = 0; i < count && i < CROWD; i++) ses_select_item(ses, rows[i].item, SES_SELECT_TOGGLE);
  free(rows);
  if (ses_selection(ses, NULL, 0) != CROWD) {
    fprintf(stderr, "Only %zu things could be chosen.\n", ses_selection(ses, NULL, 0));
    return 1;
  }

  static bench_series fields, shapes, places, moved, all;
  ses_outline_shape *out = malloc((CROWD + 1) * sizeof(*out));
  size_t set = 0, seen = 0;
  for (int i = 0; out && i < ROUNDS; i++) {
    ses_update(ses, 1.0f / 60);
    double start = bench_ms();
    set = read_fields(ses);
    double middle = bench_ms();
    seen = ses_view_shapes(ses, out, CROWD + 1);
    double after = bench_ms();
    ses_pose pose = ses_view_pose(ses);
    ses_measure where;
    seen +=
        ses_view_measure(ses, NULL, &pose, (spfx_rect){0, 0, 1440, 900}, (spfx_rect){0, 0, 900, 900}, &where);
    double measured = bench_ms();
    seen += ses_place_of(ses, NULL).parts;
    double end = bench_ms();
    bench_add(&fields, middle - start);
    bench_add(&shapes, after - middle);
    bench_add(&places, measured - after);
    bench_add(&moved, end - measured);
    bench_add(&all, end - start);
  }
  free(out);
  if (!set || !seen) {
    fprintf(stderr, "Nothing was read or seen.\n");
    return 1;
  }
  bool within = bench_report("5,000 chosen things: what the screen asks", &all, "ms", GOAL, LIMIT);
  bench_info("  their fields", &fields, "ms");
  bench_info("  their outlines", &shapes, "ms");
  bench_info("  where they are", &places, "ms");
  bench_info("  whether they were moved", &moved, "ms");
  ses_close(ses);
  return within ? 0 : 1;
}
