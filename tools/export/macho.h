// Reads macOS program files (Mach-O) and makes room in them for a signature. Input is untrusted, and every
// number is read byte by byte, so this works the same on every system.
#ifndef EXP_MACHO_H
#define EXP_MACHO_H

#include "base/base.h"

enum {
  EXP_CPU_X86_64 = 0x01000007,
  EXP_CPU_ARM64 = 0x0100000c,
  EXP_MACHO_MAX_SLICES = 16,
  EXP_MACHO_PAGE_SHIFT = 14, // Apple silicon's 16 KB pages. A multiple of Intel's 4 KB, so it suits both.
};

static inline uint32_t exp_le32(const uint8_t *p) {
  return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static inline uint64_t exp_le64(const uint8_t *p) {
  return (uint64_t)exp_le32(p) | (uint64_t)exp_le32(p + 4) << 32;
}
static inline uint32_t exp_be32(const uint8_t *p) {
  return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | (uint32_t)p[3];
}
static inline void exp_put_le32(uint8_t *p, uint32_t v) {
  for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i));
}
static inline void exp_put_le64(uint8_t *p, uint64_t v) {
  for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (8 * i));
}
static inline void exp_put_be32(uint8_t *p, uint32_t v) {
  for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (24 - 8 * i));
}
static inline void exp_put_be64(uint8_t *p, uint64_t v) {
  for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (56 - 8 * i));
}
static inline uint64_t exp_align(uint64_t value, uint64_t power_of_two) {
  return (value + power_of_two - 1) & ~(power_of_two - 1);
}

// The program for one processor.
typedef struct exp_macho_slice {
  uint32_t cpu_type, cpu_subtype;
  uint32_t align_shift; // Its place in a universal file is a multiple of 1 << align_shift.
  spfx_bytes data;
} exp_macho_slice;

typedef struct exp_macho_slices {
  exp_macho_slice items[EXP_MACHO_MAX_SLICES];
  int count;
  bool universal; // The file starts with a table of slices, even if there's only one.
} exp_macho_slices;

// Where the parts that signing changes are. Offsets count from the start of the slice and are known to be
// inside it.
typedef struct exp_macho {
  uint32_t cpu_type;
  uint32_t commands_end; // Where another load command would go.
  uint32_t
      signature_command; // Zero if the program has none. There is always room for one at commands_end then.
  uint32_t linkedit_command;
  uint64_t linkedit_offset;
  uint64_t code_size; // Everything before the signature.
  uint64_t text_offset, text_size;
} exp_macho;

// Whether the bytes start like a Mach-O file of any kind.
bool exp_macho_is(spfx_bytes data);

// Finds the slices of a thin or universal file. Reports a diagnostic and returns false if the file is
// damaged.
bool exp_macho_split(spfx_bytes data, spfx_diag_sink diag, exp_macho_slices *out);

// Checks one slice. Reports a diagnostic and returns false if it's damaged or can't take a signature.
bool exp_macho_parse(const exp_macho_slice *slice, spfx_diag_sink diag, exp_macho *out);

// Points the headers of a copy of the slice at a signature that starts at offset and ends the file.
void exp_macho_set_signature(uint8_t *image, const exp_macho *macho, uint32_t offset, uint32_t size);

#endif
