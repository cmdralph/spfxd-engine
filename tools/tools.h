// Shared by the tools library's own files.
#ifndef TLS_TOOLS_H
#define TLS_TOOLS_H

#include "base/base.h"

// SHA-256 of some bytes, for cache keys and code signatures.
typedef struct tls_sha256 {
  uint8_t bytes[32];
} tls_sha256;
tls_sha256 tls_sha256_of(const void *data, size_t size);
// The step for whole blocks of 64 bytes, for processors that have no instructions for it.
void tls_sha256_plain(uint32_t h[8], const uint8_t *p, size_t blocks);

#endif
