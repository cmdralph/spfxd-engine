// What a program remembers between two starts.
#include "project/fixture.h"

// The system, with a folder of the test's own as the person's: tests never touch the real one.
static tls_os_status own_folder(void *user, char *out, size_t capacity) {
  snprintf(out, capacity, "%s", (const char *)user);
  return TLS_OS_OK;
}

static tls_os own_os(char *folder) {
  tls_os os = tls_os_system();
  os.user_folder = own_folder;
  os.user = folder; // The system's own functions have no use for it.
  return os;
}

static size_t read_into(fixture *f, const tls_os *os, const char *program, char *out, size_t capacity) {
  f->said[0] = 0;
  return prj_settings_read_on(os, program, out, capacity, fixture_sink(f));
}

static bool write_text(fixture *f, const tls_os *os, const char *program, const char *text) {
  f->said[0] = 0;
  return prj_settings_write_on(os, program, text, fixture_sink(f));
}

TEST(settings_are_read_back_as_they_were_written) {
  fixture f;
  fixture_empty(&f, "settings");
  char folder[sizeof(f.user) + 16];
  snprintf(folder, sizeof(folder), "%s/not-yet", f.user);
  tls_os os = own_os(folder);
  char out[64] = "left";
  CHECK_INT(read_into(&f, &os, "editor", out, sizeof(out)), 0); // No file is no error.
  CHECK_STR(out, "");
  CHECK_STR(f.said, "");
  CHECK(write_text(&f, &os, "editor", "way = bench\n"));
  CHECK_INT(read_into(&f, &os, "editor", out, sizeof(out)), 12);
  CHECK_STR(out, "way = bench\n");
  CHECK_INT(read_into(&f, &os, "editor", out, 4), 12); // Cut, and the whole length told.
  CHECK_STR(out, "way");
  CHECK_INT(read_into(&f, &os, "editor", NULL, 0), 12);
  CHECK(write_text(&f, &os, "Other_one-2", ""));
  CHECK_INT(read_into(&f, &os, "editor", out, sizeof(out)), 12); // Each program has its own.
  CHECK_STR(text_in(folder, "settings/editor.txt"), "way = bench\n");
  fixture_end(&f);
}

TEST(settings_refuse_names_and_sizes) {
  fixture f;
  fixture_empty(&f, "settings-refused");
  tls_os os = own_os(f.user);
  char long_name[80];
  memset(long_name, 'a', sizeof(long_name) - 1);
  long_name[sizeof(long_name) - 1] = 0;
  const char *const names[] = {"", "../x", "a/b", "a.b", "a b", "a\\b", "\xc3\xa9", long_name, NULL};
  char out[16] = "left";
  for (int i = 0; i < BAS_COUNT(names); i++) {
    CHECK(!write_text(&f, &os, names[i], "x"));
    CHECK(said(&f, "settings.name"));
    CHECK_INT(read_into(&f, &os, names[i], out, sizeof(out)), 0);
    CHECK(said(&f, "settings.name"));
    CHECK_STR(out, "");
  }
  static char big[65538];
  memset(big, 'x', sizeof(big) - 1);
  CHECK(!write_text(&f, &os, "editor", big));
  CHECK(said(&f, "settings.file"));
  CHECK(!write_text(&f, &os, "editor", NULL));
  big[65536] = 0;
  CHECK(write_text(&f, &os, "editor", big)); // Exactly the most.
  CHECK_INT(read_into(&f, &os, "editor", NULL, 0), 65536);
  // A larger file that someone else put there.
  big[65536] = 'x';
  put_bytes(f.user, "settings/editor.txt", big, 65537);
  CHECK_INT(read_into(&f, &os, "editor", out, sizeof(out)), 0);
  CHECK(said(&f, "settings.file"));
  fixture_end(&f);
}

TEST(a_write_that_fails_leaves_the_old_settings) {
  fixture f;
  fixture_empty(&f, "settings-failed");
  tls_os os = own_os(f.user);
  CHECK(write_text(&f, &os, "editor", "old\n"));
  // The folder can't be made where a file is.
  char folder[sizeof(f.user) + 32];
  snprintf(folder, sizeof(folder), "%s/settings/editor.txt", f.user);
  tls_os blocked = own_os(folder);
  CHECK(!write_text(&f, &blocked, "editor", "new\n"));
  CHECK(said(&f, "settings.file"));
  char out[16];
  CHECK_INT(read_into(&f, &os, "editor", out, sizeof(out)), 4);
  CHECK_STR(out, "old\n");
  fixture_end(&f);
}
