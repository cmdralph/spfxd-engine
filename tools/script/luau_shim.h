// Shared by the files that see Luau's C++. Nothing here may be included from C.
#ifndef SCT_LUAU_SHIM_H
#define SCT_LUAU_SHIM_H

#include "script/shim.h"

#include "Luau/Parser.h"

#include <exception>
#include <string>
#include <vector>

// An expression without brackets and type casts around it.
inline Luau::AstExpr *sct_plain(Luau::AstExpr *expr) {
  using namespace Luau;
  for (;;) {
    if (AstExprGroup *group = expr->as<AstExprGroup>())
      expr = group->expr;
    else if (AstExprTypeAssertion *cast = expr->as<AstExprTypeAssertion>())
      expr = cast->expr;
    else
      return expr;
  }
}

// Reports problems of one file.
struct sct_reporter {
  const sct_source &source;
  spfx_diag_sink sink;

  void report(spfx_severity severity, const char *code, const Luau::Location &at, const char *hint,
              const std::string &message) const {
    spfx_diag diag = {};
    diag.severity = severity;
    diag.code = code;
    diag.hint = hint;
    diag.path = source.path;
    diag.asset = source.id;
    diag.line = static_cast<int>(at.begin.line) + 1;
    diag.column = static_cast<int>(at.begin.column) + 1;
    bas_report(sink, diag, "%s", message.c_str());
  }
};

// The same for a C++ function object, which must not throw. Reports it if there is no thread.
template <class Work> bool sct_deep(Work work, const sct_reporter *out) {
  if (sct_on_deep_stack([](void *user) { (*static_cast<Work *>(user))(); }, &work)) return true;
  if (out)
    out->report(SPFX_ERROR, "script.no-thread", Luau::Location(), "Close other programs and try again.",
                "The script can't be read, because the system has no thread left.");
  return false;
}

// Luau's own messages start in lower case sometimes, and never end in a full stop.
inline std::string sct_sentence(std::string text) {
  const std::string end = "<eof>";
  for (size_t at; (at = text.find(end)) != std::string::npos;)
    text.replace(at, end.size(), "the end of the file");
  if (!text.empty() && text[0] >= 'a' && text[0] <= 'z') text[0] = static_cast<char>(text[0] - 'a' + 'A');
  if (!text.empty() && text.back() != '.') text += '.';
  return text;
}

#endif
