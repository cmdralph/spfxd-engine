// What documents refer to, and which of it isn't there any more.
#include "internal.h"

// ---- The references in the text of a field ----

// The next string in the text of a value, which is one string or a list of them. NULL after the last.
static char *next_string(ses_session *ses, const char **text) {
  const char *at = *text + strcspn(*text, "\"'");
  if (!*at) return NULL;
  char quote = *at++;
  char *out = ses_text(ses->frame, "%s", at), *to = out;
  // Of an escaped sign only the sign itself is kept, which is right for all that a path may hold.
  for (; *at && *at != quote; *to++ = *at++)
    if (quote == '"' && *at == '\\' && at[1]) at++;
  *to = 0;
  *text = *at ? at + 1 : at;
  return out;
}

bool ses_named_file(ses_session *ses, spfx_at at, const char *key, size_t index, spfx_ref *ref,
                    const char **path) {
  const char *text = spfx_doc_get(ses->store, at, key);
  for (char *one; text && (one = next_string(ses, &text));) {
    if (!spfx_ref_parse(one, ref) || !ref->asset.value || index--) continue;
    const char *space = strchr(one, ' ');
    *path = space ? space + strspn(space, " ") : "";
    return true;
  }
  return false;
}

// ---- What is there ----

const spfx_asset_part *ses_parts_of(ses_session *ses, spfx_id file, size_t *count) {
  size_t room = spfx_project_parts(ses->project, file, NULL, 0);
  spfx_asset_part *parts = ses_arena_alloc(ses->frame, room * sizeof(*parts));
  size_t now = spfx_project_parts(ses->project, file, parts, room);
  *count = now < room ? now : room;
  return parts;
}

// Whether the project has said something of its own about a file, such as that it is a link.
static bool complained_about(const ses_session *ses, const char *path) {
  for (size_t i = 0; i < ses->problems.count; i++) {
    const ses_known *p = &ses->problems.items[i];
    if (p->origin == SES_FROM_PROJECT && p->path && !strcmp(p->path, path) && p->code &&
        !strncmp(p->code, "project.", 8) && strncmp(p->code, "project.missing-", 16) != 0)
      return true;
  }
  return false;
}

ses_file_state ses_look_for(ses_session *ses, spfx_id file, const char *path) {
  spfx_asset_info info;
  bool known = spfx_project_asset(ses->project, file, &info);
  if (known && !info.missing)
    return spfx_project_find(ses->project, info.path).value == file.value ? SES_FILE_THERE
                                                                          : SES_FILE_UNUSABLE;
  if (!path[0] && known) path = info.path;
  if (path[0] && spfx_project_find(ses->project, path).value) return SES_FILE_ANOTHER;
  return path[0] && complained_about(ses, path) ? SES_FILE_UNUSABLE : SES_FILE_GONE;
}

// Whether a file still has the part an ID stands for. `known`: false if nobody can tell yet.
static bool has_part(ses_session *ses, spfx_id file, spfx_id part, bool *known) {
  size_t count;
  const spfx_asset_part *parts = ses_parts_of(ses, file, &count);
  *known = count > 0;
  for (size_t i = 0; i < count; i++)
    if (parts[i].id.value == part.value) return true;
  return false;
}

bool ses_asset_gone(ses_session *ses, spfx_id id) {
  spfx_id file = spfx_project_file_of(ses->project, id);
  spfx_asset_info info;
  bool known;
  if (!file.value) return false; // Nothing has named it yet.
  if (!spfx_project_asset(ses->project, file, &info) || info.missing) return true;
  return file.value != id.value && !has_part(ses, file, id, &known) && known;
}

bool ses_asset_there(ses_session *ses, spfx_id id) {
  spfx_id file = spfx_project_file_of(ses->project, id);
  bool known;
  return file.value && ses_look_for(ses, file, "") == SES_FILE_THERE &&
         (file.value == id.value || has_part(ses, file, id, &known));
}

// ---- Looking for what is lost ----

static void check_field(ses_session *ses, spfx_at at, const char *key) {
  const char *text = spfx_doc_get(ses->store, at, key);
  if (!text || !strchr(text, '@') || !strchr(text, ':')) return; // Most name no part of a file.
  spfx_ref ref;
  const char *path;
  spfx_asset_info info;
  for (size_t i = 0; ses_named_file(ses, at, key, i, &ref, &path); i++) {
    bool known;
    if (!ref.part[0] || !spfx_project_asset(ses->project, ref.asset, &info) || info.missing ||
        has_part(ses, ref.asset, spfx_id_derive_name(ref.asset, ref.part), &known) || !known)
      continue;
    const char *message = ses_text(ses->frame, "\"%s\" uses \"%s\", which is no longer in %s.", key,
                                   ses_part_name(ref.part), info.path);
    ses_problem_add(ses, SES_FROM_PROJECT,
                    &(spfx_diag){.severity = SPFX_ERROR,
                                 .code = "project.missing-part",
                                 .message = message,
                                 .hint = "Choose another one, or bring it back in that file.",
                                 .asset = at.doc,
                                 .object = at.object});
    return; // A field is one problem.
  }
}

static void check_below(ses_session *ses, spfx_id parent) {
  spfx_at at = ses_at(ses, parent);
  size_t count = spfx_doc_keys(ses->store, at, NULL, 0);
  const char **keys = ses_arena_alloc(ses->frame, count * sizeof(*keys));
  spfx_doc_keys(ses->store, at, keys, count);
  for (size_t i = 0; i < count; i++) check_field(ses, at, keys[i]);
  size_t below = spfx_doc_children(ses->store, at, NULL, 0);
  spfx_id *ids = ses_arena_alloc(ses->frame, below * sizeof(*ids));
  spfx_doc_children(ses->store, at, ids, below);
  for (size_t i = 0; i < below; i++) check_below(ses, ids[i]);
}

const char *ses_part_name(const char *part) {
  const char *slash = strchr(part, '/');
  return slash && slash[1] ? slash + 1 : part;
}

void ses_check_parts(ses_session *ses) {
  ses->parts_unchecked = false;
  ses_problems_forget_code(ses, "project.missing-part");
  if (ses->edit) check_below(ses, (spfx_id){0});
  ses_problems_locate(ses);
}

void ses_check_references(ses_session *ses) {
  static const char *const codes[] = {"project.missing-asset", "project.missing-object",
                                      "project.lost-sidecar"};
  ses->unchecked = false;
  for (int i = 0; i < 3; i++) ses_problems_forget_code(ses, codes[i]);
  spfx_project_check(ses->project);
  ses_check_parts(ses);
}
