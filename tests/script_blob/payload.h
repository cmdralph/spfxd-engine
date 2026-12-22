// Builds script payloads for the script tests, one section after the other, the way the tools write them.
#ifndef TEST_SCRIPT_PAYLOAD_H
#define TEST_SCRIPT_PAYLOAD_H

#include "script/script.h"

#include <stdlib.h>

typedef struct payload_field {
  const char *name, *was;
  spfx_kind kind;
  uint32_t flags;
  uint16_t capacity;      // STRING; 0: 128
  const char *choices[8]; // ENUM
  const char *asset_kind; // ASSET
  double number[4];
  spfx_id asset;
  const char *text;
} payload_field;

typedef struct payload_desc {
  uint64_t id;
  const char *path; // NULL: "scripts/test.luau"
  int32_t order;
  bool sheet;
  spfx_bytes code; // Empty: two bytes that only look like code.
  payload_field fields[24];
  const char *needs[8];
  const spfx_script_line *lines; // `label` is ignored; every line gets `label` below.
  uint32_t line_count;
  const char *label;
} payload_desc;

typedef struct payload_text {
  char bytes[8192];
  uint32_t size;
} payload_text;

static inline uint32_t payload_string(payload_text *text, const char *string) {
  if (!string || !string[0]) return 0;
  size_t size = strlen(string) + 1;
  if (text->size + size > sizeof(text->bytes)) abort();
  uint32_t offset = text->size;
  memcpy(text->bytes + offset, string, size);
  text->size += (uint32_t)size;
  return offset;
}

// The payload in a heap block of exactly its size. Free the pointer with free().
static inline spfx_bytes payload_build(const payload_desc *desc) {
  payload_text *text = calloc(1, sizeof(*text));
  if (!text) abort();
  text->size = 1;
  spfx_script_info info = {
      {desc->id}, payload_string(text, desc->path ? desc->path : "scripts/test.luau"), desc->order};
  spfx_script_field fields[BAS_COUNT(desc->fields)] = {{0}};
  uint32_t choices[BAS_COUNT(desc->fields) * 8], needs[8];
  uint32_t field_count = 0, choice_count = 0, need_count = 0;
  for (; field_count < BAS_COUNT(desc->fields) && desc->fields[field_count].name; field_count++) {
    const payload_field *from = &desc->fields[field_count];
    spfx_script_field *to = &fields[field_count];
    to->name = payload_string(text, from->name);
    to->was = payload_string(text, from->was);
    to->kind = (uint8_t)from->kind;
    to->flags = (uint8_t)from->flags;
    memcpy(to->number, from->number, sizeof(to->number));
    to->asset = from->asset;
    to->asset_kind = payload_string(text, from->asset_kind);
    if (from->kind == SPFX_KIND_STRING) {
      to->capacity = from->capacity ? from->capacity : 128;
      to->text = payload_string(text, from->text);
    }
    if (from->kind == SPFX_KIND_ENUM) {
      to->first_choice = choice_count;
      for (int i = 0; i < 8 && from->choices[i]; i++) {
        choices[choice_count++] = payload_string(text, from->choices[i]);
        to->choice_count++;
      }
    }
  }
  for (; need_count < 8 && desc->needs[need_count]; need_count++)
    needs[need_count] = payload_string(text, desc->needs[need_count]);
  spfx_script_line *lines = calloc(desc->line_count + 1, sizeof(*lines));
  if (!lines) abort();
  uint32_t label = payload_string(text, desc->label);
  for (uint32_t i = 0; i < desc->line_count; i++) {
    lines[i] = desc->lines[i];
    lines[i].label = label;
  }
  static const uint8_t no_code[2] = {6, 0};
  spfx_bytes code = desc->code.len ? desc->code : (spfx_bytes){no_code, sizeof(no_code)};

  struct {
    uint32_t kind, count;
    const void *data;
    size_t size;
  } parts[] = {
      {SPFX_SCRIPT_STRINGS, 0, text->bytes, text->size},
      {SPFX_SCRIPT_INFO, 1, &info, sizeof(info)},
      {SPFX_SCRIPT_CODE, 0, code.ptr, code.len},
      {SPFX_SCRIPT_FIELDS, field_count, fields, field_count * sizeof(fields[0])},
      {SPFX_SCRIPT_CHOICES, choice_count, choices, choice_count * sizeof(choices[0])},
      {SPFX_SCRIPT_NEEDS, need_count, needs, need_count * sizeof(needs[0])},
      {SPFX_SCRIPT_LINES, desc->line_count, lines, desc->line_count * sizeof(lines[0])},
  };
  size_t at = sizeof(spfx_script_header) + sizeof(spfx_script_entry) * BAS_COUNT(parts), size = at;
  for (int i = 0; i < BAS_COUNT(parts); i++) size += parts[i].size;
  uint8_t *bytes = malloc(size);
  if (!bytes) abort();
  spfx_script_header header = {SPFX_SCRIPT_MAGIC, SPFX_SCRIPT_VERSION, desc->sheet ? SPFX_SCRIPT_IS_SHEET : 0,
                               (uint32_t)size, BAS_COUNT(parts)};
  memcpy(bytes, &header, sizeof(header));
  for (int i = 0; i < BAS_COUNT(parts); i++) {
    spfx_script_entry entry = {parts[i].kind, (uint32_t)at, (uint32_t)parts[i].size, parts[i].count};
    memcpy(bytes + sizeof(header) + (size_t)i * sizeof(entry), &entry, sizeof(entry));
    if (parts[i].size) memcpy(bytes + at, parts[i].data, parts[i].size);
    at += parts[i].size;
  }
  free(lines);
  free(text);
  return (spfx_bytes){bytes, size};
}

#endif
