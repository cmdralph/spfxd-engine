// The sample as a project: it opens, checks, cooks, and its scripts and event sheets type check.
#include "support.h"

#include <SDL3/SDL_filesystem.h>

TEST(the_project_opens_checks_and_cooks) {
  static slice s;
  if (!slice_copy(&s, "project") || !slice_open(&s, false)) return;
  CHECK_INT(spfx_project_check(s.project), 0);

  char pack[1100];
  snprintf(pack, sizeof(pack), "%s/lantern.pack", s.folder);
  CHECK(spfx_project_pack(s.project, &(spfx_cook_target){0}, pack));
  SDL_PathInfo info;
  CHECK(SDL_GetPathInfo(pack, &info));
  CHECK(slice_find(&s, "import.scene-unknown-field") != NULL);
  slice_expect_only_the_sign(&s);
  slice_close(&s);
}

TEST(every_script_and_sheet_type_checks) {
  static slice s;
  if (!slice_copy(&s, "scripts") || !slice_open(&s, false)) return;
  spfx_script_env *env = spfx_project_script_env(s.project);
  CHECK(env != NULL);
  static const char *const scripts[] = {
      "scripts/fox.luau",      "scripts/solid.luau",     "scripts/camera.luau",   "scripts/lantern.luau",
      "scripts/parallax.luau", "sheets/coin.sheet.toml", "sheets/gate.sheet.toml"};
  for (size_t i = 0; env && i < sizeof(scripts) / sizeof(scripts[0]); i++) {
    spfx_id id = spfx_project_find(s.project, scripts[i]);
    CHECK(id.value != 0);
    CHECK_INT(spfx_script_check(env, id), 0);
  }
  if (slice_count(&s, SPFX_WARNING)) slice_print(&s);
  CHECK_INT(slice_count(&s, SPFX_WARNING), 0);
  slice_close(&s);
}

TEST(a_mistake_in_a_sheet_is_reported_with_its_file) {
  static slice s;
  if (!slice_copy(&s, "broken-sheet") ||
      !slice_edit(&s, "sheets/gate.sheet.toml", "fox.coins >= coins_needed", "fox.coins >= coins_neded") ||
      !slice_open(&s, false))
    return;
  CHECK(spfx_project_check(s.project) > 0);
  const heard *h = NULL;
  for (int i = 0; i < s.count && i < MOST_HEARD; i++)
    if (s.all[i].severity == SPFX_ERROR && !strcmp(s.all[i].path, "sheets/gate.sheet.toml")) h = &s.all[i];
  CHECK(h != NULL);
  if (h)
    CHECK(strstr(h->message, "coins_neded") != NULL);
  else
    slice_print(&s);
  slice_close(&s);
}
