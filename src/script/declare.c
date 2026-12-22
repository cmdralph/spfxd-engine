// Turns the fields a script declares into a component type. The loader and the tools both declare types with
// this, so a cooked scene always finds the type its script makes.
#include "script/script.h"

#include <spfx/script_component.h>

#include <stdio.h>

// The id as project files write it: twelve digits of 32 letters, the highest first.
void scr_type_name(spfx_id script, char out[SCR_TYPE_NAME_SIZE]) {
  static const char alphabet[] = "0123456789abcdefghjkmnpqrstvwxyz";
  int at = snprintf(out, SCR_TYPE_NAME_SIZE, "script:");
  for (int i = 11; i >= 0; i--) out[at++] = alphabet[script.value >> (5 * i) & 31];
  out[at] = 0;
}

static void write_default(const scr_blob *blob, const spfx_script_field *field, uint8_t *out) {
  const double *n = field->number;
  bool yes = n[0] != 0;
  int32_t whole = field->kind == SPFX_KIND_I32 ? (int32_t)n[0] : 0;
  uint8_t choice = field->kind == SPFX_KIND_ENUM ? (uint8_t)n[0] : 0;
  float parts[4];
  switch (field->kind) {
  case SPFX_KIND_BOOL: memcpy(out, &yes, sizeof(yes)); break;
  case SPFX_KIND_I32: memcpy(out, &whole, sizeof(whole)); break;
  case SPFX_KIND_F64: memcpy(out, n, sizeof(*n)); break;
  case SPFX_KIND_VEC3:
  case SPFX_KIND_COLOR:
    for (int i = 0; i < 4; i++) parts[i] = (float)n[i];
    memcpy(out, parts, scr_field_size(field));
    break;
  case SPFX_KIND_ENUM: *out = choice; break;
  case SPFX_KIND_STRING: {
    const char *text = scr_blob_string(blob, field->text);
    memcpy(out, text, strlen(text) + 1);
    break;
  }
  case SPFX_KIND_ASSET: memcpy(out, &field->asset, sizeof(field->asset)); break;
  default: break; // An entity starts as none.
  }
}

static spfx_field_info describe_field(bas_arena *arena, const scr_blob *blob,
                                      const spfx_script_field *field) {
  spfx_field_info info = {.name = scr_blob_string(blob, field->name),
                          .kind = (spfx_kind)field->kind,
                          .size = scr_field_size(field),
                          .count = 1,
                          .flags = field->flags};
  if (field->was) {
    const char **was = BAS_ARENA_ARRAY(arena, const char *, 2);
    was[0] = scr_blob_string(blob, field->was);
    info.was = was;
  }
  if (field->kind == SPFX_KIND_ASSET) info.asset = scr_blob_string(blob, field->asset_kind);
  if (field->kind == SPFX_KIND_ENUM) {
    spfx_value_info *values = BAS_ARENA_ARRAY(arena, spfx_value_info, field->choice_count);
    for (uint32_t i = 0; i < field->choice_count; i++)
      values[i] = (spfx_value_info){.name = scr_blob_choice(blob, field->first_choice + i), .value = i};
    info.values = values;
    info.value_count = field->choice_count;
  }
  return info;
}

spfx_type_info scr_describe_type(bas_arena *arena, const spfx_registry *registry, const scr_blob *blob) {
  const spfx_type_info *base = spfx_registry_type(registry, SPFX_TYPE_SCRIPT);
  spfx_field_info *fields = BAS_ARENA_ARRAY(arena, spfx_field_info, base->field_count + blob->field_count);
  memcpy(fields, base->fields, base->field_count * sizeof(*fields));
  uint8_t *defaults = bas_arena_alloc_zero(arena, SPFX_MAX_COMPONENT_SIZE);
  memcpy(defaults + offsetof(spfx_script, source), &blob->info.script, sizeof(spfx_id));

  uint32_t end = sizeof(scr_base);
  for (uint32_t i = 0; i < blob->field_count; i++) {
    spfx_script_field field = scr_blob_field(blob, i);
    uint32_t align = scr_field_align(&field);
    spfx_field_info *info = &fields[base->field_count + i];
    *info = describe_field(arena, blob, &field);
    info->offset = (end + align - 1) / align * align;
    end = info->offset + info->size;
    write_default(blob, &field, defaults + info->offset);
  }
  char *name = bas_arena_alloc(arena, SCR_TYPE_NAME_SIZE);
  scr_type_name(blob->info.script, name);
  return (spfx_type_info){.name = name,
                          .version = 1,
                          .size = (end + 7) / 8 * 8,
                          .align = 8,
                          .field_count = base->field_count + blob->field_count,
                          .fields = fields,
                          .defaults = defaults};
}

spfx_type scr_declare_type(const scr_blob *blob, spfx_registry *registry) {
  bas_arena arena;
  bas_arena_init(&arena, bas_allocator_or_default((spfx_allocator){0}), 16 << 10);
  spfx_type_info info = scr_describe_type(&arena, registry, blob);
  spfx_type type = spfx_registry_declare(registry, &info);
  bas_arena_free(&arena);
  return type;
}
