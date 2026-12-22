// Finds functions of a script that look like callbacks but will never be called.
#include "script/luau_shim.h"

using namespace Luau;

namespace {

// What a function is called through: every name after a dot or colon, except where a function is defined.
struct use_finder : AstVisitor {
  std::vector<std::string> used;
  bool visit(AstExprIndexName *node) override {
    used.push_back(node->index.value);
    return true;
  }
  bool visit(AstStatFunction *node) override {
    node->func->visit(this);
    return false;
  }
  bool visit(AstStatAssign *node) override {
    for (AstExpr *target : node->vars) {
      AstExprIndexName *index = target->as<AstExprIndexName>();
      (index ? index->expr : target)->visit(this);
    }
    for (AstExpr *value : node->values) value->visit(this);
    return false;
  }
  bool has(const char *name) const {
    for (const std::string &other : used)
      if (other == name) return true;
    return false;
  }
};

struct callback_checker : sct_reporter {
  const char *module;
  const use_finder &uses;

  static const char *meant(const char *name) {
    static const char *const callbacks[] = {"start", "tick", "frame"};
    static const char *const others[][2] = {
        {"update", "tick"},      {"fixed_update", "tick"}, {"physics_process", "tick"}, {"process", "tick"},
        {"step", "tick"},        {"late_update", "frame"}, {"draw", "frame"},           {"render", "frame"},
        {"init", "start"},       {"ready", "start"},       {"awake", "start"},          {"begin", "start"},
        {"begin_play", "start"},
    };
    std::string plain_name;
    for (const char *c = name; *c; c++) { // FixedUpdate, _process and on_start are the same habit.
      bool capital = *c >= 'A' && *c <= 'Z';
      if (capital && !plain_name.empty() && plain_name.back() != '_') plain_name += '_';
      plain_name += capital ? static_cast<char>(*c - 'A' + 'a') : *c;
    }
    while (!plain_name.empty() && plain_name[0] == '_') plain_name.erase(0, 1);
    if (!plain_name.compare(0, 3, "on_")) plain_name.erase(0, 3);
    for (auto &pair : others)
      if (plain_name == pair[0]) return pair[1];
    return sct_nearest(plain_name.c_str(), callbacks, 3);
  }

  void check(const char *name, const Location &at, AstExprFunction *function) const {
    bool callback = !strcmp(name, "start") || !strcmp(name, "tick") || !strcmp(name, "frame");
    bool takes_self = function->self || (function->args.size && function->args.data[0]->name == "self");
    std::string form = std::string("function ") + module + "." + name + "(self: Self" +
                       (strcmp(name, "tick") && strcmp(name, "frame") ? ")" : ", dt: number)");
    if (!takes_self) {
      if (callback && function->args.size)
        report(SPFX_WARNING, "script.callback", at, ("Write `" + form + "`.").c_str(),
               std::string("The first value `") + name + "` gets is `self`, not `" +
                   function->args.data[0]->name.value + "`.");
      return;
    }
    if (!callback && !uses.has(name)) {
      if (const char *near = meant(name)) {
        report(SPFX_WARNING, "script.callback", at, (std::string("Did you mean `") + near + "`?").c_str(),
               std::string("Nothing calls `") + name + "`.");
        return;
      }
      if (!strncmp(name, "on_", 3)) {
        report(SPFX_WARNING, "script.callback", at, "Scripts can use start, tick and frame.",
               std::string("Nothing calls `") + name + "`: scripts can't react to events yet.");
        return;
      }
    }
    if (function->self || !function->args.data[0]->annotation)
      report(SPFX_WARNING, "script.untyped-self", at,
             callback ? ("Write `" + form + "`.").c_str()
                      : "Write `self: Self` as the first value in brackets.",
             "`self` has no type here, so misspelled names in it aren't noticed.");
  }

  // expr is `Module.name`.
  void check_named(AstExpr *expr, AstLocal *owner, AstExprFunction *function) const {
    AstExprIndexName *index = expr->as<AstExprIndexName>();
    AstExprLocal *local = index ? index->expr->as<AstExprLocal>() : nullptr;
    if (local && local->local == owner) check(index->index.value, index->indexLocation, function);
  }
};

} // namespace

static void check_here(const sct_source *source, spfx_diag_sink diag) {
  try {
    if (source->text.len > SCT_MAX_SOURCE) return;
    Allocator allocator;
    AstNameTable name_table(allocator);
    const char *text = source->text.len ? source->text.ptr : "";
    ParseResult parsed = Parser::parse(text, source->text.len, name_table, allocator, {});
    if (!parsed.root || !parsed.errors.empty() || !parsed.root->body.size) return;
    AstStatReturn *last = parsed.root->body.data[parsed.root->body.size - 1]->as<AstStatReturn>();
    AstExprLocal *module =
        last && last->list.size ? sct_plain(last->list.data[0])->as<AstExprLocal>() : nullptr;
    if (!module) return;
    use_finder uses;
    parsed.root->visit(&uses);
    callback_checker checker = {{*source, diag}, module->local->name.value, uses};
    for (AstStat *stat : parsed.root->body) {
      if (AstStatFunction *function = stat->as<AstStatFunction>()) {
        checker.check_named(function->name, module->local, function->func);
      } else if (AstStatAssign *assign = stat->as<AstStatAssign>()) {
        for (size_t i = 0; i < assign->vars.size && i < assign->values.size; i++)
          if (AstExprFunction *value = sct_plain(assign->values.data[i])->as<AstExprFunction>())
            checker.check_named(assign->vars.data[i], module->local, value);
      }
    }
  } catch (const std::exception &) {
    // These are only warnings. Compiling the same file reports that it is too large.
  }
}

void sct_check_callbacks(const sct_source *source, spfx_diag_sink diag) {
  sct_deep([&] { check_here(source, diag); }, nullptr); // Compiling it reports that there is no thread.
}
