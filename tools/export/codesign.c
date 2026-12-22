#include "export/codesign.h"

#include "export/macho.h"
#include "export/macho_sign.h"
#include "tools.h"

// The numbers inside a signature are big-endian, unlike the rest of the file.
#define MAGIC_REQUIREMENTS     0xfade0c01u
#define MAGIC_CODE_DIRECTORY   0xfade0c02u
#define MAGIC_SUPER_BLOB       0xfade0cc0u
#define MAGIC_CMS_WRAPPER      0xfade0b01u
#define MAGIC_ENTITLEMENTS     0xfade7171u
#define MAGIC_ENTITLEMENTS_DER 0xfade7172u

enum {
  // Where a blob belongs. All but the first and last also have a hash of that number in the code directory.
  SLOT_CODE_DIRECTORY = 0,
  SLOT_INFO_PLIST = 1,
  SLOT_REQUIREMENTS = 2,
  SLOT_RESOURCES = 3,
  SLOT_ENTITLEMENTS = 5,
  SLOT_ENTITLEMENTS_DER = 7,
  SLOT_CMS = 0x10000,
  MAX_SLOTS = 7,

  BLOB_HEADER_SIZE = 8,
  DIRECTORY_HEADER_SIZE = 88,
  DIRECTORY_VERSION = 0x20400, // The first version with the fields for the program's segment.
  FLAG_ADHOC = 2,
  HASH_SHA256 = 2,
  HASH_SIZE = 32,
};

typedef struct blob {
  uint32_t slot, magic;
  spfx_bytes body;
} blob;

// What is the same for the program of every processor.
typedef struct sign_parts {
  spfx_str identifier;
  tls_sha256 slots[MAX_SLOTS + 1]; // By slot number. Unused ones are zero.
  uint32_t slot_count;
  uint64_t exec_flags;
  blob blobs[4]; // Everything but the code directory.
  int blob_count;
} sign_parts;

typedef struct slice_plan {
  exp_macho macho;
  uint32_t page_shift, page_count;
  uint32_t signature_offset;
  uint32_t directory_size, blob_size, signature_size; // Each contains the one before. The last has padding.
  uint64_t file_offset, file_size;                    // In the output.
} slice_plan;

static uint8_t *put_blob_header(uint8_t *p, uint32_t magic, size_t body_size) {
  exp_put_be32(p, magic);
  exp_put_be32(p + 4, (uint32_t)(BLOB_HEADER_SIZE + body_size));
  return p + BLOB_HEADER_SIZE;
}

static void add_blob(sign_parts *parts, uint32_t slot, uint32_t magic, spfx_bytes body, bas_arena *arena) {
  parts->blobs[parts->blob_count++] = (blob){slot, magic, body};
  if (slot > MAX_SLOTS) return;
  uint8_t *whole = bas_arena_alloc(arena, BLOB_HEADER_SIZE + body.len);
  uint8_t *at = put_blob_header(whole, magic, body.len);
  if (body.len) memcpy(at, body.ptr, body.len);
  parts->slots[slot] = tls_sha256_of(whole, BLOB_HEADER_SIZE + body.len);
  parts->slot_count = BAS_MAX(parts->slot_count, slot);
}

static bool make_plan(const exp_macho_slice *slice, const sign_parts *parts, spfx_diag_sink diag,
                      slice_plan *out) {
  if (!exp_macho_parse(slice, diag, &out->macho)) return false;
  uint64_t offset = exp_align(out->macho.code_size, 16);
  out->page_shift = out->macho.cpu_type == EXP_CPU_ARM64 ? 14 : 12;
  uint64_t pages = exp_align(offset, 1ull << out->page_shift) >> out->page_shift;
  uint64_t directory =
      DIRECTORY_HEADER_SIZE + parts->identifier.len + 1 + HASH_SIZE * (parts->slot_count + pages);
  uint64_t size = 12 + 8 * ((uint64_t)parts->blob_count + 1) + directory;
  for (int i = 0; i < parts->blob_count; i++) size += BLOB_HEADER_SIZE + parts->blobs[i].body.len;
  uint64_t end = offset + exp_align(size, 16);
  if (end > UINT32_MAX) {
    bas_report(diag,
               (spfx_diag){.code = "export.sign-unsupported-program", .hint = "Move data into Resources."},
               "The macOS program is too large to sign: with its signature it would pass 4 GB.");
    return false;
  }
  out->page_count = (uint32_t)pages;
  out->signature_offset = (uint32_t)offset;
  out->directory_size = (uint32_t)directory;
  out->blob_size = (uint32_t)size;
  out->signature_size = (uint32_t)(end - offset);
  out->file_size = end;
  return true;
}

// Everything before the signature must be final, because this hashes it.
static void write_directory(uint8_t *p, const uint8_t *image, const slice_plan *plan,
                            const sign_parts *parts) {
  uint32_t identifier_size = (uint32_t)parts->identifier.len + 1;
  uint32_t hashes = DIRECTORY_HEADER_SIZE + identifier_size + HASH_SIZE * parts->slot_count;
  memset(p, 0, DIRECTORY_HEADER_SIZE + identifier_size);
  put_blob_header(p, MAGIC_CODE_DIRECTORY, plan->directory_size - BLOB_HEADER_SIZE);
  exp_put_be32(p + 8, DIRECTORY_VERSION);
  exp_put_be32(p + 12, FLAG_ADHOC);
  exp_put_be32(p + 16, hashes);
  exp_put_be32(p + 20, DIRECTORY_HEADER_SIZE);
  exp_put_be32(p + 24, parts->slot_count);
  exp_put_be32(p + 28, plan->page_count);
  exp_put_be32(p + 32, plan->signature_offset);
  p[36] = HASH_SIZE;
  p[37] = HASH_SHA256;
  p[39] = (uint8_t)plan->page_shift;
  exp_put_be64(p + 64, plan->macho.text_offset);
  exp_put_be64(p + 72, plan->macho.text_size);
  exp_put_be64(p + 80, parts->exec_flags);
  memcpy(p + DIRECTORY_HEADER_SIZE, parts->identifier.ptr, parts->identifier.len);

  // The numbered slots come before the pages, counting backwards.
  for (uint32_t slot = 1; slot <= parts->slot_count; slot++)
    memcpy(p + hashes - (size_t)slot * HASH_SIZE, parts->slots[slot].bytes, HASH_SIZE);
  for (uint32_t i = 0; i < plan->page_count; i++) {
    size_t start = (size_t)i << plan->page_shift;
    size_t size = BAS_MIN((size_t)1 << plan->page_shift, plan->signature_offset - start);
    tls_sha256 hash = tls_sha256_of(image + start, size);
    memcpy(p + hashes + (size_t)i * HASH_SIZE, hash.bytes, HASH_SIZE);
  }
}

// The image is cleared memory of the planned size.
static void write_slice(uint8_t *image, const exp_macho_slice *slice, const slice_plan *plan,
                        const sign_parts *parts) {
  memcpy(image, slice->data.ptr, (size_t)plan->macho.code_size);
  exp_macho_set_signature(image, &plan->macho, plan->signature_offset, plan->signature_size);

  uint8_t *signature = image + plan->signature_offset;
  exp_put_be32(signature, MAGIC_SUPER_BLOB);
  exp_put_be32(signature + 4, plan->blob_size);
  exp_put_be32(signature + 8, (uint32_t)parts->blob_count + 1);
  uint8_t *entry = signature + 12;
  uint32_t at = 12 + 8 * ((uint32_t)parts->blob_count + 1);
  exp_put_be32(entry, SLOT_CODE_DIRECTORY);
  exp_put_be32(entry + 4, at);
  write_directory(signature + at, image, plan, parts);
  at += plan->directory_size;
  for (int i = 0; i < parts->blob_count; i++) {
    const blob *b = &parts->blobs[i];
    entry += 8;
    exp_put_be32(entry, b->slot);
    exp_put_be32(entry + 4, at);
    uint8_t *body = put_blob_header(signature + at, b->magic, b->body.len);
    if (b->body.len) memcpy(body, b->body.ptr, b->body.len);
    at += BLOB_HEADER_SIZE + (uint32_t)b->body.len;
  }
}

static bool sign_program(const exp_sign_desc *desc, const sign_parts *parts, spfx_allocator a,
                         exp_sign_result *out) {
  exp_macho_slices slices;
  if (!exp_macho_split(desc->executable, desc->diag, &slices)) return false;
  slice_plan plans[EXP_MACHO_MAX_SLICES];
  uint64_t size = slices.universal ? 8 + 20 * (uint64_t)slices.count : 0;
  for (int i = 0; i < slices.count; i++) {
    if (!make_plan(&slices.items[i], parts, desc->diag, &plans[i])) return false;
    if (slices.universal) {
      slices.items[i].align_shift = BAS_MAX(slices.items[i].align_shift, (uint32_t)EXP_MACHO_PAGE_SHIFT);
      size = exp_align(size, 1ull << slices.items[i].align_shift);
    }
    plans[i].file_offset = size;
    size += plans[i].file_size;
  }
  if (size > UINT32_MAX) {
    bas_report(desc->diag,
               (spfx_diag){.code = "export.sign-unsupported-program", .hint = "Move data into Resources."},
               "The macOS program is too large to sign: with its signature it would pass 4 GB.");
    return false;
  }

  uint8_t *file = bas_alloc_zero(a, (size_t)size);
  if (slices.universal) memcpy(file, desc->executable.ptr, 8);
  for (int i = 0; i < slices.count; i++) {
    const exp_macho_slice *slice = &slices.items[i];
    if (slices.universal) {
      uint8_t *entry = file + 8 + 20 * i;
      exp_put_be32(entry, slice->cpu_type);
      exp_put_be32(entry + 4, slice->cpu_subtype);
      exp_put_be32(entry + 8, (uint32_t)plans[i].file_offset);
      exp_put_be32(entry + 12, (uint32_t)plans[i].file_size);
      exp_put_be32(entry + 16, slice->align_shift);
    }
    write_slice(file + plans[i].file_offset, slice, &plans[i], parts);
  }
  out->executable = file;
  out->executable_size = (size_t)size;
  return true;
}

static bool check_desc(const exp_sign_desc *desc) {
  size_t length = desc->identifier ? strlen(desc->identifier) : 0;
  bool valid = length > 0 && length <= 255;
  for (size_t i = 0; valid && i < length; i++) {
    char c = desc->identifier[i];
    valid = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' ||
            c == '-' || c == '_';
  }
  if (!valid) {
    bas_report(
        desc->diag,
        (spfx_diag){.code = "export.sign-bad-identifier",
                    .hint = "Use letters, digits, dots and hyphens, such as com.example.lantern."},
        "The game's bundle identifier is missing, too long or contains characters macOS doesn't allow.");
    return false;
  }
  if (!desc->info_plist.len) {
    bas_report(desc->diag,
               (spfx_diag){.code = "export.sign-no-info-plist", .hint = "Every macOS app needs one."},
               "The app's Info.plist is missing or empty.");
    return false;
  }
  return true;
}

bool exp_codesign_adhoc(const exp_sign_desc *desc, exp_sign_result *out) {
  *out = (exp_sign_result){0};
  if (!check_desc(desc)) return false;
  exp_text resources;
  if (!exp_sign_resources(desc, &resources)) return false;

  spfx_allocator a = bas_allocator_or_default(desc->allocator);
  bas_arena arena;
  bas_arena_init(&arena, a, 0);
  sign_parts parts = {.identifier = bas_str(desc->identifier), .exec_flags = EXP_EXEC_MAIN_PROGRAM};
  parts.slots[SLOT_INFO_PLIST] = tls_sha256_of(desc->info_plist.ptr, desc->info_plist.len);
  parts.slots[SLOT_RESOURCES] = tls_sha256_of(resources.ptr, resources.len);
  parts.slot_count = SLOT_RESOURCES;
  static const uint8_t no_requirements[4] = {0}; // A count of zero.
  add_blob(&parts, SLOT_REQUIREMENTS, MAGIC_REQUIREMENTS, (spfx_bytes){no_requirements, 4}, &arena);
  bool ok = true;
  if (desc->entitlements) {
    spfx_str text = bas_str(desc->entitlements);
    spfx_bytes der;
    ok = exp_sign_entitlements(text, &arena, desc->diag, &der, &parts.exec_flags);
    if (ok) {
      add_blob(&parts, SLOT_ENTITLEMENTS, MAGIC_ENTITLEMENTS, (spfx_bytes){text.ptr, text.len}, &arena);
      add_blob(&parts, SLOT_ENTITLEMENTS_DER, MAGIC_ENTITLEMENTS_DER, der, &arena);
    }
  }
  add_blob(&parts, SLOT_CMS, MAGIC_CMS_WRAPPER, (spfx_bytes){0}, &arena);
  ok = ok && sign_program(desc, &parts, a, out);
  bas_arena_free(&arena);

  if (!ok) {
    exp_text_free(&resources);
    return false;
  }
  out->code_resources = bas_realloc(a, resources.ptr, resources.capacity, resources.len);
  out->code_resources_size = resources.len;
  return true;
}

void exp_sign_result_free(const exp_sign_desc *desc, exp_sign_result *result) {
  spfx_allocator a = bas_allocator_or_default(desc->allocator);
  bas_free(a, result->executable, result->executable_size);
  bas_free(a, result->code_resources, result->code_resources_size);
  *result = (exp_sign_result){0};
}
