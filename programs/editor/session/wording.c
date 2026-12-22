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
static const char *label_of(ses_session *ses, const char *key, const spfx_field_info **field) {
  *field = NULL;
  const char *dot = strrchr(key, '.');
  if (!dot || !dot[1]) return NULL;
  const char *component = ses_text(ses->frame, "%.*s", (int)(dot - key), key);
  spfx_type id = spfx_registry_find(ses->registry, component);
  const spfx_type_info *type = id ? spfx_registry_type(ses->registry, id) : NULL;
  const spfx_item_meta *meta = ses_meta_of(component);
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

// The first file a field names that the project doesn't have. "" if its path isn't known.
static const char *lost_path(ses_session *ses, spfx_at at, const char *key) {
  spfx_id file;
  const char *path;
  for (size_t i = 0; ses_named_file(ses, at, key, i, &file, &path); i++) {
    spfx_asset_info info;
    bool known = spfx_project_asset(ses->project, file, &info);
    if (known && !info.missing) continue;
    return path[0] ? path : known ? info.path : "";
  }
  return "";
}

static void say_missing(ses_session *ses, const ses_known *p, const char *name, ses_wording *out) {
  const spfx_field_info *field;
  const char *label = label_of(ses, p->field, &field);
  bool source = !strncmp(p->field, "script.", 7) && label && !strcmp(label, "Source");
  const char *kind = kind_of_file(source ? "script" : field ? field->asset : NULL);
  const char *path = lost_path(ses, (spfx_at){p->file, p->object}, p->field);
  const char *gone =
      path[0] ? ses_text(ses->frame, "%s was moved or deleted.", path) : "Its file was moved or deleted.";
  if (field && field->count > 1)
    out->what = ses_text(ses->frame, "One %s of %s is gone. %s", kind, name, gone);
  else
    out->what = ses_text(ses->frame, "%s has no %s. %s", name, kind, gone);
  out->hint = ses_text(ses->frame, "Put the file back, or choose another %s.", kind);
}

ses_wording ses_problem_wording(ses_session *ses, const ses_known *p, ses_item item) {
  ses_wording out = {p->what, p->hint};
  if (p->origin == SES_FROM_GAME && p->code && !strcmp(p->code, "asset.missing")) {
    spfx_asset_info info;
    if (spfx_project_asset(ses->project, p->file, &info))
      out.what = ses_text(ses->frame, "%s was moved or deleted.", info.path);
    return out;
  }
  if (p->origin != SES_FROM_PROJECT || !p->code || !p->field || !ses_entity(ses, item).id) return out;
  const char *name = ses_call_it(ses, item);
  if (!strcmp(p->code, "project.missing-asset")) say_missing(ses, p, name, &out);
  const spfx_field_info *field;
  const char *label = label_of(ses, p->field, &field);
  if (!label) return out;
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
