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
