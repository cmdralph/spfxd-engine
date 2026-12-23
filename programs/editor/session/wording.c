// How a problem is said to a person: by the name of the thing and the label of the field, where the project's
// own words name an ID, a key or a line.
#include "internal.h"

#include <spfx/meta.h>

const spfx_item_meta *ses_meta_of(const char *type) {
  for (uint32_t i = 0; i < spfx_engine_meta_count; i++)
    for (uint32_t k = 0; k < spfx_engine_meta[i]->type_count; k++)
      if (!strcmp(spfx_engine_meta[i]->types[k].name, type)) return &spfx_engine_meta[i]->types[k];
  return NULL;
}

// "jump_height" as "Jump height", as the panels do it for a field without a label.
static const char *from_name(ses_session *ses, const char *name) {
  char *out = ses_text(ses->frame, "%s", name);
  for (char *c = out; *c; c++)
    if (*c == '_') *c = ' ';
  if (*out >= 'a' && *out <= 'z') *out = (char)(*out - 'a' + 'A');
  return out;
}

// The field a key stands for: "light.energy", "script.fox.speed". NULL if the key is only a component.
// `field` becomes NULL for one that nobody knows.
static const char *label_of(ses_session *ses, spfx_at at, const char *key, const spfx_field_info **field) {
  *field = NULL;
  const char *dot = strrchr(key, '.');
  if (!dot || !dot[1]) return NULL;
  const char *component = ses_text(ses->frame, "%.*s", (int)(dot - key), key);
  const spfx_item_meta *meta = ses_meta_of(component);
  spfx_ref script;
  if (!strncmp(component, "script.", 7) &&
      spfx_doc_get_ref(ses->store, at, ses_text(ses->frame, "%s.source", component), &script))
    component = ses_script_type(ses, script.asset); // The document has a name of its own for it.
  spfx_type id = spfx_registry_find(ses->registry, component);
  const spfx_type_info *type = id ? spfx_registry_type(ses->registry, id) : NULL;
  for (uint32_t i = 0; type && i < type->field_count; i++) {
    if (strcmp(type->fields[i].name, dot + 1) != 0) continue;
    *field = &type->fields[i];
    if (meta && i < meta->field_count && meta->fields[i].label) return meta->fields[i].label;
  }
  return from_name(ses, dot + 1);
}

// What a file that goes into a field is to a person.
static const char *kind_of_file(const char *asset) {
  static const char *const known[][2] = {
      {"image", "picture"}, {"mesh", "model"}, {"audio", "sound"}, {"material", "material"},
      {"script", "script"}, {"font", "font"},  {"scene", "scene"}, {"prefab", "prefab"},
  };
  for (size_t i = 0; asset && i < sizeof(known) / sizeof(known[0]); i++)
    if (!strcmp(known[i][0], asset)) return known[i][1];
  return "file";
}

static const char *kind_in_field(ses_session *ses, const ses_known *p, const spfx_field_info **field) {
  label_of(ses, (spfx_at){p->file, p->object}, p->field, field);
  const char *dot = strrchr(p->field, '.');
  bool source = !strncmp(p->field, "script.", 7) && dot && !strcmp(dot, ".source");
  return kind_of_file(source ? "script" : *field ? (*field)->asset : NULL);
}

// "Gate has no picture. ", or of a field that takes several, "One material of Gate is gone. "
static const char *without(ses_session *ses, const spfx_field_info *field, const char *kind,
                           const char *name) {
  return field && field->count > 1 ? ses_text(ses->frame, "One %s of %s is gone.", kind, name)
                                   : ses_text(ses->frame, "%s has no %s.", name, kind);
}

static void say_missing_file(ses_session *ses, const ses_known *p, const char *name, ses_wording *out) {
  const spfx_field_info *field;
  const char *kind = kind_in_field(ses, p, &field), *no = without(ses, field, kind, name), *path = "";
  // The first file of the field that can't be used is the one that is meant.
  ses_file_state state = SES_FILE_THERE;
  spfx_ref ref;
  spfx_asset_info info;
  for (size_t i = 0; state == SES_FILE_THERE &&
                     ses_named_file(ses, (spfx_at){p->file, p->object}, p->field, i, &ref, &path);
       i++) {
    state = ses_look_for(ses, ref.asset, path);
    if (!path[0] && spfx_project_asset(ses->project, ref.asset, &info)) path = info.path;
  }
  switch (state) {
  case SES_FILE_ANOTHER:
    out->what =
        ses_text(ses->frame, "%s %s isn't the file that was chosen, although it has its name.", no, path);
    out->hint = ses_text(ses->frame, "Choose it again if it is the right one, or choose another %s.", kind);
    return;
  case SES_FILE_UNUSABLE:
    out->what = ses_text(ses->frame, "%s %s is there but can't be used.", no, path);
    out->hint = ses_text(ses->frame, "See what else is said about that file, or choose another %s.", kind);
    return;
  case SES_FILE_THERE: // It has come back since the last look.
  case SES_FILE_GONE:
    out->what = ses_text(ses->frame, "%s %s was moved or deleted.", no, path[0] ? path : "Its file");
    out->hint = ses_text(ses->frame, "Put the file back, or choose another %s.", kind);
    return;
  }
}

static void say_missing_part(ses_session *ses, const ses_known *p, const char *name, ses_wording *out) {
  const spfx_field_info *field;
  const char *kind = kind_in_field(ses, p, &field), *path;
  spfx_ref ref;
  spfx_asset_info info;
  for (size_t i = 0; ses_named_file(ses, (spfx_at){p->file, p->object}, p->field, i, &ref, &path); i++) {
    if (!ref.part[0] || !ses_asset_gone(ses, spfx_id_derive_name(ref.asset, ref.part)) ||
        !spfx_project_asset(ses->project, ref.asset, &info))
      continue;
    const char *part = ses_part_name(ref.part);
    out->what = ses_text(ses->frame, "%s %s no longer contains \"%s\".", without(ses, field, kind, name),
                         info.path, part);
    out->hint = ses_text(ses->frame, "Choose another %s, or bring \"%s\" back in that file.", kind, part);
    return;
  }
}

// What the engine misses and no field of the open scene names.
static void say_missed(ses_session *ses, const ses_known *p, ses_wording *out) {
  spfx_asset_info info;
  if (!spfx_project_asset(ses->project, p->file, &info)) return;
  switch (ses_look_for(ses, p->file, "")) {
  case SES_FILE_GONE: out->what = ses_text(ses->frame, "%s was moved or deleted.", info.path); return;
  case SES_FILE_ANOTHER:
    out->what = ses_text(ses->frame, "%s isn't the file that was there before.", info.path);
    return;
  case SES_FILE_UNUSABLE:
    out->what = ses_text(ses->frame, "%s is there but can't be used.", info.path);
    return;
  case SES_FILE_THERE:
    if (p->part.value)
      out->what = ses_text(ses->frame, "Something that is used is no longer in %s.", info.path);
    return;
  }
}

// Reading a scene names its file first, for whoever reads it in a terminal: In a.scene.toml, "Fox" has no
// place. Here the place stands beside the sentence, and names of things have no quotes.
static const char *without_place(ses_session *ses, const ses_known *p) {
  const char *rest = strncmp(p->what, "In ", 3) || !p->path ? NULL : p->what + 3;
  size_t length = p->path ? strlen(p->path) : 0;
  if (!rest || strncmp(rest, p->path, length) || strncmp(rest + length, ", ", 2)) return p->what;
  rest += length + 2;
  const char *end = *rest == '"' ? strchr(rest + 1, '"') : NULL;
  return end ? ses_text(ses->frame, "%.*s%s", (int)(end - rest - 1), rest + 1, end + 1) : p->what;
}

ses_wording ses_problem_wording(ses_session *ses, const ses_known *p) {
  ses_wording out = {p->what, p->hint};
  if (!p->code) return out;
  if (!strncmp(p->code, "import.scene-", 13)) out.what = without_place(ses, p);
  if (p->origin == SES_FROM_GAME && !strcmp(p->code, "asset.missing")) say_missed(ses, p, &out);
  if (p->origin != SES_FROM_PROJECT || !p->field || p->file.value != ses->scene.value) return out;
  // What the project says is about the edited scene, whatever a running game has made of it.
  const char *name = ses_call_edited(ses, p->object);
  const spfx_field_info *field;
  const char *label = name ? label_of(ses, (spfx_at){p->file, p->object}, p->field, &field) : NULL;
  if (!label) return out;
  if (!strcmp(p->code, "project.missing-asset")) say_missing_file(ses, p, name, &out);
  if (!strcmp(p->code, "project.missing-part")) say_missing_part(ses, p, name, &out);
  if (!strcmp(p->code, "project.missing-object"))
    out.what = ses_text(ses->frame, "The %s of %s is gone.", label, name);
  size_t length = strlen(p->field);
  bool begins = p->what[0] == '"' && !strncmp(p->what + 1, p->field, length) && p->what[length + 1] == '"';
  if (!strcmp(p->code, "document.value") && begins)
    out.what = ses_text(ses->frame, "The %s of %s%s", label, name, p->what + length + 2);
  // "In one.scene.toml, "Fox" has a value for "light.energy" outside 0 to 100, so the default is used."
  const char *rest = !strcmp(p->code, "import.scene-value")
                         ? strstr(p->what, ses_text(ses->frame, "for \"%s\" ", p->field))
                         : NULL;
  if (rest) {
    rest += length + 7;
    out.what = ses_text(ses->frame, "The %s of %s %s %s", label, name,
                        strncmp(rest, "that ", 5) ? "is" : "has a value", rest);
  }
  return out;
}
