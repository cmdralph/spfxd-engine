// Reads the payload of a compiled script. Everything is checked here, once, so the rest of the module can use
// a scr_blob without looking at sizes again.
#include "script/script.h"

#include <math.h>
#include <stdio.h>

typedef struct blob_reader {
  const uint8_t *data;
  size_t size;
  const char *path; // NULL until it has been read.
  spfx_diag_sink diag;
} blob_reader;

static bool refuse(const blob_reader *r, const char *format, ...) SPFX_PRINTF(2, 3);
static bool refuse(const blob_reader *r, const char *format, ...) {
  char problem[256];
  va_list args;
  va_start(args, format);
  vsnprintf(problem, sizeof(problem), format, args);
  va_end(args);
  spfx_diag diag = {.severity = SPFX_ERROR,
                    .code = "script.damaged",
                    .hint = "Save the script again, or build the game again.",
                    .path = r->path};
  bas_report(r->diag, diag, "This compiled script is damaged: %s.", problem);
  return false;
}

// ---- Records ----

spfx_script_field scr_blob_field(const scr_blob *blob, uint32_t index) {
  spfx_script_field field;
  memcpy(&field, blob->fields + index * sizeof(field), sizeof(field));
  return field;
}

const char *scr_blob_string(const scr_blob *blob, uint32_t offset) {
  return (const char *)blob->strings.ptr + offset;
}

static uint32_t offset_at(const uint8_t *records, uint32_t index) {
  uint32_t offset;
  memcpy(&offset, records + index * sizeof(offset), sizeof(offset));
  return offset;
}

const char *scr_blob_choice(const scr_blob *blob, uint32_t index) {
  return scr_blob_string(blob, offset_at(blob->choices, index));
}

const char *scr_blob_need(const scr_blob *blob, uint32_t index) {
  return scr_blob_string(blob, offset_at(blob->needs, index));
}

spfx_script_line scr_blob_line(const scr_blob *blob, uint32_t index) {
  spfx_script_line line;
  memcpy(&line, blob->lines + index * sizeof(line), sizeof(line));
  return line;
}

uint32_t scr_field_size(const spfx_script_field *field) {
  switch (field->kind) {
  case SPFX_KIND_BOOL: return sizeof(bool);
  case SPFX_KIND_I32: return sizeof(int32_t);
  case SPFX_KIND_F64: return sizeof(double);
  case SPFX_KIND_VEC3: return sizeof(spfx_vec3);
  case SPFX_KIND_COLOR: return sizeof(spfx_color);
  case SPFX_KIND_ENUM: return 1;
  case SPFX_KIND_STRING: return field->capacity;
  case SPFX_KIND_ENTITY: return sizeof(spfx_entity);
  case SPFX_KIND_ASSET: return sizeof(spfx_id);
  default: return 0;
  }
}

uint32_t scr_field_align(const spfx_script_field *field) {
  switch (field->kind) {
  case SPFX_KIND_I32: return _Alignof(int32_t);
  case SPFX_KIND_F64: return _Alignof(double);
  case SPFX_KIND_VEC3: return _Alignof(spfx_vec3);
  case SPFX_KIND_COLOR: return _Alignof(spfx_color);
  case SPFX_KIND_ENTITY: return _Alignof(spfx_entity);
  case SPFX_KIND_ASSET: return _Alignof(spfx_id);
  default: return 1;
  }
}

// ---- Checks ----

// An offset is good if a string starts there. The section is known to end in a NUL.
static bool good_string(const scr_blob *blob, uint32_t offset) {
  const char *strings = blob->strings.ptr;
  return offset < blob->strings.len && (offset == 0 || strings[offset - 1] == 0);
}

// Names follow the schema's rule: [a-z][a-z0-9_]*
static bool good_name(const scr_blob *blob, uint32_t offset) {
  if (!good_string(blob, offset)) return false;
  const char *name = scr_blob_string(blob, offset);
  if (name[0] < 'a' || name[0] > 'z') return false;
  for (size_t i = 0; name[i]; i++) {
    char c = name[i];
    if (i >= SPFX_SCRIPT_MAX_NAME || !((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'))
      return false;
  }
  return true;
}

// Names `self` already uses, and those of the fields every script starts with.
static bool taken_name(const char *name) {
  static const char *const taken[] = {"entity", "run", "run_once", "stop", "source", "disabled", "started"};
  for (int i = 0; i < BAS_COUNT(taken); i++)
    if (!strcmp(name, taken[i])) return true;
  return !strncmp(name, "spfx_", 5);
}

static bool check_choices(const blob_reader *r, const scr_blob *blob, const spfx_script_field *field,
                          const char *name) {
  if (!field->choice_count || field->choice_count > SPFX_SCRIPT_MAX_CHOICES ||
      field->first_choice > blob->choice_count ||
      field->choice_count > blob->choice_count - field->first_choice)
    return refuse(r, "the choices of \"%s\" are out of range", name);
  for (uint32_t i = 0; i < field->choice_count; i++)
    for (uint32_t k = 0; k < i; k++)
      if (!strcmp(scr_blob_choice(blob, field->first_choice + i),
                  scr_blob_choice(blob, field->first_choice + k)))
        return refuse(r, "\"%s\" has the same choice twice", name);
  double start = field->number[0];
  if (start < 0 || start >= field->choice_count || start != floor(start))
    return refuse(r, "\"%s\" starts as a choice it doesn't have", name);
  return true;
}

// The parts of a field that its kind doesn't use must be zero, so that one declaration has one form.
static bool check_field(const blob_reader *r, const scr_blob *blob, const spfx_script_field *field,
                        uint32_t index) {
  if (!good_name(blob, field->name) || taken_name(scr_blob_string(blob, field->name)))
    return refuse(r, "field %u has no usable name", index + 1);
  const char *name = scr_blob_string(blob, field->name);
  if (field->was && !good_name(blob, field->was))
    return refuse(r, "the earlier name of \"%s\" is unusable", name);
  if (!scr_field_size(field) || field->zero) return refuse(r, "\"%s\" has a kind scripts don't have", name);
  const uint32_t known =
      SPFX_FIELD_NO_SAVE | SPFX_FIELD_NET | SPFX_FIELD_NET_SMOOTH | SPFX_FIELD_TRANSIENT | SPFX_FIELD_HIDDEN;
  if (field->flags & ~known) return refuse(r, "\"%s\" has unknown flags", name);
  for (int i = 0; i < 4; i++)
    if (!isfinite(field->number[i])) return refuse(r, "\"%s\" starts as a number that isn't one", name);
  double number = field->number[0];
  if (field->kind == SPFX_KIND_BOOL && number != 0 && number != 1)
    return refuse(r, "\"%s\" starts as neither true nor false", name);
  if (field->kind == SPFX_KIND_I32 && (number < INT32_MIN || number > INT32_MAX || number != floor(number)))
    return refuse(r, "\"%s\" doesn't start as a whole number", name);
  if (field->kind == SPFX_KIND_VEC3 || field->kind == SPFX_KIND_COLOR)
    for (int i = 0; i < 4; i++)
      if (fabs(field->number[i]) > 3.4e38) return refuse(r, "\"%s\" starts as a number too large", name);

  if (field->kind == SPFX_KIND_ENUM) {
    if (!check_choices(r, blob, field, name)) return false;
  } else if (field->first_choice || field->choice_count) {
    return refuse(r, "\"%s\" has choices but isn't a choice", name);
  }
  if (field->kind == SPFX_KIND_STRING) {
    if (!good_string(blob, field->text) || field->capacity > SPFX_MAX_COMPONENT_SIZE ||
        strlen(scr_blob_string(blob, field->text)) >= field->capacity)
      return refuse(r, "the text \"%s\" starts with doesn't fit", name);
  } else if (field->text || field->capacity) {
    return refuse(r, "\"%s\" has a text but isn't one", name);
  }
  if (field->kind == SPFX_KIND_ASSET) {
    if (!good_name(blob, field->asset_kind)) return refuse(r, "\"%s\" points at no kind of asset", name);
  } else if (field->asset_kind || field->asset.value) {
    return refuse(r, "\"%s\" has an asset but isn't one", name);
  }
  return true;
}

static bool check_fields(const blob_reader *r, const scr_blob *blob) {
  if (blob->field_count > SPFX_SCRIPT_MAX_FIELDS)
    return refuse(r, "it has %u fields, more than the %u allowed", blob->field_count, SPFX_SCRIPT_MAX_FIELDS);
  size_t size = sizeof(scr_base);
  uint32_t names[SPFX_SCRIPT_MAX_FIELDS];
  for (uint32_t i = 0; i < blob->field_count; i++) {
    spfx_script_field field = scr_blob_field(blob, i);
    if (!check_field(r, blob, &field, i)) return false;
    names[i] = field.name;
    for (uint32_t k = 0; k < i; k++)
      if (!strcmp(scr_blob_string(blob, names[k]), scr_blob_string(blob, field.name)))
        return refuse(r, "it has two fields named \"%s\"", scr_blob_string(blob, field.name));
    size_t align = scr_field_align(&field);
    size = (size + align - 1) / align * align + scr_field_size(&field);
  }
  size = (size + 7) / 8 * 8;
  if (size > SPFX_MAX_COMPONENT_SIZE)
    return refuse(r, "its fields take %zu bytes, more than the %u allowed", size, SPFX_MAX_COMPONENT_SIZE);
  return true;
}

static bool check_records(const blob_reader *r, const scr_blob *blob) {
  for (uint32_t i = 0; i < blob->choice_count; i++) {
    uint32_t offset = offset_at(blob->choices, i);
    if (!offset || !good_string(blob, offset) ||
        strnlen(scr_blob_string(blob, offset), SPFX_SCRIPT_MAX_NAME + 1) > SPFX_SCRIPT_MAX_NAME)
      return refuse(r, "choice %u is unusable", i + 1);
  }
  if (!check_fields(r, blob)) return false;
  for (uint32_t i = 0; i < blob->need_count; i++)
    if (!good_name(blob, offset_at(blob->needs, i)))
      return refuse(r, "component %u it needs has no usable name", i + 1);
  for (uint32_t i = 0; i < blob->require_count; i++) {
    spfx_script_require require;
    memcpy(&require, blob->requires + i * sizeof(require), sizeof(require));
    if (!require.path || !good_string(blob, require.path) || !require.module.value || require.zero)
      return refuse(r, "module %u it requires is unusable", i + 1);
  }
  if (blob->line_count > SPFX_SCRIPT_MAX_LINES || (blob->line_count && !(blob->flags & SPFX_SCRIPT_IS_SHEET)))
    return refuse(r, "its table of lines is unusable");
  for (uint32_t i = 0; i < blob->line_count; i++) {
    spfx_script_line line = scr_blob_line(blob, i);
    if (!good_string(blob, line.label) || line.zero) return refuse(r, "line %u points nowhere", i + 1);
  }
  return true;
}

// ---- Sections ----

static const uint32_t record_size[] = {
    [SPFX_SCRIPT_INFO] = sizeof(spfx_script_info),
    [SPFX_SCRIPT_FIELDS] = sizeof(spfx_script_field),
    [SPFX_SCRIPT_CHOICES] = sizeof(uint32_t),
    [SPFX_SCRIPT_NEEDS] = sizeof(uint32_t),
    [SPFX_SCRIPT_REQUIRES] = sizeof(spfx_script_require),
    [SPFX_SCRIPT_LINES] = sizeof(spfx_script_line),
};
enum { SECTION_KINDS = SPFX_SCRIPT_LINES + 1 };

static bool find_sections(const blob_reader *r, uint32_t section_count,
                          spfx_script_entry sections[SECTION_KINDS]) {
  if (section_count >= SECTION_KINDS ||
      section_count > (r->size - sizeof(spfx_script_header)) / sizeof(spfx_script_entry))
    return refuse(r, "its table of contents is too long");
  size_t end_of_table = sizeof(spfx_script_header) + section_count * sizeof(spfx_script_entry);
  for (uint32_t i = 0; i < section_count; i++) {
    spfx_script_entry entry;
    memcpy(&entry, r->data + sizeof(spfx_script_header) + i * sizeof(entry), sizeof(entry));
    if (entry.kind == SPFX_SCRIPT_SECTION_NONE || entry.kind >= SECTION_KINDS || sections[entry.kind].kind)
      return refuse(r, "its table of contents lists an unknown part, or one part twice");
    if (entry.offset < end_of_table || entry.offset > r->size || entry.size > r->size - entry.offset)
      return refuse(r, "part %u lies outside the file", entry.kind);
    if ((uint64_t)entry.count * record_size[entry.kind] != (record_size[entry.kind] ? entry.size : 0) ||
        (!record_size[entry.kind] && entry.count))
      return refuse(r, "part %u has the wrong size", entry.kind);
    sections[entry.kind] = entry;
  }
  return true;
}

bool scr_blob_open(spfx_bytes payload, spfx_diag_sink diag, scr_blob *out) {
  *out = (scr_blob){0};
  blob_reader r = {payload.ptr, payload.len, NULL, diag};
  spfx_script_header header;
  if (!r.data || r.size < sizeof(header)) return refuse(&r, "it ends too early");
  memcpy(&header, r.data, sizeof(header));
  if (header.magic != SPFX_SCRIPT_MAGIC) return refuse(&r, "it isn't a compiled script");
  if (header.version != SPFX_SCRIPT_VERSION)
    return refuse(&r, "it has format %u and this program reads format %d", header.version,
                  SPFX_SCRIPT_VERSION);
  if (header.size != r.size || r.size > SPFX_SCRIPT_MAX_BYTES) return refuse(&r, "its size is wrong");
  if (header.flags & ~SPFX_SCRIPT_IS_SHEET) return refuse(&r, "it has unknown flags");

  spfx_script_entry sections[SECTION_KINDS] = {{0}};
  if (!find_sections(&r, header.section_count, sections)) return false;

  scr_blob blob = {.flags = header.flags};
  spfx_script_entry strings = sections[SPFX_SCRIPT_STRINGS], code = sections[SPFX_SCRIPT_CODE];
  blob.strings = (spfx_bytes){r.data + strings.offset, strings.size};
  spfx_str text = {(const char *)r.data + strings.offset, strings.size};
  if (!strings.size || text.ptr[0] || text.ptr[strings.size - 1] || !bas_utf8_valid(text))
    return refuse(&r, "its texts are unreadable");
  if (sections[SPFX_SCRIPT_INFO].count != 1) return refuse(&r, "it doesn't say which script it is");
  memcpy(&blob.info, r.data + sections[SPFX_SCRIPT_INFO].offset, sizeof(blob.info));
  if (!blob.info.script.value || !blob.info.path || !good_string(&blob, blob.info.path))
    return refuse(&r, "it doesn't say which script it is");
  blob.path = scr_blob_string(&blob, blob.info.path);
  r.path = blob.path;
  // Luau writes a zero in front of an error message instead of code.
  blob.code = (spfx_bytes){r.data + code.offset, code.size};
  if (!code.size || !r.data[code.offset]) return refuse(&r, "it has no code");

  blob.fields = r.data + sections[SPFX_SCRIPT_FIELDS].offset;
  blob.field_count = sections[SPFX_SCRIPT_FIELDS].count;
  blob.choices = r.data + sections[SPFX_SCRIPT_CHOICES].offset;
  blob.choice_count = sections[SPFX_SCRIPT_CHOICES].count;
  blob.needs = r.data + sections[SPFX_SCRIPT_NEEDS].offset;
  blob.need_count = sections[SPFX_SCRIPT_NEEDS].count;
  blob.requires = r.data + sections[SPFX_SCRIPT_REQUIRES].offset;
  blob.require_count = sections[SPFX_SCRIPT_REQUIRES].count;
  blob.lines = r.data + sections[SPFX_SCRIPT_LINES].offset;
  blob.line_count = sections[SPFX_SCRIPT_LINES].count;
  if (!check_records(&r, &blob)) return false;
  *out = blob;
  return true;
}

bool spfx_script_blob_check(spfx_bytes payload, spfx_diag_sink diag) {
  scr_blob blob;
  return scr_blob_open(payload, diag, &blob);
}
