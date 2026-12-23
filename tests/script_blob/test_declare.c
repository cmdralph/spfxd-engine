// The component type a payload becomes.
#include "script_blob/payload.h"
#include "test.h"

static const payload_desc every_kind = {
    .id = ((uint64_t)4 << 55) | 31, // The digit 4, then zeros, then the last letter.
    .fields = {{.name = "speed", .was = "pace", .kind = SPFX_KIND_F64, .number = {6.5}},
               {.name = "lives", .kind = SPFX_KIND_I32, .number = {-3}},
               {.name = "open", .kind = SPFX_KIND_BOOL, .flags = SPFX_FIELD_NO_SAVE, .number = {1}},
               {.name = "home", .kind = SPFX_KIND_VEC3, .number = {1, 2, 3}},
               {.name = "tint", .kind = SPFX_KIND_COLOR, .number = {1, 0.5, 0, 1}},
               {.name = "title", .kind = SPFX_KIND_STRING, .capacity = 7, .text = "hello"},
               {.name = "mood", .kind = SPFX_KIND_ENUM, .choices = {"idle", "walk"}, .number = {1}},
               {.name = "target", .kind = SPFX_KIND_ENTITY},
               {.name = "icon", .kind = SPFX_KIND_ASSET, .asset_kind = "image", .asset = {77}}},
};

static const spfx_field_info *field_named(const spfx_type_info *type, const char *name) {
  for (uint32_t i = 0; i < type->field_count; i++)
    if (!strcmp(type->fields[i].name, name)) return &type->fields[i];
  test_fail(__FILE__, __LINE__, "no field \"%s\"", name);
  return &type->fields[0];
}

static const void *default_of(const spfx_type_info *type, const char *name) {
  return (const uint8_t *)type->defaults + field_named(type, name)->offset;
}

TEST(declare_every_kind) {
  spfx_bytes payload = payload_build(&every_kind);
  scr_blob blob;
  CHECK(scr_blob_open(payload, (spfx_diag_sink){0}, &blob));
  spfx_registry *registry = spfx_registry_create((spfx_allocator){0}, (spfx_diag_sink){0});
  spfx_type id = scr_declare_type(&blob, registry);
  free((void *)payload.ptr); // The registry has copies.

  const spfx_type_info *type = spfx_registry_type(registry, id);
  CHECK(type != NULL);
  if (type) {
    CHECK_STR(type->name, "script:40000000000z");
    CHECK_INT(type->field_count, 12);
    CHECK_STR(type->fields[0].name, "source");
    CHECK_STR(type->fields[2].name, "started");
    CHECK_INT(field_named(type, "started")->offset, offsetof(scr_base, started));
    CHECK_INT(((const scr_base *)type->defaults)->source.value, every_kind.id);
    CHECK_STR(field_named(type, "speed")->was[0], "pace");
    CHECK_INT(field_named(type, "open")->flags, SPFX_FIELD_NO_SAVE);
    CHECK_STR(field_named(type, "icon")->asset, "image");
    CHECK_STR(field_named(type, "mood")->values[1].name, "walk");
    double speed;
    memcpy(&speed, default_of(type, "speed"), sizeof(speed));
    CHECK_NEAR(speed, 6.5, 0);
    int32_t lives;
    memcpy(&lives, default_of(type, "lives"), sizeof(lives));
    CHECK_INT(lives, -3);
    CHECK_INT(*(const uint8_t *)default_of(type, "open"), 1);
    CHECK_INT(*(const uint8_t *)default_of(type, "mood"), 1);
    CHECK_STR((const char *)default_of(type, "title"), "hello");
    float parts[4];
    memcpy(parts, default_of(type, "home"), 12);
    CHECK_NEAR(parts[2], 3, 0);
    memcpy(parts, default_of(type, "tint"), 16);
    CHECK_NEAR(parts[1], 0.5, 0);
    spfx_id icon;
    memcpy(&icon, default_of(type, "icon"), sizeof(icon));
    CHECK_INT(icon.value, 77);
  }
  spfx_registry_destroy(registry);
}

TEST(declare_a_script_without_fields) {
  spfx_bytes payload = payload_build(&(payload_desc){.id = 9});
  scr_blob blob;
  CHECK(scr_blob_open(payload, (spfx_diag_sink){0}, &blob));
  spfx_registry *registry = spfx_registry_create((spfx_allocator){0}, (spfx_diag_sink){0});
  const spfx_type_info *type = spfx_registry_type(registry, scr_declare_type(&blob, registry));
  CHECK(type && type->field_count == 3 && type->size == sizeof(scr_base));
  spfx_registry_destroy(registry);
  free((void *)payload.ptr);
}
