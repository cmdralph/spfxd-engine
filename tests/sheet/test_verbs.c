// Every word of the vocabulary: its place in the menus, its code and its sentence.
#include "support.h"

#include <SDL3/SDL.h>

#define FIELDS                                                                                               \
  SCORE VARIABLE("2", "name = 'open'\nvalue = false") VARIABLE("3", "name = 'other'\ntype = 'entity'")

static char *in_row(const char *kind, const char *fields, const char *more) {
  char *body;
  SDL_asprintf(&body, "%s%s%s[%s.222222222a01]\nparent = \"%s\"\n%s\n", FIELDS, ROW(""), more, kind, ROW_ID,
               fields);
  return body;
}

TEST(conditions_have_code_and_a_sentence) {
  static const struct {
    const char *fields, *code, *sentence;
  } cases[] = {
      {"op = 'compare'\nleft = 'score'\nis = '=='\nright = '5'", "self.score == 5", "score is 5"},
      {"op = 'compare'\nleft = 'score'\nis = '~='\nright = 5", "self.score ~= 5", "score is not 5"},
      {"op = 'compare'\nleft = 'score'\nis = '<'\nright = '5'", "self.score < 5", "score is less than 5"},
      {"op = 'compare'\nleft = 'score'\nis = '<='\nright = '5'", "self.score <= 5", "score is at most 5"},
      {"op = 'compare'\nleft = 'score'\nis = '>'\nright = '5'", "self.score > 5", "score is more than 5"},
      {"op = 'compare'\nleft = 'self.y'\nis = '>='\nright = 'score*2'", "self.entity.y >= self.score * 2",
       "Its y is at least score * 2"},
      {"op = 'compare'\nnot = true\nleft = 'score'\nis = '=='\nright = '5'", "self.score ~= 5",
       "score is not 5"},
      {"op = 'compare'\nnot = true\nleft = 'score'\nis = '<'\nright = '5'", "not (self.score < 5)",
       "score is at least 5"},
      {"op = 'compare'\nleft = 'open or score == 1'\nis = '=='\nright = 'true'",
       "(self.open or self.score == 1) == true", NULL},
      {"op = 'compare'\nleft = 'self.sprite.flip_x'\nis = '=='\nright = 'true'", "self.sprite.flip_x == true",
       "This is mirrored"},
      {"op = 'compare'\nleft = 'self.sprite.flip_x'\nis = '=='\nright = 'false'",
       "self.sprite.flip_x == false", "This isn't mirrored"},
      {"op = 'test'\nvalue = 'open'", "self.open", "open is true"},
      {"op = 'test'\nnot = true\nvalue = 'open'", "not self.open", "open isn't true"},
      {"op = 'test'\nnot = true\nvalue = 'open and score > 1'", "not (self.open and self.score > 1)",
       "It isn't true that (open and score > 1)"},
      {"op = 'test'\nvalue = 'self.sprite.hidden'", "self.sprite.hidden", "Its sprite is hidden"},
      // An entity variable that is empty holds a nobody, which Luau would take for true.
      {"op = 'test'\nvalue = 'other'", "self.other.alive", "other is there"},
      {"op = 'test'\nnot = true\nvalue = 'other'", "not self.other.alive", "other isn't there"},
      {"op = 'compare'\nleft = 'other'\nis = '=='\nright = 'nil'", "not self.other.alive",
       "other isn't there"},
      {"op = 'compare'\nleft = 'other'\nis = '~='\nright = 'nil'", "self.other.alive", "other is there"},
      {"op = 'compare'\nnot = true\nleft = 'other'\nis = '=='\nright = 'nil'", "self.other.alive",
       "other is there"},
      {"op = 'test'\nvalue = 'math.random() < 0.3'", "math.random() < 0.3", NULL},
      {"op = 'input_pressed'\naction = 'jump'", "input.pressed(\"jump\")", "jump was just pressed"},
      {"op = 'input_pressed'\nnot = true\naction = 'jump'", "not input.pressed(\"jump\")",
       "jump wasn't just pressed"},
      {"op = 'input_held'\naction = 'jump'", "input.held(\"jump\")", "jump is held"},
      {"op = 'input_held'\nnot = true\naction = 'jump'", "not input.held(\"jump\")", "jump isn't held"},
      {"op = 'input_released'\naction = 'jump'", "input.released(\"jump\")", "jump was just released"},
      {"op = 'has'\nname = 'player'", "self.entity:has(\"player\")", "This has a Player"},
      {"op = 'has'\nname = 'enemy'", "self.entity:has(\"enemy\")", "This has an Enemy"},
      {"op = 'has'\nnot = true\nof = 'other'\nname = 'enemy'", "not self.other:has(\"enemy\")",
       "other has no Enemy"},
      {"op = 'is_near'\nother = 'other'", "self.entity:is_near(self.other)", "This is near other"},
      {"op = 'is_near'\nnot = true\nentity = 'other'\nother = 'self'", "not self.other:is_near(self.entity)",
       "other isn't near this"},
  };
  bench *b = bench_open();
  for (int i = 0; i < BAS_COUNT(cases); i++) {
    char *body = in_row("if", cases[i].fields, DO("2", "op = 'toggle'\ntarget = 'open'"));
    char line[200];
    snprintf(line, sizeof(line), "    if %s then\n        self.open = not self.open\n    end\n",
             cases[i].code);
    EXPECT_CODE(b, body, line);
    if (cases[i].sentence) CHECK_STR(bench_sentence(b, "222222222a01"), cases[i].sentence);
    SDL_free(body);
  }
  bench_close(b);
}

TEST(actions_have_code_and_a_sentence) {
  static const struct {
    const char *fields, *code, *sentence;
  } cases[] = {
      {"op = 'set'\ntarget = 'score'\nvalue = 'score * 2'", "self.score = self.score * 2",
       "Set score to score * 2"},
      {"op = 'set'\ntarget = 'self.sprite.flip_x'\nvalue = 'true'", "self.sprite.flip_x = true",
       "Make this mirrored"},
      {"op = 'set'\ntarget = 'self.sprite.flip_x'\nvalue = false", "self.sprite.flip_x = false",
       "Make this not mirrored"},
      {"op = 'set'\ntarget = 'self.sprite.flip_x'\nvalue = 'open'", "self.sprite.flip_x = self.open", NULL},
      {"op = 'set'\ntarget = 'self.sprite.color'\nvalue = 'color.red'", "self.sprite.color = color.red",
       "Set its color to color.red"},
      {"op = 'set'\ntarget = 'other'\nvalue = 'nearest(\"coin\", self.position)'",
       "self.other = nearest(\"coin\", self.entity.position) :: Entity", NULL},
      {"op = 'add'\ntarget = 'score'\nvalue = '1'", "self.score += 1", "Add 1 to score"},
      {"op = 'subtract'\ntarget = 'self.y'\nvalue = 'score * 2'", "self.entity.y -= self.score * 2",
       "Subtract score * 2 from its y"},
      {"op = 'toggle'\ntarget = 'open'", "self.open = not self.open", "Switch open on or off"},
      {"op = 'toggle'\ntarget = 'self.sprite.flip_x'", "self.sprite.flip_x = not self.sprite.flip_x",
       "Switch mirrored on or off for this"},
      {"op = 'destroy'", "self.entity:despawn()", "Destroy this"},
      {"op = 'destroy'\ntarget = 'other'", "self.other:despawn()", "Destroy other"},
      {"op = 'log'\ntext = 'Need {3 - score} more'", "print(`Need {3 - self.score} more`)",
       "Write \xe2\x80\x9cNeed {3 - score} more\xe2\x80\x9d to the log"},
      {"op = 'script'\ncall = 'print(\"hi\")'", "print(\"hi\")", "Run print(\"hi\")"},
      {"op = 'script'\ncall = 'other:remove(\"coin\")'", "self.other:remove(\"coin\")",
       "Run other:remove(\"coin\")"},
      {"op = 'move'\ndelta = [1, 0]", "self.entity:move(vector.create(1, 0))", "Move this by (1, 0)"},
      {"op = 'move'\nentity = 'other'\ndelta = 'vector.create(1, 0)'", "self.other:move(vector.create(1, 0))",
       "Move other by (1, 0)"},
      {"op = 'face'\npoint = 'other.position'", "self.entity:face(self.other.position)", NULL},
      {"op = 'shake_screen'\nstrength = 2\nmood = 'angry'", "shake_screen(2, \"angry\")",
       "Shake screen 2, angry"},
      {"op = 'say'\nwords = 'I have {score}'", "self.entity:say(`I have {self.score}`)", NULL},
      {"op = 'is_near'\nother = 'other'", "self.entity:is_near(self.other)", NULL},
      {"op = 'stamp'\npicture = '@7e6szaeavsnt art/coin.png'", "stamp(self.image_7e6szaeavsnt)",
       "Stamp coin.png"},
  };
  bench *b = bench_open();
  for (int i = 0; i < BAS_COUNT(cases); i++) {
    char *body = in_row("do", cases[i].fields, "");
    char line[200];
    snprintf(line, sizeof(line), "\n    %s\n", cases[i].code);
    EXPECT_CODE(b, body, line);
    if (cases[i].sentence) CHECK_STR(bench_sentence(b, "222222222a01"), cases[i].sentence);
    SDL_free(body);
  }
  EXPECT_CODE(b, FIELDS ROW("") DO("1", "op = 'stamp'\npicture = '@7e6szaeavsnt art/coin.png'"),
              "    image_7e6szaeavsnt = spfx.hidden(spfx.image(\"@7e6szaeavsnt\")),\n");
  bench_close(b);
}

TEST(waiting_actions_have_code_and_a_sentence) {
  static const struct {
    const char *fields, *code, *sentence;
  } cases[] = {
      {"op = 'wait'\nseconds = '0.5'", "wait(0.5)", "Wait 0.5 s"},
      {"op = 'wait'\nseconds = 'score / 2'", "wait(self.score / 2)", "Wait score / 2 seconds"},
      {"op = 'wait'", "wait()", "Wait a moment"},
      {"op = 'wait_until'\nvalue = 'open'", "wait_until(function() return self.open end)",
       "Wait until open is true"},
      {"op = 'wait_until'\nvalue = 'score > 3'", "wait_until(function() return self.score > 3 end)",
       "Wait until score > 3"},
  };
  bench *b = bench_open();
  for (int i = 0; i < BAS_COUNT(cases); i++) {
    char *body = in_row("do", cases[i].fields, "");
    char line[200];
    snprintf(line, sizeof(line), "    self:run_once(\"%s\", function()\n        %s\n    end)\n", ROW_ID,
             cases[i].code);
    EXPECT_CODE(b, body, line);
    CHECK_STR(bench_sentence(b, "222222222a01"), cases[i].sentence);
    SDL_free(body);
  }
  bench_close(b);
}

// Whether the text between commas is one of the list's.
static bool in_list(const char *list, const char *word, size_t length) {
  for (const char *c = list;; c++) {
    size_t part = strcspn(c, ",");
    if (part == length && !strncmp(c, word, length)) return true;
    c += part;
    if (!*c) return false;
  }
}

TEST(menus_list_every_word_under_its_heading) {
  static const char *const wanted[] = {
      ",start,every,else",
      "compare,test,input_pressed,input_held,input_released,has,is_near",
      ("destroy,face,is_near,move,say,set,add,subtract,toggle,wait,wait_until,stop,log,script,shake_screen,"
       "stamp"),
  };
  static const char *const groups[] = {"When", "Values Input Things", "Things Values Time Other"};
  bench *b = bench_open();
  for (int role = 0; role < 3; role++) {
    const spfx_sheet_verb *verbs[64];
    size_t count = spfx_sheet_verbs(b->env, (spfx_sheet_role)role, verbs, 64), expected = 1;
    CHECK_INT(spfx_sheet_verbs(b->env, (spfx_sheet_role)role, NULL, 0), count);
    for (const char *c = wanted[role]; *c; c++) expected += *c == ',';
    CHECK_INT(count, expected);
    char seen_groups[128] = "";
    const char *group = "";
    for (size_t i = 0; i < count; i++) {
      if (!in_list(wanted[role], verbs[i]->op, strlen(verbs[i]->op)))
        test_fail(__FILE__, __LINE__, "%s isn't expected", verbs[i]->op);
      CHECK_INT(verbs[i]->role, role);
      if (strcmp(group, verbs[i]->group)) {
        size_t used = strlen(seen_groups);
        snprintf(seen_groups + used, sizeof(seen_groups) - used, "%s%s", used ? " " : "", verbs[i]->group);
        group = verbs[i]->group;
      }
      // Every blank of a phrase is a parameter.
      for (const char *blank = verbs[i]->phrase; (blank = strchr(blank, '{')); blank++) {
        bool known = false;
        for (size_t p = 0; p < verbs[i]->param_count; p++)
          known = known || in_list(verbs[i]->params[p].name, blank + 1, strcspn(blank + 1, "}"));
        if (!known) test_fail(__FILE__, __LINE__, "\"%s\" has an unknown blank", verbs[i]->phrase);
      }
    }
    CHECK_STR(seen_groups, groups[role]);
  }
  bench_close(b);
}

TEST(wrong_words_are_refused_with_help) {
  static const struct {
    const char *kind, *fields, *message, *hint;
  } cases[] = {
      {"do", "op = 'ad'\ntarget = 'score'\nvalue = 1", "no action called `ad`", "`add`"},
      {"if", "op = 'compar'", "no condition called `compar`", "`compare`"},
      {"do", "op = 'zzzzzz'", "no action called `zzzzzz`", NULL},
      {"do", "target = 'score'", "`op`", NULL},
      {"do", "op = 5", "`op`", NULL},
      {"do", "op = 'tween'\ntarget = 'score'", "Sheets can't use `tween` yet.", NULL},
      {"do", "op = 'spawn'", "Sheets can't use `spawn` yet.", NULL},
      {"do", "op = 'sound.play'", "Sheets can't use `sound.play` yet.", NULL},
      {"if", "op = 'any'", "Sheets can't use `any` yet.", NULL},
      {"if", "op = 'chance'", "Sheets can't use `chance` yet.", "math.random"},
      {"if", "op = 'nearest'", "Sheets can't use `nearest` yet.", "entity"},
      {"do", "op = 'add'\ntarget = 'score'", "`value` is missing", NULL},
      {"do", "op = 'add'\ntarget = 'score'\nvalue = 1\nvalu = 2", "no setting `valu`", "`value`"},
      {"do", "op = 'destroy'\nwith_tag = 'coin'", "Sheets can't use `with_tag` yet.", NULL},
      {"if", "op = 'compare'\nleft = 'score'\nis = '='\nright = 1", "`is` can't be `=`", "`==`"},
      {"if", "op = 'compare'\nleft = 'score'\nis = 'like'\nright = 1", "`is` can't be `like`", "`<`"},
      {"do", "op = 'shake_screen'\nstrength = 1\nmood = 'angri'", "`mood` can't be `angri`", "`angry`"},
      {"do", "op = 'stamp'\npicture = 'art/coin.png'", "`picture` has to name an image", NULL},
      {"do", "op = 'play_now'\nsound = '@7e6szaeavsnt'", "no action called `play_now`", NULL},
      {"do", "op = 'log'\ntext = 5", "`text`", NULL},
      {"if", "op = 'input_held'\naction = ''", "`action` is empty", NULL},
      {"do", "op = 'destroy'\ntarget = 'score'", "`score` isn't an entity", NULL},
      {"do", "op = 'script'\ncall = 'score'", "", NULL},
  };
  bench *b = bench_open();
  for (int i = 0; i < BAS_COUNT(cases); i++) {
    char *body = in_row(cases[i].kind, cases[i].fields, "");
    EXPECT_ERROR(b, body, "222222222a01", cases[i].message, cases[i].hint);
    SDL_free(body);
  }
  // The row is named as a sentence.
  char *body = in_row("do", "op = 'add'\ntarget = 'scor'\nvalue = 1", IF("1", "op = 'test'\nvalue = 'open'"));
  EXPECT_ERROR(b, body, "222222222a01", "If open is true: add 1 to scor: ", "score");
  SDL_free(body);
  bench_close(b);
}

// A schema that is loaded later brings new words.
TEST(new_functions_become_words) {
  bench *b = bench_open();
  size_t before = spfx_sheet_verbs(b->env, SPFX_SHEET_ACTION, NULL, 0);
  const spfx_function_info jump = {.name = "jump_up", .call = spfx_registry_function(b->registry, 0)->call};
  CHECK(spfx_registry_add(b->registry, &(spfx_schema){.functions = &jump, .function_count = 1}));
  CHECK_INT(spfx_sheet_verbs(b->env, SPFX_SHEET_ACTION, NULL, 0), before + 1);
  EXPECT_CODE(b, ROW("") DO("1", "op = 'jump_up'"), "    jump_up()\n");
  bench_close(b);
}
