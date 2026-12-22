// The fields of a sheet document and their types, for the document store.
#include "sheet/sheet.h"

static const struct {
  const char *kind, *key;
  spfx_doc_field_type type;
  const char *fallback; // TOML text. NULL: always written.
} fields[] = {
    {"variable", "name", SPFX_DOC_FIELD_STRING, NULL},
    {"variable", "type", SPFX_DOC_FIELD_STRING, NULL},
    {"variable", "value", SPFX_DOC_FIELD_ANY, NULL},
    {"variable", "show", SPFX_DOC_FIELD_BOOL, "true"},
    {"row", "on", SPFX_DOC_FIELD_STRING, NULL},
    {"row", "seconds", SPFX_DOC_FIELD_ANY, NULL},
    {"row", "once", SPFX_DOC_FIELD_BOOL, "false"},
    {"row", "busy", SPFX_DOC_FIELD_STRING, "\"ignore\""},
    // Values are expressions in quotes, or a plain number, true or false. So those fields take anything here.
    {"if", "op", SPFX_DOC_FIELD_STRING, NULL},
    {"if", "not", SPFX_DOC_FIELD_BOOL, "false"},
    {"if", "of", SPFX_DOC_FIELD_ANY, NULL},
    {"if", "name", SPFX_DOC_FIELD_STRING, NULL},
    {"if", "action", SPFX_DOC_FIELD_STRING, NULL},
    {"if", "left", SPFX_DOC_FIELD_ANY, NULL},
    {"if", "is", SPFX_DOC_FIELD_STRING, NULL},
    {"if", "right", SPFX_DOC_FIELD_ANY, NULL},
    {"if", "value", SPFX_DOC_FIELD_ANY, NULL},
    {"do", "op", SPFX_DOC_FIELD_STRING, NULL},
    {"do", "row", SPFX_DOC_FIELD_OBJECT, NULL},
    {"do", "target", SPFX_DOC_FIELD_ANY, NULL},
    {"do", "value", SPFX_DOC_FIELD_ANY, NULL},
    {"do", "seconds", SPFX_DOC_FIELD_ANY, NULL},
    {"do", "text", SPFX_DOC_FIELD_STRING, NULL},
    {"do", "call", SPFX_DOC_FIELD_STRING, NULL},
};

bool sht_doc_field(const char *kind, const char *key, spfx_doc_field_rule *out) {
  for (int i = 0; i < BAS_COUNT(fields); i++) {
    if (strcmp(fields[i].kind, kind) || strcmp(fields[i].key, key)) continue;
    *out = (spfx_doc_field_rule){
        .type = fields[i].type, .default_value = fields[i].fallback, .order = (uint32_t)i};
    return true;
  }
  return false;
}
