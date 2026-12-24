#include "test.h"
#include "tools.h"

static void check_hash(const void *data, size_t size, const char *expected) {
  tls_sha256 h = tls_sha256_of(data, size);
  char text[65];
  for (int i = 0; i < 32; i++) snprintf(text + i * 2, 3, "%02x", h.bytes[i]);
  CHECK_STR(text, expected);
}

TEST(sha256_matches_the_standard_examples) {
  static char million[1000000];
  memset(million, 'a', sizeof(million));
  check_hash("", 0, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  check_hash("abc", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  check_hash("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56,
             "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
  check_hash(million, sizeof(million), "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

// tls_sha256_of takes the processor's instructions where there are any. The other way has to give the same.
TEST(sha256_without_the_processors_instructions_is_the_same) {
  static uint8_t data[1 << 16];
  uint32_t random = 1;
  for (size_t i = 0; i < sizeof(data); i++)
    data[i] = (uint8_t)((random = random * 1664525 + 1013904223) >> 24);
  static const size_t sizes[] = {0, 1, 55, 56, 63, 64, 65, 119, 120, 127, 128, 1000, 4096, 65535, 65536};
  for (int i = 0; i < (int)(sizeof(sizes) / sizeof(sizes[0])); i++) {
    size_t size = sizes[i], left = size % 64, whole = size - left;
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                     0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    tls_sha256_plain(h, data, whole / 64);
    uint8_t tail[128] = {0};
    memcpy(tail, data + whole, left);
    tail[left] = 0x80;
    size_t padded = left < 56 ? 64 : 128;
    for (int k = 0; k < 8; k++) tail[padded - 1 - (size_t)k] = (uint8_t)((uint64_t)size * 8 >> (8 * k));
    tls_sha256_plain(h, tail, padded / 64);
    tls_sha256 hash = tls_sha256_of(data, size);
    for (int k = 0; k < 32; k++) CHECK_INT(hash.bytes[k], (uint8_t)(h[k / 4] >> (24 - 8 * (k % 4))));
  }
}
