#include "export/macho.h"

#define MAGIC_32           0xfeedfaceu
#define MAGIC_64           0xfeedfacfu
#define MAGIC_UNIVERSAL    0xcafebabeu
#define MAGIC_UNIVERSAL_64 0xcafebabfu

enum {
  HEADER_SIZE = 32,
  UNIVERSAL_HEADER_SIZE = 8,
  UNIVERSAL_ENTRY_SIZE = 20,
  FILE_TYPE_PROGRAM = 2,
  COMMAND_SEGMENT = 0x19,
  COMMAND_SIGNATURE = 0x1d,
  SEGMENT_SIZE = 72,
  SECTION_SIZE = 80,
  SIGNATURE_COMMAND_SIZE = 16,
  // Java's compiled classes start like universal files. Their version number, 45 or more, is where the count
  // goes.
  JAVA_FIRST_VERSION = 45,
};

static const char *const DAMAGED_HINT = "Use a fresh copy of the program, or build it again.";

static bool damaged(spfx_diag_sink diag, const char *what) {
  bas_report(diag, (spfx_diag){.code = "export.sign-damaged-program", .hint = DAMAGED_HINT},
             "The macOS program is damaged: %s.", what);
  return false;
}

static bool unsupported(spfx_diag_sink diag, const char *what, const char *hint) {
  bas_report(diag, (spfx_diag){.code = "export.sign-unsupported-program", .hint = hint},
             "The macOS program can't be signed: %s.", what);
  return false;
}

// Whether a range lies inside size bytes. Can't overflow.
static bool inside(uint64_t offset, uint64_t length, uint64_t size) {
  return offset <= size && length <= size - offset;
}

bool exp_macho_is(spfx_bytes data) {
  if (data.len < 4) return false;
  const uint8_t *p = data.ptr;
  uint32_t le = exp_le32(p), be = exp_be32(p);
  if (le == MAGIC_32 || le == MAGIC_64 || be == MAGIC_32 || be == MAGIC_64) return true;
  if (be != MAGIC_UNIVERSAL && be != MAGIC_UNIVERSAL_64) return false;
  return data.len >= UNIVERSAL_HEADER_SIZE && exp_be32(p + 4) < JAVA_FIRST_VERSION;
}

static bool split_universal(spfx_bytes data, spfx_diag_sink diag, exp_macho_slices *out) {
  const uint8_t *p = data.ptr;
  if (data.len < UNIVERSAL_HEADER_SIZE) return damaged(diag, "it ends inside its header");
  uint32_t count = exp_be32(p + 4);
  if (count == 0) return damaged(diag, "it contains no code for any processor");
  if (count > EXP_MACHO_MAX_SLICES) return damaged(diag, "it claims to support too many processors");
  uint64_t table_end = UNIVERSAL_HEADER_SIZE + (uint64_t)count * UNIVERSAL_ENTRY_SIZE;
  if (table_end > data.len) return damaged(diag, "it ends inside its list of processors");

  out->universal = true;
  for (uint32_t i = 0; i < count; i++) {
    const uint8_t *entry = p + UNIVERSAL_HEADER_SIZE + (size_t)i * UNIVERSAL_ENTRY_SIZE;
    uint32_t offset = exp_be32(entry + 8), size = exp_be32(entry + 12), align = exp_be32(entry + 16);
    if (offset < table_end || !inside(offset, size, data.len))
      return damaged(diag, "the code for one of its processors lies outside the file");
    if (align > 15) return damaged(diag, "the code for one of its processors has an impossible alignment");
    for (uint32_t k = 0; k < i; k++) {
      const uint8_t *other = p + UNIVERSAL_HEADER_SIZE + (size_t)k * UNIVERSAL_ENTRY_SIZE;
      uint64_t other_start = exp_be32(other + 8), other_end = other_start + exp_be32(other + 12);
      if (offset < other_end && other_start < (uint64_t)offset + size)
        return damaged(diag, "the code for two of its processors overlaps");
    }
    out->items[out->count++] =
        (exp_macho_slice){exp_be32(entry), exp_be32(entry + 4), align, {p + offset, size}};
  }
  return true;
}

bool exp_macho_split(spfx_bytes data, spfx_diag_sink diag, exp_macho_slices *out) {
  *out = (exp_macho_slices){0};
  if (data.len < 4) return damaged(diag, "it's empty or almost empty");
  // Mach-O stores file positions in 32 bits.
  if (data.len > UINT32_MAX) return unsupported(diag, "it's larger than 4 GB", "Move data into Resources.");
  uint32_t be = exp_be32(data.ptr);
  if (be == MAGIC_UNIVERSAL) return split_universal(data, diag, out);
  if (be == MAGIC_UNIVERSAL_64)
    return unsupported(diag, "it uses the rare 64-bit universal format",
                       "Build the universal program again without lipo's -fat64 option.");
  const uint8_t *p = data.ptr;
  out->count = 1;
  out->items[0].data = data;
  if (data.len >= HEADER_SIZE) {
    out->items[0].cpu_type = exp_le32(p + 4);
    out->items[0].cpu_subtype = exp_le32(p + 8);
  }
  return true;
}

// What walking the load commands collects besides the result.
typedef struct scan {
  const uint8_t *p;
  uint64_t size;
  uint64_t first_content; // The lowest file offset holding code or data, which limits the load commands.
  uint64_t highest_address;
  uint64_t linkedit_size, linkedit_address;
  uint64_t signature_offset, signature_size;
  bool has_text;
} scan;

static bool scan_segment(scan *s, uint32_t at, uint32_t command_size, spfx_diag_sink diag, exp_macho *out) {
  const uint8_t *c = s->p + at;
  if (command_size < SEGMENT_SIZE) return damaged(diag, "a segment's description is too short");
  uint32_t section_count = exp_le32(c + 64);
  if (section_count > (command_size - SEGMENT_SIZE) / SECTION_SIZE)
    return damaged(diag, "a segment lists more sections than it has room for");
  uint64_t address = exp_le64(c + 24), memory = exp_le64(c + 32);
  uint64_t offset = exp_le64(c + 40), size = exp_le64(c + 48);
  if (!inside(offset, size, s->size)) return damaged(diag, "a segment lies outside the file");
  if (memory > UINT64_MAX - address) return damaged(diag, "a segment has an impossible address");
  if (offset && size) s->first_content = BAS_MIN(s->first_content, offset);

  for (uint32_t i = 0; i < section_count; i++) {
    const uint8_t *section = c + SEGMENT_SIZE + (size_t)i * SECTION_SIZE;
    uint8_t type = section[64];
    bool no_data = type == 0x01 || type == 0x0c || type == 0x12; // Zero-filled, so not stored in the file.
    if (!no_data && exp_le64(section + 40))
      s->first_content = BAS_MIN(s->first_content, exp_le32(section + 48));
  }

  if (!memcmp(c + 8, "__LINKEDIT\0\0\0\0\0\0", 16)) {
    if (out->linkedit_command) return damaged(diag, "it has two __LINKEDIT segments");
    out->linkedit_command = at;
    out->linkedit_offset = offset;
    s->linkedit_size = size;
    s->linkedit_address = address;
    return true;
  }
  if (!memcmp(c + 8, "__TEXT\0\0\0\0\0\0\0\0\0\0", 16)) {
    if (s->has_text) return damaged(diag, "it has two __TEXT segments");
    if (offset != 0) return damaged(diag, "its __TEXT segment doesn't start at the beginning");
    s->has_text = true;
    out->text_offset = offset;
    out->text_size = size;
  }
  s->highest_address = BAS_MAX(s->highest_address, address + memory);
  return true;
}

static bool scan_commands(scan *s, spfx_diag_sink diag, exp_macho *out) {
  uint32_t count = exp_le32(s->p + 16), size = exp_le32(s->p + 20);
  if (!inside(HEADER_SIZE, size, s->size))
    return damaged(diag, "its load commands run past the end of the file");
  uint32_t at = HEADER_SIZE, end = HEADER_SIZE + size;
  for (uint32_t i = 0; i < count; i++) {
    if (end - at < 8) return damaged(diag, "it has fewer load commands than it claims");
    uint32_t command = exp_le32(s->p + at), command_size = exp_le32(s->p + at + 4);
    if (command_size < 8 || command_size % 8 || command_size > end - at)
      return damaged(diag, "a load command has an impossible size");
    if (command == COMMAND_SEGMENT) {
      if (!scan_segment(s, at, command_size, diag, out)) return false;
    } else if (command == COMMAND_SIGNATURE) {
      if (command_size != SIGNATURE_COMMAND_SIZE)
        return damaged(diag, "its signature command has the wrong size");
      if (out->signature_command) return damaged(diag, "it has two signatures");
      out->signature_command = at;
      s->signature_offset = exp_le32(s->p + at + 8);
      s->signature_size = exp_le32(s->p + at + 12);
    }
    at += command_size;
  }
  if (at != end) return damaged(diag, "it has more load commands than it claims");
  out->commands_end = end;
  return true;
}

// Whether 16 unused bytes follow the load commands.
static bool has_room(const scan *s, const exp_macho *macho) {
  if ((uint64_t)macho->commands_end + SIGNATURE_COMMAND_SIZE > s->first_content) return false;
  for (int i = 0; i < SIGNATURE_COMMAND_SIZE; i++)
    if (s->p[macho->commands_end + (uint32_t)i]) return false;
  return true;
}

bool exp_macho_parse(const exp_macho_slice *slice, spfx_diag_sink diag, exp_macho *out) {
  *out = (exp_macho){0};
  scan s = {.p = slice->data.ptr, .size = slice->data.len, .first_content = slice->data.len};
  if (!exp_macho_is(slice->data))
    return unsupported(diag, "it isn't a macOS program file", "Choose a program built for macOS.");
  if (s.size < HEADER_SIZE) return damaged(diag, "it ends inside its header");
  uint32_t magic = exp_le32(s.p);
  if (magic == MAGIC_32 || exp_be32(s.p) == MAGIC_32 || exp_be32(s.p) == MAGIC_64)
    return unsupported(diag, "it's for a processor that current macOS doesn't run",
                       "Build it for arm64, for x86_64, or for both.");
  if (magic != MAGIC_64) return damaged(diag, "it has one universal file inside another");
  out->cpu_type = exp_le32(s.p + 4);
  if (out->cpu_type != slice->cpu_type)
    return damaged(diag, "its list of processors doesn't match the code inside");
  if (out->cpu_type != EXP_CPU_ARM64 && out->cpu_type != EXP_CPU_X86_64)
    return unsupported(diag, "it's for a processor that current macOS doesn't run",
                       "Build it for arm64, for x86_64, or for both.");
  if (exp_le32(s.p + 12) != FILE_TYPE_PROGRAM)
    return unsupported(diag, "it's a library or another kind of code, not a program",
                       "Choose the file that starts the game.");
  if (!scan_commands(&s, diag, out)) return false;

  if (!s.has_text) return damaged(diag, "it has no __TEXT segment");
  if (!out->linkedit_command) return damaged(diag, "it has no __LINKEDIT segment to hold a signature");
  if (out->linkedit_offset + s.linkedit_size != s.size)
    return unsupported(diag, "something was added after its end",
                       "Keep game data in Resources, not in the program.");
  if (s.linkedit_address < s.highest_address)
    return unsupported(diag, "its __LINKEDIT segment isn't the last one in memory, so it can't grow",
                       "Link it with Apple's or LLVM's linker.");
  if (s.linkedit_address > UINT64_MAX - ((uint64_t)UINT32_MAX + (1u << EXP_MACHO_PAGE_SHIFT)))
    return damaged(diag, "a segment has an impossible address");

  out->code_size = s.size;
  if (out->signature_command) {
    if (s.signature_offset < out->linkedit_offset || s.signature_offset < out->commands_end ||
        s.signature_offset + s.signature_size != s.size)
      return damaged(diag, "its old signature isn't at its end");
    out->code_size = s.signature_offset;
  } else if (!has_room(&s, out)) {
    bas_report(diag,
               (spfx_diag){.code = "export.sign-no-room",
                           .hint = "Link the program again with the option -Wl,-headerpad,0x1000."},
               "The macOS program has no room in its header for a signature.");
    return false;
  }
  return true;
}

void exp_macho_set_signature(uint8_t *image, const exp_macho *macho, uint32_t offset, uint32_t size) {
  uint32_t at = macho->signature_command;
  if (!at) {
    at = macho->commands_end;
    exp_put_le32(image + at, COMMAND_SIGNATURE);
    exp_put_le32(image + at + 4, SIGNATURE_COMMAND_SIZE);
    exp_put_le32(image + 16, exp_le32(image + 16) + 1);
    exp_put_le32(image + 20, exp_le32(image + 20) + SIGNATURE_COMMAND_SIZE);
  }
  exp_put_le32(image + at + 8, offset);
  exp_put_le32(image + at + 12, size);
  uint8_t *linkedit = image + macho->linkedit_command;
  uint64_t linkedit_size = (uint64_t)offset + size - macho->linkedit_offset;
  exp_put_le64(linkedit + 32, exp_align(linkedit_size, 1u << EXP_MACHO_PAGE_SHIFT));
  exp_put_le64(linkedit + 48, linkedit_size);
}
