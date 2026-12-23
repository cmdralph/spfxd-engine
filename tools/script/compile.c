// Turns a script into the payload the runtime loads (spfx/script_blob.h). The same source gives the same
// bytes on every machine.
#include "script/shim.h"

#include "script/field_id.h"
#include "script/script.h"

#include <stdio.h>

static bool refuse(const sct_source *source, spfx_diag_sink diag, const char *code, const char *hint,
                   const char *message) {
  spfx_diag problem = {
      .severity = SPFX_ERROR, .code = code, .hint = hint, .path = source->path, .asset = source->id};
  bas_report(diag, problem, "%s", message);
  return false;
}

// ---- Declarations ----

static spfx_script_field stored_field(const spfx_script_declared_field *f) {
  spfx_script_field out = {.kind = (uint8_t)f->kind, .flags = f->flags, .asset = f->asset};
  memcpy(out.number, f->number, sizeof(out.number));
  if (f->kind == SPFX_KIND_STRING) out.capacity = (uint16_t)f->capacity;
  return out;
}

static bool fits(const sct_source *source, const spfx_script_declaration *declaration, spfx_diag_sink diag) {
  size_t size = sizeof(scr_base);
  for (size_t i = 0; i < declaration->field_count; i++) {
    spfx_script_field field = stored_field(&declaration->fields[i]);
    size_t align = scr_field_align(&field);
    size = (size + align - 1) / align * align + scr_field_size(&field);
  }
  if ((size + 7) / 8 * 8 <= SPFX_MAX_COMPONENT_SIZE) return true;
  return refuse(source, diag, "script.declaration", "Shorten its texts, or split the script in two.",
                "The fields of this script take more than 4096 bytes.");
}

bool sct_declare(const sct_source *source, const sct_names *names, bas_arena *arena, spfx_diag_sink diag,
                 spfx_script_declaration *declaration) {
  return sct_read(source, names, arena, diag, declaration, NULL, false) && fits(source, declaration, diag);
}

// ---- Payloads ----

typedef struct text_table {
  spfx_allocator allocator;
  BAS_ARRAY(char) bytes;
  bas_map offsets; // Hash of a text -> where it starts.
} text_table;

static uint32_t add_text(text_table *table, const char *text) {
  // Past the limit the payload is refused anyway.
  if (!text || !text[0] || table->bytes.count > (int)SPFX_SCRIPT_MAX_BYTES) return 0;
  size_t size = strlen(text) + 1;
  uint64_t key = bas_hash(text, size, 1) | 1, found;
  if (bas_map_get(&table->offsets, key, &found) && !strcmp(table->bytes.items + found, text))
    return (uint32_t)found;
  uint32_t offset = (uint32_t)table->bytes.count;
  BAS_RESERVE(table->allocator, &table->bytes, table->bytes.count + (int)size);
  memcpy(table->bytes.items + offset, text, size);
  table->bytes.count += (int)size;
  bas_map_set(&table->offsets, key, offset);
  return offset;
}

typedef struct payload_part {
  uint32_t kind, count;
  const void *data;
  size_t size;
} payload_part;

static spfx_bytes join(const sct_build *build, const payload_part *parts, uint32_t part_count) {
  uint32_t section_count = 0;
  for (uint32_t i = 0; i < part_count; i++) section_count += parts[i].size > 0;
  size_t start = sizeof(spfx_script_header) + section_count * sizeof(spfx_script_entry), size = start;
  for (uint32_t i = 0; i < part_count; i++) size += (parts[i].size + 7) / 8 * 8;
  if (size > SPFX_SCRIPT_MAX_BYTES) {
    refuse(&build->source, build->diag, "script.too-large", "Split it in two.",
           "This script is too large once compiled.");
    return (spfx_bytes){0};
  }
  uint8_t *bytes = bas_alloc_zero(build->allocator, size);
  spfx_script_header header = {.magic = SPFX_SCRIPT_MAGIC,
                               .version = SPFX_SCRIPT_VERSION,
                               .flags = build->sheet ? SPFX_SCRIPT_IS_SHEET : 0,
                               .size = (uint32_t)size,
                               .section_count = section_count};
  memcpy(bytes, &header, sizeof(header));
  uint8_t *entry_at = bytes + sizeof(header);
  for (uint32_t i = 0; i < part_count; i++) {
    if (!parts[i].size) continue;
    spfx_script_entry entry = {parts[i].kind, (uint32_t)start, (uint32_t)parts[i].size, parts[i].count};
    memcpy(entry_at, &entry, sizeof(entry));
    entry_at += sizeof(entry);
    memcpy(bytes + start, parts[i].data, parts[i].size);
    start += (parts[i].size + 7) / 8 * 8;
  }
  return (spfx_bytes){bytes, size};
}

static spfx_bytes write_payload(const sct_build *build, const spfx_script_declaration *declaration,
                                spfx_bytes code, bas_arena *arena) {
  text_table texts = {.allocator = arena->allocator};
  bas_map_init(&texts.offsets, arena->allocator);
  BAS_PUSH(arena->allocator, &texts.bytes, 0);

  spfx_script_info info = {build->source.id, add_text(&texts, build->source.path), declaration->order};
  uint32_t field_count = (uint32_t)declaration->field_count, choice_count = 0, choice = 0;
  for (uint32_t i = 0; i < field_count; i++) choice_count += (uint32_t)declaration->fields[i].choice_count;
  spfx_script_field *fields = BAS_ARENA_ARRAY(arena, spfx_script_field, field_count);
  uint32_t *choices = BAS_ARENA_ARRAY(arena, uint32_t, choice_count);
  for (uint32_t i = 0; i < field_count; i++) {
    const spfx_script_declared_field *from = &declaration->fields[i];
    fields[i] = stored_field(from);
    fields[i].name = add_text(&texts, from->name);
    fields[i].was = add_text(&texts, from->was);
    for (size_t k = 0; k < build->id_count && !from->was; k++) {
      if (strcmp(build->ids[k].field, from->name)) continue;
      char id[SPFX_ID_TEXT_SIZE], marker[sizeof(SCR_FIELD_ID_PREFIX) + SPFX_ID_TEXT_SIZE];
      spfx_id_format(build->ids[k].id, id);
      snprintf(marker, sizeof(marker), "%s%s", SCR_FIELD_ID_PREFIX, id);
      fields[i].was = add_text(&texts, marker);
    }
    fields[i].text = add_text(&texts, from->text);
    fields[i].asset_kind = add_text(&texts, from->asset_kind);
    if (!from->choice_count) continue;
    fields[i].first_choice = choice;
    fields[i].choice_count = (uint32_t)from->choice_count;
    for (size_t k = 0; k < from->choice_count; k++) choices[choice++] = add_text(&texts, from->choices[k]);
  }
  uint32_t need_count = (uint32_t)declaration->need_count;
  uint32_t *needs = BAS_ARENA_ARRAY(arena, uint32_t, need_count);
  for (uint32_t i = 0; i < need_count; i++) needs[i] = add_text(&texts, declaration->needs[i]);

  uint32_t line_count = (uint32_t)build->line_count;
  spfx_script_line *lines = BAS_ARENA_ARRAY(arena, spfx_script_line, line_count);
  for (uint32_t i = 0; i < line_count; i++) {
    lines[i] = (spfx_script_line){.row = build->lines[i].row, .block = build->lines[i].block};
    // Damaged text would make the whole payload unreadable. A label is only a help, so it's dropped.
    if (!build->strip && bas_utf8_valid(bas_str(build->lines[i].label)))
      lines[i].label = add_text(&texts, build->lines[i].label);
  }

  const payload_part parts[] = {
      {SPFX_SCRIPT_INFO, 1, &info, sizeof(info)},
      {SPFX_SCRIPT_FIELDS, field_count, fields, field_count * sizeof(fields[0])},
      {SPFX_SCRIPT_CHOICES, choice_count, choices, choice_count * sizeof(choices[0])},
      {SPFX_SCRIPT_NEEDS, need_count, needs, need_count * sizeof(needs[0])},
      {SPFX_SCRIPT_LINES, line_count, lines, line_count * sizeof(lines[0])},
      {SPFX_SCRIPT_STRINGS, 0, texts.bytes.items, (size_t)texts.bytes.count},
      {SPFX_SCRIPT_CODE, 0, code.ptr, code.len},
  };
  spfx_bytes payload = join(build, parts, BAS_COUNT(parts));
  bas_map_free(&texts.offsets);
  BAS_ARRAY_FREE(arena->allocator, &texts.bytes);
  return payload;
}

spfx_bytes sct_build_payload(const sct_build *build) {
  if (build->line_count > (build->sheet ? SPFX_SCRIPT_MAX_LINES : 0)) {
    refuse(&build->source, build->diag, "script.too-large", "Split the sheet in two.",
           "This sheet is too long.");
    return (spfx_bytes){0};
  }
  bas_arena arena;
  bas_arena_init(&arena, build->allocator, 0);
  spfx_script_declaration declaration;
  spfx_bytes code, payload = {0};
  if (sct_read(&build->source, &build->names, &arena, build->diag, &declaration, &code, build->strip) &&
      fits(&build->source, &declaration, build->diag))
    payload = write_payload(build, &declaration, code, &arena);
  bas_arena_free(&arena);
  return payload;
}

// ---- The component type ----

spfx_type spfx_script_declare_type(const spfx_script_env *env, spfx_id script, spfx_registry *registry) {
  const sct_file *file = sct_env_file(env, script);
  if (!file || !file->declared) return 0;
  // The runtime makes the type from a payload. Going the same way gives the same type; only the code is
  // missing here, and the payload never leaves this function.
  bas_arena arena;
  bas_arena_init(&arena, env->allocator, 0);
  const sct_build build = {.source = file->source, .allocator = env->allocator, .diag = env->diag};
  static const uint8_t no_code[2] = {6, 0};
  spfx_bytes payload =
      write_payload(&build, &file->declaration, (spfx_bytes){no_code, sizeof(no_code)}, &arena);
  scr_blob blob;
  spfx_type type = scr_blob_open(payload, env->diag, &blob) ? scr_declare_type(&blob, registry) : 0;
  bas_free(env->allocator, (void *)payload.ptr, payload.len);
  bas_arena_free(&arena);
  return type;
}
