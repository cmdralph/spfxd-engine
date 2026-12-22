// Reads one value of a sheet with Luau's parser and prints it again from the syntax tree, with the names a
// sheet uses replaced by what they mean in Luau.
//
// Nothing a person typed is ever copied into the output as it is: comments, line breaks and anything that
// isn't part of one expression can't get through.
#include "script/luau_shim.h"
#include "sheet/sheet.h"

using namespace Luau;

namespace {

const int max_depth = 100; // Of brackets and operators in one value.
// Bytes of a value that can't be nested deeply enough to need more stack than any thread has. Longer ones are
// read on a thread of their own, which would be slow for every small number.
const size_t shallow = 64;

struct wrong {
  std::string problem, hint;
};

enum class place { none, writable, read_only, foreign, vector_part };

// One part of a value, printed three ways.
struct piece {
  std::string code, typed, words, subject, predicate, owner, field;
  sht_type type = {};
  int priority = SHT_WORD_BINDS; // Of the operator at the top. Higher binds stronger.
  place at = place::none;
  bool constant = false;
  std::string part_hint; // For a vector: what to write to set one part of it, without the part's name.
};

sht_type type_of(sht_kind kind, bool maybe = false) {
  return sht_type{kind, maybe, nullptr, false};
}

std::string quoted(const std::string &text) {
  return "`" + text + "`";
}

std::string did_you_mean(const char *near, const std::string &before = "") {
  return near ? "Did you mean " + quoted(before + near) + "?" : std::string();
}

bool has_word(const char *list, const char *word) {
  return strstr(list, (" " + std::string(word) + " ").c_str());
}

std::string with_spaces(std::string name) {
  for (char &c : name)
    if (c == '_') c = ' ';
  return name;
}

std::string possessive(const std::string &thing) {
  return thing == "this" ? "its" : thing + "'s";
}

const char *kind_words(sht_kind kind) {
  switch (kind) {
  case SHT_NIL: return "nothing";
  case SHT_NUMBER: return "a number";
  case SHT_BOOL: return "true or false";
  case SHT_TEXT: return "a text";
  case SHT_VECTOR: return "a vector";
  case SHT_COLOR: return "a color";
  case SHT_ASSET: return "an asset";
  case SHT_ENTITY: return "an entity";
  case SHT_COMPONENT: return "a component";
  case SHT_ANY: break;
  }
  return "a value";
}

// The words of a field from a phrase such as "{entity} color" or "{entity} sprite is hidden".
void add_phrase(piece &out, const std::string &thing, const char *phrase) {
  const std::string start = "{entity} ";
  std::string rest = phrase;
  if (rest.compare(0, start.size(), start)) return;
  rest = rest.substr(start.size());
  size_t is = rest.compare(0, 3, "is ") ? rest.find(" is ") : 0;
  if (is == std::string::npos) {
    out.words = possessive(thing) + " " + rest;
    return;
  }
  out.subject = is ? possessive(thing) + " " + rest.substr(0, is) : thing;
  out.predicate = rest.substr(is ? is + 4 : 3);
  out.words = out.subject + " is " + out.predicate;
}

// A list of names that is freed at the end of the block, also when something is thrown.
struct known_names {
  const sht_names *names;
  sht_name_list list = {};
  explicit known_names(const sht_names *n) : names(n) {}
  known_names(const known_names &) = delete;
  known_names &operator=(const known_names &) = delete;
  ~known_names() { BAS_ARRAY_FREE(names->env->allocator, &list); }

  void add(const char *name) { sht_name_list_add(names, &list, name); }
  void add_words(const char *words) {
    while (*words) {
      size_t length = strcspn(words, " ");
      if (length) add(bas_arena_strdup(names->arena, spfx_str{words, length}));
      words += length + (words[length] == ' ');
    }
  }
  void add_members(bool functions) {
    size_t count = 0;
    const sht_member *members = sht_members(&count);
    for (size_t i = 0; i < count; i++)
      if (members[i].function == functions) add(members[i].name);
  }
  void add_functions(bool methods) {
    const spfx_function_info *function;
    for (uint32_t i = 0; (function = spfx_registry_function(names->env->registry, i)); i++) {
      bool method = false;
      if (sct_function_offered(function, &method) && method == methods) add(function->name);
    }
  }
  void add_variables(bool locals) {
    for (const sht_variable *v = names->variables; v; v = v->next)
      if (locals || !v->local) add(v->name);
  }
  std::string hint(const char *name, const std::string &before = "") const {
    return did_you_mean(sht_nearest(&list, name), before);
  }
};

piece plain(const std::string &code, const std::string &typed, sht_type type = {}) {
  piece out;
  out.code = code;
  out.typed = typed;
  out.type = type;
  return out;
}

struct printer {
  sht_names *names;
  spfx_str source;
  sht_form form;
  int depth = 0;
  std::string warning = {}, warning_hint = {};

  // ---- Names ----

  const sht_variable *variable(const char *name, bool locals) const {
    for (const sht_variable *v = names->variables; v; v = v->next)
      if ((locals || !v->local) && !strcmp(v->name, name)) return v;
    return nullptr;
  }

  static piece of_variable(const sht_variable *v, const std::string &typed) {
    piece out = plain(v->local ? v->name : std::string("self.") + v->name, typed, v->type);
    out.words = v->name;
    out.at = place::writable;
    return out;
  }

  [[noreturn]] void unknown_name(const char *name) const {
    if (has_word(" game send broadcast wait_for spawn script_of ", name))
      throw wrong{"Sheets can't use " + quoted(name) + " yet.", ""};
    if (has_word(" wait wait_until ", name))
      throw wrong{"A value can't wait.", "Use the action " + quoted(name) + " of the sheet instead."};
    if (!strcmp(name, "print")) throw wrong{"`print` doesn't give a value.", "Use the action `log` instead."};
    if (has_word(" each spfx require pairs ipairs table ", name))
      throw wrong{quoted(name) + " only works in a script.", "Write that part as a script."};
    if (sht_name_list_has(&names->row_variables, name))
      throw wrong{quoted(name) + " belongs to another row.",
                  "Only the actions of that row and the rows inside it know it. To share it, make it a "
                  "variable of the sheet."};
    const std::string problem = "There's no variable " + quoted(name) + ".";
    if (sht_find_member(name) || sht_component(names, name))
      throw wrong{problem, "Write " + quoted(std::string("self.") + name) + " for the one of this entity."};
    known_names known(names);
    known.add_variables(true);
    known.add_words("self nearest count tostring tonumber");
    sht_library_names(names, &known.list);
    known.add_functions(false);
    std::string hint = known.hint(name);
    if (hint.empty())
      hint = "Add a variable of this name to the sheet. A text needs quotes: \"" + std::string(name) + "\".";
    throw wrong{problem, hint};
  }

  piece global(const char *name) const {
    if (const sht_variable *v = variable(name, true)) return of_variable(v, name);
    if (!strcmp(name, "self")) {
      piece out = plain("self.entity", name, type_of(SHT_ENTITY));
      out.words = "this";
      out.at = place::read_only;
      return out;
    }
    if (!strcmp(name, "dt")) return plain(names->has_dt ? "dt" : "time.step", name, type_of(SHT_NUMBER));
    if (sht_find_library(name))
      throw wrong{quoted(name) + " isn't a value itself.", "Write what you need from it after a dot."};
    bool method = false;
    if (has_word(" nearest count tostring tonumber ", name) ||
        (sht_find_function(names->env->registry, name, &method) && !method))
      throw wrong{quoted(name) + " needs brackets after it.", ""};
    unknown_name(name);
  }

  // ---- Members ----

  // The code of a thing whose member is used. One that can be nothing is taken to be there, as the person
  // who wrote this had in mind. If it isn't, the running game says so.
  std::string present(const piece &base) const {
    if (!base.type.maybe) return base.priority < SHT_WORD_BINDS ? "(" + base.code + ")" : base.code;
    const char *type = base.type.kind == SHT_COMPONENT
                           ? sct_component_type(names->arena, base.type.component->name)
                       : base.type.kind == SHT_ENTITY ? "Entity"
                                                      : "any";
    return "(" + base.code + " :: " + type + ")";
  }

  static bool is_self(AstExpr *expr) {
    AstExprGlobal *g = expr->as<AstExprGlobal>();
    return g && g->name == "self";
  }

  // An entity in words, for what belongs to it.
  static std::string thing(const piece &entity) { return entity.words.empty() ? entity.typed : entity.words; }

  piece component_of(const piece &entity, bool self, const char *name, const std::string &typed) const {
    const spfx_registry *registry = names->env->registry;
    const spfx_type_info *info = spfx_registry_type(registry, spfx_registry_find(registry, name));
    piece out = plain(self ? std::string("self.") + name : present(entity) + "." + name, typed);
    out.type = sht_type{SHT_COMPONENT, !self, info, false};
    if (self) sht_name_list_add(names, &names->needs, info->name);
    out.owner = thing(entity);
    out.words = possessive(out.owner) + " " + with_spaces(name);
    out.at = place::read_only;
    return out;
  }

  piece member_of(const piece &entity, const sht_member *member, const std::string &typed) const {
    piece out = plain(present(entity) + "." + member->name, typed, type_of(member->kind, member->maybe));
    const std::string who = thing(entity);
    if (member->kind == SHT_BOOL) {
      out.subject = who;
      out.predicate = member->name;
      out.words = who + " is " + member->name;
    } else {
      const char *phrase = sht_field_phrase(names, "transform", member->name);
      out.words = possessive(who) + " " + with_spaces(member->name);
      if (phrase) add_phrase(out, who, phrase);
    }
    out.at = member->read_only ? place::read_only : place::writable;
    if (!strcmp(member->name, "position")) out.part_hint = entity.typed + ".";
    return out;
  }

  // A field that another script or sheet declares.
  piece foreign(const piece &entity, bool self, const char *name, const std::string &typed) {
    if (!sht_name_list_has(&names->others, name)) {
      known_names known(names);
      known.add_members(false);
      for (size_t i = 0; i < names->component_count; i++) known.add(names->components[i]);
      if (self) known.add_variables(false);
      for (int i = 0; i < names->others.count; i++) known.add(names->others.items[i]);
      const std::string problem = "Nothing here is called " + quoted(typed) + ".";
      const std::string hint = known.hint(name, entity.typed + ".");
      if (!names->others_unsure)
        throw wrong{problem,
                    hint.empty() ? "It has to be a variable of a sheet or a field of a script." : hint};
      // The script that declares it may simply not be loaded yet, so a mistake is only suspected.
      if (!hint.empty() && warning.empty()) {
        warning = problem;
        warning_hint = hint;
      }
    }
    piece out = plain(present(entity) + ":get(\"" + name + "\")", typed);
    out.words = possessive(thing(entity)) + " " + name;
    out.owner = present(entity);
    out.field = name;
    out.at = place::foreign;
    return out;
  }

  piece part_of(const piece &base, const char *name, const char *parts, const std::string &typed) const {
    if (!name[0] || name[1] || !strchr(parts, name[0]))
      throw wrong{quoted(base.typed) + " is " + kind_words(base.type.kind) + ", so it has no " +
                      quoted(name) + ".",
                  base.type.kind == SHT_VECTOR ? "It has x, y and z." : "It has r, g, b and a."};
    piece out = plain(present(base) + "." + name, typed, type_of(SHT_NUMBER));
    if (!base.words.empty()) out.words = possessive(base.words) + " " + name;
    if (base.at != place::none) out.at = place::vector_part;
    if (!base.part_hint.empty()) out.part_hint = base.part_hint + name;
    return out;
  }

  piece field_of(const piece &base, const char *name, const std::string &typed) const {
    const spfx_type_info *component = base.type.component;
    sht_type type = {};
    if (!sht_find_field(component, name, &type)) {
      known_names known(names);
      sht_field_names(names, component, &known.list);
      throw wrong{quoted(base.typed) + " has no field " + quoted(name) + ".",
                  known.hint(name, base.typed + ".")};
    }
    piece out = plain(present(base) + "." + name, typed, type);
    out.at = place::writable;
    out.words = base.words + " " + with_spaces(name);
    if (const char *phrase = sht_field_phrase(names, component->name, name))
      add_phrase(out, base.owner, phrase);
    if (type.kind == SHT_VECTOR) out.part_hint = typed + "_";
    if (type.kind != SHT_BOOL) {
      out.subject.clear();
      out.predicate.clear();
    }
    return out;
  }

  [[noreturn]] void wrong_member(const sht_library *library, const char *name, bool call) const {
    const std::string full = std::string(library->name) + "." + name;
    if (!call && has_word(library->functions, name))
      throw wrong{quoted(full) + " needs brackets after it.", ""};
    if (call && has_word(library->functions, name))
      throw wrong{quoted(full) + " needs a dot, not a colon.", ""};
    if (call && has_word(library->values, name))
      throw wrong{quoted(full) + " is a value, not a function.", "Remove the brackets after it."};
    known_names known(names);
    known.add_words(library->functions);
    known.add_words(library->values);
    throw wrong{"There's no " + quoted(full) + ".", known.hint(name, std::string(library->name) + ".")};
  }

  piece library_value(const sht_library *library, const char *name) const {
    if (!has_word(library->values, name)) wrong_member(library, name, false);
    const std::string full = std::string(library->name) + "." + name;
    bool number = library->kind != SHT_COLOR && library->kind != SHT_VECTOR;
    return plain(full, full, type_of(number ? SHT_NUMBER : library->kind));
  }

  const sht_library *library_of(AstExpr *expr) const {
    AstExprGlobal *g = expr->as<AstExprGlobal>();
    return g && !variable(g->name.value, true) ? sht_find_library(g->name.value) : nullptr;
  }

  piece index(AstExprIndexName *node) {
    const char *name = node->index.value;
    if (const sht_library *library = library_of(node->expr)) return library_value(library, name);
    piece base = print(node->expr);
    const std::string typed = base.typed + "." + name;
    switch (base.type.kind) {
    case SHT_ENTITY: return entity_member(node, base, name, typed);
    case SHT_COMPONENT: return field_of(base, name, typed);
    case SHT_VECTOR: return part_of(base, name, "xyz", typed);
    case SHT_COLOR: return part_of(base, name, "rgba", typed);
    case SHT_ANY: return plain(present(base) + "." + name, typed);
    default:
      throw wrong{quoted(base.typed) + " is " + kind_words(base.type.kind) + ", so it has no " +
                      quoted(name) + ".",
                  ""};
    }
  }

  piece entity_member(AstExprIndexName *node, const piece &base, const char *name, const std::string &typed) {
    bool self = is_self(node->expr), method = false;
    const sht_variable *own = self ? variable(name, false) : nullptr;
    if (own) return of_variable(own, typed);
    const sht_member *member = sht_find_member(name);
    if (member ? member->function : sht_find_function(names->env->registry, name, &method) && method)
      throw wrong{quoted(typed) + " is something to do, not a value.",
                  "Write it with a colon and brackets: " + quoted(base.typed + ":" + name + "()") + "."};
    if (member) return member_of(base, member, typed);
    if (sht_component(names, name)) return component_of(base, self, name, typed);
    if (!sct_good_name(name)) throw wrong{"Nothing here is called " + quoted(typed) + ".", ""};
    return foreign(base, self, name, typed);
  }

  // ---- Calls ----

  static void check_count(const std::string &typed, size_t given, size_t wanted) {
    if (given == wanted) return;
    throw wrong{quoted(typed) + " takes " + std::to_string(wanted) + (wanted == 1 ? " value" : " values") +
                    ", not " + std::to_string(given) + ".",
                ""};
  }

  piece library_call(AstExprCall *node, const sht_library *library, const char *name, sht_type *result) {
    if (node->self || !has_word(library->functions, name)) wrong_member(library, name, true);
    sht_kind kind = library->kind;
    if (kind == SHT_VECTOR && has_word(" magnitude dot angle ", name)) kind = SHT_NUMBER;
    if (kind == SHT_BOOL && !strcmp(name, "axis")) kind = SHT_NUMBER;
    if (kind == SHT_NUMBER && !strncmp(name, "is", 2)) kind = SHT_BOOL;
    if (kind == SHT_TEXT && !has_word(" lower upper ", name)) kind = SHT_ANY;
    *result = type_of(kind);
    const std::string full = std::string(library->name) + "." + name;
    return plain(full, full);
  }

  piece entity_call(AstExprCall *node, const piece &base, const char *name, sht_type *result) {
    bool method = false;
    const sht_member *member = sht_find_member(name);
    const spfx_function_info *function =
        member ? nullptr : sht_find_function(names->env->registry, name, &method);
    if (member ? !member->function : !function || !method) {
      known_names known(names);
      known.add_members(true);
      known.add_functions(true);
      throw wrong{"An entity can't do " + quoted(name) + ".", known.hint(name, base.typed + ":")};
    }
    const std::string typed = base.typed + ":" + name;
    if (!node->self)
      throw wrong{quoted(base.typed + "." + name) + " needs a colon.",
                  "Write " + quoted(typed + "(...)") + "."};
    if (function) check_count(typed, node->args.size, function->param_count - 1);
    *result = member ? type_of(member->kind, member->maybe) : sht_type_of(function->result);
    return plain(present(base) + ":" + name, typed);
  }

  piece named_call(AstExprCall *node, const char *name, sht_type *result) {
    if (variable(name, true))
      throw wrong{quoted(name) + " is a variable of this sheet, so it can't be called.", ""};
    bool method = false;
    const spfx_function_info *function = sht_find_function(names->env->registry, name, &method);
    if (function && method)
      throw wrong{quoted(name) + " needs an entity in front.",
                  "Write " + quoted("self:" + std::string(name) + "(...)") + "."};
    if (function) {
      check_count(name, node->args.size, function->param_count);
      *result = sht_type_of(function->result);
    } else if (!strcmp(name, "nearest")) {
      *result = type_of(SHT_ENTITY, true);
    } else if (!strcmp(name, "count")) {
      *result = type_of(SHT_NUMBER);
    } else if (!strcmp(name, "tostring")) {
      *result = type_of(SHT_TEXT);
    } else if (!strcmp(name, "print") && form == SHT_FORM_CALL && depth == 1) {
      *result = type_of(SHT_NIL, true);
    } else if (strcmp(name, "tonumber")) {
      if (sht_find_library(name))
        throw wrong{quoted(name) + " isn't a function itself.", "Write what you need from it after a dot."};
      if (has_word(" self dt ", name)) throw wrong{quoted(name) + " can't be called.", ""};
      unknown_name(name);
    }
    return plain(name, name);
  }

  piece callee(AstExprCall *node, sht_type *result) {
    if (AstExprGlobal *g = node->func->as<AstExprGlobal>()) return named_call(node, g->name.value, result);
    AstExprIndexName *member = node->func->as<AstExprIndexName>();
    if (!member)
      throw wrong{"Only something with a name can be called.",
                  "Write the name of a function before the brackets."};
    const char *name = member->index.value;
    if (const sht_library *library = library_of(member->expr))
      return library_call(node, library, name, result);
    piece base = print(member->expr);
    if (base.type.kind == SHT_ENTITY) return entity_call(node, base, name, result);
    if (!node->self || (base.type.kind != SHT_TEXT && base.type.kind != SHT_ANY))
      throw wrong{quoted(base.typed) + " is " + kind_words(base.type.kind) + ", so it can't do " +
                      quoted(name) + ".",
                  ""};
    // Luau takes `"a":upper()` for a mistake.
    if (base.constant) return plain("(" + base.code + "):" + name, "(" + base.typed + "):" + name);
    return plain(present(base) + ":" + name, base.typed + ":" + name);
  }

  piece call(AstExprCall *node) {
    if (node->typeArguments.size) refuse();
    sht_type result = {};
    const piece function = callee(node, &result);
    bool constants = true;
    std::string code, typed;
    for (size_t i = 0; i < node->args.size; i++) {
      piece arg = print(node->args.data[i]);
      constants = constants && arg.constant;
      code += (i ? ", " : "") + arg.code;
      typed += (i ? ", " : "") + arg.typed;
    }
    piece out = plain(function.code + "(" + code + ")", function.typed + "(" + typed + ")", result);
    if (constants && function.code == "vector.create") out.words = "(" + typed + ")";
    return out;
  }

  // ---- Everything else ----

  [[noreturn]] static void refuse() {
    throw wrong{"A value in a sheet can't hold that.",
                "It can calculate, compare and call functions. For anything more, use a script."};
  }

  std::string slice(const Location &at) const { // Of a single word on one line.
    size_t offset = 0;
    for (unsigned line = 0; line < at.begin.line; offset++)
      if (source.ptr[offset] == '\n') line++;
    return std::string(source.ptr + offset + at.begin.column, at.end.column - at.begin.column);
  }

  std::string quote(const AstArray<char> &text, char mark) const {
    return sht_quote(names->arena, spfx_str{text.data, text.size}, mark);
  }

  // A value of which only the truth counts. An entity is true if there is one, whichever way it says so.
  piece condition(AstExpr *expr) {
    if (AstExprGroup *group = expr->as<AstExprGroup>()) {
      piece inner = condition(group->expr);
      piece out = plain("(" + inner.code + ")", "(" + inner.typed + ")", inner.type);
      return out;
    }
    if (AstExprBinary *node = expr->as<AstExprBinary>())
      if (node->op == AstExprBinary::And || node->op == AstExprBinary::Or) return binary(node, true);
    piece out = print(expr);
    if (out.type.kind != SHT_ENTITY) return out;
    if (!out.words.empty()) {
      out.subject = out.words;
      out.predicate = "there";
    }
    if (out.type.nobody) {
      out.code = present(out) + ".alive";
      out.priority = SHT_WORD_BINDS;
      out.type = type_of(SHT_BOOL);
    }
    return out;
  }

  piece binary(AstExprBinary *node, bool as_condition = false) {
    static const int priorities[AstExprBinary::Op__Count] = {6, 6, 7, 7, 7, 7, 10, 5, 3, 3, 3, 3, 3, 3, 2, 1};
    bool either = node->op == AstExprBinary::Or;
    piece left = as_condition || node->op == AstExprBinary::And ? condition(node->left) : print(node->left);
    piece right = as_condition ? condition(node->right) : print(node->right);
    if (either && left.type.nobody) { // The left one counts only if there is one.
      piece out = plain("if " + present(left) + ".alive then " + left.code + " else " + right.code,
                        left.typed + " or " + right.typed);
      if (right.type.kind == SHT_ENTITY) out.type = right.type;
      out.priority = 0;
      return out;
    }
    if (node->op == AstExprBinary::CompareEq || node->op == AstExprBinary::CompareNe) {
      const piece &one = left.type.nobody ? left : right, &other = left.type.nobody ? right : left;
      if (one.type.nobody && other.type.kind == SHT_NIL) {
        bool equal = node->op == AstExprBinary::CompareEq;
        piece out = plain((equal ? "not " : "") + present(one) + ".alive",
                          left.typed + (equal ? " == " : " ~= ") + right.typed, type_of(SHT_BOOL));
        out.priority = equal ? SHT_NOT_BINDS : SHT_WORD_BINDS;
        return out;
      }
    }
    const std::string op = " " + toString(node->op) + " ";
    const sht_type a = left.type, b = right.type;
    sht_type type = {};
    if (node->op >= AstExprBinary::CompareNe && node->op <= AstExprBinary::CompareGe)
      type.kind = SHT_BOOL;
    else if (node->op == AstExprBinary::Concat)
      type.kind = SHT_TEXT;
    else if (node->op < AstExprBinary::Concat && a.kind == SHT_NUMBER && b.kind == SHT_NUMBER)
      type.kind = SHT_NUMBER;
    else if (node->op >= AstExprBinary::And && a.kind == b.kind && a.kind != SHT_COMPONENT)
      type = sht_type{a.kind, a.maybe || b.maybe, nullptr, a.nobody || b.nobody};
    piece out = plain(left.code + op + right.code, left.typed + op + right.typed, type);
    out.priority = priorities[node->op];
    return out;
  }

  piece unary(AstExprUnary *node) {
    piece inner = node->op == AstExprUnary::Op::Not ? condition(node->expr) : print(node->expr);
    const std::string sign = toString(node->op) + (node->op == AstExprUnary::Op::Not ? " " : "");
    // Two minus signs in a row would start a comment.
    if (node->op == AstExprUnary::Op::Minus && inner.code[0] == '-') {
      inner.code = "(" + inner.code + ")";
      inner.typed = "(" + inner.typed + ")";
    }
    piece out = plain(sign + inner.code, sign + inner.typed);
    bool number = inner.type.kind == SHT_NUMBER || node->op == AstExprUnary::Op::Len;
    if (node->op == AstExprUnary::Op::Not)
      out.type.kind = SHT_BOOL;
    else if (number || inner.type.kind == SHT_VECTOR)
      out.type.kind = number ? SHT_NUMBER : SHT_VECTOR;
    out.priority = SHT_NOT_BINDS;
    out.constant = node->op == AstExprUnary::Op::Minus && number && inner.constant;
    return out;
  }

  piece choice(AstExprIfElse *node) {
    if (!node->hasThen || !node->hasElse || node->conditionLocal) refuse();
    piece a = condition(node->condition), b = print(node->trueExpr), c = print(node->falseExpr);
    piece out = plain("if " + a.code + " then " + b.code + " else " + c.code,
                      "if " + a.typed + " then " + b.typed + " else " + c.typed);
    if (b.type.kind == c.type.kind && b.type.kind != SHT_COMPONENT)
      out.type = sht_type{b.type.kind, b.type.maybe || c.type.maybe, nullptr, b.type.nobody || c.type.nobody};
    out.priority = 0;
    return out;
  }

  // `[[` would start a long text.
  static std::string in_brackets(const std::string &key) { return (key[0] == '[' ? "[ " : "[") + key + "]"; }

  piece table(AstExprTable *node) {
    std::string code = "{", typed = "{";
    for (size_t i = 0; i < node->items.size; i++) {
      const AstExprTable::Item &item = node->items.data[i];
      const char *before = i ? ", " : " ";
      code += before;
      typed += before;
      if (item.kind == AstExprTable::Item::Kind::Record) { // The parser only takes a name here.
        AstExprConstantString *key = item.key->as<AstExprConstantString>();
        const std::string name(key->value.data, key->value.size);
        code += name + " = ";
        typed += name + " = ";
      } else if (item.kind == AstExprTable::Item::Kind::General) {
        piece key = print(item.key);
        code += in_brackets(key.code) + " = ";
        typed += in_brackets(key.typed) + " = ";
      }
      piece value = print(item.value);
      code += value.code;
      typed += value.typed;
    }
    const char *end = node->items.size ? " }" : "}";
    return plain(code + end, typed + end);
  }

  piece element(AstExprIndexExpr *node) {
    piece base = print(node->expr);
    if (base.type.kind != SHT_ANY)
      throw wrong{"Square brackets don't work on " + quoted(base.typed) + ".", "Write the name after a dot."};
    piece key = print(node->index);
    return plain(present(base) + in_brackets(key.code), base.typed + in_brackets(key.typed));
  }

  // `{{` in a text means something else.
  static std::string inserted(const std::string &value) {
    return value[0] == '{' ? "{(" + value + ")}" : "{" + value + "}";
  }

  piece text_with_values(AstExprInterpString *node) {
    std::string code = "`", typed = "`";
    for (size_t i = 0; i < node->strings.size; i++) {
      const std::string text = quote(node->strings.data[i], '`');
      code += text;
      typed += text;
      if (i >= node->expressions.size) break;
      piece value = print(node->expressions.data[i]);
      code += inserted(value.code);
      typed += inserted(value.typed);
    }
    return plain(code + "`", typed + "`", type_of(SHT_TEXT));
  }

  piece constant(AstExpr *expr) {
    piece out;
    out.constant = true;
    if (expr->is<AstExprConstantNil>()) {
      out.code = "nil";
      out.type = type_of(SHT_NIL, true);
    } else if (AstExprConstantBool *truth = expr->as<AstExprConstantBool>()) {
      out.code = truth->value ? "true" : "false";
      out.type.kind = SHT_BOOL;
    } else if (expr->is<AstExprConstantNumber>()) {
      out.code = slice(expr->location);
      out.type.kind = SHT_NUMBER;
    } else if (AstExprConstantString *text = expr->as<AstExprConstantString>()) {
      out.code = "\"" + quote(text->value, '"') + "\"";
      out.type.kind = SHT_TEXT;
    } else {
      refuse();
    }
    out.typed = out.code;
    return out;
  }

  piece print(AstExpr *expr) {
    struct level {
      int &value;
      explicit level(int &v) : value(v) { value++; }
      level(const level &) = delete;
      level &operator=(const level &) = delete;
      ~level() { value--; }
    } deeper(depth);
    if (depth > max_depth)
      throw wrong{"This value is too complicated.", "Calculate parts of it into variables first."};
    if (AstExprGroup *node = expr->as<AstExprGroup>()) {
      piece out = print(node->expr);
      out.code = "(" + out.code + ")";
      out.typed = "(" + out.typed + ")";
      out.priority = SHT_WORD_BINDS;
      out.at = place::none;
      return out;
    }
    if (AstExprGlobal *node = expr->as<AstExprGlobal>()) return global(node->name.value);
    if (AstExprIndexName *node = expr->as<AstExprIndexName>()) return index(node);
    if (AstExprCall *node = expr->as<AstExprCall>()) return call(node);
    if (AstExprBinary *node = expr->as<AstExprBinary>()) return binary(node);
    if (AstExprUnary *node = expr->as<AstExprUnary>()) return unary(node);
    if (AstExprIfElse *node = expr->as<AstExprIfElse>()) return choice(node);
    if (AstExprTable *node = expr->as<AstExprTable>()) return table(node);
    if (AstExprInterpString *node = expr->as<AstExprInterpString>()) return text_with_values(node);
    if (AstExprIndexExpr *node = expr->as<AstExprIndexExpr>()) return element(node);
    return constant(expr);
  }

  // ---- Results ----

  static void check_target(const piece &value) {
    if (value.at == place::writable || value.at == place::foreign) return;
    if (value.at == place::vector_part)
      throw wrong{
          "One part of " + quoted(value.typed.substr(0, value.typed.size() - 2)) + " can't be changed alone.",
          value.part_hint.empty() ? "Set all of it at once." : "Write " + quoted(value.part_hint) + "."};
    if (value.type.kind == SHT_COMPONENT)
      throw wrong{quoted(value.typed) + " is a whole component.", "Write one of its fields after a dot."};
    throw wrong{quoted(value.typed) + " can't be changed.",
                "Write a variable of the sheet, or something like `self.x`."};
  }

  void finish(const piece &value, sht_value *out) const {
    bas_arena *arena = names->arena;
    auto keep = [arena](const std::string &text) -> const char * {
      return text.empty() ? nullptr : bas_arena_strdup(arena, spfx_str{text.data(), text.size()});
    };
    *out = sht_value{};
    out->code = keep(value.code);
    out->typed = keep(value.typed);
    out->words = keep(value.words);
    out->subject = keep(value.subject);
    out->predicate = keep(value.predicate);
    if (value.at == place::foreign) {
      out->owner = keep(value.owner);
      out->field = keep(value.field);
    }
    out->type = value.type;
    out->priority = value.priority;
    out->constant = value.constant;
  }
};

size_t offset_of(spfx_str text, Position at) {
  size_t offset = 0;
  for (unsigned line = 0; line < at.line && offset < text.len; offset++)
    if (text.ptr[offset] == '\n') line++;
  return offset + at.column;
}

// The text's first letter from here on that isn't a space, or its end.
size_t skip_spaces(spfx_str text, size_t i) {
  while (i < text.len && strchr(" \t\r\n", text.ptr[i])) i++;
  return i;
}

std::string shown(spfx_str text) {
  std::string start = text.len > 40 ? "This value" : quoted(std::string(text.ptr, text.len));
  for (char &c : start)
    if (static_cast<unsigned char>(c) < ' ') c = ' ';
  return start;
}

wrong more_than_one(spfx_str text, size_t offset) {
  if (offset < text.len && text.ptr[offset] == '=')
    return {shown(text) + " isn't a value.",
            "To compare, write ==. To change something, use the action `set`."};
  return {shown(text) + " is more than one value.",
          "Put an operator such as + or .. between them, or remove one."};
}

// What the parser found wrong, in the words of someone who writes a value and not a file.
wrong parse_problem(const ParseNodeResult<AstExpr> &parsed, spfx_str text) {
  const std::string start = shown(text);
  if (parsed.errors.empty()) return {start + " isn't one value.", ""};
  const ParseError &error = parsed.errors.front();
  const std::string message = error.getMessage();
  const size_t offset = offset_of(text, error.getLocation().begin);
  if (message == "Expected end of file") {
    size_t before = BAS_MIN(offset, text.len); // Of the token it skipped.
    while (before && strchr(" \t\r\n", text.ptr[before - 1])) before--;
    return more_than_one(text, before ? before - 1 : 0);
  }
  if (offset >= text.len || message.find("<eof>") != std::string::npos)
    return {start + " isn't finished.", "Something is missing at the end."};
  return {start + " can't be read. " + sct_sentence(message), ""};
}

bool fail(sht_names *names, const wrong &error) {
  names->problem = bas_arena_strdup(names->arena, spfx_str{error.problem.data(), error.problem.size()});
  names->hint = error.hint.empty()
                    ? nullptr
                    : bas_arena_strdup(names->arena, spfx_str{error.hint.data(), error.hint.size()});
  return false;
}

piece read(printer &out, spfx_str text) {
  if (text.len > SHT_MAX_VALUE)
    throw wrong{"This value is too long.", "Calculate parts of it into variables first."};
  if (!bas_utf8_valid(text) || (text.len && memchr(text.ptr, 0, text.len)))
    throw wrong{"This isn't plain text.", ""};
  if (skip_spaces(text, 0) == text.len)
    throw wrong{"The value is empty.", "Write a number, a text in quotes, or the name of a variable."};
  Allocator allocator;
  AstNameTable name_table(allocator);
  ParseNodeResult<AstExpr> parsed = Parser::parseExpr(text.ptr, text.len, name_table, allocator);
  // The parser skips one token before it looks whether the text ends, so what follows is checked here.
  if (parsed.root) {
    size_t rest = skip_spaces(text, offset_of(text, parsed.root->location.end));
    if (rest < text.len) throw more_than_one(text, rest);
  }
  if (!parsed.errors.empty() || !parsed.root) throw parse_problem(parsed, text);
  out.source = text;
  piece value = out.form == SHT_FORM_CONDITION ? out.condition(parsed.root) : out.print(parsed.root);
  if (out.form == SHT_FORM_CALL && !parsed.root->is<AstExprCall>())
    throw wrong{quoted(value.typed) + " doesn't do anything.", "Write a call, such as `print(\"hi\")`."};
  if (out.form == SHT_FORM_TARGET) out.check_target(value);
  return value;
}

} // namespace

static bool read_here(sht_names *names, sht_form form, spfx_str text, sht_value *out) {
  try {
    printer from = {names, text, form};
    from.finish(read(from, text), out);
    if (!from.warning.empty()) fail(names, wrong{from.warning, from.warning_hint});
    return true;
  } catch (const wrong &error) {
    return fail(names, error);
  } catch (const std::exception &) {
    return fail(names, wrong{"This value is too complicated.", ""});
  }
}

bool sht_read_value(sht_names *names, sht_form form, spfx_str text, sht_value *out) {
  names->problem = names->hint = nullptr;
  // Until the value turns out to be one, it's shown as it was typed.
  *out = sht_value{};
  out->typed = sht_quote(names->arena, spfx_str{text.ptr, BAS_MIN(text.len, size_t(SHT_MAX_VALUE))}, 0);
  if (text.len <= shallow) return read_here(names, form, text, out);
  bool ok = false;
  if (sct_deep([&] { ok = read_here(names, form, text, out); }, nullptr)) return ok;
  names->problem = "This value can't be read, because the system has no thread left.";
  names->hint = "Close other programs and try again.";
  return false;
}
