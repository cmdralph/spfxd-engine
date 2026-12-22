#include "os/os.h"
#include "test.h"

#include <stdlib.h>

static void accepts(const char *path, const char *expected) {
  char out[TLS_PATH_MAX + 1];
  const char *problem = tls_path_normalise(bas_str(path), out);
  if (problem) test_fail(__FILE__, __LINE__, "\"%s\" was refused: %s", path, problem);
  CHECK_STR(out, expected);
}

static void refuses(spfx_str path, const char *because) {
  char out[TLS_PATH_MAX + 1] = "untouched";
  const char *problem = tls_path_normalise(path, out);
  if (!problem || !strstr(problem, because))
    test_fail(__FILE__, __LINE__, "\"%.*s\" gave \"%s\", expected \"%s\"", (int)path.len, path.ptr,
              problem ? problem : "(accepted)", because);
  CHECK_STR(out, "");
}

#define REFUSES(literal, because) refuses(SPFX_STR(literal), because)

TEST(paths_are_put_in_one_form) {
  accepts("a", "a");
  accepts("art/hero.png", "art/hero.png");
  accepts("./art//hero.png/", "art/hero.png");
  accepts("art/./hero.png", "art/hero.png");
  accepts("art/h\xc3\xa9ro \xe2\x98\x85.png", "art/h\xc3\xa9ro \xe2\x98\x85.png");
  accepts(".gitignore", ".gitignore");
  accepts("..a/b", "..a/b");
  accepts(" leading space", " leading space");
  // Near the device names, but not them.
  accepts("console/com10/comx/lpt/con_/nul-l", "console/com10/comx/lpt/con_/nul-l");
}

TEST(paths_that_could_leave_the_folder_are_refused) {
  REFUSES("", "empty");
  REFUSES(".", "names nothing");
  REFUSES("./", "names nothing");
  REFUSES("/etc/passwd", "absolute");
  REFUSES("C:/Windows", "drive");
  REFUSES("c:relative", "drive");
  REFUSES("..", "\"..\"");
  REFUSES("../a", "\"..\"");
  REFUSES("a/../b", "\"..\"");
  REFUSES("a/..", "\"..\"");
  REFUSES("a\\..\\b", "backslash");
  REFUSES("\\\\server\\share", "backslash");
}

TEST(paths_that_some_system_cannot_hold_are_refused) {
  REFUSES("a\0b", "NUL");
  REFUSES("a\nb", "control");
  REFUSES("a\x1f", "control");
  REFUSES("a\x7f", "control");
  REFUSES("a\xc2\x85"
          "b",
          "control");
  REFUSES("a\xff", "UTF-8");
  REFUSES("a/\xc3", "UTF-8");
  static const char *const characters[] = {"a:b", "ab/c:stream", "a<b", "a>b", "a\"b", "a|b", "a?b", "a*b"};
  for (int i = 0; i < BAS_COUNT(characters); i++)
    refuses(bas_str(characters[i]), i ? "Windows does not allow" : "drive");
  REFUSES("a.", "dot or a space");
  REFUSES("a ", "dot or a space");
  REFUSES("a./b", "dot or a space");
  REFUSES("...", "dot or a space");
  static const char *const devices[] = {
      "con", "CON.txt",     "a/Nul.tar.gz", "com1",        "COM0",     "LPT9.x",          "aux",
      "PRN", "com\xc2\xb9", "conin$",       "CONOUT$.log", "con .txt", "lpt\xc2\xb3/file"};
  for (int i = 0; i < BAS_COUNT(devices); i++) refuses(bas_str(devices[i]), "device name");
}

TEST(paths_have_a_length_limit) {
  char path[TLS_PATH_BUFFER + 16], out[TLS_PATH_MAX + 1];
  memset(path, 'x', sizeof(path));
  path[TLS_PATH_MAX] = 0;
  CHECK(!tls_path_normalise(bas_str(path), out));
  CHECK_INT(strlen(out), TLS_PATH_MAX);
  path[TLS_PATH_MAX] = 'x';
  path[TLS_PATH_MAX + 1] = 0;
  refuses(bas_str(path), "1,024");
  // What normalising removes does not count.
  memcpy(path, "./", 2);
  path[TLS_PATH_MAX + 2] = 0;
  CHECK(!tls_path_normalise(bas_str(path), out));
}

TEST(paths_for_file_calls_leave_room_for_the_temporary_name) {
  char path[TLS_PATH_BUFFER + 8], out[TLS_PATH_BUFFER];
  memset(path, 'x', TLS_PATH_MAX);
  strcpy(path + TLS_PATH_MAX, TLS_TEMP_SUFFIX);
  CHECK(tls_path_for_call(path, false, out));
  CHECK_STR(out, path);
  strcpy(path + TLS_PATH_MAX, "x" TLS_TEMP_SUFFIX);
  CHECK(!tls_path_for_call(path, false, out));
  path[TLS_PATH_MAX + 1] = 0;
  CHECK(!tls_path_for_call(path, false, out));
  CHECK(tls_path_for_call("", true, out));
  CHECK(!tls_path_for_call("", false, out));
  CHECK(!tls_path_for_call(NULL, true, out));
  CHECK(!tls_path_for_call("../x", true, out));
}

TEST(paths_of_files_with_any_date_give_a_time) {
  CHECK_INT(tls_os_time_ns(0, 0), 0);
  CHECK_INT(tls_os_time_ns(2, 5), 2000000005);
  CHECK_INT(tls_os_time_ns(-1, 5), -999999995);
  CHECK(tls_os_time_ns(INT64_MAX, 0) == INT64_MAX);
  CHECK(tls_os_time_ns(INT64_MIN, 0) == INT64_MIN);
}

TEST(paths_that_differ_only_in_case_clash) {
  static const char *const same[][2] = {
      {"Art/Hero.png", "art/hero.PNG"},
      {"\xc3\x89t\xc3\xa9", "\xc3\xa9T\xc3\x89"},               // Latin-1
      {"\xc5\xbd\xc5\x81\xc4\x80", "\xc5\xbe\xc5\x82\xc4\x81"}, // Latin Extended-A
      {"\xc5\xb8", "\xc3\xbf"},                                 // y with diaeresis
      {"\xce\xa9\xce\x86\xce\xa3", "\xcf\x89\xce\xac\xcf\x82"}, // Greek, final sigma
      {"\xd0\xaf\xd0\x81\xd2\x90", "\xd1\x8f\xd1\x91\xd2\x91"}, // Cyrillic
      {"\xd4\xb1", "\xd5\xa1"},                                 // Armenian
      {"\xef\xbc\xa1", "\xef\xbd\x81"},                         // full width
      {"\xc8\x98\xc8\x9a\xc6\xa0", "\xc8\x99\xc8\x9b\xc6\xa1"}, // Romanian, Vietnamese
      {"\xc7\x93\xc7\x84\xc7\x85", "\xc7\x94\xc7\x86\xc7\x86"}, // Pinyin, the three forms of a digraph
      {"\xc6\x81\xc6\x8f\xc8\xa0\xc9\x83", "\xc9\x93\xc9\x99\xc6\x9e\xc6\x80"},         // African
      {"\xe1\xba\xa2\xe1\xbb\xb2\xe1\xb8\x80", "\xe1\xba\xa3\xe1\xbb\xb3\xe1\xb8\x81"}, // Additional
      {"\xe1\xba\x9e", "\xc3\x9f"},                                                     // capital sharp s
      {"\xc5\xbf\xe1\xba\x9b", "s\xe1\xb9\xa1"},                                        // long s
      {"\xe1\xbc\x88\xe1\xbe\xbc\xe1\xbf\xac", "\xe1\xbc\x80\xe1\xbe\xb3\xe1\xbf\xa5"}, // polytonic Greek
      {"\xcd\xb0\xcf\x98\xd3\x80", "\xcd\xb1\xcf\x99\xd3\x8f"}, // archaic Greek, palochka
  };
  for (int i = 0; i < BAS_COUNT(same); i++) {
    CHECK_INT(tls_path_compare_folded(same[i][0], same[i][1]), 0);
    CHECK_INT(tls_path_compare_folded(same[i][1], same[i][0]), 0);
  }
  CHECK(tls_path_compare_folded("a", "B") < 0);
  CHECK(tls_path_compare_folded("B", "a") > 0);
  CHECK(tls_path_compare_folded("a", "ab") < 0);
  CHECK(tls_path_compare_folded("ab", "A") > 0);
  CHECK(tls_path_compare_folded("\xc3\x97", "\xc3\xb7") != 0); // the signs for times and divide
  CHECK(tls_path_compare_folded("e", "\xc3\xa9") != 0);
}

TEST(paths_changed_are_collected_once_and_in_order) {
  tls_path_set pending, delivered;
  spfx_allocator heap = bas_allocator_or_default((spfx_allocator){0});
  tls_path_set_init(&pending, heap);
  tls_path_set_init(&delivered, heap);
  tls_changes changes;
  CHECK(!tls_path_set_take(&pending, &delivered, &changes));
  CHECK_INT(changes.count, 0);

  tls_path_set_add(&pending, "b");
  tls_path_set_add(&pending, "a/c");
  tls_path_set_add(&pending, "b");
  tls_path_set_add(&pending, "../outside");
  tls_path_set_add(&pending, "");
  CHECK(tls_path_set_take(&pending, &delivered, &changes));
  CHECK(!changes.rescan);
  CHECK_INT(changes.count, 2);
  CHECK_STR(changes.paths[0], "a/c");
  CHECK_STR(changes.paths[1], "b");

  // A second round starts empty and may repeat earlier paths.
  tls_path_set_add(&pending, "b");
  CHECK(tls_path_set_take(&pending, &delivered, &changes));
  CHECK_INT(changes.count, 1);

  char name[32];
  for (int i = 0; i < TLS_WATCH_MAX_PATHS; i++) {
    snprintf(name, sizeof(name), "f%d", i);
    tls_path_set_add(&pending, name);
  }
  tls_path_set_add(&pending, "f0"); // a repeat does not overflow a full set
  CHECK(!pending.rescan);
  tls_path_set_add(&pending, "one-more");
  tls_path_set_add(&pending, "after");
  CHECK(tls_path_set_take(&pending, &delivered, &changes));
  CHECK(changes.rescan);
  CHECK_INT(changes.count, 0);
  CHECK(!tls_path_set_take(&pending, &delivered, &changes));
  CHECK(!changes.rescan);
  tls_path_set_free(&pending);
  tls_path_set_free(&delivered);
}

typedef struct {
  size_t left;
  bool broken;
} source;

static ptrdiff_t from_source(void *user, void *buffer, size_t size) {
  source *s = user;
  if (s->broken && !s->left) return -1;
  size_t n = BAS_MIN(size, BAS_MIN(s->left, (size_t)1000));
  memset(buffer, 'z', n);
  s->left -= n;
  return (ptrdiff_t)n;
}

TEST(paths_of_files_that_grow_while_read_are_read_whole_or_refused) {
  spfx_allocator a = {0};
  tls_os_data data;
  source grew = {20000, false};
  CHECK_INT(tls_os_collect(from_source, &grew, 10, 100000, a, &data), TLS_OS_OK);
  CHECK_INT(data.size, 20000);
  CHECK(data.bytes && data.bytes[19999] == 'z' && data.bytes[20000] == 0);
  tls_os_data_free(a, &data);
  CHECK(!data.bytes);
  tls_os_data_free(a, &data);

  source exact = {500, false};
  CHECK_INT(tls_os_collect(from_source, &exact, 500, 500, a, &data), TLS_OS_OK);
  CHECK_INT(data.size, 500);
  tls_os_data_free(a, &data);

  source too_long = {501, false};
  CHECK_INT(tls_os_collect(from_source, &too_long, 500, 500, a, &data), TLS_OS_TOO_BIG);
  CHECK(!data.bytes);
  source announced = {0, false};
  CHECK_INT(tls_os_collect(from_source, &announced, 501, 500, a, &data), TLS_OS_TOO_BIG);
  source broken = {100, true};
  CHECK_INT(tls_os_collect(from_source, &broken, 100, 500, a, &data), TLS_OS_FAILED);
  CHECK(!data.bytes);
}
