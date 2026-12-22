// Material documents become material payloads. A value that is wrong is reported and gets its default, the
// same one a material without that line has.
#include "import/import.h"

typedef struct reading {
  const spfx_store *store;
  spfx_at at;
  const char *path;
  spfx_diag_sink diag;
} reading;

static void wrong(const reading *r, const char *key, const char *expected) {
  spfx_diag diag = {
      .severity = SPFX_WARNING, .code = "import.material-value", .path = r->path, .asset = r->at.doc};
  bas_report(r->diag, diag, "In %s, \"%s\" must be %s, so the default is used.", r->path, key, expected);
}

static void read_fraction(const reading *r, const char *key, float *out) {
  if (!spfx_doc_get(r->store, r->at, key)) return;
  float value = 0;
  if (spfx_doc_get_float(r->store, r->at, key, &value) && value >= 0 && value <= 1)
    *out = value;
  else
    wrong(r, key, "a number from 0 to 1");
}

static void read_color(const reading *r, const char *key, spfx_color *out) {
  const char *text = spfx_doc_get(r->store, r->at, key);
  if (!text) return;
  bool good = false;
  toml_result_t parsed;
  toml_datum_t value;
  if (imp_value_parse(text, &parsed, &value)) {
    good = imp_value_color(value, out);
    toml_free(parsed);
  }
  if (!good) wrong(r, key, "a colour such as \"#ff8800\"");
}

static void read_flag(const reading *r, const char *key, uint32_t flag, uint32_t *flags) {
  if (!spfx_doc_get(r->store, r->at, key)) return;
  bool value = false;
  if (!spfx_doc_get_bool(r->store, r->at, key, &value))
    wrong(r, key, "true or false");
  else if (value)
    *flags |= flag;
}

void imp_material_read(const spfx_store *store, spfx_id doc, const char *path, spfx_diag_sink diag,
                       spfx_material_payload *out) {
  reading r = {store, {.doc = doc}, path, diag};
  // What a surface without a material looks like.
  *out = (spfx_material_payload){.color = {1, 1, 1, 1}, .emissive = {0, 0, 0, 1}, .roughness = 0.8f};
  read_color(&r, "base_color", &out->color);
  read_color(&r, "emissive", &out->emissive);
  read_fraction(&r, "roughness", &out->roughness);
  read_fraction(&r, "metallic", &out->metallic);
  read_flag(&r, "double_sided", SPFX_MATERIAL_DOUBLE_SIDED, &out->flags);
  read_flag(&r, "cutout", SPFX_MATERIAL_CUTOUT, &out->flags);
  if (!spfx_doc_get(store, r.at, "base_color_map")) return;
  spfx_ref map;
  if (spfx_doc_get_ref(store, r.at, "base_color_map", &map) && map.asset.value && !map.depth)
    out->image = map.part[0] ? imp_part_id(map.asset, map.part) : map.asset;
  else
    wrong(&r, "base_color_map", "a picture from the project");
}

static bool cook_material(spfx_import *io, void *user) {
  (void)user;
  const spfx_store *store = NULL;
  spfx_id doc = {0};
  if (!spfx_import_document(io, &store, &doc)) return false;
  spfx_material_payload payload;
  imp_material_read(store, doc, spfx_import_path(io), imp_import_sink(io), &payload);
  if (payload.image.value) {
    // Finding the picture makes the cook follow it, and is how a part of a model gets known.
    char text[512];
    if (spfx_doc_get_string(store, (spfx_at){.doc = doc}, "base_color_map", text, sizeof(text)))
      (void)spfx_import_find(io, text);
    spfx_import_needs(io, payload.image);
  }
  return spfx_import_emit(io, NULL, SPFX_BLOB_MATERIAL, SPFX_MATERIAL_LAYOUT, &payload, sizeof(payload));
}

const spfx_importer imp_material_importer = {
    .name = "material", .version = 1, .document_type = "material", .cook = cook_material};
