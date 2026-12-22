#include "export/plist.h"
#include "test.h"

#include <spfx/base.h>

static const char *written(bas_arena *arena, const char *name, const char *identifier) {
  return exp_plist_write(arena, &(exp_plist){.name = name, .executable = name, .identifier = identifier});
}

TEST(plist_escapes_every_character_xml_cannot_hold_as_it_is) {
  bas_arena arena;
  bas_arena_init(&arena, bas_allocator_or_default((spfx_allocator){0}), 1024);
  const char *text = written(&arena, "A & <B> \"C\" 'd' \xc3\xbc \xf0\x9f\x8e\xae", "com.example.a");
  CHECK(strstr(text, "<key>CFBundleName</key>\n\t<string>A &amp; &lt;B&gt; &quot;C&quot; &apos;d&apos; "
                     "\xc3\xbc \xf0\x9f\x8e\xae</string>") != NULL);
  CHECK(strstr(text, "<key>CFBundleExecutable</key>\n\t<string>A &amp;") != NULL);
  // Control characters and broken bytes would make the file unreadable.
  text = written(&arena, "a\x01\tb\xff\xef\xbf\xbf", "x");
  CHECK(strstr(text, "<string>a \tb\xef\xbf\xbd </string>") != NULL);
  bas_arena_free(&arena);
}

TEST(plist_knows_its_identifier) {
  bas_arena arena;
  bas_arena_init(&arena, bas_allocator_or_default((spfx_allocator){0}), 1024);
  const char *text = written(&arena, "Game", "com.example.game");
  CHECK(exp_plist_names(text, "com.example.game"));
  CHECK(!exp_plist_names(text, "com.example.gam"));
  CHECK(!exp_plist_names(text, "com.example.games"));
  CHECK(!exp_plist_names("<plist/>", "com.example.game"));
  bas_arena_free(&arena);
}

TEST(plist_identifiers_are_letters_digits_dots_and_hyphens) {
  CHECK(exp_plist_identifier_valid("com.example.my-game2"));
  CHECK(!exp_plist_identifier_valid(""));
  CHECK(!exp_plist_identifier_valid("com example"));
  CHECK(!exp_plist_identifier_valid("com.exämple"));
  CHECK(!exp_plist_identifier_valid(".com"));
  CHECK(!exp_plist_identifier_valid("com."));
  CHECK(!exp_plist_identifier_valid("com..a"));
  CHECK(!exp_plist_identifier_valid("a_b"));
  char long_one[300];
  memset(long_one, 'a', sizeof(long_one));
  long_one[256] = 0;
  CHECK(!exp_plist_identifier_valid(long_one));
  long_one[255] = 0;
  CHECK(exp_plist_identifier_valid(long_one));
}
