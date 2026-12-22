// Runs Luau's type checker over one script and says in plain words what it found.
//
// It uses the checker's new solver. The old one refuses the `read` properties of the definitions.
#include "script/luau_shim.h"

#include "Luau/BuiltinDefinitions.h"
#include "Luau/Error.h"
#include "Luau/Frontend.h"
#include "Luau/ToString.h"
#include "Luau/Type.h"

#include <algorithm>

using namespace Luau;

namespace {

const double time_limit = 5; // Seconds for one file. A usual one takes a few milliseconds.
const size_t most_errors = 100;
const char *const module_name = "script";

// Gives the checker the one file it's asked about. Everything else doesn't exist.
struct one_file : FileResolver {
  std::string text;
  std::optional<SourceCode> readSource(const ModuleName &name) override {
    if (name != module_name) return std::nullopt;
    return SourceCode{text, SourceCode::Module};
  }
};

// ---- Types in words ----

std::string in_words(TypeId type);

std::string extern_in_words(const ExternType *type) {
  const std::string &name = type->name;
  if (name == "vector") return "a vector";
  if (name == "Color") return "a color";
  if (name == "Entity") return "an entity";
  if (name == "Image") return "an image";
  return "a " + name;
}

bool is_nil(TypeId type) {
  const PrimitiveType *primitive = get<PrimitiveType>(follow(type));
  return primitive && primitive->type == PrimitiveType::NilType;
}

std::string union_in_words(const UnionType *type, TypeId whole) {
  std::string words;
  bool optional = false;
  size_t parts = 0;
  for (TypeId option : type->options) {
    if (is_nil(option)) {
      optional = true;
      continue;
    }
    if (parts++) words += " or ";
    words += in_words(option);
  }
  if (!parts || parts > 4) return "'" + toString(whole) + "'";
  return optional ? words + " or nothing (nil)" : words;
}

std::string in_words(TypeId type) {
  type = follow(type);
  if (const PrimitiveType *primitive = get<PrimitiveType>(type)) {
    switch (primitive->type) {
    case PrimitiveType::NilType: return "nothing (nil)";
    case PrimitiveType::Boolean: return "true or false";
    case PrimitiveType::Number: return "a number";
    case PrimitiveType::String: return "a text";
    case PrimitiveType::Function: return "a function";
    case PrimitiveType::Table: return "a table";
    default: break;
    }
  }
  if (const SingletonType *single = get<SingletonType>(type)) {
    if (const StringSingleton *text = get<StringSingleton>(single)) return "the text \"" + text->value + "\"";
    return "true or false";
  }
  if (const ExternType *known = get<ExternType>(type)) return extern_in_words(known);
  if (get<FunctionType>(type)) return "a function";
  if (const TableType *table = get<TableType>(type); table && !table->name) return "a table";
  if (const UnionType *options = get<UnionType>(type)) return union_in_words(options, type);
  return "'" + toString(type) + "'";
}

// Every property that a type has, by name.
struct properties {
  std::vector<std::pair<std::string, const Property *>> all;
  bool is_self = false; // The type of a script's `self`.
  const ExternType *known = nullptr;

  explicit properties(TypeId type) { collect(type, 0); }

  void add(const std::map<Name, Property> &props) {
    for (const auto &pair : props) all.emplace_back(pair.first, &pair.second);
  }

  void collect(TypeId type, int depth) {
    type = follow(type);
    if (depth > 8) return;
    if (const TableType *table = get<TableType>(type)) {
      add(table->props);
      is_self = is_self || table->props.count("run_once");
    } else if (const ExternType *extern_type = get<ExternType>(type)) {
      known = known ? known : extern_type;
      add(extern_type->props);
      if (extern_type->parent) collect(*extern_type->parent, depth + 1);
    } else if (const MetatableType *meta = get<MetatableType>(type)) {
      collect(meta->table, depth + 1);
    } else if (const IntersectionType *parts = get<IntersectionType>(type)) {
      for (TypeId part : parts->parts) collect(part, depth + 1);
    }
  }

  const Property *find(const std::string &name) const {
    for (const auto &pair : all)
      if (pair.first == name) return pair.second;
    return nullptr;
  }

  const char *nearest(const std::string &name) const {
    std::vector<const char *> names;
    for (const auto &pair : all) names.push_back(pair.first.c_str());
    return sct_nearest(name.c_str(), names.data(), names.size());
  }
};

// ---- Errors in words ----

struct told {
  const char *code = "script.type";
  std::string message, hint;
};

std::string near_hint(const char *near) {
  return near ? std::string("Did you mean `") + near + "`?" : std::string();
}

// The names of locals and parameters, for suggestions.
struct local_names : AstVisitor {
  std::vector<const char *> names;
  bool type_function = false;

  void add(AstLocal *local) { names.push_back(local->name.value); }
  bool visit(AstStatLocal *node) override {
    for (AstLocal *local : node->vars) add(local);
    return true;
  }
  bool visit(AstStatLocalFunction *node) override {
    add(node->name);
    return true;
  }
  bool visit(AstExprFunction *node) override {
    for (AstLocal *local : node->args) add(local);
    return true;
  }
  bool visit(AstStatFor *node) override {
    add(node->var);
    return true;
  }
  bool visit(AstStatForIn *node) override {
    for (AstLocal *local : node->vars) add(local);
    return true;
  }
  bool visit(AstStatTypeFunction *) override {
    type_function = true;
    return false;
  }
};

// The part before the dot or bracket of the expression at a place.
struct owner_finder : AstVisitor {
  Location at;
  AstExpr *owner = nullptr;

  explicit owner_finder(const Location &where) : at(where) {}
  bool found(AstExpr *node, AstExpr *before) {
    if (node->location == at) owner = before;
    return true;
  }
  bool visit(AstExprIndexName *node) override { return found(node, node->expr); }
  bool visit(AstExprIndexExpr *node) override { return found(node, node->expr); }
};

struct translator {
  const sct_source &source;
  std::vector<const char *> names; // Globals and locals.
  AstStatBlock *root = nullptr;
  ModulePtr module = nullptr;

  // The source at a place, if it's short enough to repeat.
  std::string text_at(const Location &at) const {
    if (at.begin.line != at.end.line) return std::string();
    const char *start = source.text.ptr, *end = start + source.text.len;
    for (unsigned line = 0; line < at.begin.line && start < end; start++) line += *start == '\n';
    size_t left = static_cast<size_t>(end - start), length = at.end.column - at.begin.column;
    if (at.begin.column > left || length > left - at.begin.column || length > 60) return std::string();
    return std::string(start + at.begin.column, length);
  }

  told no_property(TypeId type, const std::string &name) const {
    properties props(type);
    told out;
    out.code = "script.unknown-field";
    out.hint = near_hint(props.nearest(name));
    std::string has_no = " has no \"" + name + "\".";
    if (props.is_self) {
      out.message = "This script has no field \"" + name + "\".";
      if (out.hint.empty()) out.hint = "Add it to spfx.fields to use it.";
    } else if (props.known) {
      std::string owner = extern_in_words(props.known);
      owner[0] = 'A';
      out.message = owner + has_no;
    } else {
      out.message = "This" + (get<TableType>(follow(type)) ? " table" + has_no : has_no);
    }
    return out;
  }

  told wrong_access(const PropertyAccessViolation &error) const {
    properties props(error.table);
    if (!props.find(error.key)) return no_property(error.table, error.key);
    told out;
    out.message = "\"" + error.key + "\" can only be read.";
    if (props.known && props.known->name == "vector")
      out.hint =
          "A vector can't be changed in place. Set the whole vector, or a part of it such as `x` of an "
          "entity or `size_x` of a sprite.";
    return out;
  }

  told unknown_name(const UnknownSymbol &error) const {
    told out;
    out.code = "script.unknown-name";
    if (error.context == UnknownSymbol::Type) {
      out.message = "There's no type called \"" + error.name + "\".";
      return out;
    }
    out.message = "There's nothing called \"" + error.name + "\".";
    out.hint = near_hint(sct_nearest(error.name.c_str(), names.data(), names.size()));
    if (error.name == "require") {
      out.message = "Scripts can't use require yet.";
      out.hint = "Keep the code in one file for now.";
    }
    return out;
  }

  told wrong_count(const CountMismatch &error, const Location &at) const {
    told out;
    if (error.context != CountMismatch::Arg) {
      out.message = "This gives " + std::to_string(error.actual) + " values, but " +
                    std::to_string(error.expected) + " are needed.";
      return out;
    }
    // In self:run(...) the value before the colon counts as the first. Nobody writes it, so nobody counts it.
    std::string called = text_at(at);
    size_t mark = called.find_last_of(".:");
    size_t hidden = mark != std::string::npos && called[mark] == ':' && error.expected && error.actual;
    size_t least = error.expected - hidden, most = error.maximum ? *error.maximum - hidden : least;
    out.message = called.empty() || called.find('(') != std::string::npos ? "This call" : "`" + called + "`";
    out.message += " needs " + (error.isVariadic ? "at least " + std::to_string(least)
                                : most > least   ? std::to_string(least) + " to " + std::to_string(most)
                                                 : std::to_string(least));
    out.message += (error.isVariadic ? least : most) == 1 ? " value, but gets " : " values, but gets ";
    out.message += std::to_string(error.actual - hidden) + ".";
    return out;
  }

  // Luau names all of `a.b.c`, also when `a.b` is what can be nil.
  Location missing(const OptionalValueAccess &error, const Location &at) const {
    owner_finder finder(at);
    if (root) root->visit(&finder);
    const TypeId *type = finder.owner && module ? module->astTypes.find(finder.owner) : nullptr;
    return type && follow(*type) == follow(error.optional) ? finder.owner->location : at;
  }

  told tell(const TypeError &error) const {
    told out;
    if (const UnknownProperty *e = get<UnknownProperty>(error)) return no_property(e->table, e->key);
    if (const UnknownPropButFoundLikeProp *e = get<UnknownPropButFoundLikeProp>(error))
      return no_property(e->table, e->key);
    if (const CannotExtendTable *e = get<CannotExtendTable>(error);
        e && e->context == CannotExtendTable::Property)
      return no_property(e->tableType, e->prop);
    if (const PropertyAccessViolation *e = get<PropertyAccessViolation>(error)) return wrong_access(*e);
    if (const UnknownSymbol *e = get<UnknownSymbol>(error)) return unknown_name(*e);
    if (const CountMismatch *e = get<CountMismatch>(error)) return wrong_count(*e, error.location);
    if (const OptionalValueAccess *e = get<OptionalValueAccess>(error)) {
      std::string value = text_at(missing(*e, error.location));
      out.code = "script.maybe-nil";
      out.message = (value.empty() ? "This" : "`" + value + "`") + " can be nothing (nil).";
      out.hint = value.empty() ? "Check it first." : "Check it first: `if " + value + " then`.";
      return out;
    }
    if (const TypeMismatch *e = get<TypeMismatch>(error)) {
      out.message =
          "This has to be " + in_words(e->wantedType) + ", but it's " + in_words(e->givenType) + ".";
      return out;
    }
    if (const CannotCallNonFunction *e = get<CannotCallNonFunction>(error)) {
      out.message = "Only functions can be called, and this is " + in_words(e->ty) + ".";
      return out;
    }
    if (get<CodeTooComplex>(error) || get<UnificationTooComplex>(error) ||
        get<NormalizationTooComplex>(error)) {
      out.code = "script.too-complex";
      out.message = "This is too complex to check.";
      out.hint = "Split it into smaller steps, or give its values types.";
      return out;
    }
    out.message = sct_sentence(toString(error));
    return out;
  }
};

// Finds entities used as conditions. Only nil and false are false in Luau, so an entity field that isn't set
// and an entity that is gone both count as true. Values that can be nil are fine: they have another type, or
// they are locals that begin as nil, as the variables of a compiled sheet do.
struct condition_finder : AstVisitor {
  const Module &module;
  std::vector<AstExpr *> found;
  std::vector<const AstLocal *> begin_as_nil;
  explicit condition_finder(const Module &checked) : module(checked) {}

  bool visit(AstStatLocal *node) override {
    for (size_t i = 0; i < node->vars.size; i++)
      if (!node->values.size || (i < node->values.size && sct_plain(node->values.data[i])->is<AstExprConstantNil>()))
        begin_as_nil.push_back(node->vars.data[i]);
    return true;
  }

  void look(AstExpr *condition) {
    AstExpr *expr = sct_plain(condition);
    AstExprBinary *both = expr->as<AstExprBinary>();
    if (both && (both->op == AstExprBinary::And || both->op == AstExprBinary::Or)) {
      look(both->right); // visit() looks at the left one.
      return;
    }
    if (AstExprLocal *local = expr->as<AstExprLocal>();
        local && std::find(begin_as_nil.begin(), begin_as_nil.end(), local->local) != begin_as_nil.end())
      return;
    const TypeId *type = module.astTypes.find(expr);
    const ExternType *known = type ? get<ExternType>(follow(*type)) : nullptr;
    if (known && known->name == "Entity") found.push_back(expr);
  }
  bool visit(AstStatIf *node) override {
    look(node->condition);
    return true;
  }
  bool visit(AstStatWhile *node) override {
    look(node->condition);
    return true;
  }
  bool visit(AstStatRepeat *node) override {
    look(node->condition);
    return true;
  }
  bool visit(AstExprIfElse *node) override {
    look(node->condition);
    return true;
  }
  bool visit(AstExprBinary *node) override {
    if (node->op == AstExprBinary::And || node->op == AstExprBinary::Or) look(node->left);
    return true;
  }
  bool visit(AstExprUnary *node) override {
    if (node->op == AstExprUnary::Op::Not) look(node->expr);
    return true;
  }
};

// The runtime's sandbox doesn't have these.
void remove_names(GlobalTypes &globals) {
  static const char *const gone[] = {"getfenv",    "setfenv", "newproxy", "gcinfo", "collectgarbage",
                                     "loadstring", "require", "os",       "debug"};
  static const char *const members[][2] = {{"math", "randomseed"}, {"coroutine", "finally"}};
  auto &bindings = globals.globalScope->bindings;
  for (const char *name : gone)
    if (AstName known = globals.globalNames.names->get(name); known.value) bindings.erase(known);
  for (auto &member : members) {
    AstName library = globals.globalNames.names->get(member[0]);
    auto found = library.value ? bindings.find(library) : bindings.end();
    if (found == bindings.end()) continue;
    if (TableType *table = getMutable<TableType>(follow(found->second.typeId))) table->props.erase(member[1]);
  }
}

} // namespace

struct sct_checker {
  one_file files;
  NullConfigResolver config;
  Frontend frontend;
  std::vector<const char *> globals; // Owned by the frontend.

  static FrontendOptions options() {
    FrontendOptions out;
    out.moduleTimeLimitSec = time_limit;
    out.retainFullTypeGraphs = true; // The words for an error look at types. Forgotten after each file.
    return out;
  }
  sct_checker() : frontend(SolverMode::New, &files, &config, options()) {
    config.defaultConfig.mode = Mode::Strict;
    registerBuiltinGlobals(frontend, frontend.globals);
  }
};

static sct_checker *create_here(spfx_str definitions, spfx_diag_sink diag) {
  const sct_source source = {{0}, nullptr, definitions};
  sct_reporter out = {source, diag};
  const char *hint = "Look at the names of the project's components and functions.";
  try {
    auto checker = std::make_unique<sct_checker>();
    GlobalTypes &globals = checker->frontend.globals;
    unfreeze(globals.globalTypes);
    LoadDefinitionFileResult loaded = checker->frontend.loadDefinitionFile(
        globals, globals.globalScope, std::string_view(definitions.ptr, definitions.len), "spfx", false);
    if (!loaded.success) {
      Location at;
      std::string problem = "The checker refused them.";
      if (!loaded.parseResult.errors.empty()) {
        at = loaded.parseResult.errors[0].getLocation();
        problem = sct_sentence(loaded.parseResult.errors[0].getMessage());
      } else if (loaded.module && !loaded.module->errors.empty()) {
        at = loaded.module->errors[0].location;
        problem = sct_sentence(toString(loaded.module->errors[0]));
      }
      out.report(SPFX_ERROR, "script.definitions", at, hint,
                 "The definitions for scripts are wrong. " + problem);
      return nullptr;
    }
    remove_names(globals);
    freeze(globals.globalTypes);
    for (const auto &binding : globals.globalScope->bindings)
      if (binding.first.global.value) checker->globals.push_back(binding.first.global.value);
    // The table has no fixed order, and a suggestion must be the same every time.
    std::sort(checker->globals.begin(), checker->globals.end(),
              [](const char *a, const char *b) { return strcmp(a, b) < 0; });
    return checker.release();
  } catch (const std::exception &) {
    out.report(SPFX_ERROR, "script.definitions", Location(), hint,
               "The definitions for scripts can't be used.");
  }
  return nullptr;
}

sct_checker *sct_checker_create(spfx_str definitions, spfx_diag_sink diag) {
  const sct_source source = {{0}, nullptr, definitions};
  sct_reporter out = {source, diag};
  sct_checker *made = nullptr;
  sct_deep([&] { made = create_here(definitions, diag); }, &out);
  return made;
}

void sct_checker_destroy(sct_checker *checker) {
  delete checker;
}

static size_t run(sct_checker *checker, const sct_source *source, const sct_reporter &out) {
  Frontend &frontend = checker->frontend;
  checker->files.text.assign(source->text.len ? source->text.ptr : "", source->text.len);

  frontend.parse(module_name);
  SourceModule *parsed = frontend.getSourceModule(module_name);
  if (parsed && !parsed->parseErrors.empty()) { // The first one causes most of the others.
    const ParseError &error = parsed->parseErrors.front();
    out.report(SPFX_ERROR, "script.syntax", error.getLocation(), nullptr, sct_sentence(error.getMessage()));
    return 1;
  }
  translator words = {*source, checker->globals};
  if (parsed && parsed->root) {
    local_names locals;
    parsed->root->visit(&locals);
    // They would run code inside the checker, without the limits scripts have.
    if (locals.type_function) {
      out.report(SPFX_ERROR, "script.type", Location(), "Write the type out instead.",
                 "Scripts can't define type functions.");
      return 1;
    }
    words.names.insert(words.names.end(), locals.names.begin(), locals.names.end());
  }

  CheckResult result = frontend.check(module_name);
  if (!result.timeoutHits.empty()) {
    out.report(SPFX_ERROR, "script.too-complex", Location(), "Split it, or give its values types.",
               "Checking this script takes too long.");
    return 1;
  }
  std::stable_sort(result.errors.begin(), result.errors.end(), [](const TypeError &a, const TypeError &b) {
    return a.location.begin < b.location.begin;
  });
  words.root = parsed ? parsed->root : nullptr;
  words.module = frontend.moduleResolver.getModule(module_name);
  size_t count = 0;
  for (const TypeError &error : result.errors) {
    if (error.moduleName != module_name) continue;
    if (count == most_errors) break;
    told problem = words.tell(error);
    out.report(SPFX_ERROR, problem.code, error.location,
               problem.hint.empty() ? nullptr : problem.hint.c_str(), problem.message);
    count++;
  }
  if (parsed && parsed->root && words.module) {
    condition_finder conditions(*words.module);
    parsed->root->visit(&conditions);
    for (AstExpr *entity : conditions.found) {
      std::string value = words.text_at(entity->location);
      bool simple = !value.empty() && value.find('(') == std::string::npos;
      out.report(SPFX_WARNING, "script.always-true", entity->location,
                 simple ? ("Write `" + value + ".alive`.").c_str() : "Ask for its `alive`.",
                 (simple ? "`" + value + "`" : "This") + " counts as true even if there is no entity.");
    }
  }
  return count;
}

static size_t run_here(sct_checker *checker, const sct_source *source, spfx_diag_sink diag) {
  sct_reporter out = {*source, diag};
  size_t count = 0;
  try {
    count = run(checker, source, out);
  } catch (const std::exception &) {
    out.report(SPFX_ERROR, "script.too-complex", Location(), "Split it into smaller functions.",
               "This script can't be checked.");
    count = 1;
  }
  try {
    checker->frontend.clear(); // Keeps the definitions and forgets the file.
  } catch (const std::exception &) {
    // Nothing was found to forget.
  }
  return count;
}

size_t sct_checker_run(sct_checker *checker, const sct_source *source, spfx_diag_sink diag) {
  sct_reporter out = {*source, diag};
  size_t count = 1;
  sct_deep([&] { count = run_here(checker, source, diag); }, &out);
  return count;
}
